//////////////////////////////////////////////////////////////////////
// [NGP] The character view distance. See NGPCharViewDist.h,
// Mods/FarCryNGPlus/specs/CHAR_VIEW_DIST_SPEC.md and CRYGAME_DLL_SPEC.md
// section 102.
//
// Calls only what CryGame already calls on the retail engine, but for
// GetRenderRadius: the entity iterator and containers (the save loop,
// Game:GetEntitiesInRange), IEntityRender::SetViewDistRatio /
// SetViewDistUnlimited (inline writes of the byte the save load already
// sets), GetDrawFrame and m_fWSMaxViewDist (members), ICVar::GetFVal and the
// timer. GetRenderRadius is a virtual of the first slots (the neighbours
// GetBBox and GetContainer are called all over CryGame).
// The cvar e_obj_view_dist_ratio is only read, never set.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <math.h>
#include <float.h>
#include <string.h>
#include <map>
#include <IEntitySystem.h>
#include <ITimer.h>
#include "Game.h"
#include "XPlayer.h"
#include "ScriptObjectGame.h"
#include "NGPCharViewDistRules.h"
#include "NGPCharViewDist.h"

#define NGP_CVD_SWEEP_INTERVAL 0.25f	// s of real time between two sweeps
#define NGP_CVD_DEFAULT_K      55.0f	// e_obj_view_dist_ratio of the retail Cry3DEngine

struct SNGPCVDEntry
{
	unsigned char uOrig;	// the level's own ratio byte
	unsigned char uSet;		// the byte the sweep left on the entity
	int           nSeen;	// the sweep that last met the character
};

static std::map<int, SNGPCVDEntry> g_NGPCVDEntries;
static float g_fNGPCVDMetres = 0.0f;
static float g_fNGPCVDNext = 0.0f;
static bool  g_bNGPCVDDirty = false;
static int   g_nNGPCVDSweeps = 0;
static float g_fNGPCVDK = NGP_CVD_DEFAULT_K;
static ISystem *g_pNGPCVDSystem = NULL;
static float g_fNGPCVDZoom = 1.0f;

void NGP_CharViewDistSet(float fMetres)
{
	if (fMetres != fMetres)	// NaN
		fMetres = 0.0f;
	if (fMetres == g_fNGPCVDMetres)
		return;
	g_fNGPCVDMetres = fMetres;
	g_bNGPCVDDirty = true;	// sweep at the next frame
}

float NGP_CharViewDistGet()
{
	return g_fNGPCVDMetres;
}

// e_obj_view_dist_ratio, read from the console (a cheat variable: Lua cannot
// read it, the C++ interface can); 55 when it is not there.
static float NGP_CVDReadK(ISystem *pSystem)
{
	static ICVar *s_pVar = NULL;
	if (!s_pVar && pSystem && pSystem->GetIConsole())
		s_pVar = pSystem->GetIConsole()->GetCVar("e_obj_view_dist_ratio");
	float fK = s_pVar ? s_pVar->GetFVal() : 0.0f;
	if (!(fK > 0.0f))
		fK = NGP_CVD_DEFAULT_K;
	return fK;
}

// The AI character of an entity, or NULL (not a player container, the local
// player, a human player in multiplayer).
static CPlayer *NGP_CVDCharacter(IEntity *pEnt)
{
	if (!pEnt)
		return NULL;
	IEntityContainer *pCnt = pEnt->GetContainer();
	CPlayer *pPlayer = NULL;
	if (!pCnt || !pCnt->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer) || !pPlayer)
		return NULL;
	if (!pPlayer->IsAI() || pPlayer->IsMyPlayer())
		return NULL;
	return pPlayer;
}

static void NGP_CVDSetByte(IEntity *pEnt, int nByte)
{
	if (nByte >= NGP_CVD_RATIO_UNLIMITED)
		pEnt->SetViewDistUnlimited();
	else
		pEnt->SetViewDistRatio(nByte);
}

// The entity ids start over with a level and a save load. A save load calls
// this before it knows the save is good: one that fails (a wrong version)
// leaves the old entities in the game, so the characters the sweep raised go
// back to the level's own ratio first and the next sweep meets them anew.
void NGP_CharViewDistReset()
{
	IEntitySystem *pES = g_pNGPCVDSystem ? g_pNGPCVDSystem->GetIEntitySystem() : NULL;
	if (pES)
	{
		for (std::map<int, SNGPCVDEntry>::iterator it = g_NGPCVDEntries.begin(); it != g_NGPCVDEntries.end(); ++it)
		{
			if (it->second.uSet == it->second.uOrig)
				continue;
			IEntity *pEnt = pES->GetEntity((EntityId)it->first);
			if (pEnt && pEnt->ucViewDistRatio == it->second.uSet)
				NGP_CVDSetByte(pEnt, (int)it->second.uOrig);
		}
	}
	g_NGPCVDEntries.clear();
	g_bNGPCVDDirty = g_fNGPCVDMetres != 0.0f;
}

static void NGP_CVDSweep(ISystem *pSystem)
{
	IEntitySystem *pES = pSystem->GetIEntitySystem();
	if (!pES)
		return;
	g_nNGPCVDSweeps++;
	g_fNGPCVDK = NGP_CVDReadK(pSystem);
	// the view's field of view (radians): the engine's zoom factor widens the metres
	g_fNGPCVDZoom = NGP_CVDZoom(pSystem->GetViewCamera().GetFov() * (180.0f / 3.14159265f));
	const bool bOff = g_fNGPCVDMetres == 0.0f;

	IEntityItPtr pIt = pES->GetEntityIterator();
	pIt->MoveFirst();
	IEntity *pEnt = NULL;
	while ((pEnt = pIt->Next()) != NULL)
	{
		if (!NGP_CVDCharacter(pEnt))
			continue;
		const int nId = (int)pEnt->GetId();
		const unsigned char uCur = pEnt->ucViewDistRatio;
		std::map<int, SNGPCVDEntry>::iterator it = g_NGPCVDEntries.find(nId);
		if (it == g_NGPCVDEntries.end())
		{
			if (bOff)
				continue;	// nothing forced, nothing to remember
			SNGPCVDEntry e = { uCur, uCur, g_nNGPCVDSweeps };
			it = g_NGPCVDEntries.insert(std::make_pair(nId, e)).first;
		}
		else if (uCur != it->second.uSet)
		{
			// somebody else wrote the ratio (the level's file, a save load):
			// that is the level's own value now
			it->second.uOrig = uCur;
		}
		it->second.nSeen = g_nNGPCVDSweeps;

		const int nWant = NGP_CVDWanted(it->second.uOrig, g_fNGPCVDMetres, pEnt->GetRenderRadius(), g_fNGPCVDK, g_fNGPCVDZoom);
		if (nWant != (int)uCur)
			NGP_CVDSetByte(pEnt, nWant);
		it->second.uSet = (unsigned char)nWant;
	}

	// characters not met this sweep are gone; with the distance off, a
	// character back on its own ratio needs no entry any more
	std::map<int, SNGPCVDEntry>::iterator it = g_NGPCVDEntries.begin();
	while (it != g_NGPCVDEntries.end())
	{
		std::map<int, SNGPCVDEntry>::iterator cur = it++;
		if (cur->second.nSeen != g_nNGPCVDSweeps || (bOff && cur->second.uSet == cur->second.uOrig))
			g_NGPCVDEntries.erase(cur);
	}
}

void NGP_CharViewDistUpdate(CXGame *pGame)
{
	if (!pGame || !pGame->GetSystem())
		return;
	if (g_fNGPCVDMetres == 0.0f && g_NGPCVDEntries.empty())
		return;	// off, nothing to give back
	g_pNGPCVDSystem = pGame->GetSystem();
	ITimer *pTimer = pGame->GetSystem()->GetITimer();
	if (!pTimer)
		return;
	const float fNow = pTimer->GetAsyncCurTime();
	// the clock going back (a new session of the timer) counts as due
	if (!g_bNGPCVDDirty && fNow < g_fNGPCVDNext && fNow > g_fNGPCVDNext - 2.0f * NGP_CVD_SWEEP_INTERVAL)
		return;
	g_fNGPCVDNext = fNow + NGP_CVD_SWEEP_INTERVAL;
	g_bNGPCVDDirty = false;
	NGP_CVDSweep(pGame->GetSystem());
}

unsigned char NGP_CharViewDistSavedRatio(IEntity *pEnt, unsigned char uVanilla)
{
	if (!pEnt || g_NGPCVDEntries.empty())
		return uVanilla;
	std::map<int, SNGPCVDEntry>::iterator it = g_NGPCVDEntries.find((int)pEnt->GetId());
	if (it == g_NGPCVDEntries.end())
		return uVanilla;
	// only a ratio the sweep set and still holds is forced
	if (it->second.uSet == it->second.uOrig || pEnt->ucViewDistRatio != it->second.uSet)
		return uVanilla;
	return NGP_CVDSaved(it->second.uOrig);
}

void NGP_CharViewDistGetInfo(SNGPCharViewDistInfo &info, ISystem *pSystem)
{
	info.fMetres = g_fNGPCVDMetres;
	// read now: no sweep runs while the distance is off and nothing is held
	info.fK = pSystem ? NGP_CVDReadK(pSystem) : g_fNGPCVDK;
	info.fZoom = pSystem ? NGP_CVDZoom(pSystem->GetViewCamera().GetFov() * (180.0f / 3.14159265f)) : g_fNGPCVDZoom;
	info.nTracked = (int)g_NGPCVDEntries.size();
	info.nForced = 0;
	for (std::map<int, SNGPCVDEntry>::iterator it = g_NGPCVDEntries.begin(); it != g_NGPCVDEntries.end(); ++it)
		if (it->second.uSet != it->second.uOrig)
			info.nForced++;
	info.nSweeps = g_nNGPCVDSweeps;
}

bool NGP_CharViewDistEntityInfo(CXGame *pGame, IEntity *pEnt, SNGPCharViewDistEntity &out)
{
	if (!pGame || !pEnt)
		return false;
	ISystem *pSystem = pGame->GetSystem();
	const float fK = NGP_CVDReadK(pSystem);
	out.nRatio = (int)pEnt->ucViewDistRatio;
	out.nOrig = out.nRatio;
	out.bTracked = false;
	std::map<int, SNGPCVDEntry>::iterator it = g_NGPCVDEntries.find((int)pEnt->GetId());
	if (it != g_NGPCVDEntries.end())
	{
		out.nOrig = (int)it->second.uOrig;
		out.bTracked = true;
	}
	out.fRadius = pEnt->GetRenderRadius();
	out.fMaxDist = NGP_CVDDistance(out.nRatio, out.fRadius, fK);
	out.fEngineMax = pEnt->m_fWSMaxViewDist;	// what the 3D engine last set from CEntity::GetMaxViewDist
	int nFrame = pSystem && pSystem->GetIRenderer() ? (int)pSystem->GetIRenderer()->GetFrameID() : 0;
	out.nDrawAge = nFrame - pEnt->GetDrawFrame(0);
	return true;
}

//////////////////////////////////////////////////////////////////////
// Lua: Game:NGPSetCharViewDist(metres) -> 1 (0 level, > 0 metres, < 0 unlimited)
int CScriptObjectGame::NGPSetCharViewDist(IFunctionHandler *pH)
{
	float fMetres = 0.0f;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, fMetres) || !_finite(fMetres))
		return pH->EndFunctionNull();
	NGP_CharViewDistSet(fMetres);
	return pH->EndFunction(1);
}

// Lua: Game:NGPCharViewDistInfo([entityId]) -> { metres, k, zoom, tracked, forced,
// sweeps [, ratio, orig, radius, maxdist, enginemax, drawage, held] }
int CScriptObjectGame::NGPCharViewDistInfo(IFunctionHandler *pH)
{
	SNGPCharViewDistInfo info;
	NGP_CharViewDistGetInfo(info, m_pSystem);
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->SetValue("metres", info.fMetres);
	pTable->SetValue("k", info.fK);
	pTable->SetValue("zoom", info.fZoom);
	pTable->SetValue("tracked", info.nTracked);
	pTable->SetValue("forced", info.nForced);
	pTable->SetValue("sweeps", info.nSweeps);
	int nId = 0;
	if (pH->GetParamCount() >= 1 && pH->GetParam(1, nId) && nId > 0 && m_pEntitySystem)
	{
		IEntity *pEnt = m_pEntitySystem->GetEntity((EntityId)nId);
		SNGPCharViewDistEntity e;
		if (pEnt && NGP_CharViewDistEntityInfo(m_pGame, pEnt, e))
		{
			pTable->SetValue("ratio", e.nRatio);
			pTable->SetValue("orig", e.nOrig);
			pTable->SetValue("radius", e.fRadius);
			pTable->SetValue("maxdist", e.fMaxDist);
			pTable->SetValue("enginemax", e.fEngineMax);
			pTable->SetValue("drawage", e.nDrawAge);
			pTable->SetValue("held", e.bTracked ? 1 : 0);
		}
	}
	return pH->EndFunction(*pTable);
}
