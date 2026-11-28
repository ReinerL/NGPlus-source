//////////////////////////////////////////////////////////////////////
// [NGP] Address space watch. See NGPMemWatch.h.
//
// Nothing here uses new / malloc / STL: the snapshot and the module list are
// also called by the crash report, inside a process that may have no address
// space left.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include "NGPMemWatch.h"

#define NGP_MEM_INTERVAL_MS      30000                  // between lines
#define NGP_MEM_LOW_INTERVAL_MS  5000                   // between lines while low
#define NGP_MEM_LOW_FREE         (256u * 1024u * 1024u) // free address space below this: low
#define NGP_MEM_LOW_LARGEST      (64u * 1024u * 1024u)  // largest free block below this: low
#define NGP_MEM_GRANULARITY      0x10000                // VirtualAlloc reserves on 64 KB boundaries
#define NGP_MEM_MAX_LOOP         4000000                // a bound for the walks: no endless loop on a damaged list

bool NGP_MemSnapshot(SNGPMemInfo *p)
{
	ZeroMemory(p, sizeof(*p));
	SYSTEM_INFO si;
	GetSystemInfo(&si);
	unsigned int nMax = (unsigned int)si.lpMaximumApplicationAddress;
	p->nLimit = nMax;
	unsigned int nAddr = 0;
	for (int nGuard = 0; nGuard < NGP_MEM_MAX_LOOP; nGuard++)
	{
		MEMORY_BASIC_INFORMATION mbi;
		if (VirtualQuery((void *)nAddr, &mbi, sizeof(mbi)) != sizeof(mbi))
			break;
		unsigned int nBase = (unsigned int)mbi.BaseAddress;
		unsigned int nSize = (unsigned int)mbi.RegionSize;
		if (nBase > nMax || nSize == 0)
			break;
		if (nSize > nMax - nBase + 1)
			nSize = nMax - nBase + 1;
		p->nRegions++;
		if (mbi.State == MEM_FREE)
		{
			p->nFree += nSize;
			if (nSize > p->nLargest)
				p->nLargest = nSize;
			// The part of the block on a 64 KB boundary is what a reservation can use.
			unsigned int nAligned = (nBase + (NGP_MEM_GRANULARITY - 1)) & ~(unsigned int)(NGP_MEM_GRANULARITY - 1);
			if (nAligned < nBase + nSize && nBase + nSize - nAligned >= NGP_MEM_PAGE_REFILL)
				p->nBlocksForRefill++;
		}
		else if (mbi.State == MEM_RESERVE)
			p->nReserved += nSize;
		else if (mbi.Type == MEM_IMAGE)
			p->nImage += nSize;
		else if (mbi.Type == MEM_MAPPED)
			p->nMapped += nSize;
		else
			p->nPrivate += nSize;
		unsigned int nNext = nBase + nSize;
		if (nNext <= nBase || nNext > nMax)
			break;
		nAddr = nNext;
	}
	return p->nRegions > 0;
}

// Megabytes with one decimal ("80.5") into psz: wsprintf has no floating point.
static void NGP_MemMB(unsigned int nBytes, char *psz)
{
	unsigned int nKB = nBytes >> 10;
	wsprintfA(psz, "%u.%u", nKB >> 10, ((nKB & 1023) * 10) >> 10);
}

void NGP_MemFormat(const SNGPMemInfo *p, char *pszOut, int nOutSize)
{
	char szLargest[24], szFree[24];
	NGP_MemMB(p->nLargest, szLargest);
	NGP_MemMB(p->nFree, szFree);
	char sz[400];
	wsprintfA(sz, "private %u MB, image %u MB, mapped %u MB, reserved %u MB; free %s MB of %u MB, largest block %s MB, %d blocks >= 128 KB",
		p->nPrivate >> 20, p->nImage >> 20, p->nMapped >> 20, p->nReserved >> 20,
		szFree, (p->nLimit >> 20) + 1, szLargest, p->nBlocksForRefill);
	lstrcpynA(pszOut, sz, nOutSize);
}

bool NGP_MemIsLow(const SNGPMemInfo *p)
{
	return p->nFree < NGP_MEM_LOW_FREE || p->nLargest < NGP_MEM_LOW_LARGEST;
}

bool NGP_MemIsRefillFault(const char *szModule, unsigned int nOffset, unsigned int nFaultAddr)
{
	return !lstrcmpiA(szModule, "CrySystem.dll") && nOffset >= 0x24E62 && nOffset <= 0x24E94 && nFaultAddr == 0x1000;
}

//////////////////////////////////////////////////////////////////////
// The loader's module list (32-bit PEB layout).

struct SNGPUnicodeString { USHORT nLength; USHORT nMaxLength; WCHAR *pBuffer; };

struct SNGPLdrEntry
{
	LIST_ENTRY InLoadOrder;             // 0x00
	LIST_ENTRY InMemoryOrder;           // 0x08
	LIST_ENTRY InInitializationOrder;   // 0x10
	void *pDllBase;                     // 0x18
	void *pEntryPoint;                  // 0x1C
	unsigned long nSizeOfImage;         // 0x20
	SNGPUnicodeString FullName;         // 0x24
	SNGPUnicodeString BaseName;         // 0x2C
};

int NGP_MemListModules(SNGPMemModule *pModules, int nMax)
{
	int nCount = 0;
	__try
	{
		unsigned char *pPeb = NULL;
		__asm
		{
			mov eax, fs:[30h]
			mov pPeb, eax
		}
		if (!pPeb)
			return 0;
		unsigned char *pLdr = *(unsigned char **)(pPeb + 0x0C);
		if (!pLdr)
			return 0;
		LIST_ENTRY *pHead = (LIST_ENTRY *)(pLdr + 0x0C);   // InLoadOrderModuleList
		int nGuard = 0;
		for (LIST_ENTRY *pE = pHead->Flink; pE && pE != pHead && nCount < nMax && nGuard < NGP_MEM_MAX_MODULES * 4; pE = pE->Flink, nGuard++)
		{
			SNGPLdrEntry *pEntry = (SNGPLdrEntry *)pE;
			if (!pEntry->pDllBase)
				continue;
			SNGPMemModule &m = pModules[nCount++];
			m.nBase = (unsigned int)pEntry->pDllBase;
			m.nSize = (unsigned int)pEntry->nSizeOfImage;
			int n = 0;
			if (pEntry->BaseName.pBuffer)
			{
				int nChars = pEntry->BaseName.nLength / 2;
				for (; n < nChars && n < (int)sizeof(m.szName) - 1; n++)
				{
					WCHAR wc = pEntry->BaseName.pBuffer[n];
					m.szName[n] = (wc > 0 && wc < 128) ? (char)wc : '?';
				}
			}
			m.szName[n] = 0;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
	return nCount;
}

//////////////////////////////////////////////////////////////////////
// The log lines.

static bool s_bNGPMemStarted = false;
static unsigned int s_nNGPMemNext = 0;     // GetTickCount of the next line
static int s_nNGPMemState = -1;            // 0 active, 1 another window in front, 2 minimized

void NGP_MemWatchReset()
{
	s_bNGPMemStarted = false;
	s_nNGPMemNext = 0;
	s_nNGPMemState = -1;
}

bool NGP_MemWatchTick(unsigned int nNowMs, void *hWnd, char *pszOut, int nOutSize)
{
	int nState = 0;
	if (hWnd)
	{
		if (IsIconic((HWND)hWnd))
			nState = 2;
		else if (GetForegroundWindow() != (HWND)hWnd)
			nState = 1;
	}
	bool bDue = !s_bNGPMemStarted || (int)(nNowMs - s_nNGPMemNext) >= 0 || nState != s_nNGPMemState;
	if (!bDue)
		return false;
	LARGE_INTEGER t0, t1, f;
	QueryPerformanceCounter(&t0);
	SNGPMemInfo info;
	bool bOk = NGP_MemSnapshot(&info);
	QueryPerformanceCounter(&t1);
	QueryPerformanceFrequency(&f);
	bool bLow = bOk && NGP_MemIsLow(&info);
	s_bNGPMemStarted = true;
	s_nNGPMemState = nState;
	s_nNGPMemNext = nNowMs + (bLow ? NGP_MEM_LOW_INTERVAL_MS : NGP_MEM_INTERVAL_MS);
	if (!bOk)
	{
		lstrcpynA(pszOut, "MEM: the address space could not be read", nOutSize);
		return true;
	}
	char szInfo[400];
	NGP_MemFormat(&info, szInfo, sizeof(szInfo));
	unsigned int nMicros = f.QuadPart ? (unsigned int)((t1.QuadPart - t0.QuadPart) * 1000000 / f.QuadPart) : 0;
	static const char *s_szState[3] = { "game window in front", "another window in front", "game window minimized" };
	char sz[560];
	wsprintfA(sz, "%s %s: %s (%d regions, %u us)", bLow ? "MEMLOW" : "MEM", s_szState[nState], szInfo, info.nRegions, nMicros);
	lstrcpynA(pszOut, sz, nOutSize);
	return true;
}
