//////////////////////////////////////////////////////////////////////
// [NGP] Screen mode -- see NGPWindowMode.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "NGPWindowMode.h"
#include "NGPScreenModeRules.h"
#include "NGPMouseCapture.h"
#include "NGPKeyboardLayout.h"	// WM_INPUTLANGCHANGEREQUEST
#include "NGPInputFocus.h"	// keys let go on focus changes
#include "NGPDeviceWatch.h"	// the device presents windowed (desktop mode back)

static NGP_WindowModeLogFn s_pfnLog = NULL;
static ICVar *s_pScreenMode = NULL;
static ICVar *s_pBorderlessOffered = NULL;	// ngp_screen_borderless
static int s_nLastOffered = -1;			// ngp_screen_borderless after the last tick
static int s_nLastMode = -1;			// ngp_screen_mode after the last tick
static int s_nLastFullscreen = -1;		// r_Fullscreen after the last tick
static bool s_bBorderless = false;		// the window is kept borderless
static HWND s_hWnd = NULL;				// the subclassed game window
static WNDPROC s_pfnPrevWndProc = NULL;
static WORD s_aSavedRamp[3][256];		// the game's gamma while it is in the background
static bool s_bRampSaved = false;
static bool s_bShutDown = false;		// NGP_WindowModeShutdown ran

static void NGP_ModeLog(const char *pszFmt, ...)
{
	if (!s_pfnLog)
		return;
	char szLine[256];
	int n = _snprintf(szLine, sizeof(szLine) - 1, "[NGP] SCREENMODE ");
	va_list args;
	va_start(args, pszFmt);
	_vsnprintf(szLine + n, sizeof(szLine) - 1 - n, pszFmt, args);
	va_end(args);
	szLine[sizeof(szLine) - 1] = 0;
	s_pfnLog(szLine);
}

static const char *NGP_ModeName(int nMode)
{
	switch (nMode)
	{
	case NGP_SCREEN_WINDOWED: return "windowed";
	case NGP_SCREEN_FULLSCREEN: return "fullscreen";
	}
	return "borderless";
}

//////////////////////////////////////////////////////////////////////
// The renderer's windowed-size clamp

// CD3D9Renderer::ChangeResolution (retail XRenderD3D9.dll):
//   if (!bFullScreen) { width = min(width, m_deskwidth - 16);
//                       height = min(height, m_deskheight - 32); }
// The renderer compares r_Width / r_Height with its own size every frame,
// so a clamped desktop-sized window would also reset the device every
// frame. Borderless mode turns the jnz over the clamp into a jmp.
static const unsigned char s_aClampSig[] = {
	0x84, 0xDB,							// test bl, bl (bFullScreen)
	0x75, 0x1E,							// jnz  past the clamp
	0x8B, 0x86, 0x08, 0x68, 0x01, 0x00,	// mov  eax, [esi+m_deskwidth]
	0x83, 0xC0, 0xF0,					// add  eax, -16
	0x3B, 0xF8, 0x7E, 0x02, 0x8B, 0xF8,	// cmp  edi, eax / jle / mov edi, eax
	0x8B, 0x86, 0x0C, 0x68, 0x01, 0x00,	// mov  eax, [esi+m_deskheight]
	0x83, 0xC0, 0xE0,					// add  eax, -32
	0x3B, 0xE8, 0x7E, 0x02, 0x8B, 0xE8	// cmp  ebp, eax / jle / mov ebp, eax
};
#define NGP_CLAMP_JUMP_OFFSET 2
#define NGP_OP_JNZ_SHORT 0x75
#define NGP_OP_JMP_SHORT 0xEB

static unsigned char *s_pClampJump = NULL;	// the jnz, NULL when not found
static const char *s_pszClamp = "not looked for";

static void NGP_FindClamp()
{
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod)
	{
		s_pszClamp = "off: no XRenderD3D9.dll";
		return;
	}
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	const int nSig = sizeof(s_aClampSig);
	unsigned char *pFound = NULL;
	int nFound = 0;
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
			continue;
		unsigned char *p = (unsigned char *)hMod + pSec->VirtualAddress;
		unsigned char *pEnd = p + pSec->Misc.VirtualSize - nSig;
		for (; p < pEnd; p++)
		{
			if (p[0] == s_aClampSig[0] && memcmp(p, s_aClampSig, nSig) == 0)
			{
				pFound = p;
				nFound++;
			}
		}
	}
	if (nFound != 1)
	{
		s_pszClamp = nFound ? "off: the clamp found more than once" : "off: the clamp not found";
		return;
	}
	s_pClampJump = pFound + NGP_CLAMP_JUMP_OFFSET;
	s_pszClamp = "on";
}

// Skips (or restores) the clamp; false when it cannot.
static bool NGP_SkipClamp(bool bSkip)
{
	if (!s_pClampJump)
		return false;
	unsigned char nOp = bSkip ? NGP_OP_JMP_SHORT : NGP_OP_JNZ_SHORT;
	if (*s_pClampJump == nOp)
		return true;
	DWORD nOld = 0;
	if (!VirtualProtect(s_pClampJump, 1, PAGE_EXECUTE_READWRITE, &nOld))
		return false;
	*s_pClampJump = nOp;
	VirtualProtect(s_pClampJump, 1, nOld, &nOld);
	FlushInstructionCache(GetCurrentProcess(), s_pClampJump, 1);
	return true;
}

//////////////////////////////////////////////////////////////////////
// The window

// The window's monitor with its current and its desktop (registry) display
// mode; false when one is not known. The modes come from the display driver,
// so they are read again only for another monitor, after WM_DISPLAYCHANGE
// or 250 ms later (the window is checked every frame).
static HMONITOR s_hModesMon = NULL;
static DWORD s_nModesTime = 0;
static bool s_bModesOk = false;
static DEVMODEA s_dmCur, s_dmReg;
static char s_szModesDevice[CCHDEVICENAME];

static bool NGP_MonitorModes(MONITORINFOEXA *pInfo, DEVMODEA *pCur, DEVMODEA *pReg)
{
	HMONITOR hMon = MonitorFromWindow(s_hWnd, MONITOR_DEFAULTTOPRIMARY);
	memset(pInfo, 0, sizeof(*pInfo));
	pInfo->cbSize = sizeof(*pInfo);
	if (!hMon || !GetMonitorInfoA(hMon, (MONITORINFO *)pInfo))
		return false;
	DWORD nNow = GetTickCount();
	if (hMon != s_hModesMon || nNow - s_nModesTime > 250 || strcmp(pInfo->szDevice, s_szModesDevice))
	{
		s_hModesMon = hMon;
		s_nModesTime = nNow;
		strncpy(s_szModesDevice, pInfo->szDevice, sizeof(s_szModesDevice) - 1);
		s_szModesDevice[sizeof(s_szModesDevice) - 1] = 0;
		memset(&s_dmCur, 0, sizeof(s_dmCur));
		memset(&s_dmReg, 0, sizeof(s_dmReg));
		s_dmCur.dmSize = sizeof(s_dmCur);
		s_dmReg.dmSize = sizeof(s_dmReg);
		s_bModesOk = EnumDisplaySettingsA(pInfo->szDevice, ENUM_CURRENT_SETTINGS, &s_dmCur)
			&& EnumDisplaySettingsA(pInfo->szDevice, ENUM_REGISTRY_SETTINGS, &s_dmReg)
			&& s_dmCur.dmPelsWidth && s_dmCur.dmPelsHeight && s_dmReg.dmPelsWidth && s_dmReg.dmPelsHeight;
	}
	*pCur = s_dmCur;
	*pReg = s_dmReg;
	return s_bModesOk;
}

// NGP_SCREEN_MODE_LEGACY=1 in the environment: the monitor's current mode
// and no desktop mode restore (before 2026-10-16), for comparisons.
static bool NGP_ScreenModeLegacy()
{
	static int s_nLegacy = -1;
	if (s_nLegacy < 0)
	{
		char sz[8];
		DWORD n = GetEnvironmentVariableA("NGP_SCREEN_MODE_LEGACY", sz, sizeof(sz));
		s_nLegacy = (n && n < sizeof(sz) && sz[0] == '1') ? 1 : 0;
		if (s_nLegacy)
			NGP_ModeLog("NGP_SCREEN_MODE_LEGACY=1: borderless sized from the monitor's current mode, no desktop mode restore");
	}
	return s_nLegacy != 0;
}

// The monitor at the desktop's resolution. The root system.cfg starts the
// game fullscreen (VANILLA_ISOLATION_SPEC), so at the first tick the monitor
// is in the fullscreen mode (1280x720) and rcMonitor has that size: a
// borderless window sized from it asked the renderer for 1280x720, then,
// after the display change back, for the desktop size -- a second Reset
// right in that display change (CRYGAME_DLL_SPEC section 34, nested resets).
// While the current mode differs from the registry one, the registry size
// is used, scaled like rcMonitor (a DPI-unaware process sees scaled pixels).
static void NGP_MonitorRect(RECT *pRect)
{
	MONITORINFOEXA mi;
	DEVMODEA dmCur, dmReg;
	if (!NGP_ScreenModeLegacy() && NGP_MonitorModes(&mi, &dmCur, &dmReg))
	{
		*pRect = mi.rcMonitor;
		if (dmCur.dmPelsWidth != dmReg.dmPelsWidth || dmCur.dmPelsHeight != dmReg.dmPelsHeight)
		{
			pRect->right = pRect->left + MulDiv(mi.rcMonitor.right - mi.rcMonitor.left, dmReg.dmPelsWidth, dmCur.dmPelsWidth);
			pRect->bottom = pRect->top + MulDiv(mi.rcMonitor.bottom - mi.rcMonitor.top, dmReg.dmPelsHeight, dmCur.dmPelsHeight);
		}
		return;
	}
	MONITORINFO miPlain;
	miPlain.cbSize = sizeof(miPlain);
	HMONITOR hMon = MonitorFromWindow(s_hWnd, MONITOR_DEFAULTTOPRIMARY);
	if (hMon && GetMonitorInfoA(hMon, &miPlain))
	{
		*pRect = miPlain.rcMonitor;
		return;
	}
	pRect->left = 0;
	pRect->top = 0;
	pRect->right = GetSystemMetrics(SM_CXSCREEN);
	pRect->bottom = GetSystemMetrics(SM_CYSCREEN);
}

int NGP_WindowModeCurrent()
{
	return s_nLastMode;
}

bool NGP_FocusBisectOff(char c)
{
	static char s_szOff[16] = "";
	static bool s_bRead = false;
	if (!s_bRead)
	{
		s_bRead = true;
		DWORD n = GetEnvironmentVariableA("NGP_FOCUS_BISECT", s_szOff, sizeof(s_szOff));
		if (!n || n >= sizeof(s_szOff))
			s_szOff[0] = 0;
		if (s_szOff[0])
			NGP_ModeLog("NGP_FOCUS_BISECT=%s: left out%s%s%s", s_szOff, strchr(s_szOff, 'm') ? " the mouse capture" : "",
				strchr(s_szOff, 'k') ? " the keys let go / keyboard taken again" : "",
				strchr(s_szOff, 'c') ? " the cursor shown in the background" : "");
	}
	return c && strchr(s_szOff, c) != NULL;
}

void NGP_GetDesktopSize(int *pnWidth, int *pnHeight)
{
	RECT rc;
	NGP_MonitorRect(&rc);
	*pnWidth = rc.right - rc.left;
	*pnHeight = rc.bottom - rc.top;
}

bool NGP_GetWindowInfo(int *pnX, int *pnY, int *pnWidth, int *pnHeight, bool *pbPopup)
{
	RECT rc;
	if (!s_hWnd || !IsWindow(s_hWnd) || !GetWindowRect(s_hWnd, &rc))
		return false;
	*pnX = rc.left;
	*pnY = rc.top;
	*pnWidth = rc.right - rc.left;
	*pnHeight = rc.bottom - rc.top;
	LONG nStyle = GetWindowLongA(s_hWnd, GWL_STYLE);
	*pbPopup = (nStyle & WS_POPUP) && !(nStyle & WS_CAPTION);
	return true;
}

// A popup keeps its taskbar button working with the system menu and the
// minimize box; it has no caption or frame either way.
static LONG NGP_BorderlessStyle(LONG nStyle)
{
	return (nStyle & (WS_VISIBLE | WS_MINIMIZE | WS_DISABLED)) | WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX;
}

// A popup without caption or sizing frame.
static bool NGP_IsBorderlessStyle(LONG nStyle)
{
	return (nStyle & WS_POPUP) && !(nStyle & (WS_CAPTION | WS_THICKFRAME));
}

// The renderer sets GDI gamma on the whole desktop and puts it back only
// when a fullscreen device is lost; a borderless window loses nothing.
static void NGP_SwapGamma(bool bActive)
{
	HDC hDC = GetDC(NULL);
	if (!hDC)
		return;
	if (!bActive && !s_bRampSaved)
	{
		if (GetDeviceGammaRamp(hDC, s_aSavedRamp))
		{
			WORD aLinear[3][256];
			for (int i = 0; i < 256; i++)
				aLinear[0][i] = aLinear[1][i] = aLinear[2][i] = (WORD)(i << 8);
			SetDeviceGammaRamp(hDC, aLinear);
			s_bRampSaved = true;
		}
	}
	else if (bActive && s_bRampSaved)
	{
		SetDeviceGammaRamp(hDC, s_aSavedRamp);
		s_bRampSaved = false;
	}
	ReleaseDC(NULL, hDC);
}

// The renderer hides the system cursor (ShowCursor(FALSE)) when it creates
// its window fullscreen, and a borderless window stays on screen behind the
// other applications: over it the cursor stayed hidden while the game was in
// the background. While inactive the cursor shows (an arrow over the game);
// the hides come back on activation.
static int s_nCursorShows = 0;		// ShowCursor(TRUE) calls to take back
static bool s_bAppActive = true;

static void NGP_CursorForBackground(bool bActive)
{
	s_bAppActive = bActive;
	if (!bActive)
	{
		int nCount;
		do
		{
			nCount = ShowCursor(TRUE);
			s_nCursorShows++;
		} while (nCount < 0 && s_nCursorShows < 64);
	}
	else
	{
		for (; s_nCursorShows > 0; s_nCursorShows--)
			ShowCursor(FALSE);
	}
}

static LRESULT CALLBACK NGP_ModeWndProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam)
{
	LRESULT nResult = 0;
	if (NGP_MouseCaptureBeforeMessage(hWnd, nMsg, wParam, lParam, &nResult))
		return nResult;
	if (NGP_KeyboardLayoutBeforeMessage(hWnd, nMsg, wParam, lParam, &nResult))
		return nResult;
	if (nMsg == WM_DISPLAYCHANGE)
		s_hModesMon = NULL;  // the monitor's modes are read again
	if (s_bBorderless)
	{
		switch (nMsg)
		{
		case WM_STYLECHANGING:
			// the renderer's AdjustWindowForChange gives a windowed game a caption
			if (wParam == (WPARAM)GWL_STYLE)
			{
				STYLESTRUCT *pStyle = (STYLESTRUCT *)lParam;
				pStyle->styleNew = NGP_BorderlessStyle(pStyle->styleNew);
			}
			break;
		case WM_WINDOWPOSCHANGING:
			// ... and centres it with room for the frame
			{
				WINDOWPOS *pPos = (WINDOWPOS *)lParam;
				bool bMinimising = pPos->x <= -32000 && pPos->y <= -32000;
				bool bZOrderOnly = (pPos->flags & SWP_NOMOVE) && (pPos->flags & SWP_NOSIZE);
				if (!IsIconic(hWnd) && !bMinimising && !bZOrderOnly)
				{
					RECT rc;
					NGP_MonitorRect(&rc);
					pPos->x = rc.left;
					pPos->y = rc.top;
					pPos->cx = rc.right - rc.left;
					pPos->cy = rc.bottom - rc.top;
				}
			}
			break;
		case WM_ACTIVATEAPP:
			NGP_SwapGamma(wParam != 0);
			if (!NGP_FocusBisectOff('c'))
				NGP_CursorForBackground(wParam != 0);
			break;
		case WM_SETCURSOR:
			if (!s_bAppActive && LOWORD(lParam) == HTCLIENT)
			{
				SetCursor(LoadCursorA(NULL, IDC_ARROW));
				return TRUE;
			}
			break;
		}
	}
	nResult = CallWindowProcA(s_pfnPrevWndProc, hWnd, nMsg, wParam, lParam);
	NGP_MouseCaptureAfterMessage(hWnd, nMsg, wParam, lParam);
	NGP_InputFocusAfterMessage(hWnd, nMsg, wParam, lParam);
	return nResult;
}

// Subclasses the renderer's window once; the renderer keeps one window for
// the whole run (a mode change restyles it).
static void NGP_HookWindow(HWND hWnd)
{
	if (s_bShutDown || !hWnd || hWnd == s_hWnd || !IsWindow(hWnd))
		return;
	if (s_hWnd && IsWindow(s_hWnd))
		return;
	WNDPROC pfnOld = (WNDPROC)SetWindowLongA(hWnd, GWL_WNDPROC, (LONG)NGP_ModeWndProc);
	if (!pfnOld)
		return;
	s_pfnPrevWndProc = pfnOld;
	s_hWnd = hWnd;
}

// Keeps CryGame.dll loaded until the process ends: a reference of our own.
static void NGP_PinModule()
{
	MEMORY_BASIC_INFORMATION mbi;
	char szPath[MAX_PATH];
	if (VirtualQuery((void *)NGP_PinModule, &mbi, sizeof(mbi))
		&& GetModuleFileNameA((HMODULE)mbi.AllocationBase, szPath, sizeof(szPath)))
		LoadLibraryA(szPath);
}

void NGP_WindowModeShutdown()
{
	if (s_bShutDown)
		return;
	s_bShutDown = true;
	if (s_bRampSaved)
		NGP_SwapGamma(true);
	NGP_CursorForBackground(true);
	s_bBorderless = false;
	NGP_SkipClamp(false);
	if (!s_hWnd || !IsWindow(s_hWnd))
		return;
	if (GetWindowLongA(s_hWnd, GWL_WNDPROC) == (LONG)NGP_ModeWndProc)
	{
		SetWindowLongA(s_hWnd, GWL_WNDPROC, (LONG)s_pfnPrevWndProc);
		NGP_ModeLog("shut down: window procedure restored");
	}
	else
	{
		NGP_PinModule();
		NGP_ModeLog("shut down: another subclass sits on the game window; CryGame.dll stays loaded to the end");
	}
	s_hWnd = NULL;
	s_pfnLog = NULL;
}

// Puts the window back to a popup covering the monitor when something
// other than the renderer changed it (the subclass catches the renderer).
static void NGP_KeepBorderless()
{
	if (!s_hWnd || IsIconic(s_hWnd))
		return;
	LONG nStyle = GetWindowLongA(s_hWnd, GWL_STYLE);
	LONG nWant = NGP_BorderlessStyle(nStyle);
	RECT rcMon, rcWnd;
	NGP_MonitorRect(&rcMon);
	GetWindowRect(s_hWnd, &rcWnd);
	// only the frame bits: Windows adds others to a top-level window itself
	// (WS_CLIPSIBLINGS), and a whole-style compare would restyle every frame
	bool bStyle = !NGP_IsBorderlessStyle(nStyle);
	bool bRect = memcmp(&rcMon, &rcWnd, sizeof(RECT)) != 0;
	if (!bStyle && !bRect)
		return;
	if (bStyle)
		SetWindowLongA(s_hWnd, GWL_STYLE, nWant);
	SetWindowPos(s_hWnd, NULL, rcMon.left, rcMon.top, rcMon.right - rcMon.left, rcMon.bottom - rcMon.top,
		SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	static int s_nFixes = 0;
	if (++s_nFixes <= 5 || (s_nFixes % 100) == 0)
		NGP_ModeLog("window made borderless %dx%d at %d,%d (style %s, rect %s; %d fixes)",
			rcMon.right - rcMon.left, rcMon.bottom - rcMon.top, rcMon.left, rcMon.top,
			bStyle ? "fixed" : "ok", bRect ? "fixed" : "ok", s_nFixes);
}

// Leaving fullscreen, the monitor can stay in the game's fullscreen mode:
// on 2026-10-16 a start that switched from the root cfg's fullscreen
// 1280x720 to borderless never asked for the desktop size (the monitor
// still reported 1280x720) and showed the picture shifted and cut off (the
// renderer places its window for the desktop width it read at its start).
// Once the device presents windowed, a monitor not in its desktop mode gets
// it back -- once per switch to windowed or borderless.
static bool s_bDesktopModeChecked = false;

static void NGP_RestoreDesktopMode(IRenderer *pRenderer)
{
	if (s_bDesktopModeChecked || NGP_ScreenModeLegacy()
		|| NGP_DeviceWatchWindowed(pRenderer->EF_Query(EFQ_D3DDevice)) != 1)
		return;
	s_bDesktopModeChecked = true;
	MONITORINFOEXA mi;
	DEVMODEA dmCur, dmReg;
	s_hModesMon = NULL;
	if (!NGP_MonitorModes(&mi, &dmCur, &dmReg))
		return;
	if (dmCur.dmPelsWidth == dmReg.dmPelsWidth && dmCur.dmPelsHeight == dmReg.dmPelsHeight)
		return;
	LONG nResult = ChangeDisplaySettingsExA(mi.szDevice, NULL, NULL, 0, NULL);
	s_hModesMon = NULL;
	NGP_ModeLog("desktop mode of %s back: %ux%u -> %ux%u (%s)", mi.szDevice,
		(unsigned int)dmCur.dmPelsWidth, (unsigned int)dmCur.dmPelsHeight,
		(unsigned int)dmReg.dmPelsWidth, (unsigned int)dmReg.dmPelsHeight,
		nResult == DISP_CHANGE_SUCCESSFUL ? "done" : "failed");
}

//////////////////////////////////////////////////////////////////////

void NGP_WindowModeInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog)
{
	s_pfnLog = pfnLog;
	IConsole *pConsole = pSystem ? pSystem->GetIConsole() : NULL;
	if (!pConsole || s_pScreenMode)
		return;
	// A string default, like r_Width: a CVar created with an int default is
	// CVAR_INT, and a Lua write (setglobal, the Video page) lands in its
	// string buffer only -- GetIVal never sees it.
	s_pScreenMode = pConsole->CreateVariable("ngp_screen_mode", "2", VF_DUMPTODISK,
		"Screen mode: 0 = windowed, 1 = fullscreen, 2 = borderless window at the desktop resolution\n"
		"(fullscreen while ngp_screen_borderless is 0). Sets r_Fullscreen (and r_Width / r_Height when borderless).");
	// The borderless mode is switched off for 0.7.0: ngp_screen_mode 2 (0.6.0's
	// default, and the default above) runs fullscreen until NGPlus raises this
	// from NGP_Config.screen_mode.borderless at start (NGPlus.lua, inside
	// CXGame::Init, before the first tick). Not saved: Config is its one store.
	// A string default, as above.
	s_pBorderlessOffered = pConsole->CreateVariable("ngp_screen_borderless", "0", 0,
		"1: the borderless screen mode is offered (Options > Video) and ngp_screen_mode 2 runs it;\n"
		"0: ngp_screen_mode 2 runs fullscreen. NGPlus sets 1 at start when NGP_Config.screen_mode.borderless is 1.");
	NGP_FindClamp();
	// Before NGP_MouseCaptureInit frees the mouse: the window then gets wheel
	// messages, and the loading screen dispatches them before the first tick.
	IRenderer *pRenderer = pSystem->GetIRenderer();
	if (pRenderer)
		NGP_HookWindow((HWND)pRenderer->GetHWND());
	NGP_ModeLog("ngp_screen_mode %d (%s); renderer windowed-size clamp skip %s",
		s_pScreenMode->GetIVal(), NGP_ModeName(s_pScreenMode->GetIVal()), s_pszClamp);
}

// In windowed mode the renderer clamps to the desktop minus the frame;
// the same limit on the CVars keeps it from resizing every frame.
// bApply false: only tells whether a CVar would change.
static bool NGP_KeepSize(ICVar *pWidth, ICVar *pHeight, int nWidth, int nHeight, bool bAtMost, bool bApply)
{
	bool bW = bAtMost ? pWidth->GetIVal() > nWidth : pWidth->GetIVal() != nWidth;
	bool bH = bAtMost ? pHeight->GetIVal() > nHeight : pHeight->GetIVal() != nHeight;
	if (bApply && bW)
		pWidth->Set(nWidth);
	if (bApply && bH)
		pHeight->Set(nHeight);
	return bW || bH;
}

// A change of r_Fullscreen / r_Width / r_Height makes the renderer reset its
// device in its next frame. A Reset cannot work while the game window is
// minimised or the device is lost, and one that failed leaves the device
// unable to make anything until a Reset works -- not even a managed texture:
// on 2026-10-18 19:22 a fullscreen start minimised behind another application
// switched to borderless, three Resets failed, the menu's video texture made
// then had no Direct3D texture, and the first video frame after the device
// came back crashed in the renderer. The switch waits for the window and the
// device; the renderer resets a lost fullscreen device itself once the
// window is back. NGP_SCREEN_MODE_WAIT=0 in the environment: no wait (the
// old behaviour, for red runs).
static int s_nModeWaits = 0;
static int s_nWaitEnv = -1;
static const char *s_pszWaiting = NULL;  // the reason logged for the wait now

// The game's own window (or one of its dialogs) is the foreground window.
static bool NGP_GameInFront()
{
	HWND hFg = GetForegroundWindow();
	DWORD nPid = 0;
	if (hFg)
		GetWindowThreadProcessId(hFg, &nPid);
	return nPid == GetCurrentProcessId();
}

static const char *NGP_SwitchWaitReason(HWND hWnd, IRenderer *pRenderer)
{
	if (s_nWaitEnv < 0)
	{
		char sz[8];
		DWORD n = GetEnvironmentVariableA("NGP_SCREEN_MODE_WAIT", sz, sizeof(sz));
		s_nWaitEnv = (n && n < sizeof(sz) && sz[0] == '0') ? 0 : 1;
		if (!s_nWaitEnv)
			NGP_ModeLog("mode switches do not wait for the window and the device (NGP_SCREEN_MODE_WAIT=0)");
	}
	if (!s_nWaitEnv)
		return NULL;
	if (hWnd && IsIconic(hWnd))
		return "the game window is minimised";
	if (NGP_DeviceWatchReady() == 0)
		return "the device is lost";
	// A fullscreen device of an application in the background is lost even
	// before the window is minimised and TestCooperativeLevel says so: its
	// Reset fails (2026-10-18, boot_minimised: three DEVICELOST Resets with
	// "another app active" and D3D_OK before them). A windowed device resets
	// with another application in front (501 such Resets in the autotest logs).
	if (!NGP_GameInFront() && NGP_DeviceWatchWindowed(pRenderer->EF_Query(EFQ_D3DDevice)) == 0)
		return "another application is in front of the fullscreen game";
	return NULL;
}

int NGP_WindowModeWaits()
{
	return s_nModeWaits;
}

// A borderless mode was switched off (NGP_ScreenModeResolve) and its size
// is no display mode: the size the switch to fullscreen applies. Found once
// at the switch-off, not every frame of a wait for the window.
static bool s_bSwitchedOffSize = false;
static int s_nSwitchedOffW = 0, s_nSwitchedOffH = 0;

// The fullscreen size on the window's monitor for r_Width x r_Height after a
// switched-off borderless mode (NGP_SwitchedOffFullscreenSize); false when it
// stays (also when the monitor's modes are not known).
static bool NGP_SwitchedOffSize(int nWidth, int nHeight, int *pnWidth, int *pnHeight)
{
	MONITORINFOEXA mi;
	DEVMODEA dmCur, dmReg;
	if (!NGP_MonitorModes(&mi, &dmCur, &dmReg))
		return false;
	bool bHasMode = false;
	DEVMODEA dm;
	for (DWORD i = 0; !bHasMode; i++)
	{
		memset(&dm, 0, sizeof(dm));
		dm.dmSize = sizeof(dm);
		if (!EnumDisplaySettingsA(mi.szDevice, i, &dm))
			break;
		bHasMode = (int)dm.dmPelsWidth == nWidth && (int)dm.dmPelsHeight == nHeight;
	}
	return NGP_SwitchedOffFullscreenSize(nWidth, nHeight, bHasMode, (int)dmReg.dmPelsWidth, (int)dmReg.dmPelsHeight,
		pnWidth, pnHeight);
}

void NGP_WindowModeTick(ISystem *pSystem)
{
	if (!s_pScreenMode || !pSystem || s_bShutDown)
		return;
	IConsole *pConsole = pSystem->GetIConsole();
	IRenderer *pRenderer = pSystem->GetIRenderer();
	ICVar *pFull = pConsole ? pConsole->GetCVar("r_Fullscreen") : NULL;
	ICVar *pWidth = pConsole ? pConsole->GetCVar("r_Width") : NULL;
	ICVar *pHeight = pConsole ? pConsole->GetCVar("r_Height") : NULL;
	if (!pRenderer || !pFull || !pWidth || !pHeight)
		return;
	NGP_HookWindow((HWND)pRenderer->GetHWND());

	bool bOffered = s_pBorderlessOffered && s_pBorderlessOffered->GetIVal() != 0;
	if ((bOffered ? 1 : 0) != s_nLastOffered)
	{
		NGP_ModeLog(bOffered ? "borderless mode offered (ngp_screen_borderless 1)"
			: "borderless mode switched off (ngp_screen_borderless 0): ngp_screen_mode 2 runs fullscreen");
		s_nLastOffered = bOffered ? 1 : 0;
	}
	int nAsked = s_pScreenMode->GetIVal();
	int nFull = pFull->GetIVal() ? 1 : 0;
	// out of range: the default; r_Fullscreen changed elsewhere (the
	// console): the mode follows it; borderless while switched off: fullscreen
	bool bSwitchedOff = false;
	int nMode = NGP_ScreenModeResolve(nAsked, bOffered, s_nLastMode, nFull, s_nLastFullscreen, &bSwitchedOff);
	if (nMode != nAsked)
		s_pScreenMode->Set(nMode);
	if (bSwitchedOff)
	{
		NGP_ModeLog("ngp_screen_mode 2 (borderless) is switched off: fullscreen");
		s_bSwitchedOffSize = NGP_SwitchedOffSize(pWidth->GetIVal(), pHeight->GetIVal(),
			&s_nSwitchedOffW, &s_nSwitchedOffH);
	}
	int nWantFull = nMode == NGP_SCREEN_FULLSCREEN ? 1 : 0;
	bool bBorderless = nMode == NGP_SCREEN_BORDERLESS;
	int nDeskW, nDeskH;
	NGP_GetDesktopSize(&nDeskW, &nDeskH);
	// without the clamp patch the renderer's clamp sets the size: ask for it
	bool bClampSkipped = NGP_SkipClamp(bBorderless) && bBorderless;
	int nKeepW = bClampSkipped ? nDeskW : nDeskW - 16;
	int nKeepH = bClampSkipped ? nDeskH : nDeskH - 32;
	bool bSizeChange = nMode != NGP_SCREEN_FULLSCREEN
		&& NGP_KeepSize(pWidth, pHeight, nKeepW, nKeepH, !bBorderless, false);
	// a switched-off borderless window's size goes fullscreen with
	// r_Fullscreen: a size no display mode has becomes the desktop mode
	bool bFullSize = s_bSwitchedOffSize && nWantFull;
	if (nFull != nWantFull || bSizeChange || bFullSize)
	{
		const char *pszWait = NGP_SwitchWaitReason((HWND)pRenderer->GetHWND(), pRenderer);
		if (pszWait)
		{
			if (pszWait != s_pszWaiting)
			{
				s_nModeWaits++;
				NGP_ModeLog("mode %s waits: %s", NGP_ModeName(nMode), pszWait);
			}
			s_pszWaiting = pszWait;
			return;
		}
		if (s_pszWaiting)
			NGP_ModeLog("mode %s goes on: the window and the device are back", NGP_ModeName(nMode));
	}
	s_pszWaiting = NULL;
	s_bSwitchedOffSize = false;
	if (bFullSize)
	{
		NGP_ModeLog("fullscreen size %dx%d: no display mode of the monitor has it, its desktop mode %dx%d",
			pWidth->GetIVal(), pHeight->GetIVal(), s_nSwitchedOffW, s_nSwitchedOffH);
		pWidth->Set(s_nSwitchedOffW);
		pHeight->Set(s_nSwitchedOffH);
	}
	if (nFull != nWantFull)
	{
		pFull->Set(nWantFull);
		nFull = nWantFull;
	}

	if (nMode != NGP_SCREEN_FULLSCREEN)
		NGP_KeepSize(pWidth, pHeight, nKeepW, nKeepH, !bBorderless, true);

	if (nMode != s_nLastMode)
	{
		NGP_ModeLog("mode %s: r_Fullscreen %d, %dx%d, clamp %s", NGP_ModeName(nMode), nFull,
			pWidth->GetIVal(), pHeight->GetIVal(), bClampSkipped ? "skipped" : "kept");
		s_bDesktopModeChecked = false;
	}
	if (nWantFull)
		s_bDesktopModeChecked = false;
	else
		NGP_RestoreDesktopMode(pRenderer);
	if (s_bBorderless && !bBorderless)
	{
		NGP_SwapGamma(true);
		NGP_CursorForBackground(true);
	}
	s_bBorderless = bBorderless;
	// one frame after the switch the renderer has applied it; then the
	// window only needs a fix when the renderer did not touch it
	if (bBorderless && nMode == s_nLastMode)
		NGP_KeepBorderless();
	s_nLastMode = nMode;
	s_nLastFullscreen = nFull;
}
