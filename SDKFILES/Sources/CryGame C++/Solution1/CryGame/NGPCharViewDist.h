//////////////////////////////////////////////////////////////////////
// [NGP] The character view distance: AI characters drawn at least as far
// as the player chose (Options > Graphics), whatever ratio the level gave
// each one. See Mods/FarCryNGPlus/specs/CHAR_VIEW_DIST_SPEC.md and
// CRYGAME_DLL_SPEC.md section 102.
//
// The 3D engine culls an entity beyond radius x e_obj_view_dist_ratio x its
// own ratio (NGPCharViewDistRules.h). The level sets that ratio per placed
// entity right after the entity is made, a save puts it back after a load,
// so a one-time write from Lua is overwritten: CryGame sweeps the AI
// characters four times a second and keeps each one's ratio at the value the
// chosen distance asks for, remembering the level's own ratio to give back
// (distance off) and to write into saves.
//////////////////////////////////////////////////////////////////////
#ifndef NGP_CHAR_VIEW_DIST_H
#define NGP_CHAR_VIEW_DIST_H

class CXGame;
struct IEntity;
struct ISystem;

// The chosen distance: 0 the level's own ratios (the shipped setting),
// > 0 metres (at least that far), < 0 unlimited (to the fog and the level's
// far clip). Takes effect at the next frame's sweep.
void NGP_CharViewDistSet(float fMetres);
float NGP_CharViewDistGet();

// Once a frame (CXGame::Update): sweeps when the interval is over.
void NGP_CharViewDistUpdate(CXGame *pGame);

// The entity ids start over with a level (and a save load): forget every
// character, the next sweep meets them anew.
void NGP_CharViewDistReset();

// The ratio byte a save writes for pEnt (GameLoading.cpp): the level's own
// when the sweep changed it, else uVanilla (what the save would write).
unsigned char NGP_CharViewDistSavedRatio(IEntity *pEnt, unsigned char uVanilla);

// Counters for Game:NGPCharViewDistInfo and the autotest.
struct SNGPCharViewDistInfo
{
	float fMetres;		// the chosen distance
	float fK;			// e_obj_view_dist_ratio as read
	float fZoom;		// the engine's zoom factor of the view at the last sweep, at least 1
	int   nTracked;		// characters held in the table
	int   nForced;		// of them, with a ratio the sweep changed
	int   nSweeps;		// sweeps since the game started
};
void NGP_CharViewDistGetInfo(SNGPCharViewDistInfo &info, ISystem *pSystem);

// What the engine does with one entity (a character or any entity).
struct SNGPCharViewDistEntity
{
	int   nRatio;		// its ratio byte now
	int   nOrig;		// the level's own ratio byte (the same when not forced)
	float fRadius;		// GetRenderRadius()
	float fMaxDist;		// radius x K x percent / 100, by the rules
	float fEngineMax;	// m_fWSMaxViewDist: the 3D engine's own maximum, set from the retail CEntity::GetMaxViewDist
	int   nDrawAge;		// renderer frames since it was drawn (huge: never)
	bool  bTracked;
};
bool NGP_CharViewDistEntityInfo(CXGame *pGame, IEntity *pEnt, SNGPCharViewDistEntity &out);

#endif // NGP_CHAR_VIEW_DIST_H
