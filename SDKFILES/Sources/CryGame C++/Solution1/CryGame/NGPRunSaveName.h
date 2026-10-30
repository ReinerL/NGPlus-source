// [NGP] New Game+ runs keep their saves apart (CRYGAME_DLL_SPEC section 74,
// LOAD_MENU_SPEC.md "Runs"): the saves whose names the game picks -- its
// checkpoints ("checkpoint_<level>_<mission>_<n>") and its quicksave
// ("quicksave", or an empty name) -- are written as "ngp<N>_<name>" in NG+
// loop N >= 1 (the Lua global _ngp_newgameplus), so they never overwrite the
// first run's. The first run (loop 0) keeps the vanilla names. A save given
// its own name (console "save <name>", "SaveGame <name>" from a script, an
// autotest) is written under that name in every run: whoever named it loads
// it by that name. Loops above 99 share the prefix of 99.
// Header-only: CXGame::Save (GameLoading.cpp) and the desktop test
// (tools/tests/ngp_run_save_name_test.cpp) include it; `string` is the
// includer's std::string.

#ifndef NGP_RUN_SAVE_NAME_H
#define NGP_RUN_SAVE_NAME_H

#include <ctype.h>
#include <stdio.h>
#include <string.h>

inline string NGP_RunSaveName(int nLoop, const string &sName)
{
	if (nLoop < 1)
		return sName;
	if (nLoop > 99)
		nLoop = 99;
	// an empty name is the quicksave (SaveName in GameLoading.cpp)
	string sBase = sName.empty() ? string("quicksave") : sName;
	const char *p = sBase.c_str();
	bool bGameName = (strnicmp(p, "checkpoint_", 11) == 0) || (stricmp(p, "quicksave") == 0);
	if (!bGameName)
		return sName;
	char szPrefix[16];
	sprintf(szPrefix, "ngp%d_", nLoop);
	return string(szPrefix) + sBase;
}

#endif // NGP_RUN_SAVE_NAME_H
