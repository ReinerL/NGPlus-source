//////////////////////////////////////////////////////////////////////
// [NGP] Burnt ground under vehicle wrecks: the level's vegetation under a
// mark burns. See NGPScorch.h, Mods/FarCryNGPlus/specs/SCORCH_SPEC.md and
// CRYGAME_DLL_SPEC.md.
//
// The 3D engine keeps the vegetation instances it loaded from the level's
// objects.lst (CTerrain::LoadStatObjInstances: a 4-byte record size, then
// 12-byte records x, y, z as ushort of 65536ths of the terrain size, the
// type id, the brightness, the scale) in its terrain sectors and offers no
// way to list them, so CryGame reads the same file. The instances at a
// point within the mark's core, all low enough and none AI cover, are
// removed (I3DEngine::RemoveStaticObject: every vegetation instance within
// 1 cm of the point, CBasicArea::Unload). Its type's size and cover flag
// come from I3DEngine::GetStatInstGroup.
//
// Nothing is put back: an instance AddStaticObject makes after the level
// load is never drawn (a terrain sector draws the lists
// CBasicArea::SortStaticInstancesBySize built at the level load; checked
// in game 2026-10-20). The vegetation comes back when the 3D engine loads
// the level again: CXGame loads the level anew for a save of the running
// level once vegetation was burnt (NGP_ScorchVegDirty), where it otherwise
// keeps the level and reloads the heightmap only (RestoreTerrainFromDisk).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <vector>
#include <algorithm>
#include <ICryPak.h>
#include <IConsole.h>
#include <I3DEngine.h>
#include <IStatObj.h>
#include "NGPScorch.h"

#define NGP_VEG_RECORD 12
// RemoveStaticObject takes every vegetation instance this close (2D)
#define NGP_VEG_SAME 0.01f
// objects.lst larger than this is not read (a 1 km level has ~100k records)
#define NGP_VEG_MAX_FILE (32 * 1024 * 1024)

struct SNGPVegInst
{
	float x, y, z, fScale;
	int nType;
	unsigned char ucState;		// 0 as loaded, 1 removed
};

struct SNGPVegType
{
	bool bKnown;
	bool bModel;				// the engine holds its model (else nothing was made)
	bool bCover;				// hideable: AI cover
	float fHeight;				// the model's box height (unscaled)
	float fRadius;
};

static std::vector<SNGPVegInst> s_aVeg;		// sorted by x
static std::vector<SNGPVegType> s_aVegTypes;
static char s_szVegFile[512];
static int s_nVegTerrain = 0;
static float s_fVegMinSize = 0;				// e_vegetation_min_size when read
static int s_nVegRemoved = 0;				// instances taken away on this level

static bool NGP_VegLess(const SNGPVegInst &a, const SNGPVegInst &b)
{
	return a.x < b.x;
}

// True when the records are of the level the 3D engine has loaded.
static bool NGP_VegSameLevel(I3DEngine *p3D)
{
	const char *pszFile = p3D->GetLevelFilePath("objects.lst");
	return pszFile && s_szVegFile[0] && p3D->GetTerrainSize() == s_nVegTerrain && strcmp(pszFile, s_szVegFile) == 0;
}

// The level's vegetation records, read once per level (objects.lst of the
// level the 3D engine has loaded). False when there are none.
static bool NGP_VegLoad(ISystem *pSystem)
{
	I3DEngine *p3D = pSystem->GetI3DEngine();
	ICryPak *pPak = pSystem->GetIPak();
	if (!p3D || !pPak)
		return false;
	const char *pszFile = p3D->GetLevelFilePath("objects.lst");
	int nSize = p3D->GetTerrainSize();
	if (!pszFile || nSize <= 0)
		return false;
	if (NGP_VegSameLevel(p3D))
		return !s_aVeg.empty();
	// another level: the last one's records go with it
	NGP_ScorchVegForget();
	strncpy(s_szVegFile, pszFile, sizeof(s_szVegFile) - 1);
	s_szVegFile[sizeof(s_szVegFile) - 1] = 0;
	s_nVegTerrain = nSize;
	// the loader skipped the instances smaller than this (at the level load)
	ICVar *pMin = pSystem->GetIConsole() ? pSystem->GetIConsole()->GetCVar("e_vegetation_min_size") : NULL;
	s_fVegMinSize = pMin ? pMin->GetFVal() : 0;

	FILE *f = pPak->FOpen(pszFile, "rb");
	if (!f)
		return false;
	std::vector<unsigned char> buf;
	long nLen = 0;
	if (pPak->FSeek(f, 0, SEEK_END) == 0)
		nLen = pPak->FTell(f);
	if (nLen > 4 && nLen <= NGP_VEG_MAX_FILE && pPak->FSeek(f, 0, SEEK_SET) == 0)
	{
		buf.resize(nLen);
		if (pPak->FRead(&buf[0], 1, nLen, f) != (size_t)nLen)
			buf.clear();
	}
	pPak->FClose(f);
	int nRecord = 0;
	if (buf.size() < 4)
		return false;
	memcpy(&nRecord, &buf[0], 4);
	if (nRecord != NGP_VEG_RECORD)
		return false;
	int nCount = (int)(buf.size() - 4) / NGP_VEG_RECORD;
	s_aVeg.reserve(nCount);
	float fK = nSize / 65536.0f;
	for (int i = 0; i < nCount; i++)
	{
		const unsigned char *rec = &buf[4 + i * NGP_VEG_RECORD];
		unsigned short ux, uy, uz;
		float fScale;
		memcpy(&ux, rec, 2);
		memcpy(&uy, rec + 2, 2);
		memcpy(&uz, rec + 4, 2);
		memcpy(&fScale, rec + 8, 4);
		SNGPVegInst v;
		v.x = ux * fK;
		v.y = uy * fK;
		v.z = uz * fK;
		v.fScale = fScale;
		v.nType = rec[6];
		v.ucState = 0;
		if (!(fScale > 0))
			continue;
		// at the map's edge: never under a mark, and RemoveStaticObject at
		// (0, 0, 0) would take every instance of its sectors
		if (!(v.x > 0) || !(v.y > 0) || !(v.x < nSize) || !(v.y < nSize))
			continue;
		if (!(v.z > 0))
			v.z = p3D->GetTerrainElevation(v.x, v.y);	// as the loader (GetZApr)
		s_aVeg.push_back(v);
	}
	std::sort(s_aVeg.begin(), s_aVeg.end(), NGP_VegLess);
	return !s_aVeg.empty();
}

// The size of vegetation type nType, from the 3D engine's group.
static const SNGPVegType *NGP_VegType(ISystem *pSystem, int nType)
{
	if (nType < 0 || nType > 255)
		return NULL;
	if ((int)s_aVegTypes.size() <= nType)
	{
		SNGPVegType t;
		memset(&t, 0, sizeof(t));
		s_aVegTypes.resize(nType + 1, t);
	}
	SNGPVegType &t = s_aVegTypes[nType];
	if (!t.bKnown)
	{
		t.bKnown = true;
		// room past the struct: the engine fills it field by field
		struct { IStatInstGroup g; char pad[256]; } buf;
		if (pSystem->GetI3DEngine()->GetStatInstGroup(nType, buf.g) && buf.g.pStatObj)
		{
			IStatObj *pObj = buf.g.pStatObj;
			t.bModel = true;
			t.fHeight = pObj->GetBoxMax().z - pObj->GetBoxMin().z;
			t.fRadius = pObj->GetRadius();
			t.bCover = buf.g.bHideability;
		}
	}
	return &t;
}

// 0: record v is no instance in the engine (the loader did not make it);
// 1: an instance the burn may take; -1: one that stays (a tree, AI cover).
static int NGP_VegVerdict(ISystem *pSystem, const SNGPVegInst &v, float fRemoveH)
{
	const SNGPVegType *pType = NGP_VegType(pSystem, v.nType);
	if (!pType || !pType->bModel)
		return 0;
	if (pType->fRadius * v.fScale < s_fVegMinSize)
		return 0;
	if (pType->bCover || !(pType->fHeight > 0) || !(pType->fHeight * v.fScale <= fRemoveH))
		return -1;
	return 1;
}

void NGP_ScorchVegBurn(ISystem *pSystem, float cx, float cy, float ax, float ay, float hl, float hw,
	const SNGPScorchBurn &b, SNGPScorchBurnt &out)
{
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	if (!p3D || !(hl > 0) || !(hw > 0) || !(b.fCore > 0) || !NGP_VegLoad(pSystem))
		return;
	float px = -ay, py = ax;
	float fReach = (hl > hw ? hl : hw) * b.fCore + 0.5f;
	SNGPVegInst key;
	memset(&key, 0, sizeof(key));
	key.x = cx - fReach;
	int nFirst = (int)(std::lower_bound(s_aVeg.begin(), s_aVeg.end(), key, NGP_VegLess) - s_aVeg.begin());
	int nCount = (int)s_aVeg.size();
	for (int i = nFirst; i < nCount && s_aVeg[i].x <= cx + fReach; i++)
	{
		const SNGPVegInst &v = s_aVeg[i];
		if (v.ucState)
			continue;
		float dx = v.x - cx, dy = v.y - cy;
		if (dy > fReach || dy < -fReach)
			continue;
		float s = (dx * ax + dy * ay) / hl;
		float t = (dx * px + dy * py) / hw;
		if (!(s * s + t * t < b.fCore * b.fCore))
			continue;
		// RemoveStaticObject takes every instance at the point: all of
		// them must be ones the burn may take
		int j0 = i, j1 = i;
		while (j0 > 0 && s_aVeg[j0 - 1].x > v.x - NGP_VEG_SAME)
			j0--;
		while (j1 + 1 < nCount && s_aVeg[j1 + 1].x < v.x + NGP_VEG_SAME)
			j1++;
		int nTake = 0;
		bool bKeep = false;
		for (int j = j0; j <= j1 && !bKeep; j++)
		{
			const SNGPVegInst &w = s_aVeg[j];
			float ex = w.x - v.x, ey = w.y - v.y;
			if (ex * ex + ey * ey >= NGP_VEG_SAME * NGP_VEG_SAME || w.ucState)
				continue;
			int nVerdict = NGP_VegVerdict(pSystem, w, b.fRemoveH);
			if (nVerdict < 0)
				bKeep = true;
			else if (nVerdict > 0)
				nTake++;
		}
		if (bKeep || !nTake)
			continue;
		// indoor vegetation (a vis area) is no ground of the mark
		if (p3D->GetVisAreaFromPos(Vec3(v.x, v.y, v.z + 0.5f)))
			continue;
		p3D->RemoveStaticObject(v.nType, Vec3(v.x, v.y, v.z));
		for (int j = j0; j <= j1; j++)
		{
			SNGPVegInst &w = s_aVeg[j];
			float ex = w.x - v.x, ey = w.y - v.y;
			if (ex * ex + ey * ey < NGP_VEG_SAME * NGP_VEG_SAME)
				w.ucState = 1;
		}
		out.nRemoved += nTake;
		s_nVegRemoved += nTake;
	}
}

bool NGP_ScorchVegDirty(ISystem *pSystem)
{
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	return p3D && s_nVegRemoved > 0 && NGP_VegSameLevel(p3D);
}

void NGP_ScorchVegForget()
{
	s_aVeg.clear();
	s_aVegTypes.clear();
	s_szVegFile[0] = 0;
	s_nVegTerrain = 0;
	s_fVegMinSize = 0;
	s_nVegRemoved = 0;
}
