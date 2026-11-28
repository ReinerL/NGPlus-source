//////////////////////////////////////////////////////////////////////
// [NGP] The sky kept out of the renderer's object overflow. See NGPSkyGuard.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <IRenderer.h>
#include <IShader.h>
#include "NGPSkyGuard.h"

// CRenderer::EF_GetObject's overflow branch (retail XRenderD3D9.dll+0x7C0B9):
//   cmp [esi+21DCh],1000h / mov ebp,[ebx+4] / jl ... / ... log "Too many
//   objects" ... / mov eax,[ebx] / mov edi,[eax+4] (Objs[1]) /
//   mov byte [esp+13h],1 (bOverflow) / jmp
// 0x100: any byte.
static const short s_aTakeSig[] = {
	0x81, 0xBE, 0xDC, 0x21, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x8B, 0x6B, 0x04, 0x7C, 0x3A,
	0x8B, 0x86, 0x100, 0x100, 0x100, 0x100, 0x39, 0x05, 0x100, 0x100, 0x100, 0x100, 0x74, 0x1D,
	0x68, 0x00, 0x10, 0x00, 0x00, 0xA3, 0x100, 0x100, 0x100, 0x100, 0xA1, 0x100, 0x100, 0x100, 0x100,
	0x8B, 0x10, 0x68, 0x100, 0x100, 0x100, 0x100, 0x50, 0xFF, 0x52, 0x08, 0x83, 0xC4, 0x0C,
	0x8B, 0x03, 0x8B, 0x78, 0x04, 0xC6, 0x44, 0x24, 0x13, 0x01, 0xE9 };
#define NGP_SKYG_TAKE_AT	58	// mov eax,[ebx] / mov edi,[eax+4]: 5 bytes -> mov edi,imm32
#define NGP_SKYG_LIMIT_AT	6	// the 1000h of the cmp at the head of both signatures

// Its end for an overflowed object: cmp [esi+21DCh],1000h / jl / mov word
// [edi+8],1 (m_VisId) / return edi.
static const short s_aVisSig[] = {
	0x81, 0xBE, 0xDC, 0x21, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x0F, 0x8C, 0x100, 0x100, 0x100, 0x100,
	0x66, 0xC7, 0x47, 0x08, 0x01, 0x00, 0x8B, 0xC7, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x08, 0xC2, 0x08, 0x00 };
#define NGP_SKYG_VIS_AT		20	// the 1 of mov word [edi+8],1 (a word: 01 00)
// The renderer's objects a frame stop at 4095; slot 4095 of m_VisObjects (an
// array of MAX_REND_OBJECTS) is the overflow's own object, so an overflowing
// object keeps a non-zero m_VisId that leads to a real object: code that reads
// m_VisObjects[m_nObject] only for m_nObject > 0 (EF_Preprocess's water
// reflection, +0x3A7BA) met NULL with m_VisId 0 (crash 2026-11-25 17:17).
#define NGP_SKYG_SLOT		0x0FFF
#define NGP_SKYG_VISOBJECTS	0x21E0	// CCObject **m_RP.m_VisObjects

static int s_nState = -1;
static unsigned char *s_pTake = NULL;
static unsigned char s_aTakeOrig[5];
static unsigned char *s_pVis = NULL;
static unsigned char s_aVisOrig[2];
static unsigned char *s_apLimit[2] = { NULL, NULL };
static int s_anLimitOrig[2];
static void *s_pSink = NULL;
static IRenderer *s_pRend = NULL;

static bool NGP_SkyGMatch(const unsigned char *p, const short *pSig, int n)
{
	for (int i = 0; i < n; i++)
		if (pSig[i] != 0x100 && p[i] != (unsigned char)pSig[i])
			return false;
	return true;
}

// The one place in the module's code that matches; NULL when none or more.
static unsigned char *NGP_SkyGFind(HMODULE hMod, const short *pSig, int n, int *pCount)
{
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	unsigned char *pFound = NULL;
	*pCount = 0;
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
			continue;
		unsigned char *p = (unsigned char *)hMod + pSec->VirtualAddress;
		unsigned int nSize = pSec->Misc.VirtualSize;
		if (nSize < (unsigned int)n)
			continue;
		for (unsigned int i = 0; i <= nSize - n; i++)
			if (NGP_SkyGMatch(p + i, pSig, n))
			{
				pFound = p + i;
				(*pCount)++;
			}
	}
	return *pCount == 1 ? pFound : NULL;
}

static bool NGP_SkyGWrite(unsigned char *p, const void *pData, int n)
{
	DWORD nOld;
	if (!VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &nOld))
		return false;
	memcpy(p, pData, n);
	VirtualProtect(p, n, nOld, &nOld);
	FlushInstructionCache(GetCurrentProcess(), p, n);
	return true;
}

static const char *NGP_SkyGuardArm(IRenderer *pRenderer)
{
	char sz[8];
	DWORD n = GetEnvironmentVariableA("NGP_SKY_GUARD", sz, sizeof(sz));
	if (n && n < sizeof(sz) && sz[0] == '0')
		return "off (NGP_SKY_GUARD=0)";
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod)
		return "off: no XRenderD3D9.dll";
	int nTake = 0, nVis = 0;
	unsigned char *pTakeSite = NGP_SkyGFind(hMod, s_aTakeSig, sizeof(s_aTakeSig) / sizeof(s_aTakeSig[0]), &nTake);
	unsigned char *pVisSite = NGP_SkyGFind(hMod, s_aVisSig, sizeof(s_aVisSig) / sizeof(s_aVisSig[0]), &nVis);
	if (!pTakeSite || !pVisSite)
	{
		static char szWhy[96];
		_snprintf(szWhy, sizeof(szWhy), "off: EF_GetObject's overflow branch found %d / %d times (1 / 1 expected)", nTake, nVis);
		szWhy[sizeof(szWhy) - 1] = 0;
		return szWhy;
	}
	// the overflow's own object: a permanent one, never handed out again by the
	// renderer while it is not removed
	CCObject *pSink = pRenderer->EF_GetObject(false, -1);
	if (!pSink)
		return "off: EF_GetObject made no object";
	unsigned char *pTake = pTakeSite + NGP_SKYG_TAKE_AT;
	unsigned char *pVis = pVisSite + NGP_SKYG_VIS_AT;
	unsigned char *apLimit[2] = { pTakeSite + NGP_SKYG_LIMIT_AT, pVisSite + NGP_SKYG_LIMIT_AT };
	if (*(int *)apLimit[0] != 0x1000 || *(int *)apLimit[1] != 0x1000)
		return "off: EF_GetObject's limit is not 1000h";
	CCObject **ppVis = *(CCObject ***)((char *)pRenderer + NGP_SKYG_VISOBJECTS);
	if (!ppVis)
		return "off: no m_VisObjects";
	unsigned char aTake[5];
	aTake[0] = 0xBF;	// mov edi,imm32
	memcpy(aTake + 1, &pSink, 4);
	memcpy(s_aTakeOrig, pTake, 5);
	memcpy(s_aVisOrig, pVis, 2);
	unsigned short nSlot = NGP_SKYG_SLOT;
	int nLimit = NGP_SKYG_SLOT;
	ppVis[NGP_SKYG_SLOT] = pSink;	// before the renderer can hand the slot out
	s_pSink = pSink;
	s_pRend = pRenderer;
	if (!NGP_SkyGWrite(pTake, aTake, 5))
		return "off: the overflow branch could not be written";
	if (!NGP_SkyGWrite(pVis, &nSlot, 2))
	{
		NGP_SkyGWrite(pTake, s_aTakeOrig, 5);
		return "off: the overflow's m_VisId could not be written";
	}
	for (int i = 0; i < 2; i++)
	{
		s_apLimit[i] = apLimit[i];
		s_anLimitOrig[i] = *(int *)apLimit[i];
		NGP_SkyGWrite(apLimit[i], &nLimit, 4);
	}
	s_pTake = pTake;
	s_pVis = pVis;
	s_nState = 1;
	static char szOn[160];
	_snprintf(szOn, sizeof(szOn), "on: EF_GetObject's overflow (XRenderD3D9.dll+0x%X) hands out its own object in slot %d, the frame's objects stop at %d",
		(unsigned int)(pTake - (unsigned char *)hMod), NGP_SKYG_SLOT, NGP_SKYG_SLOT);
	szOn[sizeof(szOn) - 1] = 0;
	return szOn;
}

void NGP_SkyGuardTick(IRenderer *pRenderer, void (*pfnLog)(const char *, ...))
{
	if (s_nState == 1 && s_pRend)
	{
		// the slot keeps the overflow's object (the array could be made anew)
		CCObject **ppVis = *(CCObject ***)((char *)s_pRend + NGP_SKYG_VISOBJECTS);
		if (ppVis)
			ppVis[NGP_SKYG_SLOT] = (CCObject *)s_pSink;
		return;
	}
	if (s_nState >= 0 || !pRenderer || !pfnLog)
		return;
	s_nState = 0;
	pfnLog("[NGP] SKYGUARD %s", NGP_SkyGuardArm(pRenderer));
}

void NGP_SkyGuardShutdown()
{
	if (s_nState == 1)
	{
		if (s_pTake)
			NGP_SkyGWrite(s_pTake, s_aTakeOrig, 5);
		if (s_pVis)
			NGP_SkyGWrite(s_pVis, s_aVisOrig, 2);
		for (int i = 0; i < 2; i++)
			if (s_apLimit[i])
				NGP_SkyGWrite(s_apLimit[i], &s_anLimitOrig[i], 4);
	}
	s_pTake = NULL;
	s_pVis = NULL;
	s_apLimit[0] = s_apLimit[1] = NULL;
	s_pRend = NULL;
	s_nState = 0;
}

int NGP_SkyGuardState()
{
	return s_nState;
}
