// [NGP] Default-key brackets out of the game's control hints (CRYGAME_DLL_SPEC
// section 79, HUD_MESSAGES_SPEC.md "Key caps"). The string tables write the
// factory key into the hint itself: "Press THROW to throw grenades (Default
// G)", "(par defaut G)", the Russian "(po umolchaniyu G)". The bottom-left
// messages show the player's own binding on a key cap instead, so while
// Game:NGPHudStripDefaultKey is on, WriteHudString, GetHudStringSize and
// NGPWriteHudStringF cut every "(...)" whose inside holds one of the
// language's words (the mod string NGP_Msg_DefaultWord, "|"-separated
// alternatives, any part of the word) or English "default", compared without
// case, together with the spaces before it. Other brackets stay; a bracket
// left open stays.
// Header-only: ScriptObjectGame.cpp and the desktop test
// (tools/tests/ngp_default_key_strip_test.cpp) include it; `wstring` is the
// includer's std::wstring, CharLowerBuffW is user32's.

#ifndef NGP_DEFAULT_KEY_STRIP_H
#define NGP_DEFAULT_KEY_STRIP_H

// s in lower case (Unicode case mapping, any language)
inline wstring NGP_LowerW(const wstring &s)
{
	wstring r(s);
	if (!r.empty())
		CharLowerBuffW(&r[0], (DWORD)r.size());
	return r;
}

// true when sInsideLow holds one of the "|"-separated sWordsLow
inline bool NGP_HasDefaultWord(const wstring &sInsideLow, const wstring &sWordsLow)
{
	size_t i = 0;
	while (i <= sWordsLow.size())
	{
		size_t j = sWordsLow.find(L'|', i);
		if (j == wstring::npos)
			j = sWordsLow.size();
		if (j > i && sInsideLow.find(sWordsLow.substr(i, j - i)) != wstring::npos)
			return true;
		i = j + 1;
	}
	return false;
}

// Cuts the default-key brackets out of sText; returns how many.
inline int NGP_StripDefaultKey(wstring &sText, const wchar_t *szWords)
{
	wstring sWords(L"default");
	if (szWords && szWords[0])
	{
		sWords += L"|";
		sWords += szWords;
	}
	wstring sWordsLow = NGP_LowerW(sWords);
	int nCuts = 0;
	size_t nFrom = 0;
	for (;;)
	{
		size_t nOpen = sText.find(L'(', nFrom);
		if (nOpen == wstring::npos)
			break;
		size_t nClose = sText.find(L')', nOpen + 1);
		if (nClose == wstring::npos)
			break;
		if (!NGP_HasDefaultWord(NGP_LowerW(sText.substr(nOpen + 1, nClose - nOpen - 1)), sWordsLow))
		{
			nFrom = nOpen + 1;
			continue;
		}
		size_t nStart = nOpen;
		while (nStart > 0 && sText[nStart - 1] == L' ')
			nStart--;
		sText.erase(nStart, nClose + 1 - nStart);
		nCuts++;
		nFrom = nStart;
	}
	// a bracket that opened the text leaves the next word's space first
	if (nCuts)
	{
		size_t nLead = 0;
		while (nLead < sText.size() && sText[nLead] == L' ')
			nLead++;
		if (nLead)
			sText.erase(0, nLead);
	}
	return nCuts;
}

#endif // NGP_DEFAULT_KEY_STRIP_H
