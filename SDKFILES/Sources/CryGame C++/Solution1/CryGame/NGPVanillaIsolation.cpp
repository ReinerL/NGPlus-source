//////////////////////////////////////////////////////////////////////
// [NGP] NGPlus next to vanilla Far Cry -- see NGPVanillaIsolation.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <io.h>
#include <vector>
#include <algorithm>
#include <ICryPak.h>
#include <IScriptSystem.h>
#include "NGPLanguageDetect.h"
#include "NGPBootCVars.h"
#include "NGPVanillaIsolation.h"

static const char *NGP_MOD_DIR = "Mods/FarCryNGPlus/";
static const char *NGP_LANGUAGE_CHOICE = "Mods/FarCryNGPlus/profiles/ngplus_language_cfg.lua";

static void NGP_IsoLog(ISystem *pSystem, const char *pszFmt, const char *a = "", const char *b = "", const char *c = "")
{
	if (!pSystem || !pSystem->GetILog())
		return;
	char szLine[512];
	_snprintf(szLine, sizeof(szLine) - 1, pszFmt, a, b, c);
	szLine[sizeof(szLine) - 1] = 0;
	pSystem->GetILog()->Log("\001[NGP] %s", szLine);
}

bool NGP_PathExists(const char *szPath)
{
	return szPath && *szPath && _access(szPath, 0) == 0;
}

string NGP_ModCfgPath(const char *szName)
{
	string sName = szName ? szName : "";
	if (sName.empty() || sName.find('/') != string::npos || sName.find('\\') != string::npos)
		return sName;
	return string(NGP_MOD_DIR) + sName;
}

string NGP_ProfileCfgPath(const char *szProfile, const char *szName)
{
	return string(NGP_MOD_DIR) + "profiles/" + szProfile + "/" + szProfile + "_" + szName;
}

//////////////////////////////////////////////////////////////////////
// Text files
//////////////////////////////////////////////////////////////////////

static bool NGP_ReadText(const char *szPath, string &out)
{
	FILE *pFile = fxopen(szPath, "rb");
	if (!pFile)
		return false;
	out.clear();
	char buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), pFile)) > 0)
		out.append(buf, n);
	bool bOk = !ferror(pFile);
	fclose(pFile);
	return bOk;
}

static bool NGP_WriteText(const char *szPath, const string &text)
{
	FILE *pFile = fxopen(szPath, "wb");
	if (!pFile)
		return false;
	bool bOk = fwrite(text.data(), 1, text.size(), pFile) == text.size();
	fclose(pFile);
	return bOk;
}

// Replaces a file in one step: the text is written next to it and moved over
// it, so a write that fails (full disk, a lock) leaves the old file whole.
// For vanilla's files, which the player cannot get back.
static bool NGP_ReplaceText(const char *szPath, const string &text)
{
	string sTmp = string(szPath) + ".ngp_tmp";
	FILE *pFile = fxopen(sTmp.c_str(), "wb");
	if (!pFile)
		return false;
	bool bOk = fwrite(text.data(), 1, text.size(), pFile) == text.size();
	if (fflush(pFile) != 0 || ferror(pFile))
		bOk = false;
	if (fclose(pFile) != 0)
		bOk = false;
	if (bOk && !MoveFileEx(sTmp.c_str(), szPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		bOk = false;
	if (!bOk)
		remove(sTmp.c_str());
	return bOk;
}

// The lines of a text, each with its own line end.
static void NGP_SplitLines(const string &text, std::vector<string> &lines)
{
	lines.clear();
	size_t pos = 0;
	while (pos < text.size())
	{
		size_t end = text.find('\n', pos);
		size_t next = (end == string::npos) ? text.size() : end + 1;
		lines.push_back(text.substr(pos, next - pos));
		pos = next;
	}
}

// A language name a pak file name can carry: letters, digits, '_'.
static bool NGP_IsLanguageName(const string &s)
{
	if (s.empty() || s.size() > 31)
		return false;
	for (size_t i = 0; i < s.size(); i++)
	{
		unsigned char c = (unsigned char)s[i];
		if (!isalnum(c) && c != '_')
			return false;
	}
	return true;
}

static string NGP_Lower(const string &s)
{
	string r = s;
	for (size_t i = 0; i < r.size(); i++)
		r[i] = (char)tolower((unsigned char)r[i]);
	return r;
}

//////////////////////////////////////////////////////////////////////
// Language paks
//////////////////////////////////////////////////////////////////////

static string NGP_LanguagePak(const char *szDir, const string &sLang, const char *szSuffix)
{
	return string(szDir) + DATA_FOLDER + "/Localized/" + sLang + szSuffix + ".pak";
}

// FCData/Localized/<lang>.pak in the game root (what vanilla can boot with).
static bool NGP_RootLanguagePakExists(const string &sLang)
{
	return NGP_IsLanguageName(sLang) && NGP_PathExists(NGP_LanguagePak("", sLang, "").c_str());
}

// The language the repair points g_language at: english when the root has
// it, else the first base language pak there (not a <lang>1 / <lang>2 patch
// pak); "" when the root has none.
static string NGP_RootRepairLanguage()
{
	if (NGP_RootLanguagePakExists("english"))
		return "english";
	std::vector<string> stems;
	struct _finddata_t fd;
	string sPattern = string(DATA_FOLDER) + "/Localized/*.pak";
	intptr_t h = _findfirst(sPattern.c_str(), &fd);
	if (h == -1)
		return "";
	do
	{
		if (fd.attrib & _A_SUBDIR)
			continue;
		string sName = fd.name;
		if (sName.size() > 4)
			stems.push_back(NGP_Lower(sName.substr(0, sName.size() - 4)));
	} while (_findnext(h, &fd) == 0);
	_findclose(h);
	string sBest;
	for (size_t i = 0; i < stems.size(); i++)
	{
		const string &s = stems[i];
		if (!NGP_IsLanguageName(s))
			continue;
		char cLast = s[s.size() - 1];
		if ((cLast == '1' || cLast == '2') && s.size() > 1)
		{
			string sBase = s.substr(0, s.size() - 1);
			bool bHasBase = false;
			for (size_t j = 0; j < stems.size(); j++)
				if (stems[j] == sBase)
					bHasBase = true;
			if (bHasBase)
				continue;
		}
		if (sBest.empty() || s < sBest)
			sBest = s;
	}
	return sBest;
}

//////////////////////////////////////////////////////////////////////
// Repair
//////////////////////////////////////////////////////////////////////

struct SNGPRepair
{
	int nNgpLines;			// ngp_* lines removed
	bool bFullscreen;		// r_Fullscreen put back to 1
	string sOldLanguage;	// g_language before, when it was repointed
};

// Repairs one cfg text; true when it changed.
static bool NGP_RepairCfgText(string &text, const string &sTargetLanguage, SNGPRepair &r)
{
	r.nNgpLines = 0;
	r.bFullscreen = false;
	r.sOldLanguage = "";

	std::vector<string> lines;
	NGP_SplitLines(text, lines);

	// ngp_screen_mode in a file means NGPlus wrote it last: its r_Fullscreen
	// is the mode NGPlus ran in (borderless writes 0), not vanilla's choice.
	bool bWrittenByNGPlus = false;
	string key, value;
	size_t nValue, nValueEnd;
	for (size_t i = 0; i < lines.size(); i++)
		if (NGP_ParseCfgLine(lines[i], key, value, nValue, nValueEnd) && stricmp(key.c_str(), "ngp_screen_mode") == 0)
			bWrittenByNGPlus = true;

	string out;
	for (size_t i = 0; i < lines.size(); i++)
	{
		string line = lines[i];
		if (NGP_ParseCfgLine(line, key, value, nValue, nValueEnd))
		{
			if (strnicmp(key.c_str(), "ngp_", 4) == 0)
			{
				r.nNgpLines++;
				continue;
			}
			if (bWrittenByNGPlus && stricmp(key.c_str(), "r_Fullscreen") == 0 && value != "1")
			{
				line.replace(nValue, nValueEnd - nValue, "1");
				r.bFullscreen = true;
			}
			else if (stricmp(key.c_str(), "g_language") == 0 && !value.empty() && !sTargetLanguage.empty()
				&& !NGP_RootLanguagePakExists(NGP_Lower(value)))
			{
				r.sOldLanguage = NGP_Lower(value);
				line.replace(nValue, nValueEnd - nValue, sTargetLanguage);
			}
		}
		out += line;
	}
	if (r.nNgpLines == 0 && !r.bFullscreen && r.sOldLanguage.empty())
		return false;
	text = out;
	return true;
}

static void NGP_RepairCfgFile(ISystem *pSystem, const string &sPath, const string &sTargetLanguage, string &sOldRootLanguage, bool bRoot)
{
	string text;
	if (!NGP_ReadText(sPath.c_str(), text))
		return;
	SNGPRepair r;
	if (!NGP_RepairCfgText(text, sTargetLanguage, r))
		return;
	if (!NGP_WriteText(sPath.c_str(), text))
	{
		NGP_IsoLog(pSystem, "REPAIR could not write %s", sPath.c_str());
		return;
	}
	char szCount[16];
	_snprintf(szCount, sizeof(szCount) - 1, "%d", r.nNgpLines);
	szCount[sizeof(szCount) - 1] = 0;
	NGP_IsoLog(pSystem, "REPAIR %s: %s ngp_* lines removed%s", sPath.c_str(), szCount,
		r.bFullscreen ? ", r_Fullscreen 1" : "");
	if (!r.sOldLanguage.empty())
	{
		NGP_IsoLog(pSystem, "REPAIR %s: g_language %s -> %s (no pak in the game root)", sPath.c_str(),
			r.sOldLanguage.c_str(), sTargetLanguage.c_str());
		if (bRoot)
			sOldRootLanguage = r.sOldLanguage;
	}
}

static bool NGP_WriteLanguageChoice(const string &sLanguage)
{
	string text = "-- NGPlus language (LanguageOptions.lua, LOCALIZATION_SPEC.md)\n";
	text += "NGP_LanguageChoice = \"" + sLanguage + "\";\n";
	return NGP_WriteText(NGP_LANGUAGE_CHOICE, text);
}

void NGP_RepairVanillaCfgs(ISystem *pSystem)
{
	string sTarget = NGP_RootRepairLanguage();
	string sOldRootLanguage;

	NGP_RepairCfgFile(pSystem, "system.cfg", sTarget, sOldRootLanguage, true);

	struct _finddata_t fd;
	intptr_t h = _findfirst("Profiles/Player/*_system.cfg", &fd);
	if (h != -1)
	{
		do
		{
			if (!(fd.attrib & _A_SUBDIR))
				NGP_RepairCfgFile(pSystem, string("Profiles/Player/") + fd.name, sTarget, sOldRootLanguage, false);
		} while (_findnext(h, &fd) == 0);
		_findclose(h);
	}

	// The language the player had picked in NGPlus stays the mod language
	// choice when NGPlus has a pak or a string table for it (russian:
	// NGP_TABLE_LANGUAGES in build_ngplus.py). NGP_ApplyModLanguage follows
	// a choice only while a pak holds that language: without one NGPlus shows
	// the game's language, and the choice comes into effect with the pak.
	if (!sOldRootLanguage.empty() && NGP_IsLanguageName(sOldRootLanguage) && !NGP_PathExists(NGP_LANGUAGE_CHOICE)
		&& (NGP_PathExists(NGP_LanguagePak(NGP_MOD_DIR, sOldRootLanguage, "").c_str()) || sOldRootLanguage == "russian"))
	{
		if (NGP_WriteLanguageChoice(sOldRootLanguage))
			NGP_IsoLog(pSystem, "REPAIR mod language choice %s kept in %s (in effect while a pak holds it)",
				sOldRootLanguage.c_str(), NGP_LANGUAGE_CHOICE);
	}
}

//////////////////////////////////////////////////////////////////////
// Boot-only cvars
//////////////////////////////////////////////////////////////////////

void NGP_SyncBootCVars(ISystem *pSystem)
{
	IConsole *pConsole = pSystem->GetIConsole();
	if (!pConsole)
		return;

	// Only the cvars the engine itself saves (vanilla's dump writes those):
	// a cvar it keeps out of system.cfg is not pinned here either.
	std::vector<string> keys;
	std::vector<string> values;
	for (int i = 0; i < NGP_BOOT_CVAR_COUNT; i++)
	{
		if (!g_aNGPBootCVars[i])
			continue;
		ICVar *pCVar = pConsole->GetCVar(g_aNGPBootCVars[i], false);
		if (!pCVar || !(pCVar->GetFlags() & VF_DUMPTODISK))
			continue;
		const char *szValue = pCVar->GetString();
		keys.push_back(g_aNGPBootCVars[i]);
		values.push_back(szValue ? szValue : "");
	}
	if (keys.empty())
		return;

	// The root file is vanilla's: never created here, written only when a
	// value differs, and replaced in one step (a half-written file would take
	// the player's whole vanilla configuration).
	string text;
	if (!NGP_ReadText("system.cfg", text))
		return;
	std::vector<string> changed;
	if (!NGP_SetCfgValues(text, keys, values, changed))
		return;
	if (!NGP_ReplaceText("system.cfg", text))
	{
		NGP_IsoLog(pSystem, "BOOTCVARS could not write system.cfg");
		return;
	}
	string sList;
	for (size_t i = 0; i < changed.size(); i++)
		sList += (i ? ", " : "") + changed[i];
	char szCount[32];
	_snprintf(szCount, sizeof(szCount) - 1, "%d of %d", (int)keys.size(), NGP_BOOT_CVAR_COUNT);
	szCount[sizeof(szCount) - 1] = 0;
	NGP_IsoLog(pSystem, "BOOTCVARS system.cfg: %s (cvars saved by the engine: %s)", sList.c_str(), szCount);
}

//////////////////////////////////////////////////////////////////////
// Mod language
//////////////////////////////////////////////////////////////////////

// NGP_LanguageChoice from the choice file, lowercase; "" when there is none
// or it is not a language name.
static string NGP_ReadLanguageChoice()
{
	string text;
	if (!NGP_ReadText(NGP_LANGUAGE_CHOICE, text))
		return "";
	size_t k = text.find("NGP_LanguageChoice");
	if (k == string::npos)
		return "";
	size_t q1 = text.find('"', k);
	if (q1 == string::npos)
		return "";
	size_t q2 = text.find('"', q1 + 1);
	if (q2 == string::npos)
		return "";
	string sValue = NGP_Lower(text.substr(q1 + 1, q2 - q1 - 1));
	return NGP_IsLanguageName(sValue) ? sValue : "";
}

// The language of the game's text as booted: its hud, training and menu
// tables read through CryPak, as the player sees them (NGPLanguageDetect.h).
// "" when they cannot tell, "other" for a language not told apart.
static string NGP_ContentLanguage(ISystem *pSystem)
{
	ICryPak *pPak = pSystem->GetIPak();
	std::vector<std::string> langs;
	for (int t = 0; t < 3; t++)
	{
		FILE *f = pPak->FOpen(g_aNGPLanguageTables[t], "rb");
		if (!f)
		{
			langs.push_back("");
			continue;
		}
		std::string xml;
		char buf[8192];
		size_t n;
		while (xml.size() < 4 * 1024 * 1024 && (n = pPak->FRead(buf, 1, sizeof(buf), f)) > 0)
			xml.append(buf, n);
		pPak->FClose(f);
		SNGPTableText table;
		NGP_ParseStringTable(xml, table);
		std::string sLang = NGP_ClassifyTable(table);
		langs.push_back(sLang);
		char szRows[32];
		_snprintf(szRows, sizeof(szRows) - 1, "%d of %d", table.nLocalized, table.nRows);
		szRows[sizeof(szRows) - 1] = 0;
		NGP_IsoLog(pSystem, "LANGUAGE %s: %s (%s rows localized)", g_aNGPLanguageTables[t],
			sLang.empty() ? "too little text" : sLang.c_str(), szRows);
	}
	return NGP_CombineLanguages(langs);
}

// Every language pak a language can be mounted from, in the order one is
// picked: the mod folder (packs the player added for NGPlus only), the
// game's FCData/Localized, other mods' FCData/Localized (translations
// installed as a mod).
static void NGP_ScanAllLanguagePaks(ISystem *pSystem, std::vector<SNGPLanguagePak> &paks)
{
	std::vector<std::string> rejected;
	NGP_ScanLanguagePaks((string(NGP_MOD_DIR) + DATA_FOLDER + "/Localized/").c_str(), "mod", paks, rejected);
	NGP_ScanLanguagePaks((string(DATA_FOLDER) + "/Localized/").c_str(), "game", paks, rejected);

	std::vector<std::string> mods;
	struct _finddata_t fd;
	intptr_t h = _findfirst("Mods/*", &fd);
	if (h != -1)
	{
		do
		{
			if ((fd.attrib & _A_SUBDIR) && fd.name[0] != '.' && stricmp(fd.name, "FarCryNGPlus") != 0)
				mods.push_back(fd.name);
		} while (_findnext(h, &fd) == 0);
		_findclose(h);
	}
	std::sort(mods.begin(), mods.end());
	for (size_t m = 0; m < mods.size(); m++)
		NGP_ScanLanguagePaks(("Mods/" + mods[m] + "/" + DATA_FOLDER + "/Localized/").c_str(), mods[m].c_str(), paks, rejected);

	for (size_t i = 0; i < paks.size(); i++)
	{
		string sPatches;
		for (size_t k = 0; k < paks[i].patches.size(); k++)
			sPatches += " + " + paks[i].patches[k];
		NGP_IsoLog(pSystem, "LANGUAGE pak %s%s: %s", paks[i].sPath.c_str(), sPatches.c_str(), paks[i].sLanguage.c_str());
	}
	for (size_t r = 0; r < rejected.size(); r++)
		NGP_IsoLog(pSystem, "LANGUAGE not a language pak: %s", rejected[r].c_str());
}

// NGP_LanguagePaks for the Language screen: { lang, path, where } per pak.
static void NGP_PublishLanguagePaks(ISystem *pSystem, const std::vector<SNGPLanguagePak> &paks)
{
	IScriptSystem *pScriptSystem = pSystem->GetIScriptSystem();
	_SmartScriptObject pList(pScriptSystem);
	for (size_t i = 0; i < paks.size(); i++)
	{
		_SmartScriptObject pEntry(pScriptSystem);
		pEntry->SetValue("lang", paks[i].sLanguage.c_str());
		pEntry->SetValue("path", paks[i].sPath.c_str());
		pEntry->SetValue("where", paks[i].sWhere.c_str());
		pList->PushBack(*pEntry);
	}
	pScriptSystem->SetGlobalValue("NGP_LanguagePaks", *pList);
}

// Mounts a language pak and its patch paks over the booted language, then
// reloads the default and console fonts CrySystem loaded from the booted
// pak (in place: cached font pointers stay valid). False when the pak
// itself could not be mounted (its patch paks are not tried then: they
// hold only some tables).
static bool NGP_MountLanguagePak(ISystem *pSystem, const SNGPLanguagePak &pak, const string &sBoot)
{
	if (!pSystem->GetIPak()->OpenPack("", pak.sPath.c_str()))
	{
		NGP_IsoLog(pSystem, "LANGUAGE could not mount %s", pak.sPath.c_str());
		return false;
	}
	NGP_IsoLog(pSystem, "LANGUAGE mounted %s over %s", pak.sPath.c_str(), sBoot.c_str());
	for (size_t i = 0; i < pak.patches.size(); i++)
	{
		if (pSystem->GetIPak()->OpenPack("", pak.patches[i].c_str()))
			NGP_IsoLog(pSystem, "LANGUAGE mounted %s over %s", pak.patches[i].c_str(), sBoot.c_str());
		else
			NGP_IsoLog(pSystem, "LANGUAGE could not mount %s", pak.patches[i].c_str());
	}
	const char *szReload = "System:LoadFont(\"default\"); System:LoadFont(\"console\");";
	pSystem->GetIScriptSystem()->ExecuteBuffer(szReload, strlen(szReload));
	return true;
}

void NGP_ApplyModLanguage(ISystem *pSystem, const char *szBootLanguage, bool bMount)
{
	string sBoot = NGP_Lower(szBootLanguage && *szBootLanguage ? szBootLanguage : "english");
	string sChoice = NGP_ReadLanguageChoice();
	bool bAuto = sChoice.empty() || sChoice == "auto";

	string sContent;
	std::vector<SNGPLanguagePak> paks;
	if (bMount)
	{
		sContent = NGP_ContentLanguage(pSystem);
		NGP_ScanAllLanguagePaks(pSystem, paks);
	}
	// The game's own language: what its text is in; the booted g_language
	// when the text cannot tell (and in the editor, which reads no text here).
	string sGame = (sContent.empty() || sContent == "other") ? sBoot : sContent;
	string sLanguage = sGame;
	if (!bAuto && sChoice != sGame)
	{
		if (!bMount)
			sLanguage = sChoice;	// editor, dedicated server: nothing mounted, the NGPlus table follows the choice
		else
		{
			const SNGPLanguagePak *pPak = NULL;
			for (size_t i = 0; i < paks.size() && !pPak; i++)
				if (paks[i].sLanguage == sChoice)
					pPak = &paks[i];
			if (pPak && NGP_MountLanguagePak(pSystem, *pPak, sBoot))
				sLanguage = sChoice;
			else
				NGP_IsoLog(pSystem, "LANGUAGE no language pak for the choice %s: the game's language %s", sChoice.c_str(), sGame.c_str());
		}
	}

	IScriptSystem *pScriptSystem = pSystem->GetIScriptSystem();
	pScriptSystem->SetGlobalValue("NGP_ModLanguage", sLanguage.c_str());
	pScriptSystem->SetGlobalValue("NGP_ContentLanguage", sContent.c_str());
	pScriptSystem->SetGlobalValue("NGP_ModLanguageChoice", bAuto ? "auto" : sChoice.c_str());
	NGP_PublishLanguagePaks(pSystem, paks);
	NGP_IsoLog(pSystem, "LANGUAGE boot %s, text %s, choice %s", sBoot.c_str(),
		sContent.empty() ? "not told" : sContent.c_str(), bAuto ? "auto" : sChoice.c_str());
	NGP_IsoLog(pSystem, "LANGUAGE mod language %s", sLanguage.c_str());
}
