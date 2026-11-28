//////////////////////////////////////////////////////////////////////
// [NGP] Screen mode: fullscreen, windowed or a borderless window at the
// desktop resolution (CRYGAME_DLL_SPEC.md, section 35).
//
// The CVar ngp_screen_mode (0 = windowed, 1 = fullscreen, 2 = borderless,
// saved in system.cfg) drives r_Fullscreen, and in borderless mode also
// r_Width / r_Height. The retail renderer has no borderless mode: it gives a
// windowed game a caption and shrinks a windowed resolution to the desktop
// minus 16 x 32 pixels. In borderless mode CryGame therefore skips that
// shrink (a code patch in XRenderD3D9.dll), subclasses the game window to
// keep it a captionless popup covering the monitor, and puts the desktop
// gamma back while another application is active.
//
// The borderless mode runs only while ngp_screen_borderless is 1 (NGPlus
// sets it from NGP_Config.screen_mode.borderless; 0 for 0.7.0): else
// ngp_screen_mode 2 runs fullscreen (NGPScreenModeRules.h).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_WINDOW_MODE_H
#define NGP_WINDOW_MODE_H

struct ISystem;

enum
{
	NGP_SCREEN_WINDOWED = 0,
	NGP_SCREEN_FULLSCREEN = 1,
	NGP_SCREEN_BORDERLESS = 2
};

typedef void (*NGP_WindowModeLogFn)(const char *pszLine);

// Registers ngp_screen_mode and subclasses the renderer's window. Call once
// the console exists, before NGP_MouseCaptureInit and the first
// NGP_WindowModeTick.
void NGP_WindowModeInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog);

// Once a frame, before the renderer's frame starts: keeps r_Fullscreen and
// the resolution in line with ngp_screen_mode and the window borderless.
void NGP_WindowModeTick(ISystem *pSystem);

// ngp_screen_mode as the last tick applied it; -1 before the first tick.
int NGP_WindowModeCurrent();

// The size of the monitor the game window is on (the primary one before
// the window exists), in pixels.
void NGP_GetDesktopSize(int *pnWidth, int *pnHeight);

// The game window's rectangle (screen pixels) and whether it is a
// captionless popup; false before the window is known.
bool NGP_GetWindowInfo(int *pnX, int *pnY, int *pnWidth, int *pnHeight, bool *pbPopup);

// When the game shuts down (~CXGame), after NGP_DeviceWatchShutdown (the
// watch's subclass went on top of ours at the first frame): the window
// procedure, the desktop gamma and the renderer's clamp go back.
// CryGame.dll stays loaded when another subclass sits on top of ours.
void NGP_WindowModeShutdown();

// Mode switches that waited for the window to be restored or the device to
// be back (Game:NGPDeviceTest "stats" mode_waits).
int NGP_WindowModeWaits();

// Dead-taskbar bisect (CRYGAME_DLL_SPEC.md section 44): NGP_FOCUS_BISECT in
// the environment names NGPlus focus handling to leave out -- 'm' the mouse
// capture (section 44; the wheel guard stays), 'k' the keys let go and the
// keyboard taken again (section 61), 'c' the cursor shown in the background
// (section 35). True when part c is left out.
bool NGP_FocusBisectOff(char c);

#endif // NGP_WINDOW_MODE_H
