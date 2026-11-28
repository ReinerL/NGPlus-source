//////////////////////////////////////////////////////////////////////
// [NGP] HD weapon models (HD_WEAPON_MODELS_SPEC.md, CRYGAME_DLL_SPEC.md section 96).
//
// With the CVar ngp_wmodel_hd 1 (Options > Game "HD weapons"), a weapon
// model path under Objects/Weapons/ loads from the first HD root that has
// <the rest of the path> in the virtual file system: Objects/Weapons/NGPHD/
// (NGPlus's own models, tools/import_ngphd_weapons.py; they ship), then
// Objects/Weapons/HD/ (Far Cry HD Edition's, tools/import_hd_weapons.py;
// local only). The weapon classes
// read their models through it (CWeaponClass::InitModels: the first-person
// character and the world object, so AI weapons and the player's shadow too),
// and Lua's pickups through Game:NGPWeaponModelPath (BasePickup PATCH 78).
// A class makes its models once, so a change applies at the next weapon-class
// reset: loading a save or a level (CXGame::SoftReset / Reset).
//
// CVar:
//   ngp_wmodel_hd   1 = the HD models where they exist, 0 = the game's.
//                   A string default: Lua writes it (setglobal, section 35).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_WEAPON_MODELS_H
#define NGP_WEAPON_MODELS_H

struct ISystem;

// Registers the CVar. Call once the console exists.
void NGP_WeaponModelsInit(ISystem *pSystem);

// The path to load for the model pszPath: its HD copy when ngp_wmodel_hd is
// on and the file exists, else pszPath. The returned pointer is pszPath or a
// string the module keeps (valid until the next call).
const char *NGP_WeaponModelPath(ISystem *pSystem, const char *pszPath);

// The set a model path belongs to: NGP_WMODEL_HD_EDITION under
// Objects/Weapons/HD/, NGP_WMODEL_NGPLUS under Objects/Weapons/NGPHD/, 0
// otherwise (the game's model).
enum { NGP_WMODEL_HD_EDITION = 1, NGP_WMODEL_NGPLUS = 2 };
int NGP_WeaponModelSet(const char *pszPath);

// True when pszPath is a path under Objects/Weapons/HD/ (the HD Edition's
// model, loaded through NGP_WeaponModelPath while ngp_wmodel_hd was on).
bool NGP_WeaponModelIsHD(const char *pszPath);

#endif // NGP_WEAPON_MODELS_H
