//////////////////////////////////////////////////////////////////////
// [NGP] Kill camera. See NGPKillCam.h and
// Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 76.
//
// Calls only CCamera's inline members (Cry_Camera.h), IEntity::DrawCharacter,
// CPlayer::SetViewMode and the m_bFirstPerson flag, which CXGame::SetViewMode
// and CSpectator already use on the local player.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <IEntitySystem.h>
#include "Game.h"
#include "XPlayer.h"
#include "NGPKillCam.h"

#define NGP_VIEWCAM_FOVMUL_MIN 0.05f
#define NGP_VIEWCAM_FOVMUL_MAX 2.0f

struct SNGPViewCam
{
	bool  bOn;
	bool  bFreeze;
	Vec3  vPos;
	Vec3  vAngles;
	float fFovMul;
	int   nAge;		// client updates since the last NGP_ViewCamSet
	bool  bCutscene;	// the last apply found a TrackView camera holding the view
};

static SNGPViewCam g_NGPViewCam = { false, false, Vec3(0, 0, 0), Vec3(0, 0, 0), 1.0f, 0, false };
// The entity this module put in third person (0 = none).
static EntityId g_nNGPThirdEntity = 0;

void NGP_ViewCamSet(const Vec3 &vPos, const Vec3 &vAngles, float fFovMul, bool bFreeze)
{
	// NaN fails both tests and becomes 1
	if (!(fFovMul >= NGP_VIEWCAM_FOVMUL_MIN))
		fFovMul = (fFovMul > 0.0f) ? NGP_VIEWCAM_FOVMUL_MIN : 1.0f;
	if (fFovMul > NGP_VIEWCAM_FOVMUL_MAX)
		fFovMul = NGP_VIEWCAM_FOVMUL_MAX;
	g_NGPViewCam.bOn = true;
	g_NGPViewCam.bFreeze = bFreeze;
	g_NGPViewCam.vPos = vPos;
	g_NGPViewCam.vAngles = vAngles;
	g_NGPViewCam.fFovMul = fFovMul;
	g_NGPViewCam.nAge = 0;
}

void NGP_ViewCamClear()
{
	g_NGPViewCam.bOn = false;
	g_NGPViewCam.bFreeze = false;
	g_NGPViewCam.nAge = 0;
	g_NGPViewCam.bCutscene = false;
}

bool NGP_ViewCamGet(Vec3 &vPos, Vec3 &vAngles, float &fFovMul, bool &bFreeze)
{
	if (!g_NGPViewCam.bOn)
		return false;
	vPos = g_NGPViewCam.vPos;
	vAngles = g_NGPViewCam.vAngles;
	fFovMul = g_NGPViewCam.fFovMul;
	bFreeze = g_NGPViewCam.bFreeze;
	return true;
}

bool NGP_ViewCamInputFrozen()
{
	return g_NGPViewCam.bOn && g_NGPViewCam.bFreeze;
}

bool NGP_ViewCamCutscene()
{
	return g_NGPViewCam.bOn && g_NGPViewCam.bCutscene;
}

bool NGP_ViewCamApply(CXGame *pGame, CCamera &cam, bool bCutscene)
{
	if (!g_NGPViewCam.bOn)
		return false;
	g_NGPViewCam.nAge++;
	if (g_NGPViewCam.nAge > NGP_VIEWCAM_STALE_UPDATES)
	{
		NGP_ViewCamReset(pGame, "not set again by Lua");
		return false;
	}
	g_NGPViewCam.bCutscene = bCutscene;
	if (bCutscene)
		return false;
	cam.SetPos(g_NGPViewCam.vPos);
	cam.SetAngle(g_NGPViewCam.vAngles);
	cam.SetFov(cam.GetFov() * g_NGPViewCam.fFovMul);
	cam.Update();
	return true;
}

// The local player's container, or NULL.
static CPlayer *NGP_KillCamPlayer(CXGame *pGame)
{
	if (!pGame)
		return NULL;
	IEntity *pEnt = pGame->GetMyPlayer();
	if (!pEnt || !pEnt->GetContainer())
		return NULL;
	CPlayer *pPlayer = NULL;
	if (!pEnt->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer))
		return NULL;
	return pPlayer;
}

// CXGame::SetViewMode without its gates: the flag first, the character
// drawn always (CPlayer::OnDraw draws the mounted weapons), then the
// player's own switch (DrawCharacter 1 / 0 of slot 0).
static void NGP_KillCamViewMode(CPlayer *pPlayer, bool bThird)
{
	pPlayer->m_bFirstPerson = !bThird;
	pPlayer->GetEntity()->DrawCharacter(0, ETY_DRAW_NORMAL);
	pPlayer->SetViewMode(bThird);
}

int NGP_SetPlayerThirdPerson(CXGame *pGame, bool bThird)
{
	CPlayer *pPlayer = NGP_KillCamPlayer(pGame);
	if (!pPlayer)
		return 0;
	EntityId nId = pPlayer->GetEntity()->GetId();
	if (bThird)
	{
		if (!pPlayer->m_bFirstPerson)
			return 1;	// already in third person: not ours to undo
		NGP_KillCamViewMode(pPlayer, true);
		g_nNGPThirdEntity = nId;
		return 1;
	}
	if (g_nNGPThirdEntity != nId)
		return 1;	// not switched here
	g_nNGPThirdEntity = 0;
	NGP_KillCamViewMode(pPlayer, false);
	return 1;
}

bool NGP_KillCamPlayerEye(CXGame *pGame, Vec3 &vPos, Vec3 &vAngles)
{
	CPlayer *pPlayer = NGP_KillCamPlayer(pGame);
	if (!pPlayer)
		return false;
	vPos = pPlayer->m_vEyePos;
	vAngles = pPlayer->m_vEyeAngles;
	return true;
}

void NGP_ViewCamReset(CXGame *pGame, const char *szWhy)
{
	bool bAny = g_NGPViewCam.bOn || g_nNGPThirdEntity != 0;
	NGP_ViewCamClear();
	if (g_nNGPThirdEntity != 0)
	{
		CPlayer *pPlayer = NGP_KillCamPlayer(pGame);
		if (pPlayer && pPlayer->GetEntity()->GetId() == g_nNGPThirdEntity)
			NGP_KillCamViewMode(pPlayer, false);
		g_nNGPThirdEntity = 0;
	}
	if (bAny && pGame && pGame->GetSystem())
		pGame->GetSystem()->GetILog()->Log("\001[NGP] KILLCAM reset: %s", szWhy ? szWhy : "");
}
