// [NGP] ANSI <-> wide text at the UI / Lua boundary (CRYGAME_DLL_SPEC.md,
// "UI text and the ANSI code page").
//
// Lua strings are byte strings in the system's ANSI code page (the file
// names the game opens are ANSI too: CP_ACP bytes name the folders).
// The UI keeps text as wide characters:
//  - an edit box widens each typed byte with CP_ACP (CUIEditBox::ProcessInput),
//    so Cyrillic typed under a Russian Windows is U+0430..U+044F;
//  - a Lua string put into a widget or drawn is widened back
//    (CStringTableMgr::AppendToUnicodeString).
// CUISystem::ConvertToString, which gives a widget's text to Lua, kept the low
// byte of each wide character: U+0430 came out as '0', so the name typed as
// "afyypafpY" (Cyrillic) reached Profiles > New as `0DDK?0D?+`, and was
// refused. Narrowing has to undo the widening: NGP_WideCharToAnsi.
//
// The two functions are each other's inverse for every byte a single-byte
// code page defines (checked for 1250..1258 by the desktop driver). A
// multi-byte code page (932, 936, 949, 950, UTF-8) keeps the old reading, one
// wide character per byte: a Lua string put into a widget and read back
// stays whole there (the page's letters would need whole characters per
// byte pair, which a char-by-char narrowing cannot give back).
//
// Narrowing, on a single-byte code page: U+0000..U+007F as they are; a
// character the code page has, as its byte there (Cyrillic, but also the
// few Latin-1 characters a page puts at another byte, e.g. cp1255's
// multiplication sign); else, up to U+00FF, the byte it holds (the Latin-1
// reading of a letter the page lacks); above that '?' -- never the low byte
// of something else, and no best fit: a name must not change into a
// different one.
//
// The code page is a parameter so the desktop driver can test 1251 on any
// machine: tools/tests/ngp_ansi_text_test.cpp (test_ansi_text.py).

#ifndef NGP_ANSI_TEXT_H
#define NGP_ANSI_TEXT_H

#include <windows.h>

#ifndef WC_NO_BEST_FIT_CHARS
#define WC_NO_BEST_FIT_CHARS 0x00000400
#endif

// True when every character of the code page is one byte (CP_ACP counts).
inline bool NGP_CodePageIsSingleByte(unsigned int nCodePage)
{
	CPINFO info;
	if (!GetCPInfo(nCodePage, &info))
		return false;
	return info.MaxCharSize == 1;
}

// One wide character of a widget's text as the byte Lua gets.
inline char NGP_WideCharToAnsi(wchar_t wc, unsigned int nCodePage)
{
	if (wc < 0x80)
		return (char)wc;

	if (NGP_CodePageIsSingleByte(nCodePage))
	{
		char szOut[8];
		BOOL bUsedDefault = FALSE;
		int n = WideCharToMultiByte(nCodePage, WC_NO_BEST_FIT_CHARS, &wc, 1, szOut, sizeof(szOut), "?", &bUsedDefault);
		if (n == 1 && !bUsedDefault)
			return szOut[0];
	}

	if (wc <= 0xFF)
		return (char)wc;
	return '?';
}

// A Lua byte string (nLen bytes of the code page) as wide text: the letters
// the bytes stand for. Writes at most nOutSize - 1 characters and a
// terminator; returns the number of characters. Pure ASCII is copied as it
// is (the HUD widens its text every frame); a multi-byte code page, or a
// string the code page cannot decode, is read one wide character per byte
// (the Latin-1 reading the engine used before).
inline int NGP_AnsiToWide(const char *szAnsi, int nLen, wchar_t *pOut, int nOutSize, unsigned int nCodePage)
{
	if (!pOut || nOutSize < 1)
		return 0;

	pOut[0] = 0;
	if (!szAnsi || nLen <= 0)
		return 0;

	if (nLen > nOutSize - 1)
		nLen = nOutSize - 1;

	int n = 0;
	while (n < nLen && (unsigned char)szAnsi[n] < 0x80)
	{
		pOut[n] = (wchar_t)(unsigned char)szAnsi[n];
		n++;
	}
	if (n == nLen)
	{
		pOut[n] = 0;
		return n;
	}

	if (NGP_CodePageIsSingleByte(nCodePage))
	{
		int nDecoded = MultiByteToWideChar(nCodePage, 0, szAnsi, nLen, pOut, nOutSize - 1);
		if (nDecoded > 0)
		{
			pOut[nDecoded] = 0;
			return nDecoded;
		}
	}

	for (n = 0; n < nLen; n++)
		pOut[n] = (wchar_t)(unsigned char)szAnsi[n];
	pOut[n] = 0;
	return n;
}

#endif // NGP_ANSI_TEXT_H
