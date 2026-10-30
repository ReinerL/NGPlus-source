//////////////////////////////////////////////////////////////////////
// [NGP] Heap guard. See NGPHeapGuard.h and CRYGAME_DLL_SPEC.md section 51.
//
// Retail CrySystem.dll v1.4 (image base 0x36500000):
//   __node_alloc::_M_allocate    0x36505C27  cdecl (n): pops the free list of
//                                n's size class, or calls _S_refill 0x36505968
//   __node_alloc::_M_deallocate  0x365055C8  cdecl (p, n): pushes p
//   free-list table              0x365888C0  16 lists, 8..128 bytes
// No other code reads or writes the table but _S_refill and _S_chunk_alloc
// (0x36505419), which only _M_allocate calls, and every allocation and free
// of CrySystem's STL goes through the two entries (two callers of
// _M_allocate, one jump to _M_deallocate from the deallocate wrapper).
//   CRefReadStreamProxy vtable   0x36572DE4: slot 0 the deleting destructor
//                                0x36529B24 -> ~CRefReadStreamProxy 0x36529721
//   CryMalloc 0x365250D4 / CryFree 0x36525193 (exports; also CryFreeSize,
//   CryRealloc, CryReallocSize) -> g_GlobPageBucketAllocator 0x365944A8:
//     PageBucketAllocator::alloc   0x36524F19  thiscall (size), ret 4: size
//                                  > 1024 -> CRT malloc, else pops reuse[(size
//                                  + 3) / 4] or calls newpage 0x36524E95
//     PageBucketAllocator::dealloc 0x36524F65  thiscall (p, size), ret 8:
//                                  pushes p; a page whose count drops to 0
//                                  goes to freepage 0x36524EDB
//   Only these two (and the helpers they call) touch the buckets, besides
//   the CryStats dump (reads only); every module's operator new / malloc
//   and Lua (CryReallocSize / CryFreeSize) end in them.
//
// Hook path: entry `jmp` -> stub (never-freed memory: counts the threads
// inside, calls through a pointer) -> CryGame function -> trampoline (the
// entry's replaced instructions, then a jump back into the original code).
// At shutdown the pointers go to the trampolines (and to thiscall adapters
// for the destructor and the bucket allocator): whatever still runs a stub
// runs the original code.
//////////////////////////////////////////////////////////////////////

#include "NGPHeapGuardInt.h"     // windows.h first
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

//////////////////////////////////////////////////////////////////////
// Retail code signatures. Masked operands (relocated addresses, relative
// calls) are listed in the mask arrays and checked separately.

// _M_allocate: mov edx,[esp+4] / lea ecx,[edx-1] / shr ecx,3 /
// lea ecx,[ecx*4+TABLE] / mov eax,[ecx] / test eax,eax / je +5 /
// mov edx,[eax] / mov [ecx],edx / ret / push edx / call _S_refill / pop ecx / ret
static const unsigned char s_aNGPHGAlloc[] = {
	0x8B, 0x54, 0x24, 0x04, 0x8D, 0x4A, 0xFF, 0xC1, 0xE9, 0x03, 0x8D, 0x0C, 0x8D, 0x00, 0x00, 0x00,
	0x00, 0x8B, 0x01, 0x85, 0xC0, 0x74, 0x05, 0x8B, 0x10, 0x89, 0x11, 0xC3, 0x52, 0xE8, 0x00, 0x00,
	0x00, 0x00, 0x59, 0xC3 };
static const int s_aNGPHGAllocMask[] = { 13, 30 };
#define NGP_HG_ALLOC_TABLE  13
#define NGP_HG_ALLOC_PROLOG 7       // the two instructions the entry jump replaces

// _M_deallocate: mov eax,[esp+8] / mov ecx,[esp+4] / dec eax / shr eax,3 /
// lea eax,[eax*4+TABLE] / mov edx,[eax] / mov [ecx],edx / mov [eax],ecx / ret
static const unsigned char s_aNGPHGDealloc[] = {
	0x8B, 0x44, 0x24, 0x08, 0x8B, 0x4C, 0x24, 0x04, 0x48, 0xC1, 0xE8, 0x03, 0x8D, 0x04, 0x85, 0x00,
	0x00, 0x00, 0x00, 0x8B, 0x10, 0x89, 0x11, 0x89, 0x08, 0xC3 };
static const int s_aNGPHGDeallocMask[] = { 15 };
#define NGP_HG_DEALLOC_TABLE  15
#define NGP_HG_DEALLOC_PROLOG 8

// PageBucketAllocator::alloc: mov eax,[esp+4] / cmp eax,[biggest] / jbe +5 /
// mov [biggest],eax / cmp eax,400h / jbe +0Ah / push eax / call [malloc] /
// pop ecx / jmp +27h / lea edx,[eax+3] / sar edx,2 / push esi /
// lea esi,[ecx+edx*4] / mov eax,[esi] / test eax,eax / jne +8 / push edx /
// call newpage / jmp +0Eh / mov ecx,[eax] / mov [esi],ecx / mov ecx,eax /
// and ecx,0FFFFF000h / inc dword [ecx] (the page's count) / pop esi / ret 4
static const unsigned char s_aNGPHGCryAlloc[] = {
	0x8B, 0x44, 0x24, 0x04, 0x3B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x76, 0x05, 0xA3, 0x00, 0x00, 0x00,
	0x00, 0x3D, 0x00, 0x04, 0x00, 0x00, 0x76, 0x0A, 0x50, 0xFF, 0x15, 0x00, 0x00, 0x00, 0x00, 0x59,
	0xEB, 0x27, 0x8D, 0x50, 0x03, 0xC1, 0xFA, 0x02, 0x56, 0x8D, 0x34, 0x91, 0x8B, 0x06, 0x85, 0xC0,
	0x75, 0x08, 0x52, 0xE8, 0x00, 0x00, 0x00, 0x00, 0xEB, 0x0E, 0x8B, 0x08, 0x89, 0x0E, 0x8B, 0xC8,
	0x81, 0xE1, 0x00, 0xF0, 0xFF, 0xFF, 0xFF, 0x01, 0x5E, 0xC2, 0x04, 0x00 };
static const int s_aNGPHGCryAllocMask[] = { 6, 13, 27, 52 };
#define NGP_HG_CRYALLOC_BIGGEST 6       // and 13: the largest size asked for (a data word)
#define NGP_HG_CRYALLOC_MALLOC  27      // call [malloc]: an import slot
#define NGP_HG_CRYALLOC_NEWPAGE 52      // call newpage (rel32)
#define NGP_HG_CRYALLOC_PROLOG  10      // mov eax,[esp+4] / cmp eax,[biggest] (the jbe stays)

// PageBucketAllocator::dealloc: mov eax,[esp+8] / cmp eax,400h / jbe +0Dh /
// push [esp+4] / call [free] / pop ecx / jmp +24h / lea edx,[eax+3] /
// mov eax,[esp+4] / sar edx,2 / push esi / mov esi,[ecx+edx*4] /
// mov [eax],esi / mov [ecx+edx*4],eax / and eax,0FFFFF000h / dec dword [eax]
// / pop esi / jne +7 / push edx / push eax / call freepage / ret 8
static const unsigned char s_aNGPHGCryFree[] = {
	0x8B, 0x44, 0x24, 0x08, 0x3D, 0x00, 0x04, 0x00, 0x00, 0x76, 0x0D, 0xFF, 0x74, 0x24, 0x04, 0xFF,
	0x15, 0x00, 0x00, 0x00, 0x00, 0x59, 0xEB, 0x24, 0x8D, 0x50, 0x03, 0x8B, 0x44, 0x24, 0x04, 0xC1,
	0xFA, 0x02, 0x56, 0x8B, 0x34, 0x91, 0x89, 0x30, 0x89, 0x04, 0x91, 0x25, 0x00, 0xF0, 0xFF, 0xFF,
	0xFF, 0x08, 0x5E, 0x75, 0x07, 0x52, 0x50, 0xE8, 0x00, 0x00, 0x00, 0x00, 0xC2, 0x08, 0x00 };
static const int s_aNGPHGCryFreeMask[] = { 17, 56 };
#define NGP_HG_CRYFREE_FREE     17      // call [free]: an import slot
#define NGP_HG_CRYFREE_FREEPAGE 56      // call freepage (rel32)
#define NGP_HG_CRYFREE_PROLOG   9       // mov eax,[esp+8] / cmp eax,400h (the jbe stays)
#define NGP_HG_EXPORT_SCAN      0x60    // CryMalloc / CryFree bytes searched for their allocator call
#define NGP_HG_HELPER_SCAN      0x50    // newpage bytes searched for its helper calls
#define NGP_HG_HELPER_SPAN      0x200   // the helpers lie this close below alloc
#define NGP_HG_CRY_OBJECT       0x408   // reuse[257] and the free page list

// ~CRefReadStreamProxy after its EH prolog (mov eax,handler / call
// __EH_prolog, 10 bytes before): push ecx / push esi / mov esi,ecx /
// mov [ebp-10h],esi / mov [esi],VTABLE / cmp byte [esi+65h],0 (m_bFinished)
// / mov [ebp-4],1 / jne / cmp byte [esi+64h],0 (m_bError) / jne /
// push ERROR_UNEXPECTED_DESTRUCTION / call OnFinishRead
static const unsigned char s_aNGPHGProxyDtor[] = {
	0x51, 0x56, 0x8B, 0xF1, 0x89, 0x75, 0xF0, 0xC7, 0x06, 0x00, 0x00, 0x00, 0x00, 0x80, 0x7E, 0x65,
	0x00, 0xC7, 0x45, 0xFC, 0x01, 0x00, 0x00, 0x00, 0x75, 0x10, 0x80, 0x7E, 0x64, 0x00, 0x75, 0x0A,
	0x68, 0x01, 0x00, 0x00, 0xF0, 0xE8 };
static const int s_aNGPHGProxyDtorMask[] = { 9 };
#define NGP_HG_PROXY_VTABLE 9
#define NGP_HG_PROXY_PROLOG 10

// The deleting destructor in slot 0: push esi / mov esi,ecx / call ~dtor /
// test byte [esp+8],1 / je +7 / push esi / call operator delete / pop ecx /
// mov eax,esi / pop esi / ret 4
static const unsigned char s_aNGPHGDelDtor[] = {
	0x56, 0x8B, 0xF1, 0xE8, 0x00, 0x00, 0x00, 0x00, 0xF6, 0x44, 0x24, 0x08, 0x01, 0x74, 0x07, 0x56,
	0xE8, 0x00, 0x00, 0x00, 0x00, 0x59, 0x8B, 0xC6, 0x5E, 0xC2, 0x04, 0x00 };
static const int s_aNGPHGDelDtorMask[] = { 4, 17 };
// Slots 1 and 2: IsError (mov al,[ecx+64h] / ret), IsFinished (+65h).
static const unsigned char s_aNGPHGIsError[] = { 0x8A, 0x41, 0x64, 0xC3 };
static const unsigned char s_aNGPHGIsFinished[] = { 0x8A, 0x41, 0x65, 0xC3 };

// Shared with NGPHeapGuardDiag.cpp / NGPHeapGuardTest.cpp (NGPHeapGuardInt.h).
SNGPHGCave *g_pNGPHGCave = NULL;
unsigned char *g_pNGPHGAllocEntry = NULL, *g_pNGPHGDeallocEntry = NULL;
NGP_PFNHGCryMalloc g_pfnNGPHGCryMalloc = NULL;
NGP_PFNHGCryFreeExport g_pfnNGPHGCryFree = NULL;
void **g_ppNGPHGProxySlot = NULL;           // vtable slot 0 of the hooked class
void *g_pNGPHGProxyDtor = NULL;             // its own deleting destructor
bool g_bNGPHGPool = false, g_bNGPHGProxy = false, g_bNGPHGCry = false;
int g_nNGPHGState = 0;                      // 0 not tried, 1 installed, -1 nothing installed, 2 removed
CRITICAL_SECTION g_csNGPHGDiag;
static __declspec(align(64)) SNGPHGLock s_NGPHGPoolLock = { 0, 0, 0 };
static HANDLE s_hNGPHGWake = NULL;          // set by the owner giving the lock back while threads wait
static LONGLONG s_nNGPHGQpcFreq = 1;
static volatile LONG s_nNGPHGLockContended = 0, s_nNGPHGLockBlocked = 0, s_nNGPHGLockSteals = 0;
static LONG s_nNGPHGLockMaxWaitUs = 0;
volatile LONG g_nNGPHGGuard = 1;
DWORD g_nNGPHGMainTid = 0;
volatile LONG g_nNGPHGCalls = 0, g_nNGPHGOffMainAlloc = 0, g_nNGPHGOffMainFree = 0;
volatile LONG g_nNGPHGOffMainCryAlloc = 0, g_nNGPHGOffMainCryFree = 0;
volatile LONG g_nNGPHGInside = 0, g_nNGPHGInsideTid = 0, g_nNGPHGOverlaps = 0;
volatile LONG g_nNGPHGDoubleFrees = 0, g_nNGPHGDoubleFreeSkips = 0;

// The code entries the guard replaces: the first whole instructions of a
// function become a jump to its stub, its trampoline runs them and jumps
// back. Written and restored as sets (NGP_HG_PatchEntries).
struct SNGPHGEntry
{
	unsigned char *p;               // the function's entry
	unsigned char *pBusyLo, *pBusyHi;   // the code no thread may run while the entry changes
	int nProlog;                    // bytes replaced (whole instructions, no relative operands)
	unsigned char aOrig[16];
	unsigned char *pStub;
};
#define NGP_HG_E_POOL   0x3         // _M_allocate, _M_deallocate
#define NGP_HG_E_CRY    0xC         // the bucket allocator's alloc, dealloc
static SNGPHGEntry s_aNGPHGEntries[NGP_HG_ENTRIES];
static volatile unsigned int *s_pNGPHGTable = NULL;
static unsigned int s_nNGPHGCryObject = 0;  // g_GlobPageBucketAllocator
static char s_szNGPHGInfo[480] = "";
static CRITICAL_SECTION s_csNGPHGDefer;
static volatile LONG s_nNGPHGDiag = 0;
static volatile LONG s_nNGPHGProxyDeferred = 0, s_nNGPHGProxyFreedMain = 0, s_nNGPHGProxyOffMain = 0;
static volatile LONG s_nNGPHGProxyOverflow = 0;     // destroyed off the main thread: the queue was full
static LONG s_nNGPHGProxyOverflowLogged = 0;

struct SNGPHGDeferred { void *p; unsigned int nFlags; };
static SNGPHGDeferred s_aNGPHGDefer[NGP_HG_DEFER_MAX];
static int s_nNGPHGDefer = 0;

//////////////////////////////////////////////////////////////////////
// The pool lock (NGPHeapGuardInt.h). A CRITICAL_SECTION cost twice as much
// uncontended on the desktop check (43 ns against ~20), and the lock is
// taken at every small allocation.

static void NGP_HG_Pause()
{
	// pause (rep nop): the 2003 assembler has no mnemonic for it
	__asm _emit 0xF3
	__asm _emit 0x90
}

bool NGP_HG_MakeLock()
{
	if (!s_hNGPHGWake)
		s_hNGPHGWake = CreateEventA(NULL, FALSE, FALSE, NULL);     // auto-reset: one waiter per wake-up
	return s_hNGPHGWake != NULL;
}

static bool NGP_HG_TryTake(LONG nTid)
{
	return s_NGPHGPoolLock.nOwner == 0 && InterlockedCompareExchange(&s_NGPHGPoolLock.nOwner, nTid, 0) == 0;
}

// The thread nTid has exited (or never was): its lock is nobody's.
// ExitProcess ends the other threads wherever they are.
static bool NGP_HG_OwnerGone(LONG nTid)
{
	HANDLE h = OpenThread(SYNCHRONIZE, FALSE, (DWORD)nTid);
	if (!h)
		return true;
	bool bGone = WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
	CloseHandle(h);
	return bGone;
}

// Spin (the owner on another processor is done in nanoseconds), yield (it
// may be on this one), then wait for its wake-up; every NGP_HG_WAKE_MS the
// lock is tried again, and after NGP_HG_OWNER_CHECK_MS an owner that died
// holding it is replaced.
static void NGP_HG_LockSlow(LONG nTid)
{
	LARGE_INTEGER t0, t1;
	QueryPerformanceCounter(&t0);
	InterlockedIncrement(&s_NGPHGPoolLock.nWaiters);
	InterlockedIncrement(&s_nNGPHGLockContended);
	DWORD nCheck = GetTickCount() + NGP_HG_OWNER_CHECK_MS;
	bool bBlocked = false;
	for (int n = 0; !NGP_HG_TryTake(nTid); n++)
	{
		if (n < NGP_HG_SPIN)
			NGP_HG_Pause();
		else if (n < NGP_HG_SPIN + NGP_HG_YIELDS)
			SwitchToThread();
		else
		{
			if (!bBlocked)
				InterlockedIncrement(&s_nNGPHGLockBlocked);
			bBlocked = true;
			WaitForSingleObject(s_hNGPHGWake, NGP_HG_WAKE_MS);
			LONG nOwner = s_NGPHGPoolLock.nOwner;
			if (nOwner && (int)(GetTickCount() - nCheck) >= 0)
			{
				nCheck = GetTickCount() + NGP_HG_OWNER_CHECK_MS;
				if (NGP_HG_OwnerGone(nOwner)
					&& InterlockedCompareExchange(&s_NGPHGPoolLock.nOwner, nTid, nOwner) == nOwner)
				{
					InterlockedIncrement(&s_nNGPHGLockSteals);
					break;
				}
			}
		}
	}
	InterlockedDecrement(&s_NGPHGPoolLock.nWaiters);
	QueryPerformanceCounter(&t1);
	LONG nUs = (LONG)((t1.QuadPart - t0.QuadPart) * 1000000 / s_nNGPHGQpcFreq);
	if (nUs > s_nNGPHGLockMaxWaitUs)
		s_nNGPHGLockMaxWaitUs = nUs;            // we own the lock: no other writer
}

void NGP_HG_Lock()
{
	LONG nTid = (LONG)GetCurrentThreadId();
	if (s_NGPHGPoolLock.nOwner == nTid)
	{
		s_NGPHGPoolLock.nDepth++;
		return;
	}
	if (!NGP_HG_TryTake(nTid))
		NGP_HG_LockSlow(nTid);
	s_NGPHGPoolLock.nDepth = 1;
}

void NGP_HG_Unlock()
{
	if (--s_NGPHGPoolLock.nDepth != 0)
		return;
	// Interlocked, a full fence: a waiter that counted itself in after this
	// store is not missed by the read below (a plain store could pass it).
	InterlockedExchange(&s_NGPHGPoolLock.nOwner, 0);
	if (s_NGPHGPoolLock.nWaiters)
		SetEvent(s_hNGPHGWake);
}

void NGP_HeapGuardLetWaitersIn()
{
	for (int i = 0; i < NGP_HG_HANDOVER_SPINS && s_NGPHGPoolLock.nWaiters && !s_NGPHGPoolLock.nOwner; i++)
		NGP_HG_Pause();
}

//////////////////////////////////////////////////////////////////////
// Code search, sections, patching.

static bool NGP_HG_SigMatch(const unsigned char *p, const unsigned char *sig, int nSig, const int *aMask, int nMask)
{
	int iMask = 0;
	for (int i = 0; i < nSig; i++)
	{
		if (iMask < nMask && i >= aMask[iMask] && i < aMask[iMask] + 4)
		{
			if (i == aMask[iMask] + 3)
				iMask++;
			continue;
		}
		if (p[i] != sig[i])
			return false;
	}
	return true;
}

// The first match of sig in hMod's code sections (masked operands match
// anything); *pCount gets the number of matches.
static unsigned char *NGP_HG_FindCode(HMODULE hMod, const unsigned char *sig, int nSig,
	const int *aMask, int nMask, int *pCount)
{
	unsigned char *pFound = NULL;
	*pCount = 0;
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + ((IMAGE_DOS_HEADER *)pBase)->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_CNT_CODE))
			continue;
		unsigned char *p = pBase + pSec->VirtualAddress;
		unsigned char *pEnd = p + pSec->Misc.VirtualSize - nSig;
		for (; p <= pEnd; p++)
		{
			if (p[0] != sig[0] || !NGP_HG_SigMatch(p, sig, nSig, aMask, nMask))
				continue;
			if (!pFound)
				pFound = p;
			(*pCount)++;
		}
	}
	return pFound;
}

// [nAddr, nAddr + nSize) inside one section of hMod that has all of nFlags.
static bool NGP_HG_InSection(HMODULE hMod, unsigned int nAddr, unsigned int nSize, DWORD nFlags)
{
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + ((IMAGE_DOS_HEADER *)pBase)->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		unsigned int nStart = (unsigned int)pBase + pSec->VirtualAddress;
		if (nAddr >= nStart && nAddr + nSize <= nStart + pSec->Misc.VirtualSize)
			return (pSec->Characteristics & nFlags) == nFlags;
	}
	return false;
}

// nAddr is a slot of hMod's import address table (a `call [slot]` operand).
static bool NGP_HG_InImports(HMODULE hMod, unsigned int nAddr)
{
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + ((IMAGE_DOS_HEADER *)pBase)->e_lfanew);
	const IMAGE_DATA_DIRECTORY &d = pNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
	unsigned int nLo = (unsigned int)pBase + d.VirtualAddress;
	return d.Size && (nAddr & 3) == 0 && nAddr >= nLo && nAddr + 4 <= nLo + d.Size;
}

static unsigned char *NGP_HG_RelTarget(unsigned char *pOperand)
{
	return pOperand + 4 + *(int *)pOperand;
}

// The first NGP_HG_EXPORT_SCAN bytes of pFunc call pTarget as a method of
// a fixed object (mov ecx,OBJ / call pTarget); *pObj gets OBJ.
static bool NGP_HG_FindThisCall(unsigned char *pFunc, const unsigned char *pTarget, unsigned int *pObj)
{
	for (int i = 0; i + 10 <= NGP_HG_EXPORT_SCAN; i++)
		if (pFunc[i] == 0xB9 && pFunc[i + 5] == 0xE8 && NGP_HG_RelTarget(pFunc + i + 6) == pTarget)
		{
			*pObj = *(const unsigned int *)(pFunc + i + 1);
			return true;
		}
	return false;
}

static void NGP_HG_PutRel32(unsigned char *pOperand, const void *pTo)
{
	*(int *)pOperand = (int)((const unsigned char *)pTo - (pOperand + 4));
}

static unsigned char *NGP_HG_Put(unsigned char *p, const unsigned char *pSrc, int n)
{
	memcpy(p, pSrc, n);
	return p + n;
}

static unsigned char *NGP_HG_PutAddr(unsigned char *p, const volatile void *pAddr)
{
	unsigned int n = (unsigned int)pAddr;
	memcpy(p, &n, 4);
	return p + 4;
}

static bool NGP_HG_WriteCode(unsigned char *pDst, const unsigned char *pSrc, int n)
{
	DWORD nOld = 0;
	if (!VirtualProtect(pDst, n, PAGE_EXECUTE_READWRITE, &nOld))
		return false;
	memcpy(pDst, pSrc, n);
	VirtualProtect(pDst, n, nOld, &nOld);
	FlushInstructionCache(GetCurrentProcess(), pDst, n);
	return true;
}

bool NGP_HG_WriteSlot(void **ppSlot, void *pValue)
{
	DWORD nOld = 0;
	if (!VirtualProtect(ppSlot, sizeof(void *), PAGE_READWRITE, &nOld))
		return false;
	*(void *volatile *)ppSlot = pValue;     // one aligned store: a reader sees the old or the new pointer
	VirtualProtect(ppSlot, sizeof(void *), nOld, &nOld);
	return true;
}

//////////////////////////////////////////////////////////////////////
// Other threads stopped while code bytes change. Nothing here allocates
// while they are suspended: one of them may hold the heap's lock.

static HANDLE s_ahNGPHGThreads[NGP_HG_MAX_THREADS];

static int NGP_HG_SuspendOthers()
{
	HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	if (hSnap == INVALID_HANDLE_VALUE)
		return -1;
	DWORD nPid = GetCurrentProcessId(), nSelf = GetCurrentThreadId();
	THREADENTRY32 te;
	te.dwSize = sizeof(te);
	int n = 0;
	for (BOOL ok = Thread32First(hSnap, &te); ok && n < NGP_HG_MAX_THREADS; ok = Thread32Next(hSnap, &te))
	{
		if (te.th32OwnerProcessID != nPid || te.th32ThreadID == nSelf)
			continue;
		HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
		if (!h)
			continue;
		if (SuspendThread(h) == (DWORD)-1)
		{
			CloseHandle(h);
			continue;
		}
		s_ahNGPHGThreads[n++] = h;
	}
	CloseHandle(hSnap);
	return n;
}

static void NGP_HG_ResumeOthers(int n)
{
	for (int i = 0; i < n; i++)
	{
		ResumeThread(s_ahNGPHGThreads[i]);
		CloseHandle(s_ahNGPHGThreads[i]);
	}
}

// A suspended thread's next instruction lies in [pLo, pHi).
static bool NGP_HG_AnyThreadIn(int n, const unsigned char *pLo, const unsigned char *pHi)
{
	for (int i = 0; i < n; i++)
	{
		CONTEXT ctx;
		ctx.ContextFlags = CONTEXT_CONTROL;
		if (!GetThreadContext(s_ahNGPHGThreads[i], &ctx))
			continue;
		if (ctx.Eip >= (DWORD)pLo && ctx.Eip < (DWORD)pHi)
			return true;
	}
	return false;
}

// Remembers entry e: where it is, the function's bytes, the prolog to
// replace and its retail bytes, its stub.
static void NGP_HG_SetEntry(int e, unsigned char *p, unsigned char *pBusyLo, unsigned char *pBusyHi,
	int nProlog, unsigned char *pStub)
{
	SNGPHGEntry &en = s_aNGPHGEntries[e];
	en.p = p;
	en.pBusyLo = pBusyLo;
	en.pBusyHi = pBusyHi;
	en.nProlog = nProlog;
	memcpy(en.aOrig, p, nProlog);
	en.pStub = pStub;
}

// Writes the entries in nMask (bits of s_aNGPHGEntries) at once -- the
// jumps to their stubs (bHook) or the retail bytes -- while no other thread
// runs those functions (whose last unguarded call would otherwise finish
// after the lock is in). Hooking writes all of them or none.
static bool NGP_HG_PatchEntries(unsigned int nMask, bool bHook)
{
	unsigned char aBytes[NGP_HG_ENTRIES][16];
	for (int e = 0; e < NGP_HG_ENTRIES; e++)
	{
		const SNGPHGEntry &en = s_aNGPHGEntries[e];
		if (!(nMask & (1u << e)))
			continue;
		if (bHook)
		{
			// jmp stub (relative to the entry, where the bytes go), nop the rest
			memset(aBytes[e], 0x90, en.nProlog);
			aBytes[e][0] = 0xE9;
			int nRel = (int)(en.pStub - (en.p + 5));
			memcpy(aBytes[e] + 1, &nRel, 4);
		}
		else
			memcpy(aBytes[e], en.aOrig, en.nProlog);
	}
	for (int nTry = 0; nTry < NGP_HG_PATCH_TRIES; nTry++)
	{
		int n = NGP_HG_SuspendOthers();
		if (n < 0)
			return false;
		bool bBusy = false;
		for (int e = 0; e < NGP_HG_ENTRIES && !bBusy; e++)
			if (nMask & (1u << e))
				bBusy = NGP_HG_AnyThreadIn(n, s_aNGPHGEntries[e].pBusyLo, s_aNGPHGEntries[e].pBusyHi);
		bool bDone = !bBusy;
		unsigned int nWritten = 0;
		for (int e = 0; e < NGP_HG_ENTRIES && bDone; e++)
			if (nMask & (1u << e))
			{
				bDone = NGP_HG_WriteCode(s_aNGPHGEntries[e].p, aBytes[e], s_aNGPHGEntries[e].nProlog);
				if (bDone)
					nWritten |= 1u << e;
			}
		if (!bDone && bHook)    // no half-installed guard: the jumps written come out again
			for (int e = 0; e < NGP_HG_ENTRIES; e++)
				if (nWritten & (1u << e))
					NGP_HG_WriteCode(s_aNGPHGEntries[e].p, s_aNGPHGEntries[e].aOrig, s_aNGPHGEntries[e].nProlog);
		NGP_HG_ResumeOthers(n);
		if (!bBusy)
			return bDone;
		Sleep(1);
	}
	return false;
}

//////////////////////////////////////////////////////////////////////
// The hooks (called by the stubs).

static void *__cdecl NGP_HG_Alloc(size_t n)
{
	LONG nGuard = g_nNGPHGGuard;
	if (nGuard)
		NGP_HG_Lock();
	LONG nDiag = s_nNGPHGDiag;
	if (nDiag)
		NGP_HG_DiagEnter(NGP_HG_KIND_ALLOC, (const unsigned int *)((const char *)&n + 4));
	void *p = ((NGP_PFNHGAlloc)(void *)g_pNGPHGCave->aTrampAlloc)(n);
	if (nDiag)
		InterlockedDecrement(&g_nNGPHGInside);
	if (nGuard)
		NGP_HG_Unlock();
	return p;
}

static void __cdecl NGP_HG_Dealloc(void *p, size_t n)
{
	LONG nGuard = g_nNGPHGGuard;
	if (nGuard)
		NGP_HG_Lock();
	// The stub pushed (p, n) below its own return address: the caller's is 2 dwords above &p.
	const unsigned int *pEntry = (const unsigned int *)((const char *)&p + 8);
	LONG nDiag = s_nNGPHGDiag;
	if (nDiag)
		NGP_HG_DiagEnter(NGP_HG_KIND_FREE, pEntry);
	unsigned int nIdx = (unsigned int)n - 1;
	// p heads its list: freed already (NULL is no block: it heads an empty list)
	bool bHead = p && nIdx < NGP_HG_MAX_BYTES && s_pNGPHGTable[nIdx >> 3] == (unsigned int)p;
	if (bHead)
		NGP_HG_OnDoubleFree((unsigned int)p, (unsigned int)n, pEntry, nGuard != 0, nDiag != 0);
	if (!bHead || !nGuard)
	{
		if (nDiag && nIdx < NGP_HG_MAX_BYTES)
			NGP_HG_RecordFree(nIdx >> 3, (unsigned int)p, pEntry);
		((NGP_PFNHGDealloc)(void *)g_pNGPHGCave->aTrampDealloc)(p, n);
	}
	if (nDiag)
		InterlockedDecrement(&g_nNGPHGInside);
	if (nGuard)
		NGP_HG_Unlock();
}

// CryMalloc's buckets: PageBucketAllocator::alloc / dealloc, the allocator
// in pThis (the stubs pass ecx on). The same lock as the pool: STLport
// refills reach CryMalloc from inside the pool lock (it is recursive), and
// one lock has no order to get wrong. No double-free skip here: CryFree
// reads a block's size from its first word, which the first free overwrote
// with the list link, so a second CryFree of a block never reaches its
// bucket (it hands the CRT heap a block that is not its own). Blocks over
// 1024 bytes go straight to the CRT heap (which locks) and only update a
// statistic on the way: no lock for them, and no diagnostics (they would
// count as overlaps with the locked calls).
static void *__cdecl NGP_HG_CryAlloc(void *pThis, unsigned int n)
{
	bool bSmall = n <= NGP_HG_CRY_MAX;
	LONG nGuard = bSmall ? g_nNGPHGGuard : 0;
	if (nGuard)
		NGP_HG_Lock();
	LONG nDiag = bSmall ? s_nNGPHGDiag : 0;
	if (nDiag)  // the stub pushed (this, n) below its own return address: the caller's is right above n
		NGP_HG_DiagEnter(NGP_HG_KIND_CRYMALLOC, (const unsigned int *)((const char *)&n + 4));
	void *p = ((NGP_PFNHGCryAlloc)(void *)g_pNGPHGCave->aTrampCryAlloc)(pThis, NULL, n);
	if (nDiag)
		InterlockedDecrement(&g_nNGPHGInside);
	if (nGuard)
		NGP_HG_Unlock();
	return p;
}

static void __cdecl NGP_HG_CryFree(void *pThis, void *p, unsigned int n)
{
	bool bSmall = n <= NGP_HG_CRY_MAX;
	LONG nGuard = bSmall ? g_nNGPHGGuard : 0;
	if (nGuard)
		NGP_HG_Lock();
	LONG nDiag = bSmall ? s_nNGPHGDiag : 0;
	if (nDiag)
		NGP_HG_DiagEnter(NGP_HG_KIND_CRYFREE, (const unsigned int *)((const char *)&n + 4));
	((NGP_PFNHGCryFree)(void *)g_pNGPHGCave->aTrampCryFree)(pThis, NULL, p, n);
	if (nDiag)
		InterlockedDecrement(&g_nNGPHGInside);
	if (nGuard)
		NGP_HG_Unlock();
}

static bool NGP_HG_Defer(void *pThis, unsigned int nFlags)
{
	bool bOk = false;
	EnterCriticalSection(&s_csNGPHGDefer);
	if (s_nNGPHGDefer < NGP_HG_DEFER_MAX)
	{
		s_aNGPHGDefer[s_nNGPHGDefer].p = pThis;
		s_aNGPHGDefer[s_nNGPHGDefer].nFlags = nFlags;
		s_nNGPHGDefer++;
		bOk = true;
	}
	LeaveCriticalSection(&s_csNGPHGDefer);
	InterlockedIncrement(bOk ? &s_nNGPHGProxyDeferred : &s_nNGPHGProxyOverflow);
	return bOk;
}

// The proxy's deleting destructor: off the main thread the object waits for
// the next frame (its reference count is 0: nothing can reach it any more).
static void *__cdecl NGP_HG_ProxyDtor(void *pThis, unsigned int nFlags)
{
	if (GetCurrentThreadId() != g_nNGPHGMainTid)
	{
		if (g_nNGPHGGuard && (nFlags & 1) && NGP_HG_Defer(pThis, nFlags))
			return pThis;
		InterlockedIncrement(&s_nNGPHGProxyOffMain);
	}
	return ((NGP_PFNHGDtor)g_pNGPHGProxyDtor)(pThis, NULL, nFlags);
}

// Main thread: destroys the deferred proxies. A destructor that leads here
// again (it should not) finds the drain busy and leaves the rest for later.
static int NGP_HG_DrainDeferred()
{
	static SNGPHGDeferred s_aLocal[NGP_HG_DEFER_MAX];
	static bool s_bDraining = false;
	if (s_bDraining)
		return 0;
	s_bDraining = true;
	EnterCriticalSection(&s_csNGPHGDefer);
	int n = s_nNGPHGDefer;
	memcpy(s_aLocal, s_aNGPHGDefer, n * sizeof(SNGPHGDeferred));
	s_nNGPHGDefer = 0;
	LeaveCriticalSection(&s_csNGPHGDefer);
	for (int i = 0; i < n; i++)
	{
		((NGP_PFNHGDtor)g_pNGPHGProxyDtor)(s_aLocal[i].p, NULL, s_aLocal[i].nFlags);
		InterlockedIncrement(&s_nNGPHGProxyFreedMain);
	}
	s_bDraining = false;
	return n;
}

//////////////////////////////////////////////////////////////////////
// Installing.

static bool NGP_HG_MakeCave()
{
	if (g_pNGPHGCave)
		return true;
	SNGPHGCave *c = (SNGPHGCave *)VirtualAlloc(NULL, sizeof(SNGPHGCave), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!c)
		return false;
	memset(c, 0xCC, sizeof(*c));
	c->nInFlight = 0;
	DWORD nOld = 0;
	VirtualProtect(c, NGP_HG_PAGE, PAGE_READWRITE, &nOld);     // the data page runs no code
	static const unsigned char aInc[] = { 0xF0, 0xFF, 0x05 };      // lock inc dword [abs]
	static const unsigned char aDec[] = { 0xF0, 0xFF, 0x0D };      // lock dec dword [abs]
	static const unsigned char aCall[] = { 0xFF, 0x15 };           // call dword [abs]
	static const unsigned char aPush4[] = { 0xFF, 0x74, 0x24, 0x04 }, aPush8[] = { 0xFF, 0x74, 0x24, 0x08 };
	static const unsigned char aAdd4[] = { 0x83, 0xC4, 0x04 }, aAdd8[] = { 0x83, 0xC4, 0x08 };
	static const unsigned char aRet[] = { 0xC3 }, aRet4[] = { 0xC2, 0x04, 0x00 }, aPushEcx[] = { 0x51 };
	static const unsigned char aEcxArg[] = { 0x8B, 0x4C, 0x24, 0x04 };    // mov ecx,[esp+4]
	// allocation stub (cdecl n): count in, push n, call, pop, count out
	unsigned char *p = c->aStubAlloc;
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aInc, 3), &c->nInFlight);
	p = NGP_HG_Put(p, aPush4, 4);
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aCall, 2), &c->pfnAlloc);
	p = NGP_HG_Put(p, aAdd4, 3);
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aDec, 3), &c->nInFlight);
	NGP_HG_Put(p, aRet, 1);
	// free stub (cdecl p, n)
	p = c->aStubDealloc;
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aInc, 3), &c->nInFlight);
	p = NGP_HG_Put(p, aPush8, 4);                   // n
	p = NGP_HG_Put(p, aPush8, 4);                   // p (esp moved by 4)
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aCall, 2), &c->pfnDealloc);
	p = NGP_HG_Put(p, aAdd8, 3);
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aDec, 3), &c->nInFlight);
	NGP_HG_Put(p, aRet, 1);
	// destructor stub (thiscall: ecx this, flags on the stack, ret 4) -> cdecl (this, flags)
	p = c->aStubDtor;
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aInc, 3), &c->nInFlight);
	p = NGP_HG_Put(p, aPush4, 4);                   // flags
	p = NGP_HG_Put(p, aPushEcx, 1);                 // this
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aCall, 2), &c->pfnDtor);
	p = NGP_HG_Put(p, aAdd8, 3);
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aDec, 3), &c->nInFlight);
	NGP_HG_Put(p, aRet4, 3);
	// pass-through for the destructor stub after shutdown: cdecl (this, flags) -> thiscall original
	p = c->aDtorPass;
	p = NGP_HG_Put(p, aEcxArg, 4);
	p = NGP_HG_Put(p, aPush8, 4);                   // flags
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aCall, 2), &c->pfnOrigDtor);
	NGP_HG_Put(p, aRet, 1);
	// bucket alloc stub (thiscall: ecx this, size on the stack, ret 4) -> cdecl (this, size)
	static const unsigned char aPushC[] = { 0xFF, 0x74, 0x24, 0x0C }, aAddC[] = { 0x83, 0xC4, 0x0C };
	static const unsigned char aRet8[] = { 0xC2, 0x08, 0x00 }, aCallRel[] = { 0xE8 };
	p = c->aStubCryAlloc;
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aInc, 3), &c->nInFlight);
	p = NGP_HG_Put(p, aPush4, 4);                   // size
	p = NGP_HG_Put(p, aPushEcx, 1);                 // this
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aCall, 2), &c->pfnCryAlloc);
	p = NGP_HG_Put(p, aAdd8, 3);
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aDec, 3), &c->nInFlight);
	NGP_HG_Put(p, aRet4, 3);
	// bucket free stub (thiscall: ecx this, p and size on the stack, ret 8) -> cdecl (this, p, size)
	p = c->aStubCryFree;
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aInc, 3), &c->nInFlight);
	p = NGP_HG_Put(p, aPush8, 4);                   // size
	p = NGP_HG_Put(p, aPush8, 4);                   // p (esp moved by 4)
	p = NGP_HG_Put(p, aPushEcx, 1);                 // this
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aCall, 2), &c->pfnCryFree);
	p = NGP_HG_Put(p, aAddC, 3);
	p = NGP_HG_PutAddr(NGP_HG_Put(p, aDec, 3), &c->nInFlight);
	NGP_HG_Put(p, aRet8, 3);
	// pass-throughs for the bucket stubs after shutdown: cdecl -> the thiscall trampolines
	p = c->aCryAllocPass;
	p = NGP_HG_Put(p, aEcxArg, 4);
	p = NGP_HG_Put(p, aPush8, 4);                   // size
	p = NGP_HG_Put(p, aCallRel, 1);
	NGP_HG_PutRel32(p, c->aTrampCryAlloc);
	NGP_HG_Put(p + 4, aRet, 1);
	p = c->aCryFreePass;
	p = NGP_HG_Put(p, aEcxArg, 4);
	p = NGP_HG_Put(p, aPushC, 4);                   // size
	p = NGP_HG_Put(p, aPushC, 4);                   // p (esp moved by 4)
	p = NGP_HG_Put(p, aCallRel, 1);
	NGP_HG_PutRel32(p, c->aTrampCryFree);
	NGP_HG_Put(p + 4, aRet, 1);
	FlushInstructionCache(GetCurrentProcess(), c->aTrampAlloc, sizeof(*c) - NGP_HG_PAGE);
	g_pNGPHGCave = c;
	return true;
}

// A trampoline: the nProlog bytes the entry jump replaces, then a jump back
// to the rest of the function.
static void NGP_HG_MakeTrampoline(unsigned char *pTramp, unsigned char *pEntry, int nProlog)
{
	memcpy(pTramp, pEntry, nProlog);
	pTramp[nProlog] = 0xE9;
	NGP_HG_PutRel32(pTramp + nProlog + 1, pEntry + nProlog);
	FlushInstructionCache(GetCurrentProcess(), pTramp, nProlog + 5);
}

static bool NGP_HG_InstallPool(HMODULE hSys, char *pszInfo, int nInfoSize)
{
	int nA = 0, nD = 0;
	unsigned char *pA = NGP_HG_FindCode(hSys, s_aNGPHGAlloc, sizeof(s_aNGPHGAlloc), s_aNGPHGAllocMask, 2, &nA);
	unsigned char *pD = NGP_HG_FindCode(hSys, s_aNGPHGDealloc, sizeof(s_aNGPHGDealloc), s_aNGPHGDeallocMask, 1, &nD);
	unsigned int nTable = pA ? *(unsigned int *)(pA + NGP_HG_ALLOC_TABLE) : 0;
	if (nA != 1 || nD != 1)
	{
		_snprintf(pszInfo, nInfoSize - 1, "pool off: allocator code found %d / %d times, want 1 / 1", nA, nD);
		return false;
	}
	if (*(unsigned int *)(pD + NGP_HG_DEALLOC_TABLE) != nTable
		|| !NGP_HG_InSection(hSys, nTable, NGP_HG_LISTS * 4, IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE)
		|| !NGP_HG_InSection(hSys, (unsigned int)NGP_HG_RelTarget(pA + 30), 1, IMAGE_SCN_CNT_CODE))
	{
		_snprintf(pszInfo, nInfoSize - 1, "pool off: free-list table not where the allocator code says");
		return false;
	}
	g_pNGPHGAllocEntry = pA;
	g_pNGPHGDeallocEntry = pD;
	s_pNGPHGTable = (volatile unsigned int *)nTable;
	SNGPHGCave *c = g_pNGPHGCave;
	NGP_HG_SetEntry(0, pA, pA, pA + sizeof(s_aNGPHGAlloc), NGP_HG_ALLOC_PROLOG, c->aStubAlloc);
	NGP_HG_SetEntry(1, pD, pD, pD + sizeof(s_aNGPHGDealloc), NGP_HG_DEALLOC_PROLOG, c->aStubDealloc);
	NGP_HG_MakeTrampoline(c->aTrampAlloc, pA, NGP_HG_ALLOC_PROLOG);
	NGP_HG_MakeTrampoline(c->aTrampDealloc, pD, NGP_HG_DEALLOC_PROLOG);
	c->pfnAlloc = (void *)NGP_HG_Alloc;
	c->pfnDealloc = (void *)NGP_HG_Dealloc;
	if (!NGP_HG_PatchEntries(NGP_HG_E_POOL, true))
	{
		_snprintf(pszInfo, nInfoSize - 1, "pool off: could not patch the allocator entries");
		return false;
	}
	_snprintf(pszInfo, nInfoSize - 1, "pool locked (_M_allocate %08X, _M_deallocate %08X, free lists %08X)",
		(unsigned int)pA, (unsigned int)pD, nTable);
	return true;
}

// CryMalloc's PageBucketAllocator: alloc and dealloc found by their code,
// each once, their operands checked (a data word, CRT import slots, helper
// calls into the code), and CryMalloc / CryFree calling them for one object
// in a writable section.
static bool NGP_HG_InstallCry(HMODULE hSys, char *pszInfo, int nInfoSize)
{
	int nA = 0, nF = 0;
	unsigned char *pA = NGP_HG_FindCode(hSys, s_aNGPHGCryAlloc, sizeof(s_aNGPHGCryAlloc), s_aNGPHGCryAllocMask, 4, &nA);
	unsigned char *pF = NGP_HG_FindCode(hSys, s_aNGPHGCryFree, sizeof(s_aNGPHGCryFree), s_aNGPHGCryFreeMask, 2, &nF);
	if (nA != 1 || nF != 1)
	{
		_snprintf(pszInfo, nInfoSize - 1, "CryMalloc off: bucket allocator code found %d / %d times, want 1 / 1", nA, nF);
		return false;
	}
	unsigned int nBiggest = *(unsigned int *)(pA + NGP_HG_CRYALLOC_BIGGEST);
	if (*(unsigned int *)(pA + NGP_HG_CRYALLOC_BIGGEST + 7) != nBiggest
		|| !NGP_HG_InSection(hSys, nBiggest, 4, IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE)
		|| !NGP_HG_InImports(hSys, *(unsigned int *)(pA + NGP_HG_CRYALLOC_MALLOC))
		|| !NGP_HG_InImports(hSys, *(unsigned int *)(pF + NGP_HG_CRYFREE_FREE))
		|| !NGP_HG_InSection(hSys, (unsigned int)NGP_HG_RelTarget(pA + NGP_HG_CRYALLOC_NEWPAGE), 1, IMAGE_SCN_CNT_CODE)
		|| !NGP_HG_InSection(hSys, (unsigned int)NGP_HG_RelTarget(pF + NGP_HG_CRYFREE_FREEPAGE), 1, IMAGE_SCN_CNT_CODE))
	{
		_snprintf(pszInfo, nInfoSize - 1, "CryMalloc off: bucket allocator operands not as expected");
		return false;
	}
	unsigned char *pMalloc = (unsigned char *)GetProcAddress(hSys, "CryMalloc");
	unsigned char *pFree = (unsigned char *)GetProcAddress(hSys, "CryFree");
	unsigned int nObjA = 0, nObjF = 0;
	if (!pMalloc || !pFree
		|| !NGP_HG_InSection(hSys, (unsigned int)pMalloc, NGP_HG_EXPORT_SCAN, IMAGE_SCN_CNT_CODE)
		|| !NGP_HG_InSection(hSys, (unsigned int)pFree, NGP_HG_EXPORT_SCAN, IMAGE_SCN_CNT_CODE)
		|| !NGP_HG_FindThisCall(pMalloc, pA, &nObjA) || !NGP_HG_FindThisCall(pFree, pF, &nObjF) || nObjA != nObjF
		|| !NGP_HG_InSection(hSys, nObjA, NGP_HG_CRY_OBJECT, IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE))
	{
		_snprintf(pszInfo, nInfoSize - 1, "CryMalloc off: CryMalloc / CryFree do not call that allocator");
		return false;
	}
	// No thread may be inside the helpers either (newpage, newpageblocks,
	// putinbuckets, freepage: in v1.4 right below alloc): one there would
	// finish its page work unguarded. The block from the lowest helper to
	// the end of both functions, when it is that compact.
	unsigned char *pNewPage = NGP_HG_RelTarget(pA + NGP_HG_CRYALLOC_NEWPAGE);
	unsigned char *pLo = pNewPage, *pHi = pA + sizeof(s_aNGPHGCryAlloc);
	if (NGP_HG_RelTarget(pF + NGP_HG_CRYFREE_FREEPAGE) < pLo)
		pLo = NGP_HG_RelTarget(pF + NGP_HG_CRYFREE_FREEPAGE);
	if (pF + sizeof(s_aNGPHGCryFree) > pHi)
		pHi = pF + sizeof(s_aNGPHGCryFree);
	for (int i = 0; i + 5 <= NGP_HG_HELPER_SCAN && NGP_HG_InSection(hSys, (unsigned int)pNewPage, i + 5, IMAGE_SCN_CNT_CODE); i++)
		if (pNewPage[i] == 0xE8)
		{
			unsigned char *pCall = NGP_HG_RelTarget(pNewPage + i + 1);
			if (pCall < pLo && pCall + NGP_HG_HELPER_SPAN >= pA)
				pLo = pCall;
		}
	bool bBlock = pLo < pA && pLo < pF && pHi - pLo <= NGP_HG_HELPER_SPAN + NGP_HG_HELPER_SCAN;
	SNGPHGCave *c = g_pNGPHGCave;
	NGP_HG_SetEntry(2, pA, bBlock ? pLo : pA, bBlock ? pHi : pA + sizeof(s_aNGPHGCryAlloc), NGP_HG_CRYALLOC_PROLOG, c->aStubCryAlloc);
	NGP_HG_SetEntry(3, pF, bBlock ? pLo : pF, bBlock ? pHi : pF + sizeof(s_aNGPHGCryFree), NGP_HG_CRYFREE_PROLOG, c->aStubCryFree);
	NGP_HG_MakeTrampoline(c->aTrampCryAlloc, pA, NGP_HG_CRYALLOC_PROLOG);
	NGP_HG_MakeTrampoline(c->aTrampCryFree, pF, NGP_HG_CRYFREE_PROLOG);
	c->pfnCryAlloc = (void *)NGP_HG_CryAlloc;
	c->pfnCryFree = (void *)NGP_HG_CryFree;
	if (!NGP_HG_PatchEntries(NGP_HG_E_CRY, true))
	{
		_snprintf(pszInfo, nInfoSize - 1, "CryMalloc off: could not patch the bucket allocator entries");
		return false;
	}
	g_pfnNGPHGCryMalloc = (NGP_PFNHGCryMalloc)(void *)pMalloc;
	g_pfnNGPHGCryFree = (NGP_PFNHGCryFreeExport)(void *)pFree;
	s_nNGPHGCryObject = nObjA;
	_snprintf(pszInfo, nInfoSize - 1, "CryMalloc locked (bucket alloc %08X, dealloc %08X, buckets %08X)",
		(unsigned int)pA, (unsigned int)pF, nObjA);
	return true;
}

// The vtable of the class whose destructor the signature found, checked:
// slot 0 calls that destructor, slots 1 and 2 read m_bError / m_bFinished.
static void **NGP_HG_FindProxyVtable(HMODULE hSys, char *pszInfo, int nInfoSize)
{
	int nCount = 0;
	unsigned char *pSig = NGP_HG_FindCode(hSys, s_aNGPHGProxyDtor, sizeof(s_aNGPHGProxyDtor),
		s_aNGPHGProxyDtorMask, 1, &nCount);
	if (nCount != 1)
	{
		_snprintf(pszInfo, nInfoSize - 1, "proxy off: stream proxy destructor found %d times, want 1", nCount);
		return NULL;
	}
	unsigned char *pDtor = pSig - NGP_HG_PROXY_PROLOG;
	void **pVt = *(void ***)(pSig + NGP_HG_PROXY_VTABLE);
	unsigned char *pDel = NULL;
	bool bOk = pDtor[0] == 0xB8 && pDtor[5] == 0xE8
		&& NGP_HG_InSection(hSys, (unsigned int)pVt, 3 * sizeof(void *), IMAGE_SCN_MEM_READ)
		&& !NGP_HG_InSection(hSys, (unsigned int)pVt, 3 * sizeof(void *), IMAGE_SCN_CNT_CODE);
	if (bOk)
	{
		pDel = (unsigned char *)pVt[0];
		bOk = NGP_HG_InSection(hSys, (unsigned int)pDel, sizeof(s_aNGPHGDelDtor), IMAGE_SCN_CNT_CODE)
			&& NGP_HG_SigMatch(pDel, s_aNGPHGDelDtor, sizeof(s_aNGPHGDelDtor), s_aNGPHGDelDtorMask, 2)
			&& NGP_HG_RelTarget(pDel + 4) == pDtor
			&& NGP_HG_InSection(hSys, (unsigned int)pVt[1], 4, IMAGE_SCN_CNT_CODE)
			&& NGP_HG_InSection(hSys, (unsigned int)pVt[2], 4, IMAGE_SCN_CNT_CODE)
			&& memcmp(pVt[1], s_aNGPHGIsError, 4) == 0 && memcmp(pVt[2], s_aNGPHGIsFinished, 4) == 0;
	}
	if (!bOk)
	{
		_snprintf(pszInfo, nInfoSize - 1, "proxy off: stream proxy vtable not as expected");
		return NULL;
	}
	return pVt;
}

bool NGP_HG_HookSlot(void **pVt)
{
	SNGPHGCave *c = g_pNGPHGCave;
	g_ppNGPHGProxySlot = &pVt[0];
	g_pNGPHGProxyDtor = pVt[0];
	c->pfnOrigDtor = pVt[0];
	c->pfnDtor = (void *)NGP_HG_ProxyDtor;
	return NGP_HG_WriteSlot(&pVt[0], c->aStubDtor);
}

bool NGP_HeapGuardInstall(char *pszInfo, int nInfoSize)
{
	if (g_nNGPHGState == 0)
	{
		g_nNGPHGState = -1;
		g_nNGPHGMainTid = GetCurrentThreadId();
		InitializeCriticalSection(&s_csNGPHGDefer);
		InitializeCriticalSection(&g_csNGPHGDiag);
		NGP_HG_LoadModules();
		char szPool[160] = "pool off: CrySystem.dll not loaded", szCry[160] = "CryMalloc off", szProxy[128] = "proxy off";
		HMODULE hSys = GetModuleHandleA("CrySystem.dll");
		LARGE_INTEGER nFreq;
		if (QueryPerformanceFrequency(&nFreq) && nFreq.QuadPart > 0)
			s_nNGPHGQpcFreq = nFreq.QuadPart;
		bool bCave = NGP_HG_MakeLock() && NGP_HG_MakeCave();
		if (!bCave)
			strcpy(szPool, "off: no memory or event for the stubs and the lock");
		if (hSys && bCave)
		{
			g_bNGPHGPool = NGP_HG_InstallPool(hSys, szPool, sizeof(szPool));
			g_bNGPHGCry = NGP_HG_InstallCry(hSys, szCry, sizeof(szCry));
			void **pVt = NGP_HG_FindProxyVtable(hSys, szProxy, sizeof(szProxy));
			if (pVt)
			{
				g_bNGPHGProxy = NGP_HG_HookSlot(pVt);
				_snprintf(szProxy, sizeof(szProxy) - 1, g_bNGPHGProxy
					? "stream proxies released off the main thread destroyed on it (vtable %08X)"
					: "proxy off: vtable slot %08X not writable", (unsigned int)pVt);
			}
		}
		szPool[sizeof(szPool) - 1] = szCry[sizeof(szCry) - 1] = szProxy[sizeof(szProxy) - 1] = 0;
		_snprintf(s_szNGPHGInfo, sizeof(s_szNGPHGInfo) - 1, "%s; %s; %s", szPool, szCry, szProxy);
		if (g_bNGPHGPool || g_bNGPHGCry || g_bNGPHGProxy)
			g_nNGPHGState = 1;
	}
	if (pszInfo && nInfoSize > 0)
	{
		strncpy(pszInfo, s_szNGPHGInfo, nInfoSize - 1);
		pszInfo[nInfoSize - 1] = 0;
	}
	return g_bNGPHGPool;
}

void NGP_HeapGuardSetMode(int nGuard, bool bDiag)
{
	g_nNGPHGGuard = nGuard ? 1 : 0;
	if (bDiag && !s_nNGPHGDiag)
		NGP_HG_LoadModules();       // no hook reads the module table while the diagnostics are off
	s_nNGPHGDiag = bDiag ? 1 : 0;
}

void NGP_HeapGuardTick(NGP_HeapGuardLogFn pfnLog)
{
	if (g_nNGPHGState != 1)
		return;
	if (g_bNGPHGProxy)
		NGP_HG_DrainDeferred();
	if (!pfnLog)
		return;
	NGP_HG_LogNews(pfnLog);
	LONG nOverflow = s_nNGPHGProxyOverflow;
	if (nOverflow != s_nNGPHGProxyOverflowLogged)
	{
		char sz[160];
		_snprintf(sz, sizeof(sz) - 1, "[NGP] HEAPGUARD %d stream proxies destroyed off the main thread so far: the deferral queue (%d) was full",
			(int)nOverflow, NGP_HG_DEFER_MAX);
		sz[sizeof(sz) - 1] = 0;
		pfnLog(sz);
		s_nNGPHGProxyOverflowLogged = nOverflow;
	}
}

// Pins CryGame.dll in the process: a thread that still runs one of its hooks
// after the shutdown waited is not left in unmapped code.
static bool NGP_HG_PinModule()
{
	typedef BOOL (WINAPI *PFNGetModuleHandleExA)(DWORD, LPCSTR, HMODULE *);
	PFNGetModuleHandleExA pfn = (PFNGetModuleHandleExA)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetModuleHandleExA");
	HMODULE h = NULL;
	return pfn && pfn(0x00000001 | 0x00000004,  // GET_MODULE_HANDLE_EX_FLAG_PIN | _FROM_ADDRESS
		(LPCSTR)(void *)NGP_HG_PinModule, &h);
}

void NGP_HeapGuardShutdown(NGP_HeapGuardLogFn pfnLog)
{
	if (g_nNGPHGState != 1)
		return;
	g_nNGPHGState = 2;
	SNGPHGCave *c = g_pNGPHGCave;
	// Whatever still enters a stub runs the original code from now on
	// (interlocked: full fences before the counter is read below).
	InterlockedExchange((LONG volatile *)&c->pfnAlloc, (LONG)c->aTrampAlloc);
	InterlockedExchange((LONG volatile *)&c->pfnDealloc, (LONG)c->aTrampDealloc);
	InterlockedExchange((LONG volatile *)&c->pfnDtor, (LONG)c->aDtorPass);
	InterlockedExchange((LONG volatile *)&c->pfnCryAlloc, (LONG)c->aCryAllocPass);
	InterlockedExchange((LONG volatile *)&c->pfnCryFree, (LONG)c->aCryFreePass);
	unsigned int nEntries = (g_bNGPHGPool ? NGP_HG_E_POOL : 0) | (g_bNGPHGCry ? NGP_HG_E_CRY : 0);
	bool bEntries = !nEntries || NGP_HG_PatchEntries(nEntries, false);
	bool bSlot = !g_bNGPHGProxy || NGP_HG_WriteSlot(g_ppNGPHGProxySlot, g_pNGPHGProxyDtor);
	int nWaited = 0;
	while (c->nInFlight != 0 && nWaited < NGP_HG_WAIT_MS)
	{
		Sleep(1);
		nWaited++;
	}
	int nFreed = g_bNGPHGProxy ? NGP_HG_DrainDeferred() : 0;
	int nInside = (int)c->nInFlight;
	bool bPinned = nInside != 0 && NGP_HG_PinModule();
	if (pfnLog)
	{
		char sz[320];
		_snprintf(sz, sizeof(sz) - 1, "[NGP] HEAPGUARD removed: allocator entries %s, proxy slot %s, %d deferred proxies destroyed, %d thread(s) still inside after %d ms%s",
			bEntries ? "restored" : "left on the stubs (they call the original code)",
			bSlot ? "restored" : "left on the stub (it calls the destructor)", nFreed, nInside, nWaited,
			nInside == 0 ? "" : (bPinned ? "; CryGame.dll pinned" : "; CryGame.dll could not be pinned"));
		sz[sizeof(sz) - 1] = 0;
		pfnLog(sz);
	}
}

void NGP_HeapGuardGetStats(NGPHeapGuardStats *p)
{
	memset(p, 0, sizeof(*p));
	p->bPool = g_bNGPHGPool && g_nNGPHGState == 1;
	p->bCryMalloc = g_bNGPHGCry && g_nNGPHGState == 1;
	p->bProxy = g_bNGPHGProxy && g_nNGPHGState == 1;
	p->nGuard = g_nNGPHGGuard;
	p->bDiag = s_nNGPHGDiag;
	p->nMainTid = g_nNGPHGMainTid;
	p->nTable = (unsigned int)s_pNGPHGTable;
	p->nCryBuckets = s_nNGPHGCryObject;
	p->fCalls = (double)(unsigned long)g_nNGPHGCalls;
	p->nOffMainAlloc = g_nNGPHGOffMainAlloc;
	p->nOffMainFree = g_nNGPHGOffMainFree;
	p->nOffMainCryAlloc = g_nNGPHGOffMainCryAlloc;
	p->nOffMainCryFree = g_nNGPHGOffMainCryFree;
	p->nLockContended = s_nNGPHGLockContended;
	p->nLockBlocked = s_nNGPHGLockBlocked;
	p->nLockSteals = s_nNGPHGLockSteals;
	p->nLockMaxWaitUs = s_nNGPHGLockMaxWaitUs;
	p->nOverlaps = g_nNGPHGOverlaps;
	p->nSites = g_nNGPHGSites;
	p->nDoubleFrees = g_nNGPHGDoubleFrees;
	p->nDoubleFreeSkips = g_nNGPHGDoubleFreeSkips;
	p->nProxyDeferred = s_nNGPHGProxyDeferred;
	p->nProxyFreedMain = s_nNGPHGProxyFreedMain;
	p->nProxyOffMain = s_nNGPHGProxyOffMain;
	p->nProxyOverflow = s_nNGPHGProxyOverflow;
	p->nProxyPending = s_nNGPHGDefer;
	p->nInFlight = g_pNGPHGCave ? g_pNGPHGCave->nInFlight : 0;
}

bool NGP_HeapGuardLockPool()
{
	if (!g_bNGPHGPool || g_nNGPHGState != 1 || !g_nNGPHGGuard)
		return false;
	NGP_HG_Lock();
	return true;
}

void NGP_HeapGuardUnlockPool(bool bLocked)
{
	if (bLocked)
		NGP_HG_Unlock();
}
