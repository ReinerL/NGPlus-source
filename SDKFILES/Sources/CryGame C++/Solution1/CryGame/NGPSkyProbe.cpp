//////////////////////////////////////////////////////////////////////
// [NGP] Sky probe. See NGPSkyProbe.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <IRenderer.h>
#include <IShader.h>
#include "NGPSkyProbe.h"

// CRendElement vtable slots (CryCommon/RendElement.h order: the destructor,
// mfPrepare, ... mfCreateWorldRE, mfDraw).
#define NGP_SKY_SLOT_PREPARE	1
#define NGP_SKY_SLOT_DRAW		21
#define NGP_SKY_TYPE_OFS		0x04	// CRendElement::m_Type (as NGPRenderItemCheck reads it)
#define NGP_SKY_RING			16

typedef void (__fastcall *NGP_PFN_SKYPREPARE)(void *pThis, void *pEdx);
typedef bool (__fastcall *NGP_PFN_SKYDRAW)(void *pThis, void *pEdx, void *pShader, void *pPass);

struct NGP_SkyFrame
{
	int nFrame;          // the main frame id (GetFrameID(false)); -1: empty
	int nPrepMain;       // mfPrepare at recursion level 1
	int nDrawMain;       // mfDraw at recursion level 1
	int nDrawMainFalse;  // ... that returned false
	int nPrepRec;        // mfPrepare deeper (water / env maps)
	int nDrawRec;
	int nItems;          // render items in the lists at the first main mfPrepare
};

static int s_nState = -1;	// -1 not tried, 0 off, 1 armed
static IRenderer *s_pRend = NULL;
static void **s_ppVtbl = NULL;
static void *s_pOrigPrepare = NULL;
static void *s_pOrigDraw = NULL;
static NGP_SkyFrame s_aRing[NGP_SKY_RING];
static int s_nJudged = -1;		// the last frame judged
static int s_nSeenSky = 0;		// main-level sky draws seen since arming
static int s_nLost = 0;
static int s_nLogged = 0;
static int s_nFramesJudged = 0;
static void (*s_pfnLog)(const char *, ...) = NULL;
static int s_nStateLogged = 0;	// device state lines written
static int s_nBaseMask = -1;	// the state mask of the first main draws

int NGP_SkyProbeDeviceState(void *pDev, char *psz, int nSize);	// NGPSkyProbeState.cpp

// The device state of a main-level sky draw: the first draws as the baseline,
// then every draw whose state differs from it.
static void NGP_SkyLogState(int nFrame, int nCall)
{
	if (!s_pfnLog || s_nStateLogged >= 600)
		return;
	char sz[300];
	int nMask = NGP_SkyProbeDeviceState(s_pRend->EF_Query(EFQ_D3DDevice), sz, sizeof(sz));
	// the retail renderer's m_RP.m_NumVisObjects (+0x21DC: EF_GetObject compares it with
	// MAX_REND_OBJECTS 0x1000) and the temp object count (TArray at +0x225C: elements, count)
	int nVis = -1, nTemp = -1;
	__try
	{
		nVis = *(int *)((char *)s_pRend + 0x21DC);
		nTemp = *(int *)((char *)s_pRend + 0x225C + 4);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
	static int s_nDraws = 0;
	s_nDraws++;
	if (s_nBaseMask < 0 || s_nStateLogged < 4 || nMask != s_nBaseMask || (s_nDraws % 30) == 0)
	{
		if (s_nBaseMask < 0)
			s_nBaseMask = nMask;
		s_nStateLogged++;
		s_pfnLog("[NGP] SKYPROBE frame %d draw %d: state 0x%X%s: %s; vis objects %d, temp objects %d", nFrame, nCall, nMask,
			nMask != s_nBaseMask ? " (not as the first draws)" : "", sz, nVis, nTemp);
	}
}

static NGP_SkyFrame *NGP_SkyFrameNow()
{
	int nFrame = s_pRend->GetFrameID(false);
	NGP_SkyFrame *f = &s_aRing[(unsigned int)nFrame % NGP_SKY_RING];
	if (f->nFrame != nFrame)
	{
		memset(f, 0, sizeof(*f));
		f->nFrame = nFrame;
		f->nItems = -1;
	}
	return f;
}

static int NGP_SkyLevel()
{
	return (int)(INT_PTR)s_pRend->EF_Query(EFQ_RecurseLevel);
}

static void __fastcall NGP_SkyPrepareHook(void *pThis, void *pEdx)
{
	NGP_SkyFrame *f = NGP_SkyFrameNow();
	if (NGP_SkyLevel() <= 1)
	{
		if (!f->nPrepMain)
			f->nItems = (int)(INT_PTR)s_pRend->EF_Query(EFQ_NumRenderItems);
		f->nPrepMain++;
	}
	else
		f->nPrepRec++;
	((NGP_PFN_SKYPREPARE)s_pOrigPrepare)(pThis, pEdx);
}

static bool __fastcall NGP_SkyDrawHook(void *pThis, void *pEdx, void *pShader, void *pPass)
{
	if (NGP_SkyLevel() <= 1)
	{
		NGP_SkyFrame *g = NGP_SkyFrameNow();
		NGP_SkyLogState(g->nFrame, g->nDrawMain);
	}
	bool bRes = ((NGP_PFN_SKYDRAW)s_pOrigDraw)(pThis, pEdx, pShader, pPass);
	NGP_SkyFrame *f = NGP_SkyFrameNow();
	if (NGP_SkyLevel() <= 1)
	{
		f->nDrawMain++;
		if (!bRes)
			f->nDrawMainFalse++;
		s_nSeenSky++;
	}
	else
		f->nDrawRec++;
	return bRes;
}

static bool NGP_SkyPatchSlot(void **ppSlot, void *pNew)
{
	DWORD nOld;
	if (!VirtualProtect(ppSlot, sizeof(void *), PAGE_READWRITE, &nOld))
		return false;
	*ppSlot = pNew;
	VirtualProtect(ppSlot, sizeof(void *), nOld, &nOld);
	return true;
}

static const char *NGP_SkyProbeArm(IRenderer *pRenderer)
{
	char sz[8];
	DWORD n = GetEnvironmentVariableA("NGP_SKY_PROBE", sz, sizeof(sz));
	if (!n || n >= sizeof(sz) || sz[0] != '1')
		return NULL;	// not asked for: silent
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod)
		return "off: no XRenderD3D9.dll";
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	const char *pBase = (const char *)hMod;
	const char *pEnd = pBase + pNt->OptionalHeader.SizeOfImage;
	CRendElement *pSky = pRenderer->EF_CreateRE(eDATA_Sky);
	CRendElement *pLeaf = pRenderer->EF_CreateRE(eDATA_OcLeaf);
	if (!pSky || !pLeaf)
		return "off: EF_CreateRE made nothing";
	void **ppSky = *(void ***)pSky;
	void **ppLeaf = *(void ***)pLeaf;
	int nType = *(int *)((char *)pSky + NGP_SKY_TYPE_OFS);
	pSky->Release();
	pLeaf->Release();
	if (nType != eDATA_Sky)
		return "off: the CRESky's type is not where the probe reads it";
	if ((const char *)ppSky < pBase || (const char *)ppSky >= pEnd)
		return "off: the CRESky vtable is not in the renderer";
	for (int i = 0; i <= NGP_SKY_SLOT_DRAW; i++)
		if ((const char *)ppSky[i] < pBase || (const char *)ppSky[i] >= pEnd)
			return "off: a CRESky vtable slot is not in the renderer";
	if (ppSky[NGP_SKY_SLOT_PREPARE] == ppLeaf[NGP_SKY_SLOT_PREPARE] || ppSky[NGP_SKY_SLOT_DRAW] == ppLeaf[NGP_SKY_SLOT_DRAW])
		return "off: the CRESky does not override the slots the probe takes for mfPrepare / mfDraw";
	for (int i = 0; i < NGP_SKY_RING; i++)
		s_aRing[i].nFrame = -1;
	s_pRend = pRenderer;
	s_ppVtbl = ppSky;
	s_pOrigPrepare = ppSky[NGP_SKY_SLOT_PREPARE];
	s_pOrigDraw = ppSky[NGP_SKY_SLOT_DRAW];
	if (!NGP_SkyPatchSlot(&ppSky[NGP_SKY_SLOT_PREPARE], (void *)NGP_SkyPrepareHook)
		|| !NGP_SkyPatchSlot(&ppSky[NGP_SKY_SLOT_DRAW], (void *)NGP_SkyDrawHook))
		return "off: the vtable could not be written";
	s_nState = 1;
	static char szOn[128];
	_snprintf(szOn, sizeof(szOn), "on: CRESky vtable XRenderD3D9.dll+0x%X, mfPrepare +0x%X, mfDraw +0x%X",
		(unsigned int)((const char *)ppSky - pBase), (unsigned int)((const char *)s_pOrigPrepare - pBase),
		(unsigned int)((const char *)s_pOrigDraw - pBase));
	szOn[sizeof(szOn) - 1] = 0;
	return szOn;
}

void NGP_SkyProbeTick(IRenderer *pRenderer, void (*pfnLog)(const char *, ...))
{
	if (!pRenderer || !pfnLog)
		return;
	if (s_nState < 0)
	{
		s_pfnLog = pfnLog;
		s_nState = 0;
		const char *psz = NGP_SkyProbeArm(pRenderer);
		if (psz)
			pfnLog("[NGP] SKYPROBE %s", psz);
		return;
	}
	if (s_nState != 1)
		return;
	// judge every complete frame (the current one may still be drawing)
	int nNow = pRenderer->GetFrameID(false);
	int nFrom = s_nJudged < 0 ? nNow - 1 : s_nJudged + 1;
	if (nNow - nFrom > NGP_SKY_RING - 2)
		nFrom = nNow - (NGP_SKY_RING - 2);
	for (int nF = nFrom; nF < nNow; nF++)
	{
		NGP_SkyFrame *f = &s_aRing[(unsigned int)nF % NGP_SKY_RING];
		bool bKnown = f->nFrame == nF;
		int nPrep = bKnown ? f->nPrepMain : 0;
		int nDraw = bKnown ? f->nDrawMain : 0;
		s_nFramesJudged++;
		if (s_nSeenSky > 0 && (nDraw == 0 || (bKnown && f->nDrawMainFalse)))
		{
			s_nLost++;
			if (s_nLogged < 200)
			{
				s_nLogged++;
				pfnLog("[NGP] SKYPROBE frame %d: main sky prepared %d, drawn %d (%d false); recursion prepared %d, drawn %d; render items %d (lost %d of %d frames)",
					nF, nPrep, nDraw, bKnown ? f->nDrawMainFalse : 0, bKnown ? f->nPrepRec : 0, bKnown ? f->nDrawRec : 0,
					bKnown ? f->nItems : -1, s_nLost, s_nFramesJudged);
			}
		}
	}
	s_nJudged = nNow - 1;
}

void NGP_SkyProbeShutdown()
{
	if (s_nState == 1 && s_ppVtbl)
	{
		NGP_SkyPatchSlot(&s_ppVtbl[NGP_SKY_SLOT_PREPARE], s_pOrigPrepare);
		NGP_SkyPatchSlot(&s_ppVtbl[NGP_SKY_SLOT_DRAW], s_pOrigDraw);
	}
	s_nState = 0;
	s_ppVtbl = NULL;
}
