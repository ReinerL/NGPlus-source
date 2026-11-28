// [NGP] The pin of the preloaded cut models (CRYGAME_DLL_SPEC.md section 99).
//
// A body nobody holds goes when a save load ends (ICryCharManager's
// UnlockResources) or with the last corpse that held it, and the next preload
// reads its file again. The animation system keeps a body until the level
// changes when a character of it is made and removed with the persistent hint
// (CryCharManager::DecideModelLockStatus; CleanupBodyCache lets go of them all).
// Making a character costs, and an AI's OnReset preloads its whole model, so a
// model is pinned once: a repeat call only asks the cache. A body that took the
// freed address of the last level's after a level change stays unpinned and is
// read again after a load, as before.
//
// A template: the desktop driver (tools/tests/ngp_preload_pin_test.cpp) runs it
// on a stand-in of ICryCharManager.

#ifndef NGP_PRELOAD_PIN_H
#define NGP_PRELOAD_PIN_H

#include <map>
#include <string>

template <class TManager, class TModel>
class NGP_PreloadPins
{
public:
	// False when the file does not load.
	bool Load(TManager *pManager, const char *pszFile, unsigned nPersistentHint)
	{
		TModel *pModel = pManager->LoadModel(pszFile);
		if (!pModel)
			return false;
		std::string sFile(pszFile);
		typename std::map<std::string, TModel *>::iterator it = m_mapPinned.find(sFile);
		if (it != m_mapPinned.end() && it->second == pModel)
			return true;
		if (Remove(pManager, pManager->MakeCharacter(pszFile, nPersistentHint), nPersistentHint))
			m_mapPinned[sFile] = pModel;
		return true;
	}

private:
	template <class TChar>
	bool Remove(TManager *pManager, TChar *pChar, unsigned nPersistentHint)
	{
		if (!pChar)
			return false;
		pManager->RemoveCharacter(pChar, nPersistentHint);
		return true;
	}

	std::map<std::string, TModel *> m_mapPinned;
};

#endif
