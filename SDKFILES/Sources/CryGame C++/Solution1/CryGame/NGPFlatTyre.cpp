//////////////////////////////////////////////////////////////////////
// [NGP] Flat tyres that turn (TYRES_SPEC.md "The look", CRYGAME_DLL_SPEC.md
// section 119). See NGPFlatTyre.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <float.h>
#include <ctype.h>
#include <string.h>
#include <vector>
#include <IEntitySystem.h>
#include <I3DEngine.h>
#include <IRenderer.h>
#include <LeafBuffer.h>
#include <VertexFormats.h>
#include <IStatObj.h>
#include "NGPFlatTyreMath.h"
#include "NGPFlatTyre.h"

struct SNGPFlatTyre
{
	int nEntity;
	IEntity *pEntity;		// the vehicle seen at the call (an id of another level is another entity)
	int nRealSlot;			// the wheel's slot: the physics' part id
	int nWheel;				// the wheel's index among the physics' wheels (-1: not known)
	int nSlot;				// the slot of the tyre's own object
	float fShare;
	float fGroundRate;		// 1/s: how fast the shape turns to a new ground
	float fLoadRate;		// 1/s: how fast it squashes on touching the ground and rounds off it
	float afDownW[3];		// the eased down (world): the ground's, else the car's
	bool bDownSet;
	float fLoad;			// 0 round (off the ground) .. 1 squashed (on it)
	bool bContact;			// the physics' contact of the wheel in the last frame
	bool bGround;			// a ray met the ground under it
	float afGroundN[3];		// the ground's normal there (world)
	SNGPFlatTyreParams params;
	IStatObj *pObj;			// the object the rest shape was read from
	int nVerts, nInds, nFormat;
	bool bNormals, bTangents;
	std::vector<float> rest, restN, restT, sign, pos, nrm;
	std::vector<unsigned short> inds;
	SNGPFlatTyreShape shape;
	float afDown[3];		// the down of the last update (wheel space)
	float fDoneShare;		// the share (times the load) of the last update
	bool bDirty;			// the next frame updates whatever moved
	int nTaken, nUpdates, nSkipped;
	const char *pszState;
};

static std::vector<SNGPFlatTyre *> s_apTyres;
static int s_nUpdatesTotal = 0;

static SNGPFlatTyre *NGP_FlatTyreFind(int nEntity, int nRealSlot, size_t &nIdx)
{
	for (size_t i = 0; i < s_apTyres.size(); i++)
	{
		if (s_apTyres[i]->nEntity == nEntity && s_apTyres[i]->nRealSlot == nRealSlot)
		{
			nIdx = i;
			return s_apTyres[i];
		}
	}
	return NULL;
}

// The counts and the format of an object's mesh, from the system copy of its
// vertices (a "cloth" object keeps it; the reads are guarded as the blood
// pools' are: no objects to unwind here). False: none.
static bool NGP_FlatTyreCounts(IStatObj *pObj, int &nVerts, int &nInds, int &nFormat, bool &bNormals, bool &bTangents)
{
	__try
	{
		CLeafBuffer *pLB = pObj->GetLeafBuffer();
		if (!pLB)
			return false;
		CLeafBuffer *pVC = pLB->GetVertexContainer();
		if (!pVC || !pVC->m_pSecVertBuffer || pVC->m_SecVertCount <= 0 || pVC->m_SecVertCount > 65536)
			return false;
		int nFmt = pVC->m_pSecVertBuffer->m_vertexformat;
		if (nFmt < 0 || nFmt >= VERTEX_FORMAT_NUMS)
			return false;
		int n = 0;
		unsigned short *pInds = pLB->GetIndices(&n);
		if (!pInds || n < 3)
			return false;
		nVerts = pVC->m_SecVertCount;
		nInds = n;
		nFormat = nFmt;
		bNormals = gBufInfoTable[nFmt].OffsNormal != 0;
		bTangents = pVC->m_pSecVertBuffer->m_VS[VSF_TANGENTS].m_VData != NULL;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

// The rest shape: positions, normals (the tangent space's normal when there
// is one), tangents and the binormals' handedness, the triangles' indices.
static bool NGP_FlatTyreRead(IStatObj *pObj, int n, int nI, bool bNormals, bool bTangents, float *pPos, float *pN,
	float *pT, float *pSign, unsigned short *pInds)
{
	__try
	{
		CLeafBuffer *pLB = pObj->GetLeafBuffer();
		int nStride = 0;
		byte *p = pLB->GetPosPtr(nStride, 0, true);
		if (!p || nStride < 12)
			return false;
		int i;
		for (i = 0; i < n; i++)
		{
			const float *pf = (const float *)(p + i * nStride);
			pPos[i * 3] = pf[0];
			pPos[i * 3 + 1] = pf[1];
			pPos[i * 3 + 2] = pf[2];
			pN[i * 3] = pN[i * 3 + 1] = pN[i * 3 + 2] = 0.0f;
			pT[i * 3] = 1.0f;
			pT[i * 3 + 1] = pT[i * 3 + 2] = 0.0f;
			pSign[i] = 1.0f;
		}
		if (bNormals)
		{
			byte *pn = pLB->GetNormalPtr(nStride, 0, true);
			for (i = 0; pn && i < n; i++)
			{
				const float *pf = (const float *)(pn + i * nStride);
				pN[i * 3] = pf[0];
				pN[i * 3 + 1] = pf[1];
				pN[i * 3 + 2] = pf[2];
			}
		}
		if (bTangents)
		{
			int nTS = 0;
			byte *pt = pLB->GetTangentPtr(nTS, 0, true);
			byte *pb = pLB->GetBinormalPtr(nTS, 0, true);
			byte *pn = pLB->GetTNormalPtr(nTS, 0, true);
			for (i = 0; i < n; i++)
			{
				const float *t = (const float *)(pt + i * nTS);
				const float *b = (const float *)(pb + i * nTS);
				const float *tn = (const float *)(pn + i * nTS);
				pT[i * 3] = t[0];
				pT[i * 3 + 1] = t[1];
				pT[i * 3 + 2] = t[2];
				pN[i * 3] = tn[0];
				pN[i * 3 + 1] = tn[1];
				pN[i * 3 + 2] = tn[2];
				// the binormal is the normal across the tangent, or the other way
				float cx = tn[1] * t[2] - tn[2] * t[1];
				float cy = tn[2] * t[0] - tn[0] * t[2];
				float cz = tn[0] * t[1] - tn[1] * t[0];
				pSign[i] = cx * b[0] + cy * b[1] + cz * b[2] >= 0.0f ? 1.0f : -1.0f;
			}
		}
		int nGot = 0;
		unsigned short *pi = pLB->GetIndices(&nGot);
		if (!pi || nGot < nI)
			return false;
		for (i = 0; i < nI; i++)
			pInds[i] = pi[i];
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

// The shape into the object's system copy (positions, the normals and the
// tangent space the shaders read), then the renderer told to send it again.
static bool NGP_FlatTyreWrite(IStatObj *pObj, int n, bool bNormals, bool bTangents, const float *pPos, const float *pN,
	const float *pT, const float *pSign)
{
	__try
	{
		CLeafBuffer *pLB = pObj->GetLeafBuffer();
		int nStride = 0;
		byte *p = pLB->GetPosPtr(nStride, 0, true);
		if (!p || nStride < 12)
			return false;
		int i;
		for (i = 0; i < n; i++)
		{
			float *pf = (float *)(p + i * nStride);
			pf[0] = pPos[i * 3];
			pf[1] = pPos[i * 3 + 1];
			pf[2] = pPos[i * 3 + 2];
		}
		if (bNormals)
		{
			byte *pn = pLB->GetNormalPtr(nStride, 0, true);
			for (i = 0; pn && i < n; i++)
			{
				float *pf = (float *)(pn + i * nStride);
				pf[0] = pN[i * 3];
				pf[1] = pN[i * 3 + 1];
				pf[2] = pN[i * 3 + 2];
			}
		}
		if (bTangents)
		{
			int nTS = 0;
			byte *pt = pLB->GetTangentPtr(nTS, 0, true);
			byte *pb = pLB->GetBinormalPtr(nTS, 0, true);
			byte *pn = pLB->GetTNormalPtr(nTS, 0, true);
			for (i = 0; i < n; i++)
			{
				const float *nn = pN + i * 3;
				const float *t0 = pT + i * 3;
				// the rest tangent made square to the new normal; the
				// binormal across them with the rest handedness
				float d = nn[0] * t0[0] + nn[1] * t0[1] + nn[2] * t0[2];
				float tx = t0[0] - nn[0] * d, ty = t0[1] - nn[1] * d, tz = t0[2] - nn[2] * d;
				float fLen = sqrtf(tx * tx + ty * ty + tz * tz);
				if (fLen > 1e-6f)
				{
					tx /= fLen;
					ty /= fLen;
					tz /= fLen;
				}
				else
				{
					tx = t0[0];
					ty = t0[1];
					tz = t0[2];
				}
				float *t = (float *)(pt + i * nTS);
				float *b = (float *)(pb + i * nTS);
				float *tn = (float *)(pn + i * nTS);
				t[0] = tx;
				t[1] = ty;
				t[2] = tz;
				b[0] = (nn[1] * tz - nn[2] * ty) * pSign[i];
				b[1] = (nn[2] * tx - nn[0] * tz) * pSign[i];
				b[2] = (nn[0] * ty - nn[1] * tx) * pSign[i];
				tn[0] = nn[0];
				tn[1] = nn[1];
				tn[2] = nn[2];
			}
		}
		pLB->InvalidateVideoBuffer();
		CLeafBuffer *pVC = pLB->GetVertexContainer();
		if (pVC && pVC != pLB)
			pVC->InvalidateVideoBuffer();
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

// True for one of NGPlus's flat tyre models (Objects/NGPlus/vehicles/tyres/):
// the vertices of no other object are ever moved.
static bool NGP_FlatTyreIsModel(IStatObj *pObj)
{
	const char *psz = pObj->GetFileName();
	if (!psz)
		return false;
	char sz[260];
	int i = 0;
	for (; psz[i] && i < (int)sizeof(sz) - 1; i++)
		sz[i] = (char)(psz[i] == '\\' ? '/' : tolower((unsigned char)psz[i]));
	sz[i] = 0;
	return strstr(sz, "ngplus/vehicles/tyres/") != NULL;
}

// The rest shape of a new object (a load, a level change).
static bool NGP_FlatTyreTake(SNGPFlatTyre *t, IStatObj *pObj)
{
	t->pObj = NULL;
	if (!NGP_FlatTyreIsModel(pObj))
	{
		t->pszState = "not a flat tyre model";
		return false;
	}
	// a free slot does not shrink the vectors: a new object of another size
	// gets fresh ones
	std::vector<float>().swap(t->rest);
	std::vector<float>().swap(t->restN);
	std::vector<float>().swap(t->restT);
	std::vector<float>().swap(t->sign);
	std::vector<float>().swap(t->pos);
	std::vector<float>().swap(t->nrm);
	std::vector<unsigned short>().swap(t->inds);
	int n = 0, nI = 0, nFmt = 0;
	bool bN = false, bT = false;
	if (!NGP_FlatTyreCounts(pObj, n, nI, nFmt, bN, bT))
	{
		t->pszState = "no mesh in system memory";
		return false;
	}
	t->rest.resize(n * 3);
	t->restN.resize(n * 3);
	t->restT.resize(n * 3);
	t->sign.resize(n);
	t->pos.resize(n * 3);
	t->nrm.resize(n * 3);
	t->inds.resize(nI);
	if (!NGP_FlatTyreRead(pObj, n, nI, bN, bT, &t->rest[0], &t->restN[0], &t->restT[0], &t->sign[0], &t->inds[0]))
	{
		t->pszState = "mesh not readable";
		return false;
	}
	NGP_FlatTyreMeasure(&t->rest[0], n, t->params.fTreadMin, t->shape);
	t->pObj = pObj;
	t->nVerts = n;
	t->nInds = nI;
	t->nFormat = nFmt;
	t->bNormals = bN;
	t->bTangents = bT;
	t->bDirty = true;
	t->nTaken++;
	return true;
}

// The ground under wheel t of vehicle pEnt (the tyre's object placed by mw):
// the physics' contact of the wheel (pe_status_wheel), and the normal of the
// surface there: a ray from the hub through the contact point at the terrain
// and the static objects (the vehicles are not the ground). True with the
// ground's down (world) when a ray met a floor; bContact says whether the
// wheel touches anything.
static bool NGP_FlatTyreGround(ISystem *pSystem, IEntity *pEnt, SNGPFlatTyre *t, const Matrix44 &mw, bool &bContact,
	Vec3 &vDownW)
{
	bContact = false;
	if (t->nWheel < 0)
		return false;
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys)
		return false;
	pe_status_wheel sw;
	sw.iWheel = t->nWheel;
	if (!pPhys->GetStatus(&sw) || !sw.bContact)
		return false;
	bContact = true;
	Vec3 vHub = mw.TransformPointOLD(Vec3(t->shape.afHub[0], t->shape.afHub[1], t->shape.afHub[2]));
	Vec3 vDir(sw.ptContact.x - vHub.x, sw.ptContact.y - vHub.y, sw.ptContact.z - vHub.z);
	float fLen = vDir.GetLength();
	if (!(fLen > 0.01f && fLen < 10.0f))
		return false;
	IPhysicalWorld *pW = pSystem->GetIPhysicalWorld();
	if (!pW)
		return false;
	Vec3 vRay = vDir * ((fLen + 0.3f) / fLen);
	ray_hit hit;
	if (pW->RayWorldIntersection(vectorf(vHub), vectorf(vRay), ent_terrain | ent_static, 0, &hit, 1) <= 0)
		return false;
	Vec3 n(hit.n.x, hit.n.y, hit.n.z);
	float fN = n.GetLength();
	if (!(fN > 0.5f))
		return false;
	n = n * (1.0f / fN);
	// a wall the ray met is not the floor the wheel stands on
	if (-(n.x * vDir.x + n.y * vDir.y + n.z * vDir.z) / fLen < 0.5f)
		return false;
	t->afGroundN[0] = n.x;
	t->afGroundN[1] = n.y;
	t->afGroundN[2] = n.z;
	vDownW = -n;
	return true;
}

bool NGP_FlatTyreSet(ISystem *pSystem, int nEntity, int nRealSlot, int nWheel, int nSlot, float fShare,
	const SNGPFlatTyreParams &p, float fGroundRate, float fLoadRate, const char **ppszError)
{
	if (ppszError)
		*ppszError = NULL;
	IEntitySystem *pES = pSystem ? pSystem->GetIEntitySystem() : NULL;
	IEntity *pEnt = pES ? pES->GetEntity(nEntity) : NULL;
	size_t nIdx = 0;
	SNGPFlatTyre *t = NGP_FlatTyreFind(nEntity, nRealSlot, nIdx);
	if (nSlot < 0)
	{
		if (t)
		{
			// the object goes: the slot let go of it (ReleaseObject; a
			// "cloth" object is nobody else's, so it is freed). An entity that
			// is gone released its objects itself (CEntity::ShutDown).
			IStatObj *pObj = pEnt && pEnt == t->pEntity ? pEnt->GetEntityStatObj(t->nSlot, NULL, false) : NULL;
			if (pObj && NGP_FlatTyreIsModel(pObj))
				pEnt->SetEntityStatObj(t->nSlot, NULL, NULL);
			delete t;
			s_apTyres.erase(s_apTyres.begin() + nIdx);
		}
		return true;
	}
	const char *pszError = NULL;
	Vec3 v;
	if (!pEnt)
		pszError = "no vehicle";
	else if (!pEnt->GetObjectPos(nRealSlot, v))
		pszError = "no wheel slot";
	else if (!pEnt->GetEntityStatObj(nSlot, NULL, false))
		pszError = "no model in the slot";
	if (pszError)
	{
		if (ppszError)
			*ppszError = pszError;
		return false;
	}
	if (!t)
	{
		t = new SNGPFlatTyre;
		t->nEntity = nEntity;
		t->pEntity = pEnt;
		t->nRealSlot = nRealSlot;
		t->pObj = NULL;
		t->nVerts = t->nInds = t->nFormat = 0;
		t->bNormals = t->bTangents = false;
		t->afDown[0] = t->afDown[1] = t->afDown[2] = 0.0f;
		t->fDoneShare = -1.0f;
		t->nTaken = t->nUpdates = t->nSkipped = 0;
		t->pszState = "new";
		t->shape.afHub[0] = t->shape.afHub[1] = t->shape.afHub[2] = 0.0f;
		t->shape.fR0 = t->shape.fRim = 0.0f;
		t->bDownSet = false;
		t->fLoad = 1.0f;
		t->bContact = t->bGround = false;
		t->afGroundN[0] = t->afGroundN[1] = t->afGroundN[2] = 0.0f;
		s_apTyres.push_back(t);
	}
	t->nWheel = nWheel;
	t->fGroundRate = fGroundRate > 0.0f ? fGroundRate : 1000.0f;
	t->fLoadRate = fLoadRate > 0.0f ? fLoadRate : 1000.0f;
	if (t->nSlot != nSlot || t->pEntity != pEnt)
		t->pObj = NULL;
	t->pEntity = pEnt;
	t->nSlot = nSlot;
	t->fShare = fShare < 0.0f ? 0.0f : (fShare > 1.0f ? 1.0f : fShare);
	t->params = p;
	t->bDirty = true;
	if (t->pObj)
		NGP_FlatTyreMeasure(&t->rest[0], t->nVerts, t->params.fTreadMin, t->shape);
	return true;
}

void NGP_FlatTyresFrame(ISystem *pSystem)
{
	if (s_apTyres.empty() || !pSystem)
		return;
	IEntitySystem *pES = pSystem->GetIEntitySystem();
	if (!pES)
		return;
	float dt = pSystem->GetITimer() ? pSystem->GetITimer()->GetFrameTime() : 0.0f;
	if (!(dt > 0.0f))
		dt = 0.0f;
	if (dt > 0.1f)
		dt = 0.1f;
	for (size_t i = 0; i < s_apTyres.size(); i++)
	{
		SNGPFlatTyre *t = s_apTyres[i];
		IEntity *pEnt = pES->GetEntity(t->nEntity);
		if (!pEnt || pEnt != t->pEntity)
		{
			t->pszState = "no vehicle";
			continue;
		}
		// the real wheel's place: the physics put it into its slot in this
		// frame's entity update (CEntity::UpdatePhysics)
		Vec3 vPos, vAng;
		if (!pEnt->GetObjectPos(t->nRealSlot, vPos) || !pEnt->GetObjectAngles(t->nRealSlot, vAng))
		{
			t->pszState = "no wheel slot";
			continue;
		}
		if (!pEnt->SetObjectPos(t->nSlot, vPos) || !pEnt->SetObjectAngles(t->nSlot, vAng))
		{
			t->pszState = "no model slot";
			continue;
		}
		IStatObj *pObj = pEnt->GetEntityStatObj(t->nSlot, NULL, false);
		if (!pObj)
		{
			t->pszState = "no model";
			t->pObj = NULL;
			continue;
		}
		if (pObj != t->pObj && !NGP_FlatTyreTake(t, pObj))
			continue;
		// the down the shape is squashed along: the ground's under the wheel
		// (its normal where the wheel touches it), else the car's (the slot's
		// matrix is CreateRotationXYZ(angles), CEntity::DrawEntity: its third row
		// is the car's up as seen from the wheel); eased in so that the patch
		// does not jump from one terrain triangle to the next
		Matrix34 m = Matrix34::CreateRotationXYZ(Deg2Rad(vAng), Vec3(0, 0, 0));
		Matrix44 mw;
		pEnt->GetEntityStatObj(t->nSlot, &mw, false);
		Vec3 vCarDownW = mw.TransformVectorOLD(Vec3(-m.m20, -m.m21, -m.m22));
		float fCar = vCarDownW.GetLength();
		vCarDownW = fCar > 1e-6f ? vCarDownW * (1.0f / fCar) : Vec3(0, 0, -1);
		Vec3 vGroundDownW;
		bool bContact = false;
		t->bGround = NGP_FlatTyreGround(pSystem, pEnt, t, mw, bContact, vGroundDownW);
		t->bContact = bContact;
		Vec3 vTarget = t->bGround ? vGroundDownW : vCarDownW;
		Vec3 vD(t->afDownW[0], t->afDownW[1], t->afDownW[2]);
		if (!t->bDownSet)
		{
			vD = vTarget;
			t->bDownSet = true;
		}
		else
		{
			float a = t->fGroundRate * dt;
			vD = vD + (vTarget - vD) * (a < 1.0f ? a : 1.0f);
			float fL = vD.GetLength();
			vD = fL > 1e-6f ? vD * (1.0f / fL) : vTarget;
		}
		t->afDownW[0] = vD.x;
		t->afDownW[1] = vD.y;
		t->afDownW[2] = vD.z;
		// off the ground the tyre takes its round shape back, on it the flat one
		float fTargetLoad = (bContact || t->nWheel < 0) ? 1.0f : 0.0f;
		float b = t->fLoadRate * dt;
		t->fLoad += (fTargetLoad - t->fLoad) * (b < 1.0f ? b : 1.0f);
		// into the turned wheel's space
		Matrix44 inv = mw;
		inv.Invert44();
		Vec3 vDo = inv.TransformVectorOLD(vD);
		float fDo = vDo.GetLength();
		if (!(fDo > 1e-6f))
		{
			t->pszState = "no down";
			continue;
		}
		vDo = vDo * (1.0f / fDo);
		float afDown[3] = { vDo.x, vDo.y, vDo.z };
		float fShareNow = t->fShare * t->fLoad;
		if (!t->bDirty && fabsf(fShareNow - t->fDoneShare) < 0.002f && fabsf(afDown[0] - t->afDown[0]) < 1e-3f
			&& fabsf(afDown[1] - t->afDown[1]) < 1e-3f && fabsf(afDown[2] - t->afDown[2]) < 1e-3f)
		{
			t->nSkipped++;
			t->pszState = "ok";
			continue;
		}
		NGP_FlatTyreSquash(&t->rest[0], t->nVerts, t->shape, t->params, afDown, fShareNow, &t->pos[0]);
		NGP_FlatTyreNormals(&t->pos[0], t->nVerts, &t->inds[0], t->nInds, &t->restN[0], &t->nrm[0]);
		if (!NGP_FlatTyreWrite(pObj, t->nVerts, t->bNormals, t->bTangents, &t->pos[0], &t->nrm[0], &t->restT[0],
			&t->sign[0]))
		{
			t->pszState = "mesh not writable";
			t->pObj = NULL;
			continue;
		}
		t->afDown[0] = afDown[0];
		t->afDown[1] = afDown[1];
		t->afDown[2] = afDown[2];
		t->fDoneShare = fShareNow;
		t->bDirty = false;
		t->nUpdates++;
		s_nUpdatesTotal++;
		t->pszState = "ok";
	}
}

void NGP_FlatTyresClear()
{
	for (size_t i = 0; i < s_apTyres.size(); i++)
		delete s_apTyres[i];
	s_apTyres.clear();
}

bool NGP_FlatTyreInfo(int nEntity, int nRealSlot, SNGPFlatTyreInfo &info)
{
	size_t nIdx = 0;
	SNGPFlatTyre *t = NGP_FlatTyreFind(nEntity, nRealSlot, nIdx);
	if (!t)
		return false;
	info.fShare = t->fShare;
	info.nSlot = t->nSlot;
	info.nVerts = t->nVerts;
	info.nInds = t->nInds;
	info.nFormat = t->nFormat;
	info.bNormals = t->bNormals;
	info.bTangents = t->bTangents;
	info.nTaken = t->nTaken;
	info.nUpdates = t->nUpdates;
	info.nSkipped = t->nSkipped;
	info.afDown[0] = t->afDown[0];
	info.afDown[1] = t->afDown[1];
	info.afDown[2] = t->afDown[2];
	info.fR0 = t->shape.fR0;
	info.fRim = t->shape.fRim;
	info.fLoad = t->fLoad;
	info.bContact = t->bContact;
	info.bGround = t->bGround;
	info.afGroundN[0] = t->afGroundN[0];
	info.afGroundN[1] = t->afGroundN[1];
	info.afGroundN[2] = t->afGroundN[2];
	// what this tyre holds that is known by its size: the vertex buffer (the
	// general stream and the tangent space, a system copy and the driver's
	// managed copy), the indices (both copies) and this module's own arrays
	int nVSize = t->nFormat >= 0 && t->nFormat < VERTEX_FORMAT_NUMS ? m_VertexSize[t->nFormat] : 0;
	int nTangents = t->bTangents ? (int)sizeof(SPipTangents) : 0;
	info.nBytes = t->nVerts * (nVSize + nTangents) * 2 + t->nInds * 2 * 2
		+ (int)(t->rest.capacity() + t->restN.capacity() + t->restT.capacity() + t->sign.capacity() + t->pos.capacity()
			+ t->nrm.capacity()) * (int)sizeof(float) + (int)t->inds.capacity() * 2 + (int)sizeof(SNGPFlatTyre);
	info.pszState = t->pszState;
	return true;
}

void NGP_FlatTyreStats(int &nTyres, int &nUpdates)
{
	nTyres = (int)s_apTyres.size();
	nUpdates = s_nUpdatesTotal;
}
