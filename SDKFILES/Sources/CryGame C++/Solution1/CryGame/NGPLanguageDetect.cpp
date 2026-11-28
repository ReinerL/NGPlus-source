//////////////////////////////////////////////////////////////////////
// [NGP] Language of Far Cry string tables and language paks, told from
// their text -- see NGPLanguageDetect.h.
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include "NGPLanguageDetect.h"
#include "NGPInflate.h"		// NGP_Inflate, shared with the save list (section 115)

const char *g_aNGPLanguageTables[3] = { "languages/hud.xml", "languages/training.xml", "languages/menutable.xml" };

static const unsigned NGP_TABLE_MAX = 4 * 1024 * 1024;		// largest string table read
static const unsigned NGP_DIRECTORY_MAX = 16 * 1024 * 1024;	// largest zip directory read (Buka's russian.pak: under 1 MB)

//////////////////////////////////////////////////////////////////////
// UTF-8
//////////////////////////////////////////////////////////////////////

static void NGP_AppendUtf8(std::string &out, unsigned cp)
{
	if (cp < 0x80)
		out += (char)cp;
	else if (cp < 0x800)
	{
		out += (char)(0xC0 | (cp >> 6));
		out += (char)(0x80 | (cp & 0x3F));
	}
	else if (cp < 0x10000)
	{
		out += (char)(0xE0 | (cp >> 12));
		out += (char)(0x80 | ((cp >> 6) & 0x3F));
		out += (char)(0x80 | (cp & 0x3F));
	}
	else
	{
		out += (char)(0xF0 | (cp >> 18));
		out += (char)(0x80 | ((cp >> 12) & 0x3F));
		out += (char)(0x80 | ((cp >> 6) & 0x3F));
		out += (char)(0x80 | (cp & 0x3F));
	}
}

// Code points of a UTF-8 text; a broken sequence gives U+FFFD.
static void NGP_DecodeUtf8(const std::string &s, std::vector<unsigned> &cps)
{
	cps.clear();
	size_t i = 0;
	size_t n = s.size();
	while (i < n)
	{
		unsigned char c = (unsigned char)s[i];
		unsigned cp;
		size_t nExtra;
		if (c < 0x80) { cp = c; nExtra = 0; }
		else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; nExtra = 1; }
		else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; nExtra = 2; }
		else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; nExtra = 3; }
		else { cps.push_back(0xFFFD); i++; continue; }
		bool bOk = i + nExtra < n;
		for (size_t k = 1; bOk && k <= nExtra; k++)
		{
			unsigned char cc = (unsigned char)s[i + k];
			if ((cc & 0xC0) != 0x80)
				bOk = false;
			else
				cp = (cp << 6) | (cc & 0x3F);
		}
		if (!bOk)
		{
			cps.push_back(0xFFFD);
			i++;
			continue;
		}
		cps.push_back(cp);
		i += nExtra + 1;
	}
}

// Lowercase for the Latin, Cyrillic and ASCII letters the classifier counts.
static unsigned NGP_LowerCp(unsigned c)
{
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	if (c >= 0xC0 && c <= 0xDE && c != 0xD7)
		return c + 32;
	if (c == 0x130)
		return 'i';
	if (c == 0x178)
		return 0xFF;
	if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177) || (c >= 0x200 && c <= 0x233))
		return (c & 1) ? c : c + 1;
	if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
		return (c & 1) ? c + 1 : c;
	if (c >= 0x410 && c <= 0x42F)
		return c + 32;
	if (c >= 0x400 && c <= 0x40F)
		return c + 80;
	if ((c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF))
		return (c & 1) ? c : c + 1;
	return c;
}

static std::string NGP_LowerAscii(const std::string &s)
{
	std::string r = s;
	for (size_t i = 0; i < r.size(); i++)
		if (r[i] >= 'A' && r[i] <= 'Z')
			r[i] = (char)(r[i] + 32);
	return r;
}

//////////////////////////////////////////////////////////////////////
// String tables
//////////////////////////////////////////////////////////////////////

// One tag of an XML text.
struct SNGPTag
{
	size_t nStart;		// its '<'
	size_t nEnd;		// after its '>'
	std::string sName;	// lowercase, without an "ss:" prefix
	bool bClose;		// </name>
	bool bEmpty;		// <name ... />
};

// The tag whose '<' is at p. False when it never ends.
static bool NGP_ReadTag(const std::string &xml, size_t p, SNGPTag &tag)
{
	size_t e = xml.find('>', p + 1);
	if (e == std::string::npos)
		return false;
	tag.nStart = p;
	tag.nEnd = e + 1;
	size_t i = p + 1;
	tag.bClose = i < e && xml[i] == '/';
	if (tag.bClose)
		i++;
	size_t nName = i;
	while (i < e && xml[i] != ' ' && xml[i] != '\t' && xml[i] != '\r' && xml[i] != '\n' && xml[i] != '/')
		i++;
	tag.sName = NGP_LowerAscii(xml.substr(nName, i - nName));
	if (tag.sName.compare(0, 3, "ss:") == 0)
		tag.sName.erase(0, 3);
	tag.bEmpty = !tag.bClose && xml[e - 1] == '/';
	return true;
}

// Text of an element's content: tags dropped, entities decoded. One pass:
// an entity is looked for only in the next 10 characters.
static std::string NGP_XmlText(const std::string &s)
{
	std::string out;
	size_t i = 0;
	while (i < s.size())
	{
		char c = s[i];
		if (c == '<')
		{
			size_t e = s.find('>', i);
			if (e == std::string::npos)
				break;
			i = e + 1;
			continue;
		}
		if (c == '&')
		{
			size_t e = i + 1;
			while (e < s.size() && e - i <= 10 && s[e] != ';' && s[e] != '&' && s[e] != '<')
				e++;
			if (e < s.size() && s[e] == ';')
			{
				std::string ent = s.substr(i + 1, e - i - 1);
				unsigned cp = 0;
				bool bKnown = true;
				if (ent == "lt") cp = '<';
				else if (ent == "gt") cp = '>';
				else if (ent == "amp") cp = '&';
				else if (ent == "quot") cp = '"';
				else if (ent == "apos") cp = '\'';
				else if (ent.size() > 1 && ent[0] == '#')
				{
					if (ent[1] == 'x' || ent[1] == 'X')
						cp = (unsigned)strtoul(ent.c_str() + 2, NULL, 16);
					else
						cp = (unsigned)strtoul(ent.c_str() + 1, NULL, 10);
				}
				else
					bKnown = false;
				if (bKnown)
				{
					NGP_AppendUtf8(out, cp);
					i = e + 1;
					continue;
				}
			}
		}
		out += c;
		i++;
	}
	return out;
}

static bool NGP_HasNonSpace(const std::string &s)
{
	for (size_t i = 0; i < s.size(); i++)
		if (s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n')
			return true;
	return false;
}

// A finished row: the title row (the first) is skipped.
static void NGP_AddRow(SNGPTableText &table, int nRow, const std::string *aCells)
{
	if (nRow < 2)
		return;
	table.nRows++;
	if (!table.sText.empty())
		table.sText += '\n';
	if (NGP_HasNonSpace(aCells[2]))
	{
		table.nLocalized++;
		table.sText += aCells[2];
	}
	else
		table.sText += aCells[1];
}

// One pass over the tags (a translation's table is read at every start):
// Row, Cell and Data, with or without the ss: prefix, drive the state; a
// cell counts when it has Data, the first Data of a cell is its text; other
// tags inside Data (<Font> ...) are markup NGP_XmlText drops.
void NGP_ParseStringTable(const std::string &sXml, SNGPTableText &table)
{
	table.nRows = 0;
	table.nLocalized = 0;
	table.sText.clear();

	std::string aCells[3];
	int nRow = 0;
	int nCell = 0;
	bool bInRow = false;
	bool bInCell = false;
	bool bCellHasData = false;
	size_t nData = std::string::npos;	// text start of the open Data element
	size_t p = 0;
	SNGPTag tag;
	while ((p = sXml.find('<', p)) != std::string::npos)
	{
		if (!NGP_ReadTag(sXml, p, tag))
			break;
		p = tag.nEnd;
		if (tag.sName == "row")
		{
			if (bInRow)
			{
				NGP_AddRow(table, nRow, aCells);	// this row's end, or a row left open
				bInRow = false;
			}
			if (tag.bClose)
				continue;
			nRow++;
			nCell = 0;
			aCells[0] = aCells[1] = aCells[2] = "";
			bInCell = false;
			nData = std::string::npos;
			if (tag.bEmpty)
				NGP_AddRow(table, nRow, aCells);
			else
				bInRow = true;
		}
		else if (!bInRow)
			continue;
		else if (tag.sName == "cell")
		{
			bInCell = !tag.bClose && !tag.bEmpty;
			bCellHasData = false;
			nData = std::string::npos;
		}
		else if (tag.sName == "data" && bInCell)
		{
			if (!tag.bClose)
			{
				if (bCellHasData || nData != std::string::npos)
					continue;	// only a cell's first Data
				if (tag.bEmpty)
				{
					if (nCell < 3)
						aCells[nCell] = "";
					nCell++;
					bCellHasData = true;
				}
				else
					nData = tag.nEnd;
			}
			else if (nData != std::string::npos)
			{
				if (nCell < 3)
					aCells[nCell] = NGP_XmlText(sXml.substr(nData, tag.nStart - nData));
				nCell++;
				bCellHasData = true;
				nData = std::string::npos;
			}
		}
	}
	if (bInRow)
		NGP_AddRow(table, nRow, aCells);
}

//////////////////////////////////////////////////////////////////////
// Classifier
//////////////////////////////////////////////////////////////////////

// Letters and short words that tell a Latin-script language. A letter or
// word several languages share weighs less: 12 / (languages that list it).
// Generated from the prototype the thresholds were tuned with
// (tools/tests/language_fixtures.txt, the Steam english/french paks, Buka's
// russian pak).
struct SNGPLatinLanguage
{
	const char *szName;
	const unsigned *pMarks;
	const char **pWords;
};

static const unsigned s_aMarks_english[] = { 0 };
static const unsigned s_aMarks_french[] = { 0x00E9, 0x00E8, 0x00EA, 0x00E7, 0x00E0, 0x00F9, 0x0153, 0x00FB, 0x00EB, 0x00EF, 0x00EE, 0x00E2, 0x00F4, 0 };
static const unsigned s_aMarks_italian[] = { 0x00E0, 0x00E8, 0x00E9, 0x00EC, 0x00F2, 0x00F9, 0 };
static const unsigned s_aMarks_spanish[] = { 0x00F1, 0x00BF, 0x00A1, 0x00E1, 0x00E9, 0x00ED, 0x00F3, 0x00FA, 0 };
static const unsigned s_aMarks_portuguese[] = { 0x00E3, 0x00F5, 0x00E7, 0x00E1, 0x00E9, 0x00ED, 0x00F3, 0x00FA, 0x00E2, 0x00EA, 0x00F4, 0x00E0, 0 };
static const unsigned s_aMarks_german[] = { 0x00E4, 0x00F6, 0x00FC, 0x00DF, 0 };
static const unsigned s_aMarks_polish[] = { 0x0142, 0x0105, 0x0119, 0x015B, 0x017A, 0x017C, 0x0144, 0x00F3, 0x0107, 0 };
static const unsigned s_aMarks_czech[] = { 0x0159, 0x011B, 0x016F, 0x010D, 0x0161, 0x017E, 0x00FD, 0x00E1, 0x00ED, 0x00E9, 0x00FA, 0x0148, 0x0165, 0x010F, 0 };
static const unsigned s_aMarks_slovak[] = { 0x013E, 0x013A, 0x0155, 0x00F4, 0x00E4, 0x010D, 0x0161, 0x017E, 0x00FD, 0x00E1, 0x00ED, 0x00E9, 0x00FA, 0x0148, 0x0165, 0x010F, 0 };
static const unsigned s_aMarks_hungarian[] = { 0x0151, 0x0171, 0x00F6, 0x00FC, 0x00E1, 0x00E9, 0x00ED, 0x00F3, 0x00FA, 0 };
static const unsigned s_aMarks_turkish[] = { 0x011F, 0x0131, 0x015F, 0x00E7, 0x00F6, 0x00FC, 0 };
static const unsigned s_aMarks_romanian[] = { 0x0103, 0x0219, 0x021B, 0x00E2, 0x00EE, 0x015F, 0x0163, 0 };
static const char *s_aWords_english[] = { "the", "and", "to", "of", "you", "your", "is", "in", "for", "with", "on", "not", "this", "that", "are", "it", "be", "have", "all", 0 };
static const char *s_aWords_french[] = { "le", "la", "les", "de", "des", "du", "et", "une", "un", "est", "vous", "pour", "pas", "que", "qui", "dans", "sur", "avec", "ce", "votre", "au", "aux", "ne", "se", "cette", "en", 0 };
static const char *s_aWords_italian[] = { "il", "lo", "la", "gli", "della", "del", "di", "un", "una", "\xC3\xA8", "per", "non", "che", "con", "sono", "pi\xC3\xB9", "nel", "alla", "delle", "si", "al", 0 };
static const char *s_aWords_spanish[] = { "el", "la", "los", "las", "de", "del", "un", "una", "es", "para", "no", "que", "con", "por", "se", "al", "su", "en", "lo", 0 };
static const char *s_aWords_portuguese[] = { "os", "do", "da", "dos", "das", "de", "um", "uma", "\xC3\xA9", "para", "n\xC3\xA3o", "que", "com", "por", "se", "ao", "em", "no", "na", 0 };
static const char *s_aWords_german[] = { "der", "die", "das", "und", "ein", "eine", "ist", "nicht", "zu", "mit", "von", "den", "dem", "sie", "auf", "im", "sich", "f\xC3\xBCr", "wird", 0 };
static const char *s_aWords_polish[] = { "si\xC4\x99", "nie", "na", "do", "to", "\xC5\xBC" "e", "jest", "aby", "oraz", "lub", "przez", "jak", "po", 0 };
static const char *s_aWords_czech[] = { "se", "na", "je", "to", "\xC5\xBE" "e", "do", "pro", "jak", "jsou", "nebo", "ale", "po", 0 };
static const char *s_aWords_slovak[] = { "sa", "na", "je", "to", "\xC5\xBE" "e", "do", "pre", "ako", "s\xC3\xBA", "alebo", "ale", "po", 0 };
static const char *s_aWords_hungarian[] = { "az", "\xC3\xA9s", "egy", "nem", "hogy", "van", "meg", "ez", "el", "is", 0 };
static const char *s_aWords_turkish[] = { "ve", "bir", "bu", "i\xC3\xA7in", "ile", "da", "de", "de\xC4\x9Fil", "\xC3\xA7ok", "daha", 0 };
static const char *s_aWords_romanian[] = { "\xC8\x99i", "\xC3\xAEn", "de", "la", "cu", "nu", "un", "este", "pe", "pentru", "s\xC4\x83", "din", 0 };

static const SNGPLatinLanguage s_aLatin[] =
{
	{ "english", s_aMarks_english, s_aWords_english },
	{ "french", s_aMarks_french, s_aWords_french },
	{ "italian", s_aMarks_italian, s_aWords_italian },
	{ "spanish", s_aMarks_spanish, s_aWords_spanish },
	{ "portuguese", s_aMarks_portuguese, s_aWords_portuguese },
	{ "german", s_aMarks_german, s_aWords_german },
	{ "polish", s_aMarks_polish, s_aWords_polish },
	{ "czech", s_aMarks_czech, s_aWords_czech },
	{ "slovak", s_aMarks_slovak, s_aWords_slovak },
	{ "hungarian", s_aMarks_hungarian, s_aWords_hungarian },
	{ "turkish", s_aMarks_turkish, s_aWords_turkish },
	{ "romanian", s_aMarks_romanian, s_aWords_romanian },
};
static const int NGP_LATIN_COUNT = (int)(sizeof(s_aLatin) / sizeof(s_aLatin[0]));

static void NGP_LatinWeights(std::map<unsigned, int> &marks, std::map<std::string, int> &words)
{
	std::map<unsigned, int> markSets;
	std::map<std::string, int> wordSets;
	for (int i = 0; i < NGP_LATIN_COUNT; i++)
	{
		for (const unsigned *p = s_aLatin[i].pMarks; *p; p++)
			markSets[*p]++;
		for (const char **w = s_aLatin[i].pWords; *w; w++)
			wordSets[*w]++;
	}
	for (std::map<unsigned, int>::iterator it = markSets.begin(); it != markSets.end(); ++it)
		marks[it->first] = 12 / it->second;
	for (std::map<std::string, int>::iterator jt = wordSets.begin(); jt != wordSets.end(); ++jt)
		words[jt->first] = 12 / jt->second;
}

static bool NGP_IsLatinExt(unsigned c)
{
	return c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7;
}

static bool NGP_IsLetter(unsigned c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || NGP_IsLatinExt(c)
		|| (c >= 0x370 && c <= 0x3FF) || (c >= 0x400 && c <= 0x4FF) || (c >= 0x5D0 && c <= 0x5EA)
		|| (c >= 0x600 && c <= 0x6FF) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3040 && c <= 0x30FF)
		|| (c >= 0x3130 && c <= 0x318F) || (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF);
}

static int NGP_Count(const std::map<unsigned, int> &counts, unsigned c)
{
	std::map<unsigned, int>::const_iterator it = counts.find(c);
	return it == counts.end() ? 0 : it->second;
}

static std::string NGP_ClassifyLatin(const std::vector<unsigned> &cps, const std::map<unsigned, int> &counts)
{
	static std::map<unsigned, int> s_markWeight;
	static std::map<std::string, int> s_wordWeight;
	if (s_markWeight.empty())
		NGP_LatinWeights(s_markWeight, s_wordWeight);

	// The listed words in the text, lowercase (only those: a table may hold
	// millions of distinct words).
	std::map<std::string, int> words;
	std::string word;
	int nWordLen = 0;
	for (size_t i = 0; i <= cps.size(); i++)
	{
		unsigned c = i < cps.size() ? cps[i] : 0;
		if (i < cps.size() && NGP_IsLetter(c))
		{
			if (nWordLen < 16)	// the listed words are shorter
				NGP_AppendUtf8(word, NGP_LowerCp(c));
			nWordLen++;
			continue;
		}
		if (nWordLen > 1 && nWordLen < 16 && s_wordWeight.find(word) != s_wordWeight.end())
			words[word]++;
		word.clear();
		nWordLen = 0;
	}

	const char *szBest = "other";
	int nBest = 0;
	int nSecond = 0;
	for (int l = 0; l < NGP_LATIN_COUNT; l++)
	{
		int nScore = 0;
		for (const unsigned *p = s_aLatin[l].pMarks; *p; p++)
			nScore += NGP_Count(counts, *p) * s_markWeight[*p];
		for (const char **w = s_aLatin[l].pWords; *w; w++)
		{
			std::map<std::string, int>::const_iterator it = words.find(*w);
			if (it != words.end())
				nScore += it->second * s_wordWeight[*w];
		}
		if (nScore > nBest)
		{
			nSecond = nBest;
			nBest = nScore;
			szBest = s_aLatin[l].szName;
		}
		else if (nScore > nSecond)
			nSecond = nScore;
	}
	// A clear lead only: 24 is two letters or words only one language has.
	if (nBest < 24 || nBest * 5 < nSecond * 6)
		return "other";
	return szBest;
}

std::string NGP_ClassifyTable(const SNGPTableText &table)
{
	std::vector<unsigned> cps;
	NGP_DecodeUtf8(table.sText, cps);

	int nLatin = 0, nCyr = 0, nKana = 0, nHangul = 0, nHan = 0, nArabic = 0, nGreek = 0, nHebrew = 0;
	int nNonAscii = 0;
	std::map<unsigned, int> counts;	// lowercase letters with diacritics, Cyrillic, ¿ ¡
	for (size_t i = 0; i < cps.size(); i++)
	{
		unsigned c = cps[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
			nLatin++;
		else if (NGP_IsLatinExt(c))
		{
			nLatin++;
			nNonAscii++;
			counts[NGP_LowerCp(c)]++;
		}
		else if (c == 0xBF || c == 0xA1)
			counts[c]++;
		else if (c >= 0x400 && c <= 0x4FF)
		{
			nCyr++;
			counts[NGP_LowerCp(c)]++;
		}
		else if (c >= 0x3040 && c <= 0x30FF)
			nKana++;
		else if ((c >= 0xAC00 && c <= 0xD7AF) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F))
			nHangul++;
		else if (c >= 0x4E00 && c <= 0x9FFF)
			nHan++;
		else if (c >= 0x600 && c <= 0x6FF)
			nArabic++;
		else if (c >= 0x370 && c <= 0x3FF)
			nGreek++;
		else if (c >= 0x5D0 && c <= 0x5EA)
			nHebrew++;
	}
	int nLetters = nLatin + nCyr + nKana + nHangul + nHan + nArabic + nGreek + nHebrew;
	if (nLetters < 30)
		return "";

	if (nCyr * 2 > nLetters)
	{
		int nBe = NGP_Count(counts, 0x45E);										// ў
		int nUk = NGP_Count(counts, 0x457) + NGP_Count(counts, 0x454) + NGP_Count(counts, 0x491);	// ї є ґ
		if (nBe >= 2 && nBe >= nUk)
			return "belarusian";
		if (nUk >= 2 || NGP_Count(counts, 0x456) >= 5)							// і
			return "ukrainian";
		return "russian";
	}
	if (nHangul * 10 > nLetters * 3)
		return "korean";
	if (nKana * 20 > nLetters)
		return "japanese";
	if (nHan * 10 > nLetters * 3)
		return "chinese";
	if (nArabic * 2 > nLetters)
		return "arabic";
	if (nGreek * 2 > nLetters)
		return "greek";
	if (nHebrew * 2 > nLetters)
		return "hebrew";
	if (nLatin * 2 <= nLetters)
		return "other";

	// An English pak leaves the localized cells empty.
	if (nNonAscii * 1000 < nLatin * 3 && table.nRows > 0 && table.nLocalized * 10 <= table.nRows)
		return "english";
	return NGP_ClassifyLatin(cps, counts);
}

std::string NGP_CombineLanguages(const std::vector<std::string> &langs)
{
	bool bOther = false;
	bool bEnglish = false;
	for (size_t i = 0; i < langs.size(); i++)
	{
		const std::string &l = langs[i];
		if (l.empty())
			continue;
		if (l == "other")
			bOther = true;
		else if (l == "english")
			bEnglish = true;
		else
			return l;
	}
	if (bOther)
		return "other";
	return bEnglish ? "english" : "";
}

//////////////////////////////////////////////////////////////////////
// Zip
//////////////////////////////////////////////////////////////////////

struct SNGPZipEntry
{
	std::string sName;		// lowercase, '/' separators
	unsigned nFlags;
	unsigned nMethod;
	unsigned nCompSize;
	unsigned nSize;
	unsigned nLocalOffset;
};

static unsigned NGP_U16(const unsigned char *p)
{
	return p[0] | (p[1] << 8);
}

static unsigned NGP_U32(const unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

static std::string NGP_ZipName(const unsigned char *p, unsigned n)
{
	std::string s((const char *)p, n);
	for (size_t i = 0; i < s.size(); i++)
	{
		if (s[i] == '\\')
			s[i] = '/';
		else if (s[i] >= 'A' && s[i] <= 'Z')
			s[i] = (char)(s[i] + 32);
	}
	while (s.compare(0, 2, "./") == 0)
		s.erase(0, 2);
	while (!s.empty() && s[0] == '/')
		s.erase(0, 1);
	return s;
}

static bool NGP_ReadAt(FILE *f, long nOffset, void *pBuf, size_t n)
{
	if (n == 0)
		return true;
	return fseek(f, nOffset, SEEK_SET) == 0 && fread(pBuf, 1, n, f) == n;
}

static bool NGP_ZipList(FILE *f, long nFileSize, std::vector<SNGPZipEntry> &entries, std::string &sWhy)
{
	long nTail = nFileSize < 65557 ? nFileSize : 65557;	// end record + the longest comment
	if (nTail < 22)
	{
		sWhy = "not a zip";
		return false;
	}
	std::vector<unsigned char> tail(nTail);
	if (!NGP_ReadAt(f, nFileSize - nTail, &tail[0], nTail))
	{
		sWhy = "read error";
		return false;
	}
	long nEnd = -1;
	for (long i = nTail - 22; i >= 0; i--)
	{
		if (tail[i] == 0x50 && tail[i + 1] == 0x4B && tail[i + 2] == 0x05 && tail[i + 3] == 0x06)
		{
			nEnd = i;
			break;
		}
	}
	if (nEnd < 0)
	{
		sWhy = "not a zip";
		return false;
	}
	unsigned nCount = NGP_U16(&tail[nEnd + 10]);
	unsigned nDirSize = NGP_U32(&tail[nEnd + 12]);
	unsigned nDirOffset = NGP_U32(&tail[nEnd + 16]);
	if (nDirOffset > (unsigned)nFileSize || nDirSize > (unsigned)nFileSize - nDirOffset || nDirSize > NGP_DIRECTORY_MAX)
	{
		sWhy = "bad zip directory";
		return false;
	}
	std::vector<unsigned char> dir(nDirSize + 1);
	if (!NGP_ReadAt(f, (long)nDirOffset, &dir[0], nDirSize))
	{
		sWhy = "read error";
		return false;
	}
	unsigned pos = 0;
	for (unsigned i = 0; i < nCount; i++)
	{
		if (pos + 46 > nDirSize || NGP_U32(&dir[pos]) != 0x02014B50)
		{
			sWhy = "bad zip directory";
			return false;
		}
		unsigned nName = NGP_U16(&dir[pos + 28]);
		unsigned nExtra = NGP_U16(&dir[pos + 30]);
		unsigned nComment = NGP_U16(&dir[pos + 32]);
		if (pos + 46 + nName > nDirSize)
		{
			sWhy = "bad zip directory";
			return false;
		}
		SNGPZipEntry e;
		e.nFlags = NGP_U16(&dir[pos + 8]);
		e.nMethod = NGP_U16(&dir[pos + 10]);
		e.nCompSize = NGP_U32(&dir[pos + 20]);
		e.nSize = NGP_U32(&dir[pos + 24]);
		e.nLocalOffset = NGP_U32(&dir[pos + 42]);
		e.sName = NGP_ZipName(&dir[pos + 46], nName);
		entries.push_back(e);
		pos += 46 + nName + nExtra + nComment;
	}
	return true;
}

static bool NGP_ZipRead(FILE *f, long nFileSize, const SNGPZipEntry &e, std::string &out, std::string &sWhy)
{
	if (e.nSize > NGP_TABLE_MAX || e.nCompSize > NGP_TABLE_MAX)
	{
		sWhy = e.sName + " is too large";
		return false;
	}
	if (e.nFlags & 1)
	{
		sWhy = e.sName + " is encrypted";
		return false;
	}
	unsigned char aLocal[30];
	if ((long)e.nLocalOffset > nFileSize - 30 || !NGP_ReadAt(f, (long)e.nLocalOffset, aLocal, 30)
		|| NGP_U32(aLocal) != 0x04034B50)
	{
		sWhy = "bad zip entry " + e.sName;
		return false;
	}
	unsigned nData = e.nLocalOffset + 30 + NGP_U16(aLocal + 26) + NGP_U16(aLocal + 28);
	if (nData > (unsigned)nFileSize || e.nCompSize > (unsigned)nFileSize - nData)
	{
		sWhy = "bad zip entry " + e.sName;
		return false;
	}
	std::string comp(e.nCompSize, '\0');
	if (e.nCompSize && !NGP_ReadAt(f, (long)nData, &comp[0], e.nCompSize))
	{
		sWhy = "read error";
		return false;
	}
	if (e.nMethod == 0)
	{
		out = comp;
		return true;
	}
	if (e.nMethod == 8)
	{
		if (NGP_Inflate(comp, e.nSize, out))
			return true;
		sWhy = "cannot inflate " + e.sName;
		return false;
	}
	sWhy = e.sName + " uses an unknown compression";
	return false;
}

static FILE *NGP_OpenPak(const char *szPath, long &nSize, std::string &sWhy)
{
	FILE *f = fopen(szPath, "rb");
	if (!f)
	{
		sWhy = "cannot open";
		return NULL;
	}
	nSize = -1;
	if (fseek(f, 0, SEEK_END) == 0)
		nSize = ftell(f);
	if (nSize < 0)
	{
		fclose(f);
		sWhy = "too large";
		return NULL;
	}
	return f;
}

// "" when every entry is under languages/, else why not.
static std::string NGP_CheckLanguageEntries(const std::vector<SNGPZipEntry> &entries)
{
	for (size_t i = 0; i < entries.size(); i++)
	{
		const std::string &n = entries[i].sName;
		if (n.find("..") != std::string::npos)
			return "has " + n + " outside languages/";
		if (n.empty() || n == "languages" || n.compare(0, 10, "languages/") == 0)
			continue;
		return "has " + n + " outside languages/";
	}
	return "";
}

std::string NGP_PakOnlyLanguages(const char *szPakPath)
{
	std::string sWhy;
	long nSize;
	FILE *f = NGP_OpenPak(szPakPath, nSize, sWhy);
	if (!f)
		return sWhy;
	std::vector<SNGPZipEntry> entries;
	if (NGP_ZipList(f, nSize, entries, sWhy))
		sWhy = NGP_CheckLanguageEntries(entries);
	fclose(f);
	return sWhy;
}

std::string NGP_PakLanguage(const char *szPakPath, std::string &sWhy)
{
	sWhy = "";
	long nSize;
	FILE *f = NGP_OpenPak(szPakPath, nSize, sWhy);
	if (!f)
		return "";
	std::string sLanguage;
	std::vector<SNGPZipEntry> entries;
	if (NGP_ZipList(f, nSize, entries, sWhy))
	{
		sWhy = NGP_CheckLanguageEntries(entries);
		if (sWhy.empty())
		{
			std::vector<std::string> langs;
			for (int t = 0; t < 3; t++)
			{
				for (size_t i = 0; i < entries.size(); i++)
				{
					if (entries[i].sName != g_aNGPLanguageTables[t])
						continue;
					std::string xml;
					std::string sReadWhy;
					if (NGP_ZipRead(f, nSize, entries[i], xml, sReadWhy))
					{
						SNGPTableText table;
						NGP_ParseStringTable(xml, table);
						langs.push_back(NGP_ClassifyTable(table));
					}
					else
						sWhy = sReadWhy;
					break;
				}
			}
			sLanguage = NGP_CombineLanguages(langs);
			if (sLanguage == "other")
			{
				sLanguage = "";
				sWhy = "a language not told apart";
			}
			else if (sLanguage.empty() && sWhy.empty())
				sWhy = "no string table that tells its language";
		}
	}
	fclose(f);
	if (!sLanguage.empty())
		sWhy = "";
	return sLanguage;
}

//////////////////////////////////////////////////////////////////////
// Scan
//////////////////////////////////////////////////////////////////////

void NGP_ScanLanguagePaks(const char *szDir, const char *szWhere,
	std::vector<SNGPLanguagePak> &paks, std::vector<std::string> &rejected)
{
	std::vector<std::string> names;
	struct _finddata_t fd;
	std::string sPattern = std::string(szDir) + "*.pak";
	intptr_t h = _findfirst(sPattern.c_str(), &fd);
	if (h == -1)
		return;
	do
	{
		// "*.pak" also finds "x.pakbak" through its 8.3 name
		std::string sName = fd.name;
		if (!(fd.attrib & _A_SUBDIR) && sName.size() > 4 && NGP_LowerAscii(sName.substr(sName.size() - 4)) == ".pak")
			names.push_back(sName);
	} while (_findnext(h, &fd) == 0);
	_findclose(h);
	std::sort(names.begin(), names.end());

	std::vector<std::string> stems;
	size_t i;
	for (i = 0; i < names.size(); i++)
		stems.push_back(NGP_LowerAscii(names[i].substr(0, names[i].size() - 4)));

	for (i = 0; i < names.size(); i++)
	{
		const std::string &stem = stems[i];
		char cLast = stem.empty() ? 0 : stem[stem.size() - 1];
		if ((cLast == '1' || cLast == '2') && stem.size() > 1
			&& std::find(stems.begin(), stems.end(), stem.substr(0, stem.size() - 1)) != stems.end())
			continue;	// a patch pak: mounted with its base pak

		SNGPLanguagePak pak;
		pak.sPath = std::string(szDir) + names[i];
		pak.sWhere = szWhere;
		std::string sWhy;
		pak.sLanguage = NGP_PakLanguage(pak.sPath.c_str(), sWhy);
		if (pak.sLanguage.empty())
		{
			rejected.push_back(pak.sPath + ": " + sWhy);
			continue;
		}
		static const char *s_aPatch[2] = { "1", "2" };
		for (int p = 0; p < 2; p++)
		{
			std::vector<std::string>::iterator it = std::find(stems.begin(), stems.end(), stem + s_aPatch[p]);
			if (it == stems.end())
				continue;
			std::string sPatch = std::string(szDir) + names[it - stems.begin()];
			std::string sPatchWhy = NGP_PakOnlyLanguages(sPatch.c_str());
			if (sPatchWhy.empty())
				pak.patches.push_back(sPatch);
			else
				rejected.push_back(sPatch + ": " + sPatchWhy);
		}
		paks.push_back(pak);
	}
}
