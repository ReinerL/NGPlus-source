//////////////////////////////////////////////////////////////////////
// [NGP] Heap guard internals shared by NGPHeapGuard.cpp (hooks, install,
// shutdown), NGPHeapGuardDiag.cpp (diagnostics, log lines) and
// NGPHeapGuardTest.cpp (test helpers). See NGPHeapGuard.h.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_HEAP_GUARD_INT_H
#define NGP_HEAP_GUARD_INT_H

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0500     // OpenThread, SwitchToThread (the 2003 PSDK hides them below 0x0500 / 0x0400)
#endif
#include <windows.h>
#include "NGPHeapGuard.h"

#define NGP_HG_LISTS        16          // size classes 8, 16, ... 128 bytes
#define NGP_HG_MAX_BYTES    128
#define NGP_HG_CRY_MAX      0x400       // CryMalloc's buckets: blocks up to 1024 bytes (bigger ones go to the CRT heap)
#define NGP_HG_ENTRIES      4           // code entries the guard replaces: _M_allocate, _M_deallocate, bucket alloc, dealloc
#define NGP_HG_MAX_THREADS  512         // threads suspended while code is patched
#define NGP_HG_PATCH_TRIES  200         // retries while a thread runs the bytes to patch
#define NGP_HG_SPIN         256         // pool lock: pauses before a waiter yields (held for ~50 ns)
#define NGP_HG_YIELDS       32          // then SwitchToThread calls, then it waits for the owner's wake-up
#define NGP_HG_WAKE_MS      1           // a waiter's wait for the wake-up event, then it tries again
#define NGP_HG_OWNER_CHECK_MS 500       // waiting this long, a waiter checks the owner is still alive
#define NGP_HG_HANDOVER_SPINS 2000      // the watchdog's pauses between pieces while a waiter takes the lock
#define NGP_HG_DEFER_MAX    16384       // proxies waiting for the main thread (a level load is one frame)
#define NGP_HG_SITES        64          // off-main call sites recorded
#define NGP_HG_STACK        12          // return-address candidates kept per stack
#define NGP_HG_SCAN_DWORDS  192         // stack dwords scanned for them
#define NGP_HG_RECENT       16          // recent frees remembered per list
#define NGP_HG_EVENTS       8           // double frees remembered for the log
#define NGP_HG_MODULES      192
#define NGP_HG_LOG_LINES    8           // log lines per tick
#define NGP_HG_WAIT_MS      5000        // shutdown: longest wait for threads inside the hooks
#define NGP_HG_HAMMER_MAX   8
#define NGP_HG_HAMMER_GRACE_MS 10000    // a hammer thread not back this long after its end is stuck

#define NGP_HG_SITE_KEY     2           // return addresses that tell CryMalloc call sites apart

#define NGP_HG_KIND_ALLOC   0           // the STLport pool
#define NGP_HG_KIND_FREE    1
#define NGP_HG_KIND_CRYMALLOC 2         // CryMalloc's buckets
#define NGP_HG_KIND_CRYFREE 3

#define NGP_HG_PAGE         4096
#define NGP_HG_LINE         64          // a cache line

//////////////////////////////////////////////////////////////////////
// Stubs and trampolines, in two pages that are never freed. The stubs'
// data has a page of its own: a store into a cache line the CPU runs code
// from counts as self-modifying code and flushes its pipeline, and the
// counter is written by every pool call.

struct SNGPHGCave
{
	// page 1: data (read-write)
	volatile LONG nInFlight;        // threads between a stub's entry and its exit
	char aPadCounter[NGP_HG_LINE - sizeof(LONG)];   // the counter alone on its cache line
	void *volatile pfnAlloc;        // what the allocation stub calls: cdecl (n)
	void *volatile pfnDealloc;      // what the free stub calls: cdecl (p, n)
	void *volatile pfnDtor;         // what the destructor stub calls: cdecl (this, flags)
	void *pfnOrigDtor;              // the hooked deleting destructor (thiscall)
	void *volatile pfnCryAlloc;     // what the bucket alloc stub calls: cdecl (this, n)
	void *volatile pfnCryFree;      // what the bucket free stub calls: cdecl (this, p, n)
	char aPadPage[NGP_HG_PAGE - NGP_HG_LINE - 6 * sizeof(void *)];
	// page 2: code (written once at install)
	unsigned char aTrampAlloc[16];
	unsigned char aTrampDealloc[16];
	unsigned char aStubAlloc[32];
	unsigned char aStubDealloc[32];
	unsigned char aStubDtor[32];
	unsigned char aDtorPass[16];
	unsigned char aTrampCryAlloc[16];
	unsigned char aTrampCryFree[16];
	unsigned char aStubCryAlloc[48];
	unsigned char aStubCryFree[48];
	unsigned char aCryAllocPass[16];    // after shutdown: cdecl (this, n) -> the thiscall trampoline
	unsigned char aCryFreePass[32];     // cdecl (this, p, n) -> the thiscall trampoline
};

typedef void *(__cdecl *NGP_PFNHGAlloc)(size_t n);
typedef void (__cdecl *NGP_PFNHGDealloc)(void *p, size_t n);
typedef void *(__fastcall *NGP_PFNHGDtor)(void *pThis, void *pEdx, unsigned int nFlags);   // thiscall, ret 4
// CryMalloc's PageBucketAllocator::alloc / dealloc (thiscall, ret 4 / ret 8)
typedef void *(__fastcall *NGP_PFNHGCryAlloc)(void *pThis, void *pEdx, unsigned int n);
typedef void (__fastcall *NGP_PFNHGCryFree)(void *pThis, void *pEdx, void *p, unsigned int n);
// The CrySystem exports every module's operator new / delete calls.
typedef void *(__cdecl *NGP_PFNHGCryMalloc)(size_t n);
typedef void (__cdecl *NGP_PFNHGCryFreeExport)(void *p);

// The pool lock, for the STLport pool and CryMalloc's buckets: recursive (a
// pool refill allocates through CryMalloc), on a cache line of its own; an
// interlocked operation each way when nobody waits: it is taken at every
// small allocation of every module (CRYGAME_DLL_SPEC section 51, cost). Held
// for a list pop or push, a few microseconds when CryMalloc takes a page
// block from the CRT heap, longer only while the watchdog walks a list. A
// waiter spins, yields, then waits on an event the owner sets when it gives
// the lock back (as a CRITICAL_SECTION does).
struct SNGPHGLock
{
	volatile LONG nOwner;           // thread id, 0 = free
	volatile LONG nDepth;           // the owner's recursion
	volatile LONG nWaiters;         // threads in the slow path
	char aPad[NGP_HG_LINE - 3 * sizeof(LONG)];
};

// NGPHeapGuard.cpp
bool NGP_HG_MakeLock();             // the wake-up event (install, before any hook)
void NGP_HG_Lock();
void NGP_HG_Unlock();
extern SNGPHGCave *g_pNGPHGCave;
extern unsigned char *g_pNGPHGAllocEntry, *g_pNGPHGDeallocEntry;   // CrySystem's allocator entries
extern NGP_PFNHGCryMalloc g_pfnNGPHGCryMalloc;     // CrySystem's CryMalloc / CryFree exports
extern NGP_PFNHGCryFreeExport g_pfnNGPHGCryFree;
extern void **g_ppNGPHGProxySlot;
extern void *g_pNGPHGProxyDtor;
extern bool g_bNGPHGPool, g_bNGPHGProxy, g_bNGPHGCry;
extern int g_nNGPHGState;
extern CRITICAL_SECTION g_csNGPHGDiag;
extern volatile LONG g_nNGPHGGuard;
extern DWORD g_nNGPHGMainTid;
extern volatile LONG g_nNGPHGCalls, g_nNGPHGOffMainAlloc, g_nNGPHGOffMainFree;
extern volatile LONG g_nNGPHGOffMainCryAlloc, g_nNGPHGOffMainCryFree;
extern volatile LONG g_nNGPHGInside, g_nNGPHGInsideTid, g_nNGPHGOverlaps;
extern volatile LONG g_nNGPHGDoubleFrees, g_nNGPHGDoubleFreeSkips;
bool NGP_HG_WriteSlot(void **ppSlot, void *pValue);
bool NGP_HG_HookSlot(void **pVt);

// NGPHeapGuardDiag.cpp
extern int g_nNGPHGSites;
extern volatile DWORD g_nNGPHGStagedTid;  // the thread inside NGP_HeapGuardDoubleFreeTest
void NGP_HG_LoadModules();
void NGP_HG_DiagEnter(int nKind, const unsigned int *pEntry);
void NGP_HG_RecordFree(unsigned int nList, unsigned int p, const unsigned int *pEntry);
void NGP_HG_OnDoubleFree(unsigned int p, unsigned int n, const unsigned int *pEntry, bool bSkip, bool bDiag);
void NGP_HG_LogNews(NGP_HeapGuardLogFn pfnLog);

#endif // NGP_HEAP_GUARD_INT_H
