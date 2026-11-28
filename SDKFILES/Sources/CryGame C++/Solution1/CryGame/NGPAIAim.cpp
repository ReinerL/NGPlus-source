//////////////////////////////////////////////////////////////////////
// [NGP] The AI aim model. See NGPAIAim.h, NGPAIAimRules.h and
// CRYGAME_DLL_SPEC.md "The AI aim model".
//
// CryAISystem (retail only; the leaked 1.34 source is the model) aims at
// the player's eyes less a fifth of his eye height, and adds a cube of
// +-inaccuracy m on each axis every frame; at an inaccuracy above 0.5 it
// aims some frames at the obstacle in front of him or the ground 4 m before
// his feet instead (CPuppet::FireCommand). For a shot at the visible local
// player this module throws that direction away and builds its own from the
// same point and the AI's own inaccuracy (AgentParameters::m_fAccuracy,
// already 1 - accuracy x game_Accuracy).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <IEntitySystem.h>
#include <IScriptSystem.h>
#include <IAgent.h>
#include <IAISystem.h>
#include <physinterface.h>
#include "Game.h"
#include "XPlayer.h"
#include "XVehicle.h"
#include "NGPAISight.h"
#include "NGPAIAim.h"

static NGPAimParams s_NGPAim;
static bool s_bNGPAimInit = false;

const NGPAimParams &NGP_AIAimParams()
{
	if (!s_bNGPAimInit)
	{
		NGP_AimDefaults(s_NGPAim);
		s_bNGPAimInit = true;
	}
	return s_NGPAim;
}

static void NGP_AimGetF(IScriptObject *pTable, const char *szKey, float &fOut)
{
	float f;
	if (pTable->GetValue(szKey, f))
		fOut = f;
}

void NGP_AIAimParamsFromTable(IScriptObject *pTable)
{
	NGP_AIAimParams();
	if (!pTable)
		return;
	NGPAimParams &p = s_NGPAim;
	int nOn;
	if (pTable->GetValue("on", nOn))
		p.nOn = nOn ? 1 : 0;
	NGP_AimGetF(pTable, "base", p.fBase);
	NGP_AimGetF(pTable, "walk_dist", p.fWalkDist);
	NGP_AimGetF(pTable, "walk_time", p.fWalkTime);
	NGP_AimGetF(pTable, "walk_down", p.fWalkDown);
	NGP_AimGetF(pTable, "gap", p.fGap);
	NGP_AimGetF(pTable, "react", p.fReact);
	NGP_AimGetF(pTable, "lead_max", p.fLeadMax);
	NGP_AimGetF(pTable, "lead_time", p.fLeadTime);
	NGP_AimGetF(pTable, "move_mul", p.fMoveMul);
	NGP_AimGetF(pTable, "run_mul", p.fRunMul);
	NGP_AimGetF(pTable, "supp_near", p.fSuppNear);
	NGP_AimGetF(pTable, "supp_hit", p.fSuppHit);
	NGP_AimGetF(pTable, "supp_decay", p.fSuppDecay);
	NGP_AimGetF(pTable, "supp_mul", p.fSuppMul);
	NGP_AimGetF(pTable, "still_gain", p.fStillGain);
	NGP_AimGetF(pTable, "still_time", p.fStillTime);
	NGP_AimGetF(pTable, "still_speed", p.fStillSpeed);
	NGP_AimGetF(pTable, "foliage_mul", p.fFoliageMul);
	NGP_AimGetF(pTable, "foliage_every", p.fFoliageEvery);
	NGP_AimGetF(pTable, "memory_radius", p.fMemoryRadius);
}

static float NGP_AimRand()
{
	return (float)rand() / (float)RAND_MAX;
}

// The player's velocity: his vehicle's while he sits in one, else his
// living body's.
static Vec3 NGP_AimTargetVelocity(IEntity *pMe)
{
	Vec3 v(0, 0, 0);
	CPlayer *pPlayer = NULL;
	if (pMe->GetContainer())
		pMe->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer);
	if (pPlayer && pPlayer->GetVehicle() && pPlayer->GetVehicle()->GetEntity())
	{
		IPhysicalEntity *pVeh = pPlayer->GetVehicle()->GetEntity()->GetPhysics();
		pe_status_dynamics sd;
		if (pVeh && pVeh->GetStatus(&sd))
			v.Set(sd.v.x, sd.v.y, sd.v.z);
		return v;
	}
	IPhysicalEntity *pPhys = pMe->GetPhysics();
	if (pPhys && pPhys->GetType() == PE_LIVING)
	{
		pe_status_living sl;
		if (pPhys->GetStatus(&sl))
			v.Set(sl.vel.x, sl.vel.y, sl.vel.z);
	}
	return v;
}

// What carries the player, for the foliage ray to skip: the vehicle he sits
// in (its body would block the ray and read as foliage), else his own body.
static IPhysicalEntity *NGP_AimTargetPhysics(IEntity *pMe)
{
	CPlayer *pPlayer = NULL;
	if (pMe->GetContainer())
		pMe->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer);
	if (pPlayer && pPlayer->GetVehicle() && pPlayer->GetVehicle()->GetEntity())
		return pPlayer->GetVehicle()->GetEntity()->GetPhysics();
	return pMe->GetPhysics();
}

// The plane across the line from vFrom to vAim: vRight, vUp (unit).
static void NGP_AimBasis(const Vec3 &vFrom, const Vec3 &vAim, Vec3 &vRight, Vec3 &vUp)
{
	Vec3 vL = vAim - vFrom;
	vL.Normalize();
	vRight = vL.Cross(Vec3(0, 0, 1));
	if (vRight.Length() < 0.01f)
		vRight.Set(1, 0, 0);
	else
		vRight.Normalize();
	vUp = vRight.Cross(vL);
	vUp.Normalize();
}

void NGP_AIAimFire(CXGame *pGame, CPlayer *pShooter, IEntity *pEntity, SOBJECTSTATE *state, Vec3 &vFireDir)
{
	NGPAimState &s = pShooter->m_NGPAim;
	const NGPAimParams &p = NGP_AIAimParams();
	s.fSpreadMul = 1.0f;
	if (!p.nOn || !pGame || !pEntity || !state)
		return;
	IAIObject *pAI = pEntity->GetAI();
	IPipeUser *pPipeUser = NULL;
	if (!pAI || !pAI->CanBeConvertedTo(AIOBJECT_PIPEUSER, (void **)&pPipeUser) || !pPipeUser)
		return;
	float dt = pGame->GetSystem()->GetITimer()->GetFrameTime();
	IEntity *pMe = pGame->GetMyPlayer();
	IAIObject *pTarget = pPipeUser->GetAttentionTarget();

	// the visible local player, alive
	int bSeen = 0;
	if (pMe && pTarget && pTarget->GetType() == AIOBJECT_PLAYER && (IEntity *)pTarget->GetAssociation() == pMe)
	{
		CPlayer *pMePlayer = NULL;
		if (pMe->GetContainer())
			pMe->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pMePlayer);
		bSeen = (pMePlayer && pMePlayer->IsAlive()) ? 1 : 0;
	}

	NGP_AimHealth(s, p, (float)pShooter->m_stats.health);
	Vec3 vVel(0, 0, 0);
	if (bSeen)
		vVel = NGP_AimTargetVelocity(pMe);
	int bFiring = (state->fire && pShooter->m_nNGPSniper != 1) ? 1 : 0;
	NGP_AimClock(s, p, dt, bSeen, bFiring, vVel.Length(), NGP_AimRand(), NGP_AimRand());
	int bMoving = pShooter->m_stats.moving ? 1 : 0;
	int bRunning = pShooter->m_stats.running ? 1 : 0;
	Vec3 vFrom = pAI->GetPos();

	if (bSeen)
	{
		// CryAISystem's aim point: his eyes less a fifth of his eye height
		Vec3 vAim = pTarget->GetPos();
		vAim.z -= (vAim.z - pMe->GetPos().z) * 0.2f;
		s.fLift = vAim.z - pMe->GetPos().z;	// memory fire aims this high over the ground point
		if ((vAim - vFrom).Length() < 0.5f)
			return;
		Vec3 vRight, vUp;
		NGP_AimBasis(vFrom, vAim, vRight, vUp);
		// foliage between: CryAISystem sees the player through soft cover
		// (and aims worse); its own sight ray stops there
		if (NGP_AimFoliageDue(s, p, dt))
			s.nFoliage = NGP_AISeesPoint(pGame->GetLevelName(), pGame->GetSystem()->GetIPhysicalWorld(),
				vFrom, vAim, pEntity->GetPhysics(), NGP_AimTargetPhysics(pMe)) ? 0 : 1;
		float fInacc = 0.0f;
		IPuppet *pPuppet = NULL;
		if (pAI->CanBeConvertedTo(AIOBJECT_PUPPET, (void **)&pPuppet) && pPuppet)
			fInacc = pPuppet->GetPuppetParameters().m_fAccuracy;
		NGP_AimOffset(s, p, fInacc, bMoving, bRunning, vVel.Dot(vRight), vVel.Dot(vUp),
			pShooter->m_nNGPSniper != 0 ? 1 : 0, NGP_AimRand(), NGP_AimRand());
		vFireDir = vAim + vRight * s.fOffX + vUp * s.fOffY - vFrom;
		return;
	}

	// a shot at a memory dummy (CPuppet's memory of him, at his feet) or the
	// group's beacon (dropped onto the ground: suppressing fire, firecmd 2) after
	// it had seen the player: the point lifted to his chest at that sighting and
	// memory_radius m round it (0: CryAISystem's direction stays)
	int nType = pTarget ? pTarget->GetType() : -1;
	if (pMe && pTarget && (nType == AIOBJECT_DUMMY || nType == AIOBJECT_WAYPOINT) && s.nAcquired
		&& p.fMemoryRadius > 0.0f && state->fire)
	{
		Vec3 vAim = pTarget->GetPos();
		vAim.z += s.fLift;
		if ((vAim - vFrom).Length() < 0.5f)
			return;
		Vec3 vRight, vUp;
		NGP_AimBasis(vFrom, vAim, vRight, vUp);
		NGP_AimMemory(s, p, bMoving, bRunning, NGP_AimRand(), NGP_AimRand());
		vFireDir = vAim + vRight * s.fOffX + vUp * s.fOffY - vFrom;
	}
}

void NGP_AIAimSignal(CXGame *pGame, CPlayer *pShooter, const char *szText, IEntity *pSender)
{
	const NGPAimParams &p = NGP_AIAimParams();
	if (!p.nOn || !pGame || !pShooter || !szText || !pSender)
		return;
	if (strcmp(szText, "OnBulletRain") != 0)
		return;
	if (pSender != pGame->GetMyPlayer())
		return;
	NGP_AimSuppress(pShooter->m_NGPAim, p.fSuppNear);
}
