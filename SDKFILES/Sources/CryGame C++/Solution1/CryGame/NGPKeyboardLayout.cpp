//////////////////////////////////////////////////////////////////////
// [NGP] Keyboard layout switching while the game runs -- see
// NGPKeyboardLayout.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <IInput.h>
#include "NGPKeyboardLayout.h"
#include "NGPEnginePatch.h"

#ifndef WM_INPUTLANGCHANGEREQUEST
#define WM_INPUTLANGCHANGEREQUEST 0x0050
#endif

// The hotkey chords. The numbers of the first two are the values of
// HKCU\Keyboard Layout\Toggle ("Language Hotkey", on older Windows
// "Hotkey", and "Layout Hotkey"): 1 Left Alt+Shift, 2 Ctrl+Shift, 3 none,
// 4 the grave accent key (Far Cry's console key: not supported).
enum
{
	NGP_HK_NONE = 0,
	NGP_HK_ALTSHIFT = 1,
	NGP_HK_CTRLSHIFT = 2,
	NGP_HK_WINSPACE = 100
};

// What a hotkey switches to
enum
{
	NGP_NEXT_NOTHING = 0,
	NGP_NEXT_LANGUAGE = 1,	// the next layout of another language (Language Hotkey)
	NGP_NEXT_LAYOUT = 2,	// the next layout of the same language (Layout Hotkey)
	NGP_NEXT_ANY = 3		// the next layout in the list (Win+Space)
};

// The modifier keys the chords are made of
enum
{
	NGP_M_LALT, NGP_M_RALT, NGP_M_LSHIFT, NGP_M_RSHIFT,
	NGP_M_LCTRL, NGP_M_RCTRL, NGP_M_LWIN, NGP_M_RWIN, NGP_M_COUNT
};
static const int s_aNGPModKeys[NGP_M_COUNT] = {
	XKEY_LALT, XKEY_RALT, XKEY_LSHIFT, XKEY_RSHIFT,
	XKEY_LCONTROL, XKEY_RCONTROL, XKEY_WIN_LWINDOW, XKEY_WIN_RWINDOW };

static ISystem *s_pSystem = NULL;
static NGP_WindowModeLogFn s_pfnLog = NULL;
static bool s_abDown[NGP_M_COUNT];	// modifiers held (key events seen)
#define NGP_KEYS 0x100					// the keyboard's XKEY codes are below
static bool s_abOtherDown[NGP_KEYS];	// other keys held (key events seen)
static bool s_bChord = false;		// another key is or was held with the modifiers: no switch until all are up
static int s_nArmed = NGP_HK_NONE;	// the chord held now; it switches on the release of one of its keys
static bool s_bListening = false;
static bool s_bTicked = false;
static HKL s_hklKnown = NULL;		// the game thread's layout at the last tick
static int s_nChanges = 0;
static int s_nRequests = 0;
static int s_nLogged = 0;

static void NGP_LayoutLog(const char *pszFmt, ...)
{
	if (!s_pfnLog)
		return;
	if (++s_nLogged > 40 && (s_nLogged % 100) != 0)
		return;
	char szLine[256];
	int n = _snprintf(szLine, sizeof(szLine) - 1, "[NGP] KBLAYOUT ");
	va_list args;
	va_start(args, pszFmt);
	_vsnprintf(szLine + n, sizeof(szLine) - 1 - n, pszFmt, args);
	va_end(args);
	szLine[sizeof(szLine) - 1] = 0;
	s_pfnLog(szLine);
}

static int NGP_ModIndex(int nKey)
{
	for (int m = 0; m < NGP_M_COUNT; m++)
	{
		if (s_aNGPModKeys[m] == nKey)
			return m;
	}
	return -1;
}

static bool NGP_AnyModDown()
{
	for (int m = 0; m < NGP_M_COUNT; m++)
	{
		if (s_abDown[m])
			return true;
	}
	return false;
}

static bool NGP_AnyOtherDown()
{
	for (int k = 0; k < NGP_KEYS; k++)
	{
		if (s_abOtherDown[k])
			return true;
	}
	return false;
}

// Kinds of modifiers held: Left Alt, Right Alt (AltGr), Shift, Ctrl, Win.
static int NGP_HeldKinds()
{
	return (s_abDown[NGP_M_LALT] ? 1 : 0) + (s_abDown[NGP_M_RALT] ? 1 : 0)
		+ ((s_abDown[NGP_M_LSHIFT] || s_abDown[NGP_M_RSHIFT]) ? 1 : 0)
		+ ((s_abDown[NGP_M_LCTRL] || s_abDown[NGP_M_RCTRL]) ? 1 : 0)
		+ ((s_abDown[NGP_M_LWIN] || s_abDown[NGP_M_RWIN]) ? 1 : 0);
}

// Left Alt with a Shift, or a Ctrl with a Shift, and nothing else held:
// Windows' two chords. Right Alt + Shift does not switch (measured on
// Windows 11, as Left Alt + Right Shift and Shift-then-Alt do).
static int NGP_HeldChord()
{
	bool bShift = s_abDown[NGP_M_LSHIFT] || s_abDown[NGP_M_RSHIFT];
	bool bCtrl = s_abDown[NGP_M_LCTRL] || s_abDown[NGP_M_RCTRL];
	if (!bShift || NGP_HeldKinds() != 2)
		return NGP_HK_NONE;
	if (s_abDown[NGP_M_LALT])
		return NGP_HK_ALTSHIFT;
	if (bCtrl)
		return NGP_HK_CTRLSHIFT;
	return NGP_HK_NONE;
}

static bool NGP_OnlyWinHeld()
{
	return (s_abDown[NGP_M_LWIN] || s_abDown[NGP_M_RWIN]) && NGP_HeldKinds() == 1;
}

// A Toggle value: '1'..'4' as a string (REG_SZ, Windows' own) or a number.
static int NGP_ToggleSetting(const char *pszName, int nDefault)
{
	HKEY hKey = NULL;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, "Keyboard Layout\\Toggle", 0, KEY_READ, &hKey) != ERROR_SUCCESS)
		return nDefault;
	char szValue[16] = {0};
	DWORD nType = 0;
	DWORD nSize = sizeof(szValue) - 1;
	int nResult = nDefault;
	if (RegQueryValueExA(hKey, pszName, NULL, &nType, (LPBYTE)szValue, &nSize) == ERROR_SUCCESS)
	{
		if ((nType == REG_SZ || nType == REG_EXPAND_SZ) && szValue[0] >= '1' && szValue[0] <= '4')
			nResult = szValue[0] - '0';
		else if (nType == REG_DWORD && nSize == sizeof(DWORD))
			nResult = (int)*(DWORD *)szValue;
	}
	RegCloseKey(hKey);
	return nResult;
}

static void NGP_ReadHotkeys(int *pnLanguage, int *pnLayout)
{
	int nLanguage = NGP_ToggleSetting("Language Hotkey", NGP_ToggleSetting("Hotkey", 1));
	// Windows' default for the layouts within a language is Ctrl+Shift,
	// unless that is the language hotkey
	int nLayout = NGP_ToggleSetting("Layout Hotkey", nLanguage == 2 ? 3 : 2);
	if (nLayout == nLanguage)
		nLayout = 3;
	*pnLanguage = nLanguage;
	*pnLayout = nLayout;
}

// The layout nWhich switches to from the game thread's one, or NULL.
static HKL NGP_NextLayout(int nWhich)
{
	HKL aList[64];
	int n = GetKeyboardLayoutList(64, aList);
	HKL hCur = GetKeyboardLayout(0);
	if (n < 2 || nWhich == NGP_NEXT_NOTHING)
		return NULL;
	int iCur = n - 1;	// not in the list: from its first layout on
	for (int i = 0; i < n; i++)
	{
		if (aList[i] == hCur)
			iCur = i;
	}
	for (int j = 1; j <= n; j++)
	{
		HKL h = aList[(iCur + j) % n];
		if (h == hCur)
			continue;
		bool bSameLanguage = LOWORD((DWORD)(UINT_PTR)h) == LOWORD((DWORD)(UINT_PTR)hCur);
		if (nWhich == NGP_NEXT_ANY
			|| (nWhich == NGP_NEXT_LANGUAGE && !bSameLanguage)
			|| (nWhich == NGP_NEXT_LAYOUT && bSameLanguage))
			return h;
	}
	return NULL;
}

static const char *NGP_HotkeyName(int nHotkey)
{
	switch (nHotkey)
	{
	case NGP_HK_ALTSHIFT: return "Left Alt+Shift";
	case NGP_HK_CTRLSHIFT: return "Ctrl+Shift";
	case NGP_HK_WINSPACE: return "Win+Space";
	}
	return "?";
}

// What Windows does for the chord: the switch is asked of the game window,
// whose DefWindowProc makes it (NGP_KeyboardLayoutBeforeMessage). The
// player's setting is read at each press, so a change in Windows' settings
// counts at once.
static void NGP_OnHotkey(int nHotkey)
{
	// i_dinputkeys 0: CryInput reads the keys from Windows' messages, so
	// Windows saw the chord and switches by itself
	IConsole *pConsole = s_pSystem ? s_pSystem->GetIConsole() : NULL;
	ICVar *pDIKeys = pConsole ? pConsole->GetCVar("i_dinputkeys") : NULL;
	if (pDIKeys && pDIKeys->GetIVal() == 0)
		return;
	int nLanguage, nLayout;
	NGP_ReadHotkeys(&nLanguage, &nLayout);
	int nWhich = NGP_NEXT_NOTHING;
	if (nHotkey == NGP_HK_WINSPACE)
		nWhich = NGP_NEXT_ANY;
	else if (nHotkey == nLanguage)
		nWhich = NGP_NEXT_LANGUAGE;
	else if (nHotkey == nLayout)
		nWhich = NGP_NEXT_LAYOUT;
	if (nWhich == NGP_NEXT_NOTHING)
		return;	// not one of the player's hotkeys
	HKL hTarget = NGP_NextLayout(nWhich);
	IRenderer *pRenderer = s_pSystem ? s_pSystem->GetIRenderer() : NULL;
	HWND hWnd = pRenderer ? (HWND)pRenderer->GetHWND() : NULL;
	if (!hTarget || !hWnd)
	{
		NGP_LayoutLog("%s: no layout to switch to", NGP_HotkeyName(nHotkey));
		return;
	}
	PostMessageA(hWnd, WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)hTarget);
	s_nRequests++;
	NGP_LayoutLog("%s: switch to %08X asked", NGP_HotkeyName(nHotkey), (unsigned int)(UINT_PTR)hTarget);
}

//////////////////////////////////////////////////////////////////////
// The chords, as Windows 11 recognises them (measured with SendInput on a
// window without DirectInput): Left Alt+Shift and Ctrl+Shift switch when
// one of their keys is released, in either order of pressing, and not when
// another key went down in between; with Alt still held, each further Shift
// tap switches again. Win+Space switches on the Space press. A key held
// through the chord (W while running) cancels it too: Windows gets its
// auto-repeat in between, DirectInput reports no repeats.
class CNGPLayoutHotkeys : public IInputEventListener
{
public:
	virtual bool OnInputEvent(const SInputEvent &event)
	{
		if (!IS_KEYBOARD_KEY(event.key))
			return false;
		int m = NGP_ModIndex(event.key);
		if (event.type == SInputEvent::KEY_PRESS)
		{
			if (m < 0)
			{
				if (event.key == XKEY_SPACE && NGP_OnlyWinHeld() && !s_bChord)
					NGP_OnHotkey(NGP_HK_WINSPACE);
				else if (NGP_AnyModDown())
					s_bChord = true;
				s_nArmed = NGP_HK_NONE;
				if (event.key < NGP_KEYS)
					s_abOtherDown[event.key] = true;
				return false;
			}
			if (!NGP_AnyModDown())
				s_bChord = NGP_AnyOtherDown();
			s_abDown[m] = true;
			int nChord = NGP_HeldChord();
			if (nChord != NGP_HK_NONE && !s_bChord)
				s_nArmed = nChord;
			else
			{
				s_nArmed = NGP_HK_NONE;
				if (NGP_HeldKinds() >= 2)
					s_bChord = true;
			}
		}
		else if (event.type == SInputEvent::KEY_RELEASE && m < 0)
		{
			if (event.key < NGP_KEYS)
				s_abOtherDown[event.key] = false;
		}
		else if (event.type == SInputEvent::KEY_RELEASE && m >= 0)
		{
			int nArmed = s_nArmed;
			s_nArmed = NGP_HK_NONE;
			s_abDown[m] = false;
			if (!NGP_AnyModDown())
				s_bChord = false;
			if (nArmed != NGP_HK_NONE)
				NGP_OnHotkey(nArmed);
		}
		return false;	// the key goes on to the console, the UI and the game
	}
};
static CNGPLayoutHotkeys s_NGPHotkeys;

void NGP_KeyboardLayoutInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog)
{
	s_pSystem = pSystem;
	s_pfnLog = pfnLog;
	IInput *pInput = pSystem ? pSystem->GetIInput() : NULL;
	if (!pInput || s_bListening)
		return;
	// A console listener gets every key event before the UI (the exclusive
	// listener of the menus) and the action maps
	pInput->AddConsoleEventListener(&s_NGPHotkeys);
	s_bListening = true;
	int nLanguage, nLayout;
	NGP_ReadHotkeys(&nLanguage, &nLayout);
	HKL aList[64];
	NGP_LayoutLog("listening: %d layouts, Language Hotkey %d, Layout Hotkey %d (1 Left Alt+Shift, 2 Ctrl+Shift), Win+Space",
		GetKeyboardLayoutList(64, aList), nLanguage, nLayout);
}

bool NGP_KeyboardLayoutTick(ISystem *pSystem)
{
	IInput *pInput = pSystem ? pSystem->GetIInput() : NULL;
	// A modifier the engine has up is up: CryInput clears Left Alt after
	// Alt+Tab without a release event, and its ClearKeyState (focus
	// changes) drops every key. The tick runs before the frame's input
	// update, so the engine's state holds every event seen so far.
	if (pInput)
	{
		for (int m = 0; m < NGP_M_COUNT; m++)
		{
			if (s_abDown[m] && !pInput->KeyDown(s_aNGPModKeys[m]))
				s_abDown[m] = false;
		}
		for (int k = 1; k < NGP_KEYS; k++)
		{
			if (s_abOtherDown[k] && !pInput->KeyDown(k))
				s_abOtherDown[k] = false;
		}
	}
	// A chord key pressed and released within one input update: CryInput
	// posts the press but no release (its state did not have the key down
	// yet), so the switch is made here, once the engine has the key up.
	if (s_nArmed != NGP_HK_NONE && NGP_HeldChord() != s_nArmed)
	{
		int nArmed = s_nArmed;
		s_nArmed = NGP_HK_NONE;
		IRenderer *pRenderer = pSystem ? pSystem->GetIRenderer() : NULL;
		if (!s_bChord && pRenderer && GetForegroundWindow() == (HWND)pRenderer->GetHWND())
			NGP_OnHotkey(nArmed);
	}
	if (!NGP_AnyModDown())
	{
		s_bChord = false;
		s_nArmed = NGP_HK_NONE;
	}

	HKL hkl = GetKeyboardLayout(0);
	if (s_bTicked && hkl == s_hklKnown)
		return false;
	bool bFirst = !s_bTicked;
	s_bTicked = true;
	s_hklKnown = hkl;
	char szInfo[160];
	NGP_RefreshInputKeyNames(pInput ? (void *)pInput->GetIKeyboard() : NULL, szInfo, sizeof(szInfo));
	NGP_LayoutLog("%s %08X; CryInput key names: %s", bFirst ? "layout at the first frame" : "switched to",
		(unsigned int)(UINT_PTR)hkl, szInfo);
	if (bFirst)
		return false;
	s_nChanges++;
	return true;
}

bool NGP_KeyboardLayoutBeforeMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam, LRESULT *pResult)
{
	if (nMsg != WM_INPUTLANGCHANGEREQUEST)
		return false;
	// DefWindowProc makes the switch (system-wide when Windows does not keep
	// a layout per application window). FarCry.exe's own window procedure is
	// not readable (encrypted on disk); it does not get the chance to drop it.
	*pResult = DefWindowProcA(hWnd, nMsg, wParam, lParam);
	NGP_LayoutLog("switch request %08X: thread layout now %08X", (unsigned int)lParam,
		(unsigned int)(UINT_PTR)GetKeyboardLayout(0));
	return true;
}

void NGP_KeyboardLayoutShutdown(ISystem *pSystem)
{
	IInput *pInput = pSystem ? pSystem->GetIInput() : NULL;
	if (s_bListening && pInput)
		pInput->RemoveConsoleEventListener(&s_NGPHotkeys);
	s_bListening = false;
	s_pfnLog = NULL;
}

void NGP_KeyboardLayoutGetInfo(NGPKeyboardLayoutInfo *pInfo)
{
	pInfo->nHKL = (unsigned int)(UINT_PTR)GetKeyboardLayout(0);
	pInfo->nChanges = s_nChanges;
	pInfo->nRequests = s_nRequests;
	pInfo->bKeyNames = NGP_InputKeyNamesFound();
}

int NGP_KeyIDFromName(IInput *pInput, const char *sName)
{
	if (!pInput || !sName || !sName[0])
		return XKEY_NULL;
	// Before any switch the names are the start's: CryInput's map, as vanilla
	if (s_nChanges == 0)
	{
		int nKey = pInput->GetKeyID(sName);
		if (nKey != XKEY_NULL)
			return nKey;
	}
	// After one, a name is first the key it names now (QWERTY -> QWERTZ moves
	// "y"), then the key it named at the start (a Latin name under Russian)
	char szName[64];
	strncpy(szName, sName, sizeof(szName) - 1);
	szName[sizeof(szName) - 1] = 0;
	_strlwr(szName);	// as GetKeyID; letter names are the lower-case characters
	for (int k = 1; k <= 0x80; k++)	// the keyboard keys (the range StringTableMgr names)
	{
		const char *pszKey = pInput->GetKeyName(k);
		if (pszKey && pszKey[0] && strcmp(pszKey, szName) == 0)
			return k;
	}
	return pInput->GetKeyID(sName);
}
