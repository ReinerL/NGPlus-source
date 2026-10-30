//////////////////////////////////////////////////////////////////////
// [NGP] Blood on vehicles (BLOOD_POOLS_SPEC.md "Vehicles", CRYGAME_DLL_SPEC.md
// section 77).
//
// A vehicle is a physical entity that moves: the engine's decals with it as
// owner follow it but are alpha blended at full brightness, and the ground's
// blood (NGPBloodPool.cpp) takes terrain and brushes only. So a splat on a
// vehicle is a mesh cut from the part it lies on (an object slot of the
// vehicle, or of one of its window entities: a BreakableObject bound to it),
// in that part's own space, kept here by the vehicle and drawn by the
// vehicle's container (CVehicle::OnDraw, whenever the 3D engine draws the
// vehicle) through a render object with the part's current matrix. The
// shader NGPBloodVehicle is the splat's in the part's space (the camera and
// the sun turned into it) with the blood's own colour lit over the
// darkened paint. A part that is not drawn any more (a broken window shows
// its shards, a wreck hides the hull) draws no blood.
//
// See Mods/FarCryNGPlus/specs/BLOOD_POOLS_SPEC.md and CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_VEHICLE_BLOOD_H
#define NGP_VEHICLE_BLOOD_H

struct ISystem;
struct IEntity;
struct SRendParams;

// A splat to lay on a vehicle: the ray from x, y, z along dx, dy, dz
// (fProbe m) against the entity it lies on (nOn: the vehicle or a window of
// it, 0 the vehicle) finds the point; nSlot the object slot (-1: the part
// the ray met).
struct SNGPVehicleBloodDesc
{
	float x, y, z;
	float dx, dy, dz;
	float fProbe;
	float fWidth;		// m: the texture's full width, the square's side
	float fAngle;		// degrees about the surface normal
	float fUp, fDown;	// m: the part's surfaces this far over and under the plane are taken
	float fMinFace;		// a triangle facing the plane's normal less than this is left out
	float fLift;		// m: vertices over their triangle
	int nOn;
	int nSlot;
	int nTexture;		// the texture the shader's $FromRE layers read
	const char *pszShader;
};

struct SNGPVehicleBloodMade
{
	bool bMade;
	int nId;			// the splat's handle
	int nSlot;			// the slot it lies on
	int nVerts, nTris;
	int nFacing, nOutside;
	bool bFull;
	const char *pszError;
};

// The first thing a ray meets among the terrain, static objects and rigid
// bodies (no living entity): nEntity its game entity (0: the terrain or a
// brush), nPart its physical part (a vehicle's part is its object slot),
// where and its normal. False: nothing.
bool NGP_VehicleBloodRay(ISystem *pSystem, const Vec3 &org, const Vec3 &dir, int &nEntity, int &nPart, Vec3 &pt,
	Vec3 &n);

// Lays a splat on vehicle nVehicle (an entity with a vehicle container).
void NGP_VehicleBloodAdd(ISystem *pSystem, int nVehicle, const SNGPVehicleBloodDesc &desc, SNGPVehicleBloodMade &made);

// A splat's opacity (0..1); its removal; its state for the tests and the
// debug log. False when there is no such splat.
bool NGP_VehicleBloodAlpha(int nId, float fAlpha);
bool NGP_VehicleBloodRemove(int nId);
bool NGP_VehicleBloodInfo(int nId, float &fAlpha, int &nVehicle, int &nOn, int &nSlot, int &nVerts, int &nTris,
	int &nSubmitted);

// Every splat removed (a load, a level change); splats alive and drawn over
// all frames.
void NGP_VehicleBloodClear();
void NGP_VehicleBloodStats(int &nSplats, int &nSubmitted);

// CVehicle::OnDraw: the splats of this vehicle, once a frame, not in the
// shadow, fog or reflection passes.
void NGP_VehicleBloodDraw(IEntity *pVehicle, const SRendParams &rp);

// CXGame::Init / ~CXGame.
void NGP_VehicleBloodInit(ISystem *pSystem);
void NGP_VehicleBloodShutdown();

#endif // NGP_VEHICLE_BLOOD_H
