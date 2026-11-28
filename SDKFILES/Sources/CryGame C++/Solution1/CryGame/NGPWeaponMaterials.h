//////////////////////////////////////////////////////////////////////
// [NGP] Weapon materials: run-time shader overrides on the material slots
// of the weapon models (WEAPON_MATERIALS_SPEC.md, CRYGAME_DLL_SPEC.md).
//
// The weapon CGFs carry their materials. Materials/WeaponMaterials.xml
// (tools/weapon_materials.py) lists the weapon models, the slots a preset
// covers and one material per slot in the editor's library format. Every
// tick the shader item of each listed slot is set to its material: on the
// first-person models (the weapon classes' characters) and on the world
// models (_bind.cgf and its LODs, shared by pickups and AI weapons). The
// world models are held for the session, and every pass asks the game's
// surface manager for the physical materials of their CGF files (nodraw
// hulls included), so that a level load, which makes it forget them, does
// not leave their surfaces reading mat_default ([NGP] NGPKeepSurfaces in
// NGPWeaponMaterials.cpp).
//
// CVars:
//   ngp_wmtl                 1 = presets on, 0 = every slot back to the CGF
//   ngp_wmtl_preview         a material of the editor library NGP_Weapons
//                            (name, or its 1-based number in the file) put
//                            on every listed slot of the preview weapon
//   ngp_wmtl_preview_weapon  folder of the preview weapon (Objects/Weapons/M4)
//   ngp_wmtl_reload          1 = read the XML files again (resets to 0)
//   ngp_wmtl_sync            1 = new models get their materials when they
//                            are made and the player's shader effects follow
//                            a change of the weapon in hand; 0 = the next
//                            pass only (the behaviour before, autotest control)
//   ngp_wmtl_hd              [NGP] §95 1 = the HD weapon textures: a texture's
//                            FileHD in the XML instead of its File, and the
//                            HdOnly slots (parts a preset leaves alone) get
//                            their HD copy; 0 = the game's textures. A change
//                            rebuilds the materials like ngp_wmtl_reload.
//                            Options > Graphics sets it (Lua writes the string)
//
// A material the 3D engine knows by the name NGP_Weapons.<name> (the
// editor's library, or a level that exported it) wins over the XML files,
// so the editor shows its edits on the weapon at once.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_WEAPON_MATERIALS_H
#define NGP_WEAPON_MATERIALS_H

struct ISystem;
class CWeaponSystemEx;
class CWeaponClass;

// Registers the CVars. Call once the console exists.
void NGP_WeaponMaterialsInit(ISystem *pSystem);

// Once a frame (game and editor game mode): applies the materials to the
// loaded weapon models. Cheap when nothing changed.
void NGP_WeaponMaterialsTick(ISystem *pSystem, CWeaponSystemEx *pWeapons);

// [NGP] From CWeaponClass::InitModels, when the class has made its models:
// its first-person character and its world model (by the file the class
// recorded: the shared object the runtime holds) get their materials
// now, before anything draws them or puts a shader template on them (a
// template keeps an index into the shader of the moment,
// WEAPON_MATERIALS_SPEC). Off with ngp_wmtl_sync 0.
void NGP_WeaponMaterialsOnClassModels(ISystem *pSystem, CWeaponSystemEx *pWeapons, CWeaponClass *pWC);

// Number of material slots that carry an override now (Lua: Game:NGPWeaponMaterialSlots).
int NGP_WeaponMaterialsAppliedSlots();

// [NGP] The listed slots of one weapon model as they are now (autotest
// probe, Lua: Game:NGPWeaponMaterialProbe).
struct SNGPWeaponMaterialProbe
{
	int nSlots;			// slots WeaponMaterials.xml lists for the model, found on it
	int nOurs;			// of them, the ones carrying the item the runtime put there
	int nCgf;			// of them, the ones carrying the model's own CGF material
	int nTempl;			// of them, the ones whose shader has the template asked for
	int nHd;			// [NGP] of them, the ones carrying an item built with HD textures
	char szShader[64];	// the shader of the first of them
	SNGPWeaponMaterialProbe();
};

// The first-person model of weapon class pszClass; false when the class is
// not loaded or has none. pszTemplate may be NULL.
bool NGP_WeaponMaterialsProbeClass(ISystem *pSystem, CWeaponSystemEx *pWeapons, const char *pszClass,
	const char *pszTemplate, SNGPWeaponMaterialProbe &out);

// The world model pszFile as the runtime holds it (the object pickups,
// weapon classes and entities drawing that file share); false when the
// runtime holds no such object.
bool NGP_WeaponMaterialsProbeObject(ISystem *pSystem, const char *pszFile, const char *pszTemplate,
	SNGPWeaponMaterialProbe &out);

// In ~CXGame: gives the XML nodes back while CrySystem is there.
void NGP_WeaponMaterialsShutdown();

#endif // NGP_WEAPON_MATERIALS_H
