//////////////////////////////////////////////////////////////////////
// [NGP] NGPlus loading screen -- see NGPLoadingScreen.h,
// Mods/FarCryNGPlus/specs/LOADING_SCREEN_SPEC.md and CRYGAME_DLL_SPEC.md 57.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "Game.h"
#include "NGPLoadingScreen.h"
#include "NGPScreenCapture.h"
#include "NGPLoadingScreenInt.h"

NGPLoadState g_NGPLoad;	// zero at start; texture ids are set by NGP_LoadInitOnce
static string s_sSave;		// CXGame::Load's file, for the next load
static bool s_bInit = false;

static void NGP_LoadInitOnce()
{
	if (s_bInit)
		return;
	s_bInit = true;
	NGPLoadTex *aTex[5] = { &g_NGPLoad.texBg, &g_NGPLoad.texPhoto, &g_NGPLoad.texMap, &g_NGPLoad.texSweep, &g_NGPLoad.texRings };
	for (int i = 0; i < 5; i++)
	{
		aTex[i]->pPic = NULL;
		aTex[i]->nId = -1;
	}
	g_NGPLoad.nRange = NGP_LOAD_RANGE_UNKNOWN;
	g_NGPLoad.fFixed = -1.0f;
}

//////////////////////////////////////////////////////////////////////
// Small helpers
//////////////////////////////////////////////////////////////////////


static float NGP_LoadNum(IScriptObject *pT, const char *szKey, float fDefault)
{
	float f = fDefault;
	if (pT && pT->GetValue(szKey, f))
		return f;
	return fDefault;
}

static NGPLoadColor NGP_LoadColor(IScriptSystem *pSS, IScriptObject *pT, const char *szKey, NGPLoadColor cDefault)
{
	if (!pT)
		return cDefault;
	_SmartScriptObject pC(pSS, true);
	if (!pT->GetValue(szKey, *pC))
		return cDefault;
	NGPLoadColor c = cDefault;
	pC->GetValue("r", c.r);
	pC->GetValue("g", c.g);
	pC->GetValue("b", c.b);
	return c;
}

static void NGP_LoadText(CXGame *pGame, IScriptObject *pT, const char *szKey, wstring &w)
{
	w.clear();
	const char *sz = NULL;
	if (pT && pT->GetValue(szKey, sz) && sz && sz[0])
		pGame->m_StringTableMgr.Localize(sz, w);
}

// Loads a texture as System:LoadImage does (FT_NOREMOVE: a level unloaded
// during the load cannot free it; bound once, clamped), not streamed: the
// first frame has it. bOwn: only this screen uses it (freed at the end).
static void NGP_LoadTexture(IRenderer *pRenderer, const char *szPath, NGPLoadTex &t, bool bOwn, bool bCountMissing = true)
{
	t.pPic = NULL;
	t.nId = -1;
	t.bOwn = false;
	if (!szPath || !szPath[0] || !pRenderer)
		return;
	ITexPic *pPic = pRenderer->EF_LoadTexture(szPath, FT_NOREMOVE | FT_NORESIZE | FT_NOSTREAM, 0, eTT_Base);
	if (!pPic || (pPic->GetFlags() & FT_NOTFOUND))
	{
		// the renderer's shared "not found" texture is never released
		if (bCountMissing)
			g_NGPLoad.nTexMissing++;
		GetISystem()->GetILog()->Log("\001[NGP] LOADSCREEN texture missing: %s", szPath);
		return;
	}
	t.pPic = pPic;
	t.nId = pPic->GetTextureID();
	t.bOwn = bOwn;
	pRenderer->SetTexture(t.nId);
	pRenderer->SetTexClampMode(true);
	g_NGPLoad.nTexLoaded++;
}

// STexPic::Release(0) returns at once for FT_NOREMOVE and Release(1) deletes
// whatever the reference count (TexMan.cpp): only the screen's own textures
// go (background, picture, radar); the maps and perk icons stay, as the PDA
// keeps them loaded anyway.
static void NGP_FreeTexture(NGPLoadTex &t)
{
	if (t.pPic && t.bOwn)
		t.pPic->Release(1);
	t.pPic = NULL;
	t.nId = -1;
	t.bOwn = false;
}

static void NGP_LoadFreeAll()
{
	NGP_FreeTexture(g_NGPLoad.texBg);
	NGP_FreeTexture(g_NGPLoad.texPhoto);
	NGP_FreeTexture(g_NGPLoad.texMap);
	NGP_FreeTexture(g_NGPLoad.texSweep);
	NGP_FreeTexture(g_NGPLoad.texRings);
	for (int i = 0; i < g_NGPLoad.nPerks; i++)
		NGP_FreeTexture(g_NGPLoad.aPerks[i].tex);
	g_NGPLoad.nPerks = 0;
	g_NGPLoad.nTips = 0;
	// the objectives stay (only text) for the stats after the load, until
	// the next load begins (NGP_LoadBegin)
}

static bool NGP_DeviceIsLost(IRenderer *pRenderer)
{
	int *pLost = pRenderer ? (int *)pRenderer->EF_Query(EFQ_DeviceLost, 0) : NULL;
	return pLost && (*pLost & 0xFF);
}

//////////////////////////////////////////////////////////////////////
// Data from Lua: NGP_LoadingScreen_Info(level, save) -> table or nil
//////////////////////////////////////////////////////////////////////

static void NGP_LoadLayoutRead(IScriptSystem *pSS, IScriptObject *pT)
{
	NGPLoadLayout &L = g_NGPLoad.L;
	L.fPanelWMax = NGP_LoadNum(pT, "panel_w_max", 900.0f);
	L.fMargin = NGP_LoadNum(pT, "margin", 36.0f);
	L.fPanelY = NGP_LoadNum(pT, "panel_y", 39.0f);
	L.fPanelH = NGP_LoadNum(pT, "panel_h", 468.0f);
	L.fPad = NGP_LoadNum(pT, "pad", 20.0f);
	L.fHeadFont = NGP_LoadNum(pT, "head_font", 13.0f);
	L.fHeadSpacing = NGP_LoadNum(pT, "head_spacing", 1.0f);
	L.fTitleFont = NGP_LoadNum(pT, "title_font", 48.0f);
	L.fTitleSpacing = NGP_LoadNum(pT, "title_spacing", 0.0f);
	L.fBriefFont = NGP_LoadNum(pT, "brief_font", 13.0f);
	L.fBriefLine = NGP_LoadNum(pT, "brief_line", 17.0f);
	L.fMapFrac = NGP_LoadNum(pT, "map_frac", 0.42f);
	L.fMapZoom = NGP_LoadNum(pT, "map_zoom", 1.55f);
	if (L.fMapZoom < 1.0f)
		L.fMapZoom = 1.0f;
	L.fMapBright = NGP_LoadNum(pT, "map_bright", 0.72f);
	L.fPhotoAspect = NGP_LoadNum(pT, "photo_aspect", 2.3f);
	L.fCharFont = NGP_LoadNum(pT, "char_font", 15.0f);
	L.fXPH = NGP_LoadNum(pT, "xp_h", 12.0f);
	L.fXPFont = NGP_LoadNum(pT, "xp_font", 10.0f);
	L.fPerkIcon = NGP_LoadNum(pT, "perk_icon", 22.0f);
	L.fPerkGap = NGP_LoadNum(pT, "perk_gap", 6.0f);
	L.fLabelFont = NGP_LoadNum(pT, "label_font", 9.0f);
	L.fTipH = NGP_LoadNum(pT, "tip_h", 54.0f);
	L.fTipFont = NGP_LoadNum(pT, "tip_font", 13.5f);
	L.fTipLine = NGP_LoadNum(pT, "tip_line", 15.0f);
	L.fTipLabelFont = NGP_LoadNum(pT, "tip_label_font", 10.0f);
	L.fTipSeconds = NGP_LoadNum(pT, "tip_seconds", 7.0f);
	L.fBarGap = NGP_LoadNum(pT, "bar_gap", 14.0f);
	L.fBarH = NGP_LoadNum(pT, "bar_h", 7.0f);
	L.fBarSegGap = NGP_LoadNum(pT, "bar_seg_gap", 2.5f);
	L.fPctFont = NGP_LoadNum(pT, "pct_font", 16.0f);
	L.fStatusFont = NGP_LoadNum(pT, "status_font", 11.0f);
	L.nBarSegments = (int)NGP_LoadNum(pT, "bar_segments", 30.0f);
	if (L.nBarSegments < 1)
		L.nBarSegments = 1;
	L.fSweepDegPerSec = NGP_LoadNum(pT, "sweep_deg_per_s", 90.0f);
	L.fBgBright = NGP_LoadNum(pT, "bg_bright", 0.42f);
	L.fPanelAlpha = NGP_LoadNum(pT, "panel_alpha", 0.84f);
	L.fCorner = NGP_LoadNum(pT, "corner", 10.0f);
	L.fCornerW = NGP_LoadNum(pT, "corner_w", 1.6f);
	L.fBorderW = NGP_LoadNum(pT, "border_w", 0.8f);
	L.fMarker = NGP_LoadNum(pT, "marker", 9.0f);
	L.fFrameMs = NGP_LoadNum(pT, "frame_ms", 33.0f);
	L.fObjBox = NGP_LoadNum(pT, "obj_box", 9.0f);
	L.fObjRowGap = NGP_LoadNum(pT, "obj_row_gap", 2.0f);
	L.nObjLines = (int)NGP_LoadNum(pT, "obj_lines", 5.0f);
	L.fReportH = NGP_LoadNum(pT, "report_h", 64.0f);
	L.fReportHead = NGP_LoadNum(pT, "report_head_font", 10.0f);
	L.fReportLabel = NGP_LoadNum(pT, "report_label_font", 9.0f);
	L.fReportValue = NGP_LoadNum(pT, "report_value_font", 16.0f);
	L.fReportDelta = NGP_LoadNum(pT, "report_delta_font", 9.0f);
	L.fReportPad = NGP_LoadNum(pT, "report_pad", 8.0f);
	L.fReportGap = NGP_LoadNum(pT, "report_gap", 6.0f);
	L.fAnimDtMax = NGP_LoadNum(pT, "anim_dt_max", 50.0f);
	L.fStallMs = NGP_LoadNum(pT, "stall_log_ms", 250.0f);
	L.cAccent = NGP_LoadColor(pSS, pT, "col_accent", NGP_Col(0.37f, 0.82f, 0.54f));
	L.cText = NGP_LoadColor(pSS, pT, "col_text", NGP_Col(0.92f, 0.93f, 0.9f));
	L.cMuted = NGP_LoadColor(pSS, pT, "col_muted", NGP_Col(0.6f, 0.66f, 0.6f));
	L.cDim = NGP_LoadColor(pSS, pT, "col_dim", NGP_Col(0.45f, 0.52f, 0.45f));
	L.cLabel = NGP_LoadColor(pSS, pT, "col_label", NGP_Col(0.62f, 0.78f, 0.62f));
	L.cPanel = NGP_LoadColor(pSS, pT, "col_panel", NGP_Col(0.05f, 0.08f, 0.06f));
	L.cBorder = NGP_LoadColor(pSS, pT, "col_border", NGP_Col(0.24f, 0.31f, 0.25f));
	L.cCorner = NGP_LoadColor(pSS, pT, "col_corner", NGP_Col(0.44f, 0.75f, 0.56f));
	L.cXP = NGP_LoadColor(pSS, pT, "col_xp", NGP_Col(0.23f, 0.5f, 0.84f));
	L.cXPTrack = NGP_LoadColor(pSS, pT, "col_xp_track", NGP_Col(0.09f, 0.16f, 0.27f));
	L.cTier = NGP_LoadColor(pSS, pT, "col_tier", NGP_Col(0.95f, 0.8f, 0.3f));
	L.cTrack = NGP_LoadColor(pSS, pT, "col_track", NGP_Col(0.16f, 0.22f, 0.18f));
	L.cTipBox = NGP_LoadColor(pSS, pT, "col_tip_box", NGP_Col(0.03f, 0.055f, 0.04f));
	L.cMarker = NGP_LoadColor(pSS, pT, "col_marker", NGP_Col(0.96f, 0.86f, 0.24f));
	L.cBrief = NGP_LoadColor(pSS, pT, "col_brief", NGP_Col(0.78f, 0.81f, 0.77f));
	L.cTip = NGP_LoadColor(pSS, pT, "col_tip", NGP_Col(0.86f, 0.88f, 0.84f));
	L.cObj = NGP_LoadColor(pSS, pT, "col_obj", NGP_Col(0.9f, 0.92f, 0.88f));
	L.cObjDone = NGP_LoadColor(pSS, pT, "col_obj_done", NGP_Col(0.45f, 0.52f, 0.45f));
	L.cObjDoneBox = NGP_LoadColor(pSS, pT, "col_obj_done_box", NGP_Col(0.3f, 0.7f, 0.35f));
	L.cBetter = NGP_LoadColor(pSS, pT, "col_better", NGP_Col(0.47f, 0.88f, 0.59f));
	L.cWorse = NGP_LoadColor(pSS, pT, "col_worse", NGP_Col(0.91f, 0.43f, 0.35f));
}

static void NGP_LoadPerksRead(IScriptSystem *pSS, IRenderer *pRenderer, IScriptObject *pInfo)
{
	g_NGPLoad.nPerks = 0;
	_SmartScriptObject pList(pSS, true);
	if (!pInfo->GetValue("perks", *pList))
		return;
	int n = pList->Count();
	for (int i = 1; i <= n && g_NGPLoad.nPerks < NGP_LOAD_MAX_PERKS; i++)
	{
		_SmartScriptObject pP(pSS, true);
		if (!pList->GetAt(i, *pP))
			continue;
		const char *szTex = NULL;
		int nTier = 1;
		pP->GetValue("tex", szTex);
		pP->GetValue("tier", nTier);
		NGPLoadPerk &p = g_NGPLoad.aPerks[g_NGPLoad.nPerks];
		NGP_LoadTexture(pRenderer, szTex, p.tex, false);	// the PDA's icons
		if (p.tex.nId < 0)
			continue;
		p.nTier = nTier;
		g_NGPLoad.nPerks++;
	}
}

static void NGP_LoadTipsRead(CXGame *pGame, IScriptObject *pInfo)
{
	IScriptSystem *pSS = pGame->GetScriptSystem();
	g_NGPLoad.nTips = 0;
	_SmartScriptObject pList(pSS, true);
	if (!pInfo->GetValue("tips", *pList))
		return;
	int n = pList->Count();
	for (int i = 1; i <= n && g_NGPLoad.nTips < NGP_LOAD_MAX_TIPS; i++)
	{
		const char *sz = NULL;
		if (pList->GetAt(i, sz) && sz && sz[0])
		{
			g_NGPLoad.wTips[g_NGPLoad.nTips].clear();	// Localize appends
			pGame->m_StringTableMgr.Localize(sz, g_NGPLoad.wTips[g_NGPLoad.nTips]);
			g_NGPLoad.nTips++;
		}
	}
	g_NGPLoad.nTipFirst = 0;
}

// The save's objectives: objectives = { { text = "@key", done = 1 / nil } }
// (LoadingScreen.lua; none: the brief).
static void NGP_LoadObjectivesRead(CXGame *pGame, IScriptObject *pInfo)
{
	IScriptSystem *pSS = pGame->GetScriptSystem();
	g_NGPLoad.nObj = 0;
	_SmartScriptObject pList(pSS, true);
	if (!pInfo->GetValue("objectives", *pList))
		return;
	int n = pList->Count();
	for (int i = 1; i <= n && g_NGPLoad.nObj < NGP_LOAD_MAX_OBJ; i++)
	{
		_SmartScriptObject pO(pSS, true);
		if (!pList->GetAt(i, *pO))
			continue;
		const char *szText = NULL;
		if (!pO->GetValue("text", szText) || !szText || !szText[0])
			continue;
		int nDone = 0;
		pO->GetValue("done", nDone);
		NGPLoadObj &o = g_NGPLoad.aObj[g_NGPLoad.nObj];
		o.w.clear();	// Localize appends
		pGame->m_StringTableMgr.Localize(szText, o.w);
		o.bDone = nDone != 0;
		g_NGPLoad.nObj++;
	}
}

// The previous-level strip: report = { head, level, right, cols = { { label,
// value, delta, sign } } } (LoadingScreen.lua; none: no strip). Texts are
// @tokens or literals CryGame translates; the level in capitals like the title.
static void NGP_LoadReportRead(CXGame *pGame, IScriptObject *pInfo)
{
	NGPLoadReport &R = g_NGPLoad.report;
	R.bOn = false;
	R.nCols = 0;
	R.wHead.clear();
	R.wLevel.clear();
	R.wRight.clear();
	IScriptSystem *pSS = pGame->GetScriptSystem();
	_SmartScriptObject pR(pSS, true);
	if (!pInfo->GetValue("report", *pR))
		return;
	NGP_LoadText(pGame, pR, "head", R.wHead);
	NGP_LoadText(pGame, pR, "level", R.wLevel);
	NGP_LoadText(pGame, pR, "right", R.wRight);
	for (size_t i = 0; i < R.wLevel.size(); i++)
		R.wLevel[i] = (wchar_t)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)R.wLevel[i]);
	_SmartScriptObject pList(pSS, true);
	if (!pR->GetValue("cols", *pList))
		return;
	int n = pList->Count();
	for (int i = 1; i <= n && R.nCols < NGP_LOAD_MAX_REPORT_COLS; i++)
	{
		_SmartScriptObject pC(pSS, true);
		if (!pList->GetAt(i, *pC))
			continue;
		NGPLoadReportCol &c = R.aCol[R.nCols];
		NGP_LoadText(pGame, pC, "label", c.wLabel);
		NGP_LoadText(pGame, pC, "value", c.wValue);
		NGP_LoadText(pGame, pC, "delta", c.wDelta);
		c.nSign = 2;
		pC->GetValue("sign", c.nSign);
		R.nCols++;
	}
	R.bOn = R.nCols > 0;
}

// Fills g_NGPLoad from Lua; false when Lua gives no screen (off, error, no data).
static bool NGP_LoadReadInfo(CXGame *pGame, const char *szLevel)
{
	IScriptSystem *pSS = pGame->GetScriptSystem();
	IRenderer *pRenderer = pGame->GetSystem()->GetIRenderer();
	HSCRIPTFUNCTION hFunc = pSS->GetFunctionPtr("NGP_LoadingScreen_Info");
	if (!hFunc)
		return false;
	_SmartScriptObject pInfo(pSS, true);
	pSS->BeginCall(hFunc);
	pSS->PushFuncParam(szLevel);
	pSS->PushFuncParam(s_sSave.c_str());
	pSS->EndCall(*pInfo);
	pSS->ReleaseFunc(hFunc);
	int nOk = 0;
	if (!pInfo->GetValue("ok", nOk) || nOk != 1)
		return false;

	_SmartScriptObject pLayout(pSS, true);
	NGP_LoadLayoutRead(pSS, pInfo->GetValue("layout", *pLayout) ? (IScriptObject *)pLayout : NULL);
	NGP_LoadText(pGame, pInfo, "title", g_NGPLoad.wTitle);
	// capitals, as the other headers (CharUpperW: Cyrillic and accented letters too)
	for (size_t i = 0; i < g_NGPLoad.wTitle.size(); i++)
		g_NGPLoad.wTitle[i] = (wchar_t)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)g_NGPLoad.wTitle[i]);
	NGP_LoadText(pGame, pInfo, "head", g_NGPLoad.wHead);
	NGP_LoadText(pGame, pInfo, "head_right", g_NGPLoad.wHeadRight);
	NGP_LoadText(pGame, pInfo, "brief", g_NGPLoad.wBrief);
	NGP_LoadText(pGame, pInfo, "char_lvl", g_NGPLoad.wCharLvl);
	NGP_LoadText(pGame, pInfo, "xp_text", g_NGPLoad.wXP);
	NGP_LoadText(pGame, pInfo, "ngp_text", g_NGPLoad.wNGP);
	NGP_LoadText(pGame, pInfo, "perks_label", g_NGPLoad.wPerks);
	NGP_LoadText(pGame, pInfo, "no_perks", g_NGPLoad.wNoPerks);
	NGP_LoadText(pGame, pInfo, "tip_label", g_NGPLoad.wTipLabel);
	NGP_LoadText(pGame, pInfo, "status", g_NGPLoad.wStatus);
	g_NGPLoad.bChar = !g_NGPLoad.wCharLvl.empty();
	g_NGPLoad.fXPFrac = NGP_LoadNum(pInfo, "xp_frac", -1.0f);

	const char *sz = NULL;
	NGP_LoadTexture(pRenderer, pInfo->GetValue("bg", sz) ? sz : NULL, g_NGPLoad.texBg, true);
	sz = NULL;
	const char *szFallback = NULL;
	pInfo->GetValue("photo_fallback", szFallback);
	NGP_LoadTexture(pRenderer, pInfo->GetValue("photo", sz) ? sz : NULL, g_NGPLoad.texPhoto, true, szFallback == NULL);
	if (g_NGPLoad.texPhoto.nId < 0 && szFallback)
		NGP_LoadTexture(pRenderer, szFallback, g_NGPLoad.texPhoto, true);	// a level without its own picture
	sz = NULL;
	NGP_LoadTexture(pRenderer, pInfo->GetValue("map", sz) ? sz : NULL, g_NGPLoad.texMap, false);	// the PDA's map
	sz = NULL;
	NGP_LoadTexture(pRenderer, pInfo->GetValue("sweep", sz) ? sz : NULL, g_NGPLoad.texSweep, true);
	sz = NULL;
	NGP_LoadTexture(pRenderer, pInfo->GetValue("rings", sz) ? sz : NULL, g_NGPLoad.texRings, true);
	g_NGPLoad.fPhotoU0 = NGP_LoadNum(pInfo, "photo_u0", 0.0f);
	g_NGPLoad.fPhotoV0 = NGP_LoadNum(pInfo, "photo_v0", 0.0f);
	g_NGPLoad.fPhotoU1 = NGP_LoadNum(pInfo, "photo_u1", 1.0f);
	g_NGPLoad.fPhotoV1 = NGP_LoadNum(pInfo, "photo_v1", 1.0f);
	g_NGPLoad.fPhotoAspect = NGP_LoadNum(pInfo, "photo_aspect", 16.0f / 9.0f);
	g_NGPLoad.fMarkU = NGP_LoadNum(pInfo, "mark_u", -1.0f);
	g_NGPLoad.fMarkV = NGP_LoadNum(pInfo, "mark_v", -1.0f);
	g_NGPLoad.bMarker = g_NGPLoad.fMarkU >= 0.0f && g_NGPLoad.fMarkU <= 1.0f && g_NGPLoad.fMarkV >= 0.0f && g_NGPLoad.fMarkV <= 1.0f;
	NGP_LoadPerksRead(pSS, pRenderer, pInfo);
	NGP_LoadTipsRead(pGame, pInfo);
	NGP_LoadObjectivesRead(pGame, pInfo);
	NGP_LoadReportRead(pGame, pInfo);
	int nTipFirst = 0;
	if (pInfo->GetValue("tip_first", nTipFirst) && g_NGPLoad.nTips > 0)
		g_NGPLoad.nTipFirst = ((nTipFirst - 1) % g_NGPLoad.nTips + g_NGPLoad.nTips) % g_NGPLoad.nTips;
	return true;
}

//////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////
// Load state
//////////////////////////////////////////////////////////////////////

// Timing of a load: gaps between the loading steps and between our frames
// fall into buckets; the ones of stall_log_ms or more are the screen standing
// still (a step of the engine that takes long and ticks nothing).
static const DWORD s_aGapEdge[NGP_LOAD_GAP_BUCKETS - 1] = { 40, 100, 250, 500, 1000 };

static void NGP_GapAdd(NGPLoadGaps &g, DWORD dwGap, int nTick)
{
	int b = 0;
	while (b < NGP_LOAD_GAP_BUCKETS - 1 && dwGap >= s_aGapEdge[b])
		b++;
	g.aBucket[b]++;
	if (dwGap >= (DWORD)g_NGPLoad.L.fStallMs)
		g.dwStalled += dwGap;
	if (dwGap > g.dwMax)
	{
		g.dwMax = dwGap;
		g.nMaxTick = nTick;
		g.nMaxStage = g_NGPLoad.nStage;
	}
}

static string NGP_GapText(const NGPLoadGaps &g)
{
	char sz[200];
	_snprintf(sz, sizeof(sz) - 1, "%d/%d/%d/%d/%d/%d (<40, <100, <250, <500, <1000, more ms), longest %u ms at tick %d of stage %d, %u ms in gaps of %.0f ms or more",
		g.aBucket[0], g.aBucket[1], g.aBucket[2], g.aBucket[3], g.aBucket[4], g.aBucket[5],
		(unsigned)g.dwMax, g.nMaxTick, g.nMaxStage, (unsigned)g.dwStalled, g_NGPLoad.L.fStallMs);
	sz[sizeof(sz) - 1] = 0;
	return string(sz);
}

static void NGP_LoadReset()
{
	NGP_LoadFreeAll();
	g_NGPLoad.bActive = false;
	g_NGPLoad.bPreview = false;
	g_NGPLoad.sLevel = "";
	g_NGPLoad.nRange = NGP_LOAD_RANGE_UNKNOWN;
	g_NGPLoad.nTicks = 0;
	g_NGPLoad.fShown = 0.0f;
	g_NGPLoad.fFixed = -1.0f;
}

// Takes a load (or a preview) for the NGPlus screen: data from Lua, textures.
static bool NGP_LoadBegin(CXGame *pGame, const char *szLevel)
{
	NGP_LoadReset();
	// the last screen's objectives go now, also when this load falls back
	// to the vanilla screen
	g_NGPLoad.nObj = 0;
	g_NGPLoad.nObjLinesDrawn = 0;
	g_NGPLoad.nPerkRows = 0;
	g_NGPLoad.nPerkPerRow = 0;
	if (!NGP_LoadReadInfo(pGame, szLevel))
	{
		NGP_LoadFreeAll();
		return false;
	}
	g_NGPLoad.bActive = true;
	g_NGPLoad.sLevel = szLevel ? szLevel : "";
	g_NGPLoad.sLastLevel = g_NGPLoad.sLevel;
	g_NGPLoad.dwStart = GetTickCount();
	g_NGPLoad.dwLastFrame = 0;
	g_NGPLoad.dwLastPump = 0;
	g_NGPLoad.dwAnim = 0;
	g_NGPLoad.dwAnimLast = 0;
	g_NGPLoad.dwLastTick = g_NGPLoad.dwStart;
	g_NGPLoad.nStage = 0;
	g_NGPLoad.nStalls = 0;
	memset(&g_NGPLoad.gapTick, 0, sizeof(g_NGPLoad.gapTick));
	memset(&g_NGPLoad.gapFrame, 0, sizeof(g_NGPLoad.gapFrame));
	g_NGPLoad.dFrameCostMs = 0.0;
	g_NGPLoad.dFrameCostMax = 0.0;
	g_NGPLoad.nBegins++;
	g_NGPLoad.nOwnFrames0 = g_NGPLoad.nOwnFrames;
	g_NGPLoad.nOverlayFrames0 = g_NGPLoad.nOverlayFrames;
	for (int i = 0; i < g_NGPLoad.nShots; i++)
		g_NGPLoad.aShotDone[i] = false;
	pGame->GetSystem()->GetILog()->Log("\001[NGP] LOADSCREEN begin %s (save '%s'): %d perks, %d tips, map %d, photo %d, %d objectives",
		g_NGPLoad.sLevel.c_str(), s_sSave.c_str(), g_NGPLoad.nPerks, g_NGPLoad.nTips, g_NGPLoad.texMap.nId >= 0 ? 1 : 0, g_NGPLoad.texPhoto.nId >= 0 ? 1 : 0,
		g_NGPLoad.nObj);
	return true;
}

static void NGP_LoadEnd(CXGame *pGame)
{
	if (!g_NGPLoad.bActive)
		return;
	if (!g_NGPLoad.bPreview)
	{
		DWORD dwNow = GetTickCount();
		DWORD dwTail = dwNow - g_NGPLoad.dwLastTick;	// from the last step to the end: the screen stood still for it too
		g_NGPLoad.dwLastLoadMs = dwNow - g_NGPLoad.dwStart;
		NGP_GapAdd(g_NGPLoad.gapTick, dwTail, 0);
		pGame->GetSystem()->GetILog()->Log("\001[NGP] LOADSCREEN end %s: %d ticks, %d own frames, %d overlay frames, %.0f%%",
			g_NGPLoad.sLevel.c_str(), g_NGPLoad.nTicks, g_NGPLoad.nOwnFrames - g_NGPLoad.nOwnFrames0,
			g_NGPLoad.nOverlayFrames - g_NGPLoad.nOverlayFrames0, g_NGPLoad.fShown * 100.0f);
		int nFrames = g_NGPLoad.nOwnFrames - g_NGPLoad.nOwnFrames0;
		pGame->GetSystem()->GetILog()->Log("\001[NGP] LOADSCREEN timing %s: %u ms, %.1f own frames/s; steps %s; the last step to the end %u ms; own frames cost the load %.0f ms (%.1f ms each, longest %.0f ms), gaps between them %s",
			g_NGPLoad.sLevel.c_str(), (unsigned)g_NGPLoad.dwLastLoadMs, g_NGPLoad.dwLastLoadMs > 0 ? nFrames * 1000.0f / g_NGPLoad.dwLastLoadMs : 0.0f,
			NGP_GapText(g_NGPLoad.gapTick).c_str(), (unsigned)dwTail, g_NGPLoad.dFrameCostMs, nFrames > 0 ? g_NGPLoad.dFrameCostMs / nFrames : 0.0,
			g_NGPLoad.dFrameCostMax, NGP_GapText(g_NGPLoad.gapFrame).c_str());
		g_NGPLoad.nEnds++;
		g_NGPLoad.fLastShown = g_NGPLoad.fShown;
	}
	NGP_LoadReset();
}

static void NGP_LoadFrame(CXGame *pGame, DWORD dwNow);

void NGP_LoadingImage(CXGame *pGame, const char *szLevel, const char *szTexture)
{
	NGP_LoadInitOnce();
	IConsole *pConsole = pGame->GetSystem()->GetIConsole();
	if (g_NGPLoad.bActive && !g_NGPLoad.bPreview && szLevel && stricmp(g_NGPLoad.sLevel.c_str(), szLevel) == 0)
		return;	// the next stage of the same load (LoadLevelCS, then the server's LoadLevel)
	bool bOwn = !pGame->m_bEditor && !pGame->IsMultiplayer() && szLevel && szLevel[0];
	if (bOwn && NGP_LoadBegin(pGame, szLevel))
	{
		pConsole->ResetProgressBar(0);	// the console draws no loading screen of its own
		pConsole->ShowConsole(false);
		NGP_LoadFrame(pGame, GetTickCount());	// at once, not on the first loading step
		g_NGPLoad.dwLastTick = GetTickCount();	// the loader's first step starts after our frame
		return;
	}
	g_NGPLoad.nVanilla++;
	pConsole->SetLoadingImage(szTexture);
}

void NGP_LoadingProgress(CXGame *pGame, int nRange)
{
	NGP_LoadInitOnce();
	IConsole *pConsole = pGame->GetSystem()->GetIConsole();
	if (nRange <= 0)
	{
		if (!g_NGPLoad.bPreview)
			NGP_LoadEnd(pGame);
		pConsole->ResetProgressBar(0);
		return;
	}
	if (g_NGPLoad.bActive && !g_NGPLoad.bPreview)
	{
		g_NGPLoad.nRange = nRange;
		g_NGPLoad.nTicks = 0;
		g_NGPLoad.nStage++;
		return;
	}
	pConsole->ResetProgressBar(nRange);
}

void NGP_LoadingShowConsole(CXGame *pGame, bool bShow)
{
	IConsole *pConsole = pGame->GetSystem()->GetIConsole();
	pConsole->ShowConsole(bShow && !(g_NGPLoad.bActive && !g_NGPLoad.bPreview));
}

void NGP_LoadingSetSave(const char *szSaveFile)
{
	s_sSave = szSaveFile ? szSaveFile : "";
}

bool NGP_LoadingActive()
{
	return g_NGPLoad.bActive;
}

static void NGP_LoadShots(CXGame *pGame)
{
	IRenderer *pR = pGame->GetSystem()->GetIRenderer();
	for (int i = 0; i < g_NGPLoad.nShots; i++)
	{
		if (g_NGPLoad.aShotDone[i] || g_NGPLoad.fShown < g_NGPLoad.aShotAt[i])
			continue;
		g_NGPLoad.aShotDone[i] = true;
		char szFile[512];
		_snprintf(szFile, sizeof(szFile) - 1, "%s_%d.tga", g_NGPLoad.sShotPrefix.c_str(), i + 1);
		szFile[sizeof(szFile) - 1] = 0;
		const char *pszError = NULL;
		if (NGP_DeviceIsLost(pR))
			pGame->GetSystem()->GetILog()->Log("\001[NGP] LOADSCREEN shot %s skipped: the D3D device is lost", szFile);
		else if (NGP_WriteBackBufferTGA(pR->EF_Query(EFQ_D3DDevice), szFile, &pszError))
		{
			g_NGPLoad.nShotsWritten++;
			pGame->GetSystem()->GetILog()->Log("\001[NGP] LOADSCREEN shot %s at %.0f%%", szFile, g_NGPLoad.fShown * 100.0f);
		}
		else
			pGame->GetSystem()->GetILog()->LogError("[NGP] LOADSCREEN shot %s failed: %s", szFile, pszError ? pszError : "?");
	}
}

// Window messages during a load, as CSystem::UpdateLoadingScreen handles
// them after each of the console's frames (which no longer come): the window
// stays responsive, and while the D3D device is lost the load waits.
static void NGP_LoadPump(CXGame *pGame)
{
	IRenderer *pR = pGame->GetSystem()->GetIRenderer();
	HWND hWnd = pR ? (HWND)pR->GetHWND() : NULL;
	if (!hWnd || !::IsWindow(hWnd))
		return;
	MSG msg;
	bool bWasLost = false;
	while (true)
	{
		while (PeekMessage(&msg, hWnd, 0, 0, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
		if (!NGP_DeviceIsLost(pR))
			break;
		bWasLost = true;
		Sleep(10);
	}
	if (bWasLost)
		g_NGPLoad.nPumpLost++;
}

static bool s_bGameFrame = false;	// CXGame::Update between RenderBegin and RenderEnd
static bool s_bOwnFrame = false;	// inside NGP_LoadFrame

void NGP_LoadingGameFrame(bool bOpen)
{
	s_bGameFrame = bOpen;
}

// One own frame: the screen, the screenshots due, presented. Not inside
// another frame: the game's (a model loaded by HUD or menu code ticks the
// console, and the overlay draws the screen into that frame), the 3D scene
// (as CSystem::UpdateLoadingScreen checks) or this one.
static void NGP_LoadFrame(CXGame *pGame, DWORD dwNow)
{
	IRenderer *pR = pGame->GetSystem()->GetIRenderer();
	if (!pR || s_bGameFrame || s_bOwnFrame || pR->EF_Query(EFQ_RecurseLevel) > 0)
		return;
	s_bOwnFrame = true;
	if (g_NGPLoad.dwLastFrame)
		NGP_GapAdd(g_NGPLoad.gapFrame, dwNow - g_NGPLoad.dwLastFrame, g_NGPLoad.nTicks);
	g_NGPLoad.dwLastFrame = dwNow ? dwNow : 1;
	LARGE_INTEGER qFreq, qStart, qEnd;
	QueryPerformanceFrequency(&qFreq);
	QueryPerformanceCounter(&qStart);
	pGame->GetSystem()->RenderBegin();
	NGP_LoadDraw(pGame);
	if (g_NGPLoad.nShots > 0)
		NGP_LoadShots(pGame);
	pGame->GetSystem()->RenderEnd();
	QueryPerformanceCounter(&qEnd);
	if (qFreq.QuadPart > 0)
	{
		double dMs = (double)(qEnd.QuadPart - qStart.QuadPart) * 1000.0 / (double)qFreq.QuadPart;
		g_NGPLoad.dFrameCostMs += dMs;
		if (dMs > g_NGPLoad.dFrameCostMax)
			g_NGPLoad.dFrameCostMax = dMs;
	}
	g_NGPLoad.nOwnFrames++;
	s_bOwnFrame = false;
}

void NGP_LoadingTick(CXGame *pGame)
{
	NGP_LoadInitOnce();
	if (!g_NGPLoad.bActive || g_NGPLoad.bPreview)
		return;
	g_NGPLoad.nTicks++;
	g_NGPLoad.nTicksTotal++;
	DWORD dwNow = GetTickCount();
	// the loader's time since the last step (our frame and the message pump
	// are not in it): a long one is the screen standing still
	DWORD dwGap = dwNow - g_NGPLoad.dwLastTick;
	NGP_GapAdd(g_NGPLoad.gapTick, dwGap, g_NGPLoad.nTicks);
	if (dwGap >= (DWORD)g_NGPLoad.L.fStallMs && g_NGPLoad.nStalls < NGP_LOAD_MAX_STALL_LINES)
	{
		g_NGPLoad.nStalls++;
		pGame->GetSystem()->GetILog()->Log("\001[NGP] LOADSCREEN stall %u ms (the lines above are what the loader did) before tick %d of stage %d, %.0f%%",
			(unsigned)dwGap, g_NGPLoad.nTicks, g_NGPLoad.nStage, NGP_LoadProgress() * 100.0f);
	}
	bool bLast = g_NGPLoad.nRange != NGP_LOAD_RANGE_UNKNOWN && g_NGPLoad.nTicks >= g_NGPLoad.nRange && g_NGPLoad.fShown < 1.0f;
	if (g_NGPLoad.dwLastFrame == 0 || bLast || dwNow - g_NGPLoad.dwLastFrame >= (DWORD)g_NGPLoad.L.fFrameMs)
		NGP_LoadFrame(pGame, dwNow);
	if (dwNow != g_NGPLoad.dwLastPump)
	{
		g_NGPLoad.dwLastPump = dwNow;
		NGP_LoadPump(pGame);
	}
	g_NGPLoad.dwLastTick = GetTickCount();
}

void NGP_LoadingOverlay(CXGame *pGame)
{
	NGP_LoadInitOnce();
	if (!g_NGPLoad.bActive)
		return;
	NGP_LoadDraw(pGame);
	g_NGPLoad.nOverlayFrames++;
}

//////////////////////////////////////////////////////////////////////
// Lua: Game:NGPLoadingScreenStats / Preview / Shots
//////////////////////////////////////////////////////////////////////

int NGP_LoadingScriptStats(CXGame *pGame, IFunctionHandler *pH)
{
	NGP_LoadInitOnce();
	_SmartScriptObject pT(pGame->GetScriptSystem());
	pT->SetValue("active", g_NGPLoad.bActive ? 1 : 0);
	pT->SetValue("preview", g_NGPLoad.bPreview ? 1 : 0);
	pT->SetValue("level", g_NGPLoad.sLevel.c_str());
	pT->SetValue("last_level", g_NGPLoad.sLastLevel.c_str());
	pT->SetValue("begins", g_NGPLoad.nBegins);
	pT->SetValue("vanilla", g_NGPLoad.nVanilla);
	pT->SetValue("ends", g_NGPLoad.nEnds);
	pT->SetValue("ticks", g_NGPLoad.nTicksTotal);
	pT->SetValue("own_frames", g_NGPLoad.nOwnFrames);
	pT->SetValue("overlay_frames", g_NGPLoad.nOverlayFrames);
	pT->SetValue("tex_loaded", g_NGPLoad.nTexLoaded);
	pT->SetValue("tex_missing", g_NGPLoad.nTexMissing);
	pT->SetValue("perks", g_NGPLoad.nPerks);
	pT->SetValue("perk_rows", g_NGPLoad.nPerkRows);
	pT->SetValue("perk_per_row", g_NGPLoad.nPerkPerRow);
	pT->SetValue("tips", g_NGPLoad.nTips);
	pT->SetValue("shown", g_NGPLoad.fShown);
	pT->SetValue("last_shown", g_NGPLoad.fLastShown);
	pT->SetValue("shots", g_NGPLoad.nShotsWritten);
	pT->SetValue("lost_waits", g_NGPLoad.nPumpLost);
	// timing of the current (or last) load, see the log line "timing"
	pT->SetValue("load_ms", (int)(g_NGPLoad.bActive && !g_NGPLoad.bPreview ? GetTickCount() - g_NGPLoad.dwStart : g_NGPLoad.dwLastLoadMs));
	pT->SetValue("tick_gap_max", (int)g_NGPLoad.gapTick.dwMax);
	pT->SetValue("tick_stalled_ms", (int)g_NGPLoad.gapTick.dwStalled);
	pT->SetValue("frame_gap_max", (int)g_NGPLoad.gapFrame.dwMax);
	pT->SetValue("frame_cost_ms", (float)g_NGPLoad.dFrameCostMs);
	pT->SetValue("stalls", g_NGPLoad.nStalls);
	pT->SetValue("anim_ms", (int)g_NGPLoad.dwAnim);
	pT->SetValue("map", g_NGPLoad.texMap.nId >= 0 ? 1 : 0);
	pT->SetValue("photo", g_NGPLoad.texPhoto.nId >= 0 ? 1 : 0);
	pT->SetValue("marker", g_NGPLoad.bMarker ? 1 : 0);
	// the save's objectives of the current (or last) screen: their count, the
	// completed ones, the lines the last frame drew, the texts in UTF-8
	int nDone = 0;
	_SmartScriptObject pObj(pGame->GetScriptSystem());
	for (int i = 0; i < g_NGPLoad.nObj; i++)
	{
		const wstring &w = g_NGPLoad.aObj[i].w;
		int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
		string s(n > 0 ? n : 0, '\0');
		if (n > 0)
			WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
		pObj->SetAt(i + 1, s.c_str());
		if (g_NGPLoad.aObj[i].bDone)
			nDone++;
	}
	pT->SetValue("objectives", g_NGPLoad.nObj);
	pT->SetValue("obj_done", nDone);
	pT->SetValue("obj_lines", g_NGPLoad.nObjLinesDrawn);
	// the previous-level strip: its columns, and those the last frame drew
	pT->SetValue("report", g_NGPLoad.report.bOn ? g_NGPLoad.report.nCols : 0);
	pT->SetValue("report_drawn", g_NGPLoad.nReportColsDrawn);
	pT->SetValue("obj", *pObj);
	return pH->EndFunction(*pT);
}

int NGP_LoadingScriptPreview(CXGame *pGame, IFunctionHandler *pH)
{
	NGP_LoadInitOnce();
	const char *szLevel = NULL;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, szLevel) || !szLevel || !szLevel[0])
	{
		if (g_NGPLoad.bPreview)
			NGP_LoadReset();
		return pH->EndFunction(1);
	}
	if (g_NGPLoad.bActive && !g_NGPLoad.bPreview)
		return pH->EndFunction(0);	// a real load owns the screen
	const char *szSave = "";
	if (pH->GetParamCount() >= 2)
		pH->GetParam(2, szSave);
	string sKept = s_sSave;
	s_sSave = szSave ? szSave : "";
	bool bOk = NGP_LoadBegin(pGame, szLevel);
	s_sSave = sKept;
	if (!bOk)
		return pH->EndFunction(0);
	g_NGPLoad.bPreview = true;
	g_NGPLoad.nBegins--;	// not a load
	float fProgress = 0.5f;
	if (pH->GetParamCount() >= 3)
		pH->GetParam(3, fProgress);
	g_NGPLoad.fFixed = NGP_LoadClamp01(fProgress);
	return pH->EndFunction(1);
}

int NGP_LoadingScriptShots(CXGame *pGame, IFunctionHandler *pH)
{
	NGP_LoadInitOnce();
	const char *szPrefix = NULL;
	g_NGPLoad.nShots = 0;
	g_NGPLoad.nShotsWritten = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, szPrefix) || !szPrefix || !szPrefix[0])
		return pH->EndFunction(0);
	g_NGPLoad.sShotPrefix = szPrefix;
	for (int i = 2; i <= pH->GetParamCount() && g_NGPLoad.nShots < NGP_LOAD_MAX_SHOTS; i++)
	{
		float f = 0.0f;
		if (pH->GetParam(i, f))
		{
			g_NGPLoad.aShotAt[g_NGPLoad.nShots] = NGP_LoadClamp01(f);
			g_NGPLoad.aShotDone[g_NGPLoad.nShots] = false;
			g_NGPLoad.nShots++;
		}
	}
	return pH->EndFunction(g_NGPLoad.nShots);
}
