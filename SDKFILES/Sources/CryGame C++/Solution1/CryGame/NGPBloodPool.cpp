//////////////////////////////////////////////////////////////////////
// [NGP] Blood pools drawn by NGPlus. See NGPBloodPool.h,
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
#include <IScriptSystem.h>
#include <ITimer.h>
#include <LeafBuffer.h>
#include <VertexFormats.h>
#include <IStatObj.h>
#include <IEntityRenderState.h>
#include "GameObject.h"
#include "NGPBloodPool.h"
#include "NGPBloodMesh.h"
#include "NGPBloodRibbonMath.h"

#define NGP_BLOOD_POOL_MAX_WIDTH 8.0f	// m
#define NGP_BLOOD_POOL_MAX_CELLS 256	// terrain cells under a pool at most
#define NGP_BLOOD_POOL_DATA 36			// floats of the render element's custom data (the shader's FromRE)
#define NGP_BLOOD_POOL_BOX_CENTRE 0.15f	// m: the entity box's centre is at least this far over the centre ray's hit (a plain pool's is)

static ISystem *s_pSystem = NULL;
static int s_nSubmittedTotal = 0;

//////////////////////////////////////////////////////////////////////
// The container
//////////////////////////////////////////////////////////////////////

class CNGPBloodPoolDraw;
static std::vector<CNGPBloodPoolDraw *> s_apPools;	// every container alive

class CNGPBloodPoolDraw : public CGameObject
{
public:
	CLeafBuffer *m_pLB;
	// the shader's FromRE[0..27] (23: the picked stream's u in blood_flow):
	// tangent (u) and growth, bitangent (v) and
	// the sun's share, normal and the cosine of the texture's turn in the
	// frame (11; its sine is 32); the light around the pool (rgb)
	// and the stream's scale (15: 1, smaller for a pool narrower than its
	// stream_ref); the direction to the lamp the pool mirrors (world) and 1 when there is
	// one, the lamp's colour at the pool (rgb); the pool's centre (world)
	// and 1 / its width: the vertex program makes the texture coordinates
	// from the position (the renderer may draw this vertex format with
	// another program's vertex declaration, one without them: they read 0);
	// the flow (28..35): the stretch, the stream's start along the tangent
	// (m from the centre), its front (m from its start; every frame), the
	// drips' clock (in their depth; every frame), the texture turn's sine, the
	// downhill half's head start in arrival time, the drips' depth (m) and
	// their clock's lag per arrival time squared of the floor above
	float m_afData[NGP_BLOOD_POOL_DATA];
	// the flow's clocks: the stream's length at most (m) and speed (m/s, both
	// times the slope) and when it starts (s of the pool's age); the drips'
	// depth (m), speed (m/s) and delay (s); the stream's scale (1: full size,
	// smaller for a pool narrower than its stream_ref)
	float m_fStreamMax, m_fStreamSpeed, m_fStreamT0, m_fStreamScale;
	float m_fStreamU0;		// the stream it picked: its u in blood_flow (slot 23)
	float m_fDripDepth, m_fDripSpeed, m_fDripDelay;
	float m_fAlpha;
	float m_fT0, m_fGrowTime;
	float m_fSun;
	Vec3 m_vC, m_vN;		// the pool's centre and surface normal
	float m_fLamp;			// the lamp's brightness at the pool last drawn (0: none)
	float m_fAmbient;		// the brightest channel of the light around it
	int m_nVerts, m_nTris;
	// how the pool reaches the renderer (blood_pool.draw): 1 the entity's
	// OnDraw, 2 the 3D engine's render callback (outdoors only), 3 both
	int m_nDraw;
	AABB m_box;				// the mesh's box (world), for the callback's view test
	// the frames OnDraw was called in, the callback ran in and the callback
	// gave the renderer the pool in: a pool goes to the renderer once a
	// frame whichever path reaches it (twice, the multiply darkened it twice
	// and the gloss doubled: the user, 2026-10-26, "too dark")
	int m_nDrawnFrame, m_nCbFrame, m_nCbSubmitFrame;
	int m_nSubmitted, m_nSubmittedCb;

	CNGPBloodPoolDraw()
	{
		m_pLB = NULL;
		memset(m_afData, 0, sizeof(m_afData));
		m_afData[3] = 1;
		m_afData[11] = 1;
		m_afData[15] = 1;
		m_afData[28] = 1;
		m_fStreamMax = m_fStreamSpeed = m_fStreamT0 = 0;
		m_fStreamScale = 1;
		m_fStreamU0 = 0;
		m_fDripDepth = m_fDripSpeed = m_fDripDelay = 0;
		m_fAlpha = 1;
		m_fT0 = 0;
		m_fGrowTime = 0;
		m_fSun = 0;
		m_vC = Vec3(0, 0, 0);
		m_vN = Vec3(0, 0, 1);
		m_fLamp = 0;
		m_fAmbient = 0;
		m_nVerts = m_nTris = 0;
		m_nDraw = 3;
		m_box = AABB(Vec3(0, 0, 0), Vec3(0, 0, 0));
		m_nDrawnFrame = m_nCbFrame = m_nCbSubmitFrame = -1;
		m_nSubmitted = m_nSubmittedCb = 0;
		s_apPools.push_back(this);
	}

	void FreeMesh()
	{
		IRenderer *pR = s_pSystem ? s_pSystem->GetIRenderer() : NULL;
		if (m_pLB && pR)
			pR->DeleteLeafBuffer(m_pLB);
		m_pLB = NULL;
	}

	// IEntityContainer: nothing to update, save or send; drawn by OnDraw
	virtual bool Init() { return true; }
	virtual void Update() {}
	virtual bool Write(CStream &stm, EntityCloneState *cs = NULL) { return true; }
	virtual bool Read(CStream &stm) { return true; }
	virtual IScriptObject *GetScriptObject() { return NULL; }
	virtual void SetScriptObject(IScriptObject *object) {}
	virtual void GetEntityDesc(CEntityDesc &desc) const {}
	virtual void PreloadInstanceResources(Vec3d vPrevPortalPos, float fPrevPortalDistance, float fTime) {}
	virtual bool IsSaveable() { return false; }

	// CEntity::ShutDown (the entity removed, the level unloaded)
	virtual void Release()
	{
		FreeMesh();
		for (size_t i = 0; i < s_apPools.size(); i++)
		{
			if (s_apPools[i] == this)
			{
				s_apPools.erase(s_apPools.begin() + i);
				break;
			}
		}
		delete this;
	}

	// CEntity::DrawEntity, for every pass the 3D engine draws the entity in
	virtual void OnDraw(const SRendParams &rp)
	{
		if (!m_pLB || !s_pSystem || !(m_nDraw & 1))
			return;
		// not into shadow volumes, shadow maps or the separate fog pass
		if (rp.pShadowVolumeLightSource || (rp.dwFObjFlags & (FOB_RENDER_INTO_SHADOWMAP | FOB_FOGPASS)))
			return;
		IRenderer *pR = s_pSystem->GetIRenderer();
		if (!pR)
			return;
		// not in water reflections (as CEntity::DrawEntity counts the level)
		int nRecursion = (int)(INT_PTR)pR->EF_Query(EFQ_RecurseLevel) - 1;
		if (nRecursion > 0)
			return;
		// once a frame: a second camera of a portal would multiply it twice
		int nFrame = pR->GetFrameID(false);
		if (nFrame == m_nDrawnFrame)
			return;
		m_nDrawnFrame = nFrame;
		if (!(m_fAlpha > 0.002f))
			return;
		// the render callback gave it this frame already (it ran first while
		// OnDraw had not drawn the pool the frame before)
		if (m_nCbSubmitFrame == nFrame)
			return;
		Light(rp, pR);
		if (Submit(pR))
		{
			m_nSubmitted++;
			s_nSubmittedTotal++;
		}
	}

	// The 3D engine's render callback (NGP_ScorchRender, outdoor areas in
	// view), once a frame, when the mesh's box is in view and OnDraw did not
	// draw the pool this frame or the one before (OnDraw has the entity's
	// light; the callback runs before or after it in a frame): the light
	// around the pool from the 3D engine's ambient at its centre, unless
	// OnDraw set it from the entity's draw (no lamp here).
	void OnRenderCallback(IRenderer *pR, I3DEngine *p3D, const CCamera &cam)
	{
		if (!m_pLB || !(m_nDraw & 2) || !(m_fAlpha > 0.002f))
			return;
		int nFrame = pR->GetFrameID(false);
		if (nFrame == m_nCbFrame)
			return;
		m_nCbFrame = nFrame;
		if ((m_nDraw & 1) && m_nDrawnFrame >= 0 && m_nDrawnFrame >= nFrame - 1)
			return;
		if (!cam.IsAABBVisibleFast(m_box))
			return;
		if (!(m_nDraw & 1) && p3D)
		{
			Vec3 vAmb = p3D->GetAmbientColorFromPosition(m_vC, 1.0f);
			m_afData[12] = vAmb.x;
			m_afData[13] = vAmb.y;
			m_afData[14] = vAmb.z;
			m_afData[19] = 0;
		}
		if (Submit(pR))
		{
			m_nCbSubmitFrame = nFrame;
			m_nSubmittedCb++;
			s_nSubmittedTotal++;
		}
	}

	// The growth (the engine pool's sqrt of its age over grow_time), then the
	// mesh's render elements through a temporary render object (world space)
	// with the custom data and the opacity.
	bool Submit(IRenderer *pR)
	{
		float fGrow = 1;
		float fAge = s_pSystem->GetITimer() ? s_pSystem->GetITimer()->GetCurrTime() - m_fT0 : 0;
		if (m_fGrowTime > 0.001f)
		{
			float k = fAge / m_fGrowTime;
			fGrow = k >= 1 ? 1.0f : (k > 0 ? sqrtf(k) : 0.0f);
		}
		if (fGrow < 0.02f)
			fGrow = 0.02f;
		m_afData[3] = fGrow;
		// the flow: the stream runs on from its start once the pool has
		// spread there; the drips' clock in their depth (each drip waits for
		// the blood on the floor above it: the shader)
		float fL = (fAge - m_fStreamT0) * m_fStreamSpeed;
		float fD = m_fDripDepth > 0 ? (fAge - m_fDripDelay) * m_fDripSpeed / m_fDripDepth : 0;
		m_afData[30] = fL < 0 ? 0.0f : (fL > m_fStreamMax ? m_fStreamMax : fL);
		m_afData[31] = fD < 0 ? 0.0f : (fD > 4 ? 4.0f : fD);
		CCObject *pObj = pR->EF_GetObject(true, -1);
		if (!pObj)
			return false;
		m_pLB->SetRECustomData(m_afData, 0, m_fAlpha);
		m_pLB->AddRenderElements(pObj, 0, -1, 0, 0, NULL);
		return true;
	}

	// The gloss pass's light (NGP_BloodPoolLamp): the light around the pool
	// and the lamp it mirrors, from the entity's draw.
	void Light(const SRendParams &rp, IRenderer *pR)
	{
		NGP_BloodPoolLamp(rp, pR, m_vC, m_vN, m_afData, m_fLamp, m_fAmbient);
		m_afData[15] = m_fStreamScale;
		m_afData[23] = m_fStreamU0;
	}
};

// [NGP] A fade share (BODY_BLOOD_SPEC.md "Piece smears"): 0 .. 1, 0 for a
// value not finite.
static float NGP_BloodRibbonShare(float f)
{
	if (!_finite(f) || f < 0)
		return 0;
	return f > 1 ? 1.0f : f;
}

static CNGPBloodPoolDraw *NGP_BloodPoolOf(ISystem *pSystem, int nEntityId)
{
	if (!pSystem || !pSystem->GetIEntitySystem() || nEntityId <= 0 || nEntityId > 0xFFFF)
		return NULL;
	IEntity *pEnt = pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
	IEntityContainer *pCnt = pEnt ? pEnt->GetContainer() : NULL;
	if (!pCnt)
		return NULL;
	for (size_t i = 0; i < s_apPools.size(); i++)
		if ((IEntityContainer *)s_apPools[i] == pCnt)
			return s_apPools[i];
	return NULL;
}

//////////////////////////////////////////////////////////////////////
// The mesh
//////////////////////////////////////////////////////////////////////

bool NGP_BloodPoolFinite(const Vec3 &v)
{
	return _finite(v.x) && _finite(v.y) && _finite(v.z);
}

// A finite vector of length 1 (within 1 %).
bool NGP_BloodPoolUnit(const Vec3 &v)
{
	return NGP_BloodPoolFinite(v) && fabsf(v.GetLength() - 1) < 0.01f;
}

void NGP_BloodPoolCopy(float *pf, const Vec3 &v)
{
	pf[0] = v.x;
	pf[1] = v.y;
	pf[2] = v.z;
}

static bool NGP_BloodPoolRay(IPhysicalWorld *pW, const Vec3 &org, const Vec3 &dir, ray_hit &hit)
{
	// what the engine's decals are projected on (CScriptObjectPlayer::
	// GetProjectedBloodPos): the terrain and static geometry, through
	// pierceable surfaces
	return pW->RayWorldIntersection(vectorf(org), vectorf(dir), ent_terrain | ent_static, 0, &hit, 1) > 0;
}

void NGP_BloodPoolFrame(const Vec3 &vN, float fAngle, Vec3 &vT, Vec3 &vB, bool &bFixed)
{
	bFixed = false;
	Vec3 vT0 = Vec3(1, 0, 0) - vN * vN.x;
	if (vT0.GetLength() < 0.01f)
		vT0 = Vec3(0, 1, 0) - vN * vN.y;
	vT0.Normalize();
	Vec3 vB0 = vN.Cross(vT0);
	float fA = DEG2RAD(fAngle);
	vT = vT0 * cosf(fA) + vB0 * sinf(fA);
	vB = vN.Cross(vT);
	if (!NGP_BloodPoolUnit(vT) || !NGP_BloodPoolUnit(vB))
	{
		bFixed = true;
		vT = Vec3(1, 0, 0) - vN * vN.x;
		if (vT.GetLength() < 0.01f)
			vT = Vec3(0, 1, 0) - vN * vN.y;
		vT.Normalize();
		vB = vN.Cross(vT);
	}
}

void NGP_BloodPoolBuildInit(SNGPBloodPoolBuild &b, const Vec3 &vC, const Vec3 &vN, const Vec3 &vT, const Vec3 &vB,
	float fWidth, float fUp, float fDown, float fMinFace, float fLift)
{
	b.vC = vC;
	b.vN = vN;
	b.vT = vT;
	b.vB = vB;
	b.fHalf = fWidth * 0.5f;
	b.fT0 = -b.fHalf;
	b.fT1 = b.fHalf;
	b.fWallDepth = 0;
	b.fWallFace = 0;
	b.bSplit = false;
	b.nWallTris = 0;
	b.fUpCur = fUp;
	b.fDownCur = fDown;
	b.fUp = fUp;
	b.fDown = fDown;
	b.fDepthGrow = 0;
	b.fMinFace = fMinFace;
	b.fLift = fLift;
	b.bWater = false;
	b.fWater = 0;
	b.nFacing = b.nOutside = b.nTerrainTris = b.nObjects = b.nObjectTris = b.nSkipped = 0;
	b.bFull = false;
	b.nStrip = 0;
	b.pStrip = NULL;
	b.fStripV0 = b.fStripDV = 0;
	b.bFrame = false;
	memset(&b.frame, 0, sizeof(b.frame));
	for (int x = 0; x < 3; x++)
	{
		b.bmin[x] = 1e9f;
		b.bmax[x] = -1e9f;
	}
	b.verts.clear();
	b.inds.clear();
	b.verts.reserve(256);
	b.inds.reserve(512);
}

void NGP_BloodPoolBuildBox(const SNGPBloodPoolBuild &b, float *lo, float *hi)
{
	// the depth at the square's farthest corner
	float fT = fabsf(b.fT0) > fabsf(b.fT1) ? fabsf(b.fT0) : fabsf(b.fT1);
	float fGrow = b.fDepthGrow * sqrtf(fT * fT + b.fHalf * b.fHalf);
	float fUp = b.fUp + fGrow, fDown = b.fDown + fGrow;
	if (b.fWallDepth > fDown)
		fDown = b.fWallDepth;
	for (int x = 0; x < 3; x++)
	{
		float t0 = b.vT[x] * b.fT0, t1 = b.vT[x] * b.fT1;
		float e = b.fHalf * fabsf(b.vB[x]);
		lo[x] = b.vC[x] + (t0 < t1 ? t0 : t1) - e - (b.vN[x] > 0 ? b.vN[x] * fDown : -b.vN[x] * fUp);
		hi[x] = b.vC[x] + (t0 > t1 ? t0 : t1) + e + (b.vN[x] > 0 ? b.vN[x] * fUp : -b.vN[x] * fDown);
	}
}

// The light for the gloss pass: the 3D engine's ambient for an object here
// (its area's ambient plus the lights near it x e_dynamic_ambient_ratio, x
// the world colour: CObjManager::RenderObject), and of the lights on the
// entity (rp.nDLightMask: ids in the renderer's light list) the one brightest
// at the centre, over the surface. Not the sun (its glint has its own
// direction and share), nor flares, heat sources or the characters' ambient
// helpers.
void NGP_BloodPoolLamp(const SRendParams &rp, IRenderer *pR, const Vec3 &vC, const Vec3 &vN, float *afData,
	float &fLamp, float &fAmbient)
{
	afData[12] = rp.vAmbientColor.x;
	afData[13] = rp.vAmbientColor.y;
	afData[14] = rp.vAmbientColor.z;
	afData[15] = 0;
	fAmbient = rp.vAmbientColor.x;
	if (rp.vAmbientColor.y > fAmbient)
		fAmbient = rp.vAmbientColor.y;
	if (rp.vAmbientColor.z > fAmbient)
		fAmbient = rp.vAmbientColor.z;
	float fBest = 0;
	Vec3 vBest(0, 0, 1);
	float afBest[3] = { 0, 0, 0 };
	for (int i = 0; i < 32; i++)
	{
		if (!(rp.nDLightMask & (1u << i)))
			continue;
		CDLight *pL = (CDLight *)pR->EF_Query(EFQ_LightSource, i);
		if (!pL || (pL->m_Flags & (DLF_SUN | DLF_FAKE | DLF_AMBIENT_LIGHT | DLF_HEATSOURCE | DLF_DIRECTIONAL)))
			continue;
		Vec3 d = pL->m_Origin - vC;
		float fDist = d.GetLength();
		if (fDist < 0.01f || !(pL->m_fRadius > 0.01f))
			continue;
		d = d * (1.0f / fDist);
		if (d.Dot(vN) < 0.05f)
			continue;
		float fAtt = 1;
		if (!(pL->m_Flags & DLF_NOATTENUATION))
		{
			float k = fDist / pL->m_fRadius;
			fAtt = 1 - k * k;
		}
		if (fAtt <= 0)
			continue;
		float r = pL->m_Color.r * fAtt, g = pL->m_Color.g * fAtt, bl = pL->m_Color.b * fAtt;
		float fLum = 0.30f * r + 0.59f * g + 0.11f * bl;
		if (fLum > fBest)
		{
			fBest = fLum;
			vBest = d;
			afBest[0] = r;
			afBest[1] = g;
			afBest[2] = bl;
		}
	}
	afData[16] = vBest.x;
	afData[17] = vBest.y;
	afData[18] = vBest.z;
	afData[19] = fBest > 0 ? 1.0f : 0.0f;
	afData[20] = afBest[0];
	afData[21] = afBest[1];
	afData[22] = afBest[2];
	afData[23] = 0;
	fLamp = fBest;
}

// A point's distance inside plane k of the build (>= 0: inside): the
// square's four sides, the depth over and under the plane, the water level.
static float NGP_BloodPoolPlane(const SNGPBloodPoolBuild &b, int k, const Vec3 &p)
{
	Vec3 r = p - b.vC;
	switch (k)
	{
	case 0: return b.fT1 - r.Dot(b.vT);
	case 1: return r.Dot(b.vT) - b.fT0;
	case 2: return b.fHalf - r.Dot(b.vB);
	case 3: return b.fHalf + r.Dot(b.vB);
	case 4: return b.fUpCur - r.Dot(b.vN);
	case 5: return b.fDownCur + r.Dot(b.vN);
	default: return p.z - b.fWater;
	}
}

// Clips the convex polygon pPoly (n points, room for 16) by the build's
// planes (Sutherland-Hodgman); its point count after.
static int NGP_BloodPoolClip(const SNGPBloodPoolBuild &b, Vec3 *pPoly, int n)
{
	Vec3 aOut[16];
	int nPlanes = b.bWater ? 7 : 6;
	for (int k = 0; k < nPlanes && n >= 3; k++)
	{
		int m = 0;
		for (int i = 0; i < n && m < 15; i++)
		{
			const Vec3 &p = pPoly[i];
			const Vec3 &q = pPoly[i + 1 < n ? i + 1 : 0];
			float dp = NGP_BloodPoolPlane(b, k, p), dq = NGP_BloodPoolPlane(b, k, q);
			if (dp >= 0)
				aOut[m++] = p;
			if ((dp >= 0) != (dq >= 0))
				aOut[m++] = p + (q - p) * (dp / (dp - dq));
		}
		for (int i = 0; i < m; i++)
			pPoly[i] = aOut[i];
		n = m;
	}
	return n;
}

// The points of the convex polygon pPoly (n) on one side of the plane
// across the tangent through the centre (bDown: along the tangent >= 0, the
// downhill side) into pOut (room for 16); their count.
static int NGP_BloodPoolHalf(const SNGPBloodPoolBuild &b, const Vec3 *pPoly, int n, bool bDown, Vec3 *pOut)
{
	int m = 0;
	for (int i = 0; i < n && m < 15; i++)
	{
		const Vec3 &p = pPoly[i];
		const Vec3 &q = pPoly[i + 1 < n ? i + 1 : 0];
		float dp = (p - b.vC).Dot(b.vT), dq = (q - b.vC).Dot(b.vT);
		if (!bDown)
		{
			dp = -dp;
			dq = -dq;
		}
		if (dp >= 0)
			pOut[m++] = p;
		if ((dp > 0 && dq < 0) || (dp < 0 && dq > 0))
			pOut[m++] = p + (q - p) * (dp / (dp - dq));
	}
	return m;
}

// Adds the convex polygon pPoly (k points) as a fan, its vertices coloured
// cR, cG, cB, cA, a wall's into wallInds. A floor whose every face looks at
// the plane at least half (fMinFace >= 0.5: a pool) is lifted along the
// plane's normal: lifted each along its own normal, its triangles parted at
// their shared edges where the surface bends and the terrain showed through
// in thin lines (the user, 2026-10-28), one direction keeps them together
// and at least half the lift off every face. A splat or a vehicle's blood
// takes faces turned farther (it wraps an edge), which the plane's normal
// would leave a hair off: they and the walls are lifted along their own
// normal n.
static void NGP_BloodPoolFan(SNGPBloodPoolBuild &b, const Vec3 *pPoly, int k, const Vec3 &n,
	unsigned char cR, unsigned char cG, unsigned char cB, unsigned char cA, bool bWall)
{
	const Vec3 vLift = (bWall || b.fMinFace < 0.5f ? n : b.vN) * b.fLift;
	std::vector<ushort> &inds = bWall ? b.wallInds : b.inds;
	if ((int)b.verts.size() + k > NGP_BLOOD_POOL_MAX_VERTS)
	{
		b.bFull = true;
		return;
	}
	ushort nBase = (ushort)b.verts.size();
	for (int i = 0; i < k; i++)
	{
		struct_VERTEX_FORMAT_P3F_COL4UB_TEX2F v;
		Vec3 r = pPoly[i] - b.vC;
		v.xyz = pPoly[i] + vLift;
		v.st[0] = r.Dot(b.vT) / (2 * b.fHalf) + 0.5f;
		v.st[1] = r.Dot(b.vB) / (2 * b.fHalf) + 0.5f;
		v.color.bcolor[0] = cR;
		v.color.bcolor[1] = cG;
		v.color.bcolor[2] = cB;
		v.color.bcolor[3] = cA;
		b.verts.push_back(v);
		for (int x = 0; x < 3; x++)
		{
			if (v.xyz[x] < b.bmin[x]) b.bmin[x] = v.xyz[x];
			if (v.xyz[x] > b.bmax[x]) b.bmax[x] = v.xyz[x];
		}
	}
	for (int i = 1; i + 1 < k; i++)
	{
		inds.push_back(nBase);
		inds.push_back((ushort)(nBase + i));
		inds.push_back((ushort)(nBase + i + 1));
	}
}

// [NGP] A ribbon section's piece of surface: the convex polygon pPoly (k
// points, already cut to the section's square and depth) cut to the column
// of each quad of the strip (NGP_RibbonClipQuad) and added as fans, lifted
// straight up by fLift (neighbouring sections lift their shared edge alike:
// along their planes' normals it parted), each vertex's place in its quad
// (NGP_RibbonPlace) in its colour: green its share along the section, red
// and blue across the ribbon, 0 on its right edge, 1 on its left (along the
// frame's B, as the gloss reads the relief; both: the vertex program reads it
// whatever the byte order), alpha cA; the texture coordinates the same place (the shader
// reads the colour: the renderer may draw this format without them). A
// strip in a plane frame (b.bFrame, a severed piece's smear): the polygon
// is cut and placed in the frame and lifted along its w.
static void NGP_BloodPoolStripFans(SNGPBloodPoolBuild &b, const Vec3 *pPoly, int k, unsigned char cA)
{
	SNGPRibbonPt aIn[NGP_RIBBON_POLY], aOut[NGP_RIBBON_POLY];
	int n = k < NGP_RIBBON_POLY ? k : NGP_RIBBON_POLY;
	for (int i = 0; i < n; i++)
	{
		if (b.bFrame)
		{
			NGP_RibbonToFrame(b.frame, pPoly[i].x, pPoly[i].y, pPoly[i].z, aIn[i]);
			continue;
		}
		aIn[i].x = pPoly[i].x;
		aIn[i].y = pPoly[i].y;
		aIn[i].z = pPoly[i].z;
	}
	bool bAny = false;
	for (int iq = 0; iq + 1 < b.nStrip; iq++)
	{
		float q[4][2];
		NGP_RibbonQuad(b.pStrip, iq, q);
		int m = NGP_RibbonClipQuad(q, aIn, n, aOut);
		if (m < 3)
			continue;
		bAny = true;
		if ((int)b.verts.size() + m > NGP_BLOOD_POOL_MAX_VERTS)
		{
			b.bFull = true;
			return;
		}
		float fA0 = b.pStrip[iq * 5 + 4], fA1 = b.pStrip[iq * 5 + 9];
		ushort nBase = (ushort)b.verts.size();
		for (int i = 0; i < m; i++)
		{
			float fAlong = 0, fAcross = 0;
			NGP_RibbonPlace(q, aOut[i].x, aOut[i].y, fAlong, fAcross);
			float fS = fA0 + (fA1 - fA0) * fAlong;
			fS = fS < 0 ? 0.0f : (fS > 1 ? 1.0f : fS);
			// across from the right edge (0) to the left (1): along the frame's
			// B (N x T, T along the way), as the gloss pass reads its relief
			float fV = 1 - fAcross;
			struct_VERTEX_FORMAT_P3F_COL4UB_TEX2F v;
			if (b.bFrame)
			{
				float afW[3];
				NGP_RibbonFromFrame(b.frame, aOut[i].x, aOut[i].y, aOut[i].z + b.fLift, afW);
				v.xyz = Vec3(afW[0], afW[1], afW[2]);
			}
			else
				v.xyz = Vec3(aOut[i].x, aOut[i].y, aOut[i].z + b.fLift);
			v.st[0] = b.fStripV0 + fS * b.fStripDV;
			v.st[1] = fV;
			unsigned char cS = (unsigned char)(fS * 255 + 0.5f);
			unsigned char cC = (unsigned char)(fV * 255 + 0.5f);
			v.color.bcolor[0] = cC;
			v.color.bcolor[1] = cS;
			v.color.bcolor[2] = cC;
			v.color.bcolor[3] = cA;
			b.verts.push_back(v);
			for (int x = 0; x < 3; x++)
			{
				if (v.xyz[x] < b.bmin[x]) b.bmin[x] = v.xyz[x];
				if (v.xyz[x] > b.bmax[x]) b.bmax[x] = v.xyz[x];
			}
		}
		for (int i = 1; i + 1 < m; i++)
		{
			b.inds.push_back(nBase);
			b.inds.push_back((ushort)(nBase + i));
			b.inds.push_back((ushort)(nBase + i + 1));
		}
	}
	if (!bAny)
		b.nOutside++;
}

// One surface triangle (world): left out when it faces the plane's normal
// less than fMinFace, else clipped to the pool's square and depth and added
// as a fan (NGP_BloodPoolFan: the lift); its vertices' alpha fades the
// triangles that face away (0 at fMinFace, 1 from 0.25 more). A flowing
// pool (fWallDepth > 0) also takes the walls under its plane (facing the
// normal and the world's up at most fWallFace either way: on a steep slope a
// flat floor is no wall) down to fWallDepth, for the drips over an edge:
// their colour green their horizontal normal's x, red and blue its y (0..255
// for -1..1; both, so the vertex program reads it whatever the byte order:
// D3D's vertex colour is B, G, R, A in memory), the floors' white. A flowing
// pool on a slope cuts its polygons where the tangent crosses the centre
// (bSplit).
void NGP_BloodPoolAddTri(SNGPBloodPoolBuild &b, const Vec3 &a, const Vec3 &c, const Vec3 &e)
{
	Vec3 n = (c - a).Cross(e - a);
	float l = n.GetLength();
	if (!(l > 1e-6f))
		return;
	n = n * (1.0f / l);
	float fFace = n.Dot(b.vN);
	bool bWall = false;
	if (fFace < b.fMinFace)
	{
		if (!(b.fWallDepth > 0 && fabsf(fFace) <= b.fWallFace && fabsf(n.z) <= b.fWallFace))
		{
			b.nFacing++;
			return;
		}
		bWall = true;
	}
	// a wall only under the plane (a hair over it: its top edge); a floor
	// within the depth, grown by fDepthGrow x its farthest point's distance
	// from the centre along the plane once the square has cut it (a slab as
	// deep everywhere cut a long pool off in a straight line where the
	// ground curves away: the user, 2026-10-28)
	b.fUpCur = bWall ? 0.02f : b.fUp;
	b.fDownCur = bWall ? b.fWallDepth : b.fDown;
	Vec3 aPoly[16];
	aPoly[0] = a;
	aPoly[1] = c;
	aPoly[2] = e;
	int k = 3;
	if (!bWall && b.fDepthGrow > 0)
	{
		b.fUpCur = b.fDownCur = 1e6f;
		k = NGP_BloodPoolClip(b, aPoly, k);
		float fFar = 0;
		for (int i = 0; i < k; i++)
		{
			Vec3 r = aPoly[i] - b.vC;
			float t = r.Dot(b.vT), s = r.Dot(b.vB);
			float f = sqrtf(t * t + s * s);
			if (f > fFar)
				fFar = f;
		}
		b.fUpCur = b.fUp + b.fDepthGrow * fFar;
		b.fDownCur = b.fDown + b.fDepthGrow * fFar;
	}
	if (k >= 3)
		k = NGP_BloodPoolClip(b, aPoly, k);
	if (k < 3)
	{
		b.nOutside++;
		return;
	}
	float fA = bWall ? 1.0f : (fFace - b.fMinFace) / 0.25f;
	if (fA > 1)
		fA = 1;
	unsigned char cA = (unsigned char)(fA * 255 + 0.5f);
	// [NGP] a ribbon section: cut to its strip's quads, the place in the colour
	if (b.nStrip >= 2 && !bWall)
	{
		NGP_BloodPoolStripFans(b, aPoly, k, cA);
		return;
	}
	unsigned char cR = 255, cG = 255, cB = 255;
	if (bWall)
	{
		Vec3 h(n.x, n.y, 0);
		if (h.GetLength() > 1e-4f)
			h.Normalize();
		cG = (unsigned char)((h.x * 0.5f + 0.5f) * 255 + 0.5f);
		cR = cB = (unsigned char)((h.y * 0.5f + 0.5f) * 255 + 0.5f);
		b.nWallTris++;
	}
	if (!b.bSplit)
	{
		NGP_BloodPoolFan(b, aPoly, k, n, cR, cG, cB, cA, bWall);
		return;
	}
	// a flowing pool: its halves apart, so the bend of the shader's stretch
	// at the centre falls on edges (each vertex is mapped on its own side)
	Vec3 aHalf[16];
	for (int iHalf = 0; iHalf < 2; iHalf++)
	{
		int m = NGP_BloodPoolHalf(b, aPoly, k, iHalf == 1, aHalf);
		if (m >= 3)
			NGP_BloodPoolFan(b, aHalf, m, n, cR, cG, cB, cA, bWall);
	}
}

// The terrain under the world box lo..hi: its heightmap cells, split as the
// terrain draws them (terrain_sector_render.cpp strips: (x,y)(x+s,y)(x,y+s)
// and (x+s,y)(x+s,y+s)(x,y+s)), none over a hole.
static void NGP_BloodPoolTerrain(SNGPBloodPoolBuild &b, I3DEngine *p3D, const float *lo, const float *hi)
{
	int u = p3D->GetHeightMapUnitSize();
	int nSize = p3D->GetTerrainSize();
	if (u < 1 || nSize < u)
		return;
	int x0 = (int)floorf(lo[0] / u) * u, x1 = (int)ceilf(hi[0] / u) * u;
	int y0 = (int)floorf(lo[1] / u) * u, y1 = (int)ceilf(hi[1] / u) * u;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > nSize) x1 = nSize;
	if (y1 > nSize) y1 = nSize;
	if (x1 <= x0 || y1 <= y0 || ((x1 - x0) / u) * ((y1 - y0) / u) > NGP_BLOOD_POOL_MAX_CELLS)
		return;
	size_t nBefore = b.inds.size();
	for (int x = x0; x < x1; x += u)
	{
		for (int y = y0; y < y1; y += u)
		{
			// -1: a hole or off the map
			if (p3D->GetTerrainSurfaceType(x, y) < 0 || p3D->GetTerrainSurfaceType(x + u, y) < 0
				|| p3D->GetTerrainSurfaceType(x, y + u) < 0 || p3D->GetTerrainSurfaceType(x + u, y + u) < 0)
				continue;
			Vec3 p00((float)x, (float)y, p3D->GetTerrainZ(x, y));
			Vec3 p10((float)(x + u), (float)y, p3D->GetTerrainZ(x + u, y));
			Vec3 p01((float)x, (float)(y + u), p3D->GetTerrainZ(x, y + u));
			Vec3 p11((float)(x + u), (float)(y + u), p3D->GetTerrainZ(x + u, y + u));
			NGP_BloodPoolAddTri(b, p00, p10, p01);
			NGP_BloodPoolAddTri(b, p10, p11, p01);
		}
	}
	b.nTerrainTris += (int)(b.inds.size() - nBefore) / 3;
}

// The triangles of a leaf buffer (object space, placed by pMat) that reach
// the world box lo..hi, as world corners (9 floats each) into pOut: their
// count, -1 when reading the buffer faulted. The engine reads a static
// object's mesh so for its decals (Cry3DEngine DecalManager.cpp
// FillBigDecalIndices: GetPosPtr of the system copy, GetIndices, triangle
// lists); the counts are checked, and the read is guarded (no objects to
// unwind here: __try).
int NGP_BloodPoolReadTris(CLeafBuffer *pLB, const Matrix44 *pMat, const float *lo, const float *hi, float *pOut,
	int nMax)
{
	int nOut = 0;
	__try
	{
		CLeafBuffer *pVC = pLB->GetVertexContainer();
		if (!pVC || !pVC->m_pSecVertBuffer || pVC->m_SecVertCount <= 0 || pVC->m_SecVertCount > 65536)
			return 0;
		int nFmt = pVC->m_pSecVertBuffer->m_vertexformat;
		if (nFmt < 0 || nFmt >= VERTEX_FORMAT_NUMS)
			return 0;
		int nStride = 0;
		byte *pPos = pLB->GetPosPtr(nStride, 0, true);
		int nInds = 0;
		ushort *pInds = pLB->GetIndices(&nInds);
		if (!pPos || nStride < 12 || !pInds || nInds < 3)
			return 0;
		int nVerts = pVC->m_SecVertCount;
		for (int i = 0; i + 2 < nInds && nOut < nMax; i += 3)
		{
			Vec3 w[3];
			bool bBad = false;
			for (int j = 0; j < 3; j++)
			{
				int k = pInds[i + j];
				if (k >= nVerts)
				{
					bBad = true;
					break;
				}
				w[j] = pMat->TransformPointOLD(*(Vec3 *)(pPos + k * nStride));
			}
			if (bBad)
				continue;
			bool bOut = false;
			for (int a = 0; a < 3 && !bOut; a++)
			{
				if ((w[0][a] < lo[a] && w[1][a] < lo[a] && w[2][a] < lo[a])
					|| (w[0][a] > hi[a] && w[1][a] > hi[a] && w[2][a] > hi[a]))
					bOut = true;
			}
			if (bOut)
				continue;
			float *pf = pOut + nOut * 9;
			for (int j = 0; j < 3; j++)
			{
				pf[j * 3 + 0] = w[j].x;
				pf[j * 3 + 1] = w[j].y;
				pf[j * 3 + 2] = w[j].z;
			}
			nOut++;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return -1;
	}
	return nOut;
}

// The brushes in the world box lo..hi (static physical entities whose
// foreign data is a 3D engine object: CBrush, slot 0, its matrix): their
// triangles there. Vegetation is left out (it bends, its leaves are alpha
// cards), and so are game entities (doors move).
static void NGP_BloodPoolObjects(SNGPBloodPoolBuild &b, IPhysicalWorld *pW, const float *lo, const float *hi)
{
	IPhysicalEntity **pList = NULL;
	int n = pW->GetEntitiesInBox(vectorf(lo[0], lo[1], lo[2]), vectorf(hi[0], hi[1], hi[2]), pList, ent_static);
	if (n <= 0 || !pList)
		return;
	// the physics' list lives until its next query: the owners first
	std::vector<IEntityRender *> owners;
	for (int i = 0; i < n; i++)
	{
		pe_params_foreign_data fd;
		if (!pList[i] || !pList[i]->GetParams(&fd))
			continue;
		if (fd.iForeignData != 1 || !fd.pForeignData)
		{
			b.nSkipped++;
			continue;
		}
		IEntityRender *pOwner = (IEntityRender *)fd.pForeignData;
		if (pOwner->GetEntityRenderType() != eERType_Brush)
		{
			b.nSkipped++;
			continue;
		}
		owners.push_back(pOwner);
	}
	std::vector<float> tris(NGP_BLOOD_POOL_MAX_TRIS_READ * 9);
	for (size_t i = 0; i < owners.size(); i++)
	{
		Matrix44 mat;
		IStatObj *pObj = owners[i]->GetEntityStatObj(0, &mat);
		CLeafBuffer *pLB = pObj ? pObj->GetLeafBuffer() : NULL;
		if (!pLB)
		{
			b.nSkipped++;
			continue;
		}
		int k = NGP_BloodPoolReadTris(pLB, &mat, lo, hi, &tris[0], NGP_BLOOD_POOL_MAX_TRIS_READ);
		if (k < 0)
		{
			b.nSkipped++;
			continue;
		}
		b.nObjects++;
		size_t nBefore = b.inds.size();
		for (int j = 0; j < k; j++)
		{
			const float *pf = &tris[j * 9];
			NGP_BloodPoolAddTri(b, Vec3(pf[0], pf[1], pf[2]), Vec3(pf[3], pf[4], pf[5]), Vec3(pf[6], pf[7], pf[8]));
		}
		b.nObjectTris += (int)(b.inds.size() - nBefore) / 3;
	}
}

void NGP_BloodPoolCreate(ISystem *pSystem, int nEntityId, const SNGPBloodPoolDesc &d, SNGPBloodPoolMade &made)
{
	memset(&made, 0, sizeof(made));
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	IRenderer *pR = pSystem ? pSystem->GetIRenderer() : NULL;
	IPhysicalWorld *pW = pSystem ? pSystem->GetIPhysicalWorld() : NULL;
	IEntitySystem *pES = pSystem ? pSystem->GetIEntitySystem() : NULL;
	if (!p3D || !pR || !pW || !pES)
	{
		made.pszError = "no engine";
		return;
	}
	IEntity *pEnt = (nEntityId > 0 && nEntityId <= 0xFFFF) ? pES->GetEntity((EntityId)nEntityId) : NULL;
	if (!pEnt)
	{
		made.pszError = "no entity";
		return;
	}
	if (pEnt->GetContainer())
	{
		made.pszError = "has a container";
		return;
	}
	Vec3 vD(d.dx, d.dy, d.dz);
	float fDLen = NGP_BloodPoolFinite(vD) ? vD.GetLength() : 0;
	if (!(d.fWidth > 0.05f && d.fWidth <= NGP_BLOOD_POOL_MAX_WIDTH)
		|| !(fabsf(d.x) < 1e6f && fabsf(d.y) < 1e6f && fabsf(d.z) < 1e6f) || !(fDLen > 0.5f && fDLen < 2)
		|| !(d.fProbe > 0 && d.fProbe < 100) || !(d.fUp >= 0 && d.fUp < 10) || !(d.fDown >= 0 && d.fDown < 10)
		|| !(fabsf(d.fLift) < 1) || !(d.fMinFace > -1 && d.fMinFace < 1) || !d.pszShader)
	{
		made.pszError = "bad desc";
		return;
	}
	vD = vD * (1.0f / fDLen);
	// [NGP] a ribbon section's strip: 2 .. NGP_RIBBON_MAX_CROSS cross-sections,
	// finite, within the widest pool of the centre ray's start, the shares
	// along 0 .. 1, its place on the texture
	// [NGP] a strip in a plane frame (a severed piece's smear): a frame of
	// unit axes at right angles, the ray's start in it
	SNGPRibbonFrame frame;
	memset(&frame, 0, sizeof(frame));
	float fStripCX = d.x, fStripCY = d.y;
	if (d.nFrame)
	{
		if (!d.nStrip || !NGP_RibbonFrameSet(frame, d.afFrame))
		{
			made.pszError = "bad frame";
			return;
		}
		SNGPRibbonPt c;
		NGP_RibbonToFrame(frame, d.x, d.y, d.z, c);
		fStripCX = c.x;
		fStripCY = c.y;
	}
	if (d.nStrip)
	{
		bool bOk = d.nStrip >= 2 && d.nStrip <= NGP_RIBBON_MAX_CROSS && _finite(d.fStripV0) && _finite(d.fStripDV)
			&& d.fStripV0 >= 0 && d.fStripV0 < 4 && d.fStripDV > 0 && d.fStripDV < 4;
		for (int i = 0; bOk && i < d.nStrip; i++)
		{
			const float *p = d.afStrip + i * 5;
			for (int j = 0; j < 5; j++)
				bOk = bOk && _finite(p[j]);
			bOk = bOk && fabsf(p[0] - fStripCX) < NGP_BLOOD_POOL_MAX_WIDTH && fabsf(p[1] - fStripCY) < NGP_BLOOD_POOL_MAX_WIDTH
				&& fabsf(p[2] - fStripCX) < NGP_BLOOD_POOL_MAX_WIDTH && fabsf(p[3] - fStripCY) < NGP_BLOOD_POOL_MAX_WIDTH
				&& p[4] >= 0 && p[4] <= 1;
		}
		if (!bOk)
		{
			made.pszError = "bad strip";
			return;
		}
	}

	// the centre: the ray along the projection (straight down for a pool, as
	// the engine's; along the hit for a splat)
	ray_hit hit;
	if (!NGP_BloodPoolRay(pW, Vec3(d.x, d.y, d.z), vD * d.fProbe, hit))
	{
		made.pszError = "no ground";
		return;
	}
	Vec3 vC(hit.pt.x, hit.pt.y, hit.pt.z);
	Vec3 vN(hit.n.x, hit.n.y, hit.n.z);
	NGP_BloodPoolCopy(made.fRawNormal, vN);
	vN.Normalize();
	made.bCentreTerrain = hit.bTerrain != 0;
	if (!NGP_BloodPoolFinite(vC))
	{
		made.pszError = "bad centre";
		return;
	}
	// a normal that is not a finite unit vector would put every vertex
	// nowhere (the debug log reports it): against the projection instead
	if (!NGP_BloodPoolUnit(vN))
	{
		made.bFixedNormal = true;
		vN = -vD;
	}
	// a surface that faces the projection too little: a pool on a wall
	if (vN.Dot(-vD) < d.fMinUp)
	{
		made.pszError = "steep";
		return;
	}
	// the water a little over the surface: a point on it may lie on a vis
	// area's bottom face, and outside every vis area the sea level counts
	// (C3DEngine::GetWaterLevel), which an underground room can lie under
	Vec3 vWaterProbe = vC + vN * 0.1f;
	if (p3D->IsPointInWater(vWaterProbe))
	{
		made.pszError = "water";
		return;
	}

	// the tangent frame: world X laid on the plane, turned by the angle (the
	// world's axes laid on the plane when that is not a finite frame); a
	// flowing pool on a slope: the tangent downhill (gravity laid on the
	// plane), the pool stretched along it, a stream's room past its end
	Vec3 vT, vB;
	NGP_BloodPoolFrame(vN, d.fAngle, vT, vB, made.bFixedFrame);
	// [NGP] a strip in a plane frame: the tangent along the section's heading
	// in that frame (fAngle from its u towards its v) laid on the plane, so
	// the gloss reads the relief across the smear as on the ground
	if (d.nFrame)
	{
		float fA = DEG2RAD(d.fAngle);
		float fC = cosf(fA), fS = sinf(fA);
		Vec3 vH(frame.u[0] * fC + frame.v[0] * fS, frame.u[1] * fC + frame.v[1] * fS, frame.u[2] * fC + frame.v[2] * fS);
		Vec3 vT1 = vH - vN * vH.Dot(vN);
		float fL = vT1.GetLength();
		if (fL > 0.01f)
		{
			vT1 = vT1 * (1.0f / fL);
			Vec3 vB1 = vN.Cross(vT1);
			if (NGP_BloodPoolUnit(vT1) && NGP_BloodPoolUnit(vB1))
			{
				vT = vT1;
				vB = vB1;
			}
		}
	}
	float fSlope = sqrtf(vN.x * vN.x + vN.y * vN.y);
	// fEdge: the pool's coverage edge downhill, m from the centre (the
	// texture's along u, on the stretched half)
	float fStretch = 1, fStreamMax = 0, fSpread = 0, fEdge = 0;
	// a pool narrower than fStreamRef: its stream as much smaller (a corpse
	// pool's stream started past a small pool's edge: the user, 2026-10-28)
	float fStreamScale = 1;
	if (d.fStreamRef > 0 && d.fWidth < d.fStreamRef)
		fStreamScale = d.fWidth / d.fStreamRef;
	// the texture's turn in the frame (its cosine and sine): a flowing pool's
	// frame runs downhill, so its texture turns by the angle in it (every
	// pool on a slope lay the same way: the user, 2026-10-28); elsewhere the
	// frame itself turned
	float fTurnC = 1, fTurnS = 0;
	if (d.nFlow && fSlope >= d.fFlowMinSlope && fSlope > 0.01f)
	{
		Vec3 vDown = Vec3(0, 0, -1) + vN * vN.z;
		float fDl = vDown.GetLength();
		if (fDl > 1e-4f)
		{
			Vec3 vT1 = vDown * (1.0f / fDl);
			Vec3 vB1 = vN.Cross(vT1);
			if (NGP_BloodPoolUnit(vT1) && NGP_BloodPoolUnit(vB1))
			{
				vT = vT1;
				vB = vB1;
				float fA = DEG2RAD(d.fAngle);
				fTurnC = cosf(fA);
				fTurnS = sinf(fA);
				if (!(fabsf(fTurnC) <= 1 && fabsf(fTurnS) <= 1))
				{
					fTurnC = 1;
					fTurnS = 0;
				}
				fStretch = 1 + d.fFlowStretch * fSlope;
				// its length past the edge, and the way under the pool to it
				// (the stream starts under the pool)
				fEdge = d.fWidth * (d.fEdgeU - 0.5f) * (2 * fStretch - 1);
				fStreamMax = d.fStreamMax * fSlope * fStreamScale + fEdge * (1 - d.fStreamStart);
				fSpread = d.fFlowSpread * fSlope;
				if (fSpread > d.fFlowSpreadMax)
					fSpread = d.fFlowSpreadMax;
			}
		}
	}
	made.fSlope = fSlope;
	made.fStretch = fStretch;
	made.fSpread = fSpread;
	made.fStreamMax = fStreamMax;
	made.fStreamScale = fStreamScale;
	NGP_BloodPoolCopy(made.fT, vT);
	NGP_BloodPoolCopy(made.fB, vB);

	// the mesh: the surfaces in the pool's box (the square over the plane,
	// fUp over it and fDown under it), as the engine's decals take the
	// object's own triangles (a pool follows the ground, a splat wraps an
	// edge): the terrain's cells and the brushes' triangles, clipped to the
	// box and the water level at the centre
	SNGPBloodPoolBuild b;
	NGP_BloodPoolBuildInit(b, vC, vN, vT, vB, d.fWidth, d.fUp, d.fDown, d.fMinFace, d.fLift);
	b.fDepthGrow = d.fDepthGrow;
	if (d.nFlow)
	{
		b.fT1 = d.fWidth * (fStretch - 0.5f) + fStreamMax;
		b.fWallDepth = d.pszWallShader && d.fDripDepth > 0 && d.fDripDepth < 10 ? d.fDripDepth : 0;
		b.fWallFace = d.fDripWallFace;
		b.bSplit = fStretch > 1;
	}
	// [NGP] a ribbon section: the square around every corner of its strip (laid
	// on the plane straight down: the quads' columns cut it exactly), out by
	// the depth and a little
	// [NGP] a strip in a plane frame: its corners carried along the frame's w
	// onto the plane (the columns run along w)
	Vec3 vFW(frame.w[0], frame.w[1], frame.w[2]);
	float fFW = d.nFrame ? vFW.Dot(vN) : vN.z;
	if (d.nStrip >= 2 && fFW > 0.05f)
	{
		b.nStrip = d.nStrip;
		b.pStrip = d.afStrip;
		b.fStripV0 = d.fStripV0;
		b.fStripDV = d.fStripDV;
		if (d.nFrame)
		{
			b.bFrame = true;
			b.frame = frame;
		}
		float fT0 = 1e9f, fT1 = -1e9f, fHalf = 0;
		for (int i = 0; i < d.nStrip * 2; i++)
		{
			float x = d.afStrip[(i / 2) * 5 + (i & 1) * 2], y = d.afStrip[(i / 2) * 5 + (i & 1) * 2 + 1];
			Vec3 p;
			if (d.nFrame)
			{
				float afW[3];
				NGP_RibbonFromFrame(frame, x, y, 0, afW);
				Vec3 q(afW[0], afW[1], afW[2]);
				p = q - vFW * ((q - vC).Dot(vN) / fFW);
			}
			else
				p = Vec3(x, y, vC.z - (vN.x * (x - vC.x) + vN.y * (y - vC.y)) / vN.z);
			Vec3 r = p - vC;
			float t = r.Dot(vT), s = fabsf(r.Dot(vB));
			if (t < fT0) fT0 = t;
			if (t > fT1) fT1 = t;
			if (s > fHalf) fHalf = s;
		}
		float fM = 0.05f + d.fUp + d.fDown;
		b.fT0 = fT0 - fM;
		b.fT1 = fT1 + fM;
		b.fHalf = fHalf + fM;
	}
	else if (d.nStrip)
	{
		made.pszError = "steep";
		return;
	}
	b.fWater = p3D->GetWaterLevel(&vWaterProbe);
	b.bWater = b.fWater > WATER_LEVEL_UNKNOWN + 1;
	float lo[3], hi[3];
	NGP_BloodPoolBuildBox(b, lo, hi);
	NGP_BloodPoolTerrain(b, p3D, lo, hi);
	NGP_BloodPoolObjects(b, pW, lo, hi);
	made.nTerrainTris = b.nTerrainTris;
	made.nObjects = b.nObjects;
	made.nObjectTris = b.nObjectTris;
	made.nSkipped = b.nSkipped;
	made.nFacing = b.nFacing;
	made.nOutside = b.nOutside;
	made.bFull = b.bFull;
	made.nWallTris = b.nWallTris;
	if (b.inds.empty())
	{
		made.pszError = "empty";
		return;
	}
	for (int x = 0; x < 3; x++)
	{
		made.fBoxMin[x] = b.bmin[x];
		made.fBoxMax[x] = b.bmax[x];
	}
	// a vertex that is not finite or lies farther from the centre than the
	// box reaches: no pool (an invisible one would hold the engine's decal
	// off), the engine's decal instead
	float fReach = (d.fWidth * fStretch + fStreamMax) * (1 + d.fDepthGrow) + d.fUp + d.fDown + b.fWallDepth + 1;
	for (size_t q = 0; q < b.verts.size(); q++)
	{
		const Vec3 &p = b.verts[q].xyz;
		if (!NGP_BloodPoolFinite(p) || (p - vC).GetLength() > fReach)
			made.nBadVerts++;
	}
	if (made.nBadVerts)
	{
		made.pszError = "bad mesh";
		return;
	}

	IShader *pSh = pR->EF_LoadShader(d.pszShader, eSH_World, EF_SYSTEM);
	if (!pSh || (pSh->GetFlags() & EF_NOTFOUND))
	{
		made.pszError = "shader not found";
		return;
	}
	// a flowing pool's walls: their own chunk after the floor's, drawn with
	// the walls' shader (its drips); none without it
	IShader *pShWall = NULL;
	if (!b.wallInds.empty())
	{
		pShWall = pR->EF_LoadShader(d.pszWallShader, eSH_World, EF_SYSTEM);
		if (pShWall && (pShWall->GetFlags() & EF_NOTFOUND))
			pShWall = NULL;
	}
	int nFloorInds = (int)b.inds.size();
	if (pShWall)
		b.inds.insert(b.inds.end(), b.wallInds.begin(), b.wallInds.end());
	else
		made.nWallTris = 0;
	// room for both chunks' materials up front: a chunk's render element
	// keeps a pointer into the material list (CREOcLeaf::m_pChunk), which a
	// second chunk added past the room would move (list2::Add reallocates)
	int nVerts = (int)b.verts.size();
	CLeafBuffer *pLB = pR->CreateLeafBufferInitialized(&b.verts[0], nVerts, VERTEX_FORMAT_P3F_COL4UB_TEX2F,
		&b.inds[0], (int)b.inds.size(), R_PRIMV_TRIANGLES, "NGPBloodPool", eBT_Static, pShWall ? 2 : 1, 0);
	if (!pLB)
	{
		made.pszError = "no leaf buffer";
		return;
	}
	pLB->SetChunk(pSh, 0, nVerts, 0, nFloorInds);
	// the texture the shader's $FromRE layers read (a splat: the vanilla
	// decal's; 0 for a pool, whose shader names its own); then the walls'
	// chunk (a new one: SetShader sets every chunk's shader)
	pLB->SetShader(pSh, d.nTexture);
	if (pShWall)
		pLB->SetChunk(pShWall, 0, nVerts, nFloorInds, (int)b.wallInds.size(), 1, true);

	// indoors (in a vis area) or the sun hidden from the pool: no sun glint
	made.bIndoor = p3D->GetVisAreaFromPos(vC + vN * 0.3f) != NULL;
	float fSun = 0;
	if (d.fSunProbe > 0 && !made.bIndoor)
	{
		Vec3 vSun = p3D->GetSunPosition() - vC;
		if (vSun.GetLength() > 0.01f)
		{
			vSun.Normalize();
			ray_hit hs;
			if (vSun.z > 0.05f && vSun.Dot(vN) > 0.05f && !NGP_BloodPoolRay(pW, vC + vN * 0.1f, vSun * d.fSunProbe, hs))
				fSun = 1;
		}
	}

	float *bmin = b.bmin, *bmax = b.bmax;
	CNGPBloodPoolDraw *pDraw = new CNGPBloodPoolDraw;
	pDraw->m_pLB = pLB;
	pDraw->m_afData[0] = vT.x;
	pDraw->m_afData[1] = vT.y;
	pDraw->m_afData[2] = vT.z;
	pDraw->m_afData[3] = d.fGrowTime > 0.001f ? 0.02f : 1.0f;
	pDraw->m_afData[4] = vB.x;
	pDraw->m_afData[5] = vB.y;
	pDraw->m_afData[6] = vB.z;
	pDraw->m_afData[7] = fSun;
	pDraw->m_afData[8] = vN.x;
	pDraw->m_afData[9] = vN.y;
	pDraw->m_afData[10] = vN.z;
	pDraw->m_afData[11] = fTurnC;
	pDraw->m_afData[14] = pDraw->m_afData[13] = pDraw->m_afData[12] = 0;
	pDraw->m_afData[24] = vC.x;
	pDraw->m_afData[25] = vC.y;
	pDraw->m_afData[26] = vC.z;
	pDraw->m_afData[27] = 1.0f / d.fWidth;
	// the flow: the pool's coverage edge downhill (the texture's along u, on
	// the stretched half) and when the pool has spread there (its arrival
	// time there squared x the grow time: the spread is the square root of
	// the age over it), sooner by the downhill head start. The stream starts
	// under the pool, fStreamStart of the way from the centre to that edge
	// (the pool hides its start: the user, 2026-10-28), and sets off so that
	// its front comes out at the edge fStreamDelay s after the pool has
	// spread there, never before the pool has spread over its start (the
	// arrival time grows with the way out: its share of the edge's); its
	// front then stays behind the pool's spread. The drips' clock lags the
	// floor above by its arrival time squared x the grow time (in their
	// depth)
	float fStreamStart = 0, fStreamT0 = 0;
	if (fStreamMax > 0)
	{
		float fShare = fEdge / (d.fWidth * (fStretch - 0.5f));
		fShare = fShare < 0 ? 0.0f : (fShare > 1 ? 1.0f : fShare);
		float fArr = d.fEdgeArrival * (1 - fSpread * fShare);
		fStreamStart = fEdge * d.fStreamStart;
		float fSpeed = d.fStreamSpeed * fSlope * fStreamScale;
		fStreamT0 = d.fGrowTime * fArr * fArr + d.fStreamDelay - (fEdge - fStreamStart) / (fSpeed > 0.001f ? fSpeed : 0.001f);
		float fArr0 = fArr * d.fStreamStart;
		if (fStreamT0 < d.fGrowTime * fArr0 * fArr0)
			fStreamT0 = d.fGrowTime * fArr0 * fArr0;
	}
	pDraw->m_afData[28] = fStretch;
	pDraw->m_afData[29] = fStreamStart;
	// [NGP] a ribbon section: its start on the texture and its length on it
	// (NGPBloodRibbonVP's Ribbon; no flow)
	if (b.nStrip >= 2)
	{
		pDraw->m_afData[28] = d.fStripV0;
		pDraw->m_afData[29] = d.fStripDV;
	}
	pDraw->m_afData[32] = fTurnS;
	pDraw->m_afData[33] = fSpread;
	pDraw->m_afData[34] = b.fWallDepth;
	pDraw->m_afData[35] = b.fWallDepth > 0 ? d.fGrowTime * d.fDripSpeed / b.fWallDepth : 0.0f;
	// [NGP] a ribbon section (no flow: the slots are free): the fade of its
	// start and end, shares of the section (NGPBloodRibbonVP's Ribbon.zw)
	if (b.nStrip >= 2)
	{
		pDraw->m_afData[32] = NGP_BloodRibbonShare(d.fFadeIn);
		pDraw->m_afData[33] = NGP_BloodRibbonShare(d.fFadeOut);
	}
	// the stream's scale: its texture as much smaller (the vertex program's
	// FlowK.x; NGP_BloodPoolLamp clears the slot, Light puts it back)
	pDraw->m_afData[15] = fStreamScale;
	pDraw->m_fStreamScale = fStreamScale;
	// the stream it picks of the fStreamVariants side by side in the
	// texture (the user, 2026-10-28: "randomize them"): its u (slot 23,
	// LampCol.w; the lamp clears it, Light puts it back)
	int nVariants = d.nStreamVariants > 1 ? d.nStreamVariants : 1;
	int nPick = (int)(d.fStreamPick * nVariants);
	nPick = nPick < 0 ? 0 : (nPick >= nVariants ? nVariants - 1 : nPick);
	pDraw->m_fStreamU0 = (float)nPick / nVariants;
	pDraw->m_afData[23] = pDraw->m_fStreamU0;
	made.nStreamPick = nPick;
	pDraw->m_fStreamMax = fStreamMax;
	pDraw->m_fStreamSpeed = d.fStreamSpeed * fSlope * fStreamScale;
	pDraw->m_fStreamT0 = fStreamT0;
	pDraw->m_fDripDepth = b.fWallDepth;
	pDraw->m_fDripSpeed = d.fDripSpeed;
	pDraw->m_fDripDelay = d.fDripDelay;
	pDraw->m_vC = vC;
	pDraw->m_vN = vN;
	pDraw->m_nDraw = d.nDraw;
	pDraw->m_box = AABB(Vec3(bmin[0] - 0.2f, bmin[1] - 0.2f, bmin[2] - 0.2f), Vec3(bmax[0] + 0.2f, bmax[1] + 0.2f, bmax[2] + 0.5f));
	pDraw->m_fAlpha = 1;
	// the clock starts fAge s ago for a pool laid again from a save (the age
	// it had: grown, its stream and drips run on); 0 for a new one
	pDraw->m_fT0 = (pSystem->GetITimer() ? pSystem->GetITimer()->GetCurrTime() : 0) - d.fAge;
	pDraw->m_fGrowTime = d.fGrowTime;
	pDraw->m_fSun = fSun;
	pDraw->m_nVerts = nVerts;
	pDraw->m_nTris = (int)b.inds.size() / 3;
	pLB->SetRECustomData(pDraw->m_afData, 0, 1);

	// the entity at the centre (its sector or vis area), with a render state
	// (CEntity::RegisterInSector needs one) and the mesh's box standing out a
	// little (a flat box can be culled too eagerly)
	pEnt->SetPos(vC);
	pDraw->SetEntity(pEnt);
	pEnt->InitEntityRenderState();
	pEnt->SetContainer(pDraw);
	// The 3D engine files an entity under a vis area by its box's CENTRE
	// (CVisAreaManager::SetEntityArea). A pool's drip walls reach up to a metre
	// under the floor, which put the centre under the room's volume: the pool
	// was filed under no room and never drawn indoors, fresh or loaded (the
	// user's Carrier room, 2026-11-08: 4 wall triangles, the mesh 1 m deep; a
	// pool without walls, centre 0.15 m over the floor, drew). So the box's top
	// is raised until its centre is NGP_BLOOD_POOL_BOX_CENTRE over the centre
	// ray's hit; a box whose centre is over that already is as it was.
	float fBoxLo = bmin[2] - vC.z - 0.2f;
	float fBoxHi = bmax[2] - vC.z + 0.5f;
	if (fBoxLo + fBoxHi < 2 * NGP_BLOOD_POOL_BOX_CENTRE)
		fBoxHi = 2 * NGP_BLOOD_POOL_BOX_CENTRE - fBoxLo;
	pEnt->SetBBox(Vec3(bmin[0] - vC.x - 0.2f, bmin[1] - vC.y - 0.2f, fBoxLo),
		Vec3(bmax[0] - vC.x + 0.2f, bmax[1] - vC.y + 0.2f, fBoxHi));

	made.bMade = true;
	made.nVerts = pDraw->m_nVerts;
	made.nTris = pDraw->m_nTris;
	made.fCentre[0] = vC.x;
	made.fCentre[1] = vC.y;
	made.fCentre[2] = vC.z;
	made.fNormal[0] = vN.x;
	made.fNormal[1] = vN.y;
	made.fNormal[2] = vN.z;
	made.fSun = fSun;
}

bool NGP_BloodRibbonFade(ISystem *pSystem, int nEntityId, float fFadeIn, float fFadeOut)
{
	CNGPBloodPoolDraw *p = NGP_BloodPoolOf(pSystem, nEntityId);
	if (!p)
		return false;
	p->m_afData[32] = NGP_BloodRibbonShare(fFadeIn);
	p->m_afData[33] = NGP_BloodRibbonShare(fFadeOut);
	return true;
}

bool NGP_BloodPoolAlpha(ISystem *pSystem, int nEntityId, float fAlpha)
{
	CNGPBloodPoolDraw *p = NGP_BloodPoolOf(pSystem, nEntityId);
	if (!p)
		return false;
	p->m_fAlpha = fAlpha < 0 ? 0 : (fAlpha > 1 ? 1 : fAlpha);
	return true;
}

bool NGP_BloodPoolInfo(ISystem *pSystem, int nEntityId, float &fAlpha, float &fGrow, int &nVerts, int &nTris,
	int &nSubmitted, float &fSun, float &fLamp, float &fAmbient, int &nSubmittedCb)
{
	CNGPBloodPoolDraw *p = NGP_BloodPoolOf(pSystem, nEntityId);
	if (!p)
		return false;
	fAlpha = p->m_fAlpha;
	fGrow = p->m_afData[3];
	nVerts = p->m_nVerts;
	nTris = p->m_nTris;
	nSubmitted = p->m_nSubmitted;
	fSun = p->m_fSun;
	fLamp = p->m_fLamp;
	fAmbient = p->m_fAmbient;
	nSubmittedCb = p->m_nSubmittedCb;
	return true;
}

void NGP_BloodPoolStats(int &nPools, int &nSubmitted)
{
	nPools = (int)s_apPools.size();
	nSubmitted = s_nSubmittedTotal;
}

//////////////////////////////////////////////////////////////////////
// The engine's pool and hit splats
//////////////////////////////////////////////////////////////////////

bool NGP_BloodPoolVanilla(IScriptSystem *pSS, IEntity *pEntity, float x, float y, float z, float dx, float dy, float dz,
	const char *pszTable, float fDist)
{
	if (!pSS || !pEntity || !pEntity->GetScriptObject())
		return false;
	_SmartScriptObject pPools(pSS, true);
	if (!pSS->GetGlobalValue("NGP_BloodPools", pPools))
		return false;
	_SmartScriptObject pPos(pSS);
	pPos->SetValue("x", x);
	pPos->SetValue("y", y);
	pPos->SetValue("z", z);
	_SmartScriptObject pDir(pSS);
	pDir->SetValue("x", dx);
	pDir->SetValue("y", dy);
	pDir->SetValue("z", dz);
	if (!pSS->BeginCall("NGP_BloodPools", "OnVanilla"))
		return false;
	int nRet = 0;
	pSS->PushFuncParam(pPools);
	pSS->PushFuncParam(pEntity->GetScriptObject());
	pSS->PushFuncParam(pPos);
	pSS->PushFuncParam(pszTable ? pszTable : "");
	pSS->PushFuncParam(fDist);
	pSS->PushFuncParam(pDir);
	pSS->EndCall(nRet);
	return nRet == 1;
}

//////////////////////////////////////////////////////////////////////
// Life
//////////////////////////////////////////////////////////////////////

void NGP_BloodPoolRenderCallback()
{
	if (!s_pSystem || !s_pSystem->GetIRenderer())
		return;
	IRenderer *pR = s_pSystem->GetIRenderer();
	const CCamera &cam = s_pSystem->GetViewCamera();
	for (size_t i = 0; i < s_apPools.size(); i++)
		s_apPools[i]->OnRenderCallback(pR, s_pSystem->GetI3DEngine(), cam);
}

void NGP_BloodPoolInit(ISystem *pSystem)
{
	s_pSystem = pSystem;
}

// ~CXGame, while the renderer lives: the meshes go; containers that are
// still on entities are released later without one
void NGP_BloodPoolShutdown()
{
	for (size_t i = 0; i < s_apPools.size(); i++)
		s_apPools[i]->FreeMesh();
	s_pSystem = NULL;
}
