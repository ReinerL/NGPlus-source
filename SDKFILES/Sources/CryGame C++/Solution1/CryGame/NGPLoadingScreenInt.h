//////////////////////////////////////////////////////////////////////
// [NGP] NGPlus loading screen: state shared by NGPLoadingScreen.cpp (data,
// load state, Lua) and NGPLoadingScreenDraw.cpp (drawing). Not for other
// files: they use NGPLoadingScreen.h.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_LOADING_SCREEN_INT_H
#define NGP_LOADING_SCREEN_INT_H

#define NGP_LOAD_MAX_PERKS 24
#define NGP_LOAD_MAX_TIPS  64
#define NGP_LOAD_MAX_SHOTS 8
#define NGP_LOAD_MAX_OBJ   8	// the save's objectives (Lua gives obj_rows of them)
#define NGP_LOAD_MAX_REPORT_COLS 6	// columns of the previous-level strip (KILL_STATS_SPEC.md)
#define NGP_LOAD_RANGE_UNKNOWN 0x7fffffff	// the vanilla code's range before it knows one
#define NGP_LOAD_GAP_BUCKETS 6		// gap histogram: < 40, 100, 250, 500, 1000 ms, longer
#define NGP_LOAD_MAX_STALL_LINES 40	// "stall" log lines of one load

struct NGPLoadColor { float r, g, b; };

struct NGPLoadTex
{
	ITexPic *pPic;
	int nId;	// -1: not loaded
	bool bOwn;	// only the loading screen uses it: freed at the end of the load
};

// NGP_Config.loading, read once per load (Config.lua holds the values; the
// defaults here only keep the screen drawable without them).
struct NGPLoadLayout
{
	float fPanelWMax, fMargin, fPanelY, fPanelH, fPad;
	float fHeadFont, fHeadSpacing, fTitleFont, fTitleSpacing, fBriefFont, fBriefLine;
	float fMapFrac, fMapZoom, fMapBright, fPhotoAspect, fCharFont, fXPH, fXPFont, fPerkIcon, fPerkGap, fLabelFont;
	float fTipH, fTipFont, fTipLine, fTipLabelFont, fTipSeconds;
	float fBarGap, fBarH, fBarSegGap, fPctFont, fStatusFont;
	int nBarSegments;
	float fSweepDegPerSec, fBgBright, fPanelAlpha, fCorner, fCornerW, fBorderW, fMarker, fFrameMs;
	float fObjBox, fObjRowGap;
	float fReportH, fReportHead, fReportLabel, fReportValue, fReportDelta, fReportPad, fReportGap;	// the previous-level strip
	int nObjLines;
	float fAnimDtMax, fStallMs;
	NGPLoadColor cAccent, cText, cMuted, cDim, cLabel, cPanel, cBorder, cCorner;
	NGPLoadColor cXP, cXPTrack, cTier, cTrack, cTipBox, cMarker, cBrief, cTip;
	NGPLoadColor cObj, cObjDone, cObjDoneBox;
	NGPLoadColor cBetter, cWorse;	// the strip's differences against the run before
};

struct NGPLoadPerk { NGPLoadTex tex; int nTier; };

// Times between two loading steps (or two own frames) of one load: how many
// fell into each bucket, the longest and where it ended, the sum of the ones
// of stall_log_ms or more (the screen stands still for them).
struct NGPLoadGaps
{
	int aBucket[NGP_LOAD_GAP_BUCKETS];
	DWORD dwMax, dwStalled;
	int nMaxTick, nMaxStage;	// tick of the stage it ended at (0: the load's end)
};

// One of the save's objectives: its text (translated) and whether it is done.
struct NGPLoadObj { wstring w; bool bDone; };

// One column of the previous-level strip: label, value and the difference
// against the run before (nSign 1 better, -1 worse, 0 the same, 2 none).
struct NGPLoadReportCol { wstring wLabel, wValue, wDelta; int nSign; };

// The strip about the level just left (Lua gives `report`, LoadingScreen.lua,
// KILL_STATS_SPEC.md): a header (head, level, the run at the right) over
// columns. bOn: there is one to draw.
struct NGPLoadReport
{
	bool bOn;
	wstring wHead, wLevel, wRight;
	int nCols;
	NGPLoadReportCol aCol[NGP_LOAD_MAX_REPORT_COLS];
};

struct NGPLoadState
{
	bool bActive;			// the NGPlus screen owns the current load
	bool bPreview;			// shown by Game:NGPLoadingScreenPreview, no load
	string sLevel;
	string sLastLevel;		// the last level begun (stats)
	int nRange;				// ticks of the current stage, NGP_LOAD_RANGE_UNKNOWN before the first
	int nTicks;
	float fLastShown;		// fShown when the last load ended (stats)
	float fShown;			// progress drawn, 0..1, never goes back within a load
	float fFixed;			// preview: fixed progress, < 0 = from the ticks
	DWORD dwStart, dwLastFrame, dwLastPump;
	DWORD dwAnim, dwAnimLast;	// animation clock, ms (radar sweep, marker pulse): a frame advances it by the time since the last one, at most anim_dt_max, so a stall does not make them jump
	DWORD dwLastTick;		// the previous loading step's time (the load's start before the first)
	DWORD dwLastLoadMs;		// how long the last load took (stats)
	int nStage, nStalls;	// the stage (a range of ResetProgressBar) the load is at; "stall" lines logged
	NGPLoadGaps gapTick, gapFrame;	// timing of the load: between steps (the loader's own time, without our frame), between own frames
	double dFrameCostMs, dFrameCostMax;	// ms the own frames took the loader (drawing, Present's wait for the vblank): all, the longest
	float fAR;				// see the file comment; set per frame
	NGPLoadLayout L;
	wstring wTitle, wHead, wHeadRight, wBrief, wCharLvl, wXP, wNGP, wPerks, wNoPerks, wTipLabel, wStatus;
	wstring wTips[NGP_LOAD_MAX_TIPS];
	int nTips, nTipFirst;
	bool bChar;
	float fXPFrac;			// < 0: no bar
	NGPLoadTex texBg, texPhoto, texMap, texSweep, texRings;
	float fPhotoU0, fPhotoV0, fPhotoU1, fPhotoV1, fPhotoAspect;
	bool bMarker;
	float fMarkU, fMarkV;
	NGPLoadPerk aPerks[NGP_LOAD_MAX_PERKS];
	int nPerks;
	int nPerkRows, nPerkPerRow;	// the rows the last frame drew the perks in, icons in a full row (stats)
	NGPLoadObj aObj[NGP_LOAD_MAX_OBJ];	// none: the brief instead
	int nObj;
	int nObjLinesDrawn;		// lines of them the last frame drew (stats)
	NGPLoadReport report;	// the previous-level strip (none: bOn false)
	int nReportColsDrawn;	// columns of it the last frame drew (stats)
	// Game:NGPLoadingScreenStats
	int nBegins, nVanilla, nOwnFrames, nOverlayFrames, nEnds, nTicksTotal, nTexLoaded, nTexMissing, nPumpLost;
	int nOwnFrames0, nOverlayFrames0;	// the counts when this load began (its log line)
	// Game:NGPLoadingScreenShots
	string sShotPrefix;
	float aShotAt[NGP_LOAD_MAX_SHOTS];
	bool aShotDone[NGP_LOAD_MAX_SHOTS];
	int nShots, nShotsWritten;
};

extern NGPLoadState g_NGPLoad;

NGPLoadColor NGP_Col(float r, float g, float b);
float NGP_LoadClamp01(float f);
// Progress of the current load 0..1 (the preview's fixed value in a preview).
float NGP_LoadProgress();
// The whole screen into the current frame (between RenderBegin / RenderEnd).
void NGP_LoadDraw(CXGame *pGame);

#endif // NGP_LOADING_SCREEN_INT_H
