//////////////////////////////////////////////////////////////////////
// [NGP] Watchdog for the small-block free lists of the STLport node
// allocator inside the retail CrySystem.dll. See NGPHeapCheck.h.
//
// STLport's __node_alloc keeps one singly linked free list per 8-byte size
// class (8..128 bytes): the first dword of a free block points at the next
// free block. CrySystem.dll links STLport statically, so it has its own
// table, which only its own code (and the STL code inlined into it) uses.
// A free block that is freed twice, or written after it was freed, breaks
// its list: a cycle, or a link to a non-block address. The allocator only
// trips over it when it pops that block. The lists are long (after a level
// load ~100k nodes of 8 bytes, ~230k of 16: released XML documents), so a
// block freed twice deep in a list is reached only when a big XML parse
// eats the list down to it -- minutes or a level later.
// (The 2026-10-12 link held "Data" = 0x61746144: 4-byte aligned, so the
// memory test, not the alignment, is what rejects text in a link.)
//
// Three checks:
//  - every frame, the first NGP_HEAP_HEAD_WALK nodes of every list;
//  - every frame, NGP_HEAP_SLICE more nodes of a walk through all lists to
//    their ends (a pass takes ~20 frames); a suspect link there is decided
//    by a full walk from the head, since the walk's cursor may have been
//    allocated since the frame it was reached;
//  - full walks of all lists on demand (NGP_HeapCheckFull), e.g. before the
//    XML loads of a level change.
// Each list walk (and each frame's slice) holds the heap guard's pool lock
// (NGPHeapGuard.cpp, CRYGAME_DLL_SPEC.md section 51) when the guard is on:
// no other thread changes a list under the walk. Without it (ngp_heap_guard
// 0, or a CryGame without the guard) a bad link counts only when a second
// walk finds it again.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "NGPHeapCheck.h"
#include "NGPHeapGuard.h"

#define NGP_HEAP_LISTS      16          // size classes 8, 16, ... 128 bytes
#define NGP_HEAP_HEAD_WALK  256         // nodes from the head checked every frame
#define NGP_HEAP_SLICE      20000       // nodes of the background full walk per frame
#define NGP_HEAP_SLICE_HOLD 2000        // of those, walked per hold of the pool lock (~30 us) ...
#define NGP_HEAP_HOLD_US    100         // ... or for this long (VirtualQuery calls on a fragmented heap)
#define NGP_HEAP_TIME_EVERY 128         // nodes between two looks at the clock
#define NGP_HEAP_MAX_NODES  4000000     // longer than any real list: a cycle
#define NGP_HEAP_ALIGN_MASK 3           // free blocks are 4-byte aligned (the chunks come from CryMalloc)
#define NGP_HEAP_MAX_TABLES 4           // one per __node_alloc instantiation
#define NGP_HEAP_REGIONS    16          // writable regions remembered by NGP_HeapNodeInHeap

// __node_alloc::_M_allocate in CrySystem.dll v1.4, around the table address:
//   mov edx,[esp+4] / lea ecx,[edx-1] / shr ecx,3 / lea ecx,[ecx*4+TABLE]
//   mov eax,[ecx] / test eax,eax / je +5 / mov edx,[eax] / mov [ecx],edx / ret
static const unsigned char s_NGPAllocHead[] = {
	0x8B, 0x54, 0x24, 0x04, 0x8D, 0x4A, 0xFF, 0xC1, 0xE9, 0x03, 0x8D, 0x0C, 0x8D };
static const unsigned char s_NGPAllocTail[] = {
	0x8B, 0x01, 0x85, 0xC0, 0x74, 0x05, 0x8B, 0x10, 0x89, 0x11, 0xC3 };
#define NGP_HEAP_GUARD_PROLOG 7     // bytes the heap guard's entry jump replaces

static bool s_bNGPHeapSearched = false;
static bool s_bNGPHeapUseLock = true;       // walks hold the heap guard's pool lock (the desktop check turns it off)
static int s_nNGPHeapTransients = 0;        // first walks whose bad link a second walk did not find
static LONGLONG s_nNGPHeapQpcFreq = 0;
static int s_nNGPHeapTables = 0;
static volatile unsigned int *s_pNGPHeapTables[NGP_HEAP_MAX_TABLES];
static char s_szNGPHeapInfo[160] = "";

// The last bad link reported, so a broken list is logged once.
static unsigned int s_nNGPLastTable = 0, s_nNGPLastPrev = 0, s_nNGPLastNode = 0;
static int s_nNGPLastList = -1;

// Background walk: where it stands.
static int s_nNGPSliceTable = 0, s_nNGPSliceList = 0, s_nNGPSliceCount = 0;
static unsigned int s_nNGPSliceNode = 0;
static bool s_bNGPSliceActive = false;

struct SNGPBadLink
{
	unsigned int prev;      // node whose link is bad (0: the list head)
	unsigned int node;      // where it points
	int index;              // position of `node` in the list
	bool cycle;             // the link closes a cycle (or the list never ends)
};

// Committed private read-write regions seen so far (heap memory), so most
// nodes are checked without a VirtualQuery call.
static unsigned int s_nNGPRegionBase[NGP_HEAP_REGIONS], s_nNGPRegionEnd[NGP_HEAP_REGIONS];
static int s_nNGPRegions = 0, s_nNGPRegionNext = 0;

static bool NGP_HeapNodeInHeap(unsigned int p)
{
	for (int i = 0; i < s_nNGPRegions; i++)
		if (p >= s_nNGPRegionBase[i] && p + 4 <= s_nNGPRegionEnd[i])
			return true;
	MEMORY_BASIC_INFORMATION mbi;
	if (!VirtualQuery((const void *)p, &mbi, sizeof(mbi)))
		return false;
	DWORD nProt = mbi.Protect & 0xFF;
	if (mbi.State != MEM_COMMIT || mbi.Type != MEM_PRIVATE || (mbi.Protect & PAGE_GUARD)
		|| (nProt != PAGE_READWRITE && nProt != PAGE_EXECUTE_READWRITE))
		return false;
	unsigned int nBase = (unsigned int)mbi.BaseAddress, nEnd = nBase + (unsigned int)mbi.RegionSize;
	s_nNGPRegionBase[s_nNGPRegionNext] = nBase;
	s_nNGPRegionEnd[s_nNGPRegionNext] = nEnd;
	s_nNGPRegionNext = (s_nNGPRegionNext + 1) % NGP_HEAP_REGIONS;
	if (s_nNGPRegions < NGP_HEAP_REGIONS)
		s_nNGPRegions++;
	return p + 4 <= nEnd;
}

// A free block: aligned, in user space, in committed read-write heap memory.
static bool NGP_HeapNodeLooksValid(unsigned int p)
{
	return p >= 0x10000 && p < 0x7FFF0000 && (p & NGP_HEAP_ALIGN_MASK) == 0 && NGP_HeapNodeInHeap(p);
}

// The link stored in a free block; false when it cannot be read.
static bool NGP_HeapReadLink(unsigned int node, unsigned int *pNext)
{
	__try
	{
		*pNext = *(volatile unsigned int *)node;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
	return true;
}

// Walks up to nMax nodes from `head` (Brent's cycle detection). False with
// pBad filled when a link is bad, closes a cycle, or the list is longer
// than NGP_HEAP_MAX_NODES. When true, pBad->index + 1 = nodes walked.
static bool NGP_HeapWalkList(unsigned int head, int nMax, SNGPBadLink *pBad)
{
	unsigned int prev = 0, node = head, tortoise = head, next = 0;
	int power = 1, lam = 0;
	pBad->prev = 0;
	pBad->node = head;
	pBad->index = -1;
	pBad->cycle = false;
	for (int n = 0; n < nMax && node; n++)
	{
		pBad->prev = prev;
		pBad->node = node;
		pBad->index = n;
		pBad->cycle = false;
		if (!NGP_HeapNodeLooksValid(node) || !NGP_HeapReadLink(node, &next))
			return false;
		prev = node;
		node = next;
		if (node && node == tortoise)
		{
			pBad->prev = prev;
			pBad->node = node;
			pBad->index = n + 1;
			pBad->cycle = true;
			return false;
		}
		if (++lam == power)
		{
			tortoise = node;
			power *= 2;
			lam = 0;
		}
	}
	if (node && nMax >= NGP_HEAP_MAX_NODES)
	{
		pBad->prev = prev;
		pBad->node = node;
		pBad->index = nMax;
		pBad->cycle = true;
		return false;
	}
	return true;
}

// Code sections of a loaded module.
static void NGP_HeapScanModule(HMODULE hMod)
{
	const unsigned char *pBase = (const unsigned char *)hMod;
	const IMAGE_DOS_HEADER *pDos = (const IMAGE_DOS_HEADER *)pBase;
	if (pDos->e_magic != IMAGE_DOS_SIGNATURE)
		return;
	const IMAGE_NT_HEADERS *pNt = (const IMAGE_NT_HEADERS *)(pBase + pDos->e_lfanew);
	if (pNt->Signature != IMAGE_NT_SIGNATURE)
		return;
	unsigned int nImage = pNt->OptionalHeader.SizeOfImage;
	const IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	int nHead = sizeof(s_NGPAllocHead), nTail = sizeof(s_NGPAllocTail);
	int nCode = nHead + 4 + nTail;
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_CNT_CODE))
			continue;
		const unsigned char *p = pBase + pSec->VirtualAddress;
		const unsigned char *pEnd = p + pSec->Misc.VirtualSize - nCode;
		for (; p <= pEnd && s_nNGPHeapTables < NGP_HEAP_MAX_TABLES; p++)
		{
			// [NGP] The heap guard (NGPHeapGuard.cpp) replaces the first two
			// instructions (7 bytes) with jmp rel32 / nop / nop.
			bool bHooked = p[0] == 0xE9 && p[5] == 0x90 && p[6] == 0x90;
			if ((!bHooked && memcmp(p, s_NGPAllocHead, NGP_HEAP_GUARD_PROLOG) != 0)
				|| memcmp(p + NGP_HEAP_GUARD_PROLOG, s_NGPAllocHead + NGP_HEAP_GUARD_PROLOG, nHead - NGP_HEAP_GUARD_PROLOG) != 0
				|| memcmp(p + nHead + 4, s_NGPAllocTail, nTail) != 0)
				continue;
			unsigned int nTable = *(const unsigned int *)(p + nHead);
			if (nTable < (unsigned int)pBase || nTable + NGP_HEAP_LISTS * 4 > (unsigned int)pBase + nImage)
				continue;
			s_pNGPHeapTables[s_nNGPHeapTables++] = (volatile unsigned int *)nTable;
		}
	}
}

bool NGP_HeapCheckArm(char *pszInfo, int nInfoSize)
{
	if (!s_bNGPHeapSearched)
	{
		s_bNGPHeapSearched = true;
		LARGE_INTEGER nFreq;
		s_nNGPHeapQpcFreq = QueryPerformanceFrequency(&nFreq) ? nFreq.QuadPart : 1000000;
		HMODULE hSys = GetModuleHandleA("CrySystem.dll");
		if (hSys)
			NGP_HeapScanModule(hSys);
		if (s_nNGPHeapTables == 0)
			_snprintf(s_szNGPHeapInfo, sizeof(s_szNGPHeapInfo) - 1,
				"off: STLport allocator code not found in CrySystem.dll");
		else
			_snprintf(s_szNGPHeapInfo, sizeof(s_szNGPHeapInfo) - 1,
				"armed: %d free-list table(s) in CrySystem.dll, first at %08X",
				s_nNGPHeapTables, (unsigned int)s_pNGPHeapTables[0]);
	}
	if (pszInfo && nInfoSize > 0)
	{
		strncpy(pszInfo, s_szNGPHeapInfo, nInfoSize - 1);
		pszInfo[nInfoSize - 1] = 0;
	}
	return s_nNGPHeapTables > 0;
}

// "Data" for a link that holds text, so the log shows what overwrote it.
static void NGP_HeapLinkText(unsigned int v, char *pszOut)
{
	pszOut[0] = 0;
	char sz[5];
	for (int i = 0; i < 4; i++)
	{
		unsigned char c = (unsigned char)(v >> (i * 8));
		if (c < 0x20 || c > 0x7E)
			return;
		sz[i] = (char)c;
	}
	sz[4] = 0;
	sprintf(pszOut, " (text \"%s\")", sz);
}

// Formats a confirmed bad link; false when it is the one reported last.
static bool NGP_HeapReport(int t, int i, const SNGPBadLink &bad, char *pszReport, int nReportSize)
{
	unsigned int nTable = (unsigned int)s_pNGPHeapTables[t];
	bool bNew = !(nTable == s_nNGPLastTable && i == s_nNGPLastList
		&& bad.prev == s_nNGPLastPrev && bad.node == s_nNGPLastNode);
	s_nNGPLastTable = nTable;
	s_nNGPLastList = i;
	s_nNGPLastPrev = bad.prev;
	s_nNGPLastNode = bad.node;
	if (pszReport && nReportSize > 0)
	{
		char szText[32];
		NGP_HeapLinkText(bad.node, szText);
		_snprintf(pszReport, nReportSize - 1,
			"table %08X list %d (<= %d bytes): %s at node %d, %08X -> %08X%s",
			nTable, i, (i + 1) * 8, bad.cycle ? "cycle" : "bad link",
			bad.index, bad.prev, bad.node, szText);
		pszReport[nReportSize - 1] = 0;
	}
	return bNew;
}

// The heap guard's pool lock for one walk (or one slice), when the guard holds it.
static bool NGP_HeapLock()
{
	return s_bNGPHeapUseLock && NGP_HeapGuardLockPool();
}

// Walks list i of table t, twice when the first walk finds a bad link
// (without the pool lock another thread may pop a node mid-walk: only
// damage that is still there on the second walk counts).
static bool NGP_HeapListBroken(int t, int i, int nMax, SNGPBadLink *pBad)
{
	SNGPBadLink again;
	bool bLocked = NGP_HeapLock();
	bool bBroken = !NGP_HeapWalkList(s_pNGPHeapTables[t][i], nMax, pBad);
	if (bBroken)
	{
		bBroken = !NGP_HeapWalkList(s_pNGPHeapTables[t][i], nMax, &again)
			&& again.prev == pBad->prev && again.node == pBad->node;
		if (!bBroken)
			s_nNGPHeapTransients++;     // the list changed under the first walk
	}
	NGP_HeapGuardUnlockPool(bLocked);
	return bBroken;
}

static void NGP_HeapSliceNextList()
{
	s_bNGPSliceActive = false;
	if (++s_nNGPSliceList < NGP_HEAP_LISTS)
		return;
	s_nNGPSliceList = 0;
	s_nNGPSliceTable = (s_nNGPSliceTable + 1) % s_nNGPHeapTables;
}

// Up to *pBudget more nodes of the background walk, for NGP_HEAP_HOLD_US
// at most; *pBudget gets what is left (an empty list costs one). Returns the
// list index of a confirmed broken list (table in *pTable), else -1.
static int NGP_HeapSliceWalk(int *pBudget, SNGPBadLink *pBad, int *pTable)
{
	int nBudget = *pBudget;
	LARGE_INTEGER tStart, tNow;
	QueryPerformanceCounter(&tStart);
	LONGLONG nHold = s_nNGPHeapQpcFreq * NGP_HEAP_HOLD_US / 1000000;
	int nSinceClock = 0;
	while (nBudget > 0)
	{
		int t = s_nNGPSliceTable, i = s_nNGPSliceList;
		if (!s_bNGPSliceActive)
		{
			s_nNGPSliceNode = s_pNGPHeapTables[t][i];
			s_nNGPSliceCount = 0;
			s_bNGPSliceActive = true;
		}
		while (nBudget > 0)
		{
			unsigned int node = s_nNGPSliceNode, next = 0;
			if (!node)
			{
				NGP_HeapSliceNextList();
				nBudget--;
				break;
			}
			if (s_nNGPSliceCount >= NGP_HEAP_MAX_NODES || !NGP_HeapNodeLooksValid(node)
				|| !NGP_HeapReadLink(node, &next))
			{
				NGP_HeapSliceNextList();
				*pBudget = nBudget;
				if (NGP_HeapListBroken(t, i, NGP_HEAP_MAX_NODES, pBad))
				{
					*pTable = t;
					return i;
				}
				return -1;
			}
			s_nNGPSliceNode = next;
			s_nNGPSliceCount++;
			nBudget--;
			if (++nSinceClock >= NGP_HEAP_TIME_EVERY)
			{
				nSinceClock = 0;
				QueryPerformanceCounter(&tNow);
				if (tNow.QuadPart - tStart.QuadPart > nHold)
				{
					*pBudget = nBudget;
					return -1;
				}
			}
		}
	}
	*pBudget = nBudget;
	return -1;
}

// The frame's slice in pieces under the pool lock (NGP_HEAP_SLICE_HOLD
// nodes or NGP_HEAP_HOLD_US, whichever comes first), with a moment between
// pieces for a thread that waits for the lock: the cursor cannot be popped
// while it moves, only between pieces (then the full walk from the head
// decides). A piece that walks nothing (a suspect link) ends the slice.
static int NGP_HeapSliceStep(SNGPBadLink *pBad, int *pTable)
{
	int nBudget = NGP_HEAP_SLICE;
	int i = -1;
	while (nBudget > 0 && i < 0)
	{
		int nPiece = nBudget < NGP_HEAP_SLICE_HOLD ? nBudget : NGP_HEAP_SLICE_HOLD;
		int nLeft = nPiece;
		bool bLocked = NGP_HeapLock();
		i = NGP_HeapSliceWalk(&nLeft, pBad, pTable);
		NGP_HeapGuardUnlockPool(bLocked);
		if (bLocked)
			NGP_HeapGuardLetWaitersIn();
		if (nLeft == nPiece)
			break;
		nBudget -= nPiece - nLeft;
	}
	return i;
}

int NGP_HeapCheckTransients()
{
	return s_nNGPHeapTransients;
}

void NGP_HeapCheckUseGuardLock(bool bLock)
{
	s_bNGPHeapUseLock = bLock;
}

bool NGP_HeapCheckSelfTest()
{
	unsigned int *b = (unsigned int *)HeapAlloc(GetProcessHeap(), 0, 16 * sizeof(unsigned int));
	void *pReserved = VirtualAlloc(NULL, 4096, MEM_RESERVE, PAGE_NOACCESS);
	if (!b || !pReserved)
	{
		if (b) HeapFree(GetProcessHeap(), 0, b);
		if (pReserved) VirtualFree(pReserved, 0, MEM_RELEASE);
		return false;
	}
	unsigned int a0 = (unsigned int)&b[0], a1 = (unsigned int)&b[4], a2 = (unsigned int)&b[8];
	SNGPBadLink bad;
	bool ok = true;
	b[0] = a1; b[4] = a2; b[8] = 0;                     // sound: a0 -> a1 -> a2 -> end
	ok = ok && NGP_HeapWalkList(a0, NGP_HEAP_MAX_NODES, &bad);
	b[0] = a0;                                          // a block freed twice in a row
	ok = ok && !NGP_HeapWalkList(a0, NGP_HEAP_MAX_NODES, &bad) && bad.cycle;
	b[0] = a1; b[4] = a2; b[8] = a0;                    // freed twice, two frees between
	ok = ok && !NGP_HeapWalkList(a0, NGP_HEAP_MAX_NODES, &bad) && bad.cycle;
	b[8] = 0;
	ok = ok && NGP_HeapWalkList(a0, 2, &bad);           // a short walk does not see the end
	b[0] = (unsigned int)pReserved;                     // into memory that is not committed
	ok = ok && !NGP_HeapWalkList(a0, NGP_HEAP_MAX_NODES, &bad) && !bad.cycle && bad.prev == a0;
	b[0] = a1 + 2;                                      // misaligned
	ok = ok && !NGP_HeapWalkList(a0, NGP_HEAP_MAX_NODES, &bad) && !bad.cycle && bad.prev == a0;
	VirtualFree(pReserved, 0, MEM_RELEASE);
	HeapFree(GetProcessHeap(), 0, b);
	return ok;
}

int NGP_HeapCheckRun(char *pszReport, int nReportSize)
{
	if (!NGP_HeapCheckArm(NULL, 0))
		return -1;
	SNGPBadLink bad;
	for (int t = 0; t < s_nNGPHeapTables; t++)
		for (int i = 0; i < NGP_HEAP_LISTS; i++)
			if (NGP_HeapListBroken(t, i, NGP_HEAP_HEAD_WALK, &bad)
				&& NGP_HeapReport(t, i, bad, pszReport, nReportSize))
				return i;
	int t = 0;
	int i = NGP_HeapSliceStep(&bad, &t);
	if (i >= 0 && NGP_HeapReport(t, i, bad, pszReport, nReportSize))
		return i;
	return -1;
}

int NGP_HeapCheckFull(char *pszReport, int nReportSize, int *pNodes)
{
	int nNodes = 0;
	int nBroken = -1;
	if (NGP_HeapCheckArm(NULL, 0))
	{
		SNGPBadLink bad;
		for (int t = 0; t < s_nNGPHeapTables && nBroken < 0; t++)
			for (int i = 0; i < NGP_HEAP_LISTS && nBroken < 0; i++)
			{
				if (NGP_HeapListBroken(t, i, NGP_HEAP_MAX_NODES, &bad))
				{
					NGP_HeapReport(t, i, bad, pszReport, nReportSize);
					nBroken = i;
				}
				else
					nNodes += bad.index + 1;
			}
	}
	if (pNodes)
		*pNodes = nNodes;
	return nBroken;
}
