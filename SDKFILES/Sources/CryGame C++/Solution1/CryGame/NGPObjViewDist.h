//////////////////////////////////////////////////////////////////////
// [NGP] The brush draw distance and the character detail (Options >
// Graphics): two cheat cvars NGPlus writes. See
// Mods/FarCryNGPlus/specs/VIEW_DISTANCE_SPEC.md and CRYGAME_DLL_SPEC.md
// section 120.
//
// e_obj_view_dist_ratio: the 3D engine draws an object up to radius x it x
// the object's own ratio. Brushes and vegetation take their maximum once,
// in the level load (CBasicArea::SortStaticInstancesBySize), entities every
// frame. NGPlus raises it only around C3DEngine::LoadLevel: brushes and
// vegetation are drawn farther until the next load, entities (props,
// vehicles, characters) keep the vanilla distance.
// ca_LodBias: a character's mesh LOD is the binary exponent of distance x it
// x fov / 90 degrees (CryModelState::CalculateLOD).
//
// Both are cheat variables: Lua can neither read nor write them without
// -DEVMODE, C++ sets them with ICVar::ForceSet (as CryGame already does for
// g_Gore). Neither is saved to system.cfg: the NGPlus settings file keeps
// the choices and Lua hands them over at boot.
//////////////////////////////////////////////////////////////////////
#ifndef NGP_OBJ_VIEW_DIST_H
#define NGP_OBJ_VIEW_DIST_H

class CXGame;

// The chosen multiple of the retail e_obj_view_dist_ratio (1 = as shipped),
// clamped by NGP_ObjViewDistClamp (NGPObjViewDistRules.h); used by the next
// level load.
void NGP_ObjViewDistSet(float fScale);

// Around C3DEngine::LoadLevel (XSystemBase.cpp): Begin raises the ratio to
// the base x the multiple (nothing at Standard or in multiplayer), End gives
// the base back; End must run on every path out of the load.
void NGP_ObjViewDistLevelLoadBegin(CXGame *pGame);
void NGP_ObjViewDistLevelLoadEnd(CXGame *pGame);

// True when the chosen multiple differs from the one the loaded level was
// built with (Options > Graphics changed it since the level load): a save
// load of the same level then loads the level anew (GameLoading.cpp), so the
// option applies from the next load of a save or a level.
bool NGP_ObjViewDistStale();

// The chosen character detail: 0 Standard (the retail ca_LodBias), 1 High
// (LOD0 to 16 m on this screen).
void NGP_CharLodSet(int nLevel);

// The values each cvar gets: NGP_ObjViewDistTarget / NGP_CharLodTarget
// (NGPObjViewDistRules.h).

// Once a frame (CXGame::Update): writes ca_LodBias when its wanted value
// changed (the choice, the screen's shape, a multiplayer game started or
// ended). A write from the console (-DEVMODE) or an autotest stays until
// then. Nothing is written while the choice never left Standard.
void NGP_ObjViewDistUpdate(CXGame *pGame);

// Counters for Game:NGPObjViewDistInfo and the autotest.
struct SNGPObjViewDistInfo
{
	float fScale;	// the chosen multiple
	float fBase;	// e_obj_view_dist_ratio before NGPlus first wrote it (0: not read yet)
	float fK;		// e_obj_view_dist_ratio now
	float fSet;		// the value NGPlus wrote last (0: none)
	int   nLoads;	// level loads run under a raised e_obj_view_dist_ratio
	int   nStale;	// 1 when NGP_ObjViewDistStale
	int   nWrites;	// ForceSet calls of both since the game started
	int   nMP;		// 1 while a multiplayer game holds the retail values
	int   nLod;		// the chosen character detail
	float fLodBase;	// ca_LodBias before NGPlus first wrote it (0: not read yet)
	float fLodBias;	// ca_LodBias now
	float fLodSet;	// the value NGPlus wrote last (0: none)
	float fFov;		// the player's horizontal field of view on this screen, degrees
};
void NGP_ObjViewDistGetInfo(SNGPObjViewDistInfo &info, CXGame *pGame);

#endif
