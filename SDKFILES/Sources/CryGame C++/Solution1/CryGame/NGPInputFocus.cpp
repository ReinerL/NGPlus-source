//////////////////////////////////////////////////////////////////////
// [NGP] Keys held across a focus change -- see NGPInputFocus.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <string.h>
#include <IInput.h>
#include "NGPInputFocus.h"
#include "NGPWindowMode.h"	// NGP_FocusBisectOff (the bisect of section 44)

#define NGP_KEYBOARD_KEYS 0x100		// the keyboard's XKEY codes are below
#define NGP_MOUSE_BUTTONS 8			// XKEY_MOUSE1 .. XKEY_MOUSE8

static ISystem *s_pSystem = NULL;
static NGP_WindowModeLogFn s_pfnLog = NULL;
static int s_nLogged = 0;

void NGP_InputFocusInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog)
{
	s_pSystem = pSystem;
	s_pfnLog = pfnLog;
}

void NGP_InputFocusShutdown()
{
	s_pSystem = NULL;
	s_pfnLog = NULL;
}

// What a focus loss message is, for the log; NULL for any other message.
static const char *NGP_FocusLossName(UINT nMsg, WPARAM wParam)
{
	switch (nMsg)
	{
	case WM_ACTIVATEAPP:
		return wParam ? NULL : "app deactivated";
	case WM_ACTIVATE:
		return LOWORD(wParam) == WA_INACTIVE ? "window deactivated" : NULL;
	case WM_KILLFOCUS:
		return "focus lost";
	}
	return NULL;
}

// Appends the name of key nKey to szList (comma separated, cut at the end).
static void NGP_AppendKeyName(IInput *pInput, int nKey, char *szList, int nSize)
{
	const char *pszName = pInput->GetKeyName(nKey);
	int nLen = (int)strlen(szList);
	if (!pszName || !pszName[0] || nLen + 2 >= nSize)
		return;
	_snprintf(szList + nLen, nSize - nLen - 1, "%s%s", nLen ? "," : "", pszName);
	szList[nSize - 1] = 0;
}

// The focus is gone: every key CryInput holds is let go, as its release
// will go to the other window; the keys it held are logged.
static void NGP_LetGoOfKeys(IInput *pInput, const char *pszWhat)
{
	char szHeld[160];
	szHeld[0] = 0;
	for (int k = 1; k < NGP_KEYBOARD_KEYS; k++)
	{
		if (pInput->KeyDown(k))
			NGP_AppendKeyName(pInput, k, szHeld, sizeof(szHeld));
	}
	for (int b = 0; b < NGP_MOUSE_BUTTONS; b++)
	{
		if (pInput->MouseDown(XKEY_MOUSE1 + b * XKEY_MOUSE1))
			NGP_AppendKeyName(pInput, XKEY_MOUSE1 + b * XKEY_MOUSE1, szHeld, sizeof(szHeld));
	}
	pInput->ClearKeyState();
	if (szHeld[0] && s_pfnLog && (++s_nLogged <= 40 || (s_nLogged % 100) == 0))
	{
		char szLine[256];
		_snprintf(szLine, sizeof(szLine) - 1, "[NGP] KEYS %s: let go of %s", pszWhat, szHeld);
		szLine[sizeof(szLine) - 1] = 0;
		s_pfnLog(szLine);
	}
}

void NGP_InputFocusAfterMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam)
{
	const char *pszLoss = NGP_FocusLossName(nMsg, wParam);
	if ((!pszLoss && nMsg != WM_SETFOCUS) || NGP_FocusBisectOff('k'))
		return;
	IInput *pInput = s_pSystem ? s_pSystem->GetIInput() : NULL;
	if (!pInput)
		return;
	if (pszLoss)
	{
		NGP_LetGoOfKeys(pInput, pszLoss);
		return;
	}
	// The keyboard focus is back. ClearKeyState also cleared the lock keys'
	// toggles (bit 0 of their state, which CInput::GetKeyName reads: numpad
	// digits type nothing without NumLock's). CXKeyboard::SetExclusive reads
	// them from Windows again, and with no window it does not return early
	// for "already exclusive": it takes the keyboard exclusively again, as
	// FarCry.exe's own activation handling does.
	pInput->SetKeyboardExclusive(true);
}
