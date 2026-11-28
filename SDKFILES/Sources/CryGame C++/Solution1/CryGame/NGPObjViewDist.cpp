//////////////////////////////////////////////////////////////////////
// [NGP] The brush draw distance and the character detail. See
// NGPObjViewDist.h, Mods/FarCryNGPlus/specs/VIEW_DISTANCE_SPEC.md and
// CRYGAME_DLL_SPEC.md section 120.
//
// Calls only what CryGame already calls on the retail engine: IConsole::
// GetCVar, ICVar::GetFVal and ICVar::ForceSet (GameActionInput.cpp sets
// g_Gore and g_InstallerVersion with it), IRenderer::GetWidth / GetHeight.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <math.h>
#include <float.h>
#include "Game.h"
#include "ScriptObjectGame.h"
#include "NGPObjViewDistRules.h"
#include "NGPObjViewDist.h"

float NGP_HorPlusFov(float fFov4x3, int iWidth, int iHeight);	// XPlayer.cpp

// One cheat cvar NGPlus writes: its value before the first write and the
// value written last.
struct SNGPForcedCVar
{
	const char *szName;
	ICVar *pVar;
	float fBase;	// 0: not read yet
	float fSet;		// 0: never written
	int nWrites;
};

static SNGPForcedCVar g_NGPOVDVar = { "e_obj_view_dist_ratio", NULL, 0.0f, 0.0f, 0 };
static SNGPForcedCVar g_NGPLodVar = { "ca_LodBias", NULL, 0.0f, 0.0f, 0 };
static float g_fNGPOVDScale = 1.0f;	// the chosen multiple
static int   g_nNGPCharLod = 0;		// the chosen character detail
static int   g_nNGPOVDMP = 0;
static int   g_nNGPOVDLoads = 0;		// level loads that ran under a raised ratio
static bool  g_bNGPOVDRaised = false;	// the ratio is raised now (inside LoadLevel)
static float g_fNGPOVDLoadedScale = 1.0f;	// the multiple the loaded level's brushes were sorted with
static bool  g_bNGPOVDLevelBuilt = false;	// a level load ran since the start

void NGP_ObjViewDistSet(float fScale)
{
	g_fNGPOVDScale = NGP_ObjViewDistClamp(fScale);
}

void NGP_CharLodSet(int nLevel)
{
	g_nNGPCharLod = nLevel > 0 ? 1 : 0;
}

// The player's horizontal field of view on this screen, degrees (90 at 4:3).
static float NGP_OVDScreenFov(ISystem *pSystem)
{
	IRenderer *pRend = pSystem ? pSystem->GetIRenderer() : NULL;
	if (!pRend)
		return 90.0f;
	return NGP_HorPlusFov(DEG2RAD(90.0f), pRend->GetWidth(), pRend->GetHeight()) * (180.0f / 3.14159265f);
}

static ICVar *NGP_OVDGetVar(ISystem *pSystem, SNGPForcedCVar &v)
{
	if (!v.pVar && pSystem && pSystem->GetIConsole())
		v.pVar = pSystem->GetIConsole()->GetCVar(v.szName);
	return v.pVar;
}

// The cvar's value before NGPlus first wrote it (fDefault when unreadable).
static float NGP_OVDBase(ISystem *pSystem, SNGPForcedCVar &v, float fDefault)
{
	if (v.fBase == 0.0f)
	{
		ICVar *pVar = NGP_OVDGetVar(pSystem, v);
		v.fBase = pVar ? pVar->GetFVal() : 0.0f;
		if (!(v.fBase > 0.0f))
			v.fBase = fDefault;
	}
	return v.fBase;
}

// Writes fWant when it differs from the value written last: a write from the
// console or an autotest stays until the wanted value changes.
static void NGP_OVDWrite(CXGame *pGame, SNGPForcedCVar &v, float fWant, const char *szTag)
{
	if (fabsf(fWant - v.fSet) < 0.00001f)
		return;
	ICVar *pVar = NGP_OVDGetVar(pGame->GetSystem(), v);
	if (!pVar)
		return;
	char szValue[32];
	_snprintf(szValue, sizeof(szValue), "%.4f", fWant);
	szValue[sizeof(szValue) - 1] = 0;
	pVar->ForceSet(szValue);
	v.fSet = fWant;
	v.nWrites++;
	pGame->GetSystem()->GetILog()->Log("\001[NGP] %s %s = %s (base %.4f%s)",
		szTag, v.szName, szValue, v.fBase, g_nNGPOVDMP ? ", multiplayer" : "");
}

void NGP_ObjViewDistUpdate(CXGame *pGame)
{
	if (!pGame || !pGame->GetSystem())
		return;
	ISystem *pSystem = pGame->GetSystem();
	const bool bMP = pGame->IsMultiplayer();
	g_nNGPOVDMP = bMP ? 1 : 0;
	// nothing while Standard was never left: the cvar stays the engine's.
	// (e_obj_view_dist_ratio is raised only inside the level load:
	// NGP_ObjViewDistLevelLoadBegin / End.)
	if (g_nNGPCharLod != 0 || g_NGPLodVar.fSet != 0.0f)
	{
		const float fBase = NGP_OVDBase(pSystem, g_NGPLodVar, NGP_OVD_RETAIL_LOD);
		NGP_OVDWrite(pGame, g_NGPLodVar,
			NGP_CharLodTarget(fBase, g_nNGPCharLod, NGP_OVDScreenFov(pSystem), bMP), "CHARLOD");
	}
}

// Before C3DEngine::LoadLevel (XSystemBase.cpp): the ratio x the multiple, so
// the static sort of the load (CBasicArea::SortStaticInstancesBySize) caches
// the farther maximum in every brush and vegetation instance. Entities read
// the cvar every frame, and End gives it back right after the load.
void NGP_ObjViewDistLevelLoadBegin(CXGame *pGame)
{
	if (!pGame || !pGame->GetSystem())
		return;
	// the multiple this level is built with: a later change makes it stale
	// (NGP_ObjViewDistStale), whatever the load below writes
	g_fNGPOVDLoadedScale = g_fNGPOVDScale;
	g_bNGPOVDLevelBuilt = true;
	if (g_fNGPOVDScale == 1.0f)
		return;	// Standard: the cvar stays the engine's
	const bool bMP = pGame->IsMultiplayer();
	g_nNGPOVDMP = bMP ? 1 : 0;
	const float fBase = NGP_OVDBase(pGame->GetSystem(), g_NGPOVDVar, NGP_OVD_RETAIL_K);
	const float fWant = NGP_ObjViewDistTarget(fBase, g_fNGPOVDScale, bMP);
	if (fWant == fBase)
		return;	// multiplayer
	g_NGPOVDVar.fSet = 0.0f;	// write even when the last load wrote the same
	NGP_OVDWrite(pGame, g_NGPOVDVar, fWant, "OBJVIEWDIST load");
	g_bNGPOVDRaised = g_NGPOVDVar.fSet == fWant;
	if (g_bNGPOVDRaised)
		g_nNGPOVDLoads++;
}

// After C3DEngine::LoadLevel, on success and on failure: the engine's value
// back, so entities (props, vehicles, characters) keep the vanilla distance.
void NGP_ObjViewDistLevelLoadEnd(CXGame *pGame)
{
	if (!g_bNGPOVDRaised || !pGame || !pGame->GetSystem())
		return;
	g_bNGPOVDRaised = false;
	NGP_OVDWrite(pGame, g_NGPOVDVar, g_NGPOVDVar.fBase, "OBJVIEWDIST restored");
}

bool NGP_ObjViewDistStale()
{
	return g_bNGPOVDLevelBuilt && fabsf(g_fNGPOVDScale - g_fNGPOVDLoadedScale) > 0.0001f;
}

void NGP_ObjViewDistGetInfo(SNGPObjViewDistInfo &info, CXGame *pGame)
{
	ISystem *pSystem = pGame ? pGame->GetSystem() : NULL;
	info.fScale = g_fNGPOVDScale;
	info.fBase = g_NGPOVDVar.fBase;
	ICVar *pVar = NGP_OVDGetVar(pSystem, g_NGPOVDVar);
	info.fK = pVar ? pVar->GetFVal() : 0.0f;
	info.fSet = g_NGPOVDVar.fSet;
	info.nLoads = g_nNGPOVDLoads;
	info.nStale = NGP_ObjViewDistStale() ? 1 : 0;
	info.nWrites = g_NGPOVDVar.nWrites + g_NGPLodVar.nWrites;
	info.nMP = g_nNGPOVDMP;
	info.nLod = g_nNGPCharLod;
	info.fLodBase = g_NGPLodVar.fBase;
	pVar = NGP_OVDGetVar(pSystem, g_NGPLodVar);
	info.fLodBias = pVar ? pVar->GetFVal() : 0.0f;
	info.fLodSet = g_NGPLodVar.fSet;
	info.fFov = NGP_OVDScreenFov(pSystem);
}

//////////////////////////////////////////////////////////////////////
// Lua: Game:NGPSetObjViewDist(scale) -> 1 (a multiple of the retail
// e_obj_view_dist_ratio, clamped to 1..4, for the brushes and vegetation of
// the next level load)
int CScriptObjectGame::NGPSetObjViewDist(IFunctionHandler *pH)
{
	float fScale = 1.0f;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, fScale) || !_finite(fScale))
		return pH->EndFunctionNull();
	NGP_ObjViewDistSet(fScale);
	return pH->EndFunction(1);
}

// Lua: Game:NGPSetCharLod(level) -> 1 (0 Standard: the retail ca_LodBias;
// 1 High: the full model to 16 m; written at the next frame)
int CScriptObjectGame::NGPSetCharLod(IFunctionHandler *pH)
{
	int nLevel = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, nLevel))
		return pH->EndFunctionNull();
	NGP_CharLodSet(nLevel);
	return pH->EndFunction(1);
}

// Lua: Game:NGPObjViewDistInfo() -> { scale, base, k, set, loads, writes, mp,
// lod, lodbase, lodbias, lodset, fov }
int CScriptObjectGame::NGPObjViewDistInfo(IFunctionHandler *pH)
{
	SNGPObjViewDistInfo info;
	NGP_ObjViewDistGetInfo(info, m_pGame);
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->SetValue("scale", info.fScale);
	pTable->SetValue("base", info.fBase);
	pTable->SetValue("k", info.fK);
	pTable->SetValue("set", info.fSet);
	pTable->SetValue("loads", info.nLoads);
	pTable->SetValue("stale", info.nStale);
	pTable->SetValue("writes", info.nWrites);
	pTable->SetValue("mp", info.nMP);
	pTable->SetValue("lod", info.nLod);
	pTable->SetValue("lodbase", info.fLodBase);
	pTable->SetValue("lodbias", info.fLodBias);
	pTable->SetValue("lodset", info.fLodSet);
	pTable->SetValue("fov", info.fFov);
	return pH->EndFunction(*pTable);
}
