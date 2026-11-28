//////////////////////////////////////////////////////////////////////
// [NGP] Crash report. See NGPCrashReport.h.
//
// Everything here runs inside a crash, possibly with a broken heap: no
// new / malloc / STL / engine calls, only stack buffers, wsprintf and
// kernel32. Return addresses are found by scanning each stack for values
// that point into a module (frames without frame pointers cannot be
// walked); stale values show up too, the newest frames come first.
//
// The crashed thread's stack can be too small for the engine's handler:
// its dialog procedure alone reserves 0x11CD4 bytes (CrySystem+0xB86B, the
// call stack text), a display driver's thread has 64 KB in all, and on
// 2026-10-18 a crash in nvd3dum.dll's thread became a stack overflow in
// that dialog, so the game ended without the dialog or the call stack in
// log.txt. With less stack left than the handler needs, the report and the
// engine's handler run on a helper thread made at install time (a thread
// made inside the crash would wait for the loader lock) while the crashed
// thread waits.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include <tlhelp32.h>
#include "NGPCrashReport.h"
#include "NGPHeapCheck.h"
#include "NGPMemWatch.h"

#ifndef STACK_SIZE_PARAM_IS_A_RESERVATION
#define STACK_SIZE_PARAM_IS_A_RESERVATION 0x00010000
#endif

#define NGP_CR_MAX_MODULES   256
#define NGP_CR_STACK_BYTES   0x6000      // stack scanned per thread
#define NGP_CR_MAX_FRAMES    40          // return-address candidates per thread

#define NGP_CR_HELPER_STACK  0x100000    // the helper's stack: 1 MB, as the main thread's
#define NGP_CR_PREV_NEEDS    0x40000     // stack the engine's handler gets: dialog 0x11CD4 + symbols + user32
#define NGP_CR_REPORT_NEEDS  0x8000      // stack the report gets (its frames take ~4 KB)
#define NGP_CR_HELPER_WAIT   30000       // ms the crashed thread waits for a helper that shows no dialog
#define NGP_CR_SMALL_STACK   0x10000     // Game:NGPCrashTest("small_stack"): the driver thread's 64 KB

static LPTOP_LEVEL_EXCEPTION_FILTER s_pNGPPrevFilter = NULL;
static volatile LONG s_nNGPCrashFired = 0;

// The helper thread: waits for a crash whose thread has too little stack.
static HANDLE s_hNGPHelper = NULL;
static HANDLE s_hNGPHelperGo = NULL;
static HANDLE s_hNGPHelperDone = NULL;
static DWORD s_nNGPHelperTid = 0;
static volatile LONG s_nNGPHelperTaken = 0;     // 1: a crash (or the shutdown) has it
static volatile LONG s_nNGPHelperCrash = 0;     // 1: a crash has it
static EXCEPTION_POINTERS *s_pNGPHelperEp = NULL;
static DWORD s_nNGPHelperCrashTid = 0;
static unsigned int s_nNGPHelperStackLeft = 0;
static bool s_bNGPHelperReport = false;          // the report runs on the helper too
static volatile LONG s_nNGPHelperResult = EXCEPTION_CONTINUE_SEARCH;
static volatile bool s_bNGPHelperQuit = false;
static char s_szNGPHelperInfo[96] = "helper thread for crashes on small stacks: not started";

static struct SNGPModule { unsigned int base, end; char name[32]; } s_NGPModules[NGP_CR_MAX_MODULES];
static int s_nNGPModules = 0;

static HANDLE s_hNGPReport = INVALID_HANDLE_VALUE;

static void NGP_CRWrite(const char *psz)
{
	DWORD n = 0;
	if (s_hNGPReport != INVALID_HANDLE_VALUE)
		WriteFile(s_hNGPReport, psz, lstrlenA(psz), &n, NULL);
}

// [NGP] Section 118: from the loader's own list (NGPMemWatch.cpp), not from a
// Toolhelp snapshot: the snapshot allocates inside the process, and in the
// 2026-11-15 crash (no address space left) it failed, so the report had no
// modules, no frames, "?" for the crashed address and no other threads.
static void NGP_CRLoadModules()
{
	static SNGPMemModule s_aListed[NGP_CR_MAX_MODULES];
	int nListed = NGP_MemListModules(s_aListed, NGP_CR_MAX_MODULES);
	s_nNGPModules = 0;
	for (int i = 0; i < nListed; i++)
	{
		SNGPModule &m = s_NGPModules[s_nNGPModules++];
		m.base = s_aListed[i].nBase;
		m.end = m.base + s_aListed[i].nSize;
		lstrcpynA(m.name, s_aListed[i].szName, sizeof(m.name));
	}
}

static const SNGPModule *NGP_CRModuleOf(unsigned int a)
{
	for (int i = 0; i < s_nNGPModules; i++)
		if (a >= s_NGPModules[i].base && a < s_NGPModules[i].end)
			return &s_NGPModules[i];
	return NULL;
}

// "Name+0xOFFSET" or "?" for address `a`.
static void NGP_CRWhere(unsigned int a, char *pszOut)
{
	const SNGPModule *m = NGP_CRModuleOf(a);
	if (m)
		wsprintfA(pszOut, "%s+0x%X", m->name, a - m->base);
	else
		lstrcpyA(pszOut, "?");
}

// One dword of another thread's stack; false past readable memory.
static bool NGP_CRReadDword(unsigned int a, unsigned int *pOut)
{
	__try
	{
		*pOut = *(volatile unsigned int *)a;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
	return true;
}

static void NGP_CRThread(DWORD tid, const CONTEXT *ctx, const char *pszTitle)
{
	char sz[256], szWhere[64];
	NGP_CRWhere(ctx->Eip, szWhere);
	wsprintfA(sz, "\r\n=== %s tid %u  eip %08X %s\r\n    eax %08X ebx %08X ecx %08X edx %08X esi %08X edi %08X ebp %08X esp %08X\r\n",
		pszTitle, tid, ctx->Eip, szWhere, ctx->Eax, ctx->Ebx, ctx->Ecx, ctx->Edx, ctx->Esi, ctx->Edi, ctx->Ebp, ctx->Esp);
	NGP_CRWrite(sz);
	int nFrames = 0;
	for (unsigned int off = 0; off < NGP_CR_STACK_BYTES && nFrames < NGP_CR_MAX_FRAMES; off += 4)
	{
		unsigned int v = 0;
		if (!NGP_CRReadDword(ctx->Esp + off, &v))
			break;
		if (!NGP_CRModuleOf(v))
			continue;
		NGP_CRWhere(v, szWhere);
		wsprintfA(sz, "    [esp+%04X] %08X %s\r\n", off, v, szWhere);
		NGP_CRWrite(sz);
		nFrames++;
	}
}

// Every thread but the crashed one (listed from its exception context) and
// the one writing the report.
static void NGP_CRAllThreads(DWORD tidCrashed)
{
	HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	if (h == INVALID_HANDLE_VALUE)
	{
		// The snapshot needs a big block of address space (every thread of the
		// machine): it is the first thing to fail when the process is out of memory.
		char szNone[160];
		wsprintfA(szNone, "\r\n=== other threads: not listed (CreateToolhelp32Snapshot failed, error %u)\r\n", GetLastError());
		NGP_CRWrite(szNone);
		return;
	}
	THREADENTRY32 te;
	te.dwSize = sizeof(te);
	DWORD pid = GetCurrentProcessId();
	DWORD tidSelf = GetCurrentThreadId();
	for (BOOL ok = Thread32First(h, &te); ok; ok = Thread32Next(h, &te))
	{
		if (te.th32OwnerProcessID != pid || te.th32ThreadID == tidCrashed || te.th32ThreadID == tidSelf)
			continue;
		HANDLE ht = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
		if (!ht)
			continue;
		if (SuspendThread(ht) != (DWORD)-1)
		{
			CONTEXT ctx;
			ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
			if (GetThreadContext(ht, &ctx))
				NGP_CRThread(te.th32ThreadID, &ctx, "thread");
			ResumeThread(ht);
		}
		CloseHandle(ht);
	}
	CloseHandle(h);
}

// Bytes of stack left below esp on the calling thread: down to the base of
// its stack's reservation (MAXDWORD when unknown).
static unsigned int NGP_CRStackLeft()
{
	unsigned int nEsp;
	__asm mov nEsp, esp
	MEMORY_BASIC_INFORMATION mbi;
	if (!VirtualQuery((void *)nEsp, &mbi, sizeof(mbi)) || !mbi.AllocationBase)
		return 0xFFFFFFFF;
	unsigned int nBase = (unsigned int)mbi.AllocationBase;
	return nEsp > nBase ? nEsp - nBase : 0;
}

// The report for the first crash. tidCrashed: the thread ep belongs to;
// nStackLeft: its stack left in the filter; pszHandler: where the engine's
// handler runs.
static void NGP_CRReport(EXCEPTION_POINTERS *ep, DWORD tidCrashed, unsigned int nStackLeft, const char *pszHandler)
{
	if (InterlockedExchange((LONG *)&s_nNGPCrashFired, 1) != 0)
		return;
	s_hNGPReport = CreateFileA("Mods\\FarCryNGPlus\\crash_report.txt", GENERIC_WRITE, FILE_SHARE_READ,
		NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (s_hNGPReport == INVALID_HANDLE_VALUE)
		return;
	char sz[512], szWhere[64];
	SYSTEMTIME st;
	GetLocalTime(&st);
	NGP_CRLoadModules();
	EXCEPTION_RECORD *er = ep->ExceptionRecord;
	NGP_CRWhere((unsigned int)er->ExceptionAddress, szWhere);
	wsprintfA(sz, "NGPlus crash report %04d-%02d-%02d %02d:%02d:%02d\r\nexception %08X at %08X %s, info %08X %08X\r\n",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
		er->ExceptionCode, (unsigned int)er->ExceptionAddress, szWhere,
		er->NumberParameters > 0 ? (unsigned int)er->ExceptionInformation[0] : 0,
		er->NumberParameters > 1 ? (unsigned int)er->ExceptionInformation[1] : 0);
	NGP_CRWrite(sz);
	if (nStackLeft == 0xFFFFFFFF)
		wsprintfA(sz, "stack left on the crashed thread: unknown; %s\r\n", pszHandler);
	else
		wsprintfA(sz, "stack left on the crashed thread: %u bytes; %s\r\n", nStackLeft, pszHandler);
	NGP_CRWrite(sz);
	// CrySystem's free lists right now (NGPHeapCheck: no heap use).
	// Without the heap guard's pool lock: a crash handler must not
	// wait for another thread (the walk's double pass copes, §29).
	NGP_HeapCheckUseGuardLock(false);
	char szHeap[256];
	int nNodes = 0;
	if (NGP_HeapCheckFull(szHeap, sizeof(szHeap), &nNodes) >= 0)
		wsprintfA(sz, "CrySystem free lists: BROKEN %s\r\n", szHeap);
	else
		wsprintfA(sz, "CrySystem free lists: sound, %d free nodes\r\n", nNodes);
	NGP_CRWrite(sz);
	// The address space right now (VirtualQuery only). A 32-bit process that
	// ran out of it dies in unrelated code: CryMalloc's page refill asks malloc
	// for 128 KB, gets NULL and writes to 0x1000 (CrySystem+0x24E89).
	SNGPMemInfo mem;
	if (NGP_MemSnapshot(&mem))
	{
		char szMem[400];
		NGP_MemFormat(&mem, szMem, sizeof(szMem));
		wsprintfA(sz, "address space: %s%s\r\n", szMem, NGP_MemIsLow(&mem) ? "\r\n  LOW: the process is out of memory" : "");
		NGP_CRWrite(sz);
	}
	if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters > 1)
	{
		const SNGPModule *pAt = NGP_CRModuleOf((unsigned int)er->ExceptionAddress);
		if (pAt && NGP_MemIsRefillFault(pAt->name, (unsigned int)er->ExceptionAddress - pAt->base, (unsigned int)er->ExceptionInformation[1]))
			NGP_CRWrite("cause: CryMalloc's page refill got NULL from malloc(0x20000): the process is out of address space\r\n");
	}
	NGP_CRThread(tidCrashed, ep->ContextRecord, "CRASHED");
	NGP_CRAllThreads(tidCrashed);
	wsprintfA(sz, "\r\n=== modules\r\n");
	NGP_CRWrite(sz);
	for (int i = 0; i < s_nNGPModules; i++)
	{
		wsprintfA(sz, "%08X %08X %s\r\n", s_NGPModules[i].base, s_NGPModules[i].end, s_NGPModules[i].name);
		NGP_CRWrite(sz);
	}
	CloseHandle(s_hNGPReport);
	s_hNGPReport = INVALID_HANDLE_VALUE;
}

static DWORD WINAPI NGP_CRHelperProc(LPVOID)
{
	WaitForSingleObject(s_hNGPHelperGo, INFINITE);
	if (s_bNGPHelperQuit)
		return 0;
	if (s_bNGPHelperReport)
		NGP_CRReport(s_pNGPHelperEp, s_nNGPHelperCrashTid, s_nNGPHelperStackLeft,
			"the report and CrySystem's handler run on the crash report's helper thread");
	s_nNGPHelperResult = s_pNGPPrevFilter ? s_pNGPPrevFilter(s_pNGPHelperEp) : EXCEPTION_CONTINUE_SEARCH;
	SetEvent(s_hNGPHelperDone);
	return 0;
}

// The engine's "Critical Exception" dialog is on screen, made by the helper.
// FindWindowEx compares the stored captions: no message goes to a thread
// that may not pump (GetWindowText would send WM_GETTEXT and wait).
static bool NGP_CRHelperDialogUp()
{
	HWND hWnd = NULL;
	while ((hWnd = FindWindowExA(NULL, hWnd, NULL, "Critical Exception")) != NULL)
		if (GetWindowThreadProcessId(hWnd, NULL) == s_nNGPHelperTid && IsWindowVisible(hWnd))
			return true;
	return false;
}

// Waits for the helper: as long as the engine's dialog is up (the player
// reads it), else NGP_CR_HELPER_WAIT. False: the helper is stuck (on a lock
// a crashed thread holds?).
static bool NGP_CRWaitHelper()
{
	DWORD nSince = GetTickCount();
	for (;;)
	{
		if (WaitForSingleObject(s_hNGPHelperDone, 500) == WAIT_OBJECT_0)
			return true;
		if (NGP_CRHelperDialogUp())
			nSince = GetTickCount();
		else if (GetTickCount() - nSince > NGP_CR_HELPER_WAIT)
			return false;
	}
}

// Hands the crash to the helper and waits; a helper stuck is left to
// Windows, which ends the game as it would have without the helper.
static LONG NGP_CRRunOnHelper(EXCEPTION_POINTERS *ep, unsigned int nStackLeft, bool bReport)
{
	s_pNGPHelperEp = ep;
	s_nNGPHelperCrashTid = GetCurrentThreadId();
	s_nNGPHelperStackLeft = nStackLeft;
	s_bNGPHelperReport = bReport;
	SetEvent(s_hNGPHelperGo);
	return NGP_CRWaitHelper() ? s_nNGPHelperResult : EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI NGP_CrashFilter(EXCEPTION_POINTERS *ep)
{
	unsigned int nLeft = NGP_CRStackLeft();
	bool bHelper = s_hNGPHelper && nLeft < NGP_CR_PREV_NEEDS
		&& InterlockedExchange((LONG *)&s_nNGPHelperTaken, 1) == 0;
	if (!bHelper)
	{
		// Another thread crashing while the helper runs the engine's handler
		// for the first waits for that one (the engine's handler is not
		// reentrant, and on a small stack it would overflow), then goes on as
		// before ("Critical Exception! Called Multiple Times!").
		if (s_nNGPHelperCrash && !NGP_CRWaitHelper())
			return EXCEPTION_CONTINUE_SEARCH;
		NGP_CRReport(ep, GetCurrentThreadId(), nLeft, "CrySystem's handler runs on the crashed thread");
		return s_pNGPPrevFilter ? s_pNGPPrevFilter(ep) : EXCEPTION_CONTINUE_SEARCH;
	}
	InterlockedExchange((LONG *)&s_nNGPHelperCrash, 1);
	// Too little stack for the engine's dialog: the report here while it
	// fits (the threads stay as they were), the engine's handler there.
	bool bReportHere = nLeft >= NGP_CR_REPORT_NEEDS;
	if (bReportHere)
		NGP_CRReport(ep, GetCurrentThreadId(), nLeft, "CrySystem's handler runs on the crash report's helper thread");
	return NGP_CRRunOnHelper(ep, nLeft, !bReportHere);
}

static bool NGP_CRHelperOff()
{
	char sz[8];
	DWORD n = GetEnvironmentVariableA("NGP_CRASH_HELPER", sz, sizeof(sz));
	return n && n < sizeof(sz) && sz[0] == '0';
}

static void NGP_CRStartHelper()
{
	if (NGP_CRHelperOff())
	{
		lstrcpyA(s_szNGPHelperInfo, "helper thread for crashes on small stacks: off (NGP_CRASH_HELPER=0)");
		return;
	}
	s_hNGPHelperGo = CreateEventA(NULL, FALSE, FALSE, NULL);
	s_hNGPHelperDone = CreateEventA(NULL, TRUE, FALSE, NULL);
	if (s_hNGPHelperGo && s_hNGPHelperDone)
		s_hNGPHelper = CreateThread(NULL, NGP_CR_HELPER_STACK, NGP_CRHelperProc, NULL,
			STACK_SIZE_PARAM_IS_A_RESERVATION, &s_nNGPHelperTid);
	if (s_hNGPHelper)
		wsprintfA(s_szNGPHelperInfo, "helper thread for crashes on small stacks (< %u KB left): tid %u",
			NGP_CR_PREV_NEEDS / 1024, s_nNGPHelperTid);
	else
		wsprintfA(s_szNGPHelperInfo, "helper thread for crashes on small stacks: off (error %u)", GetLastError());
}

static bool s_bNGPInstalled = false;

bool NGP_InstallCrashReport()
{
	if (!s_bNGPInstalled)
	{
		s_bNGPInstalled = true;
		NGP_CRStartHelper();
		s_pNGPPrevFilter = SetUnhandledExceptionFilter(NGP_CrashFilter);
	}
	return true;
}

const char *NGP_CrashReportHelperInfo()
{
	return s_szNGPHelperInfo;
}

void NGP_CrashReportShutdown()
{
	if (!s_bNGPInstalled)
		return;
	LPTOP_LEVEL_EXCEPTION_FILTER pCur = SetUnhandledExceptionFilter(s_pNGPPrevFilter);
	if (pCur != NGP_CrashFilter)
		SetUnhandledExceptionFilter(pCur);  // another filter went in on top of ours: leave it
	// The helper leaves only when no crash took it (a crash's waits for it).
	if (s_hNGPHelper && InterlockedExchange((LONG *)&s_nNGPHelperTaken, 1) == 0)
	{
		s_bNGPHelperQuit = true;
		SetEvent(s_hNGPHelperGo);
		WaitForSingleObject(s_hNGPHelper, 5000);
	}
	else if (s_nNGPHelperCrash)
	{
		// A crash's handler runs on the helper and its thread waits in our
		// code: CryGame.dll stays loaded to the end of the process.
		MEMORY_BASIC_INFORMATION mbi;
		char szPath[MAX_PATH];
		if (VirtualQuery((void *)NGP_CrashReportShutdown, &mbi, sizeof(mbi))
			&& GetModuleFileNameA((HMODULE)mbi.AllocationBase, szPath, sizeof(szPath)))
			LoadLibraryA(szPath);
	}
}

static DWORD WINAPI NGP_CRSmallStackProc(LPVOID)
{
	volatile int *p = (volatile int *)0x10;
	return (DWORD)*p;
}

// Recursion the compiler cannot turn into a loop: the call through a
// volatile pointer and the use of the frame after it.
static int NGP_CRRecurse(int n)
{
	volatile char buf[512];
	buf[0] = (char)n;
	int (*volatile pfn)(int) = NGP_CRRecurse;
	return pfn(n + 1) + buf[0];
}

static DWORD WINAPI NGP_CRStackOverflowProc(LPVOID)
{
	return (DWORD)NGP_CRRecurse(0);
}

bool NGP_CrashOnSmallStack(bool bOverflow)
{
	HANDLE h = CreateThread(NULL, NGP_CR_SMALL_STACK, bOverflow ? NGP_CRStackOverflowProc : NGP_CRSmallStackProc, NULL,
		STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
	if (!h)
		return false;
	CloseHandle(h);
	return true;
}
