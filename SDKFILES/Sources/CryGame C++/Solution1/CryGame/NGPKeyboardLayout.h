//////////////////////////////////////////////////////////////////////
// [NGP] Keyboard layout switching while the game runs
// (CRYGAME_DLL_SPEC.md, section 48; KEYBOARD_LAYOUT_SPEC.md).
//
// CryInput takes the keyboard with DirectInput in exclusive mode whenever
// the game window is active. dinput8 then eats every key before Windows
// sees it, the layout hotkeys too (Left Alt+Shift, Ctrl+Shift, Win+Space):
// the layout active at the start stayed for the whole run. And CryInput
// builds its key-name table (the characters of every key, behind typing in
// the UI and the console and behind the key names of the bindings) once,
// at its init, with the layout of that moment.
//
// NGPlus watches the keys CryInput posts (a console listener, which sees
// every key in menus and in play), recognises the player's layout hotkey
// the way Windows does (HKCU\Keyboard Layout\Toggle) and asks Windows for
// the switch (WM_INPUTLANGCHANGEREQUEST to the game window, as the
// system's own hotkey handling does). When the game thread's layout has
// changed, by the hotkey or in another window, it has CryInput build its
// key-name table again (NGP_RefreshInputKeyNames, NGPEnginePatch.cpp); the
// caller then refreshes the Controls key names and tells Lua.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_KEYBOARD_LAYOUT_H
#define NGP_KEYBOARD_LAYOUT_H

#include "NGPWindowMode.h"

struct ISystem;
struct IInput;

// From CXGame::Init (not in the editor or a dedicated server): starts
// listening to CryInput's key events.
void NGP_KeyboardLayoutInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog);

// Once a frame (CXGame::Update): true when the game thread's keyboard
// layout differs from the last tick's. CryInput's key-name table is then
// built again for the new layout. The first tick builds it once without
// reporting a change (the layout may have changed between CryInput's init
// and CryGame's).
bool NGP_KeyboardLayoutTick(ISystem *pSystem);

// From the game window's subclass (NGPWindowMode.cpp), before the previous
// window procedure: true when the message is handled (result in *pResult).
// WM_INPUTLANGCHANGEREQUEST goes to DefWindowProc, which makes the switch.
bool NGP_KeyboardLayoutBeforeMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam, LRESULT *pResult);

// From ~CXGame: stops listening.
void NGP_KeyboardLayoutShutdown(ISystem *pSystem);

// For Game:NGPKeyboardLayout: the game thread's layout, the number of
// layout changes seen since the start, the number of switches the hotkeys
// asked for, and whether CryInput's key-name table can be built again.
struct NGPKeyboardLayoutInfo
{
	unsigned int nHKL;
	int nChanges;
	int nRequests;
	bool bKeyNames;
};
void NGP_KeyboardLayoutGetInfo(NGPKeyboardLayoutInfo *pInfo);

// The XKEY code whose name is sName. CryInput's name -> key map
// (IInput::GetKeyID) holds the names of the layout at its init and is never
// rebuilt, so after a switch the names GetKeyName gives
// (Input:GetXKeyPressedName, key names in game.cfg) were not found by the
// binding calls, or named another key (QWERTY -> QWERTZ moves "y"). Before
// any switch: GetKeyID, as vanilla. After one: the key whose name it is in
// the current layout, else GetKeyID. XKEY_NULL when neither knows it.
int NGP_KeyIDFromName(IInput *pInput, const char *sName);

#endif // NGP_KEYBOARD_LAYOUT_H
