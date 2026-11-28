//////////////////////////////////////////////////////////////////////
// [NGP] Sound occlusion -- see NGPSoundOcclusion.h, CRYGAME_DLL_SPEC.md
// section 123 and SOUND_OCCLUSION_SPEC.md.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <string.h>
#include <stdio.h>
#include <new>
#include <I3DEngine.h>
#include <ISound.h>
#include "NGPSoundOcclusion.h"
#include "NGPSoundSpeed.h"
#include "NGPRoomReverb.h"

// ---- crysound.dll (FMOD 3.61, CS_ prefix, __stdcall) ----------------------

#define NGP_CS_LOOP_OFF     0x00000001
#define NGP_CS_LOOP_NORMAL  0x00000002
#define NGP_CS_LOOP_BIDI    0x00000004
#define NGP_CS_8BITS        0x00000008
#define NGP_CS_16BITS       0x00000010
#define NGP_CS_MONO         0x00000020
#define NGP_CS_STEREO       0x00000040
#define NGP_CS_UNSIGNED     0x00000080
#define NGP_CS_SIGNED       0x00000100
#define NGP_CS_DELTA        0x00000200
#define NGP_CS_IT214        0x00000400
#define NGP_CS_IT215        0x00000800
#define NGP_CS_HW3D         0x00001000
#define NGP_CS_2D           0x00002000
#define NGP_CS_HW2D         0x00080000
#define NGP_CS_XADPCM       0x00400000
#define NGP_CS_VAG          0x00800000
#define NGP_CS_GCADPCM      0x02000000
#define NGP_CS_FREE         (-1)
#define NGP_CS_UNMANAGED    (-2)

#define NGP_CS_LOOPS        (NGP_CS_LOOP_OFF | NGP_CS_LOOP_NORMAL | NGP_CS_LOOP_BIDI)
#define NGP_CS_PACKED       (NGP_CS_DELTA | NGP_CS_IT214 | NGP_CS_IT215 | NGP_CS_XADPCM | NGP_CS_VAG | NGP_CS_GCADPCM)
// what a twin keeps of its original's mode (the data is 16-bit signed PCM)
#define NGP_CS_TWIN_KEEP    (NGP_CS_LOOPS | NGP_CS_MONO | NGP_CS_STEREO | NGP_CS_HW3D | NGP_CS_2D | NGP_CS_HW2D)

typedef unsigned int (__stdcall *NGPFnSampleGetMode)(void *s);
typedef unsigned int (__stdcall *NGPFnSampleGetLength)(void *s);
typedef signed char (__stdcall *NGPFnSampleLock)(void *s, int off, int len, void **p1, void **p2, unsigned int *l1, unsigned int *l2);
typedef signed char (__stdcall *NGPFnSampleUnlock)(void *s, void *p1, void *p2, unsigned int l1, unsigned int l2);
typedef void *(__stdcall *NGPFnSampleAlloc)(int index, int length, unsigned int mode, int freq, int vol, int pan, int pri);
typedef void (__stdcall *NGPFnSampleFree)(void *s);
typedef signed char (__stdcall *NGPFnSampleUpload)(void *s, void *data, unsigned int mode);
typedef signed char (__stdcall *NGPFnSampleSetMode)(void *s, unsigned int mode);
typedef signed char (__stdcall *NGPFnSampleSetLoopPoints)(void *s, int a, int b);
typedef signed char (__stdcall *NGPFnSampleGetLoopPoints)(void *s, int *a, int *b);
typedef signed char (__stdcall *NGPFnSampleGetDefaults)(void *s, int *freq, int *vol, int *pan, int *pri);
typedef signed char (__stdcall *NGPFnSampleSetMinMax)(void *s, float fMin, float fMax);
typedef int (__stdcall *NGPFnPlaySoundExO)(int ch, void *s, void *dsp, signed char paused);
typedef signed char (__stdcall *NGPFnChan)(int ch);
typedef signed char (__stdcall *NGPFnChanInt)(int ch, int v);
typedef int (__stdcall *NGPFnChanGetInt)(int ch);
typedef signed char (__stdcall *NGPFnChanSetPaused)(int ch, signed char p);
typedef signed char (__stdcall *NGPFnChanGetPaused)(int ch);
typedef signed char (__stdcall *NGPFnChan3D)(int ch, float *pos, float *vel);
typedef unsigned int (__stdcall *NGPFnChanGetPos)(int ch);
typedef signed char (__stdcall *NGPFnChanSetPos)(int ch, unsigned int off);
typedef void *(__stdcall *NGPFnChanSample)(int ch);

static NGPFnSampleGetMode s_cGetMode;
static NGPFnSampleGetLength s_cGetLength;
static NGPFnSampleLock s_cLock;
static NGPFnSampleUnlock s_cUnlock;
static NGPFnSampleAlloc s_cAlloc;
static NGPFnSampleFree s_cFree;
static NGPFnSampleUpload s_cUpload;
static NGPFnSampleSetMode s_cSetMode;
static NGPFnSampleSetLoopPoints s_cSetLoop;
static NGPFnSampleGetLoopPoints s_cGetLoop;
static NGPFnSampleGetDefaults s_cGetDefaults;
static NGPFnSampleSetMinMax s_cSetMinMax;
static NGPFnPlaySoundExO s_cPlay;
static NGPFnChan s_cStop;
static NGPFnChanInt s_cSetVolume;
static NGPFnChanGetInt s_cGetVolume;
static NGPFnChanSetPaused s_cSetPaused;
static NGPFnChanGetPaused s_cGetPaused;
static NGPFnChan3D s_c3DSet;
static NGPFnChan3D s_c3DGet;
static NGPFnChanInt s_cSetFreq;
static NGPFnChanGetInt s_cGetFreq;
static NGPFnChanInt s_cSetPriority;
static NGPFnChanGetInt s_cGetPriority;
static NGPFnChanGetPos s_cGetPos;
static NGPFnChanSetPos s_cSetPos;
static NGPFnChanSample s_cGetSample;

struct NGPOccProc
{
	const char *pszName;
	void **ppFn;
};

static NGPOccProc s_aProcs[] =
{
	{ "_CS_Sample_GetMode@4",          (void **)&s_cGetMode },
	{ "_CS_Sample_GetLength@4",        (void **)&s_cGetLength },
	{ "_CS_Sample_Lock@28",            (void **)&s_cLock },
	{ "_CS_Sample_Unlock@20",          (void **)&s_cUnlock },
	{ "_CS_Sample_Alloc@28",           (void **)&s_cAlloc },
	{ "_CS_Sample_Free@4",             (void **)&s_cFree },
	{ "_CS_Sample_Upload@12",          (void **)&s_cUpload },
	{ "_CS_Sample_SetMode@8",          (void **)&s_cSetMode },
	{ "_CS_Sample_SetLoopPoints@12",   (void **)&s_cSetLoop },
	{ "_CS_Sample_GetLoopPoints@12",   (void **)&s_cGetLoop },
	{ "_CS_Sample_GetDefaults@20",     (void **)&s_cGetDefaults },
	{ "_CS_Sample_SetMinMaxDistance@12", (void **)&s_cSetMinMax },
	{ "_CS_PlaySoundEx@16",            (void **)&s_cPlay },
	{ "_CS_StopSound@4",               (void **)&s_cStop },
	{ "_CS_SetVolume@8",               (void **)&s_cSetVolume },
	{ "_CS_GetVolume@4",               (void **)&s_cGetVolume },
	{ "_CS_SetPaused@8",               (void **)&s_cSetPaused },
	{ "_CS_GetPaused@4",               (void **)&s_cGetPaused },
	{ "_CS_3D_SetAttributes@12",       (void **)&s_c3DSet },
	{ "_CS_3D_GetAttributes@12",       (void **)&s_c3DGet },
	{ "_CS_SetFrequency@8",            (void **)&s_cSetFreq },
	{ "_CS_GetFrequency@4",            (void **)&s_cGetFreq },
	{ "_CS_SetPriority@8",             (void **)&s_cSetPriority },
	{ "_CS_GetPriority@4",             (void **)&s_cGetPriority },
	{ "_CS_GetCurrentPosition@4",      (void **)&s_cGetPos },
	{ "_CS_SetCurrentPosition@8",      (void **)&s_cSetPos },
	{ "_CS_GetCurrentSample@4",        (void **)&s_cGetSample },
};
#define NGP_OCC_PROCS (sizeof(s_aProcs) / sizeof(s_aProcs[0]))

// ---- state ----------------------------------------------------------------

static ISystem *s_pSystem = NULL;
static bool s_bInstalled = false;
static bool s_bActive = true;
static float s_fNow = 0.0f;
static CRITICAL_SECTION s_cs;
static bool s_bCSReady = false;
static SNGPOccSettings s_set;
static SNGPOccInfo s_info;

// The position of the ISound being played (the vtable hook), for the
// CS_PlaySoundEx it leads to.
struct NGPOccPending
{
	bool bValid;
	Vec3 vPos;
};
static NGPOccPending s_pend = { false };
static bool s_bLastPickHadPos = false;
static float s_fPendGain = 1.0f;     // a muffled start without a twin: its volume share

// The last CS_Sample_SetMinMaxDistance (CSound::Play sets it right before
// CS_PlaySoundEx): a twin plays with its original's distances.
static void *s_pMinMaxSample = NULL;
static float s_fMinMaxMin = 1.0f, s_fMinMaxMax = 1000.0f;

// ---- the channels: a volume share per channel (CS_SetVolume hook) -----------

#define NGP_OCC_CHANS 4096
struct NGPOccChan
{
	int nHandle;        // -1: free
	int nLevel;         // the level it was started at
	float fGain;        // its volume share
	int nEngineVol;     // the last volume CrySound set (-1: none yet)
};
static NGPOccChan s_aChans[NGP_OCC_CHANS];

static NGPOccChan *NGP_OccChan(int nHandle)
{
	if (nHandle < 0)
		return NULL;
	NGPOccChan &c = s_aChans[nHandle & (NGP_OCC_CHANS - 1)];
	return (c.nHandle == nHandle) ? &c : NULL;
}

// ---- twins ----------------------------------------------------------------

#define NGP_OCC_TWINS 512
#define NGP_OCC_MAX_FRAMES (48000 * 180)   // longer samples (3 min) get no twin
struct NGPOccTwin
{
	void *pOrig;        // NULL: free
	int nLevel;
	void *pTwin;
	int nBytes;
	float fLastUse;
	float fSeconds;     // its length: a one-shot started at fLastUse plays this long
};
static NGPOccTwin s_aTwins[NGP_OCC_TWINS];

// A twin may be freed only when unused for the evict age and longer than
// itself (a long one-shot still playing is never cut).
static bool NGP_OccTwinBusy(const NGPOccTwin &t)
{
	float fAge = s_fNow - t.fLastUse;
	return fAge < s_set.fEvictAge || fAge < t.fSeconds + 1.0f;
}
static int s_nTwinBytes = 0;

// ---- loops followed while they play ---------------------------------------

#define NGP_OCC_LOOPS 64
struct NGPOccLoop
{
	bool bUsed;
	int nCarrier;               // the CSound's own channel
	void *pOrig;
	void *pCarrierSample;       // what the carrier plays
	int nCarrierLevel;
	int aVoice[NGP_OCC_LEVELS]; // channel per level (the carrier's at its level), -1 none
	void *apVoiceSample[NGP_OCC_LEVELS];
	float afGain[NGP_OCC_LEVELS];
	int nTarget;
	float fNextCheck;
	float afWorld[3];           // where the sound is (world axes): its start, then CS_3D_SetAttributes
	float fMin;                 // its 3D min distance (0 not known): a loud one is muffled less
};
static NGPOccLoop s_aLoops[NGP_OCC_LOOPS];
static Vec3 s_vLastPickPos(0.0f, 0.0f, 0.0f);

// ---- import and vtable slots ----------------------------------------------

typedef signed char (__stdcall *NGPFnSetVolumeHook)(int ch, int vol);
static signed char __stdcall NGP_OccHookSetVolume(int nChannel, int nVolume);
static void __stdcall NGP_OccHookSampleFree(void *pSample);
static signed char __stdcall NGP_OccHookSetMinMax(void *pSample, float fMin, float fMax);
static signed char __stdcall NGP_OccHook3DSet(int nChannel, float *pPos, float *pVel);

struct NGPOccImport
{
	const char *pszName;
	void *pHook;
	void **pSlot;
	void *pReal;
};
static NGPOccImport s_aImports[] =
{
	{ "_CS_SetVolume@8",                 (void *)NGP_OccHookSetVolume,   NULL, NULL },
	{ "_CS_Sample_Free@4",               (void *)NGP_OccHookSampleFree,  NULL, NULL },
	{ "_CS_Sample_SetMinMaxDistance@12", (void *)NGP_OccHookSetMinMax,   NULL, NULL },
	{ "_CS_3D_SetAttributes@12",         (void *)NGP_OccHook3DSet,       NULL, NULL },
};
#define NGP_OCC_IMPORTS (sizeof(s_aImports) / sizeof(s_aImports[0]))

// ISound::Play's slot in the vtable (CryCommon/ISound.h: AddEventListener,
// RemoveEventListener, IsPlaying, IsPlayingVirtual, IsLoading, IsLoaded,
// Play): the same header CryGame calls every sound through.
#define NGP_OCC_PLAY_SLOT 6
typedef void (__fastcall *NGPFnSoundPlay)(ISound *pThis, void *pEdx, float fRatio, bool bForce, bool bSetRatio);
static NGPFnSoundPlay s_pfnSoundPlay = NULL;
static void **s_pPlaySlot = NULL;
// The ISound inside ISound::Play now (NULL outside): the room reverb reads
// its name (section 126).
static ISound *s_pPlayingSound = NULL;

// ---- the engine's vis areas (Cry3DEngine/VisAreas.h, basicarea.h) -------------
//
// struct CVisArea : CBasicArea, IVisArea. CBasicArea has no vtable, so MSVC
// puts IVisArea's vtable pointer first: CVisArea* == IVisArea* (offset 0),
// CBasicArea at 4 (120 bytes: entity lists, m_vBoxMin at 4 + 60, m_vBoxMax
// at 4 + 72 ...). Then m_vGeomBoxMin/Max, m_sName[32] at 148,
// m_lstConnections (+32 from the name), m_vConnNormals[2], m_nRndFrameId,
// m_bActive (+72 from the name: 220). Read in the retail Cry3DEngine.dll
// (2026-11-23): IsPortal is `add ecx, 0x94; push "portal"; push ecx; call
// strstr` (the name at 148, no this-adjustment), the constructor writes
// `mov byte [esi+0xDC], 1` and ActivatePortal `mov [eax+0xDC], bl`
// (m_bActive at 220) on list elements used as they are. IsPortal() is
// "portal" in the name. Every read is checked before it is trusted
// (NGP_OccAreaOk); a layout that does not check out leaves the public API.

#define NGP_OCC_CVIS_TO_IVIS   0
#define NGP_OCC_IVIS_TO_NAME   148
#define NGP_OCC_NAME_TO_CONN   32
#define NGP_OCC_NAME_TO_ACTIVE 72
#define NGP_OCC_IVIS_TO_BOXMIN 64
#define NGP_OCC_IVIS_TO_BOXMAX 76
#define NGP_OCC_CONN_MAX       64

struct NGPOccList2
{
	void **pElements;
	int nCount;
	int nAllocated;
};

static void *s_pVisVtbl = NULL;     // the IVisArea vtable of the first area met
static int s_nLayout = 0;           // 2 engine data, 1 public API, 0 not known yet

static char *NGP_OccName(IVisArea *p)
{
	return (char *)p + NGP_OCC_IVIS_TO_NAME;
}

static bool NGP_OccAreaOk(IVisArea *p)
{
	if (!p)
		return false;
	if (IsBadReadPtr(p, NGP_OCC_IVIS_TO_NAME + NGP_OCC_NAME_TO_ACTIVE + 1))
		return false;
	if (s_pVisVtbl && *(void **)p != s_pVisVtbl)
		return false;
	const char *pszName = NGP_OccName(p);
	int i;
	for (i = 0; i < 32 && pszName[i]; i++)
	{
		if ((unsigned char)pszName[i] < 32)
			return false;
	}
	if (i == 32)
		return false;
	const float *pMin = (const float *)((char *)p + NGP_OCC_IVIS_TO_BOXMIN);
	const float *pMax = (const float *)((char *)p + NGP_OCC_IVIS_TO_BOXMAX);
	for (i = 0; i < 3; i++)
	{
		if (!(pMin[i] <= pMax[i]) || pMin[i] < -100000.0f || pMax[i] > 100000.0f)
			return false;
	}
	const NGPOccList2 *pList = (const NGPOccList2 *)(pszName + NGP_OCC_NAME_TO_CONN);
	if (pList->nCount < 0 || pList->nCount > NGP_OCC_CONN_MAX)
		return false;
	if (pList->nCount > 0 && IsBadReadPtr(pList->pElements, pList->nCount * sizeof(void *)))
		return false;
	return true;
}

static bool NGP_OccIsPortal(IVisArea *p)
{
	return strstr(NGP_OccName(p), "portal") != NULL;
}

static int NGP_OccConnCount(IVisArea *p)
{
	return ((const NGPOccList2 *)(NGP_OccName(p) + NGP_OCC_NAME_TO_CONN))->nCount;
}

static IVisArea *NGP_OccConn(IVisArea *p, int i)
{
	const NGPOccList2 *pList = (const NGPOccList2 *)(NGP_OccName(p) + NGP_OCC_NAME_TO_CONN);
	char *pC = (char *)pList->pElements[i];
	return pC ? (IVisArea *)(pC + NGP_OCC_CVIS_TO_IVIS) : NULL;
}

static bool NGP_OccActive(IVisArea *p)
{
	return *(bool *)(NGP_OccName(p) + NGP_OCC_NAME_TO_ACTIVE);
}

static float NGP_OccBottom(IVisArea *p)
{
	return ((const float *)((char *)p + NGP_OCC_IVIS_TO_BOXMIN))[2];
}

// The first area met decides whether the engine's data can be read: itself
// and its connections check out, and an area's connections are portals and
// a portal's areas.
static void NGP_OccProbeLayout(IVisArea *p)
{
	if (s_nLayout || !p)
		return;
	const char *pszWhy = "";
	bool bOk = !IsBadReadPtr(p, sizeof(void *));
	if (bOk)
	{
		s_pVisVtbl = *(void **)p;
		bOk = NGP_OccAreaOk(p);
		if (!bOk)
			pszWhy = "; the area's data does not check out";
	}
	int nConn = bOk ? NGP_OccConnCount(p) : 0;
	for (int i = 0; bOk && i < nConn; i++)
	{
		IVisArea *pC = NGP_OccConn(p, i);
		bOk = NGP_OccAreaOk(pC);
		if (!bOk)
			pszWhy = "; a connection's data does not check out";
		else if (NGP_OccIsPortal(pC) == NGP_OccIsPortal(p))
		{
			bOk = false;
			pszWhy = "; an area joined to an area (or a portal to a portal)";
		}
	}
	s_nLayout = bOk ? 2 : 1;
	if (!bOk)
		s_pVisVtbl = NULL;
	if (s_pSystem && s_pSystem->GetILog())
		s_pSystem->GetILog()->Log("\001[NGP] SOUNDOCC layout: %s (first area \"%.31s\", %d connections%s)",
			bOk ? "the engine's portal data" : "public API only (doors and windows not seen)",
			bOk ? NGP_OccName(p) : "?", nConn, pszWhy);
}

// ---- pricing a way ----------------------------------------------------------

static SNGPOccGraph s_graph;
static IVisArea *s_apNode[NGP_OCC_MAX_NODES];

static int NGP_OccNodeOf(IVisArea *p, int *pQueue, int *pnQueue)
{
	for (int i = 0; i < s_graph.nNodes; i++)
	{
		if (s_apNode[i] == p)
			return i;
	}
	if (!NGP_OccAreaOk(p))
		return -1;
	bool bPortal = NGP_OccIsPortal(p);
	int n = NGP_OccGraphAdd(s_graph, bPortal);
	if (n < 0)
		return -1;
	s_apNode[n] = p;
	SNGPOccNode &node = s_graph.aNodes[n];
	if (bPortal)
	{
		node.bActive = NGP_OccActive(p);
		int nConn = NGP_OccConnCount(p);
		node.bOutdoor = (nConn == 1);
		float afFloors[2];
		int nFloors = 0;
		for (int i = 0; i < nConn && nFloors < 2; i++)
		{
			IVisArea *pA = NGP_OccConn(p, i);
			if (NGP_OccAreaOk(pA))
				afFloors[nFloors++] = NGP_OccBottom(pA);
		}
		node.bWindow = NGP_OccIsWindow(NGP_OccBottom(p), afFloors, nFloors, s_set.fWindowSill);
	}
	pQueue[(*pnQueue)++] = n;
	return n;
}

// The graph around the listener's and the sound's areas (both NULL-able),
// grown breadth-first from both ends at once. False when the engine data
// does not check out on the way.
static bool NGP_OccBuild(IVisArea *pL, IVisArea *pS, int *pnL, int *pnS)
{
	NGP_OccGraphClear(s_graph);
	int aQueue[NGP_OCC_MAX_NODES];
	int nQueue = 0, nHead = 0;
	*pnL = *pnS = NGP_OCC_OUT;
	if (pL && (*pnL = NGP_OccNodeOf(pL, aQueue, &nQueue)) < 0)
		return false;
	if (pS && (*pnS = NGP_OccNodeOf(pS, aQueue, &nQueue)) < 0)
		return false;
	while (nHead < nQueue)
	{
		int n = aQueue[nHead++];
		IVisArea *p = s_apNode[n];
		int nConn = NGP_OccConnCount(p);
		for (int i = 0; i < nConn; i++)
		{
			IVisArea *pC = NGP_OccConn(p, i);
			int m = NGP_OccNodeOf(pC, aQueue, &nQueue);
			if (m < 0)
			{
				if (s_graph.nNodes >= NGP_OCC_MAX_NODES)
					return true;        // the far parts are left out: no way through them
				return false;
			}
			NGP_OccGraphLink(s_graph, n, m);
		}
	}
	return true;
}

// The public API's guess: the same area, areas joined through open portals
// within one or a few steps; indoors and outdoors apart is strong.
static float NGP_OccPublicCost(I3DEngine *p3D, IVisArea *pL, IVisArea *pS)
{
	if (pL == pS)
		return 0.0f;
	if (!pL || !pS)
		return NGP_OCC_FAR;
	if (p3D->IsVisAreasConnected(pL, pS, 1, true))
		return s_set.costs.fOpen;
	if (p3D->IsVisAreasConnected(pL, pS, 2, true))
		return s_set.costs.fOpen * 2.0f;
	return NGP_OCC_FAR;
}

// The level of a sound at vPos heard by the listener now; *pfCost its way.
// A loud sound (its 3D min distance at least fLoudMin: rotors, engines,
// explosions) carries through a doorway or a window: one level less.
static int NGP_OccLoudEase(int nLevel, float fMin)
{
	if (s_set.fLoudMin > 0.0f && fMin >= s_set.fLoudMin && nLevel > NGP_OCC_CLEAR)
	{
		s_info.nEased++;
		return nLevel - 1;
	}
	return nLevel;
}

static int NGP_OccPrice(const Vec3 &vPos, float *pfCost, IVisArea **ppL, IVisArea **ppS)
{
	*pfCost = 0.0f;
	if (ppL)
		*ppL = NULL;
	if (ppS)
		*ppS = NULL;
	if (!s_pSystem)
		return NGP_OCC_CLEAR;
	I3DEngine *p3D = s_pSystem->GetI3DEngine();
	ISoundSystem *pSS = s_pSystem->GetISoundSystem();
	if (!p3D || !pSS)
		return NGP_OCC_CLEAR;
	Vec3 vL = pSS->GetListenerPos();
	IVisArea *pL = p3D->GetVisAreaFromPos(vL);
	IVisArea *pS = p3D->GetVisAreaFromPos(vPos);
	if (!pS && s_set.fProbeLift > 0.0f)
		pS = p3D->GetVisAreaFromPos(vPos + Vec3(0.0f, 0.0f, s_set.fProbeLift));
	if (ppL)
		*ppL = pL;
	if (ppS)
		*ppS = pS;
	if (pL == pS)
		return NGP_OCC_CLEAR;
	NGP_OccProbeLayout(pL ? pL : pS);
	float fCost = NGP_OCC_FAR;
	int nL, nS;
	if (s_nLayout == 2 && NGP_OccBuild(pL, pS, &nL, &nS))
		fCost = NGP_OccPathCost(s_graph, nL, nS, s_set.costs);
	else
		fCost = NGP_OccPublicCost(p3D, pL, pS);
	*pfCost = fCost;
	return NGP_OccLevel(fCost, s_set.costs);
}

// ---- twins ----------------------------------------------------------------

static void NGP_OccFreeTwin(NGPOccTwin &t)
{
	if (!t.pOrig)
		return;
	if (t.pTwin)
	{
		NGP_RoomReverbSampleFree(t.pTwin);	// [NGP] section 126: its reverb send copy goes too
		s_cFree(t.pTwin);
	}
	s_nTwinBytes -= t.nBytes;
	t.pOrig = NULL;
	t.pTwin = NULL;
	t.nBytes = 0;
}

static bool NGP_OccTwinInLoop(void *pTwin)
{
	for (int i = 0; i < NGP_OCC_LOOPS; i++)
	{
		const NGPOccLoop &l = s_aLoops[i];
		if (!l.bUsed)
			continue;
		for (int k = 0; k < NGP_OCC_LEVELS; k++)
		{
			if (l.aVoice[k] >= 0 && l.apVoiceSample[k] == pTwin)
				return true;
		}
	}
	return false;
}

// Room for nBytes more: the oldest twins unused for fEvictAge go.
static bool NGP_OccMakeRoom(int nBytes)
{
	while (s_nTwinBytes + nBytes > s_set.nBudgetBytes)
	{
		int nOldest = -1;
		for (int i = 0; i < NGP_OCC_TWINS; i++)
		{
			NGPOccTwin &t = s_aTwins[i];
			if (!t.pOrig || NGP_OccTwinBusy(t) || NGP_OccTwinInLoop(t.pTwin))
				continue;
			if (nOldest < 0 || t.fLastUse < s_aTwins[nOldest].fLastUse)
				nOldest = i;
		}
		if (nOldest < 0)
			return false;
		NGP_OccFreeTwin(s_aTwins[nOldest]);
	}
	return true;
}

// The original's PCM through the level's filter into a new unmanaged sample.
static void *NGP_OccMakeTwin(void *pOrig, int nLevel, int *pnBytes, float *pfSeconds)
{
	unsigned int nMode = s_cGetMode(pOrig);
	if (nMode & NGP_CS_PACKED)
		return NULL;
	bool b8 = (nMode & NGP_CS_8BITS) != 0;
	int nCh = (nMode & NGP_CS_STEREO) ? 2 : 1;
	int nFrames = (int)s_cGetLength(pOrig);
	if (nFrames <= 0 || nFrames > NGP_OCC_MAX_FRAMES)
		return NULL;
	int nTwinBytes = nFrames * nCh * 2;
	if (!NGP_OccMakeRoom(nTwinBytes))
		return NULL;
	int nFreq = 0, nVol = 255, nPan = 128, nPri = 128;
	s_cGetDefaults(pOrig, &nFreq, &nVol, &nPan, &nPri);
	if (nFreq <= 0)
		return NULL;
	short *pBuf = new (std::nothrow) short[nFrames * nCh];
	if (!pBuf)
		return NULL;
	void *p1 = NULL, *p2 = NULL;
	unsigned int l1 = 0, l2 = 0;
	int nSrcBytes = nFrames * nCh * (b8 ? 1 : 2);
	if (!s_cLock(pOrig, 0, nSrcBytes, &p1, &p2, &l1, &l2) || !p1)
	{
		delete[] pBuf;
		return NULL;
	}
	int nValues = nFrames * nCh, nGot = 0;
	unsigned char *apPart[2] = { (unsigned char *)p1, (unsigned char *)p2 };
	unsigned int anLen[2] = { l1, p2 ? l2 : 0 };
	bool bUnsigned = (nMode & NGP_CS_UNSIGNED) != 0;
	for (int nPart = 0; nPart < 2; nPart++)
	{
		if (!apPart[nPart])
			continue;
		if (b8)
		{
			for (unsigned int i = 0; i < anLen[nPart] && nGot < nValues; i++)
				pBuf[nGot++] = (short)NGP_OccPcm8To16(apPart[nPart][i], bUnsigned);
		}
		else
		{
			unsigned int nCopy = anLen[nPart] / 2;
			if ((int)nCopy > nValues - nGot)
				nCopy = nValues - nGot;
			memcpy(pBuf + nGot, apPart[nPart], nCopy * 2);
			nGot += nCopy;
		}
	}
	s_cUnlock(pOrig, p1, p2, l1, l2);
	if (nGot < nValues)
		memset(pBuf + nGot, 0, (nValues - nGot) * 2);
	bool bLoop = (nMode & (NGP_CS_LOOP_NORMAL | NGP_CS_LOOP_BIDI)) != 0;
	NGP_OccFilterPcm16(pBuf, nFrames, nCh, nFreq, s_set.aFilters[nLevel], bLoop);
	unsigned int nTwinMode = (nMode & NGP_CS_TWIN_KEEP) | NGP_CS_16BITS | NGP_CS_SIGNED;
	void *pTwin = s_cAlloc(NGP_CS_UNMANAGED, nFrames, nTwinMode, nFreq, nVol, nPan, nPri);
	if (pTwin && !s_cUpload(pTwin, pBuf, NGP_CS_16BITS | NGP_CS_SIGNED | (nCh == 2 ? NGP_CS_STEREO : NGP_CS_MONO)))
	{
		s_cFree(pTwin);
		pTwin = NULL;
	}
	delete[] pBuf;
	if (!pTwin)
		return NULL;
	int nA = 0, nB = 0;
	if (s_cGetLoop(pOrig, &nA, &nB))
		s_cSetLoop(pTwin, nA, nB);
	*pnBytes = nTwinBytes;
	*pfSeconds = (float)nFrames / (float)nFreq;
	return pTwin;
}

// The twin of pOrig at nLevel, made when missing; NULL when it cannot be.
static void *NGP_OccTwin(void *pOrig, int nLevel)
{
	if (nLevel <= NGP_OCC_CLEAR || nLevel >= NGP_OCC_LEVELS || !pOrig)
		return pOrig;
	int nFree = -1;
	for (int i = 0; i < NGP_OCC_TWINS; i++)
	{
		NGPOccTwin &t = s_aTwins[i];
		if (t.pOrig == pOrig && t.nLevel == nLevel)
		{
			t.fLastUse = s_fNow;
			return t.pTwin;
		}
		if (!t.pOrig && nFree < 0)
			nFree = i;
	}
	if (nFree < 0)
	{
		// every slot taken: the oldest unused one goes
		for (int i = 0; i < NGP_OCC_TWINS; i++)
		{
			NGPOccTwin &t = s_aTwins[i];
			if (NGP_OccTwinInLoop(t.pTwin) || NGP_OccTwinBusy(t))
				continue;
			if (nFree < 0 || t.fLastUse < s_aTwins[nFree].fLastUse)
				nFree = i;
		}
		if (nFree < 0)
			return NULL;
		NGP_OccFreeTwin(s_aTwins[nFree]);
	}
	int nBytes = 0;
	float fSeconds = 0.0f;
	void *pTwin = NGP_OccMakeTwin(pOrig, nLevel, &nBytes, &fSeconds);
	if (!pTwin)
	{
		s_info.nTwinFailed++;
		return NULL;
	}
	NGPOccTwin &t = s_aTwins[nFree];
	t.pOrig = pOrig;
	t.nLevel = nLevel;
	t.pTwin = pTwin;
	t.nBytes = nBytes;
	t.fLastUse = s_fNow;
	t.fSeconds = fSeconds;
	s_nTwinBytes += nBytes;
	return pTwin;
}

// A twin plays as its original is set now: its loop mode (CSound sets it on
// the sample before every play) and its 3D distances.
static void NGP_OccTwinFollow(void *pOrig, void *pTwin)
{
	if (!pTwin || pTwin == pOrig)
		return;
	unsigned int nOrig = s_cGetMode(pOrig);
	unsigned int nTwin = s_cGetMode(pTwin);
	unsigned int nWant = (nTwin & ~NGP_CS_LOOPS) | (nOrig & NGP_CS_LOOPS);
	if (nWant != nTwin)
		s_cSetMode(pTwin, nWant);
	if (s_pMinMaxSample == pOrig)
		s_cSetMinMax(pTwin, s_fMinMaxMin, s_fMinMaxMax);
}

static void NGP_OccFreeAllTwins()
{
	for (int i = 0; i < NGP_OCC_TWINS; i++)
		NGP_OccFreeTwin(s_aTwins[i]);
	s_nTwinBytes = 0;
}

// ---- loops ----------------------------------------------------------------

static void NGP_OccApplyVolume(NGPOccLoop &l, int nLevel)
{
	int nCh = l.aVoice[nLevel];
	if (nCh < 0)
		return;
	NGPOccChan *pC = NGP_OccChan(l.nCarrier);
	int nVol = (pC && pC->nEngineVol >= 0) ? pC->nEngineVol : s_cGetVolume(l.nCarrier);
	if (nLevel == l.nCarrierLevel && pC)
	{
		pC->fGain = l.afGain[nLevel];
		if (pC->nEngineVol < 0)
			pC->nEngineVol = nVol;
	}
	s_cSetVolume(nCh, NGP_OccScaleVolume(nVol, l.afGain[nLevel]));
}

static void NGP_OccStopVoice(NGPOccLoop &l, int nLevel)
{
	if (nLevel == l.nCarrierLevel || l.aVoice[nLevel] < 0)
		return;
	if (s_cGetSample(l.aVoice[nLevel]) == l.apVoiceSample[nLevel])
		s_cStop(l.aVoice[nLevel]);
	l.aVoice[nLevel] = -1;
	l.apVoiceSample[nLevel] = NULL;
	l.afGain[nLevel] = 0.0f;
}

// The loop forgotten: its second channels stopped, the carrier at full volume.
static void NGP_OccDropLoop(NGPOccLoop &l, bool bCarrierAlive)
{
	for (int k = 0; k < NGP_OCC_LEVELS; k++)
		NGP_OccStopVoice(l, k);
	NGPOccChan *pC = NGP_OccChan(l.nCarrier);
	if (pC)
	{
		if (bCarrierAlive && pC->nEngineVol >= 0)
			s_cSetVolume(l.nCarrier, pC->nEngineVol);
		pC->nHandle = -1;
	}
	l.bUsed = false;
}

static void NGP_OccDropAllLoops()
{
	for (int i = 0; i < NGP_OCC_LOOPS; i++)
	{
		NGPOccLoop &l = s_aLoops[i];
		if (l.bUsed)
			NGP_OccDropLoop(l, s_cGetSample(l.nCarrier) == l.pCarrierSample);
	}
}

// A second channel of the loop at nLevel, in step with the carrier, silent.
static bool NGP_OccStartVoice(NGPOccLoop &l, int nLevel)
{
	void *pSample = (nLevel == NGP_OCC_CLEAR) ? l.pOrig : NGP_OccTwin(l.pOrig, nLevel);
	if (!pSample)
		return false;
	NGP_OccTwinFollow(l.pOrig, pSample);
	int h = s_cPlay(NGP_CS_FREE, pSample, NULL, 1);
	if (h < 0)
		return false;
	float afPos[3], afVel[3];
	if (s_c3DGet(l.nCarrier, afPos, afVel))
		s_c3DSet(h, afPos, afVel);
	int nFreq = s_cGetFreq(l.nCarrier);
	if (nFreq > 0)
		s_cSetFreq(h, nFreq);
	s_cSetPriority(h, s_cGetPriority(l.nCarrier));
	s_cSetPos(h, s_cGetPos(l.nCarrier));
	s_cSetVolume(h, 0);
	l.aVoice[nLevel] = h;
	l.apVoiceSample[nLevel] = pSample;
	l.afGain[nLevel] = 0.0f;
	if (!s_cGetPaused(l.nCarrier))
		s_cSetPaused(h, 0);
	return true;
}

static void NGP_OccTickLoop(NGPOccLoop &l, float fDt)
{
	if (s_cGetSample(l.nCarrier) != l.pCarrierSample)
	{
		NGP_OccDropLoop(l, false);
		return;
	}
	int k;
	// the second channels go where the carrier goes, as fast, paused with it
	float afPos[3], afVel[3];
	bool bPos = s_c3DGet(l.nCarrier, afPos, afVel) != 0;
	int nFreq = s_cGetFreq(l.nCarrier);
	signed char bPaused = s_cGetPaused(l.nCarrier);
	for (k = 0; k < NGP_OCC_LEVELS; k++)
	{
		int h = l.aVoice[k];
		if (h < 0 || k == l.nCarrierLevel)
			continue;
		if (s_cGetSample(h) != l.apVoiceSample[k])
		{
			// lost to a channel of higher priority
			l.aVoice[k] = -1;
			l.apVoiceSample[k] = NULL;
			l.afGain[k] = 0.0f;
			continue;
		}
		if (bPos)
			s_c3DSet(h, afPos, afVel);
		if (nFreq > 0 && s_cGetFreq(h) != nFreq)
			s_cSetFreq(h, nFreq);
		if (s_cGetPaused(h) != bPaused)
			s_cSetPaused(h, bPaused);
	}
	if (s_fNow >= l.fNextCheck)
	{
		// where CrySound put it last (NGP_OccHook3DSet), not FMOD's copy
		Vec3 v(l.afWorld[0], l.afWorld[1], l.afWorld[2]);
		float fCost;
		l.nTarget = NGP_OccLoudEase(NGP_OccPrice(v, &fCost, NULL, NULL), l.fMin);	// [NGP] loud sounds carry
		l.fNextCheck = s_fNow + s_set.fLoopInterval;
		s_info.nLoopPriced++;
		s_info.nLoopLastLevel = l.nTarget;
	}
	if (l.aVoice[l.nTarget] < 0 && !NGP_OccStartVoice(l, l.nTarget))
	{
		// no channel or no twin for it: the loudest voice stays
		int nBest = l.nCarrierLevel;
		for (k = 0; k < NGP_OCC_LEVELS; k++)
		{
			if (l.aVoice[k] >= 0 && l.afGain[k] > l.afGain[nBest])
				nBest = k;
		}
		l.nTarget = nBest;
	}
	for (k = 0; k < NGP_OCC_LEVELS; k++)
	{
		if (l.aVoice[k] < 0)
			continue;
		float fWant = (k == l.nTarget) ? 1.0f : 0.0f;
		float fNew = NGP_OccStepGain(l.afGain[k], fWant, fDt, s_set.fFade);
		if (fNew != l.afGain[k])
		{
			l.afGain[k] = fNew;
			NGP_OccApplyVolume(l, k);
		}
		if (fNew <= 0.0f && k != l.nTarget)
			NGP_OccStopVoice(l, k);
	}
}

// ---- hooks ----------------------------------------------------------------

static signed char __stdcall NGP_OccHookSetVolume(int nChannel, int nVolume)
{
	if (nChannel >= 0 && s_bCSReady)
	{
		EnterCriticalSection(&s_cs);
		NGPOccChan *pC = NGP_OccChan(nChannel);
		if (pC)
		{
			pC->nEngineVol = nVolume;
			// a loop's second channels follow CrySound's volume of its carrier
			for (int i = 0; i < NGP_OCC_LOOPS; i++)
			{
				NGPOccLoop &l = s_aLoops[i];
				if (!l.bUsed || l.nCarrier != nChannel)
					continue;
				for (int k = 0; k < NGP_OCC_LEVELS; k++)
				{
					if (k != l.nCarrierLevel && l.aVoice[k] >= 0)
						s_cSetVolume(l.aVoice[k], NGP_OccScaleVolume(nVolume, l.afGain[k]));
				}
			}
			nVolume = NGP_OccScaleVolume(nVolume, pC->fGain);
		}
		LeaveCriticalSection(&s_cs);
	}
	return s_cSetVolume(nChannel, nVolume);
}

// An original goes (a level unloads): its loops and twins first.
static void __stdcall NGP_OccHookSampleFree(void *pSample)
{
	if (pSample && s_bCSReady)
	{
		EnterCriticalSection(&s_cs);
		int i;
		for (i = 0; i < NGP_OCC_LOOPS; i++)
		{
			NGPOccLoop &l = s_aLoops[i];
			if (l.bUsed && l.pOrig == pSample)
				NGP_OccDropLoop(l, s_cGetSample(l.nCarrier) == l.pCarrierSample);
		}
		for (i = 0; i < NGP_OCC_TWINS; i++)
		{
			if (s_aTwins[i].pOrig == pSample)
				NGP_OccFreeTwin(s_aTwins[i]);
		}
		if (s_pMinMaxSample == pSample)
			s_pMinMaxSample = NULL;
		LeaveCriticalSection(&s_cs);
	}
	NGP_RoomReverbSampleFree(pSample);	// [NGP] section 126: the reverb send's copy
	s_cFree(pSample);
}

static signed char __stdcall NGP_OccHookSetMinMax(void *pSample, float fMin, float fMax)
{
	s_pMinMaxSample = pSample;
	s_fMinMaxMin = fMin;
	s_fMinMaxMax = fMax;
	NGP_RoomReverbMinMax(pSample, fMin);	// [NGP] section 126: the send's distance law
	return s_cSetMinMax(pSample, fMin, fMax);
}

// CrySound moves a channel (CSound::SetPosition, FMOD's axes x, z up, y): a
// followed loop keeps the place for its pricing, its second channels move too.
static signed char __stdcall NGP_OccHook3DSet(int nChannel, float *pPos, float *pVel)
{
	if (nChannel >= 0 && pPos && s_bCSReady)
	{
		EnterCriticalSection(&s_cs);
		for (int i = 0; i < NGP_OCC_LOOPS; i++)
		{
			NGPOccLoop &l = s_aLoops[i];
			if (!l.bUsed || l.nCarrier != nChannel)
				continue;
			l.afWorld[0] = pPos[0];
			l.afWorld[1] = pPos[2];
			l.afWorld[2] = pPos[1];
			for (int k = 0; k < NGP_OCC_LEVELS; k++)
			{
				if (k != l.nCarrierLevel && l.aVoice[k] >= 0)
					s_c3DSet(l.aVoice[k], pPos, pVel);
			}
		}
		LeaveCriticalSection(&s_cs);
	}
	NGP_RoomReverbVoicePos(nChannel, pPos);	// [NGP] section 126: the send's distance
	return s_c3DSet(nChannel, pPos, pVel);
}

// ISound::Play of the retail CSound: its position for the CS_PlaySoundEx
// it starts. 2D and listener-relative sounds have none.
static void __fastcall NGP_OccHookSoundPlay(ISound *pThis, void *pEdx, float fRatio, bool bForce, bool bSetRatio)
{
	NGPOccPending saved = s_pend;
	s_pend.bValid = false;
	if (s_bInstalled && s_set.bOn && s_bActive && pThis && !pThis->IsRelative())
	{
		Vec3 v;
		if (pThis->GetPosition(v))
		{
			s_pend.bValid = true;
			s_pend.vPos = v;
		}
	}
	ISound *pPlayingWas = s_pPlayingSound;
	s_pPlayingSound = pThis;
	s_pfnSoundPlay(pThis, NULL, fRatio, bForce, bSetRatio);
	s_pPlayingSound = pPlayingWas;
	s_pend = saved;
}

ISound *NGP_SoundOcclusionPlaying()
{
	return s_pPlayingSound;
}

// ---- the module's interface -------------------------------------------------

void *NGP_SoundOcclusionPick(void *pSample, int *pLevel)
{
	*pLevel = NGP_OCC_CLEAR;
	s_bLastPickHadPos = false;
	s_fPendGain = 1.0f;
	if (!s_bInstalled || !s_set.bOn || !s_bActive || !s_pend.bValid || !pSample)
		return pSample;
	s_pend.bValid = false;
	s_bLastPickHadPos = true;
	s_vLastPickPos = s_pend.vPos;
	EnterCriticalSection(&s_cs);
	float fCost = 0.0f;
	int nLevel = NGP_OccPrice(s_pend.vPos, &fCost, NULL, NULL);
	nLevel = NGP_OccLoudEase(nLevel, s_pMinMaxSample == pSample ? s_fMinMaxMin : 0.0f);
	s_info.nPlayed++;
	s_info.nLastLevel = nLevel;
	s_info.fLastCost = fCost;
	void *pPlay = pSample;
	if (nLevel != NGP_OCC_CLEAR)
	{
		s_info.nMuffled++;
		void *pTwin = NGP_OccTwin(pSample, nLevel);
		if (pTwin)
		{
			NGP_OccTwinFollow(pSample, pTwin);
			pPlay = pTwin;
		}
		else
			s_fPendGain = s_set.aFilters[nLevel].fGain;   // quieter at least
	}
	LeaveCriticalSection(&s_cs);
	*pLevel = nLevel;
	return pPlay;
}

void NGP_SoundOcclusionStarted(int nHandle, void *pOrig, void *pPlayed, int nLevel)
{
	if (!s_bInstalled || nHandle < 0 || !s_bLastPickHadPos)
		return;
	s_bLastPickHadPos = false;
	EnterCriticalSection(&s_cs);
	s_info.nLastHandle = nHandle;
	NGPOccChan &c = s_aChans[nHandle & (NGP_OCC_CHANS - 1)];
	c.nHandle = nHandle;
	c.nLevel = nLevel;
	c.fGain = s_fPendGain;
	c.nEngineVol = -1;
	if (s_fPendGain < 1.0f)
	{
		// CSound sets the volume only when it differs from the one it set
		// last: the share goes on FMOD's start volume now, the hook keeps it
		int nVol = s_cGetVolume(nHandle);
		c.nEngineVol = nVol;
		s_cSetVolume(nHandle, NGP_OccScaleVolume(nVol, s_fPendGain));
	}
	s_fPendGain = 1.0f;
	unsigned int nMode = s_cGetMode(pOrig);
	if (nMode & (NGP_CS_LOOP_NORMAL | NGP_CS_LOOP_BIDI))
	{
		NGPOccLoop *pFree = NULL;
		for (int i = 0; i < NGP_OCC_LOOPS; i++)
		{
			NGPOccLoop &l = s_aLoops[i];
			if (l.bUsed && l.nCarrier == nHandle)
				NGP_OccDropLoop(l, false);
			if (!s_aLoops[i].bUsed && !pFree)
				pFree = &s_aLoops[i];
		}
		if (pFree)
		{
			NGPOccLoop &l = *pFree;
			l.bUsed = true;
			l.nCarrier = nHandle;
			l.pOrig = pOrig;
			l.pCarrierSample = pPlayed;
			l.nCarrierLevel = nLevel;
			for (int k = 0; k < NGP_OCC_LEVELS; k++)
			{
				l.aVoice[k] = -1;
				l.apVoiceSample[k] = NULL;
				l.afGain[k] = 0.0f;
			}
			l.aVoice[nLevel] = nHandle;
			l.apVoiceSample[nLevel] = pPlayed;
			l.afGain[nLevel] = 1.0f;
			l.nTarget = nLevel;
			l.fNextCheck = s_fNow + s_set.fLoopInterval;
			l.fMin = (s_pMinMaxSample == pOrig) ? s_fMinMaxMin : 0.0f;
			l.afWorld[0] = s_vLastPickPos.x;
			l.afWorld[1] = s_vLastPickPos.y;
			l.afWorld[2] = s_vLastPickPos.z;
		}
	}
	LeaveCriticalSection(&s_cs);
}

void NGP_SoundOcclusionTick(float fDt, bool bActive)
{
	if (!s_bInstalled)
		return;
	if (fDt < 0.0f)
		fDt = 0.0f;
	s_fNow += fDt;
	EnterCriticalSection(&s_cs);
	s_bActive = bActive;
	if (!bActive || !s_set.bOn)
	{
		NGP_OccDropAllLoops();
		LeaveCriticalSection(&s_cs);
		return;
	}
	int nLoops = 0, nShadows = 0;
	for (int i = 0; i < NGP_OCC_LOOPS; i++)
	{
		NGPOccLoop &l = s_aLoops[i];
		if (!l.bUsed)
			continue;
		NGP_OccTickLoop(l, fDt);
		if (!l.bUsed)
			continue;
		nLoops++;
		for (int k = 0; k < NGP_OCC_LEVELS; k++)
		{
			if (l.aVoice[k] >= 0 && k != l.nCarrierLevel)
				nShadows++;
		}
	}
	s_info.nLoops = nLoops;
	s_info.nShadows = nShadows;
	LeaveCriticalSection(&s_cs);
}

void NGP_SoundOcclusionReset()
{
	if (!s_bInstalled)
		return;
	EnterCriticalSection(&s_cs);
	NGP_OccDropAllLoops();
	for (int i = 0; i < NGP_OCC_CHANS; i++)
		s_aChans[i].nHandle = -1;
	// another level, other vis areas: the layout is checked again
	s_nLayout = 0;
	s_pVisVtbl = NULL;
	LeaveCriticalSection(&s_cs);
}

static bool NGP_OccFiltersDiffer(const SNGPOccSettings &a, const SNGPOccSettings &b)
{
	for (int k = 0; k < NGP_OCC_LEVELS; k++)
	{
		if (a.aFilters[k].fCutoff != b.aFilters[k].fCutoff || a.aFilters[k].fGain != b.aFilters[k].fGain ||
			a.aFilters[k].nStages != b.aFilters[k].nStages)
			return true;
	}
	return false;
}

void NGP_SoundOcclusionSet(const SNGPOccSettings &s)
{
	if (!s_bCSReady)
	{
		s_set = s;
		return;
	}
	EnterCriticalSection(&s_cs);
	bool bFlush = NGP_OccFiltersDiffer(s, s_set);
	if (bFlush || !s.bOn)
		NGP_OccDropAllLoops();
	s_set = s;
	if (bFlush)
		NGP_OccFreeAllTwins();      // made with the old filter
	LeaveCriticalSection(&s_cs);
}

void NGP_SoundOcclusionGet(SNGPOccSettings &s)
{
	s = s_set;
}

int NGP_SoundOcclusionQuery(const float *pPos, float *pCost, char *pszListener, char *pszSource)
{
	pszListener[0] = pszSource[0] = 0;
	*pCost = 0.0f;
	if (!s_bInstalled)
		return -1;
	EnterCriticalSection(&s_cs);
	IVisArea *pL = NULL, *pS = NULL;
	int nLevel = NGP_OccPrice(Vec3(pPos[0], pPos[1], pPos[2]), pCost, &pL, &pS);
	if (s_nLayout == 2)
	{
		if (pL && NGP_OccAreaOk(pL))
			_snprintf(pszListener, 31, "%s", NGP_OccName(pL));
		if (pS && NGP_OccAreaOk(pS))
			_snprintf(pszSource, 31, "%s", NGP_OccName(pS));
	}
	else
	{
		if (pL)
			strcpy(pszListener, "?");
		if (pS)
			strcpy(pszSource, "?");
	}
	pszListener[31] = pszSource[31] = 0;
	LeaveCriticalSection(&s_cs);
	return nLevel;
}

void NGP_SoundOcclusionInfo(SNGPOccInfo &info)
{
	info = s_info;
	info.bInstalled = s_bInstalled;
	info.nLayout = s_nLayout;
	int nTwins = 0;
	for (int i = 0; i < NGP_OCC_TWINS; i++)
	{
		if (s_aTwins[i].pOrig)
			nTwins++;
	}
	info.nTwins = nTwins;
	info.nTwinBytes = s_nTwinBytes;
}

int NGP_SoundOcclusionChannelLevel(int nHandle)
{
	if (!s_bInstalled || nHandle < 0)
		return -1;
	int nLevel = -1;
	EnterCriticalSection(&s_cs);
	for (int i = 0; i < NGP_OCC_LOOPS; i++)
	{
		const NGPOccLoop &l = s_aLoops[i];
		if (l.bUsed && l.nCarrier == nHandle)
			nLevel = l.nTarget;
	}
	if (nLevel < 0)
	{
		NGPOccChan *pC = NGP_OccChan(nHandle);
		if (pC)
			nLevel = pC->nLevel;
	}
	LeaveCriticalSection(&s_cs);
	return nLevel;
}

// ---- install --------------------------------------------------------------

static bool NGP_OccInModule(void *p, HMODULE hMod)
{
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)pBase;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + pDos->e_lfanew);
	unsigned char *pp = (unsigned char *)p;
	return pp >= pBase && pp < pBase + pNt->OptionalHeader.SizeOfImage;
}

static void NGP_OccDefaults()
{
	// Config.lua's sound_occlusion sets every value at boot; these only keep
	// the module harmless before it does.
	memset(&s_set, 0, sizeof(s_set));
	s_set.bOn = false;
	s_set.costs.fOpen = 1.0f;
	s_set.costs.fWindow = 2.0f;
	s_set.costs.fClosed = 3.0f;
	s_set.costs.fClearMax = 1.0f;
	s_set.costs.fLightMax = 2.0f;
	s_set.fWindowSill = 0.5f;
	s_set.fProbeLift = 0.3f;
	for (int k = 0; k < NGP_OCC_LEVELS; k++)
	{
		s_set.aFilters[k].fCutoff = 100000.0f;
		s_set.aFilters[k].fGain = 1.0f;
		s_set.aFilters[k].nStages = 1;
	}
	s_set.fFade = 0.3f;
	s_set.fLoopInterval = 0.2f;
	s_set.nBudgetBytes = 16 * 1024 * 1024;
	s_set.fEvictAge = 30.0f;
	s_set.fLoudMin = 5.0f;
}

bool NGP_SoundOcclusionInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog)
{
	char szLine[256];
	if (s_bInstalled)
		return true;
	s_pSystem = pSystem;
	memset(&s_info, 0, sizeof(s_info));
	s_info.nLastHandle = -1;
	if (!s_bCSReady)
		NGP_OccDefaults();
	HMODULE hSnd = GetModuleHandleA("CrySoundSystem.dll");
	HMODULE hCS = GetModuleHandleA("crysound.dll");
	ISoundSystem *pSS = pSystem ? pSystem->GetISoundSystem() : NULL;
	const char *pszWhy = NULL;
	if (!NGP_SoundSpeedInstalled())
		pszWhy = "the sound speed hooks are not in";
	else if (!hSnd || !hCS || !pSS)
		pszWhy = "no sound system";
	unsigned i;
	for (i = 0; !pszWhy && i < NGP_OCC_PROCS; i++)
	{
		*s_aProcs[i].ppFn = (void *)GetProcAddress(hCS, s_aProcs[i].pszName);
		if (!*s_aProcs[i].ppFn)
			pszWhy = s_aProcs[i].pszName;
	}
	for (i = 0; !pszWhy && i < NGP_OCC_IMPORTS; i++)
	{
		s_aImports[i].pReal = (void *)GetProcAddress(hCS, s_aImports[i].pszName);
		s_aImports[i].pSlot = s_aImports[i].pReal ? NGP_SoundFindImport(hSnd, s_aImports[i].pReal) : NULL;
		if (!s_aImports[i].pSlot)
			pszWhy = "an import of CrySoundSystem.dll not found";
	}
	// the CSound vtable, from a sound of the game's own
	void **pVtbl = NULL;
	if (!pszWhy)
	{
		ISound *pProbe = pSS->LoadSound("Sounds/weapons/bullets/whiz1.wav", FLAG_SOUND_3D);
		if (pProbe)
		{
			pVtbl = *(void ***)pProbe;
			pProbe->AddRef();
			pProbe->Release();
		}
		if (!pVtbl || !NGP_OccInModule(pVtbl, hSnd) || !NGP_OccInModule(pVtbl[NGP_OCC_PLAY_SLOT], hSnd))
			pszWhy = "the CSound vtable not found";
	}
	if (pszWhy)
	{
		if (pfnLog)
		{
			_snprintf(szLine, sizeof(szLine), "[NGP] SOUNDOCC off: %s", pszWhy);
			szLine[sizeof(szLine) - 1] = 0;
			pfnLog(szLine);
		}
		return false;
	}
	if (!s_bCSReady)
	{
		InitializeCriticalSection(&s_cs);
		s_bCSReady = true;
	}
	for (i = 0; i < NGP_OCC_CHANS; i++)
		s_aChans[i].nHandle = -1;
	memset(s_aTwins, 0, sizeof(s_aTwins));
	memset(s_aLoops, 0, sizeof(s_aLoops));
	s_nTwinBytes = 0;
	int nWritten = 0;
	for (i = 0; i < NGP_OCC_IMPORTS; i++)
	{
		if (NGP_SoundWriteSlot(s_aImports[i].pSlot, s_aImports[i].pHook))
			nWritten++;
	}
	s_pPlaySlot = &pVtbl[NGP_OCC_PLAY_SLOT];
	s_pfnSoundPlay = (NGPFnSoundPlay)*s_pPlaySlot;
	bool bVtbl = NGP_SoundWriteSlot(s_pPlaySlot, (void *)NGP_OccHookSoundPlay);
	s_bInstalled = (nWritten == (int)NGP_OCC_IMPORTS) && bVtbl;
	if (!s_bInstalled)
	{
		for (i = 0; i < NGP_OCC_IMPORTS; i++)
			NGP_SoundWriteSlot(s_aImports[i].pSlot, s_aImports[i].pReal);
		if (bVtbl)
			NGP_SoundWriteSlot(s_pPlaySlot, (void *)s_pfnSoundPlay);
		s_pPlaySlot = NULL;
	}
	if (pfnLog)
	{
		_snprintf(szLine, sizeof(szLine), "[NGP] SOUNDOCC %s: %d of %d imports hooked, ISound::Play slot %d %s",
			s_bInstalled ? "on" : "FAILED", nWritten, (int)NGP_OCC_IMPORTS, NGP_OCC_PLAY_SLOT, bVtbl ? "hooked" : "not hooked");
		szLine[sizeof(szLine) - 1] = 0;
		pfnLog(szLine);
	}
	return s_bInstalled;
}

void NGP_SoundOcclusionShutdown()
{
	if (!s_bInstalled)
		return;
	EnterCriticalSection(&s_cs);
	NGP_OccDropAllLoops();
	NGP_OccFreeAllTwins();
	HMODULE hSnd = GetModuleHandleA("CrySoundSystem.dll");
	if (hSnd)
	{
		for (unsigned i = 0; i < NGP_OCC_IMPORTS; i++)
			NGP_SoundWriteSlot(s_aImports[i].pSlot, s_aImports[i].pReal);
		if (s_pPlaySlot)
			NGP_SoundWriteSlot(s_pPlaySlot, (void *)s_pfnSoundPlay);
	}
	s_pPlaySlot = NULL;
	s_bInstalled = false;
	LeaveCriticalSection(&s_cs);
}
