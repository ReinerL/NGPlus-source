//////////////////////////////////////////////////////////////////////
// [NGP] The render items of characters checked before EF_ObjectChange. See
// NGPRenderItemCheck.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <IRenderer.h>
#include <IShader.h>
#include "NGPRenderItemCheck.h"
#include "NGPDeviceWatch.h"

void NGP_WatchLog(const char *pszFmt, ...);  // NGPDeviceWatchUtil.cpp: "[NGP] D3DWATCH ..."

// EF_PipeLine's call of EF_ObjectChange (retail XRenderD3D9.dll):
//   mov edx,[esp+18h] / mov eax,[esp+24h] / push edx / push ebp / push eax /
//   push esi / mov ecx,edi / call EF_ObjectChange (rel32) / test al,al / je +42h
// 0x100: any byte.
static const short s_aCallSig[] = {
	0x8B, 0x54, 0x24, 0x18, 0x8B, 0x44, 0x24, 0x24, 0x52, 0x55, 0x50, 0x56, 0x8B, 0xCF,
	0xE8, 0x100, 0x100, 0x100, 0x100, 0x84, 0xC0, 0x74, 0x42 };
#define NGP_ITEM_CALL_AT	14	// the E8 in s_aCallSig

// EF_ObjectChange's head: its frame, `mov esi,ecx`, the object from
// m_RP.m_VisObjects (+21E0h) by nObject, the FOB_NEAREST test.
static const short s_aHeadSig[] = {
	0x6A, 0xFF, 0x68, 0x100, 0x100, 0x100, 0x100, 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00, 0x50,
	0x64, 0x89, 0x25, 0x00, 0x00, 0x00, 0x00, 0x81, 0xEC, 0x44, 0x02, 0x00, 0x00, 0x53, 0x55, 0x56,
	0x8B, 0xF1, 0x8B, 0x8C, 0x24, 0x68, 0x02, 0x00, 0x00, 0x8B, 0x86, 0xE0, 0x21, 0x00, 0x00,
	0x8B, 0x1C, 0x88, 0x8B, 0x4B, 0x0C, 0xF6, 0xC1, 0x04 };

// The field reads of its skinning branch the check repeats.
struct NGP_ItemField
{
	int nAt;                 // from the head
	unsigned char a[6];
};
static const NGP_ItemField s_aField[] =
{
	{ 0x17C, { 0x39, 0xAB, 0xF4, 0x00, 0x00, 0x00 } },  // cmp [ebx+0F4h],ebp: obj->m_pCharInstance
	{ 0x21A, { 0x8B, 0x83, 0xA4, 0x00, 0x00, 0x00 } },  // mov eax,[ebx+0A4h]: pRE->m_pBuffer
	{ 0x233, { 0x8B, 0x80, 0x88, 0x00, 0x00, 0x00 } },  // mov eax,[eax+88h]: m_pBuffer->m_pMats
	{ 0x2DA, { 0x81, 0xC7, 0xBC, 0x00, 0x00, 0x00 } },  // add edi,0BCh: sizeof(CMatInfo)
};
#define NGP_ITEM_VISOBJECTS	0x21E0	// CCObject **m_RP.m_VisObjects
#define NGP_ITEM_CHARINST	0xF4	// CCObject::m_pCharInstance
#define NGP_ITEM_TYPE		0x04	// CRendElement::m_Type
#define NGP_ITEM_BUFFER		0xA4	// CREOcLeaf::m_pBuffer
#define NGP_ITEM_MATS		0x88	// CLeafBuffer::m_pMats: list2<CMatInfo> { elements, count }
#define NGP_ITEM_MAT_SIZE	0xBC	// sizeof(CMatInfo)
#define NGP_ITEM_MAT_SHADER	0xA0	// CMatInfo::shaderItem.m_pShader
#define NGP_ITEM_MAT_RE		0xA8	// CMatInfo::pRE
#define NGP_ITEM_MAX_MATS	1024

// thiscall EF_ObjectChange(Shader, Res, nObject, pRE), callee pops 16: a
// __fastcall pointer is call-compatible (ecx = this, edx unused)
typedef bool (__fastcall *NGP_PFN_OBJCHANGE)(void *pThis, void *pEdx, void *pShader, void *pRes, int nObject, void *pRE);
static NGP_PFN_OBJCHANGE s_pfnObjectChange = NULL;
static unsigned char *s_pCall = NULL;   // the patched call (E8 rel32); NULL: not patched
static int s_nOrigRel = 0;
static void *s_pOcLeafVtbl = NULL;
static int s_nOcLeafType = -1;
static int s_nState = -1;
static int s_nBad = 0;
static void * volatile s_pSink = NULL;  // the reads the check makes stay
static const unsigned char *s_pRendBase = NULL, *s_pRendEnd = NULL;  // XRenderD3D9.dll's image

// True for a pointer into the renderer's image (a vtable of its classes).
static bool NGP_ItemInRenderer(const void *p)
{
	return (const unsigned char *)p >= s_pRendBase && (const unsigned char *)p < s_pRendEnd;
}

static bool NGP_ItemMatch(const unsigned char *p, const short *pSig, int nSig)
{
	for (int i = 0; i < nSig; i++)
		if (pSig[i] != 0x100 && p[i] != (unsigned char)pSig[i])
			return false;
	return true;
}

// The one place matching s_aCallSig in the renderer's code, or NULL.
static unsigned char *NGP_ItemFindCall(HMODULE hMod, int *pnFound)
{
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	const int nSig = sizeof(s_aCallSig) / sizeof(s_aCallSig[0]);
	unsigned char *pFound = NULL;
	*pnFound = 0;
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
			continue;
		unsigned char *p = (unsigned char *)hMod + pSec->VirtualAddress;
		unsigned char *pEnd = p + pSec->Misc.VirtualSize - nSig;
		for (; p < pEnd; p++)
		{
			if (p[0] == 0x8B && NGP_ItemMatch(p, s_aCallSig, nSig))
			{
				pFound = p;
				(*pnFound)++;
			}
		}
	}
	return *pnFound == 1 ? pFound : NULL;
}

// NULL when the item is fine or EF_ObjectChange does not take its element
// as a CREOcLeaf (no character instance on its object); else the reason.
static const char *NGP_ItemProblem(void *pRend, int nObject, void *pRE, void **ppObj, void **ppChar)
{
	__try
	{
		char **ppVis = *(char ***)((char *)pRend + NGP_ITEM_VISOBJECTS);
		char *pObj = ppVis[nObject];
		*ppObj = pObj;
		if (!pObj)
			return NULL;
		void *pChar = *(void **)(pObj + NGP_ITEM_CHARINST);
		*ppChar = pChar;
		if (!pChar)
			return NULL;
		if (!pRE)
			return "no render element";
		// EF_ObjectChange skins only when the element's m_pBuffer is set: an
		// element of another type with nothing there passes untouched
		char *pLB = *(char **)((char *)pRE + NGP_ITEM_BUFFER);
		if (!pLB)
			return NULL;
		if (*(void **)pRE != s_pOcLeafVtbl || *(int *)((char *)pRE + NGP_ITEM_TYPE) != s_nOcLeafType)
			return "the render element is no CREOcLeaf";
		// the leaf buffer and the shaders EF_ObjectChange calls virtually
		if (!NGP_ItemInRenderer(*(void **)pLB))
			return "its leaf buffer is no CLeafBuffer";
		char *pMats = *(char **)(pLB + NGP_ITEM_MATS);
		if (!pMats)
			return NULL;
		char *pElems = *(char **)pMats;
		int nCount = *(int *)(pMats + 4);
		if (nCount < 0 || nCount > NGP_ITEM_MAX_MATS)
			return "its leaf buffer's material list is broken";
		for (int i = 0; i < nCount; i++)
		{
			char *pMat = pElems + i * NGP_ITEM_MAT_SIZE;
			void *pShader = *(void **)(pMat + NGP_ITEM_MAT_SHADER);
			if (*(void **)(pMat + NGP_ITEM_MAT_RE) && pShader && !NGP_ItemInRenderer(*(void **)pShader))
				return "a material's shader is no renderer shader";
		}
		return NULL;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return "unreadable memory";
	}
}

static void NGP_ItemDwords(void *p, unsigned int *a, int n)
{
	for (int i = 0; i < n; i++)
		a[i] = 0;
	if (!p)
		return;
	__try
	{
		for (int i = 0; i < n; i++)
			a[i] = ((unsigned int *)p)[i];
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
}

static void NGP_ItemSkipped(const char *pszWhy, int nObject, void *pRE, void *pObj, void *pChar)
{
	s_nBad++;
	if (s_nBad > 10 && (s_nBad % 100) != 0)
		return;
	unsigned int a[4];
	NGP_ItemDwords(pRE, a, 4);
	unsigned int nBuf = 0;
	NGP_ItemDwords(pRE ? (char *)pRE + NGP_ITEM_BUFFER : NULL, &nBuf, 1);
	NGP_DeviceWatchStats stats;
	NGP_DeviceWatchGetStats(&stats);
	NGP_WatchLog("render item skipped: %s (element %p: %08x %08x %08x %08x, m_pBuffer %08x; object %d %p, "
		"character %p; %d skipped so far, %d Resets so far, the last from %s)", pszWhy, pRE, a[0], a[1], a[2], a[3],
		nBuf, nObject, pObj, pChar, s_nBad, stats.nResets,
		stats.pszLastResetFrom && stats.pszLastResetFrom[0] ? stats.pszLastResetFrom : "none");
}

static bool __fastcall NGP_ObjectChangeChecked(void *pRend, void *pEdx, void *pShader, void *pRes, int nObject, void *pRE)
{
	if (nObject > 0)
	{
		void *pObj = NULL, *pChar = NULL;
		const char *pszWhy = NGP_ItemProblem(pRend, nObject, pRE, &pObj, &pChar);
		if (pszWhy)
		{
			NGP_ItemSkipped(pszWhy, nObject, pRE, pObj, pChar);
			return false;  // EF_PipeLine ignores the item
		}
	}
	return s_pfnObjectChange(pRend, NULL, pShader, pRes, nObject, pRE);
}

static bool NGP_ItemPatchRel32(unsigned char *pCall, int nRel)
{
	DWORD nOld;
	if (!VirtualProtect(pCall + 1, sizeof(int), PAGE_EXECUTE_READWRITE, &nOld))
		return false;
	memcpy(pCall + 1, &nRel, sizeof(int));
	VirtualProtect(pCall + 1, sizeof(int), nOld, &nOld);
	FlushInstructionCache(GetCurrentProcess(), pCall, 5);
	return true;
}

static const char *NGP_RenderItemCheckArm(IRenderer *pRenderer)
{
	char sz[8];
	DWORD n = GetEnvironmentVariableA("NGP_RENDER_ITEM_CHECK", sz, sizeof(sz));
	s_nState = 0;
	if (n && n < sizeof(sz) && sz[0] == '0')
		return "off (NGP_RENDER_ITEM_CHECK=0)";
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod)
		return "off: no XRenderD3D9.dll";
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	s_pRendBase = (const unsigned char *)hMod;
	s_pRendEnd = s_pRendBase + pNt->OptionalHeader.SizeOfImage;
	int nFound = 0;
	unsigned char *pSite = NGP_ItemFindCall(hMod, &nFound);
	if (!pSite)
		return nFound ? "off: EF_PipeLine's call of EF_ObjectChange found more than once"
			: "off: EF_PipeLine's call of EF_ObjectChange not found";
	unsigned char *pCall = pSite + NGP_ITEM_CALL_AT;
	int nRel = *(int *)(pCall + 1);
	unsigned char *pTarget = pCall + 5 + nRel;
	if (!NGP_ItemMatch(pTarget, s_aHeadSig, sizeof(s_aHeadSig) / sizeof(s_aHeadSig[0])))
		return "off: the call does not go to EF_ObjectChange";
	for (int i = 0; i < (int)(sizeof(s_aField) / sizeof(s_aField[0])); i++)
		if (memcmp(pTarget + s_aField[i].nAt, s_aField[i].a, sizeof(s_aField[i].a)))
			return "off: EF_ObjectChange reads other fields than the check knows";
	// the CREOcLeaf vtable and type, from one the renderer makes
	CRendElement *pRE = pRenderer->EF_CreateRE(eDATA_OcLeaf);
	if (!pRE)
		return "off: EF_CreateRE(eDATA_OcLeaf) made nothing";
	s_pOcLeafVtbl = *(void **)pRE;
	s_nOcLeafType = *(int *)((char *)pRE + NGP_ITEM_TYPE);
	pRE->Release();
	if (s_nOcLeafType != eDATA_OcLeaf)
		return "off: the CREOcLeaf's type is not where the check reads it";
	s_pfnObjectChange = (NGP_PFN_OBJCHANGE)pTarget;
	int nNewRel = (int)((unsigned int)NGP_ObjectChangeChecked - ((unsigned int)pCall + 5));
	if (!NGP_ItemPatchRel32(pCall, nNewRel))
		return "off: the call could not be patched";
	s_pCall = pCall;
	s_nOrigRel = nRel;
	s_nState = 1;
	return "on (EF_PipeLine's call of EF_ObjectChange)";
}

void NGP_RenderItemCheckTick(IRenderer *pRenderer)
{
	if (s_nState >= 0 || !pRenderer)
		return;
	if (NGP_DeviceWatchReady() < 0)
		return;  // the watch is not armed: not the retail D3D9 renderer, or no frame yet
	NGP_WatchLog("render item check %s", NGP_RenderItemCheckArm(pRenderer));
}

// Keeps CryGame.dll loaded to the end of the process: a reference of our own.
static void NGP_ItemPinCryGame()
{
	MEMORY_BASIC_INFORMATION mbi;
	char szPath[MAX_PATH];
	if (VirtualQuery((void *)NGP_ItemPinCryGame, &mbi, sizeof(mbi))
		&& GetModuleFileNameA((HMODULE)mbi.AllocationBase, szPath, sizeof(szPath)))
		LoadLibraryA(szPath);
}

// The call back to EF_ObjectChange; when it no longer holds our rel32 (another
// patch on top) or cannot be written, CryGame.dll stays loaded instead, so the
// call never leads into an unloaded module.
void NGP_RenderItemCheckShutdown()
{
	if (s_pCall)
	{
		int nOurs = (int)((unsigned int)NGP_ObjectChangeChecked - ((unsigned int)s_pCall + 5));
		bool bBack = *(int *)(s_pCall + 1) == nOurs && NGP_ItemPatchRel32(s_pCall, s_nOrigRel);
		if (!bBack)
		{
			NGP_ItemPinCryGame();
			NGP_WatchLog("render item check: EF_PipeLine's call could not be put back; CryGame.dll stays loaded to the end");
		}
		s_pCall = NULL;
	}
	if (s_nState > 0)
		s_nState = 0;
}

int NGP_RenderItemCheckState()
{
	return s_nState;
}

int NGP_RenderItemBad()
{
	return s_nBad;
}
