//////////////////////////////////////////////////////////////////////
// [NGP] Mouse capture in the windowed and borderless screen modes --
// see NGPMouseCapture.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <stdarg.h>
#include "NGPMouseCapture.h"

// The UI's virtual screen (CUISystem, IMouse::Get/SetVScreenX/Y).
#define NGP_VSCREEN_W 800.0f
#define NGP_VSCREEN_H 600.0f
#define NGP_VSCREEN_OFF -100.0f		// the menu cursor off the menu (drawn nowhere, over no widget)

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A		// winuser.h has it only for _WIN32_WINNT >= 0x0400
#endif

static ISystem *s_pSystem = NULL;
static NGP_WindowModeLogFn s_pfnLog = NULL;
static int s_nState = -1;			// NGP_MouseCaptureState()
static bool s_bTicked = false;		// NGP_MouseCaptureTick ran (the window subclass is up from CXGame::Init)
static bool s_bWantFree = false;	// last tick: windowed / borderless and not playing
static POINT s_ptLast;				// the system cursor at the last sync
static bool s_bHaveLast = false;
static bool s_bPinned = false;		// the menu cursor is held off the menu
static POINT s_ptBeforeActivation;	// the cursor before FarCry.exe's activation handling
static bool s_bHaveBeforeActivation = false;
static bool s_bWheelLogged = false;
static int s_nLogged = 0;

static void NGP_MouseLog(const char *pszFmt, ...)
{
	if (!s_pfnLog)
		return;
	if (++s_nLogged > 40 && (s_nLogged % 100) != 0)
		return;
	char szLine[256];
	int n = _snprintf(szLine, sizeof(szLine) - 1, "[NGP] MOUSE ");
	va_list args;
	va_start(args, pszFmt);
	_vsnprintf(szLine + n, sizeof(szLine) - 1 - n, pszFmt, args);
	va_end(args);
	szLine[sizeof(szLine) - 1] = 0;
	s_pfnLog(szLine);
}

static IInput *NGP_Input()
{
	return s_pSystem ? s_pSystem->GetIInput() : NULL;
}

static HWND NGP_GameWindow()
{
	IRenderer *pRenderer = s_pSystem ? s_pSystem->GetIRenderer() : NULL;
	return pRenderer ? (HWND)pRenderer->GetHWND() : NULL;
}

static bool NGP_GameActive(HWND hWnd)
{
	return hWnd && GetForegroundWindow() == hWnd;
}

// The game window's client area in screen pixels; false when empty.
static bool NGP_ClientRect(HWND hWnd, RECT *pRect)
{
	if (!hWnd || !GetClientRect(hWnd, pRect))
		return false;
	MapWindowPoints(hWnd, NULL, (POINT *)pRect, 2);
	return pRect->right > pRect->left && pRect->bottom > pRect->top;
}

// CryInput clamps the menu cursor to the screen every frame: a pinned
// cursor reads back as the top-left corner (GetVScreenX adds 0.5).
static bool NGP_IsClampedPin(IMouse *pMouse)
{
	return pMouse->GetVScreenX() <= 1.0f && pMouse->GetVScreenY() <= 1.0f;
}

// The menu cursor follows the system cursor. Only a moving mouse overrides
// it: scripts set it too (autotests click by script). Moving is the system
// cursor moved or mouse deltas this frame. Runs after CryInput's update,
// which adds this frame's deltas (x4) to the menu cursor: synced before it,
// the UI drew the cursor ahead of the system cursor by the deltas and the
// next sync pulled it back -- a jitter while moving, worst at a level's frame
// rate (PDA). The deltas count because Windows may move the system cursor a
// frame after DirectInput reports the motion.
static void NGP_SyncMenuCursor(IInput *pInput, HWND hWnd)
{
	IMouse *pMouse = pInput->GetIMouse();
	POINT pt;
	RECT rc;
	if (!pMouse || !GetCursorPos(&pt))
		return;
	bool bMoved = !s_bHaveLast || pt.x != s_ptLast.x || pt.y != s_ptLast.y
		|| pMouse->GetDeltaX() != 0.0f || pMouse->GetDeltaY() != 0.0f;
	s_ptLast = pt;
	s_bHaveLast = true;
	if (NGP_ClientRect(hWnd, &rc) && PtInRect(&rc, pt))
	{
		s_bPinned = false;
		if (bMoved)
		{
			pMouse->SetVScreenX((pt.x - rc.left) * NGP_VSCREEN_W / (rc.right - rc.left));
			pMouse->SetVScreenY((pt.y - rc.top) * NGP_VSCREEN_H / (rc.bottom - rc.top));
		}
		return;
	}
	// Over another window the menu cursor leaves the menu, so a click there
	// (it still reaches the game's mouse before the focus moves) presses
	// nothing. Renewed every frame against the clamp, until a script moves it.
	if (!bMoved && (!s_bPinned || !NGP_IsClampedPin(pMouse)))
	{
		s_bPinned = false;
		return;
	}
	pMouse->SetVScreenX(NGP_VSCREEN_OFF);
	pMouse->SetVScreenY(NGP_VSCREEN_OFF);
	s_bPinned = true;
}

// The system cursor to the menu cursor: a menu opened during play shows
// its cursor where the game draws it.
static void NGP_CursorToMenuCursor(IInput *pInput, HWND hWnd)
{
	RECT rc;
	IMouse *pMouse = pInput->GetIMouse();
	if (!pMouse || !NGP_ClientRect(hWnd, &rc))
		return;
	float fX = pMouse->GetVScreenX(), fY = pMouse->GetVScreenY();
	if (fX < 0.0f || fY < 0.0f || fX > NGP_VSCREEN_W || fY > NGP_VSCREEN_H)
		return;
	POINT pt;
	pt.x = rc.left + (LONG)(fX * (rc.right - rc.left) / NGP_VSCREEN_W);
	pt.y = rc.top + (LONG)(fY * (rc.bottom - rc.top) / NGP_VSCREEN_H);
	SetCursorPos(pt.x, pt.y);
	s_ptLast = pt;
	s_bHaveLast = true;
}

static void NGP_Free(IInput *pInput, HWND hWnd, const char *pszWhy)
{
	bool bFromPlay = s_nState == 0;
	pInput->SetMouseExclusive(false);
	s_nState = 1;
	s_bHaveLast = false;
	s_bPinned = false;
	if (bFromPlay)
		NGP_CursorToMenuCursor(pInput, hWnd);
	NGP_MouseLog("free: %s", pszWhy);
}

static void NGP_Capture(IInput *pInput, const char *pszWhy)
{
	pInput->SetMouseExclusive(true);
	s_nState = 0;
	s_bPinned = false;
	NGP_MouseLog("captured: %s", pszWhy);
}

void NGP_MouseCaptureInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog)
{
	s_pSystem = pSystem;
	s_pfnLog = pfnLog;
	IConsole *pConsole = pSystem ? pSystem->GetIConsole() : NULL;
	ICVar *pMode = pConsole ? pConsole->GetCVar("ngp_screen_mode") : NULL;
	IInput *pInput = NGP_Input();
	if (!pMode || !pInput || pMode->GetIVal() == NGP_SCREEN_FULLSCREEN || NGP_FocusBisectOff('m'))
		return;
	// CryInput took the mouse at its init, before CryGame loaded; the main
	// menu comes after the game's own init, which takes seconds.
	pInput->SetMouseExclusive(false);
	NGP_MouseLog("free at game init (ngp_screen_mode %d)", pMode->GetIVal());
}

void NGP_MouseCaptureTick(ISystem *pSystem, int nScreenMode, bool bPlaying)
{
	s_pSystem = pSystem;
	s_bTicked = true;
	IInput *pInput = NGP_Input();
	HWND hWnd = NGP_GameWindow();
	if (!pInput || !hWnd)
		return;
	if (NGP_FocusBisectOff('m'))
		return;  // the vanilla capture (the bisect of section 44)
	if (nScreenMode == NGP_SCREEN_FULLSCREEN)
	{
		// switched to fullscreen while free: back to the vanilla capture
		if (s_nState == 1 && NGP_GameActive(hWnd))
			NGP_Capture(pInput, "fullscreen");
		s_nState = -1;
		s_bWantFree = false;
		return;
	}
	s_bWantFree = !bPlaying;
	if (!NGP_GameActive(hWnd))
	{
		// FarCry.exe's window procedure released it on deactivation and
		// takes it again on activation (NGP_MouseCaptureAfterMessage)
		s_nState = -1;
		s_bHaveLast = false;
		return;
	}
	if (s_bWantFree && s_nState != 1)
		NGP_Free(pInput, hWnd, s_nState == 0 ? "menu opened" : "not playing");
	else if (!s_bWantFree && s_nState != 0)
		NGP_Capture(pInput, "playing");
}

void NGP_MouseCaptureSyncCursor()
{
	IInput *pInput = NGP_Input();
	HWND hWnd = NGP_GameWindow();
	if (s_nState == 1 && pInput && NGP_GameActive(hWnd))
		NGP_SyncMenuCursor(pInput, hWnd);
}

static bool NGP_IsActivation(UINT nMsg, WPARAM wParam)
{
	switch (nMsg)
	{
	case WM_ACTIVATEAPP:
		return wParam != 0;
	case WM_ACTIVATE:
		return LOWORD(wParam) != WA_INACTIVE;
	case WM_SETFOCUS:
		return true;
	}
	return false;
}

static bool NGP_IsDeactivation(UINT nMsg, WPARAM wParam)
{
	switch (nMsg)
	{
	case WM_ACTIVATEAPP:
		return wParam == 0;
	case WM_ACTIVATE:
		return LOWORD(wParam) == WA_INACTIVE;
	case WM_KILLFOCUS:
		return true;
	}
	return false;
}

bool NGP_MouseCaptureBeforeMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam, LRESULT *pResult)
{
	if (nMsg == WM_MOUSEWHEEL)
	{
		// FarCry.exe's window procedure crashes on it (the SDK launcher passes
		// it to IMouse::SetMouseWheelRotation; retail: access violation reading
		// FFFFFFFF at FarCry.exe+0x1376). An exclusive mouse never let it
		// through; a free one does, and so does the wheel over the game in the
		// background. The game reads the wheel from DirectInput's Z axis
		// (menus and weapon switch alike), so nothing is lost.
		if (!s_bWheelLogged && s_pfnLog)
		{
			// once per run, past NGP_MouseLog's cap
			s_bWheelLogged = true;
			s_pfnLog("[NGP] MOUSE wheel message kept from FarCry.exe's window procedure");
		}
		*pResult = 0;
		return true;
	}
	if (nMsg == WM_SETCURSOR && s_nState == 1 && LOWORD(lParam) == HTCLIENT)
	{
		// the game draws the menu cursor itself
		SetCursor(NULL);
		*pResult = TRUE;
		return true;
	}
	if (NGP_IsActivation(nMsg, wParam) && s_bWantFree && !s_bHaveBeforeActivation)
		s_bHaveBeforeActivation = GetCursorPos(&s_ptBeforeActivation) != 0;
	return false;
}

void NGP_MouseCaptureAfterMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam)
{
	if (NGP_FocusBisectOff('m'))
		return;  // the vanilla capture (the bisect of section 44)
	if (NGP_IsDeactivation(nMsg, wParam))
	{
		s_nState = -1;
		s_bHaveBeforeActivation = false;
		return;
	}
	// Before the first tick nothing is decided: FarCry.exe's capture stays
	// until the tick frees the mouse, as without the subclass.
	if (!NGP_IsActivation(nMsg, wParam) || !s_bTicked)
		return;
	IInput *pInput = NGP_Input();
	if (!pInput || !s_bWantFree)
	{
		// FarCry.exe took the mouse exclusively, as playing wants it; taking
		// it again would make dinput keep the window centre as the cursor
		// to give back on deactivation
		s_nState = 0;
		s_bHaveBeforeActivation = false;
		return;
	}
	// FarCry.exe took the mouse exclusively (dinput moved the cursor to the
	// window centre and hid it); not playing, so it goes back at once and
	// the cursor stays where the player clicked or left it
	pInput->SetMouseExclusive(false);
	s_nState = 1;
	s_bHaveLast = false;
	if (s_bHaveBeforeActivation)
	{
		POINT pt;
		if (GetCursorPos(&pt) && (pt.x != s_ptBeforeActivation.x || pt.y != s_ptBeforeActivation.y))
			SetCursorPos(s_ptBeforeActivation.x, s_ptBeforeActivation.y);
	}
	s_bHaveBeforeActivation = false;
}

int NGP_MouseCaptureState()
{
	return s_nState;
}
