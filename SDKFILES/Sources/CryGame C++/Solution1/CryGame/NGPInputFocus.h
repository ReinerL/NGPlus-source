//////////////////////////////////////////////////////////////////////
// [NGP] Keys held across a focus change (CRYGAME_DLL_SPEC.md, section 61).
//
// CryInput keeps the keyboard and the mouse buttons as the state its
// buffered DirectInput events left: a key is down from its press event to
// its release event. While the game window is in the background its devices
// are not acquired, so a key released there never reaches CryInput and stays
// down. The Left Alt of an Alt+Tab is pressed in the game and released in
// the other window: Left Alt is Walk (vanilla game.cfg), so the player
// walked instead of running after every Alt+Tab, until the next Tab press,
// which CryInput takes for an Alt+Tab (its ProcessKey lets a held Left Alt
// go). The SDK launcher (FarCry-Source/FARCRY/Main.cpp) clears the key
// state on every activation change; the retail FarCry.exe does not (autotest
// focus_walk: Left Alt stayed down in the background and after the return).
// NGPlus clears it on a focus loss, after FarCry.exe's own window procedure.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_INPUT_FOCUS_H
#define NGP_INPUT_FOCUS_H

#include "NGPWindowMode.h"

struct ISystem;

// From CXGame::Init (not in the editor or a dedicated server).
void NGP_InputFocusInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog);

// From the game window's subclass (NGPWindowMode.cpp), after the previous
// window procedure. On a focus loss (WM_ACTIVATEAPP / WM_ACTIVATE to
// inactive, WM_KILLFOCUS) CryInput's key state is cleared
// (IInput::ClearKeyState: keyboard, mouse buttons, modifiers) and the keys
// it held are logged ("[NGP] KEYS ..."). On WM_SETFOCUS the keyboard is
// taken again with IInput::SetKeyboardExclusive(true), which reads the lock
// keys' toggles from Windows (the clear zeroed them).
void NGP_InputFocusAfterMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam);

// From ~CXGame: the window subclass may outlive the game (NGPWindowMode.cpp
// leaves it on when another subclass sits on top).
void NGP_InputFocusShutdown();

#endif // NGP_INPUT_FOCUS_H
