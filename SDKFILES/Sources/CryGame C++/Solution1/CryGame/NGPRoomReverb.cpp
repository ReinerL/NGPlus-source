//////////////////////////////////////////////////////////////////////
// [NGP] Room reverb -- see NGPRoomReverb.h, CRYGAME_DLL_SPEC.md section 126
// and ROOM_REVERB_SPEC.md.
//
// Threads: the main thread starts voices, fills the PCM cache, frees samples
// and casts the rays; crysound's mixer thread runs the DSP callback, which
// renders the voices and the reverb. s_csRev guards the voices and the
// cache. The main thread never calls crysound while it holds s_csRev (the
// callback holds s_csRev while it calls crysound, which may hold crysound's
// own lock around the callback).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <new>
#include <ISound.h>
#include <IPhysics.h>
#include <I3DEngine.h>	// [NGP] under water: the water level at the camera
#include "NGPRoomReverb.h"
#include "NGPSoundSpeed.h"

// ---- crysound.dll (FMOD 3.61, CS_ prefix) ---------------------------------
// The DSP callback is _cdecl (crysound.h F_CALLBACKAPI), the API __stdcall.

#define NGP_REV_CS_LOOP_NORMAL 0x00000002
#define NGP_REV_CS_LOOP_BIDI   0x00000004
#define NGP_REV_CS_8BITS       0x00000008
#define NGP_REV_CS_STEREO      0x00000040
#define NGP_REV_CS_UNSIGNED    0x00000080
#define NGP_REV_CS_SIGNED      0x00000100
#define NGP_REV_CS_2D          0x00002000
#define NGP_REV_CS_PACKED      (0x00000200 | 0x00000400 | 0x00000800 | 0x00400000 | 0x00800000 | 0x02000000)
// The unit runs after the SFX unit (100) and before the music unit (200).
#define NGP_REV_PRIORITY       150
// The mixer whose units get stereo 16-bit frames (probe 2): CS_MIXER_QUALITY_MMXP6.
#define NGP_REV_MIXER_MMXP6    7

typedef void *(__cdecl *NGPFnDspCallback)(void *pOrig, void *pNew, int nLength, int nParam);
typedef void *(__stdcall *NGPFnDspCreate)(NGPFnDspCallback pfn, int nPriority, int nParam);
typedef void (__stdcall *NGPFnDspFree)(void *pUnit);
typedef void (__stdcall *NGPFnDspSetActive)(void *pUnit, signed char bActive);
typedef int (__stdcall *NGPFnGetInt)();
typedef unsigned int (__stdcall *NGPFnSampleGetMode)(void *s);
typedef unsigned int (__stdcall *NGPFnSampleGetLength)(void *s);
typedef signed char (__stdcall *NGPFnSampleLock)(void *s, int off, int len, void **p1, void **p2, unsigned int *l1, unsigned int *l2);
typedef signed char (__stdcall *NGPFnSampleUnlock)(void *s, void *p1, void *p2, unsigned int l1, unsigned int l2);
typedef signed char (__stdcall *NGPFnSampleGetLoopPoints)(void *s, int *a, int *b);
typedef void *(__stdcall *NGPFnChanSample)(int ch);
typedef signed char (__stdcall *NGPFnChanBool)(int ch);
typedef int (__stdcall *NGPFnChanGetInt)(int ch);
typedef unsigned int (__stdcall *NGPFnChanGetPos)(int ch);

static NGPFnDspCreate s_cDspCreate;
static NGPFnDspFree s_cDspFree;
static NGPFnDspSetActive s_cDspSetActive;
static NGPFnGetInt s_cGetMixer;
static NGPFnGetInt s_cGetOutputRate;
static NGPFnSampleGetMode s_cGetMode;
static NGPFnSampleGetLength s_cGetLength;
static NGPFnSampleLock s_cLock;
static NGPFnSampleUnlock s_cUnlock;
static NGPFnSampleGetLoopPoints s_cGetLoop;
static NGPFnChanSample s_cGetSample;
static NGPFnChanBool s_cGetPaused;
static NGPFnChanGetInt s_cGetVolume;
static NGPFnChanGetInt s_cGetFreq;
static NGPFnChanGetPos s_cGetPos;

struct NGPRevProc
{
	const char *pszName;
	void **ppFn;
};

static NGPRevProc s_aRevProcs[] =
{
	{ "_CS_DSP_Create@12",               (void **)&s_cDspCreate },
	{ "_CS_DSP_Free@4",                  (void **)&s_cDspFree },
	{ "_CS_DSP_SetActive@8",             (void **)&s_cDspSetActive },
	{ "_CS_GetMixer@0",                  (void **)&s_cGetMixer },
	{ "_CS_GetOutputRate@0",             (void **)&s_cGetOutputRate },
	{ "_CS_Sample_GetMode@4",            (void **)&s_cGetMode },
	{ "_CS_Sample_GetLength@4",          (void **)&s_cGetLength },
	{ "_CS_Sample_Lock@28",              (void **)&s_cLock },
	{ "_CS_Sample_Unlock@20",            (void **)&s_cUnlock },
	{ "_CS_Sample_GetLoopPoints@12",     (void **)&s_cGetLoop },
	{ "_CS_GetCurrentSample@4",          (void **)&s_cGetSample },
	{ "_CS_GetPaused@4",                 (void **)&s_cGetPaused },
	{ "_CS_GetVolume@4",                 (void **)&s_cGetVolume },
	{ "_CS_GetFrequency@4",              (void **)&s_cGetFreq },
	{ "_CS_GetCurrentPosition@4",        (void **)&s_cGetPos },
};
#define NGP_REV_PROCS (sizeof(s_aRevProcs) / sizeof(s_aRevProcs[0]))

// The head of crysound.h's CS_REVERB_PROPERTIES (only these fields are read).
struct NGPRevEaxHead
{
	unsigned int nEnvironment;
	float fEnvSize;
	float fEnvDiffusion;
	int nRoom;
	int nRoomHF;
	int nRoomLF;
	float fDecayTime;
	float fDecayHFRatio;
};
typedef signed char (__stdcall *NGPFnReverbSet)(void *pProps);
static NGPFnReverbSet s_pfnReverbSet = NULL;
static void **s_pReverbSlot = NULL;
static HMODULE s_hSoundSystem = NULL;

// ---- state ------------------------------------------------------------------

static ISystem *s_pSystem = NULL;
static bool s_bInstalled = false;
static void *s_pUnit = NULL;
static int s_nRate = 44100;
static CRITICAL_SECTION s_csRev;
static bool s_bCSReady = false;
static volatile LONG s_nInCallback = 0;
static SNGPRevSettings s_set;
static float s_fNow = 0.0f;
static LARGE_INTEGER s_qpcFreq;

// The PCM cache: a mono 16-bit copy of each sample a voice was sent from.
#define NGP_REV_CACHE 1024
struct NGPRevPcm
{
	void *pSample;      // NULL: free
	short *pPcm;
	int nFrames;
	int nLoopA, nLoopB; // loop points (frames)
	bool bLoop;
	bool b3D;
	float fMin;         // 3D min distance, m
	float fLastUse;
	int nBytes;
};
static NGPRevPcm s_aPcm[NGP_REV_CACHE];
static int s_nCacheBytes = 0;

// A voice followed: a channel playing a cached sample.
#define NGP_REV_VOICES 128
struct NGPRevVoice
{
	int nHandle;        // -1: free
	void *pSample;
	int nPcm;           // its cache entry
	float f2DGain;      // the send share of a 2D voice
	int nLastPos;       // play position at the end of its last block (-1: none yet)
	// Where a 3D voice is (FMOD's axes x, z up, y), from CrySound's
	// CS_3D_SetAttributes (NGP_RoomReverbVoicePos): CS_3D_GetAttributes
	// fails inside the DSP callback.
	float afPos[3];
	bool bHasPos;
};
// The listener (the camera) in FMOD's axes, from the main thread's tick.
static volatile float s_afListener[3] = { 0.0f, 0.0f, 0.0f };
static NGPRevVoice s_aVoices[NGP_REV_VOICES];

// The last CS_Sample_SetMinMaxDistance (CSound::Play sets it right before
// CS_PlaySoundEx).
static void *s_pMinSample = NULL;
static float s_fMinDist = 1.0f;

// The EAX preset CrySound set last.
static volatile int s_nPresetEnv = -1;
static volatile float s_fPresetDecay = 1.49f;
static volatile float s_fPresetHF = 0.83f;

// What the main thread wants the reverb at (read in the callback; a torn
// read is one block's odd number).
static volatile float s_fTgtLevel = 0.0f;
static volatile float s_fTgtDecay = 1.0f;
static volatile float s_fTgtPre = 0.01f;
static volatile float s_fTgtDamp = 0.4f;
static volatile LONG s_bClearTail = 0;

// The rays.
#define NGP_REV_RAYS 33
#define NGP_REV_ROOF_FIRST 24   // [NGP] rays 24..32 (65 degrees up and straight up) look for a roof
static Vec3 s_aRayDir[NGP_REV_RAYS];
static float s_afRayDist[NGP_REV_RAYS];
static bool s_abRayHit[NGP_REV_RAYS];
static int s_nRayNext = 0;
static int s_nRaysDone = 0;
static int s_nRaysCast = 0;     // [NGP] rays cast since start (Game:NGPRoomReverbInfo().rays)
static float s_fEnclosed = 0.0f;
static float s_fRoof = 0.0f;       // share of the high rays (the roof) that hit, smoothed
static float s_fSize = 0.0f;
static bool s_bPresetUsed = false;

// Info for the autotests (written in the callback, read on the main thread).
static volatile int s_nStarted = 0, s_nSent = 0, s_nSkipped2D = 0, s_nSkippedPacked = 0;
static volatile int s_nBlocks = 0;
static volatile float s_fSendPeak = 0.0f, s_fWetPeak = 0.0f, s_fCallbackMaxUs = 0.0f;
static float s_fSendPeakRun = 0.0f, s_fWetPeakRun = 0.0f, s_fCallbackMaxRun = 0.0f;
static int s_nPeakFrames = 0;
// Voice blocks by what the callback did with them, and the last voice's
// numbers (autotests, Game:NGPRoomReverbInfo).
enum { NGP_REV_VB_RENDERED, NGP_REV_VB_PAUSED, NGP_REV_VB_SILENT, NGP_REV_VB_NO3D, NGP_REV_VB_QUIET, NGP_REV_VB_KINDS };
static volatile int s_anVoiceBlocks[NGP_REV_VB_KINDS];
static volatile int s_nDbgVol = -1, s_nDbgFreq = -1, s_nDbgPos = -1;
static volatile int s_nDbgLoopA = -1, s_nDbgLoopB = -1, s_nDbgFrames = -1;
static volatile float s_fDbgDist = -1.0f, s_fDbgGain = -1.0f;

// ---- the reverb (Freeverb's structure: 8 combs and 4 all-passes per side) ----

#define NGP_REV_COMBS 8
#define NGP_REV_ALLPASSES 4
#define NGP_REV_STEREO_SPREAD 23
#define NGP_REV_PRE_MAX 8192            // frames of pre-delay at most
#define NGP_REV_BLOCK_MAX 8192          // frames of one mixer block at most
static const int s_anCombTune[NGP_REV_COMBS] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
static const int s_anAllpassTune[NGP_REV_ALLPASSES] = { 556, 441, 341, 225 };
#define NGP_REV_FIXED_GAIN 0.015f       // Freeverb's input scale
#define NGP_REV_SCALE_WET 3.0f          // and its output scale

struct NGPRevComb
{
	float *pBuf;
	int nSize, nPos;
	float fStore;
	float fFeedback;
};
struct NGPRevAllpass
{
	float *pBuf;
	int nSize, nPos;
};
struct NGPRevSide
{
	NGPRevComb aComb[NGP_REV_COMBS];
	NGPRevAllpass aAll[NGP_REV_ALLPASSES];
};
static NGPRevSide s_aSide[2];
static float *s_pfPre = NULL;           // the pre-delay ring (mono)
static int s_nPrePos = 0;
static float *s_pfSend = NULL;          // one block's send (mono, int16 units)
static float s_fLevel = 0.0f;           // the reverb's level now (follows s_fTgtLevel)
static float s_fDecayNow = -1.0f;       // the decay the combs are set for
static float s_fDecayFollow = 1.0f;     // the decay following the target
static float s_fDampNow = 0.4f;
static float s_fPreNow = 0.01f;
static float s_fDenorm = 1e-15f;

// ---- under water: the whole mix low-passed and quieter ----------------------
static volatile LONG s_bUwTarget = 0;   // the camera is under water (the tick)
static float s_fUwMix = 0.0f;           // 0 dry .. 1 fully muffled (the callback)
static float s_afUwLp[2][2];            // the two one-pole stages per side

static void NGP_RevSetDecay(float fDecay)
{
	for (int s = 0; s < 2; s++)
	{
		for (int i = 0; i < NGP_REV_COMBS; i++)
		{
			NGPRevComb &c = s_aSide[s].aComb[i];
			// the comb's loop loses 60 dB in fDecay seconds
			c.fFeedback = powf(10.0f, -3.0f * (float)c.nSize / (fDecay * (float)s_nRate));
		}
	}
	s_fDecayNow = fDecay;
}

static void NGP_RevClear()
{
	for (int s = 0; s < 2; s++)
	{
		for (int i = 0; i < NGP_REV_COMBS; i++)
		{
			NGPRevComb &c = s_aSide[s].aComb[i];
			memset(c.pBuf, 0, c.nSize * sizeof(float));
			c.fStore = 0.0f;
			c.nPos = 0;
		}
		for (int i = 0; i < NGP_REV_ALLPASSES; i++)
		{
			NGPRevAllpass &a = s_aSide[s].aAll[i];
			memset(a.pBuf, 0, a.nSize * sizeof(float));
			a.nPos = 0;
		}
	}
	memset(s_pfPre, 0, NGP_REV_PRE_MAX * sizeof(float));
	s_nPrePos = 0;
	s_fLevel = 0.0f;
}

static void NGP_RevFreeBuffers()
{
	for (int s = 0; s < 2; s++)
	{
		for (int i = 0; i < NGP_REV_COMBS; i++)
		{
			delete[] s_aSide[s].aComb[i].pBuf;
			s_aSide[s].aComb[i].pBuf = NULL;
		}
		for (int i = 0; i < NGP_REV_ALLPASSES; i++)
		{
			delete[] s_aSide[s].aAll[i].pBuf;
			s_aSide[s].aAll[i].pBuf = NULL;
		}
	}
	delete[] s_pfPre;
	s_pfPre = NULL;
	delete[] s_pfSend;
	s_pfSend = NULL;
}

static bool NGP_RevAllocBuffers()
{
	float fScale = (float)s_nRate / 44100.0f;
	for (int s = 0; s < 2; s++)
	{
		for (int i = 0; i < NGP_REV_COMBS; i++)
		{
			NGPRevComb &c = s_aSide[s].aComb[i];
			c.nSize = (int)((float)(s_anCombTune[i] + s * NGP_REV_STEREO_SPREAD) * fScale);
			c.pBuf = new (std::nothrow) float[c.nSize];
			if (!c.pBuf)
				return false;
		}
		for (int i = 0; i < NGP_REV_ALLPASSES; i++)
		{
			NGPRevAllpass &a = s_aSide[s].aAll[i];
			a.nSize = (int)((float)(s_anAllpassTune[i] + s * NGP_REV_STEREO_SPREAD) * fScale);
			a.pBuf = new (std::nothrow) float[a.nSize];
			if (!a.pBuf)
				return false;
		}
	}
	s_pfPre = new (std::nothrow) float[NGP_REV_PRE_MAX];
	s_pfSend = new (std::nothrow) float[NGP_REV_BLOCK_MAX];
	if (!s_pfPre || !s_pfSend)
		return false;
	NGP_RevClear();
	NGP_RevSetDecay(1.0f);
	return true;
}

// One sample of one side: the combs in parallel, the all-passes in series.
static float NGP_RevSideTick(NGPRevSide &side, float fIn, float fDamp)
{
	float fOut = 0.0f;
	for (int i = 0; i < NGP_REV_COMBS; i++)
	{
		NGPRevComb &c = side.aComb[i];
		float fY = c.pBuf[c.nPos];
		c.fStore = fY * (1.0f - fDamp) + c.fStore * fDamp;
		c.pBuf[c.nPos] = fIn + c.fStore * c.fFeedback;
		if (++c.nPos >= c.nSize)
			c.nPos = 0;
		fOut += fY;
	}
	for (int i = 0; i < NGP_REV_ALLPASSES; i++)
	{
		NGPRevAllpass &a = side.aAll[i];
		float fB = a.pBuf[a.nPos];
		a.pBuf[a.nPos] = fOut + fB * 0.5f;
		if (++a.nPos >= a.nSize)
			a.nPos = 0;
		fOut = fB - fOut;
	}
	return fOut;
}

// ---- the send ----------------------------------------------------------------

static int NGP_RevCacheFind(void *pSample)
{
	for (int i = 0; i < NGP_REV_CACHE; i++)
	{
		if (s_aPcm[i].pSample == pSample)
			return i;
	}
	return -1;
}

static void NGP_RevFreePcm(NGPRevPcm &p)
{
	delete[] p.pPcm;
	s_nCacheBytes -= p.nBytes;
	memset(&p, 0, sizeof(p));
}

// Room for nBytes in the budget and a free entry; under s_csRev (the DSP
// callback waits meanwhile: one pass over the voices, one over the cache per
// copy freed). -1: none.
static int NGP_RevMakeRoom(int nBytes)
{
	static bool s_abInVoice[NGP_REV_CACHE];
	memset(s_abInVoice, 0, sizeof(s_abInVoice));
	for (int v = 0; v < NGP_REV_VOICES; v++)
	{
		if (s_aVoices[v].nHandle >= 0)
			s_abInVoice[s_aVoices[v].nPcm] = true;
	}
	for (;;)
	{
		int nFree = -1, nOldest = -1;
		for (int i = 0; i < NGP_REV_CACHE; i++)
		{
			NGPRevPcm &p = s_aPcm[i];
			if (!p.pSample)
			{
				if (nFree < 0)
					nFree = i;
				continue;
			}
			if (s_abInVoice[i])
				continue;
			if (nOldest < 0 || p.fLastUse < s_aPcm[nOldest].fLastUse)
				nOldest = i;
		}
		if (nFree >= 0 && s_nCacheBytes + nBytes <= s_set.nBudgetBytes)
			return nFree;
		if (nOldest < 0)
			return -1;
		NGP_RevFreePcm(s_aPcm[nOldest]);
	}
}

static int NGP_RevPcm8To16(unsigned char b, bool bUnsigned)
{
	int v = bUnsigned ? (int)b - 128 : (int)(signed char)b;
	return v * 256;
}

// pSample's PCM as mono 16-bit (crysound calls: never under s_csRev).
// NULL when it cannot be read.
static short *NGP_RevReadPcm(void *pSample, unsigned int nMode, int nFrames)
{
	bool b8 = (nMode & NGP_REV_CS_8BITS) != 0;
	// 8-bit PCM is unsigned in FMOD 3 unless the mode says signed
	bool bUnsigned = (nMode & NGP_REV_CS_UNSIGNED) != 0 || (nMode & NGP_REV_CS_SIGNED) == 0;
	int nCh = (nMode & NGP_REV_CS_STEREO) ? 2 : 1;
	int nSrcBytes = nFrames * nCh * (b8 ? 1 : 2);
	short *pOut = new (std::nothrow) short[nFrames];
	if (!pOut)
		return NULL;
	void *p1 = NULL, *p2 = NULL;
	unsigned int l1 = 0, l2 = 0;
	if (!s_cLock(pSample, 0, nSrcBytes, &p1, &p2, &l1, &l2) || !p1)
	{
		delete[] pOut;
		return NULL;
	}
	// both parts as one stream of values, the channels folded into frames
	unsigned char *apPart[2] = { (unsigned char *)p1, (unsigned char *)p2 };
	unsigned int anLen[2] = { l1, p2 ? l2 : 0 };
	int nValue = 0, nFrame = 0, nAcc = 0;
	for (int nPart = 0; nPart < 2 && nFrame < nFrames; nPart++)
	{
		if (!apPart[nPart])
			continue;
		unsigned int nCount = b8 ? anLen[nPart] : anLen[nPart] / 2;
		for (unsigned int i = 0; i < nCount && nFrame < nFrames; i++)
		{
			int v = b8 ? NGP_RevPcm8To16(apPart[nPart][i], bUnsigned) : (int)((short *)apPart[nPart])[i];
			nAcc += v;
			if (++nValue == nCh)
			{
				pOut[nFrame++] = (short)(nAcc / nCh);
				nValue = 0;
				nAcc = 0;
			}
		}
	}
	s_cUnlock(pSample, p1, p2, l1, l2);
	if (nFrame < nFrames)
		memset(pOut + nFrame, 0, (nFrames - nFrame) * sizeof(short));
	return pOut;
}

// Whether a 2D sound named pszName goes into the send (the prefix list).
static bool NGP_Rev2DSent(const char *pszName)
{
	if (!pszName || !pszName[0])
		return false;
	char szName[160];
	int n = 0;
	for (; pszName[n] && n < (int)sizeof(szName) - 1; n++)
	{
		char c = pszName[n];
		if (c == '\\')
			c = '/';
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		szName[n] = c;
	}
	szName[n] = 0;
	const char *p = s_set.szPrefixes2D;
	while (*p)
	{
		const char *pEnd = strchr(p, ';');
		int nLen = pEnd ? (int)(pEnd - p) : (int)strlen(p);
		if (nLen > 0 && strncmp(szName, p, nLen) == 0)
			return true;
		if (!pEnd)
			break;
		p = pEnd + 1;
	}
	return false;
}

// Renders one voice into the send: the block ends at play position nPos;
// nLastPos is where the voice's previous block ended (-1: its first block).
// Counted back from nPos, a frame before the sample's start is before the
// voice started (skipped); in a block where a loop wrapped (nPos fell
// below nLastPos), a frame before the loop start is the loop's end. A
// ping-pong loop is rendered as a forward one.
static void NGP_RevRenderVoice(const NGPRevPcm &p, float *pfSend, int nLength, unsigned int nPos, int nLastPos,
	int nFreq, float fGain)
{
	double dStep = (double)nFreq / (double)s_nRate;
	double dStart = (double)nPos - (double)nLength * dStep;
	int nLoopLen = p.nLoopB - p.nLoopA;
	bool bLoop = p.bLoop && nLoopLen > 0;
	bool bWrapped = bLoop && nLastPos >= 0 && (int)nPos < nLastPos;
	for (int t = 0; t < nLength; t++)
	{
		double d = dStart + (double)t * dStep;
		int i = (int)d;
		if ((double)i > d)
			i--;    // floor
		if (bWrapped && i < p.nLoopA)
			i += nLoopLen;
		if (i < 0)
			continue;   // the voice started inside this block
		if (bLoop && i >= p.nLoopB)
			i = p.nLoopA + (i - p.nLoopA) % nLoopLen;
		if (i >= p.nFrames)
			continue;   // a one-shot's end
		pfSend[t] += (float)p.pPcm[i] * fGain;
	}
}

static void *__cdecl NGP_RevCallback(void *pOrig, void *pNew, int nLength, int nParam)
{
	InterlockedIncrement(&s_nInCallback);
	if (!s_bInstalled || !pNew || nLength <= 0 || nLength > NGP_REV_BLOCK_MAX)
	{
		InterlockedDecrement(&s_nInCallback);
		return pNew;
	}
	LARGE_INTEGER qStart;
	QueryPerformanceCounter(&qStart);
	if (InterlockedExchange(&s_bClearTail, 0))
		NGP_RevClear();
	float *pfSend = s_pfSend;
	memset(pfSend, 0, nLength * sizeof(float));

	// the voices into the send
	float afListener[3] = { s_afListener[0], s_afListener[1], s_afListener[2] };
	float fRolloff = s_set.fSendRolloff;
	EnterCriticalSection(&s_csRev);
	for (int v = 0; v < NGP_REV_VOICES; v++)
	{
		NGPRevVoice &voice = s_aVoices[v];
		if (voice.nHandle < 0)
			continue;
		if (s_cGetSample(voice.nHandle) != voice.pSample)
		{
			voice.nHandle = -1;     // ended, or the channel plays something else
			continue;
		}
		const NGPRevPcm &p = s_aPcm[voice.nPcm];
		if (s_cGetPaused(voice.nHandle))
		{
			s_anVoiceBlocks[NGP_REV_VB_PAUSED]++;
			continue;
		}
		int nVol = s_cGetVolume(voice.nHandle);
		int nFreq = s_cGetFreq(voice.nHandle);
		s_nDbgVol = nVol;
		s_nDbgFreq = nFreq;
		if (nVol <= 0 || nFreq <= 0)
		{
			s_anVoiceBlocks[NGP_REV_VB_SILENT]++;
			continue;
		}
		float fGain = (float)nVol / 255.0f;
		if (p.b3D)
		{
			if (!voice.bHasPos)
			{
				s_anVoiceBlocks[NGP_REV_VB_NO3D]++;
				continue;
			}
			float dx = voice.afPos[0] - afListener[0], dy = voice.afPos[1] - afListener[1], dz = voice.afPos[2] - afListener[2];
			float fDist = sqrtf(dx * dx + dy * dy + dz * dz);
			s_fDbgDist = fDist;
			float fMin = p.fMin > 0.01f ? p.fMin : 0.01f;
			if (fDist > fMin)
				fGain *= powf(fMin / fDist, fRolloff);
		}
		else
			fGain *= voice.f2DGain;
		s_fDbgGain = fGain;
		unsigned int nPos = s_cGetPos(voice.nHandle);
		s_nDbgPos = (int)nPos;
		s_nDbgLoopA = p.bLoop ? p.nLoopA : -1;
		s_nDbgLoopB = p.nLoopB;
		s_nDbgFrames = p.nFrames;
		if (fGain >= 0.0005f)
		{
			s_anVoiceBlocks[NGP_REV_VB_RENDERED]++;
			NGP_RevRenderVoice(p, pfSend, nLength, nPos, voice.nLastPos, nFreq, fGain);
		}
		else
			s_anVoiceBlocks[NGP_REV_VB_QUIET]++;
		voice.nLastPos = (int)nPos;
	}
	LeaveCriticalSection(&s_csRev);

	// the room's numbers, followed over ~0.2 s
	float fFollow = (float)nLength / ((float)s_nRate * 0.2f);
	if (fFollow > 1.0f)
		fFollow = 1.0f;
	float fTgtLevel = s_fTgtLevel, fTgtDecay = s_fTgtDecay, fTgtPre = s_fTgtPre, fTgtDamp = s_fTgtDamp;
	float fLevel0 = s_fLevel;
	float fLevel1 = s_fLevel + (fTgtLevel - s_fLevel) * fFollow;
	s_fDampNow += (fTgtDamp - s_fDampNow) * fFollow;
	s_fPreNow += (fTgtPre - s_fPreNow) * fFollow;
	// the decay follows smoothly; the combs are reset only on a 0.5 % change
	s_fDecayFollow += (fTgtDecay - s_fDecayFollow) * fFollow;
	if (!(s_fDecayFollow >= 0.1f && s_fDecayFollow <= 20.0f))
		s_fDecayFollow = s_fDecayFollow > 20.0f ? 20.0f : 0.1f;   // NaN too
	if (fabsf(s_fDecayFollow - s_fDecayNow) > 0.005f * s_fDecayNow)
		NGP_RevSetDecay(s_fDecayFollow);
	int nPre = (int)(s_fPreNow * (float)s_nRate);
	if (nPre < 0)
		nPre = 0;
	if (nPre > NGP_REV_PRE_MAX - 1)
		nPre = NGP_REV_PRE_MAX - 1;

	// the reverb, added to the mix (stereo 16-bit frames)
	short *pMix = (short *)pNew;
	float fWidth = s_set.fWidth;
	float fWet1 = NGP_REV_SCALE_WET * (fWidth * 0.5f + 0.5f);
	float fWet2 = NGP_REV_SCALE_WET * ((1.0f - fWidth) * 0.5f);
	float fDamp = s_fDampNow;
	s_fDenorm = -s_fDenorm;
	float fSendPeak = 0.0f, fWetPeak = 0.0f;
	for (int t = 0; t < nLength; t++)
	{
		float fIn = pfSend[t];
		if (fabsf(fIn) > fSendPeak)
			fSendPeak = fabsf(fIn);
		s_pfPre[s_nPrePos] = fIn;
		int nRead = s_nPrePos - nPre;
		if (nRead < 0)
			nRead += NGP_REV_PRE_MAX;
		if (++s_nPrePos >= NGP_REV_PRE_MAX)
			s_nPrePos = 0;
		float fX = s_pfPre[nRead] * NGP_REV_FIXED_GAIN + s_fDenorm;
		float fL = NGP_RevSideTick(s_aSide[0], fX, fDamp);
		float fR = NGP_RevSideTick(s_aSide[1], fX, fDamp);
		float fLevel = fLevel0 + (fLevel1 - fLevel0) * (float)t / (float)nLength;
		float fOutL = (fL * fWet1 + fR * fWet2) * fLevel;
		float fOutR = (fR * fWet1 + fL * fWet2) * fLevel;
		if (!(fOutL > -40000.0f && fOutL < 40000.0f && fOutR > -40000.0f && fOutR < 40000.0f))
		{
			// a blow-up or a NaN: silence, the tail cleared at the next block
			fOutL = fOutR = 0.0f;
			InterlockedExchange(&s_bClearTail, 1);
		}
		if (fabsf(fOutL) > fWetPeak)
			fWetPeak = fabsf(fOutL);
		int nL = (int)pMix[2 * t] + (int)fOutL;
		int nR = (int)pMix[2 * t + 1] + (int)fOutR;
		pMix[2 * t] = (short)(nL > 32767 ? 32767 : (nL < -32768 ? -32768 : nL));
		pMix[2 * t + 1] = (short)(nR > 32767 ? 32767 : (nR < -32768 ? -32768 : nR));
	}
	s_fLevel = fLevel1;

	// under water: the mix through two one-pole low-pass stages, quieter,
	// faded over fUwFade. The stages run on every block so that going under
	// starts from their settled state (no click).
	{
		float fCut = s_set.fUwCutoff;
		if (!(fCut >= 50.0f))
			fCut = 50.0f;
		if (fCut > 0.45f * (float)s_nRate)
			fCut = 0.45f * (float)s_nRate;
		float a = 1.0f - expf(-6.2831853f * fCut / (float)s_nRate);
		float fTgt = (s_bUwTarget && s_set.bUnderwater) ? 1.0f : 0.0f;
		float fStep = s_set.fUwFade > 0.001f ? (float)nLength / ((float)s_nRate * s_set.fUwFade) : 1.0f;
		float fMix0 = s_fUwMix;
		float fMix1 = fMix0 + (fTgt > fMix0 ? fStep : -fStep);
		if ((fTgt > fMix0 && fMix1 > fTgt) || (fTgt <= fMix0 && fMix1 < fTgt))
			fMix1 = fTgt;
		float fGain = s_set.fUwGain;
		for (int t = 0; t < nLength; t++)
		{
			float fMix = fMix0 + (fMix1 - fMix0) * (float)t / (float)nLength;
			for (int c = 0; c < 2; c++)
			{
				float x = (float)pMix[2 * t + c];
				float *lp = s_afUwLp[c];
				lp[0] += a * (x - lp[0]) + s_fDenorm;
				lp[1] += a * (lp[0] - lp[1]) + s_fDenorm;
				if (!(lp[1] > -100000.0f && lp[1] < 100000.0f))
					lp[0] = lp[1] = 0.0f;   // NaN or a blow-up
				if (fMix <= 0.0f)
					continue;
				int n = (int)(x + (lp[1] * fGain - x) * fMix);
				pMix[2 * t + c] = (short)(n > 32767 ? 32767 : (n < -32768 ? -32768 : n));
			}
		}
		s_fUwMix = fMix1;
	}

	// info: peaks and the callback's time over the last second
	LARGE_INTEGER qEnd;
	QueryPerformanceCounter(&qEnd);
	float fUs = (float)((double)(qEnd.QuadPart - qStart.QuadPart) * 1e6 / (double)s_qpcFreq.QuadPart);
	if (fSendPeak > s_fSendPeakRun)
		s_fSendPeakRun = fSendPeak;
	if (fWetPeak > s_fWetPeakRun)
		s_fWetPeakRun = fWetPeak;
	if (fUs > s_fCallbackMaxRun)
		s_fCallbackMaxRun = fUs;
	s_nPeakFrames += nLength;
	if (s_nPeakFrames >= s_nRate)
	{
		s_fSendPeak = s_fSendPeakRun;
		s_fWetPeak = s_fWetPeakRun;
		s_fCallbackMaxUs = s_fCallbackMaxRun;
		s_fSendPeakRun = s_fWetPeakRun = s_fCallbackMaxRun = 0.0f;
		s_nPeakFrames = 0;
	}
	s_nBlocks++;
	InterlockedDecrement(&s_nInCallback);
	return pNew;
}

// ---- the EAX preset hook ---------------------------------------------------------

static signed char __stdcall NGP_RevHookReverbSet(void *pProps)
{
	if (pProps)
	{
		const NGPRevEaxHead *p = (const NGPRevEaxHead *)pProps;
		s_fPresetDecay = p->fDecayTime;
		s_fPresetHF = p->fDecayHFRatio;
		s_nPresetEnv = (p->nRoom <= -10000) ? -1 : (int)p->nEnvironment;
	}
	return s_pfnReverbSet(pProps);
}

// An indoor kind of EAX environment (Far Cry's EAXPresetDB): padded cell 1
// to stone corridor 13 and sewer pipe 21. Generic (0, what an area sets on
// leaving), the outdoor ones (alley 14 .. parking lot 20) and the effects
// (underwater 22 ..) leave the decay to the rays.
static bool NGP_RevIndoorPreset(int nEnv)
{
	return (nEnv >= 1 && nEnv <= 13) || nEnv == 21;
}

// ---- the module's interface ----------------------------------------------------

void NGP_RoomReverbStarted(int nHandle, void *pOrig, void *pPlayed, ISound *pSound)
{
	if (!s_bInstalled || nHandle < 0 || !pPlayed)
		return;
	s_nStarted++;
	if (!s_set.bOn)
		return;
	unsigned int nMode = s_cGetMode(pPlayed);
	bool b3D = (nMode & NGP_REV_CS_2D) == 0;
	if (!b3D && !(pSound && NGP_Rev2DSent(pSound->GetName())))
	{
		s_nSkipped2D++;
		return;
	}
	if (nMode & NGP_REV_CS_PACKED)
	{
		s_nSkippedPacked++;
		return;
	}
	float fMin = (s_pMinSample == pOrig) ? s_fMinDist : -1.0f;
	EnterCriticalSection(&s_csRev);
	int nPcm = NGP_RevCacheFind(pPlayed);
	LeaveCriticalSection(&s_csRev);
	if (nPcm < 0)
	{
		// the first send of this sample: its PCM copied, outside s_csRev
		int nFrames = (int)s_cGetLength(pPlayed);
		int nFreq = s_cGetFreq(nHandle);
		if (nFrames <= 0 || nFreq <= 0 || (float)nFrames > s_set.fMaxSeconds * (float)nFreq)
			return;
		short *pPcm = NGP_RevReadPcm(pPlayed, nMode, nFrames);
		if (!pPcm)
			return;
		int nA = 0, nB = 0;
		if (!s_cGetLoop(pPlayed, &nA, &nB))
			nA = nB = 0;
		EnterCriticalSection(&s_csRev);
		nPcm = NGP_RevMakeRoom(nFrames * (int)sizeof(short));
		if (nPcm < 0)
		{
			LeaveCriticalSection(&s_csRev);
			delete[] pPcm;
			return;
		}
		NGPRevPcm &p = s_aPcm[nPcm];
		p.pSample = pPlayed;
		p.pPcm = pPcm;
		p.nFrames = nFrames;
		// FMOD's loop end is the loop's last frame; points not set (end not
		// past the start) loop the whole sample
		if (nA < 0 || nB <= nA || nA >= nFrames)
		{
			nA = 0;
			nB = nFrames - 1;
		}
		p.nLoopA = nA;
		p.nLoopB = nB >= nFrames ? nFrames : nB + 1;
		p.nBytes = nFrames * (int)sizeof(short);
		p.fMin = 1.0f;
		s_nCacheBytes += p.nBytes;
		LeaveCriticalSection(&s_csRev);
	}
	EnterCriticalSection(&s_csRev);
	NGPRevPcm &p = s_aPcm[nPcm];
	p.bLoop = (nMode & (NGP_REV_CS_LOOP_NORMAL | NGP_REV_CS_LOOP_BIDI)) != 0;   // CSound sets it before each play
	p.b3D = b3D;
	if (fMin > 0.0f)
		p.fMin = fMin;
	p.fLastUse = s_fNow;
	// the channel's slot: a voice already on this handle ended
	int nSlot = -1;
	for (int i = 0; i < NGP_REV_VOICES; i++)
	{
		if (s_aVoices[i].nHandle == nHandle)
		{
			nSlot = i;
			break;
		}
		if (s_aVoices[i].nHandle < 0 && nSlot < 0)
			nSlot = i;
	}
	if (nSlot >= 0)
	{
		NGPRevVoice &v = s_aVoices[nSlot];
		v.pSample = pPlayed;
		v.nPcm = nPcm;
		v.f2DGain = s_set.f2DSend;
		v.nLastPos = -1;
		v.bHasPos = false;
		v.nHandle = nHandle;
		s_nSent++;
	}
	LeaveCriticalSection(&s_csRev);
}

void NGP_RoomReverbSampleFree(void *pSample)
{
	if (!s_bCSReady || !pSample)
		return;
	EnterCriticalSection(&s_csRev);
	if (s_pMinSample == pSample)
		s_pMinSample = NULL;
	int nPcm = NGP_RevCacheFind(pSample);
	if (nPcm >= 0)
	{
		for (int i = 0; i < NGP_REV_VOICES; i++)
		{
			if (s_aVoices[i].nHandle >= 0 && s_aVoices[i].nPcm == nPcm)
				s_aVoices[i].nHandle = -1;
		}
		NGP_RevFreePcm(s_aPcm[nPcm]);
	}
	LeaveCriticalSection(&s_csRev);
}

void NGP_RoomReverbVoicePos(int nChannel, const float *pPos)
{
	if (!s_bInstalled || nChannel < 0 || !pPos)
		return;
	EnterCriticalSection(&s_csRev);
	for (int i = 0; i < NGP_REV_VOICES; i++)
	{
		NGPRevVoice &v = s_aVoices[i];
		if (v.nHandle != nChannel)
			continue;
		v.afPos[0] = pPos[0];
		v.afPos[1] = pPos[1];
		v.afPos[2] = pPos[2];
		v.bHasPos = true;
		break;
	}
	LeaveCriticalSection(&s_csRev);
}

void NGP_RoomReverbMinMax(void *pSample, float fMin)
{
	s_pMinSample = pSample;
	s_fMinDist = fMin;
}

void NGP_RoomReverbReset()
{
	if (!s_bInstalled)
		return;
	EnterCriticalSection(&s_csRev);
	for (int i = 0; i < NGP_REV_VOICES; i++)
		s_aVoices[i].nHandle = -1;
	LeaveCriticalSection(&s_csRev);
	InterlockedExchange(&s_bClearTail, 1);
	// a load from under water: the loading page is not muffled (the tick
	// may not run until the level does; the mix fades out from here)
	InterlockedExchange(&s_bUwTarget, 0);
	s_nRaysDone = 0;
	s_fEnclosed = 0.0f;
	s_fRoof = 0.0f;
	s_fSize = 0.0f;
	s_fTgtLevel = 0.0f;
}

// 16 directions around at the horizon, 8 at 35 degrees up, 8 at 65 degrees
// up and one straight up (down is always floor: it says nothing about the
// room). [NGP] The last nine (NGP_REV_ROOF_FIRST on) look for a roof: walls
// around under an open sky (a camp under a cliff, a valley) are outdoors.
static void NGP_RevMakeRays()
{
	const float fDeg = 3.14159265f / 180.0f;
	static const int s_anCount[3] = { 16, 8, 8 };
	static const float s_afElev[3] = { 0.0f, 35.0f, 65.0f };
	int n = 0;
	for (int ring = 0; ring < 3; ring++)
	{
		float fElev = s_afElev[ring] * fDeg;
		float fStep = 2.0f * 3.14159265f / (float)s_anCount[ring];
		for (int i = 0; i < s_anCount[ring]; i++)
		{
			// the 35-degree ring between the 65-degree one's directions
			float fA = ((float)i + (ring == 1 ? 0.5f : 0.0f)) * fStep;
			s_aRayDir[n++] = Vec3(cosf(fA) * cosf(fElev), sinf(fA) * cosf(fElev), sinf(fElev));
		}
	}
	s_aRayDir[n++] = Vec3(0.0f, 0.0f, 1.0f);
}

void NGP_RoomReverbTick(float fDt, bool bActive, bool bPlaying)
{
	if (!s_bInstalled)
		return;
	s_fNow += fDt;
	// under water: the camera below the water's surface (the same test as the
	// player's own in CPlayer::UpdateSwimState, at the camera: the third-
	// person camera above the water hears the air)
	{
		bool bUw = false;
		I3DEngine *p3D = s_pSystem->GetI3DEngine();
		if (bActive && bPlaying && s_set.bUnderwater && p3D)
		{
			Vec3 vCam = s_pSystem->GetViewCamera().GetPos();
			bUw = p3D->GetWaterLevel(&vCam) > vCam.z;
		}
		InterlockedExchange(&s_bUwTarget, bUw ? 1 : 0);
	}
	if (!bActive || !s_set.bOn)
	{
		s_fTgtLevel = 0.0f;
		return;
	}
	IPhysicalWorld *pW = s_pSystem->GetIPhysicalWorld();
	if (!pW)
		return;
	Vec3 vOrg = s_pSystem->GetViewCamera().GetPos();
	// the listener for the send's distances, in FMOD's axes (CSoundSystem
	// sets crysound's listener from the camera the same way)
	s_afListener[0] = vOrg.x;
	s_afListener[1] = vOrg.z;
	s_afListener[2] = vOrg.y;
	int nRays = s_set.nRaysPerFrame;
	if (nRays < 1)
		nRays = 1;
	if (nRays > NGP_REV_RAYS)
		nRays = NGP_REV_RAYS;
	for (int k = 0; k < nRays; k++)
	{
		int i = s_nRayNext;
		s_nRayNext = (s_nRayNext + 1) % NGP_REV_RAYS;
		ray_hit hit;
		Vec3 vDir = s_aRayDir[i] * s_set.fRayLength;
		// [NGP] solid geometry only (geom_colltype0, as System:RayWorldIntersection):
		// flags 0 tests geom_colltype_ray, which leaves and bushes' sight
		// proxies ("obstruct") have too, and a canopy read as a roof
		bool bHit = pW->RayWorldIntersection(vectorf(vOrg), vectorf(vDir), ent_terrain | ent_static,
			geom_colltype0 << rwi_colltype_bit, &hit, 1) > 0;
		s_nRaysCast++;
		s_abRayHit[i] = bHit;
		s_afRayDist[i] = bHit ? hit.dist : s_set.fRayLength;
	}
	if (s_nRaysDone < NGP_REV_RAYS)
	{
		s_nRaysDone += nRays;
		if (s_nRaysDone < NGP_REV_RAYS)
			return;     // a first full sweep before the first numbers
	}
	int nHits = 0;
	int nRoof = 0;
	float fSum = 0.0f;
	for (int i = 0; i < NGP_REV_RAYS; i++)
	{
		if (s_abRayHit[i])
		{
			nHits++;
			fSum += s_afRayDist[i];
			if (i >= NGP_REV_ROOF_FIRST)
				nRoof++;
		}
	}
	float fEnclosed = (float)nHits / (float)NGP_REV_RAYS;
	float fRoof = (float)nRoof / (float)(NGP_REV_RAYS - NGP_REV_ROOF_FIRST);
	float fSize = nHits ? fSum / (float)nHits : s_set.fRayLength;
	float fFollow = s_set.fSmooth > 0.001f ? fDt / s_set.fSmooth : 1.0f;
	if (fFollow > 1.0f)
		fFollow = 1.0f;
	if (s_fSize <= 0.0f)
	{
		s_fEnclosed = fEnclosed;
		s_fRoof = fRoof;
		s_fSize = fSize;
	}
	else
	{
		s_fEnclosed += (fEnclosed - s_fEnclosed) * fFollow;
		s_fRoof += (fRoof - s_fRoof) * fFollow;
		s_fSize += (fSize - s_fSize) * fFollow;
	}

	// the level: none below the enclosed minimum, full from the full share
	float fSpan = s_set.fEnclosedFull - s_set.fEnclosedMin;
	float x = fSpan > 0.001f ? (s_fEnclosed - s_set.fEnclosedMin) / fSpan : (s_fEnclosed >= s_set.fEnclosedFull ? 1.0f : 0.0f);
	if (x < 0.0f)
		x = 0.0f;
	if (x > 1.0f)
		x = 1.0f;
	x = x * x * (3.0f - 2.0f * x);
	// [NGP] and a roof: none under an open sky, full from the roof's full share
	float fRoofSpan = s_set.fRoofFull - s_set.fRoofMin;
	float r = fRoofSpan > 0.001f ? (s_fRoof - s_set.fRoofMin) / fRoofSpan : (s_fRoof >= s_set.fRoofFull ? 1.0f : 0.0f);
	if (r < 0.0f)
		r = 0.0f;
	if (r > 1.0f)
		r = 1.0f;
	r = r * r * (3.0f - 2.0f * r);
	s_fTgtLevel = s_set.fWet * x * r;

	// the decay: Sabine's law for a room of this size (V / S = size / 3),
	// or the level's indoor EAX preset. [NGP] The open part (the rays that
	// hit nothing) absorbs all: a half-open space has a short tail.
	float fWall = s_set.fAbsorption > 0.01f ? s_set.fAbsorption : 0.01f;
	float fAbs = fWall * s_fEnclosed + (1.0f - s_fEnclosed);
	if (fAbs < fWall)
		fAbs = fWall;
	float fDecay = 0.0537f * s_fSize / fAbs;
	float fDamp = s_set.fDamp;
	int nEnv = s_nPresetEnv;
	s_bPresetUsed = s_set.bPresets && NGP_RevIndoorPreset(nEnv);
	if (s_bPresetUsed)
	{
		fDecay = s_fPresetDecay;
		fDamp = 0.9f - 0.6f * s_fPresetHF;
		if (fDamp < 0.1f)
			fDamp = 0.1f;
		if (fDamp > 0.8f)
			fDamp = 0.8f;
	}
	if (fDecay < s_set.fDecayMin)
		fDecay = s_set.fDecayMin;
	if (fDecay > s_set.fDecayMax)
		fDecay = s_set.fDecayMax;
	s_fTgtDecay = fDecay;
	s_fTgtDamp = fDamp;
	// the first reflections come back from the walls: twice the size at 343 m/s
	float fPre = 2.0f * s_fSize / 343.0f;
	s_fTgtPre = fPre > s_set.fPreDelayMax ? s_set.fPreDelayMax : fPre;
}

static void NGP_RevDefaults()
{
	memset(&s_set, 0, sizeof(s_set));
	s_set.bOn = true;
	s_set.fWet = 0.35f;
	s_set.fSendRolloff = 0.5f;
	s_set.f2DSend = 0.8f;
	strcpy(s_set.szPrefixes2D, "sounds/weapons/");
	s_set.fAbsorption = 0.25f;
	s_set.fDecayMin = 0.3f;
	s_set.fDecayMax = 3.0f;
	s_set.fPreDelayMax = 0.06f;
	s_set.fDamp = 0.4f;
	s_set.fWidth = 1.0f;
	s_set.fRayLength = 40.0f;
	s_set.nRaysPerFrame = 4;
	s_set.fEnclosedMin = 0.35f;
	s_set.fEnclosedFull = 0.85f;
	s_set.fRoofMin = 0.3f;
	s_set.fRoofFull = 0.7f;
	s_set.fSmooth = 0.5f;
	s_set.bPresets = true;
	s_set.nBudgetBytes = 32 * 1024 * 1024;
	s_set.fMaxSeconds = 60.0f;
	s_set.bUnderwater = true;
	s_set.fUwCutoff = 600.0f;
	s_set.fUwGain = 0.75f;
	s_set.fUwFade = 0.2f;
}

void NGP_RoomReverbSet(const SNGPRevSettings &s)
{
	bool bWasOn = s_set.bOn;
	s_set = s;
	s_set.szPrefixes2D[NGP_REV_PREFIXES_LEN - 1] = 0;
	for (char *pc = s_set.szPrefixes2D; *pc; pc++)
	{
		// the names are compared lower case with '/'
		if (*pc >= 'A' && *pc <= 'Z')
			*pc = (char)(*pc - 'A' + 'a');
		if (*pc == '\\')
			*pc = '/';
	}
	if (!(s_set.fAbsorption >= 0.01f))
		s_set.fAbsorption = 0.01f;   // NaN too
	if (!(s_set.fSmooth >= 0.0f))
		s_set.fSmooth = 0.0f;
	if (s_set.fWidth < 0.0f)
		s_set.fWidth = 0.0f;
	if (s_set.fWidth > 1.0f)
		s_set.fWidth = 1.0f;
	if (s_set.fRayLength < 1.0f)
		s_set.fRayLength = 1.0f;
	if (s_set.fDecayMin < 0.1f)
		s_set.fDecayMin = 0.1f;
	if (s_set.fDecayMax < s_set.fDecayMin)
		s_set.fDecayMax = s_set.fDecayMin;
	if (s_set.fDamp < 0.0f)
		s_set.fDamp = 0.0f;
	if (s_set.fDamp > 0.95f)
		s_set.fDamp = 0.95f;
	if (!(s_set.fUwGain >= 0.0f))
		s_set.fUwGain = 0.0f;   // NaN too
	if (s_set.fUwGain > 1.0f)
		s_set.fUwGain = 1.0f;
	if (!(s_set.fUwFade >= 0.0f))
		s_set.fUwFade = 0.0f;
	if (s_set.fPreDelayMax > 0.18f)
		s_set.fPreDelayMax = 0.18f;     // the pre-delay ring holds 8192 frames
	if (bWasOn && !s_set.bOn && s_bInstalled)
	{
		// off: the voices go now (the tail fades on the level)
		EnterCriticalSection(&s_csRev);
		for (int i = 0; i < NGP_REV_VOICES; i++)
			s_aVoices[i].nHandle = -1;
		LeaveCriticalSection(&s_csRev);
		s_fTgtLevel = 0.0f;
	}
}

void NGP_RoomReverbGet(SNGPRevSettings &s)
{
	s = s_set;
}

void NGP_RoomReverbInfo(SNGPRevInfo &info)
{
	memset(&info, 0, sizeof(info));
	info.bInstalled = s_bInstalled;
	info.nPresetEnv = s_nPresetEnv;
	if (!s_bInstalled)
		return;
	info.nMixer = s_cGetMixer();
	info.nRate = s_nRate;
	EnterCriticalSection(&s_csRev);
	for (int i = 0; i < NGP_REV_VOICES; i++)
	{
		if (s_aVoices[i].nHandle >= 0)
			info.nVoices++;
	}
	for (int i = 0; i < NGP_REV_CACHE; i++)
	{
		if (s_aPcm[i].pSample)
			info.nCached++;
	}
	info.nCacheBytes = s_nCacheBytes;
	LeaveCriticalSection(&s_csRev);
	info.nStarted = s_nStarted;
	info.nSent = s_nSent;
	info.nSkipped2D = s_nSkipped2D;
	info.nSkippedPacked = s_nSkippedPacked;
	info.nBlocks = s_nBlocks;
	info.nRays = s_nRaysCast;
	info.fSendPeak = s_fSendPeak;
	info.fWetPeak = s_fWetPeak;
	info.fEnclosed = s_fEnclosed;
	info.fRoof = s_fRoof;
	info.fSize = s_fSize;
	info.fDecay = s_fTgtDecay;
	info.fPreDelay = s_fTgtPre;
	info.fLevel = s_fTgtLevel;
	info.bPresetUsed = s_bPresetUsed;
	info.fCallbackMaxUs = s_fCallbackMaxUs;
	info.nVbRendered = s_anVoiceBlocks[NGP_REV_VB_RENDERED];
	info.nVbPaused = s_anVoiceBlocks[NGP_REV_VB_PAUSED];
	info.nVbSilent = s_anVoiceBlocks[NGP_REV_VB_SILENT];
	info.nVbNo3D = s_anVoiceBlocks[NGP_REV_VB_NO3D];
	info.nVbQuiet = s_anVoiceBlocks[NGP_REV_VB_QUIET];
	info.nDbgVol = s_nDbgVol;
	info.nDbgFreq = s_nDbgFreq;
	info.nDbgPos = s_nDbgPos;
	info.nDbgLoopA = s_nDbgLoopA;
	info.nDbgLoopB = s_nDbgLoopB;
	info.nDbgFrames = s_nDbgFrames;
	info.fDbgDist = s_fDbgDist;
	info.fDbgGain = s_fDbgGain;
	info.bUnderwater = s_bUwTarget != 0;
	info.fUwMix = s_fUwMix;
}

static void NGP_RevWaitCallback()
{
	for (int i = 0; i < 200 && s_nInCallback > 0; i++)
		Sleep(1);
}

bool NGP_RoomReverbInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog)
{
	char szLine[256];
	if (s_bInstalled)
		return true;
	QueryPerformanceFrequency(&s_qpcFreq);
	NGP_RevDefaults();
	for (int i = 0; i < NGP_REV_VOICES; i++)
		s_aVoices[i].nHandle = -1;
	NGP_RevMakeRays();
	HMODULE hCS = GetModuleHandleA("crysound.dll");
	HMODULE hSnd = GetModuleHandleA("CrySoundSystem.dll");
	const char *pszWhy = NULL;
	if (!hCS || !hSnd || !pSystem || !pSystem->GetISoundSystem())
		pszWhy = "no sound system";
	unsigned i;
	for (i = 0; !pszWhy && i < NGP_REV_PROCS; i++)
	{
		*s_aRevProcs[i].ppFn = (void *)GetProcAddress(hCS, s_aRevProcs[i].pszName);
		if (!*s_aRevProcs[i].ppFn)
			pszWhy = s_aRevProcs[i].pszName;
	}
	int nMixer = -1;
	if (!pszWhy)
	{
		// the unit adds to stereo 16-bit frames: only that mixer's
		nMixer = s_cGetMixer();
		if (nMixer != NGP_REV_MIXER_MMXP6)
			pszWhy = "not the MMX P6 mixer (its DSP buffer format is not known)";
	}
	if (!pszWhy)
	{
		s_nRate = s_cGetOutputRate();
		if (s_nRate < 8000 || s_nRate > 192000)
			pszWhy = "output rate out of range";
	}
	if (!pszWhy && !NGP_RevAllocBuffers())
		pszWhy = "no memory for the reverb";
	if (!pszWhy)
	{
		// without the slot the presets are not read; the rays still work
		s_pfnReverbSet = (NGPFnReverbSet)GetProcAddress(hCS, "_CS_Reverb_SetProperties@4");
		s_pReverbSlot = s_pfnReverbSet ? NGP_SoundFindImport(hSnd, (void *)s_pfnReverbSet) : NULL;
		if (!s_bCSReady)
		{
			// never deleted: a callback may still run as the game ends
			InitializeCriticalSection(&s_csRev);
			s_bCSReady = true;
		}
		s_pSystem = pSystem;
		s_bInstalled = true;    // before the unit runs
		s_pUnit = s_cDspCreate(NGP_RevCallback, NGP_REV_PRIORITY, 0);
		if (!s_pUnit)
		{
			s_bInstalled = false;
			pszWhy = "CS_DSP_Create failed";
		}
	}
	if (pszWhy)
	{
		NGP_RevFreeBuffers();
		if (pfnLog)
		{
			_snprintf(szLine, sizeof(szLine), "[NGP] REVERB off: %s", pszWhy);
			szLine[sizeof(szLine) - 1] = 0;
			pfnLog(szLine);
		}
		return false;
	}
	if (s_pReverbSlot && !NGP_SoundWriteSlot(s_pReverbSlot, (void *)NGP_RevHookReverbSet))
		s_pReverbSlot = NULL;
	s_hSoundSystem = hSnd;
	s_cDspSetActive(s_pUnit, 1);
	if (pfnLog)
	{
		_snprintf(szLine, sizeof(szLine), "[NGP] REVERB on: mixer %d, rate %d, presets %s",
			nMixer, s_nRate, s_pReverbSlot ? "hooked" : "not hooked");
		szLine[sizeof(szLine) - 1] = 0;
		pfnLog(szLine);
	}
	return true;
}

void NGP_RoomReverbShutdown()
{
	if (!s_bInstalled)
		return;
	s_cDspSetActive(s_pUnit, 0);
	s_bInstalled = false;
	NGP_RevWaitCallback();
	s_cDspFree(s_pUnit);
	s_pUnit = NULL;
	if (s_pReverbSlot && GetModuleHandleA("CrySoundSystem.dll") == s_hSoundSystem)
		NGP_SoundWriteSlot(s_pReverbSlot, (void *)s_pfnReverbSet);
	s_pReverbSlot = NULL;
	EnterCriticalSection(&s_csRev);
	for (int i = 0; i < NGP_REV_VOICES; i++)
		s_aVoices[i].nHandle = -1;
	for (int i = 0; i < NGP_REV_CACHE; i++)
	{
		if (s_aPcm[i].pSample)
			NGP_RevFreePcm(s_aPcm[i]);
	}
	LeaveCriticalSection(&s_csRev);
	NGP_RevFreeBuffers();
}
