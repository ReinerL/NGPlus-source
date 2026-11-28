//////////////////////////////////////////////////////////////////////
// [NGP] Body shadows: what Scripts/NGPlus/BodyShadows.lua asks of the
// engine (Mods/FarCryNGPlus/specs/BODY_SHADOWS_SPEC.md, CRYGAME_DLL_SPEC.md
// section 122).
//
// The 3D engine draws a stencil shadow volume of every entity with
// ERF_CASTSHADOWVOLUME for every light with DLF_CASTSHADOW_VOLUME that
// reaches it (Cry3DEngine ObjManDrawEntity.cpp: the lamps that shadow the
// player's body); a level sets the flag on the entities its designer ticked
// (XSystemBase.cpp, CastShadowVolume). BodyShadows.lua gives it to the
// rigid bodies and pickups near the player, indoors; this file gives it:
//   Game:NGPShadowBodiesNear(x, y, z, r, max)  the bodies round a point
//   Game:NGPShadowVolume(entId, on, self)      the flags set / taken back
//   Game:NGPShadowVolumeForget()               the record dropped (a load)
//   Game:NGPFlashlightShadow(on, f, r, u, a)   the flashlight casts or not, from the chest pocket
// and keeps the record of the flags it set: a save leaves them out
// (NGP_BodyShadowSavedFlags), and a flag it did not set is never cleared.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <float.h>
#include <math.h>
#include <map>
#include <vector>
#include <algorithm>
#include <IEntitySystem.h>
#include <ICryAnimation.h>
#include <I3DEngine.h>
#include <IShader.h>
#include <IStatObj.h>
#include <IEntityRenderState.h>
#include <IScriptSystem.h>
#include "Game.h"
#include "WeaponClass.h"
#include "ScriptObjectGame.h"
#include "NGPBodyShadows.h"

#define NGP_BS_MAX_BODIES 128			// bodies one scan returns at most
#define NGP_BS_MAX_GATHER 512			// bodies one scan looks at before it sorts them (a safety bound)

// An entity whose shadow flags NGPlus set: the entity then and the flags it
// set (ERF_CASTSHADOWVOLUME, and ERF_SELFSHADOW when asked and the entity had
// none). The entity is compared as well as the id: an id is reused fast, and
// the entity that took it may have the level's own flags. Only compared,
// never used: a removed entity stays here until Lua takes the flags back.
struct SNGPShadowRec
{
	IEntity *pEnt;
	unsigned int nFlags;
};
static std::map<int, SNGPShadowRec> g_NGPShadowOurs;

// Game:NGPFlashlightShadow: the local player's flashlight casts stencil
// shadows from Jack's chest pocket: metres along the view's ground direction
// (forward), to its right (right; the left pocket is negative), along the
// world's up (up) from the eye, and its cone in degrees.
static bool g_bNGPFlashlightShadow = false;
static float g_fNGPFlashForward = 0.05f;
static float g_fNGPFlashRight = -0.12f;
static float g_fNGPFlashUp = -0.4f;
static float g_fNGPFlashAngle = 35.0f;

static const SNGPShadowRec *NGP_BodyShadowRecord(IEntity *pEnt)
{
	if (!pEnt)
		return NULL;
	std::map<int, SNGPShadowRec>::iterator it = g_NGPShadowOurs.find((int)pEnt->GetId());
	if (it == g_NGPShadowOurs.end() || it->second.pEnt != pEnt)
		return NULL;
	return &it->second;
}

static bool NGP_BodyShadowIsOurs(IEntity *pEnt)
{
	return NGP_BodyShadowRecord(pEnt) != NULL;
}

unsigned int NGP_BodyShadowSavedFlags(IEntity *pEnt, unsigned int nFlags)
{
	const SNGPShadowRec *pRec = NGP_BodyShadowRecord(pEnt);
	if (pRec)
		nFlags &= ~pRec->nFlags;
	return nFlags;
}

bool NGP_BodyShadowFlashlight()
{
	return g_bNGPFlashlightShadow;
}

bool NGP_BodyShadowFlashlightPlace(const Vec3 &vEye, const Vec3 &vDir, Vec3 &vOrigin, float &fAngle)
{
	if (!g_bNGPFlashlightShadow)
		return false;
	// the view's direction along the ground: the chest stays under the head when the view pitches
	float fx = vDir.x, fy = vDir.y;
	float fLen = sqrtf(fx * fx + fy * fy);
	if (fLen < 0.001f)
	{
		// straight up or down: no ground direction, the pocket under the eye
		fx = 0;
		fy = 0;
	}
	else
	{
		fx /= fLen;
		fy /= fLen;
	}
	// right of forward with z up: (fy, -fx, 0)
	vOrigin = vEye + Vec3(fx, fy, 0) * g_fNGPFlashForward + Vec3(fy, -fx, 0) * g_fNGPFlashRight + Vec3(0, 0, g_fNGPFlashUp);
	fAngle = g_fNGPFlashAngle;
	return true;
}

bool NGP_BodyShadowOwnFlashlight(const CDLight *pLight, IEntity *pEnt)
{
	if (!pLight || !pEnt || !g_bNGPFlashlightShadow)
		return false;
	if (!(pLight->m_Flags & DLF_CASTSHADOW_VOLUME) || !(pLight->m_Flags & DLF_PROJECT))
		return false;
	return pLight->m_pOwner == (IEntityRender *)pEnt;
}

// A body of NGPShadowBodiesNear before it is a Lua table: the nearest max of all are returned.
struct SNGPShadowBody
{
	float d2;				// squared distance to the point
	int id;
	const char *pszClass;
	float x, y, z;
	int indoor, hidden, flag, ours;
	float fSize;
	char szModel[256];		// the static object's file in lower case with '/' (what the Lua table of models is keyed by)
};

// A model's path as BodyShadowModels.lua keys it: lower case, forward slashes, no leading separator.
static void NGP_BodyShadowModelKey(const char *pszFile, char *pszOut, size_t nOut)
{
	size_t n = 0;
	if (pszFile)
	{
		while (*pszFile == '/' || *pszFile == '\\')
			pszFile++;
		for (; *pszFile && n + 1 < nOut; pszFile++, n++)
		{
			char c = *pszFile;
			if (c == '\\')
				c = '/';
			else if (c >= 'A' && c <= 'Z')
				c = (char)(c - 'A' + 'a');
			pszOut[n] = c;
		}
	}
	pszOut[n] = 0;
}

static bool NGP_BodyNearer(const SNGPShadowBody &a, const SNGPShadowBody &b)
{
	return a.d2 < b.d2;
}

// Game:NGPShadowBodiesNear(x, y, z, r, max) -> { { id, class, x, y, z, indoor, hidden, size, flag, ours, model }, ... }
//   the bodies the physics simulates round the point (rigid, asleep and awake; particles: the pickups of the
//   vanilla physics) within r, the nearest max (at most 128) first: entities with a static object drawn in
//   slot 0 and no container (not a player, a vehicle or a pool) nor a character model; indoor 1 in a vis
//   area; hidden 1 when the entity is hidden; size the longest side of its world box (m); flag 1 when it has
//   ERF_CASTSHADOWVOLUME, ours 1 when NGPlus set it, model the file of that static object in lower case with
//   '/' (the key of NGP_BodyShadowOpen: a model whose volume has open edges leaks). All of them within r are looked at and sorted (the
//   physics' list has no order): the cut is by distance. Nothing in multiplayer.
int CScriptObjectGame::NGPShadowBodiesNear(IFunctionHandler *pH)
{
	float x = 0, y = 0, z = 0, r = 0;
	int nMax = 64;
	if (pH->GetParamCount() < 4 || !pH->GetParam(1, x) || !pH->GetParam(2, y) || !pH->GetParam(3, z) || !pH->GetParam(4, r))
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 5)
		pH->GetParam(5, nMax);
	if (nMax < 1)
		nMax = 1;
	if (nMax > NGP_BS_MAX_BODIES)
		nMax = NGP_BS_MAX_BODIES;
	if (!(r > 0 && r <= 100) || !_finite(x) || !_finite(y) || !_finite(z))
		return pH->EndFunctionNull();
	if (m_pGame->IsMultiplayer())
		return pH->EndFunctionNull();
	IPhysicalWorld *pW = m_pSystem->GetIPhysicalWorld();
	I3DEngine *p3D = m_pSystem->GetI3DEngine();
	_SmartScriptObject pTable(m_pScriptSystem);
	if (!pW || !p3D)
		return pH->EndFunction(*pTable);
	std::vector<SNGPShadowBody> bodies;
	// the physics' list lives until its next query: every body is read before anything else asks
	IPhysicalEntity **pList = NULL;
	int n = pW->GetEntitiesInBox(vectorf(x - r, y - r, z - r), vectorf(x + r, y + r, z + r), pList,
		ent_sleeping_rigid | ent_rigid | ent_independent);
	for (int i = 0; i < n && (int)bodies.size() < NGP_BS_MAX_GATHER; i++)
	{
		IPhysicalEntity *pe = pList ? pList[i] : NULL;
		if (!pe || pe->GetiForeignData() != OT_ENTITY)
			continue;
		IEntity *pEnt = (IEntity *)pe->GetForeignData(OT_ENTITY);
		// one removed in this frame is still in the physics' list until the entity system deletes it
		if (!pEnt || pEnt->IsGarbage() || pEnt->GetContainer())
			continue;
		IEntityCharacter *pCh = pEnt->GetCharInterface();
		if (pCh && pCh->GetCharacter(0))
			continue;
		// a static object drawn in slot 0 (a taken pickup's is not)
		IStatObj *pStat = pEnt->GetEntityStatObj(0, NULL, true);
		if (!pStat)
			continue;
		Vec3 pos = pEnt->GetPos();
		float dx = pos.x - x, dy = pos.y - y, dz = pos.z - z;
		float d2 = dx * dx + dy * dy + dz * dz;
		if (d2 > r * r)
			continue;
		Vec3 mn, mx;
		pEnt->GetBBox(mn, mx);
		float fSize = mx.x - mn.x;
		if (mx.y - mn.y > fSize)
			fSize = mx.y - mn.y;
		if (mx.z - mn.z > fSize)
			fSize = mx.z - mn.z;
		SNGPShadowBody b;
		b.d2 = d2;
		b.id = (int)pEnt->GetId();
		b.pszClass = pEnt->GetEntityClassName();
		b.x = pos.x;
		b.y = pos.y;
		b.z = pos.z;
		b.indoor = p3D->GetVisAreaFromPos(pos + Vec3(0, 0, 0.1f)) ? 1 : 0;
		b.hidden = pEnt->IsHidden() ? 1 : 0;
		b.flag = (pEnt->GetRndFlags() & ERF_CASTSHADOWVOLUME) ? 1 : 0;
		b.ours = NGP_BodyShadowIsOurs(pEnt) ? 1 : 0;
		b.fSize = fSize;
		NGP_BodyShadowModelKey(pStat->GetFileName(), b.szModel, sizeof(b.szModel));
		bodies.push_back(b);
	}
	std::sort(bodies.begin(), bodies.end(), NGP_BodyNearer);
	for (size_t i = 0; i < bodies.size() && (int)i < nMax; i++)
	{
		const SNGPShadowBody &b = bodies[i];
		_SmartScriptObject pEntry(m_pScriptSystem);
		pEntry->SetValue("id", b.id);
		pEntry->SetValue("class", b.pszClass ? b.pszClass : "");
		pEntry->SetValue("x", b.x);
		pEntry->SetValue("y", b.y);
		pEntry->SetValue("z", b.z);
		pEntry->SetValue("indoor", b.indoor);
		pEntry->SetValue("hidden", b.hidden);
		pEntry->SetValue("size", b.fSize);
		pEntry->SetValue("flag", b.flag);
		pEntry->SetValue("ours", b.ours);
		if (b.szModel[0])
			pEntry->SetValue("model", b.szModel);
		pTable->SetAt((int)i + 1, *pEntry);
	}
	return pH->EndFunction(*pTable);
}

// Game:NGPShadowVolume(entId, on, self) -> 1 / nil
//   on 1: sets ERF_CASTSHADOWVOLUME on the entity and records it as NGPlus's, 1; nil when the entity is not
//   there or already has the flag of the level's own (never taken over), or in multiplayer. self 1 asks for
//   ERF_SELFSHADOW too, set and recorded only where the entity has none. A self-shadowing entity's volume is
//   drawn into the stencil before any light pass of that light (ObjManDrawEntity.cpp, the "SS" entities), so
//   every receiver's light pass is tested against it; without it the engine draws the light passes and the
//   volumes in turn, nearest the light first, and a floor whose box centre is nearer the light than the body
//   is lit before the body's volume is there (a flashlight's shadow lost; a lamp in the lightmaps takes its
//   light away in a pass after all volumes, so it shadows either way). The cost: the body shades its own
//   faces, which may show at the open edges of a model's mesh.
//   on 0: takes back the flags NGPlus set: the record goes, and they are cleared when the entity is still the
//   one they were set on (1); nil when there was no record or the entity is gone or another.
int CScriptObjectGame::NGPShadowVolume(IFunctionHandler *pH)
{
	int nId = 0, nOn = 0, nSelf = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, nId) || !pH->GetParam(2, nOn))
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 3)
		pH->GetParam(3, nSelf);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)nId);
	if (pEnt && pEnt->IsGarbage())
		pEnt = NULL;
	std::map<int, SNGPShadowRec>::iterator it = g_NGPShadowOurs.find(nId);
	if (!nOn)
	{
		if (it == g_NGPShadowOurs.end())
			return pH->EndFunctionNull();
		bool bMine = pEnt && it->second.pEnt == pEnt;
		if (bMine)
			pEnt->SetRndFlags(it->second.nFlags, false);
		g_NGPShadowOurs.erase(it);
		return bMine ? pH->EndFunction(1) : pH->EndFunctionNull();
	}
	if (!pEnt || m_pGame->IsMultiplayer())
		return pH->EndFunctionNull();
	if (it != g_NGPShadowOurs.end())
	{
		if (it->second.pEnt == pEnt)
		{
			// the self-shadow switch changed: only the bit NGPlus owns or may take
			if (nSelf && !(it->second.nFlags & ERF_SELFSHADOW) && !(pEnt->GetRndFlags() & ERF_SELFSHADOW))
			{
				it->second.nFlags |= ERF_SELFSHADOW;
				pEnt->SetRndFlags(ERF_SELFSHADOW, true);
			}
			else if (!nSelf && (it->second.nFlags & ERF_SELFSHADOW))
			{
				it->second.nFlags &= ~ERF_SELFSHADOW;
				pEnt->SetRndFlags(ERF_SELFSHADOW, false);
			}
			return pH->EndFunction(1);
		}
		// an id another entity took: the old record is stale
		g_NGPShadowOurs.erase(it);
	}
	// the level's own flag (the designer's CastShadowVolume): not NGPlus's to take over
	if (pEnt->GetRndFlags() & ERF_CASTSHADOWVOLUME)
		return pH->EndFunctionNull();
	SNGPShadowRec rec;
	rec.pEnt = pEnt;
	rec.nFlags = ERF_CASTSHADOWVOLUME;
	if (nSelf && !(pEnt->GetRndFlags() & ERF_SELFSHADOW))
		rec.nFlags |= ERF_SELFSHADOW;
	pEnt->SetRndFlags(rec.nFlags, true);
	g_NGPShadowOurs[nId] = rec;
	return pH->EndFunction(1);
}

// Game:NGPShadowVolumeForget() -> 1
//   drops the record of the flags NGPlus set (a load: the entities came back with the flags of the save,
//   which left NGPlus's out; a level: its ids start over).
int CScriptObjectGame::NGPShadowVolumeForget(IFunctionHandler *pH)
{
	g_NGPShadowOurs.clear();
	return pH->EndFunction(1);
}

// Game:NGPFlashlightShadow(on, forward, right, up, angle) -> 1
//   the local player's flashlight casts stencil shadows (on 1) or not, from Jack's chest pocket (the lore's
//   place of his flashlight): forward, right, up metres from the eye (forward and right along the view's
//   ground direction, up along the world's) and a cone of angle degrees; CPlayer::ProceedFLight reads them
//   every frame the light is on. The vanilla light sits 1 m behind the eye on the view's axis, where a shadow
//   falls straight behind what casts it and stays hidden. A value out of range is ignored; never in
//   multiplayer.
int CScriptObjectGame::NGPFlashlightShadow(IFunctionHandler *pH)
{
	int nOn = 0;
	float f = 0;
	int n = pH->GetParamCount();
	if (n >= 1)
		pH->GetParam(1, nOn);
	if (n >= 2 && pH->GetParam(2, f) && _finite(f) && f > -1 && f < 1)
		g_fNGPFlashForward = f;
	if (n >= 3 && pH->GetParam(3, f) && _finite(f) && f > -1 && f < 1)
		g_fNGPFlashRight = f;
	if (n >= 4 && pH->GetParam(4, f) && _finite(f) && f > -2 && f < 1)
		g_fNGPFlashUp = f;
	if (n >= 5 && pH->GetParam(5, f) && _finite(f) && f >= 5 && f <= 80)
		g_fNGPFlashAngle = f;
	g_bNGPFlashlightShadow = nOn != 0 && !m_pGame->IsMultiplayer();
	return pH->EndFunction(1);
}
