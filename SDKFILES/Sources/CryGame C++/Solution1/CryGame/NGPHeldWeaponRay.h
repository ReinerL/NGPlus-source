//////////////////////////////////////////////////////////////////////
// [NGP] A shot at the gun in a character's hands (Game:NGPRayHeldWeapon):
// the player's bullets may hit an enemy's gun and knock it out of his
// hands. See Mods/FarCryNGPlus/specs/WEAPON_KNOCKOUT_SPEC.md and
// CRYGAME_DLL_SPEC.md section 116.
//
// The gun a character holds is its weapon class's third-person model (an
// IStatObj, CWeaponClass::GetObject) bound to a bone (GetBindBone, usually
// "weapon_bone") for drawing only: CPlayer::SetWeaponPositionState attaches
// it with ICryCharInstance::AttachObjectToBone and nothing makes it
// physical, so no ray of the physical world ever meets it.
//////////////////////////////////////////////////////////////////////
#ifndef NGP_HELD_WEAPON_RAY_H
#define NGP_HELD_WEAPON_RAY_H

struct IEntitySystem;
class IPhysicalWorld;

struct SNGPHeldWeaponHit
{
	int nEntityId;		// the character holding the gun
	Vec3 vPos;		// where the segment meets the gun, in the world
	Vec3 vNormal;		// the gun's surface there, facing the shot
	float fDist;		// metres from the segment's start
	int nMesh;		// 1: a triangle of the model; 0: its box (no mesh to read)
};

// The nearest gun held in a living character's hands that the segment
// from `from` along `step` meets (the gun's model at its bone as it is
// drawn; the box grown by fPad first, then the model's triangles, the box
// when they cannot be read). Characters in a vehicle, with a holstered or
// hidden gun or none, and nSkipId are left out. 1 and out filled, else 0.
int NGP_RayHeldWeapon(IEntitySystem *pEntSys, IPhysicalWorld *pWorld, const Vec3 &from, const Vec3 &step,
	int nSkipId, float fPad, int bMesh, SNGPHeldWeaponHit &out);

#endif
