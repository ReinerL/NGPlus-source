//////////////////////////////////////////////////////////////////////
// [NGP] Crash report: on an unhandled exception, every thread's registers
// and the return addresses on its stack go to Mods/FarCryNGPlus/
// crash_report.txt before the engine's own handler runs (which itself
// crashes when the heap is broken: "Critical Exception! Called Multiple
// Times!"). Written without the heap. A crash on a thread with a small
// stack (a display driver's thread: 64 KB) runs the engine's handler on a
// helper thread with a big one. See CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_CRASH_REPORT_H
#define NGP_CRASH_REPORT_H

// Puts the report filter in front of the engine's (call once, after
// CrySystem installed its handler) and starts the helper thread. True when
// installed.
bool NGP_InstallCrashReport();

// For the log: whether the helper thread runs ("helper thread for crashes
// on small stacks" / "... off: NGP_CRASH_HELPER=0" / "... off: <reason>").
const char *NGP_CrashReportHelperInfo();

// Puts the engine's filter back (if ours is still the one installed) and
// ends the helper thread, before CrySystem unloads CryGame.dll.
void NGP_CrashReportShutdown();

// Game:NGPCrashTest("small_stack"): an access violation on a new thread
// with a 64 KB stack, like the display driver's thread of 2026-10-18;
// bOverflow ("stack_overflow"): that thread overflows its stack instead.
// True when the thread started.
bool NGP_CrashOnSmallStack(bool bOverflow);

#endif // NGP_CRASH_REPORT_H
