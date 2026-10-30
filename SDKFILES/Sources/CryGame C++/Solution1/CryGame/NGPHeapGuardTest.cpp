//////////////////////////////////////////////////////////////////////
// [NGP] Heap guard test helpers: the -DEVMODE bindings of the autotest
// "heapguard" and the desktop check (tools/heap_guard_check.py). See
// NGPHeapGuard.h and CRYGAME_DLL_SPEC.md section 51.
//////////////////////////////////////////////////////////////////////

#include "NGPHeapGuardInt.h"
#include <string.h>

//////////////////////////////////////////////////////////////////////
// Test helpers.

struct SNGPHGHammerArg
{
	int nIndex;
	int nWhat;                  // NGP_HG_HAMMER_POOL / _CRYMALLOC
	DWORD nEnd;
	LONG nOps, nBad;
};

static const unsigned int s_anNGPHGHammerSizes[8] = { 8, 16, 24, 32, 8, 48, 64, 128 };
// CryMalloc adds a 4-byte size word: up to 1020 bytes stay in its buckets.
static const unsigned int s_anNGPHGCryHammerSizes[8] = { 12, 40, 100, 260, 8, 500, 64, 1020 };

static void *NGP_HG_HammerAlloc(int nWhat, unsigned int n)
{
	if (nWhat == NGP_HG_HAMMER_CRYMALLOC)
		return g_pfnNGPHGCryMalloc(n);
	return ((NGP_PFNHGAlloc)(void *)g_pNGPHGAllocEntry)(n);
}

static void NGP_HG_HammerFree(int nWhat, void *p, unsigned int n)
{
	if (nWhat == NGP_HG_HAMMER_CRYMALLOC)
		g_pfnNGPHGCryFree(p);
	else
		((NGP_PFNHGDealloc)(void *)g_pNGPHGDeallocEntry)(p, n);
}

static void NGP_HG_HammerLoop(SNGPHGHammerArg *a)
{
	const unsigned int *anSizes = a->nWhat == NGP_HG_HAMMER_CRYMALLOC ? s_anNGPHGCryHammerSizes : s_anNGPHGHammerSizes;
	unsigned int i = 0;
	while ((int)(GetTickCount() - a->nEnd) < 0)
	{
		unsigned int n = anSizes[(i + a->nIndex) & 7];
		unsigned int nTag = 0x4E470000 | ((unsigned int)a->nIndex << 12) | (i & 0xFFF);
		volatile unsigned int *p = (volatile unsigned int *)NGP_HG_HammerAlloc(a->nWhat, n);
		unsigned int k;
		for (k = 0; k < n / 4; k++)
			p[k] = nTag;
		for (volatile int nSpin = 0; nSpin < 16; nSpin++)
			;
		bool bWhole = true;
		for (k = 0; k < n / 4; k++)
			bWhole = bWhole && p[k] == nTag;
		if (bWhole)
			NGP_HG_HammerFree(a->nWhat, (void *)p, n);
		else
			a->nBad++;              // two owners: leaked, not freed again
		a->nOps++;
		i++;
	}
}

static DWORD WINAPI NGP_HG_HammerProc(LPVOID pv)
{
	SNGPHGHammerArg *a = (SNGPHGHammerArg *)pv;
	__try
	{
		NGP_HG_HammerLoop(a);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		a->nBad++;                  // a broken list handed out garbage
	}
	return 0;
}

bool NGP_HeapGuardHammer(int nWhat, int nThreads, int nMs, NGPHeapGuardHammer *pOut)
{
	memset(pOut, 0, sizeof(*pOut));
	if (g_nNGPHGState != 1 || (nWhat == NGP_HG_HAMMER_CRYMALLOC ? !g_bNGPHGCry : !g_bNGPHGPool))
		return false;
	if (nThreads < 1)
		nThreads = 1;
	if (nThreads > NGP_HG_HAMMER_MAX)
		nThreads = NGP_HG_HAMMER_MAX;
	// Not on the stack: a thread stuck in a damaged list (unguarded runs)
	// keeps writing its counters after we give up on it.
	SNGPHGHammerArg *aArgs = (SNGPHGHammerArg *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		NGP_HG_HAMMER_MAX * sizeof(SNGPHGHammerArg));
	if (!aArgs)
		return false;
	HANDLE ah[NGP_HG_HAMMER_MAX];
	LONG nOverlaps0 = g_nNGPHGOverlaps;
	DWORD nEnd = GetTickCount() + (DWORD)nMs;
	int n = 0;
	for (int i = 0; i < nThreads; i++)
	{
		aArgs[n].nIndex = i + 1;
		aArgs[n].nWhat = nWhat;
		aArgs[n].nEnd = nEnd;
		DWORD nTid = 0;
		ah[n] = CreateThread(NULL, 0, NGP_HG_HammerProc, &aArgs[n], 0, &nTid);
		if (ah[n])
			n++;
	}
	int nStuck = 0;
	WaitForMultipleObjects(n, ah, TRUE, (DWORD)nMs + NGP_HG_HAMMER_GRACE_MS);
	for (int i = 0; i < n; i++)
	{
		if (WaitForSingleObject(ah[i], 0) != WAIT_OBJECT_0)
			nStuck++;               // looping in a damaged list: counted bad, left running
		CloseHandle(ah[i]);
		pOut->nOps += aArgs[i].nOps;
		pOut->nBad += aArgs[i].nBad;
	}
	pOut->nBad += nStuck;
	pOut->nOverlaps = g_nNGPHGOverlaps - nOverlaps0;
	if (!nStuck)
		HeapFree(GetProcessHeap(), 0, aArgs);
	return n > 0;
}

int NGP_HeapGuardDoubleFreeTest(int nBytes)
{
	if (!g_bNGPHGPool || g_nNGPHGState != 1 || nBytes < 1 || nBytes > NGP_HG_MAX_BYTES)
		return -1;
	LONG nBefore = g_nNGPHGDoubleFreeSkips;
	bool bHold = g_nNGPHGGuard != 0;
	if (bHold)
		NGP_HG_Lock();          // no other thread between the two frees
	g_nNGPHGStagedTid = GetCurrentThreadId();   // its log line says so: the autotest runner fails on the others
	void *p = ((NGP_PFNHGAlloc)(void *)g_pNGPHGAllocEntry)((size_t)nBytes);
	((NGP_PFNHGDealloc)(void *)g_pNGPHGDeallocEntry)(p, (size_t)nBytes);
	((NGP_PFNHGDealloc)(void *)g_pNGPHGDeallocEntry)(p, (size_t)nBytes);
	g_nNGPHGStagedTid = 0;
	if (bHold)
		NGP_HG_Unlock();
	return (int)(g_nNGPHGDoubleFreeSkips - nBefore);
}

struct SNGPHGRun { void (*pfn)(void *); void *pArg; };

static DWORD WINAPI NGP_HG_RunProc(LPVOID pv)
{
	SNGPHGRun *r = (SNGPHGRun *)pv;
	r->pfn(r->pArg);
	return 0;
}

unsigned int NGP_HeapGuardRunOnThread(void (*pfn)(void *), void *pArg)
{
	SNGPHGRun r;
	r.pfn = pfn;
	r.pArg = pArg;
	DWORD nTid = 0;
	HANDLE h = CreateThread(NULL, 0, NGP_HG_RunProc, &r, 0, &nTid);
	if (!h)
		return 0;
	WaitForSingleObject(h, INFINITE);
	CloseHandle(h);
	return nTid;
}

bool NGP_HeapGuardHookVtableForTest(void **pVtable)
{
	if (g_nNGPHGState != 1 || !g_pNGPHGCave)
		return false;
	if (g_bNGPHGProxy)
		NGP_HG_WriteSlot(g_ppNGPHGProxySlot, g_pNGPHGProxyDtor);
	g_bNGPHGProxy = NGP_HG_HookSlot(pVtable);
	return g_bNGPHGProxy;
}
