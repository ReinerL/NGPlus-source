
//////////////////////////////////////////////////////////////////////
//
//	Crytek Source code 
//	Copyright (c) Crytek 2001-2004
//  
//	File: ScriptObjectGame.h
//  Description:	
//		Interface of the CScriptObjectGame script wrapper.
//		This class implements script-functions for exposing the Game functionalities
//		REMARKS:
//		After initialization of the script-object it will be globally accessable through scripts using the namespace "Game".
//
//		Example:
//		local players=Game.GetPlayers();
//
//		IMPLEMENTATIONS NOTES:
//		These function will never be called from C-Code. They're script-exclusive.
//
//	History: 
//	- March 2001: File created
//	- February 2005: Modified by Marco Corbetta for SDK release
//	- October 2006: Modified by Marco Corbetta for SDK 1.4 release
//
//////////////////////////////////////////////////////////////////////

#if !defined(AFX_SCRIPTOBJECTGAME_H__52FF12D6_6378_4A6E_AA1F_A7867997F86A__INCLUDED_)
#define AFX_SCRIPTOBJECTGAME_H__52FF12D6_6378_4A6E_AA1F_A7867997F86A__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000

#include <IScriptSystem.h>
#include <_ScriptableEx.h>
#include <ScriptObjectVector.h>

class CXGame;

#define PICK_SELONLY		0x00000001
#define PICK_SELADD			0x00000002
#define	PICK_SELSUB			0x00000003

class CScriptObjectRenderer;
typedef std::vector<CScriptObjectRenderer *> SORVec;

//////////////////////////////////////////////////////////////////////
class CScriptObjectGame :
public _ScriptableEx<CScriptObjectGame>
{

public: 

	CScriptObjectGame();
	virtual ~CScriptObjectGame();

	void Init(IScriptSystem *pScriptSystem,CXGame *pGame);
	void Reset();
	void OnNETServerFound(CIPAddress &ip, SXServerInfos &pServerInfo);
	void OnNETServerTimeout(CIPAddress &ip);

public:

	int GetCDPath(IFunctionHandler *pH);
	int GetUserName(IFunctionHandler *pH);
	int ReloadMaterials(IFunctionHandler *pH);
	int GetRandomRespawnPoint(IFunctionHandler *pH); //void (return vector)
	int RefreshServerList(IFunctionHandler *pH); //void (return void)
	int ClearServerInfo(IFunctionHandler *pH);
  int GetServerInfo(IFunctionHandler *pH);
	int GetServerListInfo(IFunctionHandler *pH);
	int ExecuteRConCommand(IFunctionHandler *pH);
	int GetPlayers(IFunctionHandler *pH); //void (return void)
	int SetHUDFont(IFunctionHandler *pH);
	int GetHudStringSize(IFunctionHandler *pH);
	int WriteHudNumber(IFunctionHandler *pH);
	int WriteHudString(IFunctionHandler *pH);	
	int WriteHudStringFixed(IFunctionHandler *pH);
	int GetActions(IFunctionHandler *pH);
	int IsPlayer(IFunctionHandler *pH);
	int	GetServerList(IFunctionHandler *pH);
	int	__RespawnEntity(IFunctionHandler *pH);
	int ListPlayers(IFunctionHandler *pH);
	int CheckMap(IFunctionHandler *pH);
	int GetMapDefaultMission(IFunctionHandler *pH);
	int CleanUpLevel(IFunctionHandler *pH);	// unload the level
	
	/////////////////////////////////////////////////////////////			
	int	LoadStreamingSound(IFunctionHandler *pH);
	int StopMusic(IFunctionHandler *pH);

	int SetTimer(IFunctionHandler *pH);
	int KillTimer(IFunctionHandler *pH);

	/////////////////////////////////////////////////////////////		
	int GetWeaponClassIDByName(IFunctionHandler *pH);

	/////////////////////////////////////////////////////////////		
	int PickEntities(IFunctionHandler *pH);

	/////////////////////////////////////////////////////////////		
	int GetEntitiesScreenSpace(IFunctionHandler *pH);
	int GetEntitiesInRange(IFunctionHandler *pH); // [NGP] like GetEntitiesScreenSpace but no ray check, with range param
	int GetVehiclesInRange(IFunctionHandler *pH); // [NGP] visible, intact vehicles near the local player (HUD compass)
	int NGPSetupShockwave(IFunctionHandler *pH); // [NGP] grenade shockwave: material + sphere + numbers of its particle effect (SHOCKWAVE_SPEC)
	int NGPGetEffectParams(IFunctionHandler *pH); // [NGP] autotest: live process-0 params of a particle effect
	int NGPSetupHeatHaze(IFunctionHandler *pH); // [NGP] fire heat haze: model + numbers of the haze slots, the shader's Public values (HEAT_HAZE_SPEC)
	int NGPCompareShots(IFunctionHandler *pH); // [NGP] autotest: difference of two screenshots inside a rectangle (NGPHeatHaze.cpp)
	int NGPFpBody(IFunctionHandler *pH);       // [NGP] first-person body: (on, shadow, shear, crouch_shear, ladder_shear, pitch_start, pitch_full, shear_rate) -> 1 (NGPFpBody.cpp)
	int NGPFpBodyPart(IFunctionHandler *pH);   // [NGP] first-person body: (model, part file) -> 1 / nil
	int NGPFpBodyInfo(IFunctionHandler *pH);   // [NGP] first-person body: () -> { on, shadow, slot, draws, shear, model, part, why }
	int NGPSetCharViewDist(IFunctionHandler *pH);  // [NGP] character view distance: (metres) -> 1; 0 level default, > 0 metres, < 0 unlimited (NGPCharViewDist.cpp)
	int NGPCharViewDistInfo(IFunctionHandler *pH); // [NGP] character view distance: ([entityId]) -> { metres, k, tracked, forced, sweeps [, ratio, orig, radius, maxdist, enginemax, drawage, held] }
	int NGPSetObjViewDist(IFunctionHandler *pH);   // [NGP] object draw distance: (scale) -> 1; a multiple 1..4 of the retail e_obj_view_dist_ratio (NGPObjViewDist.cpp, section 120)
	int NGPSetCharLod(IFunctionHandler *pH);       // [NGP] character detail: (level) -> 1; 0 the retail ca_LodBias, 1 the full model to 16 m (NGPObjViewDist.cpp, section 120)
	int NGPObjViewDistInfo(IFunctionHandler *pH);  // [NGP] object draw distance and character detail: () -> { scale, base, k, set, writes, mp, lod, lodbase, lodbias, lodset, fov }
	int NGPTreeBudget(IFunctionHandler *pH);       // [NGP] tree budget: (on, high, low) -> 1; the render object marks (NGPTreeBudget.cpp, section 130)
	int NGPVegetSpriteBase(IFunctionHandler *pH);  // [NGP] tree budget: () -> the player's e_vegetation_sprites_distance_ratio, unscaled (section 130)
	int NGPTreeBudgetInfo(IFunctionHandler *pH);   // [NGP] tree budget: ([reset]) -> { on, armed, factor, minfactor, base, cvar, objects, maxobjects, frames, overhigh, full, high, low }
	int GetTerrainSize(IFunctionHandler *pH); // [NGP] returns terrain edge size in world units (square terrain, origin (0,0))
	int NGPMakeDir(IFunctionHandler *pH); // [NGP] create directory (recursive) via ICryPak::MakeDir; returns 1 on success
	int NGPReadTextFile(IFunctionHandler *pH); // [NGP] whole text of a real file under the game root (autotests); nil if missing
	int NGPLocalize(IFunctionHandler *pH); // [NGP] the text a "@key" shows, UTF-8 (autotests); nil for an unknown key
	int NGPScreenShot(IFunctionHandler *pH); // [NGP] autotest: queue a back-buffer TGA of this frame (written before RenderEnd)
	int NGPScreenShotPending(IFunctionHandler *pH); // [NGP] autotest: number of queued screenshots not written yet
	int NGPIconStudioSetup(IFunctionHandler *pH); // [NGP] icon studio: (fov, ambient r, g, b)
	int NGPIconStudioSetLight(IFunctionHandler *pH); // [NGP] icon studio: (i, x, y, z, r, g, b, radius, spec)
	int NGPIconStudioDraw(IFunctionHandler *pH); // [NGP] icon studio: (model, x, y, w, h, bg, yaw, elev, zoom) -> 1 / nil
	int NGPIconStudioRelease(IFunctionHandler *pH); // [NGP] icon studio: release cached models
	int NGPSaveThumbnail(IFunctionHandler *pH); // [NGP] load menu: texture of a save's thumbnail (or nil)
	int NGPProfileThumbnail(IFunctionHandler *pH); // [NGP] Profiles screen: the same for a save of any profile
	int NGPLoadThumbnail(IFunctionHandler *pH, bool bProfileArg); // [NGP] shared body of the two
	int NGPSaveThumbnailPending(IFunctionHandler *pH); // [NGP] 1 while a save's thumbnail is not taken yet
	int NGPDrawSaveThumbnail(IFunctionHandler *pH); // [NGP] load menu: draws a thumbnail slot in 800x600 space
	int NGPUIClick(IFunctionHandler *pH); // [NGP] autotest: queue one UI left click at the current UI cursor (UI:SetMouseXY first)
	int NGPUIWheel(IFunctionHandler *pH); // [NGP] autotest: queue UI mouse wheel steps (+ down, - up)
	int NGPUITakeWheel(IFunctionHandler *pH); // [NGP] wheel steps the UI got since the last call (self-drawn pages)
	int NGPGetScreenInfo(IFunctionHandler *pH); // [NGP] screen mode: the monitor's size, the game window's rect and style
	int NGPLoadingScreenStats(IFunctionHandler *pH); // [NGP] loading screen counters (autotest)
	int NGPLoadingScreenPreview(IFunctionHandler *pH); // [NGP] loading screen over normal frames
	int NGPLoadingScreenShots(IFunctionHandler *pH); // [NGP] screenshots of the next load's frames
	int NGPSetParticleQ0(IFunctionHandler *pH); // [NGP] set q0 (initial quaternion offset) on a particle entity's physics
	int NGPFreezeStuckOrientation(IFunctionHandler *pH); // [NGP] freeze a particle entity in a velocity-derived stuck pose (q0 + zero forces, atomic)
	int NGPFreezeAtRest(IFunctionHandler *pH);           // [NGP] freeze a particle entity at its CURRENT orientation, zero forces only (bounce-to-rest)
	int NGPGetParticleHitPart(IFunctionHandler *pH);     // [NGP] returns partid[1] from last particle collision (vanilla GetParticleCollisionStatus omits this field)
	int NGPGetBoneTransform(IFunctionHandler *pH);       // [NGP] returns world pos+quat of a target's bone for manual attachment tracking
	int NGPPreloadCharModel(IFunctionHandler *pH);      // [NGP] dismemberment: (file) -> 1 when loaded into the body cache, or nil
	int NGPCharDecal(IFunctionHandler *pH);             // [NGP] section 100: (entId, pos, dir, size, texture) -> 1 laid / 0 refused / nil no character
	int NGPCharDecalReplay(IFunctionHandler *pH);       // [NGP] section 100: (entId) -> records laid again on the visible submeshes past slot 0
	int NGPCharDecalCopy(IFunctionHandler *pH);         // [NGP] section 100: (fromId, toId, "bone;bone") -> records laid on toId
	int NGPCharDecalForget(IFunctionHandler *pH);       // [NGP] section 100: (entId [, clear])
	int NGPIsEditor(IFunctionHandler *pH);              // [NGP] section 101: () -> 1 in the Sandbox editor, else nil
	int NGPCharDecalCount(IFunctionHandler *pH);        // [NGP] section 100: (entId) -> records or nil
	int NGPCharDecalBurst(IFunctionHandler *pH);        // [NGP] section 113: (seconds, speed) -> 1 the decals built meanwhile grow at speed m/s on the facing side only / 0 the growth code not found
	int NGPCharDecalLimit(IFunctionHandler *pH);        // [NGP] section 113: (vertices) -> the decal vertices a character keeps, or nil (the code not found)
	int NGPCharBoneFrame(IFunctionHandler *pH);         // [NGP] section 100: (entId, bone) -> { x, y, z, qx, qy, qz, qw } model space, or nil
	int NGPCharPlaceByBone(IFunctionHandler *pH);       // [NGP] section 100: (entId, bone, slot, x, y, z, qx, qy, qz, qw) -> 1 / nil
	int NGPCharSubmesh(IFunctionHandler *pH);           // [NGP] dismemberment: (entId, file [, visible]) -> the slot the submesh took, or nil
	int NGPCharSubmeshRemove(IFunctionHandler *pH);     // [NGP] dismemberment: (entId, slot) -> 1 / nil
	int NGPCharSubmeshShow(IFunctionHandler *pH);       // [NGP] dismemberment: (entId, slot, visible) -> 1 / nil
	int NGPCharSubmeshes(IFunctionHandler *pH);         // [NGP] dismemberment: (entId) -> { n = slots, [i] = 1 visible / 0 hidden / -1 empty } or nil
	int NGPCharBonePhys(IFunctionHandler *pH);          // [NGP] dismemberment: (entId, bone, lock, nocollide) -> bits (1 joint locked, 2 part changed) or nil
	int NGPCharBoneHit(IFunctionHandler *pH);           // [NGP] dismemberment of the living: (entId, bone, on) -> 1 / 0 (no part) / nil (not living)
	int NGPCharBonePart(IFunctionHandler *pH);          // [NGP] dismemberment: (entId, bone) -> { x, y, z, flags, jflags, jparent } of a corpse's bone part, or nil
	int NGPCharBleed(IFunctionHandler *pH);             // [NGP] dismemberment: (entId, bone, effect, rate, count, x, y, z, dx, dy, dz) -> emitter handle, or nil
	int NGPCharBleedStop(IFunctionHandler *pH);         // [NGP] dismemberment: (entId, handle) -> 1 / nil (handle -1: all, always 1)
	int NGPEntityBleed(IFunctionHandler *pH);           // [NGP] dismemberment: (entId, slot, effect, rate, count, x, y, z, dx, dy, dz) -> slot, or nil
	int NGPScorchFootprint(IFunctionHandler *pH);       // [NGP] burnt ground: (entId) -> { cx, cy, ax, ay, hl, hw, zmin, ground, water, indoor } or nil
	int NGPScorchCreate(IFunctionHandler *pH);          // [NGP] burnt ground: (desc) -> { id, verts, tris, ... } or { error }
	int NGPScorchAlpha(IFunctionHandler *pH);           // [NGP] burnt ground: (id, alpha) -> 1 / nil
	int NGPScorchRemove(IFunctionHandler *pH);          // [NGP] burnt ground: (id) -> 1 / nil
	int NGPScorchClear(IFunctionHandler *pH);           // [NGP] burnt ground: () -> marks removed
	int NGPScorchBurn(IFunctionHandler *pH);            // [NGP] burnt ground: (id, { core, remove_h }, on) -> { points, removed } or nil
	int NGPScorchInfo(IFunctionHandler *pH);            // [NGP] burnt ground: (id) -> { alpha, verts, tris, submitted } or nil; () -> { marks, callbacks, submitted }
	int NGPBloodPoolCreate(IFunctionHandler *pH);      // [NGP] blood pools and splats: (entId, desc) -> { verts, tris, x, y, z, nx, ny, nz, sun, indoor } or { error }, with where the mesh came from
	int NGPBloodRibbonCreate(IFunctionHandler *pH);    // [NGP] a section of a dragged body's ribbon trail: (entId, desc with strip, v0, dv) -> as NGPBloodPoolCreate
	int NGPBloodPoolCreateWith(IFunctionHandler *pH, bool bRibbon);  // [NGP] both: the desc read, the mesh laid
	int NGPBloodPoolAlpha(IFunctionHandler *pH);       // [NGP] blood pools: (entId, alpha) -> 1 / nil
	int NGPBloodRibbonFade(IFunctionHandler *pH);      // [NGP] a piece smear's ends: (entId, fade_in, fade_out) -> 1 / nil
	int NGPBloodPoolInfo(IFunctionHandler *pH);        // [NGP] blood pools: (entId) -> { alpha, grow, verts, tris, submitted, sun, lamp, ambient } or nil; () -> { pools, submitted }
	int NGPSetupBloodSpray(IFunctionHandler *pH);      // [NGP] the blood a hit throws: ({ shader, texture, effects }) -> { set, ready, missing } or { error }
	int NGPVehicleBloodRay(IFunctionHandler *pH);      // [NGP] vehicle blood: (x, y, z, dx, dy, dz) -> { entity, part, x, y, z, nx, ny, nz } or nil
	int NGPVehicleBloodAdd(IFunctionHandler *pH);      // [NGP] vehicle blood: (vehicleId, desc) -> { id, slot, verts, tris } or { error }
	int NGPVehicleBloodAlpha(IFunctionHandler *pH);    // [NGP] vehicle blood: (id, alpha) -> 1 / nil
	int NGPVehicleBloodRemove(IFunctionHandler *pH);   // [NGP] vehicle blood: (id) -> 1 / nil
	int NGPVehicleBloodInfo(IFunctionHandler *pH);     // [NGP] vehicle blood: (id) -> { alpha, vehicle, on, slot, verts, tris, submitted } or nil; () -> { splats, submitted }
	int NGPVehicleBloodClear(IFunctionHandler *pH);    // [NGP] vehicle blood: () -> 1, every splat removed
	int NGPFlatTyre(IFunctionHandler *pH);             // [NGP] flat tyres: (vehicleId, wheelSlot, slot, share, tread_min, rim_rubber, top_collapse, spread, bulge) -> 1 or an error string
	int NGPFlatTyreInfo(IFunctionHandler *pH);         // [NGP] flat tyres: (vehicleId, wheelSlot) -> { share, slot, verts, ... state } or nil; () -> { tyres, updates }
	int NGPFlatTyreClear(IFunctionHandler *pH);        // [NGP] flat tyres: () -> 1, every flat tyre forgotten
	int NGPRagdollTone(IFunctionHandler *pH);           // [NGP] death animations: (entId, ks, kd) -> joints set on a corpse's ragdoll, or nil
	int NGPRagdollPush(IFunctionHandler *pH);           // [NGP] death animations: (entId, bone, x, y, z) -> 1 / 0 (no part) / nil (no ragdoll)
	int NGPCharDecalLod(IFunctionHandler *pH);          // [NGP] character decals: (entId, scale) -> the LOD distance scale kept on a player / AI, or nil
	int NGPSetEntityQuat(IFunctionHandler *pH);          // [NGP] set a particle entity's q0 from explicit quaternion (xyzw)
	int NGPSetEntityPosQuat(IFunctionHandler *pH);       // [NGP] atomic position+rotation set for bone tracking (overrides physics m_pos)

	// [NGP] Ballistics V2 (BALLISTICS_V2_SPEC.md)
	int NGPCacheBulletSnapshot(IFunctionHandler *pH);    // (bulletId, shooterId) -> snap shooter's current weapon firemode params
	int NGPReleaseBulletSnapshot(IFunctionHandler *pH);  // (bulletId) -> drop snapshot, called from Bullet entity OnRemove
	int NGPClearBulletSnapshots(IFunctionHandler *pH);   // () -> drop ALL snapshots, called from Lua at level transition
	int NGPLoadingSave(IFunctionHandler *pH);	// [NGP] () -> 1 while a save loads (CXGame::IsLoadingLevelFromFile), nil otherwise
	int NGPAISeesPoint(IFunctionHandler *pH);	// [NGP] (fx,fy,fz, tx,ty,tz, skipId, targetId) -> 1 / nil: the AI's sight ray (body discovery)
	int NGPRayCast(IFunctionHandler *pH);                // (originVec, stepVec, skipEntId) -> Lua hit table (full ray_hit fields)
	int NGPRayHeldWeapon(IFunctionHandler *pH);	// [NGP] section 116: (ox,oy,oz, sx,sy,sz, skipId [, pad, mesh]) -> the gun in a character's hands the segment meets, or nil
	int NGPApplyBulletHit(IFunctionHandler *pH);         // (bulletId, hitTable) -> resolve snapshot, build SWeaponHit, call CWeaponClass::ProcessBulletHit
	int NGPSetEntityRotFromDir(IFunctionHandler *pH);    // (entId, dx, dy, dz) -> orient entity so its local +Y axis points along (dx,dy,dz)
	int NGPGetCameraForward(IFunctionHandler *pH);       // (shooterId) -> {x,y,z} unit forward vector of the shooter's camera (matches vanilla Fire() dir math)
	int NGPGetWeaponBaseParams(IFunctionHandler *pH);   // [NGP] weapon tiers: (class name, firemode 0-based) -> fire params table of the class (loads it if needed)
	int NGPWorldToScreen(IFunctionHandler *pH);          // (wx, wy, wz) -> {x, y, on_screen} in HUD virtual 800x600 coords (uses IRenderer::ProjectToScreen)
	int NGPGetPhysInfo(IFunctionHandler *pH);            // (entId) -> {mass, submerged, parts} of the body (pickup buoyancy tuning)
	int NGPLivingInfo(IFunctionHandler *pH);             // [NGP] (entId) -> {flying, ground, gravity, swimming, ladder, mounted, vehicle, ...} of a living character, or nil
	int NGPCrashTest(IFunctionHandler *pH);              // [NGP] -DEVMODE only: crashes on purpose (autotest "crashreport")
	int NGPDeviceTest(IFunctionHandler *pH);             // [NGP] -DEVMODE only: ("stats") -> device watch counters, ("nested" / "double" / "double_next" / "reset" / "cancel") -> 1, a device scenario staged (autotest)
	int NGPHoldFire(IFunctionHandler *pH);               // [NGP] -DEVMODE only: (seconds) -> 1, the fire key held that long (autotests); 0 releases
	int NGPHoldAction(IFunctionHandler *pH);             // [NGP] -DEVMODE only: (name, seconds) -> 1, that action's key held that long of game time (autotests); 0 releases
	int NGPTriggerFireMode(IFunctionHandler *pH);        // [NGP] -DEVMODE only: () -> 1, one press of the fire mode key (autotests)
	int NGPEnginePatched(IFunctionHandler *pH);          // [NGP] () -> 1 when the Cry3DEngine IsBoxOccluded loop fix is in place (NGPEnginePatch.cpp)
	int NGPAITargetGuard(IFunctionHandler *pH);          // [NGP] () -> { found, cleared } (NGPAITargetGuard.cpp)
	int NGPAITargetGuardTest(IFunctionHandler *pH);      // [NGP] (id) -> 1: a stale AI target planted at the next frame (-DEVMODE)
	int NGPPhysicsPatched(IFunctionHandler *pH);         // [NGP] () -> 1 when the CryPhysics GetUnprojectionCandidates fan bound is in place (NGPEnginePatch.cpp)
	int NGPKeyboardLayout(IFunctionHandler *pH);         // [NGP] () -> { hkl, lang, changes, requests, keynames }: the keyboard layout (NGPKeyboardLayout.cpp)
	int NGPWriteHudStringF(IFunctionHandler *pH);        // [NGP] WriteHudString with the position as floats (HUD sway: text glides with its panel)
	int NGPHudStripDefaultKey(IFunctionHandler *pH);     // [NGP] (on) -> previous; HUD text without its "(Default G)" brackets (section 79)
	int NGPRealTime(IFunctionHandler *pH);               // [NGP] () -> seconds since CryGame.dll load (performance counter); no level load resets it, unlike System:GetCurrAsyncTime
	int NGPSaveHeaderStats(IFunctionHandler *pH);        // [NGP] () -> { prefix, whole, cached }: save headers read from a file's start, read whole, from the cache (section 115)
	int NGPSetTimeScale(IFunctionHandler *pH);           // [NGP] (scale 0.05..1) -> previous scale: game clock speed (slow motion, Adrenaline perk); 1 = normal
	int NGPSetViewCamera(IFunctionHandler *pH);          // [NGP] kill camera: (x, y, z, ax, ay, az, fov_mul, freeze) -> 1, 2 in a cutscene: the view camera for the next client updates (NGPKillCam.cpp)
	int NGPClearViewCamera(IFunctionHandler *pH);        // [NGP] kill camera: () the player's own view and input again
	int NGPViewCamera(IFunctionHandler *pH);             // [NGP] kill camera: () -> { pos, angles, fov_mul, freeze } or nil (autotest)
	int NGPSetPlayerThirdPerson(IFunctionHandler *pH);   // [NGP] kill camera: (on) -> 1: the local player's body in third / first person; nil without a player
	int NGPGetPlayerEye(IFunctionHandler *pH);           // [NGP] kill camera: () -> { pos, angles } of the local player's eye (a dead one's head), nil without a player
	int NGPThirdPerson(IFunctionHandler *pH);            // [NGP] third person: (on, side, up, back, margin, ease, probe, aim_range, close_in, close_out, side_ease) -> 1
	int NGPThirdPersonView(IFunctionHandler *pH);        // [NGP] third person: (third) -> 1, 0 in a vehicle or dead, nil without a player
	int NGPCover(IFunctionHandler *pH);                  // [NGP] cover: (on, range, dist, approach, probe_low, probe_high, edge, speed, speed_low, anim_speed, anim_speed_low, give_up) -> 1
	int NGPCoverToggle(IFunctionHandler *pH);            // [NGP] cover: the key's toggle (autotests) -> 1, nil without a player
	int NGPCoverInfo(IFunctionHandler *pH);              // [NGP] cover: () -> { on, active, low, reached, edge, facing, normal, wall_dist, clip, last_out }
	int NGPThirdPersonInfo(IFunctionHandler *pH);        // [NGP] third person: () -> { on, active, back, want_back, side, cam, frames, close }
	int NGPPhotoMode(IFunctionHandler *pH);              // [NGP] photo mode: (on) -> 1, or why not (a string) (NGPPhotoMode.cpp, section 83)
	int NGPPhotoState(IFunctionHandler *pH);             // [NGP] photo mode: () -> { phase, run, first, console, pos, angles, fov }
	int NGPPhotoPhase(IFunctionHandler *pH);             // [NGP] photo mode: () -> the phase 0..3 (no table: called every HUD frame)
	int NGPPhotoCamera(IFunctionHandler *pH);            // [NGP] photo mode: (x, y, z, ax, ay, az, fov_mul) -> 1: the free camera; () -> 1: the player's own view again
	int NGPPhotoRun(IFunctionHandler *pH);               // [NGP] photo mode: (share 0..1) -> 1: time runs at that share of real speed, 0 stops it
	int NGPPhotoView(IFunctionHandler *pH);              // [NGP] photo mode: (third) -> 1: the body in third (1) or first (0) person
	int NGPPhotoBody(IFunctionHandler *pH);              // [NGP] photo mode: (show) -> 1: the body in third person shown or hidden
	int NGPMouseDelta(IFunctionHandler *pH);             // [NGP] () -> { x, y, z }: this frame's mouse deltas (sensitivity in x, y; the wheel in z)
	int NGPSetEnemyBullets(IFunctionHandler *pH);        // [NGP] (on 1/0) -> previous: AI firearm shots fly as bullets (Adrenaline perk)
	int NGPSetAIAim(IFunctionHandler *pH);               // [NGP] (table) -> 1: the AI aim model's numbers, each key given replaces one (NGPAIAim.h, section 104)
	int NGPSetSoundSpeed(IFunctionHandler *pH);          // [NGP] (share 0.05..1) -> previous: every sound but the music and kept ones plays at that share of its frequency while slow motion runs (NGPSoundSpeed.cpp)
	int NGPSetPlayerSpeed(IFunctionHandler *pH);         // [NGP] (share 0..1) -> previous: the local player moves at that share of real speed while slow motion runs (0 = with the world)
	int NGPPlayerSpeedMul(IFunctionHandler *pH);         // [NGP] () -> the multiplier the player's movement gets this frame (autotests)
	int NGPSetPlayerAim(IFunctionHandler *pH);           // [NGP] (spread 0.01..1, settle 0 off or 1..100) -> previous spread: the local player's spread share and on-screen aim settle multiplier (Adrenaline)
	int NGPPlayerAim(IFunctionHandler *pH);              // [NGP] () -> { spread, settle (this frame), inaccuracy } (autotests)
	int NGPSetPlayerInaccuracy(IFunctionHandler *pH);    // [NGP] -DEVMODE only: (x 0.1..1) -> 1, the local player's vanilla accuracy accumulator (autotests)
	int NGPPlaySoundFrom(IFunctionHandler *pH);          // [NGP] (sound, ms) -> 1 / nil: Sound:PlaySound from ms into it; nil when it does not play (out of hearing)
	int NGPPlaySoundKept(IFunctionHandler *pH);          // [NGP] (sound) -> channel handle or nil: Sound:PlaySound, the channel kept at its own frequency in slow motion (the Adrenaline heartbeat)
	int NGPSoundInfo(IFunctionHandler *pH);              // [NGP] () -> { on, factor, last, kept, music }: the sound speed hooks and the last channels started (autotests)
	int NGPSoundChannel(IFunctionHandler *pH);           // [NGP] (handle) -> { own, now, kind } or nil: a tracked channel's own frequency, FMOD's now (autotests)
	int NGPSetSoundOcclusion(IFunctionHandler *pH);      // [NGP] section 123: (cfg) the muffled sound's settings
	int NGPSoundOcclusionInfo(IFunctionHandler *pH);     // [NGP] section 123: () -> state (autotests)
	int NGPSoundOcclusionQuery(IFunctionHandler *pH);    // [NGP] section 123: (x, y, z) -> { level, cost, listener, source }
	int NGPSoundOcclusionChannel(IFunctionHandler *pH);  // [NGP] section 123: (handle) -> level or nil
	int NGPSetRoomReverb(IFunctionHandler *pH);          // [NGP] section 126: t -> the room reverb's settings
	int NGPRoomReverbInfo(IFunctionHandler *pH);         // [NGP] section 126: () -> the room reverb's state (autotests)
	int NGPLoadMusic(IFunctionHandler *pH);              // [NGP] -DEVMODE only: (xml path) -> 1, the music system's data replaced by that library; () unloads it (autotests)
	int NGPTriggerAction(IFunctionHandler *pH);          // [NGP] -DEVMODE only: (action name) -> 1, one press of that action's key through the client's handler (autotests)
	int NGPWeaponMaterialSlots(IFunctionHandler *pH);    // [NGP] () -> weapon material slots that carry a preset now (NGPWeaponMaterials.cpp)
	int NGPWeaponModelPath(IFunctionHandler *pH);        // [NGP] section 96 (model path) -> the path to load: its HD copy when ngp_wmodel_hd is on and it exists
	int NGPWeaponModelHD(IFunctionHandler *pH);          // [NGP] section 96 (weapon class) -> 1 when the loaded class's first-person model is an HD model, else nil
	int NGPWeaponModelSet(IFunctionHandler *pH);         // [NGP] section 96 (weapon class) -> "hd" / "ngphd" for the set its first-person model is from, else nil
	int NGPWeaponMaterialProbe(IFunctionHandler *pH);    // [NGP] -DEVMODE only: (class name | world model file [, template]) -> { slots, ours, cgf, templ, shader } of that weapon model (autotests)
	int NGPResetSurfaces(IFunctionHandler *pH);          // [NGP] -DEVMODE only: () -> material scripts; the surface manager reset as a level load does (autotests)
	int NGPHeapCheck(IFunctionHandler *pH);              // [NGP] () -> 1 sound / 0 broken / nil off: CrySystem free-list watchdog (NGPHeapCheck.cpp); (1) -> self-test on synthetic lists; (2) -> full walk
	int NGPHeapGuard(IFunctionHandler *pH);              // [NGP] () -> { pool, proxy, guard, diag, offmain_alloc, ... }: the heap guard's state and counters (NGPHeapGuard.cpp)
	int NGPHeapGuardTest(IFunctionHandler *pH);          // [NGP] -DEVMODE only: ("pool", threads, ms) / ("proxy") / ("doublefree", bytes) -> result table (autotest "heapguard")
	int NGPGetFireGeometry(IFunctionHandler *pH);        // (shooterId) -> {pos:{x,y,z}, dir:{x,y,z}} exactly mirroring vanilla CPlayer::GetFirePosAngles -- eye_pos + (eye_angles + shake)
	int GetPlayerEntitiesInRadius(IFunctionHandler *pH);
	int DrawRadar(IFunctionHandler *pH);
	int DrawHalfCircleGauge(IFunctionHandler *pH);
	/////////////////////////////////////////////////////////////		
	int ShowIngameDialog(IFunctionHandler *pH);
	int HideIngameDialog(IFunctionHandler *pH);

	int EnableUIOverlay(IFunctionHandler *pH);
	int IsUIOverlay(IFunctionHandler *pH);

	int EnableQuicksave(IFunctionHandler *pH);
	int GetServerIP(IFunctionHandler *pH);

	/////////////////////////////////////////////////////////////		
	int GetEntityTeam(IFunctionHandler *pH);
	int GetTeamScore(IFunctionHandler *pH);
	int GetTeamFlags(IFunctionHandler *pH);
	/////////////////////////////////////////////////////////////		

	int CreateVariable(IFunctionHandler *pH);//str
	int SetVariable(IFunctionHandler* pH);
	int RemoveVariable(IFunctionHandler *pH);//str
	int GetVariable(IFunctionHandler* pH);
	/////////////////////////////////////////////////////////////
	int Connect(IFunctionHandler *pH);
	int Reconnect(IFunctionHandler *pH);
	int Disconnect(IFunctionHandler *pH);
	int GetLevelList (IFunctionHandler* pH);
	int LoadLevel(IFunctionHandler *pH);
	int LoadLevelListen(IFunctionHandler *pH);
	int LoadLevelMPServer(IFunctionHandler *pH);  

	int GetVersion(IFunctionHandler *pH);
	int GetVersionString(IFunctionHandler *pH);

	int ReloadScripts(IFunctionHandler *pH);
	int Load(IFunctionHandler *pH);
	int Save(IFunctionHandler *pH);
	int LoadLatestCheckPoint(IFunctionHandler *pH);
	int ShowSaveGameMenu(IFunctionHandler *pH);
	int Quit(IFunctionHandler *pH);
	int IsPointInWater(IFunctionHandler *pH);
	int GetWaterHeight(IFunctionHandler *pH);
	int GetTagPoint(IFunctionHandler *pH);
	/////////////////////////////////////////////////////////////
	int IsServer(IFunctionHandler *pH);
	int IsClient(IFunctionHandler *pH);
	int IsMultiplayer(IFunctionHandler *pH);
	int GetMaterialIDByName(IFunctionHandler *pH);
	int ReloadMaterialPhysics(IFunctionHandler *pH);
	int StartRecord(IFunctionHandler *pH);
	int StopRecord(IFunctionHandler *pH);
	///////////////////////////////////////////////////////////////
	int Say(IFunctionHandler *pH);
	int SayTeam(IFunctionHandler *pH);
	int SayOne(IFunctionHandler *pH);
	int DisplayNetworkStats(IFunctionHandler *pH);
	int ForceScoreBoard(IFunctionHandler *pH);
	int GetMaterialBySurfaceID(IFunctionHandler *pH);

	int ReloadWeaponScripts(IFunctionHandler *pH);
	int AddWeapon(IFunctionHandler *pH);

	int SetViewAngles(IFunctionHandler *pH);
	int DumpEntities(IFunctionHandler *pH);
	int TouchCheckPoint(IFunctionHandler *pH);

	int GetSaveGameList(IFunctionHandler *pH);
	int ToggleMenu(IFunctionHandler *pH);
	int ShowMenu(IFunctionHandler *pH);
	int HideMenu(IFunctionHandler *pH);
	int IsInMenu(IFunctionHandler *pH);

	///NEW STUFF
	int SendMessage(IFunctionHandler *pH);
	int GetEntityClassIDByClassName(IFunctionHandler *pH);
	int SetCameraFov(IFunctionHandler *pH);
	int GetCameraFov(IFunctionHandler *pH);
	int NGPHorPlusFov(IFunctionHandler *pH);             // [NGP] (fov4x3) -> the camera FOV that keeps it on this screen (Hor+)
	int NGPFindModule(IFunctionHandler *pH);             // [NGP] (part) -> a loaded module whose name has it, or nil (install guard)
	int NGPEntityShadowMaps(IFunctionHandler *pH);       // [NGP] (entId, on) -> 1: ERF_CASTSHADOWMAPS of the entity set / cleared, no other flag; nil without an entity (pickup shadow)
	// [NGP] body shadows (NGPBodyShadows.cpp, CRYGAME_DLL_SPEC section 122)
	int NGPShadowBodiesNear(IFunctionHandler *pH);       // (x, y, z, r, max) -> { { id, class, x, y, z, indoor, hidden, size, flag, ours }, ... } nearest first
	int NGPShadowVolume(IFunctionHandler *pH);           // (entId, on) -> 1 / nil: ERF_CASTSHADOWVOLUME set where the level set none / taken back where NGPlus set it
	int NGPShadowVolumeForget(IFunctionHandler *pH);     // () -> 1: the record of NGPlus's flags dropped (a load, a level)
	int NGPFlashlightShadow(IFunctionHandler *pH);       // (on) -> 1: the local player's flashlight casts stencil shadows or not
	int ApplyStormToEnvironment(IFunctionHandler * pH);
	int CreateExplosion(IFunctionHandler *pH);
	int DrawLabel(IFunctionHandler *pH);
	int ForceEntitiesToSleep(IFunctionHandler *pH);
	int GetInstantHit(IFunctionHandler *pH);
	int GetMeleeHit(IFunctionHandler *pH);
	int SaveConfiguration(IFunctionHandler *pH);
	int LoadConfiguration(IFunctionHandler *pH);
	int LoadConfigurationEx(IFunctionHandler *pH);
	int RemoveConfiguration(IFunctionHandler *pH);	
	int DrawHealthBar(IFunctionHandler *pH);
	int LoadScript(IFunctionHandler *pH);
	int CreateRenderer(IFunctionHandler *pH);
	static void InitializeTemplate(IScriptSystem *pSS);
	int StartDemoPlay(IFunctionHandler *pH);
	int StopDemoPlay(IFunctionHandler *pH);
	int GetLevelName(IFunctionHandler *pH);
	int AddCommand(IFunctionHandler *pH);

	int SavePlayerPos(IFunctionHandler *pH);
	int LoadPlayerPos(IFunctionHandler *pH);

	int GetModsList(IFunctionHandler * pH);
	int LoadMOD(IFunctionHandler * pH);
	int GetCurrentModName(IFunctionHandler * pH);

private: 

	// [NGP] section 79: the HUD text functions cut the default-key brackets
	void NGP_HudText(wstring &swText);
	bool												m_bNGPStripDefaultKey;
	CXGame *											m_pGame;
	ISystem *											m_pSystem;
	IConsole *										m_pConsole;
	IRenderer *										m_pRenderer;
	I3DEngine *										m_p3DEngine;
	IInput *											m_pInput;
	IEntitySystem *								m_pEntitySystem;
	IPhysicalWorld *							m_pPhysicalWorld;
	IScriptObject *								m_psoNavigationPoint;
	IScriptObject *								m_psoVector;
	SORVec												m_vRenderersObjs;
	CScriptObjectVector						m_pGetTagPoint;
	std::vector<IScriptObject*>		m_pPlayersPool;	//!< This is pool of script objects passed back on request for players in radius.
	float													m_fLastServerRefresh; //! to avoid calling refresh server when getting UBI IP

	bool _GetProfileFileNames( IFunctionHandler *pH, string &outSystem, string &outGame, const char *insCallerName );

public: 

	int SetThirdPerson(IFunctionHandler * pH);
	int SoundEvent(IFunctionHandler * pH);
	int PlaySubtitle(IFunctionHandler * pH);
};

#endif // !defined(AFX_SCRIPTOBJECTGAME_H__52FF12D6_6378_4A6E_AA1F_A7867997F86A__INCLUDED_)
