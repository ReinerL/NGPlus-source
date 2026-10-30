//////////////////////////////////////////////////////////////////////
// [NGP] Watchdog for the small-block free lists of the STLport node
// allocator inside the retail CrySystem.dll (XML DOM, CryPak, console
// strings). A double free or a write after free there leaves a free list
// pointing at garbage, and the engine crashes at some later allocation,
// far from the cause (Training -> Carrier and Carrier -> Fort crashes,
// 2026-10-12: both in an XML load, the 8-byte list held "Data" / a
// kernel-space address). See Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_HEAP_CHECK_H
#define NGP_HEAP_CHECK_H

struct ISystem;

// Finds the free-list tables by the allocator's code in CrySystem.dll
// (once; later calls return the cached result). True when at least one
// table was found. pszInfo gets a line for the log.
bool NGP_HeapCheckArm(char *pszInfo, int nInfoSize);

// The per-frame check: the first nodes of every list, plus the next slice
// of a background walk through all lists to their ends. Returns -1 when
// nothing is broken or the check is off, otherwise the index of the broken
// list, with pszReport describing the bad link. A bad link counts only
// when a second walk finds it again (another thread may pop a node
// mid-walk), and each bad link is reported once.
int NGP_HeapCheckRun(char *pszReport, int nReportSize);

// Walks every list to its end now (tens of milliseconds: for level loads,
// not for frames). Same result as NGP_HeapCheckRun; pNodes gets the number
// of free nodes walked.
int NGP_HeapCheckFull(char *pszReport, int nReportSize, int *pNodes);

// NGP_HeapCheckFull with a log line naming the place: "[NGP] HEAPCHK at
// <where>: sound, N free nodes, T ms" or an error line when broken.
// Defined in Game.cpp (it needs the engine log).
void NGP_HeapCheckAt(ISystem *pSystem, const char *szWhere);

// List walks whose first pass found a bad link that a second pass did not:
// another thread changed the list under the walk. Stays 0 while the walks
// hold the heap guard's pool lock (NGP_HeapGuardLockPool, CRYGAME_DLL_SPEC
// section 51), which they do whenever the guard is on.
int NGP_HeapCheckTransients();

// false makes the walks skip the pool lock: the crash report (a crash
// handler must not wait for another thread), and the desktop check, to show
// what the lock keeps out.
void NGP_HeapCheckUseGuardLock(bool bLock);

// Runs the list walk on synthetic lists in heap memory: a sound list, a
// block freed twice in a row (self-loop), freed twice with frees between
// (cycle), a walk shorter than the list, a link into reserved but
// uncommitted memory, a misaligned link. True when every verdict is right.
bool NGP_HeapCheckSelfTest();

#endif // NGP_HEAP_CHECK_H
