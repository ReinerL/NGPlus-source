//////////////////////////////////////////////////////////////////////
// [NGP] Burnt ground under destroyed vehicles' wrecks: terrain-hugging
// meshes drawn with a per-mark opacity.
//
// The engine's own decals cannot do it: their alpha follows only the end of
// their life (CDecal::Process, DrawBigDecalOnTerrain: 1 until the last half
// second), a ground decal is at most 8 m across, cannot be turned, lives in
// a ring of 512 and cuts the life of the decals it overlaps. So CryGame
// keeps its own marks: each is a leaf buffer (the renderer's
// CreateLeafBufferInitialized + SetChunk + SetShader, as the 3D engine's
// MakeBigDecalLeafBuffer) of a grid on the terrain's own heightmap points,
// split along the terrain's own diagonal, lifted a few cm; the 3D engine's
// render callback (I3DEngine::SetRenderCallback, called inside RenderScene
// between EF_StartEf and EF_EndEf3D) adds every visible mark to the scene
// each frame through a temporary render object (EF_GetObject: no transform,
// so the vertices are in world space) with the mark's opacity as the
// render element's colour alpha (SetRECustomData; the shader reads it as
// REColor[3]). CryGame never writes a CCObject field.
//
// Retail vtable slots used (Cry3DEngine.dll, dumpbin 2026-10-20; the SDK
// headers give the same): IRenderer CreateLeafBufferInitialized +0x210
// (MakeBigDecalLeafBuffer's call), EF_GetObject +0x1B4 (CDecal::Process);
// CLeafBuffer AddRenderElements +0x30, SetRECustomData +0x54, SetChunk
// +0x58, SetShader +0x5C (CDecal::Process / MakeBigDecalLeafBuffer).
//
// See Mods/FarCryNGPlus/specs/SCORCH_SPEC.md and CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SCORCH_H
#define NGP_SCORCH_H

struct ISystem;

// The ground footprint of an entity: its local box's corners turned by the
// entity's angles and projected on the ground, fitted with the rectangle
// along the entity's forward (local Y; local X when the entity stands on
// its nose or tail).
struct SNGPScorchFoot
{
	float cx, cy;		// centre of the footprint (world)
	float ax, ay;		// unit vector of its long side ... along the entity's forward
	float hl, hw;		// half length along (ax, ay), half width across it
	float zmin;			// the lowest corner's height
	float ground;		// terrain height under the centre (interpolated)
	float water;		// water level at the centre, WATER_LEVEL_UNKNOWN when none
	bool bIndoor;		// the centre is inside a vis area
};

// The mesh of a mark: centre, unit long axis, half sizes, lift over the
// terrain, the shader name, and the water: vertices whose terrain lies
// lower than fWaterClear over the water level get alpha 0, rising to 1 over
// fWaterFade m (no water: fWaterLevel <= WATER_LEVEL_UNKNOWN).
struct SNGPScorchDesc
{
	float cx, cy, ax, ay, hl, hw;
	float fLift;
	float fWaterLevel, fWaterClear, fWaterFade;
	const char *pszShader;
};

// What NGP_ScorchCreate made, or why not.
struct SNGPScorchMade
{
	int nId;			// > 0 when made
	int nVerts, nTris;
	float fMin[3], fMax[3];	// the mesh's box (world)
	const char *pszError;	// when nId == 0
};

// Fills foot for entity nEntityId; false when there is no such entity.
bool NGP_ScorchFootprint(ISystem *pSystem, int nEntityId, SNGPScorchFoot &foot);

// Builds a mark (opacity 0). Its id, or 0 with pszError.
void NGP_ScorchCreate(ISystem *pSystem, const SNGPScorchDesc &desc, SNGPScorchMade &made);

// Sets the opacity of mark nId (clamped to 0..1). False when there is none.
bool NGP_ScorchAlpha(int nId, float fAlpha);

// Removes mark nId (its leaf buffer goes). False when there is none.
bool NGP_ScorchRemove(ISystem *pSystem, int nId);

// How a mark burns the ground under it. Distances are shares of the
// mark's half sizes (-1 .. 1 across its rectangle along each axis: an
// ellipse); heights in metres.
struct SNGPScorchBurn
{
	float fCore;		// the terrain points and the low vegetation within this go
	float fRemoveH;		// vegetation up to this tall (its model's box height x its scale) goes;
						// taller (trees) and AI cover (hideable types) stay
};

// What a burn changed.
struct SNGPScorchBurnt
{
	int nPoints;		// heightmap points flagged burned out (not flagged before)
	int nRemoved;		// vegetation instances taken away
};

// Burns the ground under mark nId, until the 3D engine loads the level or
// its heightmap again (nothing is put back when the mark goes):
// - the 3D engine's burned-out flag of the heightmap points within fCore:
//   the detail grass skips every unit next to a burned point
//   (CDetailGrass::CreateSectorGrassInUnit) and is made again at once
//   (I3DEngine::UpdateDetailObjects); the flag lives in the heightmap, which
//   a level or save load reloads;
// - the level's vegetation (NGPScorchVeg.cpp): within fCore, up to fRemoveH
//   tall and not AI cover, taken away. (A darker instance, AddStaticObject's
//   brightness, showed no change on Training's grass, 2026-10-20: not used.)
// False when there is no such mark.
bool NGP_ScorchBurn(ISystem *pSystem, int nId, const SNGPScorchBurn &b, SNGPScorchBurnt &out);

// NGPScorchVeg.cpp: burns the level's vegetation in the given rectangle;
// true when vegetation of the level the 3D engine holds was taken away
// (CXGame then loads the level anew for a save of it: nothing else brings
// the vegetation back); forgets the records (a level load, shutdown).
void NGP_ScorchVegBurn(ISystem *pSystem, float cx, float cy, float ax, float ay, float hl, float hw,
	const SNGPScorchBurn &b, SNGPScorchBurnt &out);
bool NGP_ScorchVegDirty(ISystem *pSystem);
void NGP_ScorchVegForget();

// The 3D engine's burned-out flag of heightmap point x, y (the tests).
bool NGP_ScorchIsBurnedOut(ISystem *pSystem, int x, int y);

// Removes every mark; the number removed. Called by CXGame at a save load
// (the engine removes every entity then) and by Scorch.lua.
int NGP_ScorchClear(ISystem *pSystem);

// CXSystemBase, before I3DEngine::LoadLevel: removes every mark and
// forgets the vegetation records (the engine loads them again).
void NGP_ScorchLevelLoad(ISystem *pSystem);

// The state of mark nId for the tests: false when there is none.
// nSubmitted counts the frames the render callback added it to the scene;
// burnt: what its burn changed (zero when not burnt).
bool NGP_ScorchInfo(int nId, float &fAlpha, int &nVerts, int &nTris, int &nSubmitted, SNGPScorchBurnt &burnt);

// The number of marks, of render callbacks run, of marks added to the
// scene over all frames and of level loads (NGP_ScorchLevelLoad) for the
// tests.
void NGP_ScorchStats(int &nMarks, int &nCallbacks, int &nSubmitted, int &nLevelLoads);

// CXGame::Init (also in the Sandbox editor, which has no render callback of
// its own): registers the render callback. With bEditor the marks never burn
// (NGP_ScorchBurn changes nothing): the burned-out heightmap points and the
// vegetation taken away would stay on the level after its game mode, and
// the editor keeps its own vegetation map (section 101).
// ~CXGame: takes it off and frees every mark while the renderer lives.
void NGP_ScorchInit(ISystem *pSystem, bool bEditor);
void NGP_ScorchShutdown(ISystem *pSystem);

#endif // NGP_SCORCH_H
