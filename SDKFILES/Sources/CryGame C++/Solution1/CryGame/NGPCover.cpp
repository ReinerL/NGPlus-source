//////////////////////////////////////////////////////////////////////
// [NGP] Cover (stage 1). See NGPCover.h,
// Mods/FarCryNGPlus/specs/COVER_SPEC.md and CRYGAME_DLL_SPEC.md section 127.
//
// Retail calls: IPhysicalWorld::RayWorldIntersection, IEntity::GetPos /
// GetId / GetPhysics / IsBound, ITimer::GetFrameTime and
// CXEntityProcessingCmd::RemoveAction (as CPlayer::ProcessMovements).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <float.h>
#include <string.h>
#include <physinterface.h>
#include <IEntitySystem.h>
#include "Game.h"
#include "XPlayer.h"
#include "XEntityProcessingCmd.h"
#include "NGPThirdPerson.h"
#include "NGPCover.h"

struct SNGPCover
{
	bool bOn;
	SNGPCoverParams p;
	bool bActive;
	EntityId nId;		// the player in cover
	Vec3 vN;			// the wall's level normal, toward the player
	int nFacing;		// +1 / -1 along vT
	bool bLow;
	bool bReached;
	bool bAtEdge;
	float fApproach;	// s walking to the wall
	float fWallDist;
	float fLastAlong;	// m/s along the wall the last filtered move asked
	const char *szClip;
	const char *szLastOut;
};

static SNGPCover g_NGPCov;
static bool g_bNGPCovInit = false;

static void NGP_CovInit()
{
	if (g_bNGPCovInit)
		return;
	g_bNGPCovInit = true;
	g_NGPCov.bOn = false;
	g_NGPCov.p.fRange = 1.5f;
	g_NGPCov.p.fDist = 0.55f;
	g_NGPCov.p.fApproach = 2.5f;
	g_NGPCov.p.fProbeLow = 0.6f;
	g_NGPCov.p.fProbeHigh = 1.5f;
	g_NGPCov.p.fEdge = 0.35f;
	g_NGPCov.p.fSpeed = 1.2f;
	g_NGPCov.p.fSpeedLow = 0.8f;
	g_NGPCov.p.fAnimSpeed = 1.2f;
	g_NGPCov.p.fAnimSpeedLow = 0.8f;
	g_NGPCov.p.fGiveUp = 1.0f;
	g_NGPCov.bActive = false;
	g_NGPCov.nId = 0;
	g_NGPCov.vN = Vec3(0, 1, 0);
	g_NGPCov.nFacing = 1;
	g_NGPCov.bLow = false;
	g_NGPCov.bReached = false;
	g_NGPCov.bAtEdge = false;
	g_NGPCov.fApproach = 0.0f;
	g_NGPCov.fWallDist = 0.0f;
	g_NGPCov.fLastAlong = 0.0f;
	g_NGPCov.szClip = "";
	g_NGPCov.szLastOut = "";
}

static float NGP_CovClamp(float v, float lo, float hi, float def)
{
	if (!_finite(v))
		return def;
	if (v < lo) return lo;
	if (v > hi) return hi;
	return v;
}

void NGP_CoverSet(bool bOn, const SNGPCoverParams &p)
{
	NGP_CovInit();
	g_NGPCov.bOn = bOn;
	if (!bOn && g_NGPCov.bActive)
	{
		g_NGPCov.bActive = false;
		g_NGPCov.szLastOut = "off";
	}
	g_NGPCov.p.fRange = NGP_CovClamp(p.fRange, 0.2f, 5.0f, 1.5f);
	// the player's living cylinder is 0.45 m round (player.lua): nearer is never reached
	g_NGPCov.p.fDist = NGP_CovClamp(p.fDist, 0.5f, 1.2f, 0.55f);
	g_NGPCov.p.fApproach = NGP_CovClamp(p.fApproach, 0.5f, 10.0f, 2.5f);
	g_NGPCov.p.fProbeLow = NGP_CovClamp(p.fProbeLow, 0.2f, 1.2f, 0.6f);
	g_NGPCov.p.fProbeHigh = NGP_CovClamp(p.fProbeHigh, g_NGPCov.p.fProbeLow, 2.0f, 1.5f);
	g_NGPCov.p.fEdge = NGP_CovClamp(p.fEdge, 0.05f, 1.0f, 0.35f);
	g_NGPCov.p.fSpeed = NGP_CovClamp(p.fSpeed, 0.1f, 5.0f, 1.2f);
	g_NGPCov.p.fSpeedLow = NGP_CovClamp(p.fSpeedLow, 0.1f, 5.0f, 0.8f);
	g_NGPCov.p.fAnimSpeed = NGP_CovClamp(p.fAnimSpeed, 0.1f, 5.0f, 1.2f);
	g_NGPCov.p.fAnimSpeedLow = NGP_CovClamp(p.fAnimSpeedLow, 0.1f, 5.0f, 0.8f);
	g_NGPCov.p.fGiveUp = NGP_CovClamp(p.fGiveUp, 0.1f, 10.0f, 1.0f);
}

void NGP_CoverReset()
{
	NGP_CovInit();
	g_NGPCov.bActive = false;
	g_NGPCov.nId = 0;
}

static void NGP_CovOut(const char *szWhy)
{
	if (!g_NGPCov.bActive)
		return;
	g_NGPCov.bActive = false;
	g_NGPCov.szLastOut = szWhy;
}

bool NGP_CoverActive(const CPlayer *pPlayer)
{
	NGP_CovInit();
	if (!g_NGPCov.bActive || !pPlayer)
		return false;
	IEntity *pEnt = const_cast<CPlayer *>(pPlayer)->GetEntity();
	return pEnt && pEnt->GetId() == g_NGPCov.nId;
}

// The wall's tangent: the level line along it (a quarter turn of vN).
static Vec3 NGP_CovTangent()
{
	return Vec3(-g_NGPCov.vN.y, g_NGPCov.vN.x, 0.0f);
}

// The view's level forward from game angles (degrees), as NGPThirdPerson.cpp.
static Vec3 NGP_CovForward(const Vec3 &vAngles)
{
	Vec3 dir(0, -1, 0);
	Matrix44 tm = Matrix44::CreateRotationZYX(-Vec3(0, 0, vAngles.z) * gf_DEGTORAD);
	dir = GetTransposed44(tm) * dir;
	dir.z = 0.0f;
	if (dir.Length() < 0.001f)
		return Vec3(0, -1, 0);
	dir.Normalize();
	return dir;
}

// A ray against the world; the hit's distance, point and normal.
static bool NGP_CovRay(CXGame *pGame, CPlayer *pPlayer, const Vec3 &vFrom, const Vec3 &vRay, ray_hit &hit)
{
	IPhysicalWorld *pWorld = pGame->GetSystem()->GetIPhysicalWorld();
	if (!pWorld)
		return false;
	// The hit goes into a zeroed buffer of several slots, then is copied: the
	// suite "cover" (2026-11-23) found that a hit of the end-of-wall ray, written
	// into a ray_hit on the caller's stack, dropped that frame's whole move (the
	// physics writes more than the SDK's ray_hit holds, over the caller's locals)
	ray_hit hits[4];
	memset(hits, 0, sizeof(hits));
	if (pWorld->RayWorldIntersection(vectorf(vFrom), vectorf(vRay),
		ent_static | ent_sleeping_rigid | ent_rigid | ent_terrain,
		rwi_ignore_noncolliding | rwi_stop_at_pierceable, hits, 1, pPlayer->GetEntity()->GetPhysics()) <= 0)
		return false;
	hit = hits[0];
	return _finite(hit.dist) != 0;
}

// A wall's normal from a hit: level and toward the player, or false for a
// floor, a ceiling or a slope (|n.z| over half).
static bool NGP_CovWallNormal(const ray_hit &hit, Vec3 &vN)
{
	Vec3 n(hit.n.x, hit.n.y, hit.n.z);
	if (fabsf(n.z) > 0.5f)
		return false;
	n.z = 0.0f;
	if (n.Length() < 0.001f)
		return false;
	n.Normalize();
	vN = n;
	return true;
}

// No wall at the high ray: low cover (the body crouches behind it).
static bool NGP_CovIsLow(CXGame *pGame, CPlayer *pPlayer, const Vec3 &vPos, const Vec3 &vN, float fDist)
{
	ray_hit hit;
	Vec3 vFrom = vPos + Vec3(0, 0, g_NGPCov.p.fProbeHigh);
	return !NGP_CovRay(pGame, pPlayer, vFrom, vN * -(fDist + 0.3f), hit);
}

static bool NGP_CovCanBe(CXGame *pGame, CPlayer *pPlayer, const char **pszWhy)
{
	if (!NGP_ThirdPersonActive(pGame, pPlayer))
		{ *pszWhy = "view"; return false; }
	if (pPlayer->m_stats.onLadder)
		{ *pszWhy = "ladder"; return false; }
	if (pPlayer->IsSwimming())
		{ *pszWhy = "water"; return false; }
	if (pPlayer->m_pMountedWeapon)
		{ *pszWhy = "mounted"; return false; }
	if (pPlayer->m_bNGPHeld)
		{ *pszWhy = "held"; return false; }
	if (!pPlayer->GetEntity() || pPlayer->GetEntity()->IsBound())
		{ *pszWhy = "bound"; return false; }
	return true;
}

void NGP_CoverToggle(CXGame *pGame, CPlayer *pPlayer)
{
	NGP_CovInit();
	if (!pGame || !pPlayer)
		return;
	if (NGP_CoverActive(pPlayer))
	{
		NGP_CovOut("key");
		return;
	}
	const char *szWhy = "";
	if (!g_NGPCov.bOn || !NGP_CovCanBe(pGame, pPlayer, &szWhy) || pPlayer->m_stats.prone)
		return;
	IEntity *pEnt = pPlayer->GetEntity();
	Vec3 vPos = pEnt->GetPos();
	Vec3 vFwd = NGP_CovForward(pPlayer->m_vEyeAngles);
	ray_hit hit;
	Vec3 vFrom = vPos + Vec3(0, 0, g_NGPCov.p.fProbeLow);
	if (!NGP_CovRay(pGame, pPlayer, vFrom, vFwd * (g_NGPCov.p.fRange + g_NGPCov.p.fDist), hit))
		return;
	Vec3 vN;
	if (!NGP_CovWallNormal(hit, vN) || vN.Dot(vFwd) > -0.3f)
		return;
	g_NGPCov.vN = vN;
	// the distance to the wall along its normal, not along the view
	g_NGPCov.fWallDist = hit.dist * -vN.Dot(vFwd);
	g_NGPCov.bLow = NGP_CovIsLow(pGame, pPlayer, vPos, vN, g_NGPCov.fWallDist);
	// facing along the wall toward the camera's right: the shoulder camera stays
	// on the side it was
	Vec3 vRight = vFwd.Cross(Vec3(0, 0, 1));
	g_NGPCov.nFacing = (NGP_CovTangent().Dot(vRight) >= 0.0f) ? 1 : -1;
	g_NGPCov.bReached = false;
	g_NGPCov.bAtEdge = false;
	g_NGPCov.fApproach = 0.0f;
	g_NGPCov.nId = pEnt->GetId();
	g_NGPCov.bActive = true;
	g_NGPCov.szLastOut = "";
}

void NGP_CoverGuard(CXGame *pGame, CPlayer *pPlayer)
{
	if (!g_bNGPCovInit || !g_NGPCov.bActive || !pPlayer || !pPlayer->IsMyPlayer())
		return;
	IEntity *pEnt = pPlayer->GetEntity();
	if (!pEnt || pEnt->GetId() != g_NGPCov.nId)
	{
		NGP_CovOut("entity");
		return;
	}
	const char *szWhy = "";
	if (!g_NGPCov.bOn)
		NGP_CovOut("off");
	else if (!NGP_CovCanBe(pGame, pPlayer, &szWhy))
		NGP_CovOut(szWhy);
}

void NGP_CoverProcessCmd(CPlayer *pPlayer, CXEntityProcessingCmd &cmd)
{
	if (!NGP_CoverActive(pPlayer))
		return;
	cmd.RemoveAction(ACTION_JUMP);
	cmd.RemoveAction(ACTION_MOVEMODE2);
	cmd.RemoveAction(ACTION_MOVEMODE_TOGGLE);
	cmd.RemoveAction(ACTION_RUNSPRINT);
	cmd.RemoveAction(ACTION_LEANLEFT);
	cmd.RemoveAction(ACTION_LEANRIGHT);
	// stage 1: no shot, grenade or zoom from cover (stage 2 peeks, stage 3
	// fires blind)
	cmd.RemoveAction(ACTION_FIRE0);
	cmd.RemoveAction(ACTION_FIRE_GRENADE);
	cmd.RemoveAction(ACTION_ZOOM_TOGGLE);
}

bool NGP_CoverCrouch(const CPlayer *pPlayer)
{
	return NGP_CoverActive(pPlayer) && g_NGPCov.bLow;
}

void NGP_CoverFilterMove(CXGame *pGame, CPlayer *pPlayer, Vec3 &vSpeed)
{
	if (!NGP_CoverActive(pPlayer))
		return;
	float dt = pGame->GetSystem()->GetITimer()->GetFrameTime();
	if (!(dt >= 0.0f) || dt > 0.25f)
		dt = 0.25f;
	const SNGPCoverParams &p = g_NGPCov.p;
	Vec3 vPos = pPlayer->GetEntity()->GetPos();
	Vec3 vLow = vPos + Vec3(0, 0, p.fProbeLow);

	// the wall again under the body: its distance and normal (a curved or
	// broken wall turns the cover with it); none: the cover is lost
	ray_hit hit;
	float fLook = g_NGPCov.bReached ? p.fDist + 0.6f : p.fRange + p.fDist + 0.3f;
	Vec3 vN;
	if (!NGP_CovRay(pGame, pPlayer, vLow, g_NGPCov.vN * -fLook, hit) || !NGP_CovWallNormal(hit, vN))
	{
		NGP_CovOut("lost");
		return;
	}
	g_NGPCov.vN = vN;
	g_NGPCov.fWallDist = hit.dist;
	g_NGPCov.bLow = NGP_CovIsLow(pGame, pPlayer, vPos, vN, hit.dist);

	Vec3 vT = NGP_CovTangent();
	float fS = vT.Dot(vSpeed);
	float fMax = pPlayer->m_stats.crouch ? p.fSpeedLow : p.fSpeed;
	if (fS > fMax) fS = fMax;
	if (fS < -fMax) fS = -fMax;

	float fOff = g_NGPCov.fWallDist - p.fDist;	// > 0: away from the wall
	float fIn = 0.0f;							// speed toward the wall
	if (!g_NGPCov.bReached)
	{
		g_NGPCov.fApproach += dt;
		if (fOff <= 0.06f)
			g_NGPCov.bReached = true;
		else if (g_NGPCov.fApproach > p.fGiveUp)
		{
			NGP_CovOut("blocked");
			return;
		}
		else
		{
			fIn = fOff * 8.0f;
			if (fIn > p.fApproach)
				fIn = p.fApproach;
		}
	}
	if (g_NGPCov.bReached)
		fIn = fOff * 4.0f;	// kept at fDist, a step either way

	// along the wall: the facing follows the move; the end of the wall stops it
	g_NGPCov.bAtEdge = false;
	if (fabsf(fS) > 0.05f)
	{
		int nDir = (fS > 0.0f) ? 1 : -1;
		g_NGPCov.nFacing = nDir;
		Vec3 vAhead = vLow + vT * ((float)nDir * p.fEdge);
		ray_hit hEdge;
		if (!NGP_CovRay(pGame, pPlayer, vAhead, g_NGPCov.vN * -(g_NGPCov.fWallDist + 0.3f), hEdge))
		{
			fS = 0.0f;
			g_NGPCov.bAtEdge = true;
		}
	}
	Vec3 vMove = vT * fS - g_NGPCov.vN * fIn;
	// never a non-finite or wild move to the physics (it drops such a request
	// and the body keeps its last one): the pull to the wall alone then
	if (!_finite(vMove.x) || !_finite(vMove.y) || vMove.x * vMove.x + vMove.y * vMove.y > 100.0f)
		vMove = g_NGPCov.vN * -fIn;
	g_NGPCov.fLastAlong = fS;
	vSpeed.x = vMove.x;
	vSpeed.y = vMove.y;
}

static Vec3 NGP_CovFacingDir()
{
	return NGP_CovTangent() * (float)g_NGPCov.nFacing;
}

bool NGP_CoverBodyYaw(const CPlayer *pPlayer, float &fYaw)
{
	if (!NGP_CoverActive(pPlayer))
		return false;
	Ang3 a = ConvertVectorToCameraAnglesSnap180(NGP_CovFacingDir());
	if (!_finite(a.z))
		return false;
	fYaw = a.z;
	return true;
}

const char *NGP_CoverClip(const CPlayer *pPlayer, float fSpeed2d, float &fAnimSpeed)
{
	if (!NGP_CoverActive(pPlayer))
		return NULL;
	bool bLow = pPlayer->m_stats.crouch;
	bool bMove = fSpeed2d > 0.2f;
	// the wall on his right or his left as he faces along it
	Vec3 vF = NGP_CovFacingDir();
	Vec3 vRight = vF.Cross(Vec3(0, 0, 1));
	bool bWallRight = (-g_NGPCov.vN).Dot(vRight) > 0.0f;
	static const char *s_szClips[8] = {
		"ngp_cover_high_idle_wl", "ngp_cover_high_idle_wr",
		"ngp_cover_high_move_wl", "ngp_cover_high_move_wr",
		"ngp_cover_low_idle_wl", "ngp_cover_low_idle_wr",
		"ngp_cover_low_move_wl", "ngp_cover_low_move_wr" };
	int i = (bLow ? 4 : 0) + (bMove ? 2 : 0) + (bWallRight ? 1 : 0);
	fAnimSpeed = 1.0f;
	if (bMove)
	{
		float fRef = bLow ? g_NGPCov.p.fAnimSpeedLow : g_NGPCov.p.fAnimSpeed;
		fAnimSpeed = fSpeed2d / fRef;
		if (fAnimSpeed < 0.3f) fAnimSpeed = 0.3f;
		if (fAnimSpeed > 2.0f) fAnimSpeed = 2.0f;
	}
	g_NGPCov.szClip = s_szClips[i];
	return s_szClips[i];
}

float NGP_CoverCameraSide(const CPlayer *pPlayer, const Vec3 &vRight)
{
	if (!NGP_CoverActive(pPlayer))
		return 0.0f;
	return (NGP_CovFacingDir().Dot(vRight) >= 0.0f) ? 1.0f : -1.0f;
}

void NGP_CoverGetInfo(const CPlayer *pPlayer, SNGPCoverInfo &info)
{
	NGP_CovInit();
	info.bOn = g_NGPCov.bOn;
	info.bActive = NGP_CoverActive(pPlayer);
	info.bLow = g_NGPCov.bLow;
	info.bReached = g_NGPCov.bReached;
	info.bAtEdge = g_NGPCov.bAtEdge;
	info.nFacing = g_NGPCov.nFacing;
	info.vNormal = g_NGPCov.vN;
	info.fWallDist = g_NGPCov.fWallDist;
	info.fAlong = g_NGPCov.fLastAlong;
	info.szClip = g_NGPCov.szClip;
	info.szLastOut = g_NGPCov.szLastOut;
}
