//////////////////////////////////////////////////////////////////////
// [NGP] A shot at the gun in a character's hands. See NGPHeldWeaponRay.h,
// NGPHeldWeaponRules.h and CRYGAME_DLL_SPEC.md section 116.
//
// Characters near the segment come from the physical world (living
// entities in the segment's box grown by NGP_HW_REACH m: a held gun reaches
// about a metre out of the living cylinder). The gun's frame is its bind
// bone as the character is drawn: the entity's position and, for a living
// CPlayer, m_vCharacterAngles (CPlayer::OnDraw; the bone transform of
// Game:NGPGetBoneTransform with its "drawn" argument), the bone's global
// position and axes (CryBone: the rows of its global matrix). The segment
// goes into that frame and meets the model's box, then its triangles (the
// leaf buffer's system copy, as NGP_BloodPoolReadTris reads a brush; a read
// that faults is caught and the box answers instead).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <float.h>
#include <IEntitySystem.h>
#include <ICryAnimation.h>
#include <IStatObj.h>
#include <LeafBuffer.h>
#include <VertexFormats.h>
#include "Game.h"
#include "XPlayer.h"
#include "WeaponClass.h"
#include "NGPHeldWeaponRules.h"
#include "NGPHeldWeaponRay.h"

#define NGP_HW_REACH 2.0f	// m round the segment searched for characters
#define NGP_HW_POS_HOLD 2	// CPlayer::WEAPON_POS_HOLD (a protected enumerator; XPlayer.h)

// The segment o + t * d (the gun's frame) against the model's triangles:
// 1 with the nearest t and its normal (facing the shot), 0 when it meets
// none, -1 when the mesh cannot be read. No C++ objects in here (__try).
static int NGP_HWMeshHit(IStatObj *pObj, const float o[3], const float d[3], float &tBest, float n[3])
{
	int nRes = 0;
	__try
	{
		CLeafBuffer *pLB = pObj->GetLeafBuffer();
		if (!pLB)
			return -1;
		CLeafBuffer *pVC = pLB->GetVertexContainer();
		if (!pVC || !pVC->m_pSecVertBuffer || pVC->m_SecVertCount <= 0 || pVC->m_SecVertCount > 65536)
			return -1;
		int nFmt = pVC->m_pSecVertBuffer->m_vertexformat;
		if (nFmt < 0 || nFmt >= VERTEX_FORMAT_NUMS)
			return -1;
		int nStride = 0;
		byte *pPos = pLB->GetPosPtr(nStride, 0, true);
		int nInds = 0;
		ushort *pInds = pLB->GetIndices(&nInds);
		if (!pPos || nStride < 12 || !pInds || nInds < 3)
			return -1;
		int nVerts = pVC->m_SecVertCount;
		for (int i = 0; i + 2 < nInds; i += 3)
		{
			int k0 = pInds[i];
			int k1 = pInds[i + 1];
			int k2 = pInds[i + 2];
			if (k0 >= nVerts || k1 >= nVerts || k2 >= nVerts)
				continue;
			const float *a = (const float *)(pPos + k0 * nStride);
			const float *b = (const float *)(pPos + k1 * nStride);
			const float *c = (const float *)(pPos + k2 * nStride);
			float t = 0.0f;
			if (!NGP_HWRayTri(o, d, a, b, c, t))
				continue;
			if (nRes && t >= tBest)
				continue;
			float nn[3];
			if (!NGP_HWTriNormal(a, b, c, d, nn))
				continue;
			tBest = t;
			n[0] = nn[0];
			n[1] = nn[1];
			n[2] = nn[2];
			nRes = 1;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return -1;
	}
	return nRes;
}

// The gun pPlayer holds as drawn: its model and its frame (origin and
// orthonormal axes in the world). 0 when there is none to hit.
static int NGP_HWHeldGun(IEntity *pEnt, CPlayer *pPlayer, IStatObj *&pObj, float org[3], float ax[3], float ay[3],
	float az[3])
{
	if (!pPlayer->IsAlive() || pPlayer->GetVehicle())
		return 0;
	if (pPlayer->GetSelectedWeaponId() == -1 || (int)pPlayer->m_weaponPositionState != NGP_HW_POS_HOLD)
		return 0;
	CWeaponClass *pWeapon = pPlayer->GetSelectedWeapon();
	if (!pWeapon)
		return 0;
	// drawn: DrawThirdPersonWeapon(0) and a holster detach it
	WeaponInfo &wi = pPlayer->GetWeaponInfo();
	if (!wi.hBindInfo)
		return 0;
	pObj = pWeapon->GetObject();
	const string &sBone = pWeapon->GetBindBone();
	if (!pObj || sBone.empty())
		return 0;
	IEntityCharacter *pIChar = pEnt->GetCharInterface();
	ICryCharInstance *pChar = pIChar ? pIChar->GetCharacter(PLAYER_MODEL_IDX) : NULL;
	if (!pChar)
		return 0;
	ICryBone *pBone = pChar->GetBoneByName(sBone.c_str());
	if (!pBone)
		return 0;

	Vec3 charPos = pEnt->GetPos();
	Vec3 charAng = pPlayer->m_vCharacterAngles;
	Matrix44 charM = Matrix34::CreateRotationXYZ(Deg2Rad(charAng), charPos);
	charM = GetTransposed44(charM);
	Vec3 o = charM.TransformPointOLD(pBone->GetBonePosition());
	Matrix33 charR;
	charR.SetRotationXYZ(Deg2Rad(charAng));
	Vec3 axes[3] = { pBone->GetBoneAxis('x'), pBone->GetBoneAxis('y'), pBone->GetBoneAxis('z') };
	float *out[3] = { ax, ay, az };
	for (int i = 0; i < 3; i++)
	{
		const Vec3 &v = axes[i];
		out[i][0] = charR(0, 0) * v.x + charR(0, 1) * v.y + charR(0, 2) * v.z;
		out[i][1] = charR(1, 0) * v.x + charR(1, 1) * v.y + charR(1, 2) * v.z;
		out[i][2] = charR(2, 0) * v.x + charR(2, 1) * v.y + charR(2, 2) * v.z;
	}
	if (!NGP_HWOrtho(ax, ay, az))
		return 0;
	org[0] = o.x;
	org[1] = o.y;
	org[2] = o.z;
	return 1;
}

int NGP_RayHeldWeapon(IEntitySystem *pEntSys, IPhysicalWorld *pWorld, const Vec3 &from, const Vec3 &step,
	int nSkipId, float fPad, int bMesh, SNGPHeldWeaponHit &out)
{
	if (!pEntSys || !pWorld)
		return 0;
	float len = step.len();
	if (!_finite(len) || len < 1e-4f)
		return 0;
	float pa[3] = { from.x, from.y, from.z };
	float pb[3] = { from.x + step.x, from.y + step.y, from.z + step.z };
	float lo[3], hi[3];
	for (int k = 0; k < 3; k++)
	{
		lo[k] = (pa[k] < pb[k] ? pa[k] : pb[k]) - NGP_HW_REACH;
		hi[k] = (pa[k] > pb[k] ? pa[k] : pb[k]) + NGP_HW_REACH;
	}
	IPhysicalEntity **pList = NULL;
	int n = pWorld->GetEntitiesInBox(vectorf(lo[0], lo[1], lo[2]), vectorf(hi[0], hi[1], hi[2]), pList, ent_living);
	if (n <= 0 || !pList)
		return 0;

	float tBest = 2.0f;
	float wFrom[3] = { from.x, from.y, from.z };
	float wStep[3] = { step.x, step.y, step.z };
	for (int i = 0; i < n; i++)
	{
		IEntity *pEnt = pList[i] ? (IEntity *)pList[i]->GetForeignData(OT_ENTITY) : NULL;
		if (!pEnt || pEnt->IsGarbage() || (int)pEnt->GetId() == nSkipId)
			continue;
		IEntityContainer *pCnt = pEnt->GetContainer();
		CPlayer *pPlayer = NULL;
		if (!pCnt || !pCnt->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer) || !pPlayer)
			continue;
		IStatObj *pObj = NULL;
		float org[3], ax[3], ay[3], az[3];
		if (!NGP_HWHeldGun(pEnt, pPlayer, pObj, org, ax, ay, az))
			continue;
		float o[3], d[3];
		NGP_HWPointToLocal(wFrom, org, ax, ay, az, o);
		NGP_HWDirToLocal(wStep, ax, ay, az, d);
		Vec3 vLo = pObj->GetBoxMin();
		Vec3 vHi = pObj->GetBoxMax();
		float lo3[3] = { vLo.x, vLo.y, vLo.z };
		float hi3[3] = { vHi.x, vHi.y, vHi.z };
		float t = 0.0f;
		int nAxis = -1;
		int nSide = 0;
		// the mesh decides: the box is only its first test (1 cm round it for float error)
		if (!NGP_HWRayBox(o, d, lo3, hi3, bMesh ? 0.01f : fPad, t, nAxis, nSide) || t >= tBest)
			continue;
		float nLocal[3] = { 0.0f, 0.0f, 0.0f };
		int nMesh = 0;
		if (bMesh)
		{
			float tm = 0.0f;
			int r = NGP_HWMeshHit(pObj, o, d, tm, nLocal);
			if (r == 0 || (r == 1 && tm >= tBest))
				continue;
			if (r == 1)
			{
				t = tm;
				nMesh = 1;
			}
		}
		if (!nMesh)
		{
			// the box's face it enters by; starting inside: against the shot
			if (nAxis >= 0)
				nLocal[nAxis] = (float)nSide;
			else
			{
				nLocal[0] = -d[0];
				nLocal[1] = -d[1];
				nLocal[2] = -d[2];
				NGP_HWNormalize(nLocal);
			}
		}
		float nWorld[3];
		NGP_HWDirToWorld(nLocal, ax, ay, az, nWorld);
		tBest = t;
		out.nEntityId = (int)pEnt->GetId();
		out.vPos = from + step * t;
		out.vNormal = Vec3(nWorld[0], nWorld[1], nWorld[2]);
		out.fDist = t * len;
		out.nMesh = nMesh;
	}
	return tBest <= 1.0f ? 1 : 0;
}
