//////////////////////////////////////////////////////////////////////
// [NGP] Sound occlusion rules: pure functions with no engine type, so the
// desktop driver tools/tests/ngp_sound_occlusion_rules_test.cpp builds them
// alone. CRYGAME_DLL_SPEC.md section 123, SOUND_OCCLUSION_SPEC.md.
//
// - The way a sound takes to the listener: a graph of vis areas and portals
//   (the engine's sectors and the openings between them), the cost of a way
//   being the sum of the portals it passes: an open door or doorway, a
//   window, a closed door. The outside is one more place, reached through a
//   portal with a single area (an outdoor portal).
// - The level of muffling a cost gives: clear, light, strong.
// - The window rule: a portal whose bottom is above the floor of its areas.
// - The low-pass and gain the muffled twin of a sample is made with.
// - The fade of a looping sound between its twins while it plays.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SOUND_OCCLUSION_RULES_H
#define NGP_SOUND_OCCLUSION_RULES_H

#include <math.h>

enum
{
	NGP_OCC_CLEAR = 0,
	NGP_OCC_LIGHT = 1,
	NGP_OCC_STRONG = 2,
	NGP_OCC_LEVELS = 3
};

#define NGP_OCC_OUT        (-1)        // the outside, as a node of a way
#define NGP_OCC_MAX_NODES  128         // areas and portals of one query
#define NGP_OCC_MAX_LINKS  64          // connections of one node (the engine data allows 64)
#define NGP_OCC_FAR        1.0e9f      // no way
#define NGP_OCC_PI         3.14159265f

// The price of a portal on the way, and the levels' upper bounds.
struct SNGPOccCosts
{
	float fOpen;        // an open door or a doorway
	float fWindow;      // a window (always open in the engine)
	float fClosed;      // a closed door (an inactive portal)
	float fClearMax;    // a way up to this: clear
	float fLightMax;    // up to this: light; above: strong
};

struct SNGPOccNode
{
	bool bPortal;
	bool bActive;       // a portal: open (doors deactivate their portal when closed)
	bool bOutdoor;      // a portal with one area: it opens to the outside
	bool bWindow;       // a portal above the floor (NGP_OccIsWindow)
	int nLinks;
	int aLinks[NGP_OCC_MAX_LINKS];
};

struct SNGPOccGraph
{
	int nNodes;
	SNGPOccNode aNodes[NGP_OCC_MAX_NODES];
};

inline void NGP_OccGraphClear(SNGPOccGraph &g)
{
	g.nNodes = 0;
}

// A new node: its index, or -1 when the graph is full.
inline int NGP_OccGraphAdd(SNGPOccGraph &g, bool bPortal)
{
	if (g.nNodes >= NGP_OCC_MAX_NODES)
		return -1;
	SNGPOccNode &n = g.aNodes[g.nNodes];
	n.bPortal = bPortal;
	n.bActive = true;
	n.bOutdoor = false;
	n.bWindow = false;
	n.nLinks = 0;
	return g.nNodes++;
}

inline bool NGP_OccGraphLinkOne(SNGPOccNode &n, int nTo)
{
	for (int i = 0; i < n.nLinks; i++)
	{
		if (n.aLinks[i] == nTo)
			return true;
	}
	if (n.nLinks >= NGP_OCC_MAX_LINKS)
		return false;
	n.aLinks[n.nLinks++] = nTo;
	return true;
}

// Joins two nodes both ways (once); false on a bad index or a full node.
inline bool NGP_OccGraphLink(SNGPOccGraph &g, int a, int b)
{
	if (a < 0 || b < 0 || a >= g.nNodes || b >= g.nNodes || a == b)
		return false;
	bool bA = NGP_OccGraphLinkOne(g.aNodes[a], b);
	bool bB = NGP_OccGraphLinkOne(g.aNodes[b], a);
	return bA && bB;
}

// What passing a node costs: a portal its price, an area nothing.
inline float NGP_OccPortalCost(const SNGPOccNode &n, const SNGPOccCosts &c)
{
	if (!n.bPortal)
		return 0.0f;
	if (!n.bActive)
		return c.fClosed;
	return n.bWindow ? c.fWindow : c.fOpen;
}

// The cheapest way from nStart to every node (pDist, nNodes long) and to the
// outside (*pOut). Entering a portal pays its price; the start pays nothing.
// NGP_OccPathCost does not charge the end's own portal either.
inline void NGP_OccDistances(const SNGPOccGraph &g, int nStart, const SNGPOccCosts &c, float *pDist, float *pOut)
{
	bool aDone[NGP_OCC_MAX_NODES];
	int i;
	for (i = 0; i < g.nNodes; i++)
	{
		pDist[i] = NGP_OCC_FAR;
		aDone[i] = false;
	}
	*pOut = NGP_OCC_FAR;
	if (nStart < 0 || nStart >= g.nNodes)
		return;
	pDist[nStart] = 0.0f;
	for (;;)
	{
		int u = -1;
		for (i = 0; i < g.nNodes; i++)
		{
			if (!aDone[i] && pDist[i] < NGP_OCC_FAR && (u < 0 || pDist[i] < pDist[u]))
				u = i;
		}
		if (u < 0)
			break;
		aDone[u] = true;
		const SNGPOccNode &n = g.aNodes[u];
		if (n.bPortal && n.bOutdoor && pDist[u] < *pOut)
			*pOut = pDist[u];
		for (i = 0; i < n.nLinks; i++)
		{
			int v = n.aLinks[i];
			if (v < 0 || v >= g.nNodes || aDone[v])
				continue;
			float fNew = pDist[u] + NGP_OccPortalCost(g.aNodes[v], c);
			if (fNew < pDist[v])
				pDist[v] = fNew;
		}
	}
}

// The cost of the cheapest way between the listener's node and the
// sound's (NGP_OCC_OUT: outdoors): straight through the building, or out of
// one and into the other through the outside. NGP_OCC_FAR: no way.
inline float NGP_OccPathCost(const SNGPOccGraph &g, int nListener, int nSource, const SNGPOccCosts &c)
{
	if (nListener == nSource)
		return 0.0f;
	if (nListener >= g.nNodes || nSource >= g.nNodes || nListener < NGP_OCC_OUT || nSource < NGP_OCC_OUT)
		return NGP_OCC_FAR;
	float aDist[NGP_OCC_MAX_NODES];
	float fOutL = NGP_OCC_FAR, fOutS = NGP_OCC_FAR;
	if (nListener == NGP_OCC_OUT || nSource == NGP_OCC_OUT)
	{
		int nIn = (nListener == NGP_OCC_OUT) ? nSource : nListener;
		NGP_OccDistances(g, nIn, c, aDist, &fOutL);
		return fOutL;
	}
	NGP_OccDistances(g, nSource, c, aDist, &fOutS);
	// standing in an opening is being on both its sides: the end's own
	// portal is not paid either
	float fBest = aDist[nListener];
	if (fBest < NGP_OCC_FAR)
		fBest -= NGP_OccPortalCost(g.aNodes[nListener], c);
	float aDistL[NGP_OCC_MAX_NODES];
	NGP_OccDistances(g, nListener, c, aDistL, &fOutL);
	if (fOutL < NGP_OCC_FAR && fOutS < NGP_OCC_FAR && fOutL + fOutS < fBest)
		fBest = fOutL + fOutS;
	return fBest;
}

inline int NGP_OccLevel(float fCost, const SNGPOccCosts &c)
{
	if (fCost <= c.fClearMax)
		return NGP_OCC_CLEAR;
	if (fCost <= c.fLightMax)
		return NGP_OCC_LIGHT;
	return NGP_OCC_STRONG;
}

// A portal is a window when its bottom is more than fSill above the lowest
// floor of the areas it joins (a doorway reaches the floor).
inline bool NGP_OccIsWindow(float fPortalBottom, const float *pFloors, int nFloors, float fSill)
{
	if (nFloors <= 0)
		return false;
	float fFloor = pFloors[0];
	for (int i = 1; i < nFloors; i++)
	{
		if (pFloors[i] < fFloor)
			fFloor = pFloors[i];
	}
	return fPortalBottom > fFloor + fSill;
}

// ---- the muffled twin's filter ------------------------------------------

struct SNGPOccFilter
{
	float fCutoff;      // Hz of the low-pass
	float fGain;        // the level of the twin (1 = as loud)
	int nStages;        // second-order sections in a row (1: 12 dB / octave)
};

struct SNGPOccBiquad
{
	float b0, b1, b2, a1, a2;
};

// A Butterworth second-order low-pass (Q 1/sqrt 2, the RBJ cookbook). False
// when the cutoff is not below Nyquist (then nothing is cut).
inline bool NGP_OccDesignLowpass(float fCutoff, int nRate, SNGPOccBiquad &q)
{
	if (nRate <= 0 || fCutoff <= 0.0f || fCutoff >= 0.45f * (float)nRate)
		return false;
	float w0 = 2.0f * NGP_OCC_PI * fCutoff / (float)nRate;
	float fCos = cosf(w0);
	float fAlpha = sinf(w0) / (2.0f * 0.70710678f);
	float a0 = 1.0f + fAlpha;
	q.b0 = (1.0f - fCos) * 0.5f / a0;
	q.b1 = (1.0f - fCos) / a0;
	q.b2 = q.b0;
	q.a1 = -2.0f * fCos / a0;
	q.a2 = (1.0f - fAlpha) / a0;
	return true;
}

inline short NGP_OccClip16(float f)
{
	if (f >= 32767.0f)
		return 32767;
	if (f <= -32768.0f)
		return -32768;
	return (short)(f >= 0.0f ? f + 0.5f : f - 0.5f);
}

// An 8-bit sample value as 16 bits.
inline int NGP_OccPcm8To16(unsigned char b, bool bUnsigned)
{
	int n = bUnsigned ? (int)b - 128 : (int)(signed char)b;
	return n * 256;
}

#define NGP_OCC_STAGES_MAX  4
#define NGP_OCC_WARM_FRAMES 4096

// Filters 16-bit interleaved PCM in place and scales it by the filter's gain.
// A loop is filtered from the state its own end leaves (its tail run first),
// so the loop point does not click.
inline void NGP_OccFilterPcm16(short *pData, int nFrames, int nChannels, int nRate, const SNGPOccFilter &f, bool bLoop)
{
	if (!pData || nFrames <= 0 || nChannels <= 0)
		return;
	SNGPOccBiquad q;
	bool bCut = NGP_OccDesignLowpass(f.fCutoff, nRate, q);
	int nStages = f.nStages;
	if (nStages < 1)
		nStages = 1;
	if (nStages > NGP_OCC_STAGES_MAX)
		nStages = NGP_OCC_STAGES_MAX;
	for (int ch = 0; ch < nChannels; ch++)
	{
		float z1[NGP_OCC_STAGES_MAX], z2[NGP_OCC_STAGES_MAX];
		int s, i;
		for (s = 0; s < NGP_OCC_STAGES_MAX; s++)
			z1[s] = z2[s] = 0.0f;
		int nPass = (bCut && bLoop) ? 2 : 1;
		for (int nRun = 0; nRun < nPass; nRun++)
		{
			bool bWarm = (nPass == 2 && nRun == 0);
			int nFrom = bWarm ? (nFrames > NGP_OCC_WARM_FRAMES ? nFrames - NGP_OCC_WARM_FRAMES : 0) : 0;
			for (i = nFrom; i < nFrames; i++)
			{
				short &v = pData[i * nChannels + ch];
				float x = (float)v;
				if (bCut)
				{
					// transposed direct form II, one section after another
					for (s = 0; s < nStages; s++)
					{
						float y = q.b0 * x + z1[s];
						z1[s] = q.b1 * x - q.a1 * y + z2[s];
						z2[s] = q.b2 * x - q.a2 * y;
						x = y;
					}
				}
				if (!bWarm)
					v = NGP_OccClip16(x * f.fGain);
			}
		}
	}
}

// ---- loops while they play ----------------------------------------------

// A gain moved toward its target by dt over a fade of fFade seconds (0: at once).
inline float NGP_OccStepGain(float fCur, float fTarget, float fDt, float fFade)
{
	if (fFade <= 0.0f)
		return fTarget;
	float fStep = fDt / fFade;
	if (fCur < fTarget)
		return (fCur + fStep > fTarget) ? fTarget : fCur + fStep;
	return (fCur - fStep < fTarget) ? fTarget : fCur - fStep;
}

// FMOD's channel volume (0..255) times a gain.
inline int NGP_OccScaleVolume(int nVolume, float fGain)
{
	if (fGain <= 0.0f || nVolume <= 0)
		return 0;
	int n = (int)((float)nVolume * fGain + 0.5f);
	return n > 255 ? 255 : n;
}

#endif // NGP_SOUND_OCCLUSION_RULES_H
