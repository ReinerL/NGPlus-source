//////////////////////////////////////////////////////////////////////
// [NGP] Tree budget. See NGPTreeBudget.h and CRYGAME_DLL_SPEC.md section 130.
//
// Calls only what CryGame already calls on the retail engine: IConsole::
// GetCVar, ICVar::GetFVal and ICVar::ForceSet (NGPObjViewDist.cpp),
// ITimer::GetFrameTime.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <math.h>
#include <float.h>
#include <IRenderer.h>
#include "NGPSkyGuard.h"
#include "NGPTreeBudget.h"
#include "NGPTreeBudgetRules.h"

#define NGP_TB_VIS_OBJECTS_OFS	0x21DC	// the retail CRenderer's m_RP.m_NumVisObjects (NGPSkyGuard.cpp's signatures compare it)
#define NGP_TB_EPS			0.0001f
#define NGP_TB_LOG_EVERY		2.0f	// seconds between log lines while the factor is under 1

static const char *s_szTBVar = "e_vegetation_sprites_distance_ratio";
static ICVar *s_pTBVar = NULL;
static int   s_nTBOn = 1;
static int   s_nTBHigh = 3600;
static int   s_nTBLow = 3000;
static float s_fTBFactor = 1.0f;
static float s_fTBBase = 0.0f;		// 0: not read yet
static float s_fTBLeft = 0.0f;		// the value the budget left in the cvar (0: none)
static float s_fTBCalm = 0.0f;		// seconds below the low mark
static float s_fTBFloor = 0.0f;		// the preset's own sprite ratio (Lua; 0: none)
static float s_fTBLogIn = 0.0f;
static int   s_nTBObjects = 0;
static SNGPTreeBudgetInfo s_TBCount;	// the counters of NGP_TreeBudgetGetInfo

static ICVar *NGP_TBVar(ISystem *pSystem)
{
	if (!s_pTBVar && pSystem && pSystem->GetIConsole())
		s_pTBVar = pSystem->GetIConsole()->GetCVar(s_szTBVar);
	return s_pTBVar;
}

static void NGP_TBResetCounters()
{
	s_TBCount.fMinFactor = s_fTBFactor;
	s_TBCount.nMaxObjects = 0;
	s_TBCount.nFrames = 0;
	s_TBCount.nOverHigh = 0;
	s_TBCount.nFull = 0;
}

static bool NGP_TBNear(float a, float b)
{
	return fabsf(a - b) <= NGP_TB_EPS * (fabsf(b) > 1.0f ? fabsf(b) : 1.0f);
}

// Reads the cvar: a value the budget did not leave there is the new base.
// Returns the cvar's value, -1 without the cvar.
static float NGP_TBTakeBase(ISystem *pSystem)
{
	ICVar *pVar = NGP_TBVar(pSystem);
	if (!pVar)
		return -1.0f;
	float fCur = pVar->GetFVal();
	if (!_finite(fCur))
		return -1.0f;
	if (s_fTBBase <= 0.0f || s_fTBLeft <= 0.0f || !NGP_TBNear(fCur, s_fTBLeft))
	{
		s_fTBBase = fCur;
		s_fTBLeft = fCur;
	}
	return fCur;
}

static void NGP_TBWrite(ISystem *pSystem, float fCur)
{
	float fWant = s_fTBBase * s_fTBFactor;
	if (NGP_TBNear(fCur, fWant))
	{
		s_fTBLeft = fCur;
		return;
	}
	char sz[32];
	_snprintf(sz, sizeof(sz), "%.5f", fWant);
	sz[sizeof(sz) - 1] = 0;
	s_pTBVar->ForceSet(sz);
	// the value as the cvar holds it (the string's rounding)
	s_fTBLeft = s_pTBVar->GetFVal();
}

// The lowest factor: the preset's own sprite ratio over the base, so the
// trees never switch nearer than the preset has them.
static float NGP_TBMinFactor()
{
	if (s_fTBFloor > 0.0f && s_fTBBase > 0.0f)
		return s_fTBFloor / s_fTBBase;
	return NGP_TB_MIN_FACTOR;
}

void NGP_TreeBudgetSet(int nOn, int nHigh, int nLow, float fFloor)
{
	s_fTBFloor = (fFloor > 0.0f && _finite(fFloor)) ? fFloor : 0.0f;
	s_nTBOn = nOn ? 1 : 0;
	if (nHigh > 100 && nHigh < NGP_TB_FULL)
		s_nTBHigh = nHigh;
	if (nLow > 0 && nLow < s_nTBHigh)
		s_nTBLow = nLow;
	else if (s_nTBLow >= s_nTBHigh)
		s_nTBLow = s_nTBHigh * 5 / 6;
}

void NGP_TreeBudgetTick(ISystem *pSystem, bool bPlay, void (*pfnLog)(const char *, ...))
{
	if (!pSystem)
		return;
	float fCur = NGP_TBTakeBase(pSystem);
	if (fCur < 0.0f)
		return;
	IRenderer *pRend = pSystem->GetIRenderer();
	const bool bArmed = NGP_SkyGuardState() == 1 && pRend;
	int nObj = -1;
	if (bPlay && bArmed)
	{
		__try
		{
			nObj = *(int *)((char *)pRend + NGP_TB_VIS_OBJECTS_OFS);
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			nObj = -1;
		}
		if (nObj > 0x10000)
			nObj = -1;
	}
	const float fOld = s_fTBFactor;
	float fDt = pSystem->GetITimer() ? pSystem->GetITimer()->GetFrameTime() : 0.0f;
	if (!bPlay || !s_nTBOn || nObj < 0)
	{
		// outside play (or off) the player's value at once
		if (s_fTBFactor != 1.0f && pfnLog)
			pfnLog("[NGP] TREEBUDGET off (%s): sprite ratio %.4f back", !bPlay ? "not in play" : (!s_nTBOn ? "Config" : "no object count"), s_fTBBase);
		s_fTBFactor = 1.0f;
		s_fTBCalm = 0.0f;
	}
	else
		s_fTBFactor = NGP_TreeBudgetStep(s_fTBFactor, nObj, s_nTBHigh, s_nTBLow, fDt, &s_fTBCalm, NGP_TBMinFactor());
	NGP_TBWrite(pSystem, fCur);
	if (nObj < 0)
		return;
	s_nTBObjects = nObj;

	// counted in play also while off (the autotest's comparison)
	if (s_TBCount.nFrames == 0)
		s_TBCount.fMinFactor = s_fTBFactor;
	s_TBCount.nFrames++;
	if (nObj >= s_nTBHigh)
		s_TBCount.nOverHigh++;
	if (nObj >= NGP_TB_FULL)
		s_TBCount.nFull++;
	if (nObj > s_TBCount.nMaxObjects)
		s_TBCount.nMaxObjects = nObj;
	if (s_fTBFactor < s_TBCount.fMinFactor)
		s_TBCount.fMinFactor = s_fTBFactor;

	if (pfnLog)
	{
		s_fTBLogIn -= fDt;
		const bool bLeft = fOld == 1.0f && s_fTBFactor < 1.0f;
		const bool bBack = fOld < 1.0f && s_fTBFactor == 1.0f;
		if (bLeft || bBack || (s_fTBFactor < 1.0f && s_fTBLogIn <= 0.0f))
		{
			s_fTBLogIn = NGP_TB_LOG_EVERY;
			pfnLog("[NGP] TREEBUDGET %d objects (marks %d / %d): factor %.3f, sprite ratio %.4f of %.4f",
				nObj, s_nTBHigh, s_nTBLow, s_fTBFactor, s_fTBBase * s_fTBFactor, s_fTBBase);
		}
	}
}

void NGP_TreeBudgetShutdown(ISystem *pSystem)
{
	float fCur = NGP_TBTakeBase(pSystem);
	s_fTBFactor = 1.0f;
	if (fCur >= 0.0f)
		NGP_TBWrite(pSystem, fCur);
	s_pTBVar = NULL;
}

float NGP_TreeBudgetBase(ISystem *pSystem, float fDefault)
{
	float fCur = NGP_TBTakeBase(pSystem);
	if (fCur < 0.0f)
		return fDefault;
	return s_fTBBase;
}

void NGP_TreeBudgetGetInfo(ISystem *pSystem, SNGPTreeBudgetInfo &info, bool bReset)
{
	float fCur = NGP_TBTakeBase(pSystem);
	info = s_TBCount;
	info.nOn = s_nTBOn;
	info.nArmed = NGP_SkyGuardState() == 1 ? 1 : 0;
	info.fFactor = s_fTBFactor;
	if (info.nFrames == 0)
		info.fMinFactor = s_fTBFactor;
	info.fBase = s_fTBBase;
	info.fCvar = fCur;
	info.nObjects = s_nTBObjects;
	info.nHigh = s_nTBHigh;
	info.nLow = s_nTBLow;
	if (bReset)
		NGP_TBResetCounters();
}

//////////////////////////////////////////////////////////////////////
// Lua bindings (CScriptObjectGame)
#include "Game.h"
#include "ScriptObjectGame.h"

// Lua: Game:NGPTreeBudget(on, high, low[, floor]) -> 1; floor: the
// Environment preset's own sprite ratio (the budget never goes under it)
int CScriptObjectGame::NGPTreeBudget(IFunctionHandler *pH)
{
	int nOn = 1, nHigh = 0, nLow = 0;
	float fFloor = 0.0f;
	if (pH->GetParamCount() < 3 || !pH->GetParam(1, nOn) || !pH->GetParam(2, nHigh) || !pH->GetParam(3, nLow))
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 4 && !pH->GetParam(4, fFloor))
		fFloor = 0.0f;
	NGP_TreeBudgetSet(nOn, nHigh, nLow, fFloor);
	return pH->EndFunction(1);
}

// Lua: Game:NGPVegetSpriteBase() -> the player's sprite ratio (the cvar
// without the budget's factor); nil without the cvar
int CScriptObjectGame::NGPVegetSpriteBase(IFunctionHandler *pH)
{
	float fBase = NGP_TreeBudgetBase(m_pSystem, -1.0f);
	if (fBase < 0.0f)
		return pH->EndFunctionNull();	// no cvar: Lua reads its own
	return pH->EndFunction(fBase);
}

// Lua: Game:NGPTreeBudgetInfo([reset]) -> { on, armed, factor, minfactor,
// base, cvar, objects, maxobjects, frames, overhigh, full, high, low };
// reset 1: the counters start again after the read
int CScriptObjectGame::NGPTreeBudgetInfo(IFunctionHandler *pH)
{
	int nReset = 0;
	if (pH->GetParamCount() >= 1)
		pH->GetParam(1, nReset);
	SNGPTreeBudgetInfo info;
	NGP_TreeBudgetGetInfo(m_pSystem, info, nReset != 0);
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->SetValue("on", info.nOn);
	pTable->SetValue("armed", info.nArmed);
	pTable->SetValue("factor", info.fFactor);
	pTable->SetValue("minfactor", info.fMinFactor);
	pTable->SetValue("base", info.fBase);
	pTable->SetValue("cvar", info.fCvar);
	pTable->SetValue("objects", info.nObjects);
	pTable->SetValue("maxobjects", info.nMaxObjects);
	pTable->SetValue("frames", info.nFrames);
	pTable->SetValue("overhigh", info.nOverHigh);
	pTable->SetValue("full", info.nFull);
	pTable->SetValue("high", info.nHigh);
	pTable->SetValue("low", info.nLow);
	return pH->EndFunction(*pTable);
}
