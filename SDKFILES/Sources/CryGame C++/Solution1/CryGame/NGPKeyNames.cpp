//////////////////////////////////////////////////////////////////////
// [NGP] Names of the keys that type a character: the layout's letter or
// the key's US name (NGPKeyNames.h; CRYGAME_DLL_SPEC.md, section 55).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdlib.h>
#include <string.h>
#include "NGPKeyNames.h"

// The character keys: XKEY code (CryCommon/IInput.h), DirectInput scan code
// (DIK_*, the keyboard's set-1 scan code, as CryInput's XKEY2DIK maps it) and
// the US layout's character.
struct NGPCharKey
{
	int nXKey;
	unsigned int nScan;
	char cUS;
};

static const NGPCharKey s_aNGPCharKeys[] =
{
	{ 0x17, 0x0B, '0' }, { 0x18, 0x02, '1' }, { 0x19, 0x03, '2' }, { 0x1a, 0x04, '3' },
	{ 0x1b, 0x05, '4' }, { 0x1c, 0x06, '5' }, { 0x1d, 0x07, '6' }, { 0x1e, 0x08, '7' },
	{ 0x1f, 0x09, '8' }, { 0x20, 0x0A, '9' },
	{ 0x21, 0x1E, 'A' }, { 0x22, 0x30, 'B' }, { 0x23, 0x2E, 'C' }, { 0x24, 0x20, 'D' },
	{ 0x25, 0x12, 'E' }, { 0x26, 0x21, 'F' }, { 0x27, 0x22, 'G' }, { 0x28, 0x23, 'H' },
	{ 0x29, 0x17, 'I' }, { 0x2a, 0x24, 'J' }, { 0x2b, 0x25, 'K' }, { 0x2c, 0x26, 'L' },
	{ 0x2d, 0x32, 'M' }, { 0x2e, 0x31, 'N' }, { 0x2f, 0x18, 'O' }, { 0x30, 0x19, 'P' },
	{ 0x31, 0x10, 'Q' }, { 0x32, 0x13, 'R' }, { 0x33, 0x1F, 'S' }, { 0x34, 0x14, 'T' },
	{ 0x35, 0x16, 'U' }, { 0x36, 0x2F, 'V' }, { 0x37, 0x11, 'W' }, { 0x38, 0x2D, 'X' },
	{ 0x39, 0x15, 'Y' }, { 0x3a, 0x2C, 'Z' },
	{ 0x3b, 0x29, '`' },	// XKEY_TILDE, DIK_GRAVE
	{ 0x3c, 0x0C, '-' },	// XKEY_MINUS
	{ 0x3d, 0x0D, '=' },	// XKEY_EQUALS
	{ 0x3e, 0x1A, '[' },	// XKEY_LBRACKET
	{ 0x3f, 0x1B, ']' },	// XKEY_RBRACKET
	{ 0x40, 0x2B, '\\' },	// XKEY_BACKSLASH
	{ 0x41, 0x27, ';' },	// XKEY_SEMICOLON
	{ 0x42, 0x28, '\'' },	// XKEY_APOSTROPHE
	{ 0x43, 0x33, ',' },	// XKEY_COMMA
	{ 0x44, 0x34, '.' },	// XKEY_PERIOD
	{ 0x45, 0x35, '/' },	// XKEY_SLASH
	{ 0x80, 0x56, '\\' },	// XKEY_OEM_102: the ISO key next to Left Shift
};

// The ANSI code pages the game's fonts draw whole (WGL4). Checked against
// every font of english.pak, french.pak and Buka's russian.pak (identical
// files) on 2026-10-18; RADIOSTA (the zoom HUD) lacks Cyrillic letters, but
// no key name is drawn while zoomed.
static const unsigned int s_aNGPFontCodePages[] = { 1250, 1251, 1252, 1253, 1254, 1257 };

static const NGPCharKey *NGP_FindCharKey(int nXKey)
{
	for (int i = 0; i < (int)(sizeof(s_aNGPCharKeys) / sizeof(s_aNGPCharKeys[0])); i++)
	{
		if (s_aNGPCharKeys[i].nXKey == nXKey)
			return &s_aNGPCharKeys[i];
	}
	return NULL;
}

bool NGP_IsCharKey(int nXKey)
{
	return NGP_FindCharKey(nXKey) != NULL;
}

char NGP_KeyUSName(int nXKey)
{
	const NGPCharKey *pKey = NGP_FindCharKey(nXKey);
	return pKey ? pKey->cUS : 0;
}

bool NGP_FontsDrawCodePage(unsigned int nCP)
{
	for (int i = 0; i < (int)(sizeof(s_aNGPFontCodePages) / sizeof(s_aNGPFontCodePages[0])); i++)
	{
		if (s_aNGPFontCodePages[i] == nCP)
			return true;
	}
	return false;
}

unsigned int NGP_LayoutCodePage(unsigned int nHKL)
{
	char szCP[16] = {0};
	LCID nLCID = MAKELCID((WORD)(nHKL & 0xFFFF), SORT_DEFAULT);
	if (!GetLocaleInfoA(nLCID, LOCALE_IDEFAULTANSICODEPAGE, szCP, sizeof(szCP)))
		return 0;
	return (unsigned int)atoi(szCP);
}

// True when wch is a character the fonts draw for a layout of code page
// nLayoutCP: ASCII, or one the code page holds (no best-fit substitute) when
// the fonts draw that code page.
static bool NGP_KeyCharDrawable(wchar_t wch, unsigned int nLayoutCP)
{
	if (wch < 0x80)
		return true;
	if (!NGP_FontsDrawCodePage(nLayoutCP))
		return false;
	char szBytes[8];
	BOOL bDefault = FALSE;
	int n = WideCharToMultiByte(nLayoutCP, WC_NO_BEST_FIT_CHARS, &wch, 1, szBytes, sizeof(szBytes), NULL, &bDefault);
	return n == 1 && !bDefault;
}

// LCMAP_LINGUISTIC_CASING (Windows Vista and later; not in the 2003 PSDK)
#define NGP_LCMAP_LINGUISTIC_CASING 0x01000000

// The capital of wch by the casing rules of language nLangID: Turkish i ->
// I with dot above, dotless i -> I, final sigma -> Sigma (LCMapStringW with
// linguistic casing). Where Windows does not know the flag (before Vista),
// CharUpperBuffW, which knows no language. A letter without a capital
// (sharp s) stays.
static wchar_t NGP_KeyUpper(wchar_t wch, unsigned int nLangID)
{
	wchar_t szwUpper[4] = {0};
	if (LCMapStringW(MAKELCID((WORD)nLangID, SORT_DEFAULT), LCMAP_UPPERCASE | NGP_LCMAP_LINGUISTIC_CASING,
		&wch, 1, szwUpper, 4) == 1)
		return szwUpper[0];
	szwUpper[0] = wch;
	CharUpperBuffW(szwUpper, 1);
	return szwUpper[0];
}

bool NGP_ChooseKeyName(const wchar_t *szwTyped, int nTyped, unsigned int nLangID, unsigned int nLayoutCP, char cUS,
	wchar_t szwName[2])
{
	szwName[0] = (wchar_t)(unsigned char)cUS;
	szwName[1] = 0;
	if ((nTyped != 1 && nTyped != -1) || !szwTyped)
		return false;
	wchar_t wch = szwTyped[0];
	if (wch < 0x20 || (wch >= 0x7F && wch < 0xA0))
		return false;
	// The capital, as Options > Controls always showed one-letter names; the
	// small letter when only it can be drawn (micro sign: its capital is
	// Greek capital mu, which cp1252 lacks)
	wchar_t wchUpper = NGP_KeyUpper(wch, nLangID);
	if (NGP_KeyCharDrawable(wchUpper, nLayoutCP))
	{
		szwName[0] = wchUpper;
		return true;
	}
	if (NGP_KeyCharDrawable(wch, nLayoutCP))
	{
		szwName[0] = wch;
		return true;
	}
	return false;
}

bool NGP_KeyCharName(int nXKey, wchar_t szwName[2], bool *pbLetter)
{
	const NGPCharKey *pKey = NGP_FindCharKey(nXKey);
	if (!pKey)
		return false;
	HKL hkl = GetKeyboardLayout(0);
	UINT nVK = MapVirtualKeyExW(pKey->nScan, 1, hkl);	// MAPVK_VSC_TO_VK
	BYTE aState[256];
	memset(aState, 0, sizeof(aState));
	wchar_t szwTyped[8] = {0};
	int nTyped = 0;
	if (nVK)
	{
		// Flag 4: the keyboard state stays (Windows 10 1607 and later)
		nTyped = ToUnicodeEx(nVK, pKey->nScan, aState, szwTyped, 8, 4, hkl);
		if (nTyped < 0)
		{
			// A dead key. Without flag 4 (before Windows 10 1607) it stays
			// pending and would join the next typed key: the same key once
			// more gives it out. With the flag the second call changes nothing.
			wchar_t szwFlush[8];
			ToUnicodeEx(nVK, pKey->nScan, aState, szwFlush, 8, 4, hkl);
		}
	}
	unsigned int nHKL = (unsigned int)(UINT_PTR)hkl;
	bool bLetter = NGP_ChooseKeyName(szwTyped, nTyped, nHKL & 0xFFFF, NGP_LayoutCodePage(nHKL), pKey->cUS, szwName);
	if (pbLetter)
		*pbLetter = bLetter;
	return true;
}
