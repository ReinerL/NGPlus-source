//////////////////////////////////////////////////////////////////////
// [NGP] Character decals that survive dismemberment (CRYGAME_DLL_SPEC.md
// section 100, DISMEMBER_SPEC.md "Holes and blast marks across a cut").
//
// CryAnimation keeps a character's decals per submesh (CryModelSubmesh's
// CryCharDecalManager) and builds them only while the submesh is drawn at
// LOD 0. A cut corpse hides slot 0 and shows segment submeshes added at the
// first cut, so the holes laid before it went with slot 0. NGPlus lays the
// character decals itself: every decal a script puts on a character
// (Particle:CreateDecal through NGP_CharDecals_CreateDecal) comes here, is
// sized and turned at random as CryCharInstance::CreateDecal does, added to
// every visible submesh (ICryCharSubmesh::AddDecal) and recorded in the
// frame of the nearest bone; the records are laid again, exactly, on the
// segments of a corpse cut for the first time and on its severed pieces,
// which are characters of the same skeleton.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_CHAR_DECALS_H
#define NGP_CHAR_DECALS_H

struct ISystem;

// A decal as Particle:CreateDecal takes it, world space.
struct SNGPCharDecal
{
	float fPos[3];
	float fDir[3];		// the hit's direction (vHitDirection)
	float fSize;		// as asked (before the random size)
	int nTid;			// texture id
};

// Lays decal d on character 0 of entity nEntityId as the engine would
// (C3DEngine::CreateDecal -> CryCharInstance::CreateDecal: e_decals,
// ca_EnableDecals, size x ca_DecalSizeMultiplier x 0.4 .. 0.65, a random
// angle), on every visible submesh, and records it. 1 laid, 0 refused by
// the cvars, -1 the entity has no character (the caller lays it the
// engine's way).
int NGP_CharDecalLay(ISystem *pSystem, int nEntityId, const SNGPCharDecal &d);

// Lays every record of nEntityId again on its visible submeshes other than
// slot 0 (the segments shown at a first cut). The number laid.
int NGP_CharDecalReplay(ISystem *pSystem, int nEntityId);

// Lays the records of nFromId whose bone is named in pszBones (names
// separated by ';') on the visible submeshes of nToId, a character of the
// same skeleton, each in that character's frame of its bone; records them
// for nToId too. The number laid.
int NGP_CharDecalCopy(ISystem *pSystem, int nFromId, int nToId, const char *pszBones);

// Forgets the records of nEntityId (a revive); with bClear also clears
// the decals of every submesh (ICryCharSubmesh::ClearDecals).
void NGP_CharDecalForget(ISystem *pSystem, int nEntityId, bool bClear);

// Forgets the records of every entity: the Sandbox editor's switch into or
// out of game mode (CXGame::ResetState, section 101), where the level's
// AIs keep their ids and characters and the editor already cleared every
// character's decals (I3DEngine::ResetParticlesAndDecals).
void NGP_CharDecalForgetAll();

// The number of records of nEntityId (-1 none kept for it).
int NGP_CharDecalCount(ISystem *pSystem, int nEntityId);

// The frame of bone pszBone of character 0 of nEntityId in the model's
// space: position (m) and rotation (x, y, z, w). False when there is none.
bool NGP_CharBoneFrame(ISystem *pSystem, int nEntityId, const char *pszBone, float fPos[3], float fQ[4]);

// Places entity nEntityId (a severed piece drawn as a character) so that
// bone pszBone of its character lies at world pose (fPos, fQ), and puts its
// object slot nSlot (the piece's static model, its physics box, which is
// in that bone's frame) on that bone. Through the physics when the entity
// has any. With nSlot >= 0 (the first placement) the character stops being
// updated (CS_FLAG_UPDATE off): it keeps its bind pose, and the entity's
// update would sync its bones with a rigid body that has no part per bone.
// False when the bone is not found.
bool NGP_CharPlaceByBone(ISystem *pSystem, int nEntityId, const char *pszBone, int nSlot,
	const float fPos[3], const float fQ[4]);

// A burst of decals that must show at once and on one side (the blood of
// a man blown up in a mutant's hand; CRYGAME_DLL_SPEC section 113): for
// fSeconds of real time from now (at most 10) the decals CryAnimation
// builds grow at fSpeed m/s (NGP_SetCharDecalGrowSpeed) and lie only on
// the faces turned to them (ca_PerforatingDecals 0). CryAnimation builds a
// decal when its body is next skinned at LOD 0, some frames after it was
// asked, so the values stay for the time, not for the call. A burst inside
// a burst moves its end. True when the growth was set (the retail code
// found); the faces are set either way.
bool NGP_CharDecalBurst(ISystem *pSystem, float fSeconds, float fSpeed);

// Every frame (CXGame::Update): ends a burst whose time is over, the
// engine's growth and the player's ca_PerforatingDecals back (unless it was
// given another value meanwhile).
void NGP_CharDecalUpdate(ISystem *pSystem);

#endif // NGP_CHAR_DECALS_H
