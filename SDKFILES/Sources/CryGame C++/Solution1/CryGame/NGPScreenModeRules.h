//////////////////////////////////////////////////////////////////////
// [NGP] The screen mode's rules without engine calls (CRYGAME_DLL_SPEC.md,
// section 35), for NGPWindowMode.cpp and its desktop test
// (Mods/FarCryNGPlus/tools/tests/ngp_screen_mode_rules_test.cpp).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SCREEN_MODE_RULES_H
#define NGP_SCREEN_MODE_RULES_H

#include "NGPWindowMode.h"

// The mode a tick runs for ngp_screen_mode nAsked, with r_Fullscreen nFull
// now and the last tick's mode and r_Fullscreen nLastMode / nLastFull (-1
// before the first tick). A value out of 0..2 is the default: borderless
// when that mode is offered (ngp_screen_borderless 1), else fullscreen.
// r_Fullscreen changed elsewhere (the console) while the mode stayed: the
// mode follows it. Borderless while it is not offered runs fullscreen and
// sets *pbSwitchedOff: 0.6.0 saved borderless as its default, and 0.7.0
// ships with the mode switched off. Checked against nAsked, so a cfg that
// brings 2 with 0.6.0's r_Fullscreen 0 (a profile's) leaves a fullscreen
// game fullscreen. The caller writes a result that differs from nAsked back.
inline int NGP_ScreenModeResolve(int nAsked, bool bBorderlessOffered, int nLastMode, int nFull, int nLastFull,
	bool *pbSwitchedOff)
{
	*pbSwitchedOff = false;
	int nMode = nAsked;
	if (nMode < NGP_SCREEN_WINDOWED || nMode > NGP_SCREEN_BORDERLESS)
		nMode = bBorderlessOffered ? NGP_SCREEN_BORDERLESS : NGP_SCREEN_FULLSCREEN;
	if (nMode == nLastMode && nFull != nLastFull)
		nMode = nFull ? NGP_SCREEN_FULLSCREEN : NGP_SCREEN_WINDOWED;
	if (nMode == NGP_SCREEN_BORDERLESS && !bBorderlessOffered)
	{
		nMode = NGP_SCREEN_FULLSCREEN;
		*pbSwitchedOff = true;
	}
	return nMode;
}

// The fullscreen size after a borderless mode was switched off. A borderless
// window saved the desktop size as Windows reports it to the (DPI-unaware)
// game: on a display scaled above 100 % the scaled size (1536x864 for
// 1920x1080 at 125 %), which no display mode has, and D3D9 makes a fullscreen
// device only at a size of one. So the size stays when the monitor has a
// display mode of it (bMonitorHasMode) or its desktop mode nDeskW x nDeskH is
// not known; else it becomes that desktop mode. True when it changes.
inline bool NGP_SwitchedOffFullscreenSize(int nWidth, int nHeight, bool bMonitorHasMode, int nDeskW, int nDeskH,
	int *pnWidth, int *pnHeight)
{
	*pnWidth = nWidth;
	*pnHeight = nHeight;
	if (bMonitorHasMode || nDeskW <= 0 || nDeskH <= 0 || (nWidth == nDeskW && nHeight == nDeskH))
		return false;
	*pnWidth = nDeskW;
	*pnHeight = nDeskH;
	return true;
}

#endif // NGP_SCREEN_MODE_RULES_H
