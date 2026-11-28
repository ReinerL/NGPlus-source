//////////////////////////////////////////////////////////////////////
// [NGP] Third person. See NGPThirdPerson.h,
// Mods/FarCryNGPlus/specs/THIRD_PERSON_SPEC.md and
// CRYGAME_DLL_SPEC.md section 124.
//
// Retail calls: IEntityCamera::SetPos / SetAngles / Update (as
// CPlayer::UpdateCamera), IPhysicalWorld::RayWorldIntersection,
// IEntity::DrawCharacter and CPlayer::SetViewMode (as CXGame::SetViewMode).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <float.h>
#include <physinterface.h>
#include <IEntitySystem.h>
#include "Game.h"
#include "XPlayer.h"
#include "NGPThirdPerson.h"
#include "NGPCover.h"

struct SNGPThirdPerson
{
	bool bOn;
	SNGPThirdPersonParams p;
	float fBack;		// eased distance behind the shoulder point
	bool bFresh;		// the next camera takes the rays' distance at once
	float fWantBack;
	float fSide;
	float fSideCur;		// the shoulder offset now, easing to p.fSide
	Vec3 vCam;
	int nFrames;
	bool bClose;		// no room behind: the camera at the eyes, the body hidden
};

static SNGPThirdPerson g_NGPTP;
static bool g_bNGPTPInit = false;

static void NGP_TPInit()
{
	if (g_bNGPTPInit)
		return;
	g_bNGPTPInit = true;
	g_NGPTP.bOn = false;
	g_NGPTP.p.fSide = 0.55f;
	g_NGPTP.p.fUp = 0.15f;
	g_NGPTP.p.fBack = 2.2f;
	g_NGPTP.p.fMargin = 0.3f;
	g_NGPTP.p.fEase = 3.0f;
	g_NGPTP.p.fProbe = 0.2f;
	g_NGPTP.p.fAimRange = 1000.0f;
	g_NGPTP.p.fCloseIn = 0.45f;
	g_NGPTP.p.fCloseOut = 0.6f;
	g_NGPTP.p.fSideEase = 4.0f;
	g_NGPTP.fBack = 0.0f;
	g_NGPTP.bFresh = true;
	g_NGPTP.fWantBack = 0.0f;
	g_NGPTP.fSide = 0.0f;
	g_NGPTP.fSideCur = 0.55f;
	g_NGPTP.vCam = Vec3(0, 0, 0);
	g_NGPTP.nFrames = 0;
	g_NGPTP.bClose = false;
}

static float NGP_TPClamp(float v, float lo, float hi, float def)
{
	if (!_finite(v))
		return def;
	if (v < lo) return lo;
	if (v > hi) return hi;
	return v;
}

void NGP_ThirdPersonSet(bool bOn, const SNGPThirdPersonParams &p)
{
	NGP_TPInit();
	if (bOn && !g_NGPTP.bOn)
	{
		g_NGPTP.bFresh = true;
		g_NGPTP.nFrames = 0;
	}
	g_NGPTP.bOn = bOn;
	g_NGPTP.p.fSide = NGP_TPClamp(p.fSide, -2.0f, 2.0f, 0.55f);
	g_NGPTP.p.fUp = NGP_TPClamp(p.fUp, -1.0f, 2.0f, 0.15f);
	g_NGPTP.p.fBack = NGP_TPClamp(p.fBack, 0.3f, 10.0f, 2.2f);
	g_NGPTP.p.fMargin = NGP_TPClamp(p.fMargin, 0.05f, 1.0f, 0.3f);
	g_NGPTP.p.fEase = NGP_TPClamp(p.fEase, 0.1f, 100.0f, 3.0f);
	g_NGPTP.p.fProbe = NGP_TPClamp(p.fProbe, 0.0f, 1.0f, 0.2f);
	g_NGPTP.p.fAimRange = NGP_TPClamp(p.fAimRange, 10.0f, 5000.0f, 1000.0f);
	g_NGPTP.p.fCloseIn = NGP_TPClamp(p.fCloseIn, 0.0f, 3.0f, 0.45f);
	g_NGPTP.p.fCloseOut = NGP_TPClamp(p.fCloseOut, g_NGPTP.p.fCloseIn, 3.0f, 0.6f);
	g_NGPTP.p.fSideEase = NGP_TPClamp(p.fSideEase, 0.1f, 100.0f, 4.0f);
}

bool NGP_ThirdPersonOn()
{
	NGP_TPInit();
	return g_NGPTP.bOn;
}

void NGP_ThirdPersonReset()
{
	NGP_TPInit();
	g_NGPTP.bFresh = true;
	// a new player entity is drawn by its own view: the close view starts anew
	g_NGPTP.bClose = false;
}

bool NGP_ThirdPersonActive(CXGame *pGame, CPlayer *pPlayer)
{
	NGP_TPInit();
	if (!g_NGPTP.bOn || !pGame || !pPlayer)
		return false;
	if (pGame->IsMultiplayer())
		return false;
	if (pPlayer->m_bFirstPerson || pPlayer->GetVehicle() || !pPlayer->IsMyPlayer() || !pPlayer->IsAlive())
		return false;
	return true;
}

// The view's forward direction from game angles (degrees), as
// CPlayer::UpdateMelee and NGPGetFireGeometry build it.
static Vec3 NGP_TPForward(const Vec3 &vAngles)
{
	Vec3 dir(0, -1, 0);
	Matrix44 tm = Matrix44::CreateRotationZYX(-vAngles * gf_DEGTORAD);
	dir = GetTransposed44(tm) * dir;
	return dir;
}

// The free part of vFrom -> vFrom + vDelta for a camera of half size fHalf
// at its end: five rays from vFrom, to the end and to the end moved by
// +-vA * fHalf and +-vB * fHalf (the near plane's edges, so a wall beside the
// view is met too, not only the one on the centre ray). The least free share
// of a ray's length, times |vDelta|, less the margin; the whole length when
// nothing is hit. Every ray starts at vFrom, never inside a wall the
// camera's edge would touch.
static float NGP_TPFreeProbe(IPhysicalWorld *pWorld, const Vec3 &vFrom, const Vec3 &vDelta,
	const Vec3 &vA, const Vec3 &vB, float fHalf, float fMargin, IPhysicalEntity *pSkip)
{
	float fLen = vDelta.Length();
	if (fLen < 0.001f || !pWorld)
		return fLen;
	Vec3 vOfs[5];
	vOfs[0] = Vec3(0, 0, 0);
	vOfs[1] = vA * fHalf;
	vOfs[2] = vA * -fHalf;
	vOfs[3] = vB * fHalf;
	vOfs[4] = vB * -fHalf;
	int nRays = (fHalf > 0.0f) ? 5 : 1;
	float fShare = 1.0f;
	bool bHit = false;
	for (int i = 0; i < nRays; i++)
	{
		Vec3 vRay = vDelta + vOfs[i];
		float fRay = vRay.Length();
		if (fRay < 0.001f)
			continue;
		ray_hit hit;
		if (pWorld->RayWorldIntersection(vectorf(vFrom), vectorf(vRay),
			ent_static | ent_sleeping_rigid | ent_rigid | ent_terrain,
			rwi_ignore_noncolliding | rwi_stop_at_pierceable, &hit, 1, pSkip))
		{
			bHit = true;
			float f = hit.dist / fRay;
			if (f < fShare)
				fShare = f;
		}
	}
	if (!bHit)
		return fLen;
	float fFree = fShare * fLen - fMargin;
	if (fFree < 0.0f)
		fFree = 0.0f;
	if (fFree > fLen)
		fFree = fLen;
	return fFree;
}

// The body hidden for the close view, or drawn again as its view wants
// (CPlayer::SetViewMode: third person draws it unless the model is hidden).
static void NGP_TPSetClose(CPlayer *pPlayer, bool bClose)
{
	if (g_NGPTP.bClose == bClose)
		return;
	g_NGPTP.bClose = bClose;
	if (!pPlayer || !pPlayer->GetEntity())
		return;
	if (bClose)
		pPlayer->GetEntity()->DrawCharacter(0, 0);
	else if (!pPlayer->m_bFirstPerson)
		pPlayer->SetViewMode(true);
}

void NGP_ThirdPersonCamera(CXGame *pGame, CPlayer *pPlayer)
{
	if (!NGP_ThirdPersonActive(pGame, pPlayer))
	{
		g_NGPTP.bFresh = true;
		// the body drawn again if the close view hid it (a death, a
		// vehicle, the mode off: the death camera must see it)
		if (g_NGPTP.bClose && pPlayer && pPlayer->IsMyPlayer())
			NGP_TPSetClose(pPlayer, false);
		return;
	}
	IEntity *pEnt = pPlayer->GetEntity();
	IEntityCamera *pCam = pEnt ? pEnt->GetCamera() : NULL;
	if (!pCam)
		return;
	IPhysicalWorld *pWorld = pGame->GetSystem()->GetIPhysicalWorld();
	IPhysicalEntity *pSkip = pEnt->GetPhysics();

	const SNGPThirdPersonParams &p = g_NGPTP.p;
	Vec3 vAngles = pPlayer->m_vEyeAngles;
	Vec3 vFwd = NGP_TPForward(vAngles);
	// the shoulder lies to the side of the level view, whatever the pitch
	Vec3 vFlat(vFwd.x, vFwd.y, 0.0f);
	if (vFlat.Length() < 0.001f)
	{
		Vec3 vYaw(0.0f, 0.0f, vAngles.z);
		vFlat = NGP_TPForward(vYaw);
		vFlat.z = 0.0f;
	}
	vFlat.Normalize();
	Vec3 vRight = vFlat.Cross(Vec3(0, 0, 1));
	vRight.Normalize();

	Vec3 vEye = pPlayer->m_vEyePos;
	float dt = pGame->GetSystem()->GetITimer()->GetFrameTime();
	if (!(dt >= 0.0f) || dt > 0.25f)
		dt = 0.25f;
	// the shoulder key flips fSide's sign: the camera crosses over at
	// fSideEase m/s (a new level, a load or a view switch: at once)
	// in cover the camera goes to the side Jack faces along the wall (NGPCover.h)
	float fSideWant = p.fSide;
	float fCoverSide = NGP_CoverCameraSide(pPlayer, vRight);
	if (fCoverSide != 0.0f)
		fSideWant = fabsf(p.fSide) * fCoverSide;
	if (g_NGPTP.bFresh)
		g_NGPTP.fSideCur = fSideWant;
	else
	{
		float fStep = p.fSideEase * dt;
		float fDiff = fSideWant - g_NGPTP.fSideCur;
		if (fDiff > fStep)
			g_NGPTP.fSideCur += fStep;
		else if (fDiff < -fStep)
			g_NGPTP.fSideCur -= fStep;
		else
			g_NGPTP.fSideCur = fSideWant;
	}
	// 1. eye -> shoulder point (side and up)
	Vec3 vToShoulder = vRight * g_NGPTP.fSideCur + Vec3(0, 0, p.fUp);
	float fShoulderLen = vToShoulder.Length();
	float fShoulderFree = NGP_TPFreeProbe(pWorld, vEye, vToShoulder, Vec3(0, 0, 1), vFlat, p.fProbe,
		p.fMargin, pSkip);
	Vec3 vShoulder = vEye;
	if (fShoulderLen > 0.001f)
		vShoulder = vEye + vToShoulder * (fShoulderFree / fShoulderLen);
	g_NGPTP.fSide = (fShoulderLen > 0.001f) ? g_NGPTP.fSideCur * fShoulderFree / fShoulderLen : 0.0f;

	// 2. shoulder point -> back along the view, never past what the rays
	// met (a wall or a hillside right behind Jack: the camera stays before it)
	Vec3 vCamUp = vRight.Cross(vFwd);
	vCamUp.Normalize();
	float fWant = NGP_TPFreeProbe(pWorld, vShoulder, vFwd * -p.fBack, vRight, vCamUp, p.fProbe,
		p.fMargin, pSkip);
	if (fWant > p.fBack)
		fWant = p.fBack;
	g_NGPTP.fWantBack = fWant;

	// in at once (never inside a wall), out at fEase m/s
	if (g_NGPTP.bFresh || fWant < g_NGPTP.fBack)
		g_NGPTP.fBack = fWant;
	else
	{
		g_NGPTP.fBack += p.fEase * dt;
		if (g_NGPTP.fBack > fWant)
			g_NGPTP.fBack = fWant;
	}
	g_NGPTP.bFresh = false;

	Vec3 vPos = vShoulder - vFwd * g_NGPTP.fBack;
	// 3. no room for the camera (a corner, where the shoulder ray is blocked
	// too; with the back to a flat wall the camera stays at the shoulder
	// point, about 0.57 m beside the head): the view at the eyes and the body
	// hidden, so the camera is never inside Jack's head; back over the
	// shoulder once there is room again (fCloseIn .. fCloseOut: no flicker)
	float fFromEye = (vPos - vEye).Length();
	if (!g_NGPTP.bClose && fFromEye < p.fCloseIn)
		NGP_TPSetClose(pPlayer, true);
	else if (g_NGPTP.bClose && fFromEye > p.fCloseOut)
		NGP_TPSetClose(pPlayer, false);
	if (g_NGPTP.bClose)
	{
		vPos = vEye;
		// kept hidden every frame: something else may have drawn it again
		// (CXGame::HideLocalPlayer after a cutscene)
		pEnt->DrawCharacter(0, 0);
	}
	pCam->SetPos(vPos);
	pCam->SetAngles(vAngles);
	pCam->Update();
	g_NGPTP.vCam = vPos;
	g_NGPTP.nFrames++;
}

void NGP_ThirdPersonGuard(CXGame *pGame, CPlayer *pPlayer)
{
	if (!g_bNGPTPInit || !g_NGPTP.bClose || !pPlayer || !pPlayer->IsMyPlayer())
		return;
	if (!NGP_ThirdPersonActive(pGame, pPlayer))
		NGP_TPSetClose(pPlayer, false);
}

bool NGP_ThirdPersonAimAngles(CXGame *pGame, CPlayer *pPlayer, const Vec3 &vFrom, Vec3 &vAngles)
{
	if (!NGP_ThirdPersonActive(pGame, pPlayer))
		return false;
	IEntity *pEnt = pPlayer->GetEntity();
	IEntityCamera *pCam = pEnt ? pEnt->GetCamera() : NULL;
	if (!pCam)
		return false;
	IPhysicalWorld *pWorld = pGame->GetSystem()->GetIPhysicalWorld();
	if (!pWorld)
		return false;

	Vec3 vCam = pCam->GetPos();
	Vec3 vFwd = NGP_TPForward(pCam->GetAngles());
	// start the crosshair ray level with the eye along the view: nothing
	// between the camera and Jack is a target
	float fAhead = (vFrom - vCam).Dot(vFwd);
	if (fAhead < 0.0f)
		fAhead = 0.0f;
	Vec3 vStart = vCam + vFwd * fAhead;
	Vec3 vPoint = vStart + vFwd * g_NGPTP.p.fAimRange;
	ray_hit hit;
	if (pWorld->RayWorldIntersection(vectorf(vStart), vectorf(vFwd * g_NGPTP.p.fAimRange),
		ent_all & ~ent_independent, rwi_ignore_noncolliding | rwi_stop_at_pierceable, &hit, 1,
		pEnt->GetPhysics()))
		vPoint = hit.pt;

	Vec3 vDir = vPoint - vFrom;
	// a point at or behind the eye: the camera's own direction
	if (vDir.Dot(vFwd) < 0.5f)
		vDir = vFwd;
	Ang3 a = ConvertVectorToCameraAnglesSnap180(vDir);
	if (!_finite(a.x) || !_finite(a.z))
		return false;
	vAngles = Vec3(a.x, 0.0f, a.z);
	return true;
}

int NGP_ThirdPersonView(CXGame *pGame, bool bThird)
{
	NGP_TPInit();
	if (!pGame)
		return -1;
	IEntity *pEnt = pGame->GetMyPlayer();
	if (!pEnt || !pEnt->GetContainer())
		return -1;
	CPlayer *pPlayer = NULL;
	if (!pEnt->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer) || !pPlayer)
		return -1;
	if (pPlayer->GetVehicle() || !pPlayer->IsAlive())
		return 0;
	if (pPlayer->m_bFirstPerson == !bThird)
		return 1;
	// CXGame::SetViewMode without its gates; the close view's hidden body is
	// the view's own business from here (SetViewMode draws it or not)
	g_NGPTP.bClose = false;
	pPlayer->m_bFirstPerson = !bThird;
	pEnt->DrawCharacter(0, ETY_DRAW_NORMAL);
	pPlayer->SetViewMode(bThird);
	g_NGPTP.bFresh = true;
	return 1;
}

void NGP_ThirdPersonGetInfo(CXGame *pGame, SNGPThirdPersonInfo &info)
{
	NGP_TPInit();
	info.bOn = g_NGPTP.bOn;
	info.bActive = false;
	if (pGame && pGame->GetMyPlayer() && pGame->GetMyPlayer()->GetContainer())
	{
		CPlayer *pPlayer = NULL;
		if (pGame->GetMyPlayer()->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer) && pPlayer)
			info.bActive = NGP_ThirdPersonActive(pGame, pPlayer);
	}
	info.fBack = g_NGPTP.fBack;
	info.fWantBack = g_NGPTP.fWantBack;
	info.fSide = g_NGPTP.fSide;
	info.vCam = g_NGPTP.vCam;
	info.nFrames = g_NGPTP.nFrames;
	info.bClose = g_NGPTP.bClose;
}
