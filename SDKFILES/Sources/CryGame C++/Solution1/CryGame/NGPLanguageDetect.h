//////////////////////////////////////////////////////////////////////
// [NGP] Which language Far Cry text is in, told from the text itself.
//
// The string tables a language pak carries (languages/hud.xml,
// training.xml, menutable.xml) say what the player reads, whatever the pak
// or g_language is called: a translation installed over english.pak is
// Russian here. No engine calls, so CryGame (NGPVanillaIsolation.cpp) and
// the desktop test (Mods/FarCryNGPlus/tools/language_detect_check.py)
// share this file. LOCALIZATION_SPEC.md § 1.7.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_LANGUAGE_DETECT_H
#define NGP_LANGUAGE_DETECT_H

#include <string>
#include <vector>

// The tables that tell a language, in the order they are asked.
extern const char *g_aNGPLanguageTables[3];

// Displayed text of one string table: per row the localized cell, else the
// English one, as CStringTableMgr shows it.
struct SNGPTableText
{
	int nRows;				// data rows (the header row not counted)
	int nLocalized;			// rows with a non-empty localized cell
	std::string sText;		// UTF-8, one row per line

	SNGPTableText() : nRows(0), nLocalized(0) {}
};

// Reads an Excel 2003 XML string table (cells by position: key, English,
// localized; a cell without Data does not count, as in CStringTableMgr).
void NGP_ParseStringTable(const std::string &sXml, SNGPTableText &table);

// The language of one table: a lowercase language name as g_language and
// the pak names spell it ("english", "russian", "polish" ...), "other" for
// text in a language not told apart, "" for too little text.
std::string NGP_ClassifyTable(const SNGPTableText &table);

// The language of several tables ("" = a table not found): the first that
// is neither English nor "other", then "other", then English; "" when none
// could be told. A translation that left the patch pak's English menus in
// place is still that translation.
std::string NGP_CombineLanguages(const std::vector<std::string> &langs);

// The language of a language pak by its own tables; "" when it is not one,
// sWhy then says why (unreadable, not a zip, an entry outside languages/,
// no string table, a language not told apart).
std::string NGP_PakLanguage(const char *szPakPath, std::string &sWhy);

// "" when every entry of the pak is under languages/ (a pak with other
// files would override game data when mounted), else why not.
std::string NGP_PakOnlyLanguages(const char *szPakPath);

struct SNGPLanguagePak
{
	std::string sLanguage;				// told from the text
	std::string sPath;					// game-relative, '/' separators
	std::string sWhere;					// "mod", "game" or the other mod's folder name
	std::vector<std::string> patches;	// <name>1.pak, <name>2.pak next to it, in mount order
};

// Appends every language pak in szDir (with a trailing '/') except the
// patch paks of a base pak there; a pak that is not one goes to rejected
// as "<path>: <why>".
void NGP_ScanLanguagePaks(const char *szDir, const char *szWhere,
	std::vector<SNGPLanguagePak> &paks, std::vector<std::string> &rejected);

#endif // NGP_LANGUAGE_DETECT_H
