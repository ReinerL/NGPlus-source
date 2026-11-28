//////////////////////////////////////////////////////////////////////
// [NGP] NGPlus loading screen: drawing -- see NGPLoadingScreen.h,
// Mods/FarCryNGPlus/specs/LOADING_SCREEN_SPEC.md and CRYGAME_DLL_SPEC.md 57.
//
// Units: lengths are in units of the 600-high screen ("y-units"; a square
// is s x s). The renderer's 2D coordinates are 800 x 600 for any screen, so
// an x in y-units becomes x * fAR (fAR = 800 * h / (600 * w), 1 at 4:3,
// 0.75 at 16:9): the panel keeps its shape and sits in the middle of a
// screen of any shape; the background covers the screen.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "Game.h"
#include "NGPLoadingScreenInt.h"

NGPLoadColor NGP_Col(float r, float g, float b)
{
	NGPLoadColor c;
	c.r = r; c.g = g; c.b = b;
	return c;
}

float NGP_LoadClamp01(float f) { return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f); }

// Drawing (2D, inside a frame)
//////////////////////////////////////////////////////////////////////

static IRenderer *s_pR = NULL;
static IFFont *s_pFont = NULL;
static float s_fScrW = 800.0f, s_fScrH = 600.0f;	// screen in pixels

// x in y-units -> 2D x
static float NGP_X(float x) { return x * g_NGPLoad.fAR; }

static void NGP_Quad(float x, float y, float w, float h, const NGPLoadColor &c, float a)
{
	if (w <= 0.0f || h <= 0.0f)
		return;
	s_pR->Draw2dImage(NGP_X(x), y, NGP_X(w), h, -1, 0, 0, 0, 0, 0, c.r, c.g, c.b, a);
}

// Texture rect (s0, t0) top-left .. (s1, t1) bottom-right in top-down texture
// coordinates (the renderer's t runs bottom-up).
static void NGP_Image(int nTex, float x, float y, float w, float h, float s0, float t0, float s1, float t1,
	float fAngle, float r, float g, float b, float a)
{
	if (nTex < 0 || w <= 0.0f || h <= 0.0f)
		return;
	s_pR->Draw2dImage(NGP_X(x), y, NGP_X(w), h, nTex, s0, 1.0f - t0, s1, 1.0f - t1, fAngle, r, g, b, a);
}

// The part (s0..s1, t0..t1) of a picture of aspect fAspect (its full rect on
// screen) that fills a w x h box without stretching (centred crop).
static void NGP_ImageCover(int nTex, float x, float y, float w, float h, float s0, float t0, float s1, float t1,
	float fAspect, const NGPLoadColor &c, float a)
{
	float fBox = w / h;
	if (fAspect > fBox)
	{
		float fKeep = (s1 - s0) * fBox / fAspect;
		float fMid = (s0 + s1) * 0.5f;
		s0 = fMid - fKeep * 0.5f;
		s1 = fMid + fKeep * 0.5f;
	}
	else
	{
		float fKeep = (t1 - t0) * fAspect / fBox;
		float fMid = (t0 + t1) * 0.5f;
		t0 = fMid - fKeep * 0.5f;
		t1 = fMid + fKeep * 0.5f;
	}
	NGP_Image(nTex, x, y, w, h, s0, t0, s1, t1, 0.0f, c.r, c.g, c.b, a);
}

static void NGP_Outline(float x, float y, float w, float h, float t, const NGPLoadColor &c, float a)
{
	NGP_Quad(x, y, w, t, c, a);
	NGP_Quad(x, y + h - t, w, t, c, a);
	NGP_Quad(x, y, t, h, c, a);
	NGP_Quad(x + w - t, y, t, h, c, a);
}

// The flat UI's corner ticks: top-left and bottom-right.
static void NGP_Corners(float x, float y, float w, float h, float arm, float t, const NGPLoadColor &c)
{
	NGP_Quad(x, y, arm, t, c, 1.0f);
	NGP_Quad(x, y, t, arm, c, 1.0f);
	NGP_Quad(x + w - arm, y + h - t, arm, t, c, 1.0f);
	NGP_Quad(x + w - t, y + h - arm, t, arm, c, 1.0f);
}

static void NGP_FontSet(float fSize, const NGPLoadColor &c, float a)
{
	s_pFont->Reset();
	s_pFont->UseRealPixels(false);
	s_pFont->SetEffect("default");	// the game's 1-unit black shadow
	s_pFont->SetSize(vector2f(fSize * g_NGPLoad.fAR, fSize));
	s_pFont->SetColor(color4f(c.r, c.g, c.b, a));
}

// Width in y-units of text in the current font, letters fSpacing apart.
static float NGP_TextW(const wstring &w, float fSpacing)
{
	if (w.empty())
		return 0.0f;
	if (fSpacing <= 0.0f)
		return s_pFont->GetTextSizeW(w.c_str()).x * 600.0f / s_fScrH;
	float fW = 0.0f;
	wchar_t ch[2] = { 0, 0 };
	for (size_t i = 0; i < w.size(); i++)
	{
		ch[0] = w[i];
		fW += s_pFont->GetTextSizeW(ch).x * 600.0f / s_fScrH + fSpacing;
	}
	return fW - fSpacing;
}

static void NGP_Text(const wstring &w, float x, float y, float fSpacing)
{
	if (w.empty())
		return;
	if (fSpacing <= 0.0f)
	{
		s_pFont->DrawStringW(NGP_X(x), y, w.c_str());
		return;
	}
	wchar_t ch[2] = { 0, 0 };
	for (size_t i = 0; i < w.size(); i++)
	{
		ch[0] = w[i];
		s_pFont->DrawStringW(NGP_X(x), y, ch);
		x += s_pFont->GetTextSizeW(ch).x * 600.0f / s_fScrH + fSpacing;
	}
}

// Up to nMax lines of w no wider than fMaxW (words split at spaces; the
// last line ends where it fits). Returns the line count.
static int NGP_Wrap(const wstring &w, float fMaxW, wstring *pLines, int nMax)
{
	int n = 0;
	size_t i = 0;
	while (i < w.size() && n < nMax)
	{
		while (i < w.size() && w[i] == L' ')
			i++;
		size_t nEnd = i, nBest = i;
		while (nEnd <= w.size())
		{
			size_t nNext = w.find(L' ', nEnd);
			if (nNext == wstring::npos)
				nNext = w.size();
			if (NGP_TextW(w.substr(i, nNext - i), 0.0f) > fMaxW && nBest > i)
				break;
			nBest = nNext;
			if (nNext >= w.size())
				break;
			nEnd = nNext + 1;
		}
		if (nBest == i)
			break;
		pLines[n++] = w.substr(i, nBest - i);
		i = nBest;
	}
	return n;
}

float NGP_LoadProgress()
{
	if (g_NGPLoad.fFixed >= 0.0f)
		return g_NGPLoad.fFixed;
	if (g_NGPLoad.nRange <= 0 || g_NGPLoad.nRange == NGP_LOAD_RANGE_UNKNOWN)
		return 0.0f;
	float p = (float)g_NGPLoad.nTicks / (float)g_NGPLoad.nRange;
	return p > 1.0f ? 1.0f : p;
}


static void NGP_DrawHeader(float x0, float y0, float pw)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float p = L.fPad;
	NGP_FontSet(L.fHeadFont, L.cAccent, 1.0f);
	NGP_Text(g_NGPLoad.wHead, x0 + p, y0 + p, L.fHeadSpacing);
	NGP_FontSet(L.fHeadFont, L.cDim, 1.0f);
	NGP_Text(g_NGPLoad.wHeadRight, x0 + pw - p - NGP_TextW(g_NGPLoad.wHeadRight, L.fHeadSpacing), y0 + p, L.fHeadSpacing);
	NGP_Quad(x0 + p, y0 + p + L.fHeadFont + 7.0f, pw - 2.0f * p, L.fBorderW, L.cBorder, 1.0f);
}

// The map's UV window (top-down): 1 / zoom of the map around the marker.
static void NGP_MapWindow(float fZoom, float &s0, float &t0, float &s1, float &t1)
{
	float h = 0.5f / fZoom;
	float cu = g_NGPLoad.bMarker ? g_NGPLoad.fMarkU : 0.5f;
	float cv = g_NGPLoad.bMarker ? g_NGPLoad.fMarkV : 0.5f;
	cu = cu < h ? h : (cu > 1.0f - h ? 1.0f - h : cu);
	cv = cv < h ? h : (cv > 1.0f - h ? 1.0f - h : cv);
	s0 = cu - h; s1 = cu + h; t0 = cv - h; t1 = cv + h;
}

static void NGP_DrawMarker(float mx, float my, DWORD dwAnim)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float r = L.fMarker;
	float fPulse = (float)(dwAnim % 1500) / 1500.0f;
	float rp = r * (1.0f + 1.6f * fPulse);
	NGP_Image(g_NGPLoad.texRings.nId, mx - rp, my - rp, 2.0f * rp, 2.0f * rp, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f,
		L.cMarker.r, L.cMarker.g, L.cMarker.b, 0.8f * (1.0f - fPulse));
	NGP_Quad(mx - r * 0.5f, my - r * 0.5f, r, r, NGP_Col(0.05f, 0.05f, 0.05f), 1.0f);
	NGP_Outline(mx - r * 0.5f, my - r * 0.5f, r, r, 1.6f, L.cMarker, 1.0f);
}

static void NGP_DrawMap(float x, float y, float s, DWORD dwAnim)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float s0 = 0.0f, t0 = 0.0f, s1 = 1.0f, t1 = 1.0f;
	NGP_Quad(x, y, s, s, L.cPanel, 1.0f);
	if (g_NGPLoad.texMap.nId >= 0)
	{
		NGP_MapWindow(L.fMapZoom, s0, t0, s1, t1);
		NGP_Image(g_NGPLoad.texMap.nId, x, y, s, s, s0, t0, s1, t1, 0.0f, L.fMapBright, L.fMapBright, L.fMapBright, 1.0f);
	}
	else
		NGP_ImageCover(g_NGPLoad.texBg.nId, x, y, s, s, 0.0f, 0.0f, 1.0f, 1.0f, 2.0f, NGP_Col(0.5f, 0.5f, 0.5f), 1.0f);
	for (int i = 1; i < 8; i++)
	{
		NGP_Quad(x + s * i / 8.0f, y, 0.6f, s, L.cText, 0.1f);
		NGP_Quad(x, y + s * i / 8.0f, s, 0.6f, L.cText, 0.1f);
	}
	NGP_Image(g_NGPLoad.texRings.nId, x, y, s, s, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, L.cAccent.r, L.cAccent.g, L.cAccent.b, 0.22f);
	float fAngle = (float)fmod((double)dwAnim * L.fSweepDegPerSec / 1000.0, 360.0);
	NGP_Image(g_NGPLoad.texSweep.nId, x, y, s, s, 0.0f, 0.0f, 1.0f, 1.0f, fAngle, L.cAccent.r, L.cAccent.g, L.cAccent.b, 1.0f);
	if (g_NGPLoad.bMarker && g_NGPLoad.texMap.nId >= 0)
		NGP_DrawMarker(x + (g_NGPLoad.fMarkU - s0) / (s1 - s0) * s, y + (g_NGPLoad.fMarkV - t0) / (t1 - t0) * s, dwAnim);
	NGP_Outline(x, y, s, s, L.fBorderW, L.cBorder, 1.0f);
	NGP_Corners(x - 2.0f, y - 2.0f, s + 4.0f, s + 4.0f, L.fCorner, L.fCornerW, L.cCorner);
}

// The perk icons' rows in a column w wide: as many icons to a row as fit, the
// rows balanced (22 perks, 12 fit: 11 + 11, not 12 + 10). Returns the row
// count (1 for no perks: the "no perks" line); nPer: icons in a full row.
static int NGP_PerkRows(float w, int &nPer)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float fStep = L.fPerkIcon + L.fPerkGap;
	if (fStep < 1.0f)
		fStep = 1.0f;
	int nFit = (int)((w + L.fPerkGap) / fStep);
	if (nFit < 1)
		nFit = 1;
	int n = g_NGPLoad.nPerks;
	int nRows = n > 0 ? (n + nFit - 1) / nFit : 1;
	nPer = n > 0 ? (n + nRows - 1) / nRows : 0;
	return nRows;
}

static float NGP_PerkRowsH(float w)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	int nPer;
	int nRows = NGP_PerkRows(w, nPer);
	return nRows * L.fPerkIcon + (nRows - 1) * L.fPerkGap;
}

static void NGP_DrawPerks(float x, float y, float w)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float sz = L.fPerkIcon;
	if (g_NGPLoad.nPerks == 0)
	{
		NGP_FontSet(L.fLabelFont + 2.0f, L.cDim, 1.0f);
		NGP_Text(g_NGPLoad.wNoPerks, x, y + 4.0f, 0.0f);
		return;
	}
	int nPer;
	g_NGPLoad.nPerkRows = NGP_PerkRows(w, nPer);
	g_NGPLoad.nPerkPerRow = nPer;
	for (int i = 0; i < g_NGPLoad.nPerks; i++)
	{
		float ix = x + (i % nPer) * (sz + L.fPerkGap);
		float iy = y + (i / nPer) * (sz + L.fPerkGap);
		NGP_Image(g_NGPLoad.aPerks[i].tex.nId, ix, iy, sz, sz, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f);
		NGP_Outline(ix, iy, sz, sz, L.fBorderW, L.cBorder, 1.0f);
		if (g_NGPLoad.aPerks[i].nTier > 1)
		{
			int nTier = g_NGPLoad.aPerks[i].nTier > 5 ? 5 : g_NGPLoad.aPerks[i].nTier;
			wstring wTier((size_t)nTier, (wchar_t)'I');
			NGP_FontSet(L.fLabelFont, L.cTier, 1.0f);
			float tw = NGP_TextW(wTier, 0.8f) + 5.0f;
			NGP_Quad(ix + sz - tw, iy + sz - L.fLabelFont - 2.0f, tw, L.fLabelFont + 2.0f, NGP_Col(0.03f, 0.04f, 0.03f), 0.9f);
			NGP_Text(wTier, ix + sz - tw + 2.5f, iy + sz - L.fLabelFont - 2.0f, 0.8f);
		}
	}
}

static void NGP_DrawChar(float x, float y, float w)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	NGP_FontSet(L.fCharFont, L.cText, 1.0f);
	NGP_Text(g_NGPLoad.wCharLvl, x, y, 1.2f);
	float bx = x + NGP_TextW(g_NGPLoad.wCharLvl, 1.2f) + 12.0f;
	float bw = x + w - bx;
	float by = y + (L.fCharFont - L.fXPH) * 0.5f + 1.0f;
	if (g_NGPLoad.fXPFrac >= 0.0f && bw > 20.0f)
	{
		NGP_Quad(bx, by, bw, L.fXPH, L.cXPTrack, 1.0f);
		NGP_Quad(bx, by, bw * NGP_LoadClamp01(g_NGPLoad.fXPFrac), L.fXPH, L.cXP, 1.0f);
		NGP_FontSet(L.fXPFont, NGP_Col(0.94f, 0.96f, 0.98f), 1.0f);
		NGP_Text(g_NGPLoad.wXP, bx + 5.0f, by + (L.fXPH - L.fXPFont) * 0.5f, 0.0f);
	}
	NGP_FontSet(L.fXPFont, L.cTier, 1.0f);
	NGP_Text(g_NGPLoad.wNGP, x + w - NGP_TextW(g_NGPLoad.wNGP, 0.0f), by - L.fXPFont - 3.0f, 0.0f);
	float ly = y + L.fCharFont + 6.0f;
	NGP_FontSet(L.fLabelFont, L.cLabel, 1.0f);
	NGP_Text(g_NGPLoad.wPerks, x, ly, 1.2f);
	NGP_DrawPerks(x, ly + L.fLabelFont + 4.0f, w);
}

// Title at title_font units; a longer one narrowed to fit w, on the bottom
// of the title's band (next to the brief).
static void NGP_DrawTitle(float x, float y, float w)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float fSize = L.fTitleFont;
	float fSpacing = L.fTitleSpacing;
	NGP_FontSet(fSize, L.cText, 1.0f);
	float tw = NGP_TextW(g_NGPLoad.wTitle, fSpacing);
	if (tw > w && tw > 0.0f)
	{
		fSize = L.fTitleFont * w / tw;	// glyphs and gaps narrowed alike
		fSpacing = L.fTitleSpacing * w / tw;
		NGP_FontSet(fSize, L.cText, 1.0f);
	}
	NGP_Text(g_NGPLoad.wTitle, x, y + L.fTitleFont - fSize, fSpacing);
}

// A tick in an s-square at x, y: two strokes of small squares.
static void NGP_Tick(float x, float y, float s, const NGPLoadColor &c)
{
	float t = s * 0.2f;
	const float aStroke[2][4] = { { 0.2f, 0.52f, 0.42f, 0.74f }, { 0.42f, 0.74f, 0.8f, 0.26f } };
	for (int k = 0; k < 2; k++)
	{
		const float *p = aStroke[k];
		for (int i = 0; i <= 6; i++)
		{
			float f = i / 6.0f;
			float cx = x + s * (p[0] + (p[2] - p[0]) * f);
			float cy = y + s * (p[1] + (p[3] - p[1]) * f);
			NGP_Quad(cx - t * 0.5f, cy - t * 0.5f, t, t, c, 1.0f);
		}
	}
}

// The save's objectives under the title, with the PDA Mission tab's boxes:
// the completed one greyed with a filled, ticked box, the open ones with an
// outlined box; a long one wraps once, obj_lines lines in all. Returns the
// height drawn.
static float NGP_DrawObjectives(float x, float y, float w)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float box = L.fObjBox;
	float tx = x + box + 6.0f;
	float ry = y;
	int nLines = 0;
	for (int i = 0; i < g_NGPLoad.nObj && nLines < L.nObjLines; i++)
	{
		const NGPLoadObj &o = g_NGPLoad.aObj[i];
		wstring aLines[2];
		int nMax = L.nObjLines - nLines < 2 ? L.nObjLines - nLines : 2;
		NGP_FontSet(L.fBriefFont, o.bDone ? L.cObjDone : L.cObj, 1.0f);
		int n = NGP_Wrap(o.w, x + w - tx, aLines, nMax);
		if (n == 0)
			continue;
		for (int k = 0; k < n; k++)
			NGP_Text(aLines[k], tx, ry + k * L.fBriefLine, 0.0f);
		float by = ry + (L.fBriefFont - box) * 0.5f + 1.0f;	// on the first line
		if (o.bDone)
		{
			NGP_Quad(x, by, box, box, L.cObjDoneBox, 1.0f);
			NGP_Tick(x, by, box, L.cPanel);
		}
		else
		{
			NGP_Quad(x, by, box, box, L.cPanel, 1.0f);
			NGP_Outline(x, by, box, box, 1.2f, L.cAccent, 1.0f);
		}
		nLines += n;
		ry += n * L.fBriefLine + L.fObjRowGap;
	}
	g_NGPLoad.nObjLinesDrawn = nLines;
	return nLines > 0 ? ry - L.fObjRowGap - y : 0.0f;
}

// The strip about the level just left (KILL_STATS_SPEC.md): a header line,
// "PREVIOUS LEVEL: FORT" at the left and the run at the right, over columns
// of label, value and the difference against the run before (green better,
// red worse). Returns its height.
static float NGP_DrawReport(float x, float y, float w)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	const NGPLoadReport &R = g_NGPLoad.report;
	float h = L.fReportH;
	NGP_Quad(x, y, w, h, L.cPanel, 0.5f);
	NGP_Outline(x, y, w, h, L.fBorderW, L.cBorder, 1.0f);
	NGP_Corners(x, y, w, h, L.fCorner * 0.6f, L.fCornerW, L.cCorner);
	float px = x + L.fReportPad;
	float pw = w - 2.0f * L.fReportPad;
	float fHeadY = y + 4.0f;
	wstring wTitle = R.wHead;
	if (!R.wLevel.empty())
	{
		wTitle += L": ";
		wTitle += R.wLevel;
	}
	NGP_FontSet(L.fReportHead, L.cAccent, 1.0f);
	NGP_Text(wTitle, px, fHeadY, 1.0f);
	NGP_FontSet(L.fReportHead, L.cMuted, 1.0f);
	NGP_Text(R.wRight, px + pw - NGP_TextW(R.wRight, 0.0f), fHeadY, 0.0f);
	float fLabelY = fHeadY + L.fReportHead + 4.0f;
	float fValueY = fLabelY + L.fReportLabel + 1.0f;
	float fDeltaY = fValueY + L.fReportValue + 3.0f;
	float cw = pw / (float)(R.nCols > 0 ? R.nCols : 1);
	for (int i = 0; i < R.nCols; i++)
	{
		const NGPLoadReportCol &c = R.aCol[i];
		float cx = px + cw * (float)i + cw * 0.5f;
		NGP_FontSet(L.fReportLabel, L.cLabel, 1.0f);
		NGP_Text(c.wLabel, cx - NGP_TextW(c.wLabel, 0.0f) * 0.5f, fLabelY, 0.0f);
		NGP_FontSet(L.fReportValue, L.cText, 1.0f);
		NGP_Text(c.wValue, cx - NGP_TextW(c.wValue, 0.0f) * 0.5f, fValueY, 0.0f);
		if (!c.wDelta.empty())
		{
			NGP_FontSet(L.fReportDelta, c.nSign > 0 ? L.cBetter : (c.nSign < 0 ? L.cWorse : L.cMuted), 1.0f);
			NGP_Text(c.wDelta, cx - NGP_TextW(c.wDelta, 0.0f) * 0.5f, fDeltaY, 0.0f);
		}
	}
	g_NGPLoad.nReportColsDrawn = R.nCols;
	return h;
}

// The right column: title, brief (or the save's objectives), the level
// picture, the previous-level strip, the character.
static void NGP_DrawRight(float x, float y, float w, float fBottom)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	g_NGPLoad.nReportColsDrawn = 0;
	NGP_DrawTitle(x, y, w);
	float by = y + L.fTitleFont + 6.0f;
	float fTextH = 2.0f * L.fBriefLine;	// the brief's two lines: the picture stays where it was
	if (g_NGPLoad.nObj > 0)
	{
		float h = NGP_DrawObjectives(x, by, w);
		if (h > fTextH)
			fTextH = h;
	}
	else
	{
		wstring aLines[2];
		NGP_FontSet(L.fBriefFont, L.cBrief, 1.0f);
		int n = NGP_Wrap(g_NGPLoad.wBrief, w, aLines, 2);
		for (int i = 0; i < n; i++)
			NGP_Text(aLines[i], x, by + i * L.fBriefLine, 0.0f);
	}
	float py = by + fTextH + 6.0f;
	float fCharH = g_NGPLoad.bChar ? L.fCharFont + L.fLabelFont + NGP_PerkRowsH(w) + 22.0f : 0.0f;	// the picture gives the room the perk rows take
	float fRepH = g_NGPLoad.report.bOn ? L.fReportH + L.fReportGap : 0.0f;	// the strip takes its room from the picture too
	float ph = w / L.fPhotoAspect;
	if (py + ph > fBottom - fCharH - fRepH)
		ph = fBottom - fCharH - fRepH - py;
	if (g_NGPLoad.texPhoto.nId >= 0 && ph > 10.0f)
	{
		float pw = w;	// the column's width; a lower frame crops the picture more, never stretches it
		NGP_ImageCover(g_NGPLoad.texPhoto.nId, x, py, pw, ph, g_NGPLoad.fPhotoU0, g_NGPLoad.fPhotoV0, g_NGPLoad.fPhotoU1, g_NGPLoad.fPhotoV1,
			g_NGPLoad.fPhotoAspect, NGP_Col(1.0f, 1.0f, 1.0f), 1.0f);
		NGP_Outline(x, py, pw, ph, L.fBorderW, L.cBorder, 1.0f);
		NGP_Corners(x - 2.0f, py - 2.0f, pw + 4.0f, ph + 4.0f, L.fCorner * 0.8f, L.fCornerW, L.cCorner);
	}
	float fBelow = py + (ph > 10.0f ? ph : 0.0f);	// the picture's bottom
	if (g_NGPLoad.report.bOn)
	{
		fBelow += L.fReportGap;
		fBelow += NGP_DrawReport(x, fBelow, w);
	}
	if (g_NGPLoad.bChar)
		NGP_DrawChar(x, fBelow + 12.0f, w);
}

static void NGP_DrawTip(float x, float y, float w, float h, DWORD dwNow)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	NGP_Quad(x, y, w, h, L.cTipBox, 0.9f);
	NGP_Quad(x, y, 3.0f, h, L.cAccent, 1.0f);
	if (g_NGPLoad.nTips <= 0)
		return;
	DWORD dwPeriod = (DWORD)(L.fTipSeconds > 0.5f ? L.fTipSeconds * 1000.0f : 7000.0f);
	int nTip = (int)((g_NGPLoad.nTipFirst + (dwNow - g_NGPLoad.dwStart) / dwPeriod) % (DWORD)g_NGPLoad.nTips);
	NGP_FontSet(L.fTipLabelFont, L.cAccent, 1.0f);
	NGP_Text(g_NGPLoad.wTipLabel, x + 12.0f, y + 6.0f, 1.6f);
	wchar_t szCount[32];
	_snwprintf(szCount, 31, L"%d / %d", nTip + 1, g_NGPLoad.nTips);
	szCount[31] = 0;
	wstring wCount(szCount);
	NGP_FontSet(L.fTipLabelFont, L.cDim, 1.0f);
	NGP_Text(wCount, x + w - 10.0f - NGP_TextW(wCount, 0.0f), y + 6.0f, 0.0f);
	wstring aLines[2];
	NGP_FontSet(L.fTipFont, L.cTip, 1.0f);
	int n = NGP_Wrap(g_NGPLoad.wTips[nTip], w - 24.0f, aLines, 2);
	for (int i = 0; i < n; i++)
		NGP_Text(aLines[i], x + 12.0f, y + 8.0f + L.fTipLabelFont + 4.0f + i * L.fTipLine, 0.0f);
}

static void NGP_DrawBar(float x, float y, float w, float fProgress)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	int n = L.nBarSegments;
	float sw = (w - L.fBarSegGap * (n - 1)) / n;
	for (int i = 0; i < n; i++)
	{
		float sx = x + i * (sw + L.fBarSegGap);
		NGP_Quad(sx, y, sw, L.fBarH, L.cTrack, 0.8f);
		float f = NGP_LoadClamp01(fProgress * n - i);
		if (f > 0.0f)
			NGP_Quad(sx, y, sw * f, L.fBarH, L.cAccent, 1.0f);
	}
	wchar_t szPct[16];
	_snwprintf(szPct, 15, L"%d%%", (int)(fProgress * 100.0f + 0.5f));
	szPct[15] = 0;
	wstring wPct(szPct);
	NGP_FontSet(L.fPctFont, L.cText, 1.0f);
	NGP_Text(wPct, x + w - NGP_TextW(wPct, 0.0f), y + L.fBarH + 5.0f, 0.0f);
	NGP_FontSet(L.fStatusFont, L.cDim, 1.0f);
	NGP_Text(g_NGPLoad.wStatus, x, y + L.fBarH + 7.0f, 0.0f);
}

// The panel and what is in it; x0 / pw: the panel's left edge and width;
// dwNow: the clock (tips), dwAnim: the animation clock (radar, marker).
static void NGP_DrawPanel(float x0, float pw, DWORD dwNow, DWORD dwAnim)
{
	const NGPLoadLayout &L = g_NGPLoad.L;
	float y0 = L.fPanelY, ph = L.fPanelH, pad = L.fPad;
	NGP_Quad(x0, y0, pw, ph, L.cPanel, L.fPanelAlpha);
	NGP_Outline(x0, y0, pw, ph, L.fBorderW, L.cBorder, 1.0f);
	NGP_Corners(x0, y0, pw, ph, L.fCorner, L.fCornerW, L.cCorner);
	NGP_DrawHeader(x0, y0, pw);
	float cy0 = y0 + pad + L.fHeadFont + 7.0f + 16.0f;
	float ty0 = y0 + ph - pad - L.fTipH;
	float cy1 = ty0 - 14.0f;
	float s = cy1 - cy0;
	if (s > L.fMapFrac * pw)
		s = L.fMapFrac * pw;
	NGP_DrawMap(x0 + pad + 8.0f, cy0 + 4.0f, s - 8.0f, dwAnim);
	float rx = x0 + pad + 8.0f + s + 18.0f;
	NGP_DrawRight(rx, cy0, x0 + pw - pad - rx, cy1);
	NGP_DrawTip(x0 + pad, ty0, pw - 2.0f * pad, L.fTipH, dwNow);
	NGP_DrawBar(x0, y0 + ph + L.fBarGap, pw, g_NGPLoad.fShown);
}

// The whole screen, into the current frame.
void NGP_LoadDraw(CXGame *pGame)
{
	ISystem *pSys = pGame->GetSystem();
	s_pR = pSys->GetIRenderer();
	s_pFont = pSys->GetICryFont() ? pSys->GetICryFont()->GetFont("Default") : NULL;
	if (!s_pR || !s_pFont || s_pR->GetWidth() <= 0 || s_pR->GetHeight() <= 0)
		return;
	s_fScrW = (float)s_pR->GetWidth();
	s_fScrH = (float)s_pR->GetHeight();
	g_NGPLoad.fAR = 800.0f * s_fScrH / (600.0f * s_fScrW);
	const NGPLoadLayout &L = g_NGPLoad.L;
	float fWy = 800.0f / g_NGPLoad.fAR;	// screen width in y-units
	float p = NGP_LoadProgress();
	if (p > g_NGPLoad.fShown || g_NGPLoad.fFixed >= 0.0f)
		g_NGPLoad.fShown = p;

	s_pR->Set2DMode(1, s_pR->GetWidth(), s_pR->GetHeight());
	s_pR->SetState(GS_BLSRC_SRCALPHA | GS_BLDST_ONEMINUSSRCALPHA | GS_NODEPTHTEST);
	NGP_Quad(0.0f, 0.0f, fWy, 600.0f, NGP_Col(0.0f, 0.0f, 0.0f), 1.0f);
	NGP_ImageCover(g_NGPLoad.texBg.nId, 0.0f, 0.0f, fWy, 600.0f, 0.0f, 0.0f, 1.0f, 1.0f, 2.0f,
		NGP_Col(L.fBgBright, L.fBgBright, L.fBgBright), 1.0f);
	float pw = fWy - 2.0f * L.fMargin;
	if (pw > L.fPanelWMax)
		pw = L.fPanelWMax;
	// The animation clock follows the real one frame by frame but moves at
	// most anim_dt_max ms per frame: after a stall of the loader the radar
	// goes on from where it stopped instead of jumping ahead.
	DWORD dwNow = GetTickCount();
	if (g_NGPLoad.dwAnimLast)
	{
		DWORD dwStep = dwNow - g_NGPLoad.dwAnimLast;
		DWORD dwMax = (DWORD)(L.fAnimDtMax > 0.0f ? L.fAnimDtMax : 0.0f);
		g_NGPLoad.dwAnim += dwStep < dwMax ? dwStep : dwMax;
	}
	g_NGPLoad.dwAnimLast = dwNow ? dwNow : 1;
	NGP_DrawPanel((fWy - pw) * 0.5f, pw, dwNow, g_NGPLoad.dwAnim);
	s_pR->Set2DMode(0, 0, 0);
	s_pR->SetState(GS_DEPTHWRITE);
}
