//////////////////////////////////////////////////////////////////////
// [NGP] A held AI. See NGPHold.h and
// Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 90.
//
// Calls only what CryGame already calls on characters and living
// entities: ICryCharInstance::GetBoneByName, ICryBone::GetBonePosition
// (Game:NGPGetBoneTransform), IEntity::SetPos / SetAngles,
// pe_action_move (CXPuppetProxy), pe_params_part (NGPDismember.cpp) and
// CPlayer::SelectWeapon (cnt:UseLadder).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <string.h>
#include <IEntitySystem.h>
#include <ICryAnimation.h>
#include "Game.h"
#include "XPlayer.h"
#include "WeaponClass.h"
#include "NGPHold.h"

// The entities held now (0 = a free slot). A slot whose entity is gone or
// no longer held is freed by NGP_HoldApplyAll.
static EntityId g_nNGPHeld[NGP_HOLD_MAX] = { 0 };

static CPlayer *NGP_HoldPlayer(CXGame *pGame, EntityId nId)
{
	IEntity *pEnt = pGame->GetSystem()->GetIEntitySystem()->GetEntity(nId);
	if (!pEnt || !pEnt->GetContainer())
		return NULL;
	CPlayer *pPlayer = NULL;
	if (!pEnt->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer))
		return NULL;
	return pPlayer;
}

static ICryBone *NGP_HoldBone(IEntity *pEnt, const char *szBone)
{
	if (!pEnt || !szBone || !szBone[0] || !pEnt->GetCharInterface())
		return NULL;
	ICryCharInstance *pChar = pEnt->GetCharInterface()->GetCharacter(0);
	return pChar ? pChar->GetBoneByName(szBone) : NULL;
}

// The angles a character is drawn with (CPlayer::OnDraw): a living player's
// or AI's m_vCharacterAngles (no aim pitch, the legs' yaw when it idles), a
// dead one's entity yaw; any other entity its own angles.
static Vec3 NGP_HoldDrawAngles(CXGame *pGame, IEntity *pEnt)
{
	CPlayer *pPlayer = NGP_HoldPlayer(pGame, pEnt->GetId());
	if (!pPlayer)
		return pEnt->GetAngles();
	if (pPlayer->IsAlive())
		return pPlayer->m_vCharacterAngles;
	return Vec3(0, 0, pEnt->GetAngles().z);
}

// R v with R built from game angles in degrees (as Game:NGPGetBoneTransform).
static Vec3 NGP_HoldRotate(const Vec3 &vAngles, const Vec3 &v)
{
	Matrix33 r;
	r.SetRotationXYZ(Deg2Rad(vAngles));
	return Vec3(r(0,0)*v.x + r(0,1)*v.y + r(0,2)*v.z,
		r(1,0)*v.x + r(1,1)*v.y + r(1,2)*v.z,
		r(2,0)*v.x + r(2,1)*v.y + r(2,2)*v.z);
}

static float NGP_HoldNow(CXGame *pGame)
{
	return pGame->GetSystem()->GetITimer()->GetCurrTime();
}

static void NGP_HoldStop(IPhysicalEntity *pPhys)
{
	if (!pPhys || pPhys->GetType() != PE_LIVING)
		return;
	// an instant velocity change; it takes while the entity is grounded or has
	// full air control (the held puppet's inertia override gives it that from
	// the next physics update); the move of NGP_HoldPlace's SetPos clears the
	// velocity too (CLivingEntity::SetParams of a position)
	pe_action_move mv;
	mv.dir.Set(0, 0, 0);
	mv.iJump = 1;
	pPhys->Action(&mv);
}

static void NGP_HoldCopyName(char *szDst, const char *szSrc)
{
	strncpy(szDst, szSrc, NGP_HOLD_BONE_LEN - 1);
	szDst[NGP_HOLD_BONE_LEN - 1] = 0;
}

static bool NGP_HoldList(EntityId nId)
{
	int nFree = -1;
	for (int i = 0; i < NGP_HOLD_MAX; i++)
	{
		if (g_nNGPHeld[i] == nId)
			return true;
		if (g_nNGPHeld[i] == 0 && nFree < 0)
			nFree = i;
	}
	if (nFree < 0)
		return false;
	g_nNGPHeld[nFree] = nId;
	return true;
}

bool NGP_HoldStart(CXGame *pGame, CPlayer *pHeld, int nHolderId, const char *szHolderBone,
	const char *szOwnBone, const Vec3 &vOffset, float fYaw, float fBlend, bool bHolster)
{
	if (!pGame || !pHeld || !szHolderBone || !szOwnBone)
		return false;
	IEntity *pEnt = pHeld->GetEntity();
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys || pPhys->GetType() != PE_LIVING)
		return false;
	IEntity *pHolder = pGame->GetSystem()->GetIEntitySystem()->GetEntity((EntityId)nHolderId);
	if (!pHolder || pHolder == pEnt || !NGP_HoldBone(pHolder, szHolderBone) || !NGP_HoldBone(pEnt, szOwnBone))
		return false;
	// what another mover owns: a ladder (the ladder control), a vehicle seat,
	// a mounted gun, a binding (CEntity::CalculateInWorld places it)
	if (pHeld->m_stats.onLadder || pHeld->m_bNGPLadderMove || pHeld->GetVehicle() || pHeld->m_pMountedWeapon
		|| pEnt->IsBound())
		return false;
	if (strlen(szHolderBone) >= NGP_HOLD_BONE_LEN || strlen(szOwnBone) >= NGP_HOLD_BONE_LEN)
		return false;
	// NaN fails every comparison
	if (!(vOffset.x > -10.0f && vOffset.x < 10.0f && vOffset.y > -10.0f && vOffset.y < 10.0f
		&& vOffset.z > -10.0f && vOffset.z < 10.0f && fYaw > -720.0f && fYaw < 720.0f))
		return false;
	if (!(fBlend >= 0.0f && fBlend < 5.0f))
		fBlend = 0.0f;
	bool bNew = !pHeld->m_bNGPHeld || pHeld->m_nNGPHolder != (EntityId)nHolderId;
	if (bNew && !NGP_HoldList(pEnt->GetId()))
		return false;
	NGP_HoldCopyName(pHeld->m_szNGPHolderBone, szHolderBone);
	NGP_HoldCopyName(pHeld->m_szNGPHeldBone, szOwnBone);
	pHeld->m_vNGPHeldOffset = vOffset;
	pHeld->m_fNGPHeldYaw = fYaw;
	pHeld->m_fNGPHeldStamp = NGP_HoldNow(pGame);
	if (!bNew)
		return true;
	pHeld->m_vNGPHeldFrom = pEnt->GetPos();
	pHeld->m_fNGPHeldFromYaw = pEnt->GetAngles().z;
	if (!pHeld->m_bNGPHeld)
	{
		pHeld->m_nNGPHeldWeapon = -1;
		if (bHolster && pHeld->GetSelectedWeaponId() >= 0)
		{
			pHeld->m_nNGPHeldWeapon = pHeld->GetSelectedWeaponId();
			pHeld->SelectWeapon(-1);
		}
		// the living cylinder out of every collision: the holder is not shoved
		// and the AI does not stand on what is under it (its hits are on the
		// character's own body)
		// CPhysicalEntity::GetParams fills a part but answers 0 for it: read
		// when flagsAND is no longer the constructor's -1 (as
		// Game:NGPGetPhysInfo), flags and collider flags in both fields
		pe_params_part pp;
		pp.ipart = 0;
		pPhys->GetParams(&pp);
		if (pp.flagsAND != (unsigned int)-1)
		{
			pHeld->m_nNGPHeldFlags = pp.flagsOR;
			pHeld->m_nNGPHeldColliderFlags = pp.flagsColliderOR;
			pe_params_part off;
			off.ipart = 0;
			off.bRecalcBBox = 0;
			off.flagsAND = ~(unsigned)geom_collides;
			off.flagsColliderAND = 0;
			pHeld->m_bNGPHeldColl = pPhys->SetParams(&off) != 0;
		}
	}
	pHeld->m_nNGPHolder = (EntityId)nHolderId;
	pHeld->m_bNGPHeldPlayer = !pHeld->IsAI();
	pHeld->m_fNGPHeldT0 = NGP_HoldNow(pGame);
	pHeld->m_fNGPHeldBlend = fBlend;
	pHeld->m_bNGPHeld = true;
	NGP_HoldStop(pPhys);
	return true;
}

static bool NGP_HoldOffsetOk(const Vec3 &v)
{
	// NaN fails every comparison
	return v.x > -10.0f && v.x < 10.0f && v.y > -10.0f && v.y < 10.0f && v.z > -10.0f && v.z < 10.0f;
}

bool NGP_HoldView(CXGame *pGame, CPlayer *pHeld, const char *szLookBone, const Vec3 &vCam,
	const Vec3 &vLook, float fBlend)
{
	if (!pGame || !pHeld || !szLookBone || !pHeld->m_bNGPHeld || !pHeld->m_bNGPHeldPlayer)
		return false;
	IEntity *pHolder = pGame->GetSystem()->GetIEntitySystem()->GetEntity(pHeld->m_nNGPHolder);
	if (strlen(szLookBone) >= NGP_HOLD_BONE_LEN || !NGP_HoldBone(pHolder, szLookBone))
		return false;
	if (!NGP_HoldOffsetOk(vCam) || !NGP_HoldOffsetOk(vLook))
		return false;
	if (!(fBlend >= 0.0f && fBlend < 5.0f))
		fBlend = 0.0f;
	NGP_HoldCopyName(pHeld->m_szNGPHeldLookBone, szLookBone);
	pHeld->m_vNGPHeldCamOffset = vCam;
	pHeld->m_vNGPHeldLookOffset = vLook;
	if (pHeld->m_bNGPHeldView)
		return true;
	pHeld->m_fNGPHeldViewT0 = NGP_HoldNow(pGame);
	pHeld->m_fNGPHeldViewBlend = fBlend;
	pHeld->m_vNGPHeldViewFrom = pHeld->GetEntity()->GetAngles();
	// his shots before the first placed view start where his eye is
	pHeld->m_vNGPHeldViewPos = pHeld->m_vEyePos;
	pHeld->m_vNGPHeldViewAngles = pHeld->m_vNGPHeldViewFrom;
	pHeld->m_bNGPHeldView = true;
	return true;
}

// The held player's locked view this frame: vPos / vAng come in as his own
// camera's (moved with him) and go out blended toward the locked view.
// False (they unchanged) when the look bone is gone or the view degenerate.
static bool NGP_HoldViewAt(CXGame *pGame, CPlayer *pHeld, IEntity *pHolder, const Vec3 &vHolderAng,
	ICryBone *pHB, Vec3 &vPos, Vec3 &vAng)
{
	ICryBone *pLB = NGP_HoldBone(pHolder, pHeld->m_szNGPHeldLookBone);
	if (!pLB)
		return false;
	Vec3 vCam = pHolder->GetPos() + NGP_HoldRotate(vHolderAng, pHB->GetBonePosition() + pHeld->m_vNGPHeldCamOffset);
	Vec3 vAt = pHolder->GetPos() + NGP_HoldRotate(vHolderAng, pLB->GetBonePosition() + pHeld->m_vNGPHeldLookOffset);
	Vec3 vDir = vAt - vCam;
	// a NaN, or a camera more than 100 m from his: no lock this frame
	if (!(vDir.len2() > 1e-4f) || !NGP_HoldOffsetOk((vCam - vPos)*0.1f))
		return false;
	Vec3 vLook = ConvertVectorToCameraAngles(vDir);
	float fT = pHeld->m_fNGPHeldViewBlend > 0.0f
		? (NGP_HoldNow(pGame) - pHeld->m_fNGPHeldViewT0) / pHeld->m_fNGPHeldViewBlend : 1.0f;
	if (fT < 0.0f)
		fT = 0.0f;
	if (fT > 1.0f)
		fT = 1.0f;
	float s = fT*fT*(3.0f - 2.0f*fT);
	const Vec3 &vFrom = pHeld->m_vNGPHeldViewFrom;
	vAng.x = Snap_s180(vFrom.x + Snap_s180(vLook.x - vFrom.x)*s);
	vAng.y = 0.0f;
	vAng.z = Snap_s180(vFrom.z + Snap_s180(vLook.z - vFrom.z)*s);
	vPos = vPos + (vCam - vPos)*s;
	return true;
}

// Where pHeld goes now; false when the hold cannot go on.
static bool NGP_HoldPlace(CXGame *pGame, CPlayer *pHeld)
{
	IEntity *pEnt = pHeld->GetEntity();
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys || pPhys->GetType() != PE_LIVING)
		return false;
	IEntity *pHolder = pGame->GetSystem()->GetIEntitySystem()->GetEntity(pHeld->m_nNGPHolder);
	ICryBone *pHB = NGP_HoldBone(pHolder, pHeld->m_szNGPHolderBone);
	ICryBone *pOB = NGP_HoldBone(pEnt, pHeld->m_szNGPHeldBone);
	if (!pHB || !pOB)
		return false;
	Vec3 vHolderAng = NGP_HoldDrawAngles(pGame, pHolder);
	Vec3 vHand = pHolder->GetPos() + NGP_HoldRotate(vHolderAng, pHB->GetBonePosition() + pHeld->m_vNGPHeldOffset);
	float fYaw = vHolderAng.z + pHeld->m_fNGPHeldYaw;
	// the player keeps his own look: his yaw, his body drawn with it
	if (pHeld->m_bNGPHeldPlayer)
		fYaw = NGP_HoldDrawAngles(pGame, pEnt).z;
	Vec3 vPos = vHand - NGP_HoldRotate(Vec3(0, 0, fYaw), pOB->GetBonePosition());
	float fT = pHeld->m_fNGPHeldBlend > 0.0f
		? (NGP_HoldNow(pGame) - pHeld->m_fNGPHeldT0) / pHeld->m_fNGPHeldBlend : 1.0f;
	if (fT < 1.0f)
	{
		if (fT < 0.0f)
			fT = 0.0f;
		float s = fT*fT*(3.0f - 2.0f*fT);
		vPos = pHeld->m_vNGPHeldFrom + (vPos - pHeld->m_vNGPHeldFrom)*s;
		if (!pHeld->m_bNGPHeldPlayer)
			fYaw = pHeld->m_fNGPHeldFromYaw + Snap_s180(fYaw - pHeld->m_fNGPHeldFromYaw)*s;
	}
	if (!(vPos.x > -100000.0f && vPos.x < 100000.0f && vPos.y > -100000.0f && vPos.y < 100000.0f
		&& vPos.z > -100000.0f && vPos.z < 100000.0f))
		return false;
	Vec3 vOld = pEnt->GetPos();
	pEnt->SetPos(vPos);
	if (pHeld->m_bNGPHeldPlayer)
	{
		// the player's camera was placed by CPlayer::UpdateCamera earlier in the
		// frame: moved with him, so the view is not a frame behind the hand
		IEntityCamera *pCam = pEnt->GetCamera();
		if (pCam)
		{
			Vec3 vDelta = vPos - vOld;
			CCamera &cam = pCam->GetCamera();
			Vec3 vCamPos = cam.GetPos() + vDelta;
			Vec3 vCamAng = cam.GetAngles();
			// the locked view: the camera, his angles (the mouse undone every
			// frame), his eye and his shots there
			if (pHeld->m_bNGPHeldView && NGP_HoldViewAt(pGame, pHeld, pHolder, vHolderAng, pHB, vCamPos, vCamAng))
			{
				// the physics keeps its yaw-only turn (CPlayer::Update sets it,
				// as vanilla's ProcessAngles leaves the physics alone): no pitch
				// tilts his living cylinder
				pEnt->SetAngles(vCamAng, true, false);
				pHeld->m_vEyePos = vCamPos;
				pHeld->m_vEyeAngles = vCamAng;
				pCam->SetPos(vCamPos);
				pCam->SetAngles(vCamAng);
				cam.SetAngle(vCamAng);
				// the first-person weapon, placed from his own camera earlier in
				// the frame (UpdateFirstPersonView), goes with the locked one
				CWeaponClass *pWeapon = pHeld->m_bFirstPerson ? pHeld->GetSelectedWeapon() : NULL;
				if (pWeapon)
					pWeapon->MoveToFirstPersonPos(pEnt);
			}
			else
				pCam->SetPos(pCam->GetPos() + vDelta);
			// his shots start where his view is this frame, locked or not
			pHeld->m_vNGPHeldViewPos = vCamPos;
			pHeld->m_vNGPHeldViewAngles = vCamAng;
			cam.SetPos(vCamPos);
			cam.Update();
		}
	}
	else
	{
		pEnt->SetAngles(Vec3(0, 0, fYaw));
		// drawn with this yaw now: CPlayer::Update made its draw angles before
		if (pHeld->IsAlive())
			pHeld->m_vCharacterAngles.Set(0, 0, fYaw);
	}
	NGP_HoldStop(pPhys);
	return true;
}

void CPlayer::NGPReleaseHold(bool bSelectWeapon)
{
	if (!m_bNGPHeld)
		return;
	m_bNGPHeld = false;
	IPhysicalEntity *pPhys = m_pEntity->GetPhysics();
	if (m_bNGPHeldColl && pPhys && pPhys->GetType() == PE_LIVING)
	{
		pe_params_part pp;
		pp.ipart = 0;
		pp.bRecalcBBox = 0;
		pp.flagsOR = m_nNGPHeldFlags & geom_collides;
		pp.flagsColliderOR = m_nNGPHeldColliderFlags;
		pPhys->SetParams(&pp);
	}
	m_bNGPHeldColl = false;
	m_bNGPHeldPlayer = false;
	m_bNGPHeldView = false;
	NGP_HoldStop(pPhys);
	if (bSelectWeapon && m_nNGPHeldWeapon >= 0 && IsAlive())
		SelectWeapon(m_nNGPHeldWeapon);
	m_nNGPHeldWeapon = -1;
	m_nNGPHolder = 0;
}

void NGP_HoldApplyAll(CXGame *pGame)
{
	if (!pGame || !pGame->GetSystem())
		return;
	for (int i = 0; i < NGP_HOLD_MAX; i++)
	{
		if (g_nNGPHeld[i] == 0)
			continue;
		CPlayer *pHeld = NGP_HoldPlayer(pGame, g_nNGPHeld[i]);
		if (!pHeld || !pHeld->m_bNGPHeld)
		{
			g_nNGPHeld[i] = 0;
			continue;
		}
		float fNow = NGP_HoldNow(pGame);
		if (fNow < pHeld->m_fNGPHeldStamp)
			pHeld->m_fNGPHeldStamp = fNow;	// the timer restarted
		// the blends' starts too, or a blend would wait for the old time
		if (fNow < pHeld->m_fNGPHeldT0)
			pHeld->m_fNGPHeldT0 = fNow;
		if (fNow < pHeld->m_fNGPHeldViewT0)
			pHeld->m_fNGPHeldViewT0 = fNow;
		const char *szWhy = NULL;
		if (fNow - pHeld->m_fNGPHeldStamp > NGP_HOLD_WATCHDOG)
			szWhy = "not renewed";
		else if (!NGP_HoldPlace(pGame, pHeld))
			szWhy = "holder, bone or living physics gone";
		if (szWhy)
		{
			pGame->GetSystem()->GetILog()->Log("[NGP] HOLD %s let go: %s", pHeld->GetEntity()->GetName(), szWhy);
			pHeld->NGPReleaseHold(true);
			g_nNGPHeld[i] = 0;
		}
	}
}

void NGP_HoldResetAll(CXGame *pGame, const char *szWhy)
{
	bool bAny = false;
	for (int i = 0; i < NGP_HOLD_MAX; i++)
	{
		if (g_nNGPHeld[i] == 0)
			continue;
		bAny = true;
		if (pGame && pGame->GetSystem())
		{
			CPlayer *pHeld = NGP_HoldPlayer(pGame, g_nNGPHeld[i]);
			if (pHeld)
				pHeld->NGPReleaseHold(false);
		}
		g_nNGPHeld[i] = 0;
	}
	if (bAny && pGame && pGame->GetSystem())
		pGame->GetSystem()->GetILog()->Log("[NGP] HOLD reset: %s", szWhy ? szWhy : "");
}
