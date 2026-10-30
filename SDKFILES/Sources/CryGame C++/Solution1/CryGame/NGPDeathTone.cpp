//////////////////////////////////////////////////////////////////////
// [NGP] Death animations: muscle tone of a corpse's ragdoll. See
// NGPDeathTone.h and Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 64.
//
// Uses only IPhysicalEntity GetParams / SetParams / GetStatus / Action and
// ICryCharModel::GetBoneName / GetBoneByName, which NGPDismember.cpp
// (section 59) already calls on the same ragdolls in game.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <IEntitySystem.h>
#include <ICryAnimation.h>
#include "NGPDeathTone.h"

#define NGP_TONE_MAX_BONES 256		// more than any FC1 skeleton; GetBoneName answers "" past the last bone
#define NGP_TONE_MAX_KS 100000.0f	// a spring past this only makes NaNs in the explicit step (CalcBodyZa)
#define NGP_TONE_MAX_KD 1000.0f
#define NGP_PUSH_MAX 1e5f			// kg m/s; CArticulatedEntity's validator refuses 1e8 with a log line

// The ragdoll (articulated body) of entity nEntityId and its model, or NULL.
static IPhysicalEntity *NGP_ToneRagdoll(ISystem *pSystem, int nEntityId, ICryCharModel **ppModel)
{
	if (!pSystem || !pSystem->GetIEntitySystem())
		return NULL;
	IEntity *pEnt = pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
	if (!pEnt)
		return NULL;
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys || pPhys->GetType() != PE_ARTICULATED)
		return NULL;
	IEntityCharacter *pIChar = pEnt->GetCharInterface();
	ICryCharInstance *pChar = pIChar ? pIChar->GetCharacter(0) : NULL;
	ICryCharModel *pModel = pChar ? pChar->GetModel() : NULL;
	if (!pModel)
		return NULL;
	*ppModel = pModel;
	return pPhys;
}

int NGP_RagdollTone(ISystem *pSystem, int nEntityId, float fKs, float fKd)
{
	ICryCharModel *pModel = NULL;
	IPhysicalEntity *pPhys = NGP_ToneRagdoll(pSystem, nEntityId, &pModel);
	if (!pPhys)
		return -1;
	// NaN fails both tests and becomes 0: a NaN in a pe_params field would
	// read as "unset" (is_unused), and +Inf would poison the joint
	if (!(fKs > 0.0f))
		fKs = 0.0f;
	if (!(fKd > 0.0f))
		fKd = 0.0f;
	if (fKs > NGP_TONE_MAX_KS)
		fKs = NGP_TONE_MAX_KS;
	if (fKd > NGP_TONE_MAX_KD)
		fKd = NGP_TONE_MAX_KD;
	int nSet = 0;
	for (int i = 0; i < NGP_TONE_MAX_BONES; i++)
	{
		const char *pszName = pModel->GetBoneName(i);
		if (!pszName || !pszName[0])
			break;
		// joint body ids are bone indices (CryModelState::BuildPhysicalEntity);
		// a bone without a body (fingers, hands, feet) has no joint
		pe_params_joint cur;
		cur.op[0] = -1;
		cur.op[1] = i;
		if (!pPhys->GetParams(&cur) || cur.op[0] < 0)
			continue;
		pe_params_joint pj;
		pj.op[0] = cur.op[0];
		pj.op[1] = i;
		pj.ks = vectorf(fKs, fKs, fKs);
		// SetParams takes kd as 2 sqrt(ks) times the value on an auto_kd angle
		// (RelinquishCharacterPhysics clears that flag; kept right if not)
		float fKdSet = fKd;
		if ((cur.flags & angle0_auto_kd * 7) && fKs > 0.0f)
			fKdSet = fKd / (2.0f * sqrtf(fKs));
		pj.kd = vectorf(fKdSet, fKdSet, fKdSet);
		pj.bNoUpdate = 1;	// no joint body to sync for springs (SetParams changes no angle here)
		if (pPhys->SetParams(&pj))
			nSet++;
	}
	if (nSet == 0)
		return -1;
	if (fKs > 0.0f)
	{
		pe_action_awake aa;
		aa.bAwake = 1;
		pPhys->Action(&aa);
	}
	return nSet;
}

int NGP_RagdollPush(ISystem *pSystem, int nEntityId, const char *pszBone, const float vImp[3])
{
	if (!pszBone || !pszBone[0] || !vImp)
		return -1;
	ICryCharModel *pModel = NULL;
	IPhysicalEntity *pPhys = NGP_ToneRagdoll(pSystem, nEntityId, &pModel);
	if (!pPhys)
		return -1;
	int nBone = pModel->GetBoneByName(pszBone);
	if (nBone < 0)
		return -1;
	for (int k = 0; k < 3; k++)
		if (!(vImp[k] > -NGP_PUSH_MAX && vImp[k] < NGP_PUSH_MAX))
			return 0;	// NaN or far out of range
	pe_status_pos sp;
	sp.partid = nBone;
	if (!pPhys->GetStatus(&sp))
		return 0;	// no part of its own (it rides on its parent's)
	pe_action_impulse ai;
	ai.partid = nBone;
	ai.impulse = vectorf(vImp[0], vImp[1], vImp[2]);
	// iSource 3, as CryPhysics' own contact impulses: an articulated body with
	// collision response drops a source-0 impulse under 0.04 x its mass (3.2
	// kg m/s for a merc), and a source-1 one does not wake it
	// (CArticulatedEntity::Action)
	ai.iSource = 3;
	return pPhys->Action(&ai) ? 1 : 0;
}
