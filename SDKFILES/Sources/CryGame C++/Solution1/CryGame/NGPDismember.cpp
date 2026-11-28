//////////////////////////////////////////////////////////////////////
// [NGP] Dismemberment: the submeshes of an entity's character and the
// ragdoll of a cut. See NGPDismember.h and
// Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 59.
//
// Retail CryAnimation.dll (dumpbin, 2026-10-18): CryCharInstance vtable
// 0x31563730, slot 100 NewSubmesh(slot, model, visible) (-> SetSubmesh),
// 101 NewSubmesh(model, visible) (-> AddSubmesh, its "Trying to add submesh
// ... incompatible skeletons" log), 102 / 103 RemoveSubmesh(slot) /
// (pointer), 104 NumSubmeshes (size of the array at ModelState+0x1E4), 105
// GetSubmesh(i); CryCharManager vtable 0x315640C4, slot 3 LoadModel
// (0x3153FA04: the ".cga" check, FetchBody); CryModelSubmesh::SetVisible is
// slot 2 (AddSubmesh calls [vtbl+8] with bVisible). The SDK headers give the
// same slots (MSVC lays overloads of one name in reverse declaration order).
// ICryCharModel::GetBoneName / GetBoneByName: by the header (SDK and engine
// sources agree), GetBoneByName proven in game.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stddef.h>
#include <IEntitySystem.h>
#include <ICryAnimation.h>
#include <I3DEngine.h>
#include <CryParticleSpawnInfo.h>
#include "NGPDismember.h"
#include "NGPPreloadPin.h"

#define NGP_DISMEMBER_MAX_SLOT 255	// CryModelState::SetSubmesh refuses nSlot & ~0xFF

// Character 0 of entity nEntityId, or NULL.
static ICryCharInstance *NGP_DismemberChar(ISystem *pSystem, int nEntityId)
{
	if (!pSystem || !pSystem->GetIEntitySystem())
		return NULL;
	IEntity *pEnt = pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
	if (!pEnt)
		return NULL;
	IEntityCharacter *pIChar = pEnt->GetCharInterface();
	if (!pIChar)
		return NULL;
	return pIChar->GetCharacter(0);
}

// The articulated body of a corpse and the index of bone pszBone, or NULL.
// After CEntity::KillCharacter the entity's physics is the character's
// articulated body (RelinquishCharacterPhysics); its joints' body ids and
// its part ids are bone indices (CryModelState::BuildPhysicalEntity).
static IPhysicalEntity *NGP_DismemberRagdoll(ISystem *pSystem, int nEntityId, const char *pszBone, int &nBone)
{
	if (!pszBone || !pszBone[0])
		return NULL;
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar || !pChar->GetModel())
		return NULL;
	nBone = pChar->GetModel()->GetBoneByName(pszBone);
	if (nBone < 0)
		return NULL;
	IEntity *pEnt = pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
	IPhysicalEntity *pPhys = pEnt ? pEnt->GetPhysics() : NULL;
	if (!pPhys || pPhys->GetType() != PE_ARTICULATED)
		return NULL;
	return pPhys;
}

int NGP_DismemberAdd(ISystem *pSystem, int nEntityId, const char *pszFile, bool bVisible)
{
	if (!pszFile || !pszFile[0])
		return -1;
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar)
		return -1;
	ICryCharManager *pManager = pSystem->GetIAnimationSystem();
	if (!pManager)
		return -1;
	// The body is shared by every instance that uses the file; a submesh
	// that is not its model's default state takes a reference on it
	// (CryModelSubmesh constructor) and drops it when removed. A body that
	// no submesh takes stays in the cache with no reference and goes at its
	// cleanup.
	ICryCharModel *pModel = pManager->LoadModel(pszFile);
	if (!pModel)
		return -1;
	// AddSubmesh: NULL for a skeleton of another bone count or a model
	// that is not a character body; else the first free slot from 1 on.
	ICryCharSubmesh *pSubmesh = pChar->NewSubmesh(pModel, bVisible);
	if (!pSubmesh)
		return -1;
	int n = (int)pChar->NumSubmeshes();
	for (int i = 1; i < n && i <= NGP_DISMEMBER_MAX_SLOT; ++i)
		if (pChar->GetSubmesh(i) == pSubmesh)
			return i;
	// past the slots the other calls take (AddSubmesh has no cap): not kept
	pChar->RemoveSubmesh(pSubmesh);
	return -1;
}

// [NGP] section 99: the preloaded parts stay until the level changes.
static NGP_PreloadPins<ICryCharManager, ICryCharModel> s_PreloadPins;

bool NGP_DismemberPreload(ISystem *pSystem, const char *pszFile)
{
	if (!pSystem || !pszFile || !pszFile[0])
		return false;
	ICryCharManager *pManager = pSystem->GetIAnimationSystem();
	if (!pManager)
		return false;
	return s_PreloadPins.Load(pManager, pszFile, ICryCharManager::nHintModelPersistent);
}

bool NGP_DismemberRemove(ISystem *pSystem, int nEntityId, unsigned nSlot)
{
	if (nSlot < 1 || nSlot > NGP_DISMEMBER_MAX_SLOT)
		return false;
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar || nSlot >= (unsigned)pChar->NumSubmeshes())
		return false;
	ICryCharSubmesh *pSubmesh = pChar->GetSubmesh(nSlot);
	if (!pSubmesh)
		return false;
	// The pointer form: RemoveSubmesh(unsigned) skips slot 1 (it removes
	// only nSlot > 1, CryModelState.cpp). The slot stays, empty, for the
	// next AddSubmesh.
	pChar->RemoveSubmesh(pSubmesh);
	return true;
}

bool NGP_DismemberShow(ISystem *pSystem, int nEntityId, unsigned nSlot, bool bVisible)
{
	if (nSlot > NGP_DISMEMBER_MAX_SLOT)
		return false;
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar || nSlot >= (unsigned)pChar->NumSubmeshes())
		return false;
	ICryCharSubmesh *pSubmesh = pChar->GetSubmesh(nSlot);
	if (!pSubmesh)
		return false;
	pSubmesh->SetVisible(bVisible);
	return true;
}

int NGP_DismemberCount(ISystem *pSystem, int nEntityId)
{
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar)
		return -1;
	return (int)pChar->NumSubmeshes();
}

int NGP_DismemberBonePhys(ISystem *pSystem, int nEntityId, const char *pszBone, bool bLock, bool bNoCollide)
{
	int nBone = -1;
	IPhysicalEntity *pPhys = NGP_DismemberRagdoll(pSystem, nEntityId, pszBone, nBone);
	if (!pPhys)
		return -1;
	int nResult = 0;
	if (bLock)
	{
		// The joint keeps its parent: CArticulatedEntity::SetParams moves a
		// joint whose op[0] is not its parent to that parent (a new root for
		// -1) and rebuilds the joint list, so op[0] comes from GetParams.
		// SetParams replaces the flags whole: the old ones are kept.
		pe_params_joint cur;
		cur.op[0] = -1;
		cur.op[1] = nBone;
		if (pPhys->GetParams(&cur))
		{
			pe_params_joint pj;
			pj.op[0] = cur.op[0];
			pj.op[1] = nBone;
			pj.flags = cur.flags | all_angles_locked;
			if (pPhys->SetParams(&pj))
				nResult |= 1;
		}
	}
	if (bNoCollide)
	{
		pe_params_part pp;
		pp.partid = nBone;
		pp.flagsAND = ~(unsigned)geom_collides;	// every collision type, rays included
		pp.flagsColliderAND = 0;
		if (pPhys->SetParams(&pp))
			nResult |= 2;
	}
	return nResult;
}

int NGP_DismemberBoneHit(ISystem *pSystem, int nEntityId, const char *pszBone, bool bOn)
{
	if (!pszBone || !pszBone[0])
		return -1;
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar || !pChar->GetModel())
		return -1;
	int nBone = pChar->GetModel()->GetBoneByName(pszBone);
	if (nBone < 0)
		return -1;
	IEntity *pEnt = pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
	IPhysicalEntity *pPhys = pEnt ? pEnt->GetPhysics() : NULL;
	if (!pPhys || pPhys->GetType() != PE_LIVING)
		return -1;
	// the character's own body (CryModelState::m_pCharPhysics), which
	// CEntity made for the living entity's hits; after death it is the
	// ragdoll and the entity's physics
	IPhysicalEntity *pHits = pChar->GetCharacterPhysics();
	if (!pHits || pHits == pPhys || pHits->GetType() != PE_ARTICULATED)
		return -1;
	pe_params_part pp;
	pp.partid = nBone;
	pp.bRecalcBBox = 0;
	if (bOn)
	{
		// as CryModelState::BuildPhysicalEntity made it
		pp.flagsOR = geom_collides;
		pp.flagsColliderOR = geom_colltype0;
	}
	else
	{
		pp.flagsAND = ~(unsigned)geom_collides;	// every collision type, rays and blasts included
		pp.flagsColliderAND = 0;
	}
	return pHits->SetParams(&pp) ? 1 : 0;
}

bool NGP_DismemberBonePart(ISystem *pSystem, int nEntityId, const char *pszBone, SNGPDismemberBone *pOut)
{
	int nBone = -1;
	IPhysicalEntity *pPhys = NGP_DismemberRagdoll(pSystem, nEntityId, pszBone, nBone);
	if (!pPhys || !pOut)
		return false;
	pe_status_pos sp;
	sp.partid = nBone;
	if (!pPhys->GetStatus(&sp))
		return false;
	pOut->fPos[0] = sp.pos.x;
	pOut->fPos[1] = sp.pos.y;
	pOut->fPos[2] = sp.pos.z;
	pOut->fQ[0] = sp.q.v.x;
	pOut->fQ[1] = sp.q.v.y;
	pOut->fQ[2] = sp.q.v.z;
	pOut->fQ[3] = sp.q.w;
	pOut->nFlags = sp.flagsOR;
	pOut->nJointFlags = -1;
	pOut->nJointParent = -1;
	pe_params_joint pj;
	pj.op[0] = -1;
	pj.op[1] = nBone;
	if (pPhys->GetParams(&pj))
	{
		pOut->nJointFlags = (int)pj.flags;
		pOut->nJointParent = pj.op[0];
	}
	return true;
}

const char *NGP_DismemberHitBone(IEntity *pEnt, int nPartId)
{
	// part 100 is the living entity's cylinder (CLivingEntity), not a bone,
	// even on a skeleton of more than 100 bones
	if (!pEnt || nPartId < 0 || nPartId == 100)
		return NULL;
	IEntityCharacter *pIChar = pEnt->GetCharInterface();
	ICryCharInstance *pChar = pIChar ? pIChar->GetCharacter(0) : NULL;
	ICryCharModel *pModel = pChar ? pChar->GetModel() : NULL;
	if (!pModel)
		return NULL;
	// CryCharBody::GetBoneName answers "" for an id past the bones. Its slot
	// (ICryCharModel: GetAnimationSet, GetBoneName, GetBoneByName, NumBones)
	// is the one before GetBoneByName, which NGP_DismemberRagdoll uses; the
	// SDK header and the engine sources agree. The way back by name makes
	// sure the answer is that bone's.
	const char *pszName = pModel->GetBoneName(nPartId);
	if (!pszName || !pszName[0] || pModel->GetBoneByName(pszName) != nPartId)
		return NULL;
	return pszName;
}

// ICryCharInstance::AddParticleEmitter / RemoveParticleEmitter are vtable
// slots 95 / 96 in the header as compiled (vcall offsets 0x17C / 0x180) and
// in retail CryAnimation.dll (CryCharInstance vtable 0x31563730: the model
// state at [this+224h], its particle manager at +1A8h, ret 8 / ret 4); the
// retail Cry3DEngine calls them through the same offsets (rain particles,
// ProcessEntityParticles 0x300671AA / 0x30067227). The retail emitter copies
// 0x51 dwords of the params (add at 0x31531C1E): the header's ParticleParams
// is that size, position at 0 and direction at 12 as the retail
// spawnFromBone reads them (0x31531566).
typedef char NGP_AssertParticleParams[(sizeof(ParticleParams) == 0x51 * 4 && offsetof(ParticleParams, vDirection) == 12) ? 1 : -1];
typedef char NGP_AssertSpawnInfo[(sizeof(CryParticleSpawnInfo) == 24) ? 1 : -1];

int NGP_DismemberBleed(ISystem *pSystem, int nEntityId, const char *pszBone, const char *pszEffect,
	float fRate, int nCount, const float vPos[3], const float vDir[3])
{
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar || !pChar->GetModel() || !pszBone || !pszEffect || fRate <= 0.0f || nCount < 1)
		return -1;
	int nBone = pChar->GetModel()->GetBoneByName(pszBone);
	I3DEngine *p3DEngine = pSystem->GetI3DEngine();
	IParticleEffect *pEffect = p3DEngine ? p3DEngine->FindParticleEffect(pszEffect) : NULL;
	if (nBone < 0 || !pEffect)
		return -1;
	pEffect->LoadResources(false);	// textures; no-op when loaded
	ParticleParams params = pEffect->GetParticleParams(0);
	params.vDirection = Vec3(vDir[0], vDir[1], vDir[2]);
	params.nCount = nCount;
	// the effect sets these at its own spawns (CParticleEffect::PrepareSpawn):
	// the child process when it has one, no spawner entity
	ParticleParams &child = pEffect->GetParticleParams(1);
	params.pChild = child.nCount > 0 ? &child : NULL;
	params.pEntity = NULL;
	CryParticleSpawnInfo spawn;
	spawn.fSpawnRate = fRate;
	spawn.nFlags = CryParticleSpawnInfo::FLAGS_SPAWN_FROM_BONE;
	spawn.nBone = (unsigned)nBone;
	spawn.vBonePos = Vec3(vPos[0], vPos[1], vPos[2]);
	return pChar->AddParticleEmitter(params, spawn);
}

bool NGP_DismemberBleedStop(ISystem *pSystem, int nEntityId, int nHandle)
{
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar)
		return false;
	bool bStopped = pChar->RemoveParticleEmitter(nHandle);
	// CryCharParticleManager::remove(-1) clears them all and answers whether
	// there were none
	return nHandle == -1 ? true : bStopped;
}

int NGP_DismemberEntityBleed(ISystem *pSystem, int nEntityId, int nSlot, const char *pszEffect,
	float fRate, int nCount, const float vPos[3], const float vDir[3])
{
	IEntity *pEnt = pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
	I3DEngine *p3DEngine = pSystem->GetI3DEngine();
	IParticleEffect *pEffect = (p3DEngine && pszEffect) ? p3DEngine->FindParticleEffect(pszEffect) : NULL;
	if (!pEnt || !pEffect || fRate <= 0.0f || nCount < 1 || nSlot < 0 || nSlot > 16)
		return -1;
	pEffect->LoadResources(false);	// textures; no-op when loaded
	ParticleParams params = pEffect->GetParticleParams(0);
	params.vDirection = Vec3(vDir[0], vDir[1], vDir[2]);
	params.nCount = nCount;
	ParticleParams &child = pEffect->GetParticleParams(1);
	params.pChild = child.nCount > 0 ? &child : NULL;
	params.pEntity = NULL;
	// CEntity::CreateEntityParticleEmitter: vtable offset 0x2F4 in the header
	// as compiled and in retail CrySystem's CreateParticleEmitterEffect
	// binding (call [eax+2F4h] at 0x365441E0); the emitter spawns every
	// period at the offset and direction turned with the entity
	return pEnt->CreateEntityParticleEmitter(nSlot, params, 1.0f / fRate, Vec3(vPos[0], vPos[1], vPos[2]),
		Vec3(vDir[0], vDir[1], vDir[2]), NULL, 1.0f);
}

int NGP_DismemberVisible(ISystem *pSystem, int nEntityId, unsigned nSlot)
{
	if (nSlot > NGP_DISMEMBER_MAX_SLOT)
		return -1;
	ICryCharInstance *pChar = NGP_DismemberChar(pSystem, nEntityId);
	if (!pChar || nSlot >= (unsigned)pChar->NumSubmeshes())
		return -1;
	ICryCharSubmesh *pSubmesh = pChar->GetSubmesh(nSlot);
	if (!pSubmesh)
		return -1;
	return pSubmesh->IsVisible() ? 1 : 0;
}
