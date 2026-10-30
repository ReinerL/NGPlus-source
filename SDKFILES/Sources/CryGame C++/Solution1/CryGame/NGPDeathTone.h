//////////////////////////////////////////////////////////////////////
// [NGP] Death animations: muscle tone of a corpse's ragdoll.
//
// CEntity::KillCharacter turns a dead character's skeleton into an
// articulated body (CryModelState::RelinquishCharacterPhysics) whose joints
// have no springs (ks 0, kd 0.2): the body folds at once. CryPhysics joints
// keep angular springs (pe_params_joint ks / kd, torque -(ks q + kd dq),
// CArticulatedEntity) whose rest angles are the joint's angles when it was
// made, the death pose. Giving them stiffness for a moment keeps the body
// in one piece (a stiff fall) or eases the switch from a death clip to the
// ragdoll; Lua fades it to zero (Scripts/NGPlus/DeathAnims.lua).
// See Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 64 and
// specs/DEATH_ANIMS_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_DEATH_TONE_H
#define NGP_DEATH_TONE_H

struct ISystem;

// Sets the angular spring of every joint of entity nEntityId's ragdoll but
// the root: stiffness fKs and damping fKd on all three angles (ks 0, kd 0.2
// is the ragdoll as KillCharacter makes it; NaN and negatives count as 0,
// ks is capped at 1e5, kd at 1e3). The joint keeps its parent (op[0] read
// with GetParams: SetParams moves a joint whose op[0] is not its parent)
// and its flags and angles. Wakes the body when ks > 0. Returns the number
// of joints set, or -1 when the entity's physics is not an articulated body
// (a living character, no entity), it has no character or no joint took
// the springs.
int NGP_RagdollTone(ISystem *pSystem, int nEntityId, float fKs, float fKd);

// Pushes the part of bone pszBone of entity nEntityId's ragdoll by impulse
// vImp (kg m/s, world axes) at the part's centre of mass (pe_action_impulse
// by part id; part ids are bone indices). StartDie's push goes to the part
// of the killing hit's ipart, which Ballistics V2 sets to 0 for characters:
// this one names the bone. Sent as iSource 3 (as CryPhysics' contact
// impulses): a source-0 impulse under 0.04 x the body's mass is dropped.
// Returns 1, 0 when the bone has no part (hands, fingers) or the impulse is
// NaN or past 1e5, -1 when the entity's physics is not an articulated body
// or the bone does not exist.
int NGP_RagdollPush(ISystem *pSystem, int nEntityId, const char *pszBone, const float vImp[3]);

#endif // NGP_DEATH_TONE_H
