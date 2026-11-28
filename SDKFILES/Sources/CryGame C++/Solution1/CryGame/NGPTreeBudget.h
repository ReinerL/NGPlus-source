//////////////////////////////////////////////////////////////////////
// [NGP] Tree budget: far vegetation turns to sprites before the frame runs
// out of render objects (CRYGAME_DLL_SPEC.md section 130,
// VIEW_DISTANCE_SPEC.md "Tree budget").
//
// The retail renderer keeps at most 4096 render objects a frame (4095 under
// the sky guard, NGPSkyGuard.h); an object asked for past that is not drawn
// where it stands. A 3D tree or bush takes an object of its own, all the
// vegetation sprites of a frame take one together (CObjManager::
// RenderFarObjects). A tree turns into its sprite at a distance that scales
// with e_vegetation_sprites_distance_ratio, read every frame (Cry3DEngine
// Vegetation.cpp). Once a frame during play the budget reads the object
// count of the frame before (m_RP.m_NumVisObjects, set back to 1 only by the
// next frame's EF_StartEf) and scales the cvar by a factor: down fast while
// the count is at or over the high mark, up slowly below the low mark. The
// farthest trees switch first, so the frame gives up the far vegetation's
// models before anything else, and keeps drawing them as sprites.
//
// The cvar keeps the player's value (the base: the Environment preset x
// the NGPlus vegetation multiple) everywhere but in play: a value in it that
// is not the one the budget left there is a new base (Lua, the Options page,
// the console), and outside play (menus, no level, multiplayer) the factor
// is 1 at once, so system.cfg and the Options page see the base.
// Lua reads the base with Game:NGPVegetSpriteBase. Needs the sky guard
// armed (the count's offset is the retail renderer's it checked).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_TREE_BUDGET_H
#define NGP_TREE_BUDGET_H

struct ISystem;

// Once a frame (CXGame::Update), after the sky guard's tick. bPlay: a level
// runs in single player and no menu is up.
void NGP_TreeBudgetTick(ISystem *pSystem, bool bPlay, void (*pfnLog)(const char *, ...));

// ~CXGame: the base back into the cvar.
void NGP_TreeBudgetShutdown(ISystem *pSystem);

// Lua Game:NGPTreeBudget(on, high, low, floor): the marks (render objects a
// frame) and the floor, the Environment preset's own sprite ratio: the factor
// never takes the cvar under it (0: only NGP_TB_MIN_FACTOR).
void NGP_TreeBudgetSet(int nOn, int nHigh, int nLow, float fFloor);

// The player's sprite ratio: the base while the budget holds the cvar, else
// the cvar's value (fDefault when there is no cvar).
float NGP_TreeBudgetBase(ISystem *pSystem, float fDefault);

struct SNGPTreeBudgetInfo
{
	int   nOn;			// the budget is on (Config)
	int   nArmed;		// the sky guard is armed: the count can be read
	float fFactor;		// the factor now (1: the base in the cvar)
	float fMinFactor;	// the lowest factor since the last Game:NGPTreeBudgetInfo(1)
	float fBase;		// the player's value
	float fCvar;		// the cvar now
	int   nObjects;		// the last frame's render objects
	int   nMaxObjects;	// the most since the reset
	int   nFrames;		// frames counted in play since the reset
	int   nOverHigh;	// ... at or over the high mark
	int   nFull;		// ... with the pool full (4095: objects past it were not drawn)
	int   nHigh, nLow;
};
// bReset: the counters start again after the read.
void NGP_TreeBudgetGetInfo(ISystem *pSystem, SNGPTreeBudgetInfo &info, bool bReset);

#endif // NGP_TREE_BUDGET_H
