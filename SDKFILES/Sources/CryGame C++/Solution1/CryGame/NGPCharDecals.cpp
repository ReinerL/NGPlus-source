//////////////////////////////////////////////////////////////////////
// [NGP] Character decals that survive dismemberment. See NGPCharDecals.h
// and Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 100.
//
// Retail CryAnimation.dll (dumpbin, 2026-11-10): the CryModelSubmesh vtable
// is at 0x31562960 and holds the header's ICryCharSubmesh slots: 1 IsVisible
// 0x31546E48 (flags +0xA0 & 1), 2 SetVisible 0x31546E2E, 3 GetModel
// 0x31546E92, 11 AddDecal 0x315485CF (makes the CryCharDecalManager at
// +0x28 on the first call: the ctor 0x3153CB29 loads "DecalCharacter";
// pushes the 0x48-byte CryEngineDecalInfo), 12 ClearDecals 0x315485C2,
// 13 getLeafBufferMaterials 0x31546E9C, 14 SetShaderTemplateName
// 0x315471A6. CryEngineDecalInfo as compiled here is 0x48 bytes (asserted).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <map>
#include <vector>
#include <IEntitySystem.h>
#include <ICryAnimation.h>
#include <I3DEngine.h>
#include <IConsole.h>
#include <CryEngineDecalInfo.h>
#include <physinterface.h>
#include "NGPCharDecals.h"
#include "NGPEnginePatch.h"	// the decals' growth speed (section 113)

typedef char NGP_AssertDecalInfo[(sizeof(CryEngineDecalInfo) == 0x48) ? 1 : -1];

#define NGP_CHARDECAL_MAX 64		// records kept a body, the oldest dropped first

// A decal in the frame of the bone nearest to it when it was laid.
struct SNGPCharDecalRec
{
	int nBone;
	Vec3 vPos;		// in the bone's frame, m
	Vec3 vDir;		// the hit direction in the bone's frame
	float fSize;	// as laid (random size applied)
	float fAngle;
	INT_PTR nTid;
};

struct SNGPCharDecalSet
{
	ICryCharInstance *pChar;	// the character the records belong to
	std::vector<SNGPCharDecalRec> recs;
};

typedef std::map<int, SNGPCharDecalSet> NGPCharDecalMap;
static NGPCharDecalMap s_Decals;

static IEntity *NGP_CDEntity(ISystem *pSystem, int nEntityId)
{
	if (!pSystem || !pSystem->GetIEntitySystem() || nEntityId <= 0)
		return NULL;
	return pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
}

static ICryCharInstance *NGP_CDChar(IEntity *pEnt)
{
	IEntityCharacter *pIChar = pEnt ? pEnt->GetCharInterface() : NULL;
	return pIChar ? pIChar->GetCharacter(0) : NULL;
}

static float NGP_CDCVar(ISystem *pSystem, const char *pszName, float fDefault)
{
	IConsole *pConsole = pSystem->GetIConsole();
	ICVar *pVar = pConsole ? pConsole->GetCVar(pszName) : NULL;
	return pVar ? pVar->GetFVal() : fDefault;
}

// The frame of bone nBone in the model's space: origin and orthonormal axes
// (as Game:NGPGetBoneTransform builds them: GetBoneAxis can carry a little
// skew from blending).
static bool NGP_CDBoneFrame(ICryCharInstance *pChar, int nBone, Vec3 &o, Vec3 ax[3])
{
	ICryCharModel *pModel = pChar->GetModel();
	if (!pModel || nBone < 0 || nBone >= pModel->NumBones())
		return false;
	const char *pszName = pModel->GetBoneName(nBone);
	ICryBone *pBone = (pszName && pszName[0]) ? pChar->GetBoneByName(pszName) : NULL;
	if (!pBone)
		return false;
	o = pBone->GetBonePosition();
	Vec3 x = pBone->GetBoneAxis('x');
	Vec3 y = pBone->GetBoneAxis('y');
	Vec3 z0 = pBone->GetBoneAxis('z');
	float lx = x.Length();
	if (lx < 1e-6f)
		return false;
	x = x / lx;
	y = y - x * (x * y);
	float ly = y.Length();
	if (ly < 1e-6f)
		return false;
	y = y / ly;
	Vec3 z = x ^ y;
	if (z * z0 < 0.0f)
		z = -z;
	ax[0] = x;
	ax[1] = y;
	ax[2] = z;
	return true;
}

static Vec3 NGP_CDToFrame(const Vec3 ax[3], const Vec3 &v)
{
	return Vec3(ax[0] * v, ax[1] * v, ax[2] * v);
}

static Vec3 NGP_CDFromFrame(const Vec3 ax[3], const Vec3 &v)
{
	return ax[0] * v.x + ax[1] * v.y + ax[2] * v.z;
}

// The records of nEntityId for character pChar; a set of another character
// (an id taken again, the character loaded anew) is dropped.
static SNGPCharDecalSet &NGP_CDSet(int nEntityId, ICryCharInstance *pChar)
{
	SNGPCharDecalSet &set = s_Decals[nEntityId];
	if (set.pChar != pChar)
	{
		set.pChar = pChar;
		set.recs.clear();
	}
	return set;
}

// Drops the sets of entities that are gone (every so many new sets).
static void NGP_CDPrune(ISystem *pSystem)
{
	static unsigned s_nAdds = 0;
	if ((++s_nAdds & 63) != 0)
		return;
	for (NGPCharDecalMap::iterator it = s_Decals.begin(); it != s_Decals.end();)
	{
		IEntity *pEnt = NGP_CDEntity(pSystem, it->first);
		if (!pEnt || NGP_CDChar(pEnt) != it->second.pChar)
			s_Decals.erase(it++);
		else
			++it;
	}
}

// Adds decal (in the model's space) to every visible submesh of pChar from
// slot nFirst on. The number of submeshes it went to.
static int NGP_CDAddToSubmeshes(ICryCharInstance *pChar, const CryEngineDecalInfo &decal, int nFirst)
{
	int nAdded = 0;
	int n = (int)pChar->NumSubmeshes();
	for (int i = nFirst; i < n; ++i)
	{
		ICryCharSubmesh *pSub = pChar->GetSubmesh(i);
		if (!pSub || !pSub->IsVisible())
			continue;
		CryEngineDecalInfo copy = decal;
		pSub->AddDecal(copy);
		++nAdded;
	}
	return nAdded;
}

static void NGP_CDRecord(SNGPCharDecalSet &set, const SNGPCharDecalRec &rec)
{
	if (set.recs.size() >= NGP_CHARDECAL_MAX)
		set.recs.erase(set.recs.begin());
	set.recs.push_back(rec);
}

// The record of decal (model space) on pChar: in the frame of its nearest
// bone. False when the model has no bone with a frame.
static bool NGP_CDMakeRec(ICryCharInstance *pChar, const CryEngineDecalInfo &decal, SNGPCharDecalRec &rec)
{
	ICryCharModel *pModel = pChar->GetModel();
	if (!pModel)
		return false;
	int nBest = -1;
	float fBest = 0.0f;
	Vec3 oBest, axBest[3];
	for (int b = 0; b < pModel->NumBones(); ++b)
	{
		Vec3 o, ax[3];
		if (!NGP_CDBoneFrame(pChar, b, o, ax))
			continue;
		float d = (decal.vPos - o).len2();
		if (nBest < 0 || d < fBest)
		{
			nBest = b;
			fBest = d;
			oBest = o;
			axBest[0] = ax[0];
			axBest[1] = ax[1];
			axBest[2] = ax[2];
		}
	}
	if (nBest < 0)
		return false;
	rec.nBone = nBest;
	rec.vPos = NGP_CDToFrame(axBest, decal.vPos - oBest);
	rec.vDir = NGP_CDToFrame(axBest, decal.vHitDirection);
	rec.fSize = decal.fSize;
	rec.fAngle = decal.fAngle;
	rec.nTid = decal.nTid;
	return true;
}

// The decal of rec on pChar now (model space). False when its bone has no frame.
static bool NGP_CDFromRec(ICryCharInstance *pChar, const SNGPCharDecalRec &rec, IEntity *pOwner, CryEngineDecalInfo &decal)
{
	Vec3 o, ax[3];
	if (!NGP_CDBoneFrame(pChar, rec.nBone, o, ax))
		return false;
	decal = CryEngineDecalInfo();
	decal.pDecalOwner = pOwner;
	decal.vPos = o + NGP_CDFromFrame(ax, rec.vPos);
	decal.vHitDirection = NGP_CDFromFrame(ax, rec.vDir);
	decal.vNormal = -decal.vHitDirection;
	decal.fSize = rec.fSize;
	decal.fAngle = rec.fAngle;
	decal.nTid = rec.nTid;
	decal.fLifeTime = 0.0f;
	return true;
}

int NGP_CharDecalLay(ISystem *pSystem, int nEntityId, const SNGPCharDecal &d)
{
	IEntity *pEnt = NGP_CDEntity(pSystem, nEntityId);
	ICryCharInstance *pChar = NGP_CDChar(pEnt);
	if (!pChar)
		return -1;
	// C3DEngine::CreateDecal, CryCharInstance::CreateDecal
	if (NGP_CDCVar(pSystem, "e_decals", 1.0f) == 0.0f || NGP_CDCVar(pSystem, "ca_EnableDecals", 1.0f) == 0.0f
		|| d.fSize <= 0.001f)
		return 0;
	// world -> the character's frame as C3DEngine::CreateDecal takes it
	Vec3 vAngles = pEnt->GetAngles();
	Matrix44 matCharacter;
	matCharacter.SetIdentity();
	matCharacter = matCharacter * Matrix33::CreateRotationX(DEG2RAD(-vAngles.x));
	matCharacter = matCharacter * Matrix33::CreateRotationY(DEG2RAD(+vAngles.y));
	matCharacter = matCharacter * Matrix33::CreateRotationZ(DEG2RAD(-vAngles.z));
	matCharacter.SetTranslationOLD(pEnt->GetPos());
	Matrix44 matInv = GetInverted44(matCharacter);

	CryEngineDecalInfo decal;
	decal.pDecalOwner = pEnt;
	decal.vPos = matInv.TransformPointOLD(Vec3(d.fPos[0], d.fPos[1], d.fPos[2]));
	decal.vHitDirection = matInv.TransformVectorOLD(Vec3(d.fDir[0], d.fDir[1], d.fDir[2]));
	decal.vNormal = -decal.vHitDirection;
	decal.nTid = d.nTid;
	decal.fSize = d.fSize * NGP_CDCVar(pSystem, "ca_DecalSizeMultiplier", 1.0f)
		* float(0.4 + (rand() & 0x7F) * 0.001953125);
	decal.fAngle = (rand() & 0xFF) * float(2 * gf_PI / 256.0f);

	NGP_CDAddToSubmeshes(pChar, decal, 0);
	SNGPCharDecalRec rec;
	if (NGP_CDMakeRec(pChar, decal, rec))
	{
		NGP_CDPrune(pSystem);
		NGP_CDRecord(NGP_CDSet(nEntityId, pChar), rec);
	}
	return 1;
}

int NGP_CharDecalReplay(ISystem *pSystem, int nEntityId)
{
	IEntity *pEnt = NGP_CDEntity(pSystem, nEntityId);
	ICryCharInstance *pChar = NGP_CDChar(pEnt);
	NGPCharDecalMap::iterator it = s_Decals.find(nEntityId);
	if (!pChar || it == s_Decals.end() || it->second.pChar != pChar)
		return 0;
	int nLaid = 0;
	const std::vector<SNGPCharDecalRec> &recs = it->second.recs;
	for (size_t i = 0; i < recs.size(); ++i)
	{
		CryEngineDecalInfo decal;
		if (NGP_CDFromRec(pChar, recs[i], pEnt, decal) && NGP_CDAddToSubmeshes(pChar, decal, 1) > 0)
			++nLaid;
	}
	return nLaid;
}

int NGP_CharDecalCopy(ISystem *pSystem, int nFromId, int nToId, const char *pszBones)
{
	IEntity *pFrom = NGP_CDEntity(pSystem, nFromId);
	IEntity *pTo = NGP_CDEntity(pSystem, nToId);
	ICryCharInstance *pFromChar = NGP_CDChar(pFrom);
	ICryCharInstance *pToChar = NGP_CDChar(pTo);
	NGPCharDecalMap::iterator it = s_Decals.find(nFromId);
	if (!pFromChar || !pToChar || !pszBones || it == s_Decals.end() || it->second.pChar != pFromChar)
		return 0;
	ICryCharModel *pModel = pFromChar->GetModel();
	if (!pModel)
		return 0;
	// the bone indices named in pszBones
	std::vector<int> bones;
	const char *p = pszBones;
	while (*p)
	{
		const char *e = p;
		while (*e && *e != ';')
			++e;
		char szName[64];
		size_t n = (size_t)(e - p);
		if (n > 0 && n < sizeof(szName))
		{
			memcpy(szName, p, n);
			szName[n] = 0;
			int b = pModel->GetBoneByName(szName);
			if (b >= 0)
				bones.push_back(b);
		}
		p = *e ? e + 1 : e;
	}
	// copied first: NGP_CDSet of the target may be the same map node
	std::vector<SNGPCharDecalRec> recs = it->second.recs;
	SNGPCharDecalSet &to = NGP_CDSet(nToId, pToChar);
	int nLaid = 0;
	for (size_t i = 0; i < recs.size(); ++i)
	{
		bool bIn = false;
		for (size_t k = 0; k < bones.size() && !bIn; ++k)
			bIn = bones[k] == recs[i].nBone;
		if (!bIn)
			continue;
		CryEngineDecalInfo decal;
		if (!NGP_CDFromRec(pToChar, recs[i], pTo, decal))
			continue;
		if (NGP_CDAddToSubmeshes(pToChar, decal, 0) > 0)
			++nLaid;
		NGP_CDRecord(to, recs[i]);
	}
	return nLaid;
}

void NGP_CharDecalForget(ISystem *pSystem, int nEntityId, bool bClear)
{
	s_Decals.erase(nEntityId);
	if (!bClear)
		return;
	ICryCharInstance *pChar = NGP_CDChar(NGP_CDEntity(pSystem, nEntityId));
	if (!pChar)
		return;
	int n = (int)pChar->NumSubmeshes();
	for (int i = 0; i < n; ++i)
	{
		ICryCharSubmesh *pSub = pChar->GetSubmesh(i);
		if (pSub)
			pSub->ClearDecals();
	}
}

void NGP_CharDecalForgetAll()
{
	s_Decals.clear();
}

int NGP_CharDecalCount(ISystem *pSystem, int nEntityId)
{
	ICryCharInstance *pChar = NGP_CDChar(NGP_CDEntity(pSystem, nEntityId));
	NGPCharDecalMap::const_iterator it = s_Decals.find(nEntityId);
	if (!pChar || it == s_Decals.end() || it->second.pChar != pChar)
		return -1;
	return (int)it->second.recs.size();
}

// Rotation (unit quaternion) of the orthonormal axes ax (columns).
static quaternionf NGP_CDQuat(const Vec3 ax[3])
{
	Matrix33 m;
	for (int r = 0; r < 3; ++r)
	{
		m(r, 0) = ax[0][r];
		m(r, 1) = ax[1][r];
		m(r, 2) = ax[2][r];
	}
	quaternionf q(m);
	return GetNormalized(q);
}

bool NGP_CharBoneFrame(ISystem *pSystem, int nEntityId, const char *pszBone, float fPos[3], float fQ[4])
{
	ICryCharInstance *pChar = NGP_CDChar(NGP_CDEntity(pSystem, nEntityId));
	if (!pChar || !pChar->GetModel() || !pszBone)
		return false;
	Vec3 o, ax[3];
	if (!NGP_CDBoneFrame(pChar, pChar->GetModel()->GetBoneByName(pszBone), o, ax))
		return false;
	quaternionf q = NGP_CDQuat(ax);
	fPos[0] = o.x;
	fPos[1] = o.y;
	fPos[2] = o.z;
	fQ[0] = q.v.x;
	fQ[1] = q.v.y;
	fQ[2] = q.v.z;
	fQ[3] = q.w;
	return true;
}

// Angles (degrees) the entity system turns with Rz * Ry * Rx
// (CEntity::CreateRigidBody, its object slots) for rotation matrix m.
static Vec3 NGP_CDAngles(const Matrix33 &m)
{
	float sy = -m(2, 0);
	if (sy > 1.0f) sy = 1.0f;
	if (sy < -1.0f) sy = -1.0f;
	float ay = asinf(sy);
	float ax, az;
	if (fabsf(sy) < 0.9999f)
	{
		ax = atan2f(m(2, 1), m(2, 2));
		az = atan2f(m(1, 0), m(0, 0));
	}
	else
	{
		ax = atan2f(-m(1, 2), m(1, 1));
		az = 0.0f;
	}
	return Vec3(RAD2DEG(ax), RAD2DEG(ay), RAD2DEG(az));
}

bool NGP_CharPlaceByBone(ISystem *pSystem, int nEntityId, const char *pszBone, int nSlot,
	const float fPos[3], const float fQ[4])
{
	IEntity *pEnt = NGP_CDEntity(pSystem, nEntityId);
	ICryCharInstance *pChar = NGP_CDChar(pEnt);
	if (!pChar || !pChar->GetModel() || !pszBone)
		return false;
	Vec3 o, ax[3];
	if (!NGP_CDBoneFrame(pChar, pChar->GetModel()->GetBoneByName(pszBone), o, ax))
		return false;
	quaternionf qb = NGP_CDQuat(ax);
	quaternionf qp(fQ[3], fQ[0], fQ[1], fQ[2]);
	qp = GetNormalized(qp);
	// entity * bone = part: E = P * B^-1
	quaternionf qe = GetNormalized(qp * !qb);
	Vec3 pe = Vec3(fPos[0], fPos[1], fPos[2]) - qe * o;
	if (nSlot >= 0)
	{
		// never updated (CEntity::Update gates the character's Update and
		// UpdateCharacterPhysicsAndIK on CS_FLAG_UPDATE): the latter syncs
		// the bones with the entity's physics, which for a rigid body has no
		// part per bone, and left every bone at the origin (gore_marks,
		// 2026-11-10). The piece keeps its bind pose; WeaponClass.cpp clears
		// and sets the flag through the same calls.
		pChar->SetFlags(pChar->GetFlags() & ~CS_FLAG_UPDATE);
		pEnt->SetObjectPos((unsigned)nSlot, o);
		pEnt->SetObjectAngles((unsigned)nSlot, NGP_CDAngles(Matrix33(qb)));
	}
	pEnt->SetAngles(NGP_CDAngles(Matrix33(qe)));
	pEnt->SetPos(pe);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (pPhys)
	{
		pe_params_pos pp;
		pp.pos = pe;
		pp.q = qe;
		pPhys->SetParams(&pp);
	}
	return true;
}

//////////////////////////////////////////////////////////////////////
// A burst (see NGPCharDecals.h).
//////////////////////////////////////////////////////////////////////

static bool s_bNGPBurst = false;
static DWORD s_nNGPBurstEnd = 0;        // GetTickCount at its end
static int s_nNGPBurstPierce = 1;       // ca_PerforatingDecals before it

static ICVar *NGP_CDPierceVar(ISystem *pSystem)
{
	IConsole *pConsole = pSystem ? pSystem->GetIConsole() : NULL;
	return pConsole ? pConsole->GetCVar("ca_PerforatingDecals") : NULL;
}

bool NGP_CharDecalBurst(ISystem *pSystem, float fSeconds, float fSpeed)
{
	if (!(fSeconds > 0.0f) || !(fSpeed > 0.0f))
		return false;
	if (fSeconds > 10.0f)
		fSeconds = 10.0f;
	ICVar *pPierce = NGP_CDPierceVar(pSystem);
	DWORD nEnd = GetTickCount() + (DWORD)(fSeconds * 1000.0f);
	if (!s_bNGPBurst)
	{
		s_bNGPBurst = true;
		s_nNGPBurstPierce = pPierce ? pPierce->GetIVal() : 1;
		s_nNGPBurstEnd = nEnd;
	}
	else if ((int)(nEnd - s_nNGPBurstEnd) > 0)
		s_nNGPBurstEnd = nEnd;
	if (pPierce)
		pPierce->Set(0);
	return NGP_SetCharDecalGrowSpeed(fSpeed);
}

void NGP_CharDecalUpdate(ISystem *pSystem)
{
	if (!s_bNGPBurst || (int)(GetTickCount() - s_nNGPBurstEnd) < 0)
		return;
	s_bNGPBurst = false;
	NGP_SetCharDecalGrowSpeed(0.0f);
	// only what the burst set: a value given meanwhile (the console) stays
	ICVar *pPierce = NGP_CDPierceVar(pSystem);
	if (pPierce && pPierce->GetIVal() == 0)
		pPierce->Set(s_nNGPBurstPierce);
}
