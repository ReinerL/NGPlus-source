//////////////////////////////////////////////////////////////////////
// [NGP] Dismemberment: the submeshes of an entity's character and the
// ragdoll of a cut.
//
// A character instance renders one or more submeshes that share its
// skeleton (CryAnimation CryModelState::m_arrSubmeshes); slot 0 is the
// model the entity loaded. NGPlus hides slot 0 of a corpse and shows the
// body as segment models of the same skeleton (generated from the vanilla
// model by tools/make_gore_parts.py), so any segment can go and a cap
// can close the cut. Calls only ICryCharInstance::NewSubmesh / GetSubmesh /
// RemoveSubmesh / NumSubmeshes, ICryCharSubmesh::SetVisible / IsVisible and
// ICryCharManager::LoadModel, whose vtable slots were checked against the
// retail CryAnimation.dll, and AddParticleEmitter / RemoveParticleEmitter
// (the same check, NGPDismember.cpp). See
// Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 59 and
// specs/DISMEMBER_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_DISMEMBER_H
#define NGP_DISMEMBER_H

struct ISystem;

// Loads pszFile and adds it as a submesh of character 0 of entity
// nEntityId, visible or hidden, in the first free slot from 1 on
// (ICryCharInstance::NewSubmesh(model, visible) = CryModelState::AddSubmesh,
// which refuses a skeleton of another bone count; the slot form does not
// check). Returns the slot, or -1 when the entity has no character, the
// file does not load or its skeleton differs.
//
// Every submesh renders with the LOD level of slot 0's model: a file needs
// at least as many LODs (<name>_lod1.cgf, _lod2.cgf) as the entity's model,
// or a distant corpse reads a NULL leaf buffer. The file's path must sort
// before the entity's model's (CryCharManager::CleanupBodyCache walks the
// body cache from the back and spins on a body a living instance's submesh
// still holds): make_gore_parts.py writes under objects/characters/_ngp_gore.
int NGP_DismemberAdd(ISystem *pSystem, int nEntityId, const char *pszFile, bool bVisible);

// Loads pszFile into the animation system's body cache without taking a
// reference (ICryCharManager::LoadModel): the next NGP_DismemberAdd of it
// finds it there instead of reading it in the middle of a fight. A body
// nobody holds stays cached until CryCharManager::CleanupBodyCache (a level
// change), which frees it without waiting on it. False when it does not load.
bool NGP_DismemberPreload(ISystem *pSystem, const char *pszFile);

// Removes the submesh of slot nSlot (1 .. 255). False when there is none.
bool NGP_DismemberRemove(ISystem *pSystem, int nEntityId, unsigned nSlot);

// Shows or hides the submesh of slot nSlot (0 allowed). False when the slot
// is empty. A hidden submesh still casts its stencil shadow
// (CryModelSubmesh::RenderShadowVolumes does not check it).
bool NGP_DismemberShow(ISystem *pSystem, int nEntityId, unsigned nSlot, bool bVisible);

// The number of submesh slots of the entity's character 0 (empty ones
// included), or -1 when it has no character.
int NGP_DismemberCount(ISystem *pSystem, int nEntityId);

// 1 when slot nSlot holds a visible submesh, 0 a hidden one, -1 empty or
// no character.
int NGP_DismemberVisible(ISystem *pSystem, int nEntityId, unsigned nSlot);

// The ragdoll of a corpse after a cut at bone pszBone: with bLock the joint
// of that bone's body is locked at its angles of the moment (the stump's rim
// vertices are skinned partly to it; a locked joint keeps them from
// stretching as the invisible limb swings), with bNoCollide the bone's part
// stops colliding and stops taking rays (bullets go through the empty
// space). Bit 1 of the result: joint locked; bit 2: part changed; 0 when
// the bone has no body / part (hands and feet ride on their parent's);
// -1 when the entity's physics is not an articulated body (not a corpse)
// or the bone does not exist.
int NGP_DismemberBonePhys(ISystem *pSystem, int nEntityId, const char *pszBone, bool bLock, bool bNoCollide);

// The hitbox of bone pszBone of a living character: a living AI's bones
// take bullets on the character's own articulated body, which follows the
// animation (CEntity creates it with ICryCharInstance::CreateCharacterPhysics
// hosted on the living entity, its parts are bone indices; the living
// entity's cylinder takes no rays), not on the entity's physics. With bOn
// false the part stops colliding and taking rays and blasts (a limb cut off
// a living mutant: bullets pass where it was); with bOn true it collides and
// takes them again (a revive). Calls ICryCharInstance::GetCharacterPhysics(),
// retail slot 66 (CryCharInstance vtable 0x31563730: [ModelState+0xD0]).
// 1: done; 0: the bone has no part (hands and feet ride on their parent's);
// -1: the entity's physics is not a living one (a corpse: see
// NGP_DismemberBonePhys), it has no hit body, or the bone does not exist.
int NGP_DismemberBoneHit(ISystem *pSystem, int nEntityId, const char *pszBone, bool bOn);

// The ragdoll part and joint of bone pszBone of a corpse.
struct SNGPDismemberBone
{
	float fPos[3];		// world position of the part (its bone's origin, as the physics has it)
	float fQ[4];		// world orientation of the part, x y z w (its bone's frame: a severed piece takes it)
	unsigned nFlags;	// the part's geometry flags
	int nJointFlags;	// the joint's flags, -1 when the bone has no joint
	int nJointParent;	// the body id (bone index) of the joint's parent, -1 for the root / none
};

// False when the entity's physics is not an articulated body or has no part
// for that bone. A ragdoll's bones read through the entity's position sit
// off the corpse; the physics has them right.
bool NGP_DismemberBonePart(ISystem *pSystem, int nEntityId, const char *pszBone, SNGPDismemberBone *pOut);

struct IEntity;

// The name of the bone whose physics part nPartId a ray hit on entity pEnt's
// character 0, or NULL: no character, a part that is not a bone (the living
// entity's cylinder is part 100: a melee beam, which takes every colliding
// part, usually hits it first on a living character) or a name that does not
// lead back to that bone. Living hitboxes and ragdoll parts both take their bone's index as
// part id (CryModelState::BuildPhysicalEntity). The string belongs to the
// model: copy it before the character can go.
const char *NGP_DismemberHitBone(IEntity *pEnt, int nPartId);

// Blood from a stump: the particle manager of character 0 of entity
// nEntityId spawns particle effect pszEffect's first process fRate times a
// second, nCount particles each time, at vPos along vDir, both in the frame
// of bone pszBone (metres; a direction), for as long as the character
// renders (CryModelSubmesh::Deform spawns them) and until
// NGP_DismemberBleedStop (ICryCharInstance::AddParticleEmitter, whose slot
// the retail DLL has where the header puts it). Returns the emitter's
// handle (0 ..), or -1: no character, bone or effect.
int NGP_DismemberBleed(ISystem *pSystem, int nEntityId, const char *pszBone, const char *pszEffect,
	float fRate, int nCount, const float vPos[3], const float vDir[3]);

// Stops emitter nHandle of character 0 of entity nEntityId (-1: all of
// them). False when there was no such emitter (never for -1).
bool NGP_DismemberBleedStop(ISystem *pSystem, int nEntityId, int nHandle);

// Entity nEntityId (a severed piece, a static model) spawns particle effect
// pszEffect's first process fRate times a second, nCount particles each
// time, at vPos along vDir in the entity's frame (metres; a direction), the
// same params as NGP_DismemberBleed, from its particle emitter slot nSlot
// (IEntity::CreateEntityParticleEmitter: the emitter turns with the entity),
// until IEntity::DeleteParticleEmitter (Lua Entity:DeleteParticleEmitter).
// Returns the slot, or -1: no entity or effect.
int NGP_DismemberEntityBleed(ISystem *pSystem, int nEntityId, int nSlot, const char *pszEffect,
	float fRate, int nCount, const float vPos[3], const float vDir[3]);

#endif // NGP_DISMEMBER_H
