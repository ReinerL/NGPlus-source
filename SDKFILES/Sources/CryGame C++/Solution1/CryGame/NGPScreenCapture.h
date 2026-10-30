//////////////////////////////////////////////////////////////////////
// [NGP] Back-buffer captures: autotest screenshots and savegame
// thumbnails. Kept in its own translation unit so <d3d9.h> never meets
// the engine headers. See Mods/FarCryNGPlus/specs/AUTOTEST_SPEC.md and
// Mods/FarCryNGPlus/specs/SAVE_THUMBNAILS_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SCREEN_CAPTURE_H
#define NGP_SCREEN_CAPTURE_H

// Writes the current back buffer of pD3DDevice (an IDirect3DDevice9*, as
// returned by IRenderer::EF_Query(EFQ_D3DDevice)) to pszFile as an
// uncompressed 24-bit TGA. Call it after the frame is drawn and before it is
// presented. On failure returns false and fills pszError (static text).
bool NGP_WriteBackBufferTGA(void *pD3DDevice, const char *pszFile, const char **pszError);

// The same as a PNG (photo mode, NGPPngWriter.cpp).
bool NGP_WriteBackBufferPNG(void *pD3DDevice, const char *pszFile, const char **pszError);

// A PNG of 32-bit BGRX pixels, top-down (NGPPngWriter.cpp, GDI+). On
// failure returns false and fills pszError (static text).
bool NGP_WritePNG32(const char *pszFile, const unsigned char *pBits, int nPitch, int w, int h, const char **pszError);
// GDI+ off again (~CXGame); a later PNG starts it anew.
void NGP_PngShutdown();

// The same, box-filtered down to w x h pixels (savegame thumbnails).
// pAvgLuma, when given, gets the mean brightness 0..255 (for the log).
bool NGP_WriteBackBufferThumbTGA(void *pD3DDevice, const char *pszFile, int w, int h, int *pAvgLuma, const char **pszError);

// Reads an uncompressed 24/32-bit TGA (either origin, as written above)
// into a top-down BGRX buffer, 4 bytes per pixel (X = 255). Returns NULL
// when the file is missing or not such a TGA. Free with NGP_FreeTGA32.
unsigned char *NGP_ReadTGA32(const char *pszFile, int *pW, int *pH);
void NGP_FreeTGA32(unsigned char *pPixels);

#endif // NGP_SCREEN_CAPTURE_H
