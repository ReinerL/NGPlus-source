//////////////////////////////////////////////////////////////////////
// [NGP] Blood pools under corpses and severed pieces, drawn by NGPlus
// instead of the engine's decal.
//
// The engine's pool (BasicPlayer's dead timer -> GetProjectedBloodPos ->
// I3DEngine::CreateDecal) lives 30 s in a ring of 512 decals that bullet
// holes share, and on a brush it is drawn by the system shader Decal_2D_VP:
// the texture times the render object's ambient, which CDecal::Process never
// sets (1, 1, 1), so in a dark room the pool shows at full brightness
// (Cry3DEngine Decal.cpp, Templates.csl). So a pool is an entity of its own
// (class NGPBloodPool, spawned by BloodPools.lua) with a container that
// draws a mesh laid on the ground under it:
// - the mesh: the surfaces in the pool's box (a square on the plane where
//   its centre ray hit, a depth over and under it), as the engine's decals
//   take an object's own triangles: the terrain's heightmap cells and the
//   brushes' triangles, clipped to the box and the water level, lifted a
//   little; a triangle facing away from the plane is left out;
// - the same entity and mesh carry the blood splats of hits and of
//   Mindblower (BloodPools.lua Splat, the hit's GetProjectedBloodPos): the
//   centre ray along the hit, the vanilla decal's texture through the
//   shader NGPBloodSplat's $FromRE layers;
// - the drawing: CEntity::DrawEntity calls the container's OnDraw whenever
//   the 3D engine draws the entity (in its sector or vis area, indoors as
//   outdoors), which adds the mesh's render elements to the scene through a
//   temporary render object (world space), once a frame, not in the shadow,
//   fog or reflection passes. The mod shader NGPBloodPool multiplies the
//   frame (the floor as lit: lightmap, lights, shadows) by the blood colour
//   (all but black where the pool is thick), then adds its gloss: the light
//   around the pool and a lamp's and the sun's glints (BLOOD_POOLS_SPEC.md).
// The render element's custom data hands the shader the pool's tangent
// frame, its growth (the vanilla pool's: sqrt of its age over grow_time),
// the sun's share (0 indoors or when the sun is hidden from the pool), the
// light around it (the 3D engine's ambient for an object there) and the
// lamp it mirrors (of the lights on the entity the brightest at the pool:
// its direction and colour), set every frame it is drawn; its colour alpha
// is the pool's opacity (fading out).
//
// See Mods/FarCryNGPlus/specs/BLOOD_POOLS_SPEC.md and CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_BLOOD_POOL_H
#define NGP_BLOOD_POOL_H

struct ISystem;
struct IScriptSystem;
struct IEntity;

// A pool or splat to lay: the point its centre ray starts from and its
// direction, the texture's full width, its turn about the surface normal,
// and which surfaces the mesh takes.
struct SNGPBloodPoolDesc
{
	float x, y, z;		// the centre ray's start
	float dx, dy, dz;	// its direction (a pool: straight down)
	float fWidth;		// m: the texture's full width, the square's side
	float fAngle;		// degrees about the surface normal
	float fProbe;		// m: the centre ray's length
	float fUp, fDown;	// m: surfaces this far over and under the plane are taken (a curb, a ledge)
	float fDepthGrow;	// m per m: ... and this much more per m from the centre (the ground curves; 0: none)
	float fMinUp;		// the centre's surface facing against the ray less than this: none (a pool on a wall)
	float fMinFace;		// a surface triangle facing the plane's normal less than this is left out
	float fLift;		// m: vertices over the surface along their normal
	float fGrowTime;	// s: the pool's growth (0: full size at once)
	float fSunProbe;	// m: the ray towards the sun (0: no sun)
	int nDraw;			// 1: drawn from the entity's OnDraw, 2: from the 3D engine's render callback, 3: both
	int nTexture;		// the texture id the shader's $FromRE layers read (0: none)
	const char *pszShader;
	// a pool that flows (BLOOD_POOLS_SPEC "Flow"; 0: none, a splat): on a
	// slope of at least fFlowMinSlope (the normal's horizontal part) its frame
	// runs downhill and it reaches 1 + fFlowStretch x the slope pool widths
	// along it (its uphill half as laid, its downhill half stretched), its
	// downhill half's arrival times fFlowSpread x the slope (at most
	// fFlowSpreadMax) sooner at its end, its texture turned by fAngle in the
	// downhill frame; a stream runs from under it, fStreamStart of the way
	// from the centre to its downhill edge (fEdgeU: the texture's coverage
	// edge along u), up to fStreamMax x the slope m long at fStreamSpeed x
	// the slope m/s, coming out at that edge fStreamDelay s after the pool
	// has spread there (fEdgeArrival: the texture's arrival time at that
	// edge); walls under the plane down to
	// fDripDepth m (facing the normal at most fDripWallFace) take drips that
	// run down fDripSpeed m/s, fDripDelay s after the floor above has blood
	// (pszWallShader: the walls' shader, their own chunk; none: no walls).
	// A pool narrower than fStreamRef m draws its stream as much smaller: its
	// length, speed and texture (0: always full size)
	int nFlow;
	const char *pszWallShader;
	float fFlowMinSlope, fFlowStretch, fFlowSpread, fFlowSpreadMax;
	float fEdgeU, fEdgeArrival;
	float fStreamMax, fStreamSpeed, fStreamDelay, fStreamStart, fStreamRef;
	// the stream: one of nStreamVariants side by side in its texture, picked
	// by fStreamPick (0..1)
	int nStreamVariants;
	float fStreamPick;
	float fDripDepth, fDripWallFace, fDripSpeed, fDripDelay;
};

// What NGP_BloodPoolCreate made, or why not.
struct SNGPBloodPoolMade
{
	bool bMade;
	int nVerts, nTris;
	float fCentre[3];	// where the centre ray hit
	float fNormal[3];	// the surface normal there
	bool bIndoor;		// in a vis area
	float fSun;			// the sun's share given to the shader
	const char *pszError;	// when not made
	// the debug log: the centre ray's hit on the terrain (else an object);
	// the mesh's triangles from the terrain (nTerrainTris) and from the
	// brushes (nObjects of them, nObjectTris); static objects left out
	// (nSkipped: vegetation, game entities, a mesh not readable); surface
	// triangles facing away (nFacing) or outside the box (nOutside); bFull:
	// the vertex cap was reached
	bool bCentreTerrain;
	int nTerrainTris, nObjects, nObjectTris, nSkipped, nFacing, nOutside;
	bool bFull;
	// the debug log's geometry: the centre ray's normal as the physics gave
	// it, the frame used (fT along u, fB along v), the mesh's box (world);
	// bFixedNormal / bFixedFrame: the normal / frame was not a finite unit
	// vector and was replaced (against the ray / the world's axes);
	// nBadVerts: vertices not finite or out of the box's reach ("bad mesh")
	float fRawNormal[3], fT[3], fB[3], fBoxMin[3], fBoxMax[3];
	bool bFixedNormal, bFixedFrame;
	int nBadVerts;
	// a flowing pool: its slope, stretch, downhill head start, stream's
	// length at most and scale; the wall triangles it takes for drips
	float fSlope, fStretch, fSpread, fStreamMax, fStreamScale;
	int nStreamPick;
	int nWallTris;
};

// Builds the pool of entity nEntityId (an NGPBloodPool without a container)
// and attaches its container: the entity moves to the pool's centre, gets a
// render state and the mesh's box. Opacity 1.
void NGP_BloodPoolCreate(ISystem *pSystem, int nEntityId, const SNGPBloodPoolDesc &desc, SNGPBloodPoolMade &made);

// Sets the opacity of entity nEntityId's pool (clamped to 0..1). False when
// it has none.
bool NGP_BloodPoolAlpha(ISystem *pSystem, int nEntityId, float fAlpha);

// The state of entity nEntityId's pool for the tests; false when it has none.
// nSubmitted counts the frames it was added to the scene; fLamp the
// brightness of the lamp it mirrored when last drawn (0: none), fAmbient the
// brightest channel of the light around it then.
bool NGP_BloodPoolInfo(ISystem *pSystem, int nEntityId, float &fAlpha, float &fGrow, int &nVerts, int &nTris,
	int &nSubmitted, float &fSun, float &fLamp, float &fAmbient, int &nSubmittedCb);

// The 3D engine's render callback (NGP_ScorchRender, which owns the one
// slot; it runs while outdoor areas are in view): the pools drawn that way
// (blood_pool.draw 2 or 3), once a frame, in view.
void NGP_BloodPoolRenderCallback();

// Pools alive (containers not yet released) and pools drawn over all frames.
void NGP_BloodPoolStats(int &nPools, int &nSubmitted);

// CScriptObjectPlayer::GetProjectedBloodPos (the vanilla pool under a corpse,
// straight down; the blood of a hit, along it): asks
// NGP_BloodPools:OnVanilla(entity, pos, table name, distance, dir); true
// when NGPlus laid it (no engine decal).
bool NGP_BloodPoolVanilla(IScriptSystem *pSS, IEntity *pEntity, float x, float y, float z, float dx, float dy, float dz,
	const char *pszTable, float fDist);

// CXGame::Init / ~CXGame: the system the containers use.
void NGP_BloodPoolInit(ISystem *pSystem);
void NGP_BloodPoolShutdown();

#endif // NGP_BLOOD_POOL_H
