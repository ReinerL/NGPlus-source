//////////////////////////////////////////////////////////////////////
// [NGP] HD weapon models: the path redirect. See NGPWeaponModels.h and
// Mods/FarCryNGPlus/specs/HD_WEAPON_MODELS_SPEC.md.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <ICryPak.h>
#include <map>
#include "NGPWeaponModels.h"

namespace
{
	ICVar *g_pNGPModelHd = NULL;
	// HD path (lower case) -> the file exists. Files do not appear or go
	// while the game runs, so an answer is kept for the session.
	std::map<string, bool> g_mNGPHdExists;
	string g_sNGPHdPath;

	const char g_szNGPWeapons[] = "objects/weapons/";
	const char g_szNGPHd[] = "objects/weapons/hd/";
	const char g_szNGPOwnHd[] = "objects/weapons/ngphd/";

	// The HD roots in the order they are tried: NGPlus's own models first
	// (they replace the HD Edition's where both have one), then the HD
	// Edition's.
	const char *const g_aNGPRoots[] = { "Objects/Weapons/NGPHD/", "Objects/Weapons/HD/" };
	const int g_nNGPRoots = 2;

	// pszPath lower-cased with forward slashes.
	string NGPNormPath(const char *pszPath)
	{
		string s(pszPath);
		for (size_t i = 0; i < s.size(); ++i)
		{
			char c = s[i];
			if (c == '\\')
				c = '/';
			else if (c >= 'A' && c <= 'Z')
				c = (char)(c - 'A' + 'a');
			s[i] = c;
		}
		return s;
	}

	bool NGPStartsWith(const string &s, const char *pszPrefix)
	{
		size_t n = strlen(pszPrefix);
		return s.size() > n && strncmp(s.c_str(), pszPrefix, n) == 0;
	}

	bool NGPFileExists(ISystem *pSystem, const string &sPath)
	{
		std::map<string, bool>::iterator it = g_mNGPHdExists.find(sPath);
		if (it != g_mNGPHdExists.end())
			return it->second;
		ICryPak *pPak = pSystem ? pSystem->GetIPak() : NULL;
		FILE *f = pPak ? pPak->FOpen(sPath.c_str(), "rb") : NULL;
		if (f)
			pPak->FClose(f);
		g_mNGPHdExists[sPath] = (f != NULL);
		return f != NULL;
	}
}

//////////////////////////////////////////////////////////////////////
void NGP_WeaponModelsInit(ISystem *pSystem)
{
	IConsole *pConsole = pSystem ? pSystem->GetIConsole() : NULL;
	if (!pConsole)
		return;
	g_pNGPModelHd = pConsole->CreateVariable("ngp_wmodel_hd", "1", 0,
		"1 = HD weapon models (Objects/Weapons/HD/) where they exist, 0 = the game's models; "
		"applies at the next load (Options > Graphics)");
}

//////////////////////////////////////////////////////////////////////
const char *NGP_WeaponModelPath(ISystem *pSystem, const char *pszPath)
{
	if (!pszPath || !pszPath[0] || !g_pNGPModelHd || g_pNGPModelHd->GetIVal() == 0)
		return pszPath;
	string sNorm = NGPNormPath(pszPath);
	if (!NGPStartsWith(sNorm, g_szNGPWeapons) || NGP_WeaponModelSet(pszPath) != 0)
		return pszPath;
	for (int r = 0; r < g_nNGPRoots; ++r)
	{
		// The rest keeps the caller's spelling (CryPak ignores case).
		string sHd = string(g_aNGPRoots[r]) + (pszPath + strlen(g_szNGPWeapons));
		for (size_t i = 0; i < sHd.size(); ++i)
			if (sHd[i] == '\\')
				sHd[i] = '/';
		if (NGPFileExists(pSystem, NGPNormPath(sHd.c_str())))
		{
			g_sNGPHdPath = sHd;
			return g_sNGPHdPath.c_str();
		}
	}
	return pszPath;
}

//////////////////////////////////////////////////////////////////////
int NGP_WeaponModelSet(const char *pszPath)
{
	if (!pszPath)
		return 0;
	string sNorm = NGPNormPath(pszPath);
	if (NGPStartsWith(sNorm, g_szNGPHd))
		return NGP_WMODEL_HD_EDITION;
	if (NGPStartsWith(sNorm, g_szNGPOwnHd))
		return NGP_WMODEL_NGPLUS;
	return 0;
}

//////////////////////////////////////////////////////////////////////
bool NGP_WeaponModelIsHD(const char *pszPath)
{
	return NGP_WeaponModelSet(pszPath) == NGP_WMODEL_HD_EDITION;
}
