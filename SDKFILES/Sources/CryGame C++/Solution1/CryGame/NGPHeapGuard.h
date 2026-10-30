//////////////////////////////////////////////////////////////////////
// [NGP] Heap guard: thread-safety fixes for the retail CrySystem.dll.
// CRYGAME_DLL_SPEC.md section 51.
//
// CrySystem.dll is built with _NOTHREADS / _STLP_NO_THREADS, so the
// STLport node allocator behind its strings and containers (one free list
// per size class, 8..128 bytes) has no lock. Yet CrySystem runs code on
// other threads: the stream engine's IO worker (CryPak lookups, stream
// proxies released there) and FMOD's threads (CrySoundSystem's file
// callbacks open files through CryPak). Two threads popping or pushing one
// free list at once hand one block to two owners or link a block to itself;
// the engine then crashes at some later allocation with text in a list head
// (Fort, 2026-10-17: "LipS", the client name of a lip-sync stream proxy).
//
// - Pool: the entries of __node_alloc::_M_allocate and _M_deallocate (found
//   by their code; the only code that touches the free lists) jump to
//   CryGame functions that hold a lock around the original
//   code. A block freed again while it heads its list is not freed twice.
// - CryMalloc: the allocator behind every engine module's new / malloc and
//   Lua (CrySystem's PageBucketAllocator, blocks up to 1024 bytes in
//   per-size lists) has no lock either, and the same threads reach it
//   (FMOD's thread in CryPak's FOpen, growing its open-file table; STLport
//   refills). Its alloc and dealloc entries take the
//   same lock (a recursive spin lock that waits on an event when it must).
// - Stream proxies: a CRefReadStreamProxy whose last reference goes away on
//   another thread is destroyed on the main thread at the next frame (its
//   destructor edits the stream engine's file table, which only the main
//   thread may touch). Its vtable's deleting destructor slot is hooked.
//
// The jumps land in small stubs in memory that is never freed; the stubs
// count the threads inside CryGame's code, so the shutdown can wait for them
// and leave the stubs pointing at the original code before CryGame.dll goes.
// Nothing here uses the engine: the desktop check (tools/heap_guard_check.py)
// runs it against the real CrySystem.dll mapped without its imports.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_HEAP_GUARD_H
#define NGP_HEAP_GUARD_H

typedef void (*NGP_HeapGuardLogFn)(const char *pszLine);

// Counters for Game:NGPHeapGuard (autotests) and the log. The diagnostic
// ones (off-main calls, overlaps, recorded sites) count only while the
// diagnostics are on (-DEVMODE).
struct NGPHeapGuardStats
{
	int bPool;              // the allocator hooks are in
	int bCryMalloc;         // the CryMalloc bucket hooks are in
	int bProxy;             // the stream proxy hook is in
	int nGuard;             // 1: lock, deferral and double-free skip on; 0: off (vanilla behaviour)
	int bDiag;              // diagnostics on
	unsigned int nMainTid;  // the thread the guard treats as the main thread
	unsigned int nTable;    // CrySystem's free-list table (0: not found)
	unsigned int nCryBuckets;   // CryMalloc's bucket allocator object (0: not found)
	double fCalls;          // pool calls seen while the diagnostics were on
	int nOffMainAlloc;      // pool allocations from other threads
	int nOffMainFree;       // pool frees from other threads
	int nOffMainCryAlloc;   // CryMalloc bucket allocations from other threads
	int nOffMainCryFree;    // CryMalloc bucket frees from other threads
	int nOverlaps;          // a pool or bucket call began while another thread was inside either
	int nSites;             // distinct off-main call sites recorded
	int nDoubleFrees;       // frees of a block that already headed its free list
	int nDoubleFreeSkips;   // of those, skipped (guarded)
	int nProxyDeferred;     // proxies released off the main thread, destroyed later on it
	int nProxyFreedMain;    // deferred proxies destroyed on the main thread
	int nProxyOffMain;      // proxies destroyed on another thread (guard off, or the queue was full)
	int nProxyOverflow;     // of those, because the queue was full (logged)
	int nProxyPending;      // deferred proxies waiting for the next frame
	int nInFlight;          // threads inside the hooks right now
	int nLockContended;     // lock takes that had to wait (another thread held it)
	int nLockBlocked;       // of those, waits past the spinning, on the owner's wake-up
	int nLockSteals;        // locks taken over from an owner thread that had exited
	int nLockMaxWaitUs;     // the longest wait for the lock, microseconds
};

// Finds the allocator and the proxy vtable in CrySystem.dll and installs
// the hooks (main thread, once; later calls return the first result). The
// calling thread is the main thread from then on. pszInfo gets a log line.
// True when at least the allocator hooks are in.
bool NGP_HeapGuardInstall(char *pszInfo, int nInfoSize);

// nGuard 1: lock, deferral and double-free skip; 0: all off (the engine's
// own behaviour, for red test runs; the counters keep counting). bDiag: the
// -DEVMODE diagnostics. Main thread, every frame (ngp_heap_guard CVar).
void NGP_HeapGuardSetMode(int nGuard, bool bDiag);

// Main thread, every frame and at the named places of a level load
// (NGP_HeapCheckAt): destroys the proxies deferred since the last call and
// hands new diagnostic lines (off-main call sites with their
// stacks, double frees) to pfnLog (may be NULL).
void NGP_HeapGuardTick(NGP_HeapGuardLogFn pfnLog);

// From ~CXGame, before CryGame.dll goes away: the allocator entries get
// their retail bytes back, the proxy vtable slot its destructor, the stubs
// call the original code, the threads inside CryGame's hooks are waited
// for, and the deferred proxies destroyed. One line to pfnLog.
void NGP_HeapGuardShutdown(NGP_HeapGuardLogFn pfnLog);

void NGP_HeapGuardGetStats(NGPHeapGuardStats *pStats);

// For the free-list watchdog (NGPHeapCheck.cpp, main thread): holds the
// pool lock while it walks the lists, so no other thread changes a list
// under the walk. True when the lock was taken (the pool is hooked and
// ngp_heap_guard is on); pass the result to NGP_HeapGuardUnlockPool.
bool NGP_HeapGuardLockPool();
void NGP_HeapGuardUnlockPool(bool bLocked);

// Between two pieces of a long walk (the lock given back): a little time for
// a waiting thread to take it before the walker takes it again.
void NGP_HeapGuardLetWaitersIn();

// Test helpers (-DEVMODE bindings, the desktop check).

// nThreads threads (1..8) allocate blocks for nMs milliseconds, fill each
// with their own tag, check the tag is still whole, and free it: of 8..128
// bytes through CrySystem's STLport pool (NGP_HG_HAMMER_POOL), or of 4..1020
// bytes through its CryMalloc / CryFree exports (NGP_HG_HAMMER_CRYMALLOC,
// as every module's operator new does). A block another thread got too
// (two owners) or an exception counts as bad; such a block is leaked, not
// freed. False when that allocator is not hooked.
#define NGP_HG_HAMMER_POOL      0
#define NGP_HG_HAMMER_CRYMALLOC 1
struct NGPHeapGuardHammer
{
	int nOps;           // blocks allocated and checked
	int nBad;           // blocks with another thread's tag, or exceptions
	int nOverlaps;      // NGPHeapGuardStats::nOverlaps gained during the run
};
bool NGP_HeapGuardHammer(int nWhat, int nThreads, int nMs, NGPHeapGuardHammer *pOut);

// Allocates a block of nBytes (1..128) from CrySystem's allocator and frees
// it twice. Returns the number of double frees the guard skipped (1 when
// guarded, 0 when not: then the block heads its list twice, a self-loop).
int NGP_HeapGuardDoubleFreeTest(int nBytes);

// Runs pfn(pArg) on a new thread and waits for it. Returns the thread's id
// (0 when it could not start).
unsigned int NGP_HeapGuardRunOnThread(void (*pfn)(void *), void *pArg);

// Desktop check only: moves the destructor hook from the stream proxy's
// vtable to slot 0 of pVtable (a class of the test with a virtual
// destructor), which then behaves as the proxy's.
bool NGP_HeapGuardHookVtableForTest(void **pVtable);

#endif // NGP_HEAP_GUARD_H
