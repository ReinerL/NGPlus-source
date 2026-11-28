//////////////////////////////////////////////////////////////////////
// [NGP] Burnt ground under destroyed vehicles' wrecks. See NGPScorch.h,
// Mods/FarCryNGPlus/specs/SCORCH_SPEC.md and CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <vector>
#include <IEntitySystem.h>
#include <I3DEngine.h>
#include <IRenderer.h>
#include <IShader.h>
#include <LeafBuffer.h>
#include <VertexFormats.h>
#include "NGPScorch.h"
#include "NGPBloodPool.h"

#define NGP_SCORCH_MAX 64			// marks at once (Scorch.lua keeps scorch.max_marks + the fading ones)
#define NGP_SCORCH_MAX_VERTS 4096	// a grid of 64 x 64 heightmap points (ushort indices)
#define NGP_SCORCH_MAX_HALF 64.0f	// m: half size limit of a mark

struct SNGPScorchMark
{
	int nId;				// 0: a free slot
	CLeafBuffer *pLB;
	float fAlpha;
	AABB box;				// the mesh's box (world), for the view test
	int nVerts, nTris;
	int nSubmitted;			// frames the render callback added it to the scene
	// its rectangle and grid, for the burned-out cells (NGP_ScorchBurn)
	float cx, cy, ax, ay, hl, hw;
	int x0, y0, nx, ny, u;
	SNGPScorchBurnt burnt;		// what its burn changed
};

static SNGPScorchMark s_aMarks[NGP_SCORCH_MAX];
static int s_nNextId = 1;
static ISystem *s_pSystem = NULL;
static bool s_bCallback = false;
static bool s_bEditor = false;		// the Sandbox editor: marks never burn
static int s_nCallbacks = 0;
static int s_nSubmittedTotal = 0;
static int s_nLevelLoads = 0;

static SNGPScorchMark *NGP_ScorchFind(int nId)
{
	if (nId <= 0)
		return NULL;
	for (int i = 0; i < NGP_SCORCH_MAX; i++)
		if (s_aMarks[i].nId == nId)
			return &s_aMarks[i];
	return NULL;
}

static void NGP_ScorchFree(ISystem *pSystem, SNGPScorchMark &m)
{
	IRenderer *pR = pSystem ? pSystem->GetIRenderer() : NULL;
	if (m.pLB && pR)
		pR->DeleteLeafBuffer(m.pLB);
	memset(&m, 0, sizeof(m));
}

//////////////////////////////////////////////////////////////////////
// Footprint
//////////////////////////////////////////////////////////////////////

bool NGP_ScorchFootprint(ISystem *pSystem, int nEntityId, SNGPScorchFoot &f)
{
	memset(&f, 0, sizeof(f));
	if (!pSystem || !pSystem->GetIEntitySystem() || !pSystem->GetI3DEngine() || nEntityId <= 0 || nEntityId > 0xFFFF)
		return false;
	IEntity *pEnt = pSystem->GetIEntitySystem()->GetEntity((EntityId)nEntityId);
	if (!pEnt)
		return false;
	I3DEngine *p3D = pSystem->GetI3DEngine();

	Vec3 vMin, vMax;
	pEnt->GetLocalBBox(vMin, vMax);
	// an entity without geometry has the empty box (+99999 .. -99999)
	if (!(vMin.x <= vMax.x && vMin.y <= vMax.y && vMin.z <= vMax.z)
		|| vMax.x - vMin.x > 256 || vMax.y - vMin.y > 256 || vMax.z - vMin.z > 256)
		return false;
	Vec3 vPos = pEnt->GetPos();
	Vec3 vAng = pEnt->GetAngles();
	Matrix34 m = Matrix34::CreateRotationXYZ(Deg2Rad(vAng), vPos);
	Vec3 vOrg = m * Vec3(0, 0, 0);

	// the long side along the forward (local Y) laid on the ground; local X
	// when the body stands on its nose or tail; world X when on neither
	Vec3 vFwd = m * Vec3(0, 1, 0) - vOrg;
	float ax = vFwd.x, ay = vFwd.y;
	float len = sqrtf(ax * ax + ay * ay);
	if (len < 0.3f)
	{
		Vec3 vSide = m * Vec3(1, 0, 0) - vOrg;
		ax = vSide.x;
		ay = vSide.y;
		len = sqrtf(ax * ax + ay * ay);
	}
	if (len < 0.001f)
	{
		ax = 1;
		ay = 0;
		len = 1;
	}
	ax /= len;
	ay /= len;
	float px = -ay, py = ax;

	float l0 = 1e9f, l1 = -1e9f, w0 = 1e9f, w1 = -1e9f, zmin = 1e9f;
	for (int c = 0; c < 8; c++)
	{
		Vec3 vLocal((c & 1) ? vMax.x : vMin.x, (c & 2) ? vMax.y : vMin.y, (c & 4) ? vMax.z : vMin.z);
		Vec3 v = m * vLocal;
		float dx = v.x - vPos.x, dy = v.y - vPos.y;
		float l = dx * ax + dy * ay;
		float w = dx * px + dy * py;
		if (l < l0) l0 = l;
		if (l > l1) l1 = l;
		if (w < w0) w0 = w;
		if (w > w1) w1 = w;
		if (v.z < zmin) zmin = v.z;
	}
	float lc = (l0 + l1) * 0.5f, wc = (w0 + w1) * 0.5f;
	f.cx = vPos.x + ax * lc + px * wc;
	f.cy = vPos.y + ay * lc + py * wc;
	f.ax = ax;
	f.ay = ay;
	f.hl = (l1 - l0) * 0.5f;
	f.hw = (w1 - w0) * 0.5f;
	f.zmin = zmin;
	f.ground = p3D->GetTerrainElevation(f.cx, f.cy);
	Vec3 vCentre(f.cx, f.cy, f.ground + 0.1f);
	f.water = p3D->GetWaterLevel(&vCentre);
	f.bIndoor = p3D->GetVisAreaFromPos(Vec3(f.cx, f.cy, zmin + 0.5f)) != NULL;
	return true;
}

//////////////////////////////////////////////////////////////////////
// Mesh
//////////////////////////////////////////////////////////////////////

void NGP_ScorchCreate(ISystem *pSystem, const SNGPScorchDesc &d, SNGPScorchMade &made)
{
	memset(&made, 0, sizeof(made));
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	IRenderer *pR = pSystem ? pSystem->GetIRenderer() : NULL;
	if (!p3D || !pR)
	{
		made.pszError = "no engine";
		return;
	}
	SNGPScorchMark *pSlot = NULL;
	for (int i = 0; i < NGP_SCORCH_MAX && !pSlot; i++)
		if (s_aMarks[i].nId == 0)
			pSlot = &s_aMarks[i];
	if (!pSlot)
	{
		made.pszError = "too many marks";
		return;
	}
	if (!(d.hl > 0.01f && d.hw > 0.01f && d.hl <= NGP_SCORCH_MAX_HALF && d.hw <= NGP_SCORCH_MAX_HALF)
		|| !(fabsf(d.cx) < 1e6f && fabsf(d.cy) < 1e6f && fabsf(d.fLift) < 100.0f))
	{
		made.pszError = "bad size";
		return;
	}
	float alen = sqrtf(d.ax * d.ax + d.ay * d.ay);
	if (!(alen > 0.001f))
	{
		made.pszError = "bad axis";
		return;
	}
	float ax = d.ax / alen, ay = d.ay / alen;
	float px = -ay, py = ax;

	int u = p3D->GetHeightMapUnitSize();
	int nSize = p3D->GetTerrainSize();
	if (u < 1 || nSize < u)
	{
		made.pszError = "no terrain";
		return;
	}
	// the mark's box on the ground, snapped out to heightmap points
	float ex = fabsf(ax) * d.hl + fabsf(px) * d.hw;
	float ey = fabsf(ay) * d.hl + fabsf(py) * d.hw;
	int x0 = (int)floorf((d.cx - ex) / u) * u;
	int x1 = (int)ceilf((d.cx + ex) / u) * u;
	int y0 = (int)floorf((d.cy - ey) / u) * u;
	int y1 = (int)ceilf((d.cy + ey) / u) * u;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > nSize) x1 = nSize;
	if (y1 > nSize) y1 = nSize;
	int nx = (x1 - x0) / u + 1, ny = (y1 - y0) / u + 1;
	if (nx < 2 || ny < 2)
	{
		made.pszError = "off the map";
		return;
	}
	if (nx * ny > NGP_SCORCH_MAX_VERTS)
	{
		made.pszError = "too big";
		return;
	}

	std::vector<struct_VERTEX_FORMAT_P3F_COL4UB_TEX2F> verts(nx * ny);
	std::vector<unsigned char> hole(nx * ny);
	std::vector<ushort> inds;
	inds.reserve(6 * (nx - 1) * (ny - 1));
	bool bWater = d.fWaterLevel > WATER_LEVEL_UNKNOWN + 1;
	for (int i = 0; i < nx; i++)
	{
		for (int j = 0; j < ny; j++)
		{
			int x = x0 + i * u, y = y0 + j * u;
			struct_VERTEX_FORMAT_P3F_COL4UB_TEX2F &v = verts[i * ny + j];
			float zt = p3D->GetTerrainZ(x, y);
			// -1: a hole or off the map (the header's "7 = hole" is wrong)
			hole[i * ny + j] = p3D->GetTerrainSurfaceType(x, y) < 0 ? 1 : 0;
			v.xyz = Vec3((float)x, (float)y, zt + d.fLift);
			float dx = x - d.cx, dy = y - d.cy;
			v.st[0] = (dx * ax + dy * ay) / (2 * d.hl) + 0.5f;
			v.st[1] = (dx * px + dy * py) / (2 * d.hw) + 0.5f;
			float a = 1;
			if (bWater)
			{
				float h = zt - (d.fWaterLevel + d.fWaterClear);
				if (d.fWaterFade > 0.001f)
					a = h / d.fWaterFade;
				else
					a = h > 0 ? 1.0f : 0.0f;
				if (a < 0) a = 0;
				if (a > 1) a = 1;
			}
			v.color.bcolor[0] = 255;
			v.color.bcolor[1] = 255;
			v.color.bcolor[2] = 255;
			v.color.bcolor[3] = (unsigned char)(a * 255 + 0.5f);
		}
	}
	float bmin[3] = { 1e9f, 1e9f, 1e9f }, bmax[3] = { -1e9f, -1e9f, -1e9f };
	for (int i = 0; i + 1 < nx; i++)
	{
		for (int j = 0; j + 1 < ny; j++)
		{
			int q[4] = { i * ny + j, (i + 1) * ny + j, i * ny + j + 1, (i + 1) * ny + j + 1 };
			bool bSkip = false;
			float s0 = 1e9f, s1 = -1e9f, t0 = 1e9f, t1 = -1e9f;
			int nAlpha = 0;
			for (int k = 0; k < 4; k++)
			{
				const struct_VERTEX_FORMAT_P3F_COL4UB_TEX2F &v = verts[q[k]];
				if (hole[q[k]])
					bSkip = true;
				if (v.st[0] < s0) s0 = v.st[0];
				if (v.st[0] > s1) s1 = v.st[0];
				if (v.st[1] < t0) t0 = v.st[1];
				if (v.st[1] > t1) t1 = v.st[1];
				nAlpha += v.color.bcolor[3];
			}
			// a quad off the texture (it is clamped white there), under
			// water or over a hole adds nothing
			if (bSkip || s1 < 0 || s0 > 1 || t1 < 0 || t0 > 1 || nAlpha == 0)
				continue;
			// the terrain's own split: (x,y)(x+s,y)(x,y+s) and
			// (x+s,y)(x,y+s)(x+s,y+s) (terrain_sector_render.cpp strips)
			inds.push_back((ushort)q[0]);
			inds.push_back((ushort)q[1]);
			inds.push_back((ushort)q[2]);
			inds.push_back((ushort)q[1]);
			inds.push_back((ushort)q[3]);
			inds.push_back((ushort)q[2]);
			for (int k = 0; k < 4; k++)
			{
				const Vec3 &p = verts[q[k]].xyz;
				for (int a = 0; a < 3; a++)
				{
					if (p[a] < bmin[a]) bmin[a] = p[a];
					if (p[a] > bmax[a]) bmax[a] = p[a];
				}
			}
		}
	}
	if (inds.empty())
	{
		made.pszError = "empty";
		return;
	}

	IShader *pSh = pR->EF_LoadShader(d.pszShader, eSH_World, EF_SYSTEM);
	if (!pSh || (pSh->GetFlags() & EF_NOTFOUND))
	{
		// a missing name comes back as a shader of that name flagged not
		// found (CShader::mfForName), which would draw an untextured mesh
		made.pszError = "shader not found";
		return;
	}
	CLeafBuffer *pLB = pR->CreateLeafBufferInitialized(&verts[0], nx * ny, VERTEX_FORMAT_P3F_COL4UB_TEX2F,
		&inds[0], (int)inds.size(), R_PRIMV_TRIANGLES, "NGPScorch", eBT_Static, 1, 0);
	if (!pLB)
	{
		made.pszError = "no leaf buffer";
		return;
	}
	pLB->SetChunk(pSh, 0, nx * ny, 0, (int)inds.size());
	pLB->SetShader(pSh, 0);
	pLB->SetRECustomData(NULL, 0, 0);

	memset(pSlot, 0, sizeof(*pSlot));
	pSlot->nId = s_nNextId++;
	if (s_nNextId > 1000000000)
		s_nNextId = 1;
	pSlot->pLB = pLB;
	pSlot->fAlpha = 0;
	// the box stands up a metre: a flat box on the ground can be culled by
	// the coverage test of the scene as a whole (IsBoxOccluded past 48 m)
	pSlot->box = AABB(Vec3(bmin[0], bmin[1], bmin[2] - 0.5f), Vec3(bmax[0], bmax[1], bmax[2] + 1.0f));
	pSlot->nVerts = nx * ny;
	pSlot->nTris = (int)inds.size() / 3;
	pSlot->cx = d.cx;
	pSlot->cy = d.cy;
	pSlot->ax = ax;
	pSlot->ay = ay;
	pSlot->hl = d.hl;
	pSlot->hw = d.hw;
	pSlot->x0 = x0;
	pSlot->y0 = y0;
	pSlot->nx = nx;
	pSlot->ny = ny;
	pSlot->u = u;

	made.nId = pSlot->nId;
	made.nVerts = pSlot->nVerts;
	made.nTris = pSlot->nTris;
	for (int a = 0; a < 3; a++)
	{
		made.fMin[a] = bmin[a];
		made.fMax[a] = bmax[a];
	}
}

bool NGP_ScorchAlpha(int nId, float fAlpha)
{
	SNGPScorchMark *m = NGP_ScorchFind(nId);
	if (!m)
		return false;
	if (!(fAlpha > 0)) fAlpha = 0;	// NaN too
	if (fAlpha > 1) fAlpha = 1;
	m->fAlpha = fAlpha;
	return true;
}

bool NGP_ScorchRemove(ISystem *pSystem, int nId)
{
	SNGPScorchMark *m = NGP_ScorchFind(nId);
	if (!m)
		return false;
	NGP_ScorchFree(pSystem, *m);
	return true;
}

bool NGP_ScorchBurn(ISystem *pSystem, int nId, const SNGPScorchBurn &b, SNGPScorchBurnt &out)
{
	memset(&out, 0, sizeof(out));
	SNGPScorchMark *m = NGP_ScorchFind(nId);
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	if (!m || !p3D)
		return false;
	if (s_bEditor)
		return true;	// nothing burnt (NGP_ScorchInit)
	float fCore = b.fCore;
	int nSize = p3D->GetTerrainSize();
	int n = 0;
	float px = -m->ay, py = m->ax;
	for (int i = 0; i < m->nx; i++)
	{
		for (int j = 0; j < m->ny; j++)
		{
			int x = m->x0 + i * m->u, y = m->y0 + j * m->u;
			if (x <= 0 || y <= 0 || x >= nSize || y >= nSize)
				continue;
			float dx = x - m->cx, dy = y - m->cy;
			// -1 .. 1 across the rectangle along each axis
			float s = (dx * m->ax + dy * m->ay) / m->hl;
			float t = (dx * px + dy * py) / m->hw;
			if (!(s * s + t * t < fCore * fCore))
				continue;
			if (p3D->IsTerrainBurnedOut(x, y))
				continue;
			p3D->SetTerrainBurnedOut(x, y, true);
			n++;
		}
	}
	// the grass around the camera is made again on the next frame
	// (CDetailGrass::UpdateGrass resets its focus)
	if (n)
		p3D->UpdateDetailObjects();
	out.nPoints = n;
	NGP_ScorchVegBurn(pSystem, m->cx, m->cy, m->ax, m->ay, m->hl, m->hw, b, out);
	m->burnt.nPoints += out.nPoints;
	m->burnt.nRemoved += out.nRemoved;
	return true;
}

bool NGP_ScorchIsBurnedOut(ISystem *pSystem, int x, int y)
{
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	return p3D && p3D->IsTerrainBurnedOut(x, y);
}

int NGP_ScorchClear(ISystem *pSystem)
{
	int n = 0;
	for (int i = 0; i < NGP_SCORCH_MAX; i++)
	{
		if (s_aMarks[i].nId)
		{
			NGP_ScorchFree(pSystem, s_aMarks[i]);
			n++;
		}
	}
	return n;
}

void NGP_ScorchLevelLoad(ISystem *pSystem)
{
	NGP_ScorchClear(pSystem);
	// the 3D engine loads the vegetation and the heightmap again
	NGP_ScorchVegForget();
	s_nLevelLoads++;
}

bool NGP_ScorchInfo(int nId, float &fAlpha, int &nVerts, int &nTris, int &nSubmitted, SNGPScorchBurnt &burnt)
{
	SNGPScorchMark *m = NGP_ScorchFind(nId);
	if (!m)
		return false;
	burnt = m->burnt;
	fAlpha = m->fAlpha;
	nVerts = m->nVerts;
	nTris = m->nTris;
	nSubmitted = m->nSubmitted;
	return true;
}

void NGP_ScorchStats(int &nMarks, int &nCallbacks, int &nSubmitted, int &nLevelLoads)
{
	nMarks = 0;
	for (int i = 0; i < NGP_SCORCH_MAX; i++)
		if (s_aMarks[i].nId)
			nMarks++;
	nCallbacks = s_nCallbacks;
	nSubmitted = s_nSubmittedTotal;
	nLevelLoads = s_nLevelLoads;
}

//////////////////////////////////////////////////////////////////////
// Drawing
//////////////////////////////////////////////////////////////////////

// I3DEngine's render callback: inside C3DEngine::RenderScene, after the
// decals and particles, at render stack level 0 (not in water
// reflections), only while outdoor areas are seen.
static void NGP_ScorchRender(void *)
{
	ISystem *pSystem = s_pSystem;
	IRenderer *pR = pSystem ? pSystem->GetIRenderer() : NULL;
	if (!pR)
		return;
	s_nCallbacks++;
	const CCamera &cam = pSystem->GetViewCamera();
	for (int i = 0; i < NGP_SCORCH_MAX; i++)
	{
		SNGPScorchMark &m = s_aMarks[i];
		if (!m.nId || !m.pLB || !(m.fAlpha > 0.002f))
			continue;
		if (!cam.IsAABBVisibleFast(m.box))
			continue;
		CCObject *pObj = pR->EF_GetObject(true, -1);
		if (!pObj)
			continue;
		m.pLB->SetRECustomData(NULL, 0, m.fAlpha);
		m.pLB->AddRenderElements(pObj, 0, -1, 0, 0, NULL);
		m.nSubmitted++;
		s_nSubmittedTotal++;
	}
	// [NGP] the blood pools drawn this way too (NGPBloodPool.cpp): this is
	// the 3D engine's one render callback
	NGP_BloodPoolRenderCallback();
}

void NGP_ScorchInit(ISystem *pSystem, bool bEditor)
{
	s_pSystem = pSystem;
	s_bEditor = bEditor;
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	if (!p3D)
		return;
	p3D->SetRenderCallback(NGP_ScorchRender, NULL);
	s_bCallback = true;
}

void NGP_ScorchShutdown(ISystem *pSystem)
{
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	if (s_bCallback && p3D)
		p3D->SetRenderCallback(NULL, NULL);
	s_bCallback = false;
	// the game ends: the vegetation is not put back, only forgotten
	NGP_ScorchVegForget();
	NGP_ScorchClear(pSystem);
	s_pSystem = NULL;
}
