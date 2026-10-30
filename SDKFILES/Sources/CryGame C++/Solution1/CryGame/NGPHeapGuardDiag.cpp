//////////////////////////////////////////////////////////////////////
// [NGP] Heap guard diagnostics (-DEVMODE): pool calls from other threads
// with their call sites and stacks, overlaps, recent frees and double
// frees, and the log lines about them (written by the main thread only).
// See NGPHeapGuard.h and CRYGAME_DLL_SPEC.md section 51.
//////////////////////////////////////////////////////////////////////

#include "NGPHeapGuardInt.h"     // windows.h first
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

//////////////////////////////////////////////////////////////////////
// Diagnostics (-DEVMODE): which threads use the pool, from where, and
// whether two of them are inside it at once.

struct SNGPHGModule
{
	unsigned int nBase, nEnd;       // the image
	unsigned int nCodeLo, nCodeHi;  // its code sections
	char szName[28];
};
static SNGPHGModule s_aNGPHGMods[NGP_HG_MODULES];
static int s_nNGPHGMods = 0;

struct SNGPHGSite
{
	unsigned int nSite;             // the pool call's return address
	unsigned int aKey[NGP_HG_SITE_KEY];     // CryMalloc kinds: the first return addresses of the stack
	int nKey;
	int nKind;
	DWORD nTid;                     // the first thread seen there
	LONG nCount;
	int nStack;
	unsigned int aStack[NGP_HG_STACK];
	bool bLogged;
};
static SNGPHGSite s_aNGPHGSites[NGP_HG_SITES];
int g_nNGPHGSites = 0;
static int s_anNGPHGFamilySites[2];         // pool, CryMalloc: each may fill half the table

struct SNGPHGFree { unsigned int p, nTid, nSite; };
static SNGPHGFree s_aNGPHGRecent[NGP_HG_LISTS][NGP_HG_RECENT];
static volatile LONG s_anNGPHGRecent[NGP_HG_LISTS];

struct SNGPHGEvent
{
	unsigned int p, n, nTid;
	bool bSkipped, bPrev;
	bool bStaged;                       // made on purpose by NGP_HeapGuardDoubleFreeTest
	unsigned int nPrevTid, nPrevSite;   // the last free of the block before (diagnostics)
	int nStack;
	unsigned int aStack[NGP_HG_STACK];
};
static SNGPHGEvent s_aNGPHGEvents[NGP_HG_EVENTS];
static int s_nNGPHGEventsSeen = 0, s_nNGPHGEventsLogged = 0;
volatile DWORD g_nNGPHGStagedTid = 0;  // the thread inside NGP_HeapGuardDoubleFreeTest

// Main thread, while no hook reads the table (diagnostics off).
void NGP_HG_LoadModules()
{
	HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
	if (h == INVALID_HANDLE_VALUE)
		return;
	int n = 0;
	MODULEENTRY32 me;
	me.dwSize = sizeof(me);
	for (BOOL ok = Module32First(h, &me); ok && n < NGP_HG_MODULES; ok = Module32Next(h, &me))
	{
		SNGPHGModule &m = s_aNGPHGMods[n];
		m.nBase = (unsigned int)me.modBaseAddr;
		m.nEnd = m.nBase + me.modBaseSize;
		m.nCodeLo = m.nEnd;
		m.nCodeHi = m.nBase;
		const IMAGE_NT_HEADERS *pNt = (const IMAGE_NT_HEADERS *)(me.modBaseAddr + ((const IMAGE_DOS_HEADER *)me.modBaseAddr)->e_lfanew);
		const IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
		for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
		{
			if (!(pSec->Characteristics & (IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE)))
				continue;
			unsigned int nLo = m.nBase + pSec->VirtualAddress, nHi = nLo + pSec->Misc.VirtualSize;
			if (nLo < m.nCodeLo)
				m.nCodeLo = nLo;
			if (nHi > m.nCodeHi)
				m.nCodeHi = nHi;
		}
		lstrcpynA(m.szName, me.szModule, sizeof(m.szName));
		n++;
	}
	CloseHandle(h);
	s_nNGPHGMods = n;
}

static int NGP_HG_ModuleOf(unsigned int a)
{
	for (int i = 0; i < s_nNGPHGMods; i++)
		if (a >= s_aNGPHGMods[i].nBase && a < s_aNGPHGMods[i].nEnd)
			return i;
	return -1;
}

// a points into a module's code right after a call instruction: a return
// address, not a code pointer kept in a local.
static bool NGP_HG_IsReturnAddress(unsigned int a)
{
	int i = NGP_HG_ModuleOf(a);
	if (i < 0 || a < s_aNGPHGMods[i].nCodeLo + 7 || a > s_aNGPHGMods[i].nCodeHi)
		return false;
	const unsigned char *p = (const unsigned char *)a;
	return p[-5] == 0xE8                                                // call rel32
		|| (p[-2] == 0xFF && (p[-1] & 0xF8) == 0xD0)                    // call reg
		|| (p[-2] == 0xFF && (p[-1] & 0xF8) == 0x10 && (p[-1] & 7) != 4 && (p[-1] & 7) != 5)   // call [reg]
		|| (p[-3] == 0xFF && (p[-2] & 0xF8) == 0x50 && (p[-2] & 7) != 4)    // call [reg+disp8]
		|| (p[-4] == 0xFF && p[-3] == 0x54)                             // call [reg+reg+disp8]
		|| (p[-6] == 0xFF && ((p[-5] & 0xF8) == 0x90 || p[-5] == 0x15)) // call [reg+disp32], call [abs]
		|| (p[-7] == 0xFF && p[-6] == 0x94);                            // call [reg+reg+disp32]
}

static const unsigned int *NGP_HG_StackBase()
{
	NT_TIB *pTib;
	__asm
	{
		mov eax, fs:[18h]
		mov pTib, eax
	}
	return (const unsigned int *)pTib->StackBase;
}

// Return-address candidates from pFrom up (values right after a call in a
// module's code; frames without frame pointers cannot be walked, so stale
// ones show up too), the newest first; pFrom[0] is the pool call's own.
static int NGP_HG_ScanStack(const unsigned int *pFrom, unsigned int *aOut, int nMax)
{
	const unsigned int *pEnd = NGP_HG_StackBase();
	volatile int n = 0;
	if (nMax > 0 && pFrom < pEnd)
		aOut[n++] = pFrom[0];
	// Callers hold the pool lock: a fault here (a code range with a gap)
	// must not leave it held. What was found stays.
	__try
	{
		for (int i = 1; i < NGP_HG_SCAN_DWORDS && pFrom + i < pEnd && n < nMax; i++)
			if (NGP_HG_IsReturnAddress(pFrom[i]))
				aOut[n++] = pFrom[i];
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
	return n;
}

static bool NGP_HG_SameSite(const SNGPHGSite &s, int nKind, unsigned int nSite, const unsigned int *aKey, int nKey)
{
	if (s.nKind != nKind || s.nSite != nSite || s.nKey != nKey)
		return false;
	for (int k = 0; k < nKey; k++)
		if (s.aKey[k] != aKey[k])
			return false;
	return true;
}

// A pool call site is its return address. CryMalloc's buckets are called
// from CryMalloc / CryFree only, so their sites are told apart by the first
// return-address candidate above as well (CryMalloc's caller, or a stale
// value in its frame: one real site can make a few keys, hence the quota).
static void NGP_HG_RecordSite(int nKind, const unsigned int *pEntry, DWORD nTid)
{
	int nFamily = nKind >= NGP_HG_KIND_CRYMALLOC ? 1 : 0;
	unsigned int nSite = pEntry[0];
	unsigned int aKey[NGP_HG_SITE_KEY];
	int nKey = nKind >= NGP_HG_KIND_CRYMALLOC ? NGP_HG_ScanStack(pEntry, aKey, NGP_HG_SITE_KEY) : 0;
	EnterCriticalSection(&g_csNGPHGDiag);
	int i = 0;
	while (i < g_nNGPHGSites && !NGP_HG_SameSite(s_aNGPHGSites[i], nKind, nSite, aKey, nKey))
		i++;
	if (i < g_nNGPHGSites)
		s_aNGPHGSites[i].nCount++;
	else if (i < NGP_HG_SITES && s_anNGPHGFamilySites[nFamily] < NGP_HG_SITES / 2)
	{
		s_anNGPHGFamilySites[nFamily]++;
		SNGPHGSite &s = s_aNGPHGSites[i];
		s.nSite = nSite;
		memcpy(s.aKey, aKey, nKey * sizeof(unsigned int));
		s.nKey = nKey;
		s.nKind = nKind;
		s.nTid = nTid;
		s.nCount = 1;
		s.nStack = NGP_HG_ScanStack(pEntry, s.aStack, NGP_HG_STACK);
		s.bLogged = false;
		g_nNGPHGSites++;
	}
	LeaveCriticalSection(&g_csNGPHGDiag);
}

// At every pool call while the diagnostics are on; the hook decrements
// g_nNGPHGInside when the call is done.
void NGP_HG_DiagEnter(int nKind, const unsigned int *pEntry)
{
	DWORD nTid = GetCurrentThreadId();
	InterlockedIncrement(&g_nNGPHGCalls);
	// Another thread inside the pool right now (the same thread nested is not).
	if (InterlockedIncrement(&g_nNGPHGInside) > 1 && (DWORD)g_nNGPHGInsideTid != nTid)
		InterlockedIncrement(&g_nNGPHGOverlaps);
	g_nNGPHGInsideTid = (LONG)nTid;
	if (nTid == g_nNGPHGMainTid)
		return;
	static volatile LONG *const s_apCounters[4] = { &g_nNGPHGOffMainAlloc, &g_nNGPHGOffMainFree,
		&g_nNGPHGOffMainCryAlloc, &g_nNGPHGOffMainCryFree };
	InterlockedIncrement(s_apCounters[nKind & 3]);
	NGP_HG_RecordSite(nKind, pEntry, nTid);
}

void NGP_HG_RecordFree(unsigned int nList, unsigned int p, const unsigned int *pEntry)
{
	LONG i = InterlockedIncrement(&s_anNGPHGRecent[nList]) & (NGP_HG_RECENT - 1);
	SNGPHGFree &f = s_aNGPHGRecent[nList][i];
	f.p = p;
	f.nTid = GetCurrentThreadId();
	f.nSite = pEntry[0];
}

// A free of p while p heads its list: p is already free.
void NGP_HG_OnDoubleFree(unsigned int p, unsigned int n, const unsigned int *pEntry, bool bSkip, bool bDiag)
{
	InterlockedIncrement(&g_nNGPHGDoubleFrees);
	if (bSkip)
		InterlockedIncrement(&g_nNGPHGDoubleFreeSkips);
	unsigned int nList = (n - 1) >> 3;
	EnterCriticalSection(&g_csNGPHGDiag);
	SNGPHGEvent &e = s_aNGPHGEvents[s_nNGPHGEventsSeen % NGP_HG_EVENTS];
	e.p = p;
	e.n = n;
	e.nTid = GetCurrentThreadId();
	e.bSkipped = bSkip;
	e.bStaged = e.nTid == g_nNGPHGStagedTid;
	e.bPrev = false;
	e.aStack[0] = pEntry[0];
	e.nStack = bDiag ? NGP_HG_ScanStack(pEntry, e.aStack, NGP_HG_STACK) : 1;
	if (bDiag)
	{
		LONG nLast = s_anNGPHGRecent[nList];
		for (int k = 0; k < NGP_HG_RECENT && !e.bPrev; k++)
		{
			const SNGPHGFree &f = s_aNGPHGRecent[nList][(nLast - k) & (NGP_HG_RECENT - 1)];
			if (f.p == p)
			{
				e.bPrev = true;
				e.nPrevTid = f.nTid;
				e.nPrevSite = f.nSite;
			}
		}
	}
	s_nNGPHGEventsSeen++;
	LeaveCriticalSection(&g_csNGPHGDiag);
}

//////////////////////////////////////////////////////////////////////
// Log lines (main thread).

static void NGP_HG_Where(unsigned int a, char *psz, int nSize)
{
	int i = NGP_HG_ModuleOf(a);
	if (i >= 0)
		_snprintf(psz, nSize - 1, "%s+0x%X", s_aNGPHGMods[i].szName, a - s_aNGPHGMods[i].nBase);
	else
		_snprintf(psz, nSize - 1, "%08X", a);
	psz[nSize - 1] = 0;
}

static void NGP_HG_AppendStack(char *psz, int nSize, const unsigned int *aStack, int nStack)
{
	for (int i = 0; i < nStack; i++)
	{
		char szWhere[64];
		NGP_HG_Where(aStack[i], szWhere, sizeof(szWhere));
		int nLen = (int)strlen(psz);
		if (nLen + (int)strlen(szWhere) + 5 >= nSize)
			break;
		_snprintf(psz + nLen, nSize - nLen - 1, "%s%s", i ? " <- " : "", szWhere);
	}
	psz[nSize - 1] = 0;
}

void NGP_HG_LogNews(NGP_HeapGuardLogFn pfnLog)
{
	SNGPHGSite aSites[NGP_HG_LOG_LINES];
	SNGPHGEvent aEvents[NGP_HG_EVENTS];
	int nSites = 0, nEvents = 0, nLost = 0;
	EnterCriticalSection(&g_csNGPHGDiag);
	for (int i = 0; i < g_nNGPHGSites && nSites < NGP_HG_LOG_LINES; i++)
		if (!s_aNGPHGSites[i].bLogged)
		{
			s_aNGPHGSites[i].bLogged = true;
			aSites[nSites++] = s_aNGPHGSites[i];
		}
	if (s_nNGPHGEventsSeen - s_nNGPHGEventsLogged > NGP_HG_EVENTS)
	{
		nLost = s_nNGPHGEventsSeen - s_nNGPHGEventsLogged - NGP_HG_EVENTS;
		s_nNGPHGEventsLogged = s_nNGPHGEventsSeen - NGP_HG_EVENTS;
	}
	for (; s_nNGPHGEventsLogged < s_nNGPHGEventsSeen; s_nNGPHGEventsLogged++)
		aEvents[nEvents++] = s_aNGPHGEvents[s_nNGPHGEventsLogged % NGP_HG_EVENTS];
	LeaveCriticalSection(&g_csNGPHGDiag);

	static const char *const s_apszKinds[4] = { "pool allocation", "pool free", "CryMalloc allocation", "CryMalloc free" };
	char sz[1024];
	for (int i = 0; i < nSites; i++)
	{
		_snprintf(sz, sizeof(sz) - 1, "[NGP] HEAPGUARD off-main %s, thread %u: ",
			s_apszKinds[aSites[i].nKind & 3], (unsigned int)aSites[i].nTid);
		sz[sizeof(sz) - 1] = 0;
		NGP_HG_AppendStack(sz, sizeof(sz), aSites[i].aStack, aSites[i].nStack);
		pfnLog(sz);
	}
	if (nLost)
	{
		_snprintf(sz, sizeof(sz) - 1, "[NGP] HEAPGUARD %d more double frees not listed", nLost);
		sz[sizeof(sz) - 1] = 0;
		pfnLog(sz);
	}
	for (int i = 0; i < nEvents; i++)
	{
		const SNGPHGEvent &e = aEvents[i];
		char szPrev[96] = "not recorded";
		if (e.bPrev)
		{
			char szWhere[64];
			NGP_HG_Where(e.nPrevSite, szWhere, sizeof(szWhere));
			_snprintf(szPrev, sizeof(szPrev) - 1, "thread %u at %s", e.nPrevTid, szWhere);
			szPrev[sizeof(szPrev) - 1] = 0;
		}
		_snprintf(sz, sizeof(sz) - 1, "[NGP] HEAPGUARD double free %s%s: block %08X (%u bytes) freed again while it heads its free list; previous free: %s; thread %u: ",
			e.bSkipped ? "skipped" : "NOT skipped (guard off)", e.bStaged ? " (staged by a test)" : "", e.p, e.n, szPrev, e.nTid);
		sz[sizeof(sz) - 1] = 0;
		NGP_HG_AppendStack(sz, sizeof(sz), e.aStack, e.nStack);
		pfnLog(sz);
	}
}
