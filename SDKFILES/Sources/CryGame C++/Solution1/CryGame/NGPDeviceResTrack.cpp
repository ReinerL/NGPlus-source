//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch: the default-pool resources alive. Every one
// must be released before a device Reset; when a Reset fails the watch
// logs which are left, grouped by type and creator (NGPDeviceWatch.h).
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <d3d9.h>
#include "NGPDeviceWatchInt.h"

static const char *s_aResName[NGP_RES_TYPES] =
{
	"texture", "volume texture", "cube texture", "vertex buffer", "index buffer",
	"render target", "depth surface", "offscreen surface", "swap chain",
	"state block", "query", "moved vertex buffer"
};

//////////////////////////////////////////////////////////////////////
// Tracked resources: an open-addressing hash set keyed by the object.

#define NGP_RES_CHAIN 4
struct NGP_Res
{
	void *pObj;          // NULL: empty slot
	void *pCreator;      // return address of the create call
	int nType;
	unsigned int nInfo;  // width << 16 | height, or a buffer's length
	void *aChain[NGP_RES_CHAIN];  // return-address candidates further up (vertex buffers)
};

#define NGP_RES_SLOTS 32768  // power of two
static NGP_Res s_aRes[NGP_RES_SLOTS];
static int s_nRes = 0;
static int s_aResAlive[NGP_RES_TYPES];  // s_nRes by type
static int s_nResDropped = 0;  // not tracked: the set was full
static CRITICAL_SECTION s_csRes;
static bool s_bResInit = false;
static bool s_bUnhooked = false;  // the watch shut down: no new Release hooks

static int s_nTrace = -1;  // -1: NGP_RES_TRACE not read yet

bool NGP_ResTraceOn()
{
	if (s_nTrace < 0)
	{
		char sz[8];
		DWORD n = GetEnvironmentVariableA("NGP_RES_TRACE", sz, sizeof(sz));
		s_nTrace = (n && n < sizeof(sz) && sz[0] == '1') ? 1 : 0;
		if (s_nTrace)
			NGP_WatchLog("tracing dynamic default-pool vertex buffers (NGP_RES_TRACE=1)");
	}
	return s_nTrace != 0;
}

static void NGP_ChainText(void **aChain, char *pszOut, int nSize)
{
	int n = 0;
	pszOut[0] = 0;
	for (int c = 0; c < NGP_RES_CHAIN && aChain[c]; c++)
	{
		char szAddr[96];
		NGP_AddrName(aChain[c], szAddr, sizeof(szAddr));
		n += _snprintf(pszOut + n, nSize - 1 - n, "%s%s", c ? " <- " : "", szAddr);
		if (n >= nSize - 1)
			break;
	}
	pszOut[nSize - 1] = 0;
}

void NGP_ResTrackInit()
{
	if (s_bResInit)
		return;
	InitializeCriticalSection(&s_csRes);
	s_bResInit = true;
}

static unsigned int NGP_Slot(void *p)
{
	unsigned int h = (unsigned int)p;
	h ^= h >> 16;
	h *= 0x45D9F3B;
	h ^= h >> 16;
	return h & (NGP_RES_SLOTS - 1);
}

static void NGP_ResAdd(void *pObj, int nType, void *pCreator, unsigned int nInfo, void **aChain)
{
	EnterCriticalSection(&s_csRes);
	if (s_nRes >= NGP_RES_SLOTS * 3 / 4)
		s_nResDropped++;
	else
	{
		unsigned int i = NGP_Slot(pObj);
		while (s_aRes[i].pObj && s_aRes[i].pObj != pObj)
			i = (i + 1) & (NGP_RES_SLOTS - 1);
		if (!s_aRes[i].pObj)
			s_nRes++;
		else
			s_aResAlive[NGP_RES_TYPE(s_aRes[i].nType)]--;  // an address reused without its Release seen
		s_aResAlive[NGP_RES_TYPE(nType)]++;
		s_aRes[i].pObj = pObj;
		s_aRes[i].pCreator = pCreator;
		s_aRes[i].nType = nType;
		s_aRes[i].nInfo = nInfo;
		for (int c = 0; c < NGP_RES_CHAIN; c++)
			s_aRes[i].aChain[c] = aChain ? aChain[c] : NULL;
	}
	LeaveCriticalSection(&s_csRes);
	if ((nType & NGP_RES_TRACED) && aChain)
	{
		char szFrom[96], szChain[400];
		NGP_AddrName(pCreator, szFrom, sizeof(szFrom));
		NGP_ChainText(aChain, szChain, sizeof(szChain));
		NGP_WatchLog("+dynVB %p %u bytes from %s; callers %s", pObj, nInfo, szFrom, szChain);
	}
}

// Linear-probing delete without tombstones (Knuth, algorithm R).
static void NGP_ResRemoved(const NGP_Res &res)
{
	if (!(res.nType & NGP_RES_TRACED))
		return;
	char szFrom[96];
	NGP_AddrName(res.pCreator, szFrom, sizeof(szFrom));
	NGP_WatchLog("-dynVB %p %u bytes from %s", res.pObj, res.nInfo, szFrom);
}

static void NGP_ResRemove(void *pObj)
{
	EnterCriticalSection(&s_csRes);
	unsigned int i = NGP_Slot(pObj);
	while (s_aRes[i].pObj && s_aRes[i].pObj != pObj)
		i = (i + 1) & (NGP_RES_SLOTS - 1);
	if (s_aRes[i].pObj)
	{
		NGP_Res removed = s_aRes[i];
		s_nRes--;
		s_aResAlive[NGP_RES_TYPE(removed.nType)]--;
		unsigned int j = i;
		for (;;)
		{
			s_aRes[i].pObj = NULL;
			for (;;)
			{
				j = (j + 1) & (NGP_RES_SLOTS - 1);
				if (!s_aRes[j].pObj)
				{
					LeaveCriticalSection(&s_csRes);
					NGP_ResRemoved(removed);
					return;
				}
				unsigned int k = NGP_Slot(s_aRes[j].pObj);
				// keep s_aRes[j] where it is when its home k lies cyclically in (i, j]
				if ((i <= j) ? ((i < k) && (k <= j)) : ((i < k) || (k <= j)))
					continue;
				break;
			}
			s_aRes[i] = s_aRes[j];
			i = j;
		}
	}
	LeaveCriticalSection(&s_csRes);
}

bool NGP_ResTrackedAs(void *pObj, int nType, unsigned int *pnInfo)
{
	if (!pObj || !s_bResInit)
		return false;
	bool bFound = false;
	EnterCriticalSection(&s_csRes);
	unsigned int i = NGP_Slot(pObj);
	while (s_aRes[i].pObj && s_aRes[i].pObj != pObj)
		i = (i + 1) & (NGP_RES_SLOTS - 1);
	if (s_aRes[i].pObj && NGP_RES_TYPE(s_aRes[i].nType) == nType)
	{
		bFound = true;
		if (pnInfo)
			*pnInfo = s_aRes[i].nInfo;
	}
	LeaveCriticalSection(&s_csRes);
	return bFound;
}

void NGP_ResTrackClear()
{
	EnterCriticalSection(&s_csRes);
	memset(s_aRes, 0, sizeof(s_aRes));
	memset(s_aResAlive, 0, sizeof(s_aResAlive));
	s_nRes = 0;
	s_nResDropped = 0;
	LeaveCriticalSection(&s_csRes);
}

int NGP_ResAlive(int nType)
{
	if (!s_bResInit || nType < 0 || nType >= NGP_RES_TYPES)
		return 0;
	EnterCriticalSection(&s_csRes);
	int n = s_aResAlive[nType];
	LeaveCriticalSection(&s_csRes);
	return n;
}

//////////////////////////////////////////////////////////////////////
// Release of every interface a tracked resource has: one hook, the original
// looked up by the object's vtable.

typedef ULONG (STDMETHODCALLTYPE *NGP_PFN_RELEASE)(IUnknown *);

struct NGP_ReleaseHook { void **pVtbl; NGP_PFN_RELEASE pfnOrig; };
#define NGP_RELEASE_HOOKS 32
static NGP_ReleaseHook s_aRelease[NGP_RELEASE_HOOKS];
static LONG s_nRelease = 0;

static NGP_PFN_RELEASE NGP_FindRelease(void **pVtbl)
{
	for (int i = 0; i < s_nRelease; i++)
		if (s_aRelease[i].pVtbl == pVtbl)
			return s_aRelease[i].pfnOrig;
	return NULL;
}

static ULONG STDMETHODCALLTYPE NGP_HookRelease(IUnknown *pThis)
{
	NGP_PFN_RELEASE pfnOrig = NGP_FindRelease((void **)pThis->lpVtbl);
	if (!pfnOrig)
		return 0;  // cannot happen: only patched vtables point here
	ULONG nLeft = pfnOrig(pThis);
	if (nLeft == 0)
		NGP_ResRemove(pThis);
	return nLeft;
}

static void NGP_HookReleaseOf(void *pObj)
{
	void **pVtbl = *(void ***)pObj;
	const int nSlot = NGP_SLOT(IUnknownVtbl, Release);
	EnterCriticalSection(&s_csRes);
	if (!s_bUnhooked && !NGP_FindRelease(pVtbl) && s_nRelease < NGP_RELEASE_HOOKS)
	{
		s_aRelease[s_nRelease].pVtbl = pVtbl;
		s_aRelease[s_nRelease].pfnOrig = (NGP_PFN_RELEASE)pVtbl[nSlot];
		InterlockedIncrement(&s_nRelease);  // registered before the slot points to the hook
		NGP_PatchSlot(&pVtbl[nSlot], (void *)NGP_HookRelease);
	}
	LeaveCriticalSection(&s_csRes);
}

int NGP_ResTrackUnhook()
{
	if (!s_bResInit)
		return 0;
	const int nSlot = NGP_SLOT(IUnknownVtbl, Release);
	int nRestored = 0;
	EnterCriticalSection(&s_csRes);
	s_bUnhooked = true;
	// the vtables are d3d9.dll's own (one per resource type): still mapped
	for (int i = 0; i < s_nRelease; i++)
	{
		void **ppSlot = &s_aRelease[i].pVtbl[nSlot];
		if (*ppSlot == (void *)NGP_HookRelease && NGP_PatchSlot(ppSlot, (void *)s_aRelease[i].pfnOrig))
			nRestored++;
	}
	LeaveCriticalSection(&s_csRes);
	return nRestored;
}

//////////////////////////////////////////////////////////////////////
// Creators

// True for an address in the executable code of a loaded module.
static bool NGP_IsCode(void *pAddr)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (!VirtualQuery(pAddr, &mbi, sizeof(mbi)))
		return false;
	return mbi.Type == MEM_IMAGE && (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

#define NGP_STACK_SCAN 2048  // pointers above esp

// Return-address candidates above the create call: values on the stack
// that point into module code, skipping the creator itself. Frames without
// frame pointers cannot be walked; stale values can show up too. The scan
// stops at the thread's stack base (NT_TIB.StackBase, fs:[4]).
static void NGP_StackChain(void *pCreator, void **aOut)
{
	void **pEsp;
	void **pBase;
	__asm
	{
		mov pEsp, esp
		mov eax, dword ptr fs:[4]
		mov pBase, eax
	}
	int nScan = (pBase > pEsp) ? (int)(pBase - pEsp) : 0;
	if (nScan > NGP_STACK_SCAN)
		nScan = NGP_STACK_SCAN;
	int nOut = 0;
	for (int i = 0; i < nScan && nOut < NGP_RES_CHAIN; i++)
	{
		void *v = pEsp[i];
		if ((unsigned int)v < 0x10000 || v == pCreator)
			continue;
		if (nOut && v == aOut[nOut - 1])
			continue;
		if (NGP_IsCode(v))
		{
			char szName[96];
			NGP_AddrName(v, szName, sizeof(szName));
			// only engine modules: XRender / Cry*.dll / FarCry.exe, not the watch's own frames
			if ((!strncmp(szName, "Cry", 3) && strncmp(szName, "CryGame", 7)) || !strncmp(szName, "XRender", 7)
				|| !strncmp(szName, "FarCry", 6))
				aOut[nOut++] = v;
		}
	}
	for (; nOut < NGP_RES_CHAIN; nOut++)
		aOut[nOut] = NULL;
}

void NGP_Track(void *pObj, int nType, void *pCreator, unsigned int nInfo)
{
	if (!pObj || !s_bResInit || s_bUnhooked)
		return;
	NGP_HookReleaseOf(pObj);
	void *aChain[NGP_RES_CHAIN];
	bool bVB = NGP_RES_TYPE(nType) == NGP_RES_VB;
	if (bVB)
		NGP_StackChain(pCreator, aChain);
	NGP_ResAdd(pObj, nType, pCreator, nInfo, bVB ? aChain : NULL);
}

//////////////////////////////////////////////////////////////////////
// Dump

// The example object's vtable and whether its Release still goes through
// the watch. The example may be a stale entry (that is what the dump looks
// for), so the read is guarded.
static bool NGP_ReadVtbl(void *pObj, void **ppVtbl, bool *pbHooked)
{
	*ppVtbl = NULL;
	*pbHooked = false;
	if (!pObj)
		return false;
	__try
	{
		void **pVtbl = *(void ***)pObj;
		*ppVtbl = pVtbl;
		*pbHooked = pVtbl[NGP_SLOT(IUnknownVtbl, Release)] == (void *)NGP_HookRelease;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
	return true;
}

// The callers further up (stack candidates) and whether the object's
// Release still goes through the watch -- a stale entry would mean d3d9
// rewrote the resource's vtable and the watch missed its last Release.
static void NGP_ResDumpDetail(void *pObj, void **aChain)
{
	char szChain[400];
	int n = 0;
	szChain[0] = 0;
	for (int c = 0; c < NGP_RES_CHAIN && aChain[c]; c++)
	{
		char szAddr[96];
		NGP_AddrName(aChain[c], szAddr, sizeof(szAddr));
		n += _snprintf(szChain + n, sizeof(szChain) - 1 - n, "%s%s", c ? " <- " : "", szAddr);
		if (n >= (int)sizeof(szChain) - 1)
			break;
	}
	szChain[sizeof(szChain) - 1] = 0;
	void *pVtbl;
	bool bHooked;
	if (!NGP_ReadVtbl(pObj, &pVtbl, &bHooked))
	{
		NGP_WatchLog("        e.g. %p: not readable (released); callers %s", pObj, szChain[0] ? szChain : "-");
		return;
	}
	char szVtbl[96];
	NGP_AddrName(pVtbl, szVtbl, sizeof(szVtbl));
	NGP_WatchLog("        e.g. %p: vtable %s, Release hooked %d; callers %s", pObj, szVtbl,
		bHooked ? 1 : 0, szChain[0] ? szChain : "-");
}

void NGP_ResDump()
{
	if (!s_bResInit)
		return;
	struct Group { int nType; void *pCreator; int nCount; unsigned int nInfo; void *pObj; void *aChain[NGP_RES_CHAIN]; };
	static Group aGroup[64];
	int nGroups = 0, nOther = 0;
	EnterCriticalSection(&s_csRes);
	for (int i = 0; i < NGP_RES_SLOTS; i++)
	{
		// moved vertex buffers are out of the default pool: no Reset blocker
		if (!s_aRes[i].pObj || NGP_RES_TYPE(s_aRes[i].nType) == NGP_RES_VB_MOVED)
			continue;
		int g = 0;
		while (g < nGroups && (aGroup[g].nType != s_aRes[i].nType || aGroup[g].pCreator != s_aRes[i].pCreator))
			g++;
		if (g == nGroups)
		{
			if (nGroups == 64)
			{
				nOther++;
				continue;
			}
			aGroup[g].nType = s_aRes[i].nType;
			aGroup[g].pCreator = s_aRes[i].pCreator;
			aGroup[g].nCount = 0;
			aGroup[g].nInfo = s_aRes[i].nInfo;
			aGroup[g].pObj = s_aRes[i].pObj;
			for (int c = 0; c < NGP_RES_CHAIN; c++)
				aGroup[g].aChain[c] = s_aRes[i].aChain[c];
			nGroups++;
		}
		aGroup[g].nCount++;
	}
	int nMoved = s_aResAlive[NGP_RES_VB_MOVED];
	int nTotal = s_nRes - nMoved, nDropped = s_nResDropped;
	LeaveCriticalSection(&s_csRes);

	NGP_WatchLog("  %d default-pool resources alive (created since the watch armed; %d not tracked; "
		"%d dynamic vertex buffers alive out of the default pool)", nTotal, nDropped, nMoved);
	for (int a = 0; a < nGroups && a < 24; a++)
	{
		int nBest = a;
		for (int b = a + 1; b < nGroups; b++)
			if (aGroup[b].nCount > aGroup[nBest].nCount)
				nBest = b;
		Group t = aGroup[a]; aGroup[a] = aGroup[nBest]; aGroup[nBest] = t;
		char szFrom[96];
		NGP_AddrName(aGroup[a].pCreator, szFrom, sizeof(szFrom));
		int nT = NGP_RES_TYPE(aGroup[a].nType);
		if (nT <= NGP_RES_CUBETEX || (nT >= NGP_RES_RENDERTARGET && nT <= NGP_RES_OFFSCREEN))
			NGP_WatchLog("  %5d x %s (e.g. %ux%u) from %s", aGroup[a].nCount, s_aResName[nT],
				aGroup[a].nInfo >> 16, aGroup[a].nInfo & 0xFFFF, szFrom);
		else if (nT <= NGP_RES_IB)
			NGP_WatchLog("  %5d x %s (e.g. %u bytes) from %s", aGroup[a].nCount, s_aResName[nT],
				aGroup[a].nInfo, szFrom);
		else
			NGP_WatchLog("  %5d x %s from %s", aGroup[a].nCount, s_aResName[nT], szFrom);
		NGP_ResDumpDetail(aGroup[a].pObj, aGroup[a].aChain);
	}
	if (nGroups > 24 || nOther)
		NGP_WatchLog("  ... %d more groups, %d resources in groups past 64", nGroups > 24 ? nGroups - 24 : 0, nOther);
}
