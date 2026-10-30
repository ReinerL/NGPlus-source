//////////////////////////////////////////////////////////////////////
// [NGP] Blood on vehicles. See NGPVehicleBlood.h,
// Mods/FarCryNGPlus/specs/BLOOD_POOLS_SPEC.md and CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <float.h>
#include <vector>
#include <IEntitySystem.h>
#include <I3DEngine.h>
#include <IRenderer.h>
#include <IShader.h>
#include <LeafBuffer.h>
#include <VertexFormats.h>
#include <IStatObj.h>
#include <IEntityRenderState.h>
#include "NGPBloodMesh.h"
#include "NGPVehicleBlood.h"

#define NGP_VEHICLE_BLOOD_DATA 32	// floats of custom data: a pool's 28 (BLOOD_POOLS_SPEC "Drawing"), 28..30 the sun's direction in the part's space
#define NGP_VEHICLE_BLOOD_MAX_WIDTH 4.0f	// m
#define NGP_VEHICLE_BLOOD_MAX_SLOT 32

// A splat on a vehicle: the entity and slot it lies on, its mesh in that
// part's space, the shader's data (as a pool's: the frame, the centre and
// 1 / the width in the part's space; the light set every frame it is drawn).
struct SNGPVehicleSplat
{
	int nId;
	int nVehicle;		// the vehicle that draws it
	int nOn;			// the entity it lies on (the vehicle or a window of it)
	int nSlot;
	IStatObj *pPart;	// the slot's object when laid: an entity id taken over by another (ids are reused) draws none
	CLeafBuffer *pLB;
	float afData[NGP_VEHICLE_BLOOD_DATA];
	Vec3 vC, vN;		// the centre and the surface's normal, part space
	float fAlpha;
	int nVerts, nTris;
	int nDrawnFrame;
	int nSubmitted;
};

static ISystem *s_pSystem = NULL;
static std::vector<SNGPVehicleSplat *> s_apSplats;
static int s_nNextId = 1;
static int s_nSubmittedTotal = 0;

static SNGPVehicleSplat *NGP_VehicleSplatOf(int nId)
{
	for (size_t i = 0; i < s_apSplats.size(); i++)
		if (s_apSplats[i]->nId == nId)
			return s_apSplats[i];
	return NULL;
}

static void NGP_VehicleSplatFree(SNGPVehicleSplat *p)
{
	IRenderer *pR = s_pSystem ? s_pSystem->GetIRenderer() : NULL;
	if (p->pLB && pR)
		pR->DeleteLeafBuffer(p->pLB);
	p->pLB = NULL;
	delete p;
}

static IEntity *NGP_VehicleBloodEntity(ISystem *pSystem, int nId)
{
	IEntitySystem *pES = pSystem ? pSystem->GetIEntitySystem() : NULL;
	if (!pES || nId <= 0 || nId > 0xFFFF)
		return NULL;
	return pES->GetEntity((EntityId)nId);
}

static bool NGP_VehicleBloodIsVehicle(IEntity *pEnt)
{
	void *pVehicle = NULL;
	IEntityContainer *pCnt = pEnt ? pEnt->GetContainer() : NULL;
	return pCnt && pCnt->QueryContainerInterface(CIT_IVEHICLE, &pVehicle) && pVehicle;
}

bool NGP_VehicleBloodRay(ISystem *pSystem, const Vec3 &org, const Vec3 &dir, int &nEntity, int &nPart, Vec3 &pt,
	Vec3 &n)
{
	nEntity = 0;
	nPart = -1;
	IPhysicalWorld *pW = pSystem ? pSystem->GetIPhysicalWorld() : NULL;
	if (!pW || !NGP_BloodPoolFinite(org) || !NGP_BloodPoolFinite(dir))
		return false;
	float fLen = dir.GetLength();
	if (!(fLen > 0.001f && fLen < 100))
		return false;
	ray_hit hit;
	if (pW->RayWorldIntersection(vectorf(org), vectorf(dir), ent_terrain | ent_static | ent_rigid | ent_sleeping_rigid,
		0, &hit, 1) <= 0 || !hit.pCollider)
		return false;
	pt = Vec3(hit.pt.x, hit.pt.y, hit.pt.z);
	n = Vec3(hit.n.x, hit.n.y, hit.n.z);
	nPart = hit.partid;
	pe_params_foreign_data fd;
	if (hit.pCollider->GetParams(&fd) && fd.iForeignData == 0 && fd.pForeignData)
		nEntity = ((IEntity *)fd.pForeignData)->GetId();
	return true;
}

// The drawn part a splat lies on: the slot asked for (the hit part) when it
// has a mesh; else (a collision-only part such as a hull's proxy has none,
// and slot 0 is not always the hull: the buggy's body is slot 1) the drawn
// part whose box, in its own space, is nearest the hit point.
static IStatObj *NGP_VehicleBloodPart(IEntity *pOn, int nSlot, const Vec3 &vPt, Matrix44 &mat, int &nOut)
{
	nOut = -1;
	if (nSlot >= 0 && nSlot < NGP_VEHICLE_BLOOD_MAX_SLOT)
	{
		IStatObj *pObj = pOn->GetEntityStatObj(nSlot, &mat, true);
		if (pObj && pObj->GetLeafBuffer())
		{
			nOut = nSlot;
			return pObj;
		}
	}
	IStatObj *pBest = NULL;
	float fBest = FLT_MAX;
	for (int s = 0; s < NGP_VEHICLE_BLOOD_MAX_SLOT; s++)
	{
		Matrix44 m;
		IStatObj *pObj = pOn->GetEntityStatObj(s, &m, true);
		if (!pObj || !pObj->GetLeafBuffer())
			continue;
		Matrix44 inv = m;
		inv.Invert44();
		Vec3 p = inv.TransformPointOLD(vPt);
		Vec3 lo = pObj->GetBoxMin(), hi = pObj->GetBoxMax();
		Vec3 out(p.x < lo.x ? lo.x - p.x : (p.x > hi.x ? p.x - hi.x : 0),
			p.y < lo.y ? lo.y - p.y : (p.y > hi.y ? p.y - hi.y : 0),
			p.z < lo.z ? lo.z - p.z : (p.z > hi.z ? p.z - hi.z : 0));
		float f = out.x * out.x + out.y * out.y + out.z * out.z;
		if (NGP_BloodPoolFinite(p) && f < fBest)
		{
			fBest = f;
			pBest = pObj;
			nOut = s;
			mat = m;
		}
	}
	return pBest;
}

void NGP_VehicleBloodAdd(ISystem *pSystem, int nVehicle, const SNGPVehicleBloodDesc &d, SNGPVehicleBloodMade &made)
{
	memset(&made, 0, sizeof(made));
	IRenderer *pR = pSystem ? pSystem->GetIRenderer() : NULL;
	IPhysicalWorld *pW = pSystem ? pSystem->GetIPhysicalWorld() : NULL;
	if (!pR || !pW)
	{
		made.pszError = "no engine";
		return;
	}
	IEntity *pVehicle = NGP_VehicleBloodEntity(pSystem, nVehicle);
	if (!NGP_VehicleBloodIsVehicle(pVehicle))
	{
		made.pszError = "not a vehicle";
		return;
	}
	IEntity *pOn = d.nOn > 0 ? NGP_VehicleBloodEntity(pSystem, d.nOn) : pVehicle;
	if (!pOn)
	{
		made.pszError = "no entity";
		return;
	}
	Vec3 vOrg(d.x, d.y, d.z), vD(d.dx, d.dy, d.dz);
	float fDLen = NGP_BloodPoolFinite(vD) ? vD.GetLength() : 0;
	if (!(d.fWidth > 0.05f && d.fWidth <= NGP_VEHICLE_BLOOD_MAX_WIDTH) || !NGP_BloodPoolFinite(vOrg)
		|| !(fabsf(d.x) < 1e6f && fabsf(d.y) < 1e6f && fabsf(d.z) < 1e6f) || !(fDLen > 0.5f && fDLen < 2)
		|| !(d.fProbe > 0 && d.fProbe < 100) || !(d.fUp >= 0 && d.fUp < 10) || !(d.fDown >= 0 && d.fDown < 10)
		|| !(fabsf(d.fLift) < 1) || !(d.fMinFace > -1 && d.fMinFace < 1) || d.nSlot >= NGP_VEHICLE_BLOOD_MAX_SLOT
		|| !d.pszShader)
	{
		made.pszError = "bad desc";
		return;
	}
	vD = vD * (1.0f / fDLen);

	// the point: the ray against that entity alone (its physical part is
	// its object slot, as CEntity::LoadVehicle adds them)
	IPhysicalEntity *pPhys = pOn->GetPhysics();
	ray_hit hit;
	if (!pPhys || pW->RayTraceEntity(pPhys, vectorf(vOrg), vectorf(vD * d.fProbe), &hit) <= 0)
	{
		made.pszError = "no hit";
		return;
	}
	int nSlot = -1;
	Matrix44 mat;
	IStatObj *pObj = NGP_VehicleBloodPart(pOn, d.nSlot >= 0 ? d.nSlot : hit.partid, Vec3(hit.pt.x, hit.pt.y, hit.pt.z),
		mat, nSlot);
	CLeafBuffer *pSrc = pObj ? pObj->GetLeafBuffer() : NULL;
	if (!pSrc)
	{
		made.pszError = "no part";
		return;
	}
	made.nSlot = nSlot;

	// into the part's space
	Matrix44 inv = mat;
	inv.Invert44();
	Vec3 vC = inv.TransformPointOLD(Vec3(hit.pt.x, hit.pt.y, hit.pt.z));
	Vec3 vN = inv.TransformVectorOLD(Vec3(hit.n.x, hit.n.y, hit.n.z));
	if (!NGP_BloodPoolFinite(vC) || !NGP_BloodPoolFinite(vN) || vN.GetLength() < 0.01f)
	{
		made.pszError = "bad centre";
		return;
	}
	vN.Normalize();
	Vec3 vT, vB;
	bool bFixed = false;
	NGP_BloodPoolFrame(vN, d.fAngle, vT, vB, bFixed);

	// the part's own triangles in the box, in its space
	SNGPBloodPoolBuild b;
	NGP_BloodPoolBuildInit(b, vC, vN, vT, vB, d.fWidth, d.fUp, d.fDown, d.fMinFace, d.fLift);
	float lo[3], hi[3];
	NGP_BloodPoolBuildBox(b, lo, hi);
	Matrix44 ident;
	ident.SetIdentity();
	std::vector<float> tris(NGP_BLOOD_POOL_MAX_TRIS_READ * 9);
	int k = NGP_BloodPoolReadTris(pSrc, &ident, lo, hi, &tris[0], NGP_BLOOD_POOL_MAX_TRIS_READ);
	if (k < 0)
	{
		made.pszError = "mesh not readable";
		return;
	}
	for (int j = 0; j < k; j++)
	{
		const float *pf = &tris[j * 9];
		NGP_BloodPoolAddTri(b, Vec3(pf[0], pf[1], pf[2]), Vec3(pf[3], pf[4], pf[5]), Vec3(pf[6], pf[7], pf[8]));
	}
	made.nFacing = b.nFacing;
	made.nOutside = b.nOutside;
	made.bFull = b.bFull;
	if (b.inds.empty())
	{
		made.pszError = "empty";
		return;
	}
	for (size_t q = 0; q < b.verts.size(); q++)
	{
		if (!NGP_BloodPoolFinite(b.verts[q].xyz))
		{
			made.pszError = "bad mesh";
			return;
		}
	}

	IShader *pSh = pR->EF_LoadShader(d.pszShader, eSH_World, EF_SYSTEM);
	if (!pSh || (pSh->GetFlags() & EF_NOTFOUND))
	{
		made.pszError = "shader not found";
		return;
	}
	int nVerts = (int)b.verts.size();
	CLeafBuffer *pLB = pR->CreateLeafBufferInitialized(&b.verts[0], nVerts, VERTEX_FORMAT_P3F_COL4UB_TEX2F,
		&b.inds[0], (int)b.inds.size(), R_PRIMV_TRIANGLES, "NGPVehicleBlood", eBT_Static, 1, 0);
	if (!pLB)
	{
		made.pszError = "no leaf buffer";
		return;
	}
	pLB->SetChunk(pSh, 0, nVerts, 0, (int)b.inds.size());
	pLB->SetShader(pSh, d.nTexture);

	SNGPVehicleSplat *p = new SNGPVehicleSplat;
	memset(p->afData, 0, sizeof(p->afData));
	p->nId = s_nNextId++;
	p->nVehicle = nVehicle;
	p->nOn = pOn->GetId();
	p->nSlot = nSlot;
	p->pPart = pObj;
	p->pLB = pLB;
	NGP_BloodPoolCopy(&p->afData[0], vT);
	p->afData[3] = 1;	// no growth
	NGP_BloodPoolCopy(&p->afData[4], vB);
	NGP_BloodPoolCopy(&p->afData[8], vN);
	NGP_BloodPoolCopy(&p->afData[24], vC);
	p->afData[27] = 1.0f / d.fWidth;
	p->vC = vC;
	p->vN = vN;
	p->fAlpha = 1;
	p->nVerts = nVerts;
	p->nTris = (int)b.inds.size() / 3;
	p->nDrawnFrame = -1;
	p->nSubmitted = 0;
	pLB->SetRECustomData(p->afData, 0, 1);
	s_apSplats.push_back(p);

	made.bMade = true;
	made.nId = p->nId;
	made.nVerts = p->nVerts;
	made.nTris = p->nTris;
}

bool NGP_VehicleBloodAlpha(int nId, float fAlpha)
{
	SNGPVehicleSplat *p = NGP_VehicleSplatOf(nId);
	if (!p)
		return false;
	p->fAlpha = fAlpha < 0 ? 0 : (fAlpha > 1 ? 1 : fAlpha);
	return true;
}

bool NGP_VehicleBloodRemove(int nId)
{
	for (size_t i = 0; i < s_apSplats.size(); i++)
	{
		if (s_apSplats[i]->nId == nId)
		{
			NGP_VehicleSplatFree(s_apSplats[i]);
			s_apSplats.erase(s_apSplats.begin() + i);
			return true;
		}
	}
	return false;
}

bool NGP_VehicleBloodInfo(int nId, float &fAlpha, int &nVehicle, int &nOn, int &nSlot, int &nVerts, int &nTris,
	int &nSubmitted)
{
	SNGPVehicleSplat *p = NGP_VehicleSplatOf(nId);
	if (!p)
		return false;
	fAlpha = p->fAlpha;
	nVehicle = p->nVehicle;
	nOn = p->nOn;
	nSlot = p->nSlot;
	nVerts = p->nVerts;
	nTris = p->nTris;
	nSubmitted = p->nSubmitted;
	return true;
}

void NGP_VehicleBloodClear()
{
	for (size_t i = 0; i < s_apSplats.size(); i++)
		NGP_VehicleSplatFree(s_apSplats[i]);
	s_apSplats.clear();
}

void NGP_VehicleBloodStats(int &nSplats, int &nSubmitted)
{
	nSplats = (int)s_apSplats.size();
	nSubmitted = s_nSubmittedTotal;
}

void NGP_VehicleBloodDraw(IEntity *pVehicle, const SRendParams &rp)
{
	if (!pVehicle || s_apSplats.empty() || !s_pSystem)
		return;
	// not into shadow volumes, shadow maps or the separate fog pass
	if (rp.pShadowVolumeLightSource || (rp.dwFObjFlags & (FOB_RENDER_INTO_SHADOWMAP | FOB_FOGPASS)))
		return;
	IRenderer *pR = s_pSystem->GetIRenderer();
	I3DEngine *p3D = s_pSystem->GetI3DEngine();
	if (!pR || !p3D)
		return;
	// not in water reflections (as CEntity::DrawEntity counts the level)
	if ((int)(INT_PTR)pR->EF_Query(EFQ_RecurseLevel) - 1 > 0)
		return;
	// most vehicles have no blood: nothing more for them
	int nVehicle = pVehicle->GetId();
	bool bAny = false;
	for (size_t i = 0; i < s_apSplats.size() && !bAny; i++)
		bAny = s_apSplats[i]->nVehicle == nVehicle;
	if (!bAny)
		return;
	int nFrame = pR->GetFrameID(false);
	Vec3 vPos = pVehicle->GetPos();
	bool bIndoor = p3D->GetVisAreaFromPos(vPos + Vec3(0, 0, 1)) != NULL;
	Vec3 vSun = p3D->GetSunPosition() - vPos;
	bool bSun = !bIndoor && vSun.GetLength() > 0.01f;
	if (bSun)
		vSun.Normalize();
	for (size_t i = 0; i < s_apSplats.size(); i++)
	{
		SNGPVehicleSplat *p = s_apSplats[i];
		if (p->nVehicle != nVehicle || p->nDrawnFrame == nFrame)
			continue;
		p->nDrawnFrame = nFrame;
		if (!(p->fAlpha > 0.002f) || !p->pLB)
			continue;
		IEntity *pOn = p->nOn == nVehicle ? pVehicle : NGP_VehicleBloodEntity(s_pSystem, p->nOn);
		Matrix44 mat;
		// a part not drawn (a broken window shows its shards, a wreck hides
		// the hull), or another object now (the id taken over): no blood
		if (!pOn || pOn->GetEntityStatObj(p->nSlot, &mat, true) != p->pPart)
			continue;
		Matrix44 inv = mat;
		inv.Invert44();
		Vec3 vCw = mat.TransformPointOLD(p->vC);
		Vec3 vNw = mat.TransformVectorOLD(p->vN);
		if (vNw.GetLength() > 0.001f)
			vNw.Normalize();
		// the light around and the lamp (world), the lamp and the sun turned
		// into the part's space
		float fLamp = 0, fAmbient = 0;
		NGP_BloodPoolLamp(rp, pR, vCw, vNw, p->afData, fLamp, fAmbient);
		Vec3 vLamp = inv.TransformVectorOLD(Vec3(p->afData[16], p->afData[17], p->afData[18]));
		if (vLamp.GetLength() > 0.001f)
			vLamp.Normalize();
		NGP_BloodPoolCopy(&p->afData[16], vLamp);
		p->afData[7] = 0;
		if (bSun && vSun.z > 0.05f && vSun.Dot(vNw) > 0.05f)
			p->afData[7] = 1;
		Vec3 vSunP = bSun ? inv.TransformVectorOLD(vSun) : Vec3(0, 0, 1);
		if (vSunP.GetLength() > 0.001f)
			vSunP.Normalize();
		NGP_BloodPoolCopy(&p->afData[28], vSunP);
		p->afData[31] = p->afData[7];
		CCObject *pObj = pR->EF_GetObject(true, -1);
		if (!pObj)
			continue;
		pObj->m_Matrix = mat;
		pObj->m_ObjFlags |= FOB_TRANS_MASK;
		p->pLB->SetRECustomData(p->afData, 0, p->fAlpha);
		p->pLB->AddRenderElements(pObj, 0, -1, 0, 0, NULL);
		p->nSubmitted++;
		s_nSubmittedTotal++;
	}
}

void NGP_VehicleBloodInit(ISystem *pSystem)
{
	s_pSystem = pSystem;
}

// ~CXGame, while the renderer lives
void NGP_VehicleBloodShutdown()
{
	NGP_VehicleBloodClear();
	s_pSystem = NULL;
}
