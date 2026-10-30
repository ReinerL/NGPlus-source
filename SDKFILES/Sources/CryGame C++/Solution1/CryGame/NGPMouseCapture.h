//////////////////////////////////////////////////////////////////////
// [NGP] Mouse capture in the windowed and borderless screen modes
// (CRYGAME_DLL_SPEC.md, section 44).
//
// CryInput takes the mouse with DirectInput in exclusive mode whenever the
// game window is active: dinput8 then eats every mouse event of the whole
// desktop (a low-level hook), moves the cursor to the game window and hides
// it. Right for a fullscreen game; in a window or a borderless window the
// other monitor and the taskbar were dead while the main menu was up, and a
// game started in the background pulled the cursor away from the player.
// Like other games in these modes, NGPlus now captures the mouse only while
// the player plays: before a level runs (intro videos, main menu) and while
// a menu or UI overlay with the cursor is up (pause menu, PDA, load page) the
// mouse is non-exclusive, the menu cursor follows the system cursor, and a
// click outside the game reaches the window under it. Fullscreen keeps the
// vanilla capture.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_MOUSE_CAPTURE_H
#define NGP_MOUSE_CAPTURE_H

#include "NGPWindowMode.h"

struct ISystem;

// From CXGame::Init after NGP_WindowModeInit: releases the exclusive mouse
// CryInput took at its own init (before CryGame loads), unless fullscreen.
void NGP_MouseCaptureInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog);

// Once a frame (CXGame::Update, after NGP_WindowModeTick): nScreenMode is
// ngp_screen_mode, bPlaying whether the player plays (a level runs and no
// menu or UI overlay with the cursor is up).
void NGP_MouseCaptureTick(ISystem *pSystem, int nScreenMode, bool bPlaying);

// Once a frame after the system update (CryInput's update moves the menu
// cursor by the mouse deltas) and before the UI update: while the mouse is
// free, the menu cursor to the system cursor.
void NGP_MouseCaptureSyncCursor();

// From the game window's subclass (NGPWindowMode.cpp). Before the previous
// window procedure: true when the message is handled (result in *pResult).
// WM_MOUSEWHEEL is always handled: FarCry.exe's procedure crashes on it.
bool NGP_MouseCaptureBeforeMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam, LRESULT *pResult);
// After the previous window procedure (FarCry.exe's takes the mouse
// exclusively on every activation).
void NGP_MouseCaptureAfterMessage(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam);

// 1 free (menu), 0 captured (playing), -1 not decided (the game is in the
// background, fullscreen, or before the first frame).
int NGP_MouseCaptureState();

#endif // NGP_MOUSE_CAPTURE_H
