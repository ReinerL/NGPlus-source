//////////////////////////////////////////////////////////////////////
// [NGP] PNG files of 32-bit BGRX pixels through GDI+ (gdiplus.dll, in
// every Windows since XP): photo mode's shots (PHOTO_MODE_SPEC.md). Its
// own translation unit: <gdiplus.h> wants the Windows min / max macros
// and meets neither the engine headers nor <d3d9.h> here.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include <gdiplus.h>
#include "NGPScreenCapture.h"

#pragma comment(lib, "gdiplus.lib")

static ULONG_PTR g_nNGPGdiplusToken = 0;
static bool g_bNGPGdiplusFailed = false;

// GDI+ starts at the first PNG, never inside DllMain.
static bool NGP_GdiplusUp()
{
	if (g_nNGPGdiplusToken)
		return true;
	if (g_bNGPGdiplusFailed)
		return false;
	Gdiplus::GdiplusStartupInput input;
	if (Gdiplus::GdiplusStartup(&g_nNGPGdiplusToken, &input, NULL) != Gdiplus::Ok)
	{
		g_nNGPGdiplusToken = 0;
		g_bNGPGdiplusFailed = true;
		return false;
	}
	return true;
}

// The PNG encoder's class id: GDI+'s built-in image/png codec.
static const CLSID NGP_CLSID_PNG = { 0x557cf406, 0x1a04, 0x11d3, { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };

bool NGP_WritePNG32(const char *pszFile, const unsigned char *pBits, int nPitch, int w, int h, const char **pszError)
{
	*pszError = NULL;
	if (!pszFile || !pBits || w <= 0 || h <= 0)
	{
		*pszError = "bad PNG request";
		return false;
	}
	if (!NGP_GdiplusUp())
	{
		*pszError = "GDI+ did not start";
		return false;
	}
	wchar_t wszFile[MAX_PATH];
	if (!MultiByteToWideChar(CP_ACP, 0, pszFile, -1, wszFile, MAX_PATH))
	{
		*pszError = "file name too long";
		return false;
	}
	bool ok = false;
	{
		// PixelFormat32bppRGB is B, G, R, X in memory: the back buffer's own
		// layout; the bitmap only points at the pixels.
		Gdiplus::Bitmap bitmap(w, h, nPitch, PixelFormat32bppRGB, (BYTE *)pBits);
		if (bitmap.GetLastStatus() != Gdiplus::Ok)
			*pszError = "GDI+ bitmap failed";
		else if (bitmap.Save(wszFile, &NGP_CLSID_PNG, NULL) != Gdiplus::Ok)
			*pszError = "GDI+ could not write the PNG";
		else
			ok = true;
	}
	return ok;
}

void NGP_PngShutdown()
{
	if (!g_nNGPGdiplusToken)
		return;
	Gdiplus::GdiplusShutdown(g_nNGPGdiplusToken);
	g_nNGPGdiplusToken = 0;
}
