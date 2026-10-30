//////////////////////////////////////////////////////////////////////
// [NGP] NGPlus next to vanilla Far Cry (VANILLA_ISOLATION_SPEC.md).
//
// Vanilla and NGPlus share the game root: CrySystem boots both from the
// root system.cfg and saves the configuration on quit through
// IGame::SaveConfiguration. NGPlus keeps its own copies in the mod folder:
//  - Mods/FarCryNGPlus/system.cfg and game.cfg, loaded in CXGame::Init over
//    CrySystem's root boot;
//  - a profile's cfgs in Mods/FarCryNGPlus/profiles/<p>/.
// The root cfgs and Profiles/Player/ stay vanilla's.
//
// The repair undoes what earlier NGPlus versions left in vanilla's files,
// and a g_language that no pak in the root serves (vanilla stops at font
// init with it). The boot-only cvars (NGPBootCVars.h) are the other write
// to vanilla's files: the root system.cfg is where CrySystem reads them, so
// the settings a player applies in NGPlus reach the next boot only there.
// These two are the only writes to vanilla's files.
//
// The mod language: Mods/FarCryNGPlus/profiles/ngplus_language_cfg.lua
// (NGP_LanguageChoice) names the language NGPlus shows, "auto" the game's
// own. The game's language is told from its text, not from g_language or a
// pak's name (NGPLanguageDetect.h): a translation installed over
// english.pak is that translation. A chosen language other than the game's
// is mounted from the language pak that holds it -- in the mod folder, the
// game or another mod -- and the fonts are reloaded (LOCALIZATION_SPEC.md).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_VANILLA_ISOLATION_H
#define NGP_VANILLA_ISOLATION_H

struct ISystem;

// A cfg the engine names relative to the game root ("system.cfg",
// "game.cfg") inside the mod folder; a path with a folder stays as it is.
string NGP_ModCfgPath(const char *szName);

// "Mods/FarCryNGPlus/profiles/<p>/<p>_<szName>". The caller checks the name.
string NGP_ProfileCfgPath(const char *szProfile, const char *szName);

// The real file (or folder) exists, relative to the game root.
bool NGP_PathExists(const char *szPath);

// Removes ngp_* lines from vanilla's root system.cfg and
// Profiles/Player/*_system.cfg, puts r_Fullscreen back to 1 in a file that
// NGPlus wrote last (it has ngp_screen_mode), and points a g_language with
// no pak in the root FCData/Localized at a language the root has. A
// language the root lacks but NGPlus can show becomes the mod language.
// Call before CGameMods::SetCurrentMod.
void NGP_RepairVanillaCfgs(ISystem *pSystem);

// Puts the current values of the boot-only cvars (g_aNGPBootCVars: the
// ones vanilla asks a relaunch for) into the root system.cfg, as vanilla
// saves them: only their lines change or are appended, every other byte
// stays. The file is written only when a value differs and never created.
// CrySystem applies these cvars only while it boots, from that file. Call
// from CXGame::SaveConfiguration after NGPlus's own cfgs, not in the editor
// or on a dedicated server.
void NGP_SyncBootCVars(ISystem *pSystem);

// Sets the mod language and publishes it to Lua: NGP_ModLanguage (the
// language NGPlus shows), NGP_ContentLanguage (the game's text as booted;
// "" when it cannot be told, "other" for a language not told apart),
// NGP_ModLanguageChoice ("auto" or the chosen language) and
// NGP_LanguagePaks ({ lang, path, where } per language pak found). With
// bMount set it reads the game's text, scans the language paks and mounts
// the chosen language's pak (+ its patch paks) over the booted one; a
// choice no pak holds leaves the game's language. bMount is off in the
// editor (its fonts load later) and on a dedicated server: nothing is read
// or mounted, the choice is the mod language. In CGameMods::SetCurrentMod,
// before any string table loads.
void NGP_ApplyModLanguage(ISystem *pSystem, const char *szBootLanguage, bool bMount);

#endif // NGP_VANILLA_ISOLATION_H
