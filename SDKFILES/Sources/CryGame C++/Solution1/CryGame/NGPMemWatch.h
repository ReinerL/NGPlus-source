//////////////////////////////////////////////////////////////////////
// [NGP] Address space watch. FarCry.exe is a 32-bit process without the
// large-address-aware flag: the whole engine, every texture's system copy
// and every driver mapping share 2 GB. When no free block is left, CryMalloc's
// page refill (CrySystem 0x36524E62) gets NULL from malloc(0x20000), does not
// check it and writes to 0x1000 (2026-11-15 21:33, a level played four times
// in one session, the window minimized at the end). Nothing logged memory, so
// nobody could say how close the process was. This module reads the address
// space with VirtualQuery (no heap use: it also runs inside a crash handler)
// and writes `[NGP] MEM` lines to log.txt.
// See Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_MEM_WATCH_H
#define NGP_MEM_WATCH_H

#define NGP_MEM_PAGE_REFILL   0x20000        // what CryMalloc's page refill asks malloc for
#define NGP_MEM_MAX_MODULES   256

struct SNGPMemInfo
{
	unsigned int nLimit;        // highest usable address (0x7FFEFFFF; 0xFFFEFFFF when large address aware)
	unsigned int nFree;         // free address space, bytes
	unsigned int nLargest;      // the largest single free block, bytes
	int nBlocksForRefill;       // free blocks that can still serve one CryMalloc page refill
	unsigned int nPrivate;      // committed private bytes (heaps, stacks)
	unsigned int nImage;        // committed bytes of loaded modules
	unsigned int nMapped;       // committed mapped bytes (sections, driver mappings)
	unsigned int nReserved;     // reserved but uncommitted bytes
	int nRegions;               // regions walked
};

struct SNGPMemModule
{
	unsigned int nBase;
	unsigned int nSize;
	char szName[32];
};

// Walks the whole user address space once. VirtualQuery only: no allocation,
// safe in a crash handler. False when the first query fails.
bool NGP_MemSnapshot(SNGPMemInfo *pInfo);

// "private 1234 MB, image 56 MB, mapped 12 MB, reserved 40 MB; free 600 MB of 2048 MB, largest block 80 MB, 12 blocks >= 128 KB"
void NGP_MemFormat(const SNGPMemInfo *pInfo, char *pszOut, int nOutSize);

// True when the process is close to its limit: little free address space or
// no big free block left (the thresholds are NGP_MEM_LOW_* in NGPMemWatch.cpp).
bool NGP_MemIsLow(const SNGPMemInfo *pInfo);

// The loaded modules from the loader's own list (the PEB), not from a
// Toolhelp snapshot: a snapshot allocates inside the process and fails when
// the address space is gone, which left the 2026-11-15 crash report without
// modules, frames and threads. No allocation, no lock. Returns the count.
int NGP_MemListModules(SNGPMemModule *pModules, int nMax);

// Forgets the schedule and the window state: the next tick logs a line. For
// the desktop test (a clock jump), not used in the game.
void NGP_MemWatchReset();

// True when an access violation at szModule+nOffset that wrote to nFaultAddr is
// the retail bug itself: CryMalloc's page refill (CrySystem.dll 0x24E62..0x24E94)
// writing at 0x1000 because malloc(0x20000) returned NULL. The crash report
// names the cause with it.
bool NGP_MemIsRefillFault(const char *szModule, unsigned int nOffset, unsigned int nFaultAddr);

// Called once a frame with the real-time clock (GetTickCount) and the game
// window. Returns true when a line is due and fills pszOut with its text
// ("MEM <window state>: private ..." or "MEMLOW ..."; the caller adds the
// "[NGP] " prefix): every 30 s, every 5 s while low, and at once when the
// window is minimized or comes back.
bool NGP_MemWatchTick(unsigned int nNowMs, void *hWnd, char *pszOut, int nOutSize);

#endif // NGP_MEM_WATCH_H
