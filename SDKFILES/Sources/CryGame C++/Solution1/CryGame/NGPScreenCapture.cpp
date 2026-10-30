//////////////////////////////////////////////////////////////////////
// [NGP] Back-buffer captures: autotest screenshots and savegame
// thumbnails, read straight from the D3D9 back buffer.
//
// Why not IRenderer::ScreenShot (the F12 path): the retail D3D9 renderer
// copies the primary monitor's front buffer and crops it at the window's
// screen position. A window on a monitor left of the primary (negative x)
// or a minimised one (-32000) gives a negative crop size, new[] fails and
// the engine crashes inside CryMalloc (CrySystem.dll). PrintWindow is no
// alternative either: it returns black for the D3D9 window on Windows 11.
// The back buffer holds the finished frame wherever the window is.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <d3d9.h>
#include "NGPScreenCapture.h"

// Rows of a 32-bit BGRX buffer (top-down) go out as 24-bit BGR with a
// top-left origin (descriptor bit 5).
static bool NGP_WriteTGA32(const char *pszFile, const unsigned char *pBits, int nPitch, int w, int h)
{
	FILE *f = fopen(pszFile, "wb");
	if (!f)
		return false;
	unsigned char hdr[18];
	memset(hdr, 0, sizeof(hdr));
	hdr[2] = 2;                       // uncompressed true-colour
	hdr[12] = (unsigned char)(w & 0xFF);
	hdr[13] = (unsigned char)(w >> 8);
	hdr[14] = (unsigned char)(h & 0xFF);
	hdr[15] = (unsigned char)(h >> 8);
	hdr[16] = 24;                     // BGR
	hdr[17] = 0x20;                   // top-left origin
	bool ok = fwrite(hdr, 1, sizeof(hdr), f) == sizeof(hdr);
	unsigned char *pRow = new unsigned char[w * 3];
	for (int y = 0; ok && y < h; y++)
	{
		const unsigned char *src = pBits + y * nPitch;
		for (int x = 0; x < w; x++)
		{
			pRow[x * 3 + 0] = src[x * 4 + 0];
			pRow[x * 3 + 1] = src[x * 4 + 1];
			pRow[x * 3 + 2] = src[x * 4 + 2];
		}
		ok = fwrite(pRow, 1, w * 3, f) == (size_t)(w * 3);
	}
	delete [] pRow;
	fclose(f);
	return ok;
}

// A multisampled back buffer cannot be read back directly: resolve it into a
// plain render target of the same size first. Returns an AddRef'd surface.
static IDirect3DSurface9 *NGP_ResolveSurface(IDirect3DDevice9 *pDev, IDirect3DSurface9 *pBack, const D3DSURFACE_DESC &desc)
{
	if (desc.MultiSampleType == D3DMULTISAMPLE_NONE)
	{
		pBack->AddRef();
		return pBack;
	}
	IDirect3DSurface9 *pResolved = NULL;
	if (FAILED(pDev->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &pResolved, NULL)))
		return NULL;
	if (FAILED(pDev->StretchRect(pBack, NULL, pResolved, NULL, D3DTEXF_NONE)))
	{
		pResolved->Release();
		return NULL;
	}
	return pResolved;
}

// Gets the pixels of a locked copy of the back buffer (32-bit BGRX, top-down).
typedef bool (*NGP_PixelSink)(const unsigned char *pBits, int nPitch, int w, int h, void *pCtx);

static bool NGP_ReadBackBuffer(void *pD3DDevice, NGP_PixelSink pfnSink, void *pCtx, const char **pszError)
{
	*pszError = NULL;
	IDirect3DDevice9 *pDev = (IDirect3DDevice9 *)pD3DDevice;
	if (!pDev)
	{
		*pszError = "no D3D9 device";
		return false;
	}
	IDirect3DSurface9 *pBack = NULL;
	if (FAILED(pDev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &pBack)))
	{
		*pszError = "GetBackBuffer failed";
		return false;
	}
	D3DSURFACE_DESC desc;
	pBack->GetDesc(&desc);
	if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8)
	{
		pBack->Release();
		*pszError = "back buffer is not 32-bit RGB";
		return false;
	}

	bool ok = false;
	IDirect3DSurface9 *pSrc = NGP_ResolveSurface(pDev, pBack, desc);
	IDirect3DSurface9 *pSys = NULL;
	D3DLOCKED_RECT lr;
	if (!pSrc)
		*pszError = "multisample resolve failed";
	else if (FAILED(pDev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &pSys, NULL)))
		*pszError = "CreateOffscreenPlainSurface failed";
	else if (FAILED(pDev->GetRenderTargetData(pSrc, pSys)))
		*pszError = "GetRenderTargetData failed";
	else if (FAILED(pSys->LockRect(&lr, NULL, D3DLOCK_READONLY)))
		*pszError = "LockRect failed";
	else
	{
		ok = pfnSink((const unsigned char *)lr.pBits, lr.Pitch, (int)desc.Width, (int)desc.Height, pCtx);
		pSys->UnlockRect();
		if (!ok)
			*pszError = "cannot write the file";
	}
	if (pSys)
		pSys->Release();
	if (pSrc)
		pSrc->Release();
	pBack->Release();
	return ok;
}

static bool NGP_SinkFullTGA(const unsigned char *pBits, int nPitch, int w, int h, void *pCtx)
{
	return NGP_WriteTGA32((const char *)pCtx, pBits, nPitch, w, h);
}

bool NGP_WriteBackBufferTGA(void *pD3DDevice, const char *pszFile, const char **pszError)
{
	*pszError = NULL;
	if (!pszFile)
	{
		*pszError = "no file name";
		return false;
	}
	return NGP_ReadBackBuffer(pD3DDevice, NGP_SinkFullTGA, (void *)pszFile, pszError);
}

struct NGP_PngShot
{
	const char *pszFile;
	const char *pszError;
};

static bool NGP_SinkFullPNG(const unsigned char *pBits, int nPitch, int w, int h, void *pCtx)
{
	NGP_PngShot *pShot = (NGP_PngShot *)pCtx;
	return NGP_WritePNG32(pShot->pszFile, pBits, nPitch, w, h, &pShot->pszError);
}

bool NGP_WriteBackBufferPNG(void *pD3DDevice, const char *pszFile, const char **pszError)
{
	*pszError = NULL;
	if (!pszFile)
	{
		*pszError = "no file name";
		return false;
	}
	NGP_PngShot shot;
	shot.pszFile = pszFile;
	shot.pszError = NULL;
	bool ok = NGP_ReadBackBuffer(pD3DDevice, NGP_SinkFullPNG, &shot, pszError);
	if (!ok && shot.pszError)
		*pszError = shot.pszError;	// the encoder's reason over "cannot write the file"
	return ok;
}

struct NGP_ThumbShot
{
	const char *pszFile;
	int w, h;
	int nAvgLuma;
};

// Box filter: every thumbnail pixel is the mean of its source rectangle.
static bool NGP_SinkThumbTGA(const unsigned char *pBits, int nPitch, int sw, int sh, void *pCtx)
{
	NGP_ThumbShot *pShot = (NGP_ThumbShot *)pCtx;
	int w = pShot->w;
	int h = pShot->h;
	unsigned char *pOut = new unsigned char[w * h * 4];
	double fLumaSum = 0.0;
	for (int y = 0; y < h; y++)
	{
		int y0 = y * sh / h;
		int y1 = (y + 1) * sh / h;
		if (y1 <= y0)
			y1 = y0 + 1;
		for (int x = 0; x < w; x++)
		{
			int x0 = x * sw / w;
			int x1 = (x + 1) * sw / w;
			if (x1 <= x0)
				x1 = x0 + 1;
			unsigned int b = 0, g = 0, r = 0, n = 0;
			for (int sy = y0; sy < y1; sy++)
			{
				const unsigned char *src = pBits + sy * nPitch + x0 * 4;
				for (int sx = x0; sx < x1; sx++, src += 4)
				{
					b += src[0];
					g += src[1];
					r += src[2];
					n++;
				}
			}
			unsigned char *pDst = pOut + (y * w + x) * 4;
			pDst[0] = (unsigned char)(b / n);
			pDst[1] = (unsigned char)(g / n);
			pDst[2] = (unsigned char)(r / n);
			pDst[3] = 255;
			fLumaSum += 0.299 * pDst[2] + 0.587 * pDst[1] + 0.114 * pDst[0];
		}
	}
	pShot->nAvgLuma = (int)(fLumaSum / (w * h));
	bool ok = NGP_WriteTGA32(pShot->pszFile, pOut, w * 4, w, h);
	delete [] pOut;
	return ok;
}

bool NGP_WriteBackBufferThumbTGA(void *pD3DDevice, const char *pszFile, int w, int h, int *pAvgLuma, const char **pszError)
{
	*pszError = NULL;
	if (!pszFile || w <= 0 || h <= 0)
	{
		*pszError = "bad thumbnail request";
		return false;
	}
	NGP_ThumbShot shot;
	shot.pszFile = pszFile;
	shot.w = w;
	shot.h = h;
	shot.nAvgLuma = 0;
	bool ok = NGP_ReadBackBuffer(pD3DDevice, NGP_SinkThumbTGA, &shot, pszError);
	if (pAvgLuma)
		*pAvgLuma = shot.nAvgLuma;
	return ok;
}

unsigned char *NGP_ReadTGA32(const char *pszFile, int *pW, int *pH)
{
	FILE *f = fopen(pszFile, "rb");
	if (!f)
		return NULL;
	unsigned char hdr[18];
	unsigned char *pOut = NULL;
	if (fread(hdr, 1, sizeof(hdr), f) == sizeof(hdr) && hdr[1] == 0 && hdr[2] == 2 && (hdr[16] == 24 || hdr[16] == 32))
	{
		int w = hdr[12] | (hdr[13] << 8);
		int h = hdr[14] | (hdr[15] << 8);
		int bpp = hdr[16] / 8;
		bool bTopDown = (hdr[17] & 0x20) != 0;
		if (w > 0 && h > 0 && w <= 4096 && h <= 4096 && fseek(f, (long)(sizeof(hdr) + hdr[0]), SEEK_SET) == 0)
		{
			unsigned char *pRow = new unsigned char[w * bpp];
			pOut = new unsigned char[w * h * 4];
			for (int y = 0; y < h; y++)
			{
				if (fread(pRow, 1, w * bpp, f) != (size_t)(w * bpp))
				{
					delete [] pOut;
					pOut = NULL;
					break;
				}
				unsigned char *pDst = pOut + (bTopDown ? y : h - 1 - y) * w * 4;
				for (int x = 0; x < w; x++)
				{
					pDst[x * 4 + 0] = pRow[x * bpp + 0];
					pDst[x * 4 + 1] = pRow[x * bpp + 1];
					pDst[x * 4 + 2] = pRow[x * bpp + 2];
					pDst[x * 4 + 3] = 255;
				}
			}
			delete [] pRow;
			if (pOut)
			{
				*pW = w;
				*pH = h;
			}
		}
	}
	fclose(f);
	return pOut;
}

void NGP_FreeTGA32(unsigned char *pPixels)
{
	delete [] pPixels;
}
