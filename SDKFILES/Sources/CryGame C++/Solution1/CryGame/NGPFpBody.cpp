//////////////////////////////////////////////////////////////////////
// [NGP] First-person body. See NGPFpBody.h and
// Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 84.
//
// Calls only what CryGame already calls on the retail engine: the character
// submeshes of section 59 (NGP_DismemberAdd, ICryCharSubmesh::SetVisible /
// IsVisible / GetModel, ICryCharInstance::GetSubmesh / NumSubmeshes),
// ICryCharInstance::Draw (CPlayer::OnDraw), ICryCharModel::GetFileName,
// IEntity::SetRndFlags (CPlayer::UpdateFirstPersonView) and ICVar::Set on
// ca_NoDrawBound (a cvar of the retail CryAnimation.dll, read by
// CryCharInstance::DrawBoundObjects; set and restored around one draw as
// section 82 does with ca_LodBias).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <string.h>
#include <IEntitySystem.h>
#include <ICryAnimation.h>
#include "Game.h"
#include "XPlayer.h"
#include "ScriptObjectGame.h"
#include "NGPDismember.h"
#include "NGPKillCam.h"
#include "NGPPhotoMode.h"
#include "NGPFpBody.h"

struct SNGPFpBody
{
	bool  bOn;
	bool  bShadow;
	float fShear;
	float fCrouchShear;
	float fLadderShear;
	float fPitchStart;
	float fPitchFull;
	float fShearRate;
	int   nParts;
	char  aModel[NGP_FPBODY_MAX_PARTS][NGP_FPBODY_NAME];	// normalised (lower case, '/')
	char  aPart[NGP_FPBODY_MAX_PARTS][NGP_FPBODY_NAME];
	// The character the part was set up on: its pointer, the part's model
	// and slot; bNoPart when that character's model has no part. Only
	// compared, never used to reach the character: each update and draw
	// takes the entity's character 0 anew.
	ICryCharInstance *pChar;
	ICryCharModel    *pPartModel;
	int   nSlot;
	bool  bNoPart;
	char  szModel[NGP_FPBODY_NAME];
	int   nPart;		// index into aPart, -1 none
	int   nDraws;
	int   nVolumes;	// lamps' shadow volumes drawn in first person (CPlayer::OnDraw)
	float fShearNow;	// the shear of the last draw (it eases to the target)
	int   nShearFrame;	// renderer frame of the last draw
	const char *szWhy;
};

static SNGPFpBody g_NGPFpBody = { false, false, 0.55f, 1.0f, 0.55f, 35.0f, 85.0f, 2.0f, 0 };

// pszIn lower case with '/' into pszOut (NGP_FPBODY_NAME); false when too long.
static bool NGP_FpBodyNormalise(const char *pszIn, char *pszOut)
{
	if (!pszIn)
		return false;
	size_t n = strlen(pszIn);
	if (n >= NGP_FPBODY_NAME)
		return false;
	for (size_t i = 0; i <= n; ++i)
	{
		char c = pszIn[i];
		if (c == '\\')
			c = '/';
		else if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		pszOut[i] = c;
	}
	return true;
}

void NGP_FpBodySet(bool bOn, bool bShadow, float fShear, float fCrouchShear, float fLadderShear,
	float fPitchStart, float fPitchFull, float fShearRate)
{
	SNGPFpBody &g = g_NGPFpBody;
	g.bOn = bOn;
	g.bShadow = bShadow;
	// NaN fails the tests and becomes the low end
	g.fShear = (fShear >= 0.0f && fShear <= 2.0f) ? fShear : 0.0f;
	g.fCrouchShear = (fCrouchShear >= 0.0f && fCrouchShear <= 2.0f) ? fCrouchShear : 0.0f;
	g.fLadderShear = (fLadderShear >= 0.0f && fLadderShear <= 2.0f) ? fLadderShear : 0.0f;
	g.fPitchStart = (fPitchStart >= 0.0f && fPitchStart <= 89.0f) ? fPitchStart : 0.0f;
	g.fPitchFull = (fPitchFull > g.fPitchStart && fPitchFull <= 90.0f) ? fPitchFull : g.fPitchStart + 1.0f;
	g.fShearRate = (fShearRate > 0.0f && fShearRate <= 100.0f) ? fShearRate : 100.0f;
}

bool NGP_FpBodyPart(const char *pszModel, const char *pszPart)
{
	SNGPFpBody &g = g_NGPFpBody;
	char szModel[NGP_FPBODY_NAME];
	if (!NGP_FpBodyNormalise(pszModel, szModel) || !szModel[0])
		return false;
	if (!pszPart || !pszPart[0] || strlen(pszPart) >= NGP_FPBODY_NAME)
		return false;
	int i = 0;
	while (i < g.nParts && strcmp(g.aModel[i], szModel) != 0)
		++i;
	if (i < g.nParts && strcmp(g.aPart[i], pszPart) == 0)
		return true;	// the same entry again (every Apply): nothing to redo
	if (i == g.nParts)
	{
		if (g.nParts >= NGP_FPBODY_MAX_PARTS)
			return false;
		++g.nParts;
	}
	strcpy(g.aModel[i], szModel);
	strcpy(g.aPart[i], pszPart);
	// a new or changed entry: the character looks its model up again
	g.pChar = NULL;
	return true;
}

static ICryCharInstance *NGP_FpBodyChar(CPlayer *pPlayer)
{
	IEntity *pEnt = pPlayer->GetEntity();
	IEntityCharacter *pIChar = pEnt ? pEnt->GetCharInterface() : NULL;
	return pIChar ? pIChar->GetCharacter(0) : NULL;
}

// The part's submesh when it is on this character, else NULL.
static ICryCharSubmesh *NGP_FpBodyPartOn(ICryCharInstance *pChar)
{
	SNGPFpBody &g = g_NGPFpBody;
	if (pChar != g.pChar || g.nSlot < 1 || g.nSlot >= (int)pChar->NumSubmeshes())
		return NULL;
	ICryCharSubmesh *pPart = pChar->GetSubmesh((unsigned)g.nSlot);
	if (!pPart || pPart->GetModel() != g.pPartModel)
		return NULL;
	return pPart;
}

// The slot (from 1) of a submesh of pChar whose model is the file pszPart,
// or -1.
static int NGP_FpBodyFindPart(ICryCharInstance *pChar, const char *pszPart)
{
	char szPart[NGP_FPBODY_NAME], szHave[NGP_FPBODY_NAME];
	if (!NGP_FpBodyNormalise(pszPart, szPart))
		return -1;
	int n = (int)pChar->NumSubmeshes();
	for (int i = 1; i < n; ++i)
	{
		ICryCharSubmesh *pSub = pChar->GetSubmesh((unsigned)i);
		ICryCharModel *pModel = pSub ? pSub->GetModel() : NULL;
		if (pModel && NGP_FpBodyNormalise(pModel->GetFileName(), szHave) && strcmp(szHave, szPart) == 0)
			return i;
	}
	return -1;
}

void NGP_FpBodyUpdate(CXGame *pGame, CPlayer *pPlayer)
{
	SNGPFpBody &g = g_NGPFpBody;
	if (!pGame || !pPlayer || pGame->IsMultiplayer())
		return;
	IEntity *pEnt = pPlayer->GetEntity();
	// UpdateFirstPersonView turned them off a moment ago, every update: the
	// sun's shadow maps draw the whole body in their own pass; the lamps'
	// stencil volume CPlayer::OnDraw draws for the whole body too (the 3D
	// engine asks an entity for it only with ERF_CASTSHADOWVOLUME). Indoors
	// the player had a shadow in third person and none in first (the user,
	// 2026-11-26).
	if (g.bShadow && pPlayer->IsAlive())
		pEnt->SetRndFlags(ERF_CASTSHADOWMAPS | ERF_CASTSHADOWVOLUME, true);
	if (!g.bOn)
	{
		g.szWhy = "off";
		return;
	}
	ICryCharInstance *pChar = NGP_FpBodyChar(pPlayer);
	if (!pChar)
	{
		g.szWhy = "no character";
		return;
	}
	if (NGP_FpBodyPartOn(pChar) || (pChar == g.pChar && g.bNoPart))
		return;
	g.pChar = pChar;
	g.pPartModel = NULL;
	g.nSlot = -1;
	g.nPart = -1;
	g.bNoPart = true;
	g.szModel[0] = 0;
	ICryCharModel *pModel = pChar->GetModel();
	if (!pModel || !NGP_FpBodyNormalise(pModel->GetFileName(), g.szModel))
	{
		g.szWhy = "model without a file name";
		return;
	}
	for (int i = 0; i < g.nParts; ++i)
		if (strcmp(g.aModel[i], g.szModel) == 0)
			g.nPart = i;
	if (g.nPart < 0)
	{
		g.szWhy = "no part for the model";
		return;
	}
	// The part may be on the character already (the state was reset: a
	// changed entry): take that submesh, never a second one.
	int nSlot = NGP_FpBodyFindPart(pChar, g.aPart[g.nPart]);
	if (nSlot < 1)
		nSlot = NGP_DismemberAdd(pGame->GetSystem(), (int)pEnt->GetId(), g.aPart[g.nPart], false);
	ICryCharSubmesh *pPart = nSlot >= 1 ? pChar->GetSubmesh((unsigned)nSlot) : NULL;
	if (!pPart)
	{
		g.szWhy = "part not loaded";
		pGame->GetSystem()->GetILog()->Log("\001[NGP] FPBODY part %s not loaded for %s", g.aPart[g.nPart], g.szModel);
		return;
	}
	g.nSlot = nSlot;
	g.pPartModel = pPart->GetModel();
	g.bNoPart = false;
	pGame->GetSystem()->GetILog()->Log("\001[NGP] FPBODY part %s in slot %d of %s", g.aPart[g.nPart], nSlot, g.szModel);
}

// The shear the body should have now. Standing: 0 above fPitchStart down,
// the full shear from fPitchFull down, smooth between (a positive pitch,
// angles.x, looks down: the autotests' NGP_AT_Look(40, yaw) shows the
// ground). Crouched: fCrouchShear at every pitch, since the crouch pose's
// hips sit right under the eye already at a low pitch, where a shear that
// grows with the pitch is still about 0 and the near plane cut them.
static float NGP_FpBodyShear(CPlayer *pPlayer)
{
	SNGPFpBody &g = g_NGPFpBody;
	if (pPlayer->m_stats.crouch && !pPlayer->m_stats.onLadder)
		return g.fCrouchShear;
	float fDown = Snap_s180(pPlayer->m_vEyeAngles.x);
	float t = (fDown - g.fPitchStart) / (g.fPitchFull - g.fPitchStart);
	if (!(t > 0.0f))
		return 0.0f;
	if (t > 1.0f)
		t = 1.0f;
	t = t * t * (3.0f - 2.0f * t);
	return t * (pPlayer->m_stats.onLadder ? g.fLadderShear : g.fShear);
}

bool NGP_FpBodyDraw(CXGame *pGame, CPlayer *pPlayer, const SRendParams &rp)
{
	SNGPFpBody &g = g_NGPFpBody;
	if (!g.bOn || rp.pShadowVolumeLightSource || !pGame || !pPlayer)
		return false;
	if (!pPlayer->m_bFirstPerson || !pPlayer->IsAlive() || pPlayer->GetVehicle()
		|| pGame->m_bHideLocalPlayer || pGame->IsMultiplayer())
		return false;
	// At a mounted gun the body plays the gunner's pose round the gun, not
	// under the eye: looking up, the eye was inside the trousers (the user,
	// 2026-11-25). No legs there, as in a vehicle; the shadow stays.
	if (pPlayer->m_pMountedWeapon)
	{
		g.szWhy = "mounted gun";
		return false;
	}
	// Swimming the body lies flat, the legs behind the hips: the waist's cut
	// faces the eye at every pitch, and a move back that hides it (0.5 m,
	// measured offline) leaves no leg in view either (the user saw the cut,
	// 2026-10-31). The shadow stays.
	if (pPlayer->IsSwimming())
	{
		g.szWhy = "swimming";
		return false;
	}
	// photo mode and the kill camera move the view off the eyes
	Vec3 vCamPos, vCamAngles;
	float fFovMul;
	bool bFreeze;
	if (NGP_PhotoPhase() != 0 || NGP_ViewCamGet(vCamPos, vCamAngles, fFovMul, bFreeze))
	{
		g.szWhy = "view away from the eyes";
		return false;
	}
	ICryCharInstance *pChar = NGP_FpBodyChar(pPlayer);
	ICryCharSubmesh *pPart = pChar ? NGP_FpBodyPartOn(pChar) : NULL;
	ICryCharSubmesh *pBody = pPart ? pChar->GetSubmesh(0) : NULL;
	if (!pBody)
	{
		if (!g.bNoPart)
			g.szWhy = "no part on the character";
		return false;
	}
	// the shear eases to its target (a stance change would jump the legs);
	// a draw after a gap (first person again, a load) starts at the target
	float fTarget = NGP_FpBodyShear(pPlayer);
	int nFrame = pGame->GetSystem()->GetIRenderer()->GetFrameID();
	float fShear = fTarget;
	if (nFrame - g.nShearFrame <= 2 && nFrame >= g.nShearFrame)
	{
		float fStep = g.fShearRate * pGame->GetSystem()->GetITimer()->GetFrameTime();
		fShear = g.fShearNow;
		if (fTarget > fShear + fStep)
			fShear += fStep;
		else if (fTarget < fShear - fStep)
			fShear -= fStep;
		else
			fShear = fTarget;
	}
	g.nShearFrame = nFrame;
	// The body's matrix: its own rotation, then every point moved back along
	// the view's heading by fShear x its height above the feet (a shear: the
	// feet stay where the shadow's feet are, the waist goes behind the eye),
	// then the entity's position. A character faces its model's -Y: yaw 0
	// faces -Y, 90 faces +X. CryCharInstance::Render takes pMatrix for the
	// skin and the bound objects alike (the Matrix44 of a Matrix34 as it
	// builds its own: CreateRotationXYZ, transposed).
	float fYaw = DEG2RAD(pPlayer->m_vEyeAngles.z);
	Vec3 vBack(-sinf(fYaw), cosf(fYaw), 0.0f);
	const Vec3 &vAng = pPlayer->m_vCharacterAngles;
	Matrix34 mRot = Matrix34::CreateRotationXYZ(Ang3(DEG2RAD(vAng.x), DEG2RAD(vAng.y), DEG2RAD(vAng.z)), Vec3(0, 0, 0));
	Matrix34 mShear;
	mShear.SetIdentity();
	mShear.m02 = fShear * vBack.x;
	mShear.m12 = fShear * vBack.y;
	Matrix34 mBody = mShear * mRot;
	Vec3 vPos = pPlayer->GetEntity()->GetPos();
	mBody.m03 = vPos.x;
	mBody.m13 = vPos.y;
	mBody.m23 = vPos.z;
	Matrix44 mDraw;
	mDraw = mBody;
	mDraw = GetTransposed44(mDraw);
	SRendParams RendParams = rp;
	RendParams.vPos = vPos;
	RendParams.vAngles = vAng;
	RendParams.pMatrix = &mDraw;

	ICVar *pNoBound = pGame->GetSystem()->GetIConsole()->GetCVar("ca_NoDrawBound");
	int nNoBound = pNoBound ? pNoBound->GetIVal() : 0;
	if (pNoBound)
		pNoBound->Set(1);
	bool bBodyVisible = pBody->IsVisible();
	pBody->SetVisible(false);
	pPart->SetVisible(true);
	pChar->Draw(RendParams, RendParams.vPos);
	pPart->SetVisible(false);
	pBody->SetVisible(bBodyVisible);
	if (pNoBound)
		pNoBound->Set(nNoBound);

	g.nDraws++;
	g.fShearNow = fShear;
	g.szWhy = "";
	return true;
}

void NGP_FpBodyReset()
{
	SNGPFpBody &g = g_NGPFpBody;
	g.pChar = NULL;
	g.pPartModel = NULL;
	g.nSlot = -1;
	g.bNoPart = false;
	g.nPart = -1;
	g.szModel[0] = 0;
}

void NGP_FpBodyVolumeDrawn()
{
	g_NGPFpBody.nVolumes++;
}

void NGP_FpBodyGetInfo(SNGPFpBodyInfo &info)
{
	SNGPFpBody &g = g_NGPFpBody;
	info.bOn = g.bOn;
	info.bShadow = g.bShadow;
	info.nSlot = g.bNoPart ? -1 : g.nSlot;
	info.nDraws = g.nDraws;
	info.nVolumes = g.nVolumes;
	info.fShear = g.fShearNow;
	info.szModel = g.szModel;
	info.szPart = g.nPart >= 0 ? g.aPart[g.nPart] : "";
	info.szWhy = g.szWhy ? g.szWhy : "";
}

// [NGP] First-person body (CRYGAME_DLL_SPEC section 84).
//
//   Game:NGPFpBody(on, shadow, shear, crouch_shear, ladder_shear, pitch_start, pitch_full, shear_rate) -> 1
//     on / shadow: 1 / 0; shear, ladder_shear: metres back per metre of
//     height (0..2) at full pitch standing / on a ladder, pitch_start ..
//     pitch_full: degrees down where that shear starts and is full;
//     crouch_shear: crouched at every pitch; shear_rate: how fast it eases (a second)
//   Game:NGPFpBodyPart(model, file) -> 1 / nil (the table is full, a name too long)
//   Game:NGPFpBodyInfo() -> { on, shadow, slot, draws, volumes, shear, model, part, why }
int CScriptObjectGame::NGPFpBody(IFunctionHandler *pH)
{
	int nOn = 0, nShadow = 0;
	float fShear = 0.0f, fCrouch = 0.0f, fLadder = 0.0f, fStart = 0.0f, fFull = 0.0f, fRate = 0.0f;
	if (pH->GetParamCount() < 8)
		return pH->EndFunctionNull();
	if (!pH->GetParam(1, nOn))
		nOn = 0;
	if (!pH->GetParam(2, nShadow))
		nShadow = 0;
	pH->GetParam(3, fShear);
	pH->GetParam(4, fCrouch);
	pH->GetParam(5, fLadder);
	pH->GetParam(6, fStart);
	pH->GetParam(7, fFull);
	pH->GetParam(8, fRate);
	NGP_FpBodySet(nOn != 0, nShadow != 0, fShear, fCrouch, fLadder, fStart, fFull, fRate);
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPFpBodyPart(IFunctionHandler *pH)
{
	const char *pszModel = NULL, *pszPart = NULL;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, pszModel) || !pH->GetParam(2, pszPart))
		return pH->EndFunctionNull();
	if (!NGP_FpBodyPart(pszModel, pszPart))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPFpBodyInfo(IFunctionHandler *pH)
{
	SNGPFpBodyInfo info;
	NGP_FpBodyGetInfo(info);
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->SetValue("on", info.bOn ? 1 : 0);
	pTable->SetValue("shadow", info.bShadow ? 1 : 0);
	pTable->SetValue("slot", info.nSlot);
	pTable->SetValue("draws", info.nDraws);
	pTable->SetValue("volumes", info.nVolumes);
	pTable->SetValue("shear", info.fShear);
	pTable->SetValue("model", info.szModel);
	pTable->SetValue("part", info.szPart);
	pTable->SetValue("why", info.szWhy);
	return pH->EndFunction(*pTable);
}
