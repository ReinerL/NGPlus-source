//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch: the renderer's default-pool textures after a
// failed Reset (CRYGAME_DLL_SPEC.md, section 34, "After a failed Reset";
// NGPDeviceWatchInt.h).
//
// CD3D9Renderer::InvalidateDeviceObjects (retail XRenderD3D9.dll) finds the
// default-pool textures of its texture list by asking each one: Get-
// SurfaceLevel(0) (GetCubeMapSurface for a cube map), the surface's GetDesc,
// Pool D3DPOOL_DEFAULT -> it releases the texture and marks it for restore.
// After a failed Reset a D3D9 device takes only Release, TestCooperativeLevel
// and Reset: GetSurfaceLevel answers D3DERR_INVALIDCALL without a surface,
// the renderer skips the texture, the texture stays alive, and every later
// Reset fails -- the device is lost for good (2026-10-14, a fullscreen focus
// flap: after the nested reset the 42 textures of the renderer's restore were
// alive in every Reset). The watch hooks those two methods in the vtables of
// the textures it tracks; a call that fails for that pool check (its return
// address) on a texture the watch saw created in D3DPOOL_DEFAULT gets a
// stand-in surface whose GetDesc reports D3DPOOL_DEFAULT. The renderer then
// releases the texture (Release is valid after a failed Reset) and marks it
// for restore, and the next Reset works. Every other call, and a texture the
// watch did not see created in the default pool, gets the real result.
// NGP_RESET_STANDIN=0 in the environment passes the failure on (vanilla),
// for comparisons.
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <d3d9.h>
#include "NGPDeviceWatchInt.h"

extern "C" void *_ReturnAddress(void);
#pragma intrinsic(_ReturnAddress)

// The pool check in InvalidateDeviceObjects' texture loop, from the load of
// the texture to the test of the pool (esi: the texture entry, ebx: 0):
//   mov edi,[esi+18h] / mov eax,[edi] / lea ecx,[esp+10h] / push ecx /
//   push ebx / push edi / call [eax+48h] (GetSurfaceLevel) / jmp +11h /
//   mov ebp,[esi+18h] / mov edx,[ebp+0] / lea eax,[esp+10h] / push eax /
//   push ebx / push ebx / push ebp / call [edx+48h] (GetCubeMapSurface) /
//   mov eax,[esp+10h] / cmp eax,ebx / je +44h / mov ecx,[eax] /
//   lea edx,[esp+1Ch] / push edx / push eax / call [ecx+30h] (GetDesc) /
//   mov eax,[esp+10h] / cmp eax,ebx / je +0Ah / mov ecx,[eax] / push eax /
//   call [ecx+8] (Release) / mov [esp+10h],ebx / cmp [esp+28h],ebx (Pool) /
//   jne +21h
static const unsigned char s_aPoolCheck[] = {
	0x8B, 0x7E, 0x18, 0x8B, 0x07, 0x8D, 0x4C, 0x24, 0x10, 0x51, 0x53, 0x57, 0xFF, 0x50, 0x48,
	0xEB, 0x11, 0x8B, 0x6E, 0x18, 0x8B, 0x55, 0x00, 0x8D, 0x44, 0x24, 0x10, 0x50, 0x53, 0x53,
	0x55, 0xFF, 0x52, 0x48, 0x8B, 0x44, 0x24, 0x10, 0x3B, 0xC3, 0x74, 0x44, 0x8B, 0x08, 0x8D,
	0x54, 0x24, 0x1C, 0x52, 0x50, 0xFF, 0x51, 0x30, 0x8B, 0x44, 0x24, 0x10, 0x3B, 0xC3, 0x74,
	0x0A, 0x8B, 0x08, 0x50, 0xFF, 0x51, 0x08, 0x89, 0x5C, 0x24, 0x10, 0x39, 0x5C, 0x24, 0x28,
	0x75, 0x21 };
#define NGP_POOLCHECK_TEX_RET		0x0F	// return address of the GetSurfaceLevel call
#define NGP_POOLCHECK_CUBE_RET		0x22	// return address of the GetCubeMapSurface call
#define NGP_POOLCHECK_MAX_OFFSET	0x400	// the check lies this close after InvalidateDeviceObjects' start

static void *s_pTexCheckRet = NULL;    // NULL: not armed
static void *s_pCubeCheckRet = NULL;
static bool s_bStandIn = false;        // false: failures passed on (NGP_RESET_STANDIN=0)
static bool s_bUnhooked = false;
static int s_nStandIns = 0;            // stand-ins handed out
static int s_nPassedOn = 0;            // failed pool checks on tracked textures passed on
static int s_nUntracked = 0;           // failed pool checks on textures not tracked as default-pool

//////////////////////////////////////////////////////////////////////
// The stand-in surface: GetDesc reports the default pool, Release does
// nothing. The renderer calls only those two on it; every other method
// fails without touching anything.

static D3DSURFACE_DESC s_StandInDesc;

static HRESULT STDMETHODCALLTYPE NGP_SI_QueryInterface(IDirect3DSurface9 *, REFIID, void **ppv)
{
	if (ppv)
		*ppv = NULL;
	return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE NGP_SI_AddRef(IDirect3DSurface9 *) { return 1; }
static ULONG STDMETHODCALLTYPE NGP_SI_Release(IDirect3DSurface9 *) { return 0; }
static HRESULT STDMETHODCALLTYPE NGP_SI_GetDevice(IDirect3DSurface9 *, IDirect3DDevice9 **pp)
{
	if (pp)
		*pp = NULL;
	return D3DERR_INVALIDCALL;
}
static HRESULT STDMETHODCALLTYPE NGP_SI_SetPrivateData(IDirect3DSurface9 *, REFGUID, CONST void *, DWORD, DWORD)
{
	return D3DERR_INVALIDCALL;
}
static HRESULT STDMETHODCALLTYPE NGP_SI_GetPrivateData(IDirect3DSurface9 *, REFGUID, void *, DWORD *)
{
	return D3DERR_INVALIDCALL;
}
static HRESULT STDMETHODCALLTYPE NGP_SI_FreePrivateData(IDirect3DSurface9 *, REFGUID) { return D3DERR_INVALIDCALL; }
static DWORD STDMETHODCALLTYPE NGP_SI_SetPriority(IDirect3DSurface9 *, DWORD) { return 0; }
static DWORD STDMETHODCALLTYPE NGP_SI_GetPriority(IDirect3DSurface9 *) { return 0; }
static void STDMETHODCALLTYPE NGP_SI_PreLoad(IDirect3DSurface9 *) {}
static D3DRESOURCETYPE STDMETHODCALLTYPE NGP_SI_GetType(IDirect3DSurface9 *) { return D3DRTYPE_SURFACE; }
static HRESULT STDMETHODCALLTYPE NGP_SI_GetContainer(IDirect3DSurface9 *, REFIID, void **pp)
{
	if (pp)
		*pp = NULL;
	return D3DERR_INVALIDCALL;
}
static HRESULT STDMETHODCALLTYPE NGP_SI_GetDesc(IDirect3DSurface9 *, D3DSURFACE_DESC *pDesc)
{
	if (!pDesc)
		return D3DERR_INVALIDCALL;
	*pDesc = s_StandInDesc;
	return D3D_OK;
}
static HRESULT STDMETHODCALLTYPE NGP_SI_LockRect(IDirect3DSurface9 *, D3DLOCKED_RECT *, CONST RECT *, DWORD)
{
	return D3DERR_INVALIDCALL;
}
static HRESULT STDMETHODCALLTYPE NGP_SI_UnlockRect(IDirect3DSurface9 *) { return D3DERR_INVALIDCALL; }
static HRESULT STDMETHODCALLTYPE NGP_SI_GetDC(IDirect3DSurface9 *, HDC *phDC)
{
	if (phDC)
		*phDC = NULL;
	return D3DERR_INVALIDCALL;
}
static HRESULT STDMETHODCALLTYPE NGP_SI_ReleaseDC(IDirect3DSurface9 *, HDC) { return D3DERR_INVALIDCALL; }

static IDirect3DSurface9Vtbl s_StandInVtbl;
static IDirect3DSurface9 s_StandIn;

static void NGP_StandInInit()
{
	s_StandInVtbl.QueryInterface = NGP_SI_QueryInterface;
	s_StandInVtbl.AddRef = NGP_SI_AddRef;
	s_StandInVtbl.Release = NGP_SI_Release;
	s_StandInVtbl.GetDevice = NGP_SI_GetDevice;
	s_StandInVtbl.SetPrivateData = NGP_SI_SetPrivateData;
	s_StandInVtbl.GetPrivateData = NGP_SI_GetPrivateData;
	s_StandInVtbl.FreePrivateData = NGP_SI_FreePrivateData;
	s_StandInVtbl.SetPriority = NGP_SI_SetPriority;
	s_StandInVtbl.GetPriority = NGP_SI_GetPriority;
	s_StandInVtbl.PreLoad = NGP_SI_PreLoad;
	s_StandInVtbl.GetType = NGP_SI_GetType;
	s_StandInVtbl.GetContainer = NGP_SI_GetContainer;
	s_StandInVtbl.GetDesc = NGP_SI_GetDesc;
	s_StandInVtbl.LockRect = NGP_SI_LockRect;
	s_StandInVtbl.UnlockRect = NGP_SI_UnlockRect;
	s_StandInVtbl.GetDC = NGP_SI_GetDC;
	s_StandInVtbl.ReleaseDC = NGP_SI_ReleaseDC;
	s_StandIn.lpVtbl = &s_StandInVtbl;
}

//////////////////////////////////////////////////////////////////////
// A failed pool check

// While the device stays lost the renderer releases its objects again in
// every WaitForDevice loop, hundreds of pool checks each time: the first five
// lines, then one at each power of ten from 1000.
static bool NGP_PoolLogDue(int n)
{
	if (n <= 5)
		return true;
	if (n < 1000)
		return false;
	while (n >= 10 && (n % 10) == 0)
		n /= 10;
	return n == 1;
}

static const char *NGP_TexTypeName(int nType)
{
	return nType == NGP_RES_CUBETEX ? "cube texture" : "texture";
}

static HRESULT NGP_PoolCheckFailed(void *pTex, int nType, HRESULT hr, IDirect3DSurface9 **ppSurf)
{
	unsigned int nInfo = 0;
	if (!ppSurf)
		return hr;
	if (!NGP_ResTrackedAs(pTex, nType, &nInfo))
	{
		// made before the watch armed, or not in the default pool: the pool
		// is not known, so the renderer's own answer stands
		if (NGP_PoolLogDue(++s_nUntracked))
			NGP_WatchLog("pool check of %s %p failed (%s); not tracked as a default-pool %s: left to the renderer "
				"(%d so far)", NGP_TexTypeName(nType), pTex, NGP_HrName(hr), NGP_TexTypeName(nType), s_nUntracked);
		return hr;
	}
	if (!s_bStandIn)
	{
		if (NGP_PoolLogDue(++s_nPassedOn))
			NGP_WatchLog("pool check of default-pool %s %p (%ux%u) failed (%s): passed on (NGP_RESET_STANDIN=0), "
				"the renderer keeps it alive (%d so far)", NGP_TexTypeName(nType), pTex, nInfo >> 16, nInfo & 0xFFFF,
				NGP_HrName(hr), s_nPassedOn);
		return hr;
	}
	memset(&s_StandInDesc, 0, sizeof(s_StandInDesc));
	s_StandInDesc.Format = D3DFMT_UNKNOWN;
	s_StandInDesc.Type = D3DRTYPE_SURFACE;
	s_StandInDesc.Pool = D3DPOOL_DEFAULT;
	s_StandInDesc.Width = nInfo >> 16;
	s_StandInDesc.Height = nInfo & 0xFFFF;
	*ppSurf = &s_StandIn;
	s_nStandIns++;
	if (s_nStandIns <= 5 || (s_nStandIns % 100) == 0)
		NGP_WatchLog("pool check of default-pool %s %p (%ux%u) failed (%s, the device's last Reset failed): "
			"InvalidateDeviceObjects gets a stand-in surface with D3DPOOL_DEFAULT and releases it (%d so far)",
			NGP_TexTypeName(nType), pTex, nInfo >> 16, nInfo & 0xFFFF, NGP_HrName(hr), s_nStandIns);
	return D3D_OK;
}

//////////////////////////////////////////////////////////////////////
// Hooks: one per method, the original looked up by the object's vtable.

typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_GETSURFACELEVEL)(IDirect3DTexture9 *, UINT, IDirect3DSurface9 **);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_GETCUBEMAPSURFACE)(IDirect3DCubeTexture9 *, D3DCUBEMAP_FACES, UINT,
	IDirect3DSurface9 **);

struct NGP_PoolHook { void **pVtbl; void *pfnOrig; bool bPatched; };
#define NGP_POOL_HOOKS 8
static NGP_PoolHook s_aTexHook[NGP_POOL_HOOKS];
static LONG s_nTexHook = 0;
static NGP_PoolHook s_aCubeHook[NGP_POOL_HOOKS];
static LONG s_nCubeHook = 0;
static CRITICAL_SECTION s_csPoolHook;  // registering a vtable (initialised when armed)

static void *NGP_FindPoolOrig(const NGP_PoolHook *aHook, LONG nHook, void **pVtbl)
{
	for (int i = 0; i < nHook; i++)
		if (aHook[i].pVtbl == pVtbl)
			return aHook[i].pfnOrig;
	return NULL;
}

// The original for a call through a vtable that is not registered (a copy of
// a patched vtable made by another layer): d3d9's method of the first one,
// rather than failing every call.
static void *NGP_PoolOrigFor(const NGP_PoolHook *aHook, LONG nHook, void **pVtbl)
{
	void *pfn = NGP_FindPoolOrig(aHook, nHook, pVtbl);
	return (pfn || !nHook) ? pfn : aHook[0].pfnOrig;
}

static HRESULT STDMETHODCALLTYPE NGP_HookGetSurfaceLevel(IDirect3DTexture9 *pTex, UINT nLevel, IDirect3DSurface9 **ppSurf)
{
	NGP_PFN_GETSURFACELEVEL pfn = (NGP_PFN_GETSURFACELEVEL)NGP_PoolOrigFor(s_aTexHook, s_nTexHook,
		(void **)pTex->lpVtbl);
	if (!pfn)
		return D3DERR_INVALIDCALL;  // cannot happen: only patched vtables point here
	HRESULT hr = pfn(pTex, nLevel, ppSurf);
	if (FAILED(hr) && _ReturnAddress() == s_pTexCheckRet)
		hr = NGP_PoolCheckFailed(pTex, NGP_RES_TEXTURE, hr, ppSurf);
	return hr;  // another caller (or another hook above ours): the real result
}

static HRESULT STDMETHODCALLTYPE NGP_HookGetCubeMapSurface(IDirect3DCubeTexture9 *pTex, D3DCUBEMAP_FACES eFace,
	UINT nLevel, IDirect3DSurface9 **ppSurf)
{
	NGP_PFN_GETCUBEMAPSURFACE pfn = (NGP_PFN_GETCUBEMAPSURFACE)NGP_PoolOrigFor(s_aCubeHook, s_nCubeHook,
		(void **)pTex->lpVtbl);
	if (!pfn)
		return D3DERR_INVALIDCALL;
	HRESULT hr = pfn(pTex, eFace, nLevel, ppSurf);
	if (FAILED(hr) && _ReturnAddress() == s_pCubeCheckRet)
		hr = NGP_PoolCheckFailed(pTex, NGP_RES_CUBETEX, hr, ppSurf);
	return hr;
}

void NGP_PoolCheckHookOf(void *pTex, int nType)
{
	if (!pTex || !s_pTexCheckRet || s_bUnhooked)
		return;
	NGP_PoolHook *aHook;
	LONG *pnHook;
	int nSlot;
	void *pHook;
	if (nType == NGP_RES_TEXTURE)
	{
		aHook = s_aTexHook;
		pnHook = &s_nTexHook;
		nSlot = NGP_SLOT(IDirect3DTexture9Vtbl, GetSurfaceLevel);
		pHook = (void *)NGP_HookGetSurfaceLevel;
	}
	else if (nType == NGP_RES_CUBETEX)
	{
		aHook = s_aCubeHook;
		pnHook = &s_nCubeHook;
		nSlot = NGP_SLOT(IDirect3DCubeTexture9Vtbl, GetCubeMapSurface);
		pHook = (void *)NGP_HookGetCubeMapSurface;
	}
	else
		return;
	void **pVtbl = *(void ***)pTex;
	if (NGP_FindPoolOrig(aHook, *pnHook, pVtbl))
		return;
	const char *pszResult = NULL;
	EnterCriticalSection(&s_csPoolHook);
	if (!s_bUnhooked && !NGP_FindPoolOrig(aHook, *pnHook, pVtbl))
	{
		if (*pnHook >= NGP_POOL_HOOKS)
			pszResult = "not hooked: no room for another vtable (the renderer's own answer stands for it)";
		else if (pVtbl[nSlot] == pHook)
			pszResult = "not hooked: a copy of a hooked vtable";
		else
		{
			NGP_PoolHook &h = aHook[*pnHook];
			h.pVtbl = pVtbl;
			h.pfnOrig = pVtbl[nSlot];
			h.bPatched = false;
			InterlockedIncrement(pnHook);  // registered before the slot points to the hook
			h.bPatched = NGP_PatchSlot(&pVtbl[nSlot], pHook);
			pszResult = h.bPatched ? "hooked" : "not hooked: the slot could not be written";
		}
	}
	LeaveCriticalSection(&s_csPoolHook);
	if (pszResult)
	{
		char szVtbl[96];
		NGP_AddrName(pVtbl, szVtbl, sizeof(szVtbl));
		NGP_WatchLog("pool check: %s vtable %s %s", NGP_TexTypeName(nType), szVtbl, pszResult);
	}
}

//////////////////////////////////////////////////////////////////////
// Arming, shutdown, counters

const char *NGP_PoolCheckArm(void *pInvalidate)
{
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod || !pInvalidate)
		return "off: no InvalidateDeviceObjects";
	if (s_pTexCheckRet)
		return "on (already)";
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	const int nSig = sizeof(s_aPoolCheck);
	const unsigned char *pFound = NULL;
	int nFound = 0;
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
			continue;
		const unsigned char *p = (const unsigned char *)hMod + pSec->VirtualAddress;
		const unsigned char *pEnd = p + pSec->Misc.VirtualSize - nSig;
		for (; p < pEnd; p++)
		{
			if (p[0] == s_aPoolCheck[0] && !memcmp(p, s_aPoolCheck, nSig))
			{
				pFound = p;
				nFound++;
			}
		}
	}
	if (nFound != 1)
		return nFound ? "off: the pool check found more than once" : "off: the pool check not found";
	if (pFound < (const unsigned char *)pInvalidate || pFound >= (const unsigned char *)pInvalidate + NGP_POOLCHECK_MAX_OFFSET)
		return "off: the pool check is not in InvalidateDeviceObjects";
	NGP_StandInInit();
	InitializeCriticalSection(&s_csPoolHook);
	char sz[8];
	DWORD n = GetEnvironmentVariableA("NGP_RESET_STANDIN", sz, sizeof(sz));
	s_bStandIn = !(n && n < sizeof(sz) && sz[0] == '0');
	s_pTexCheckRet = (void *)(pFound + NGP_POOLCHECK_TEX_RET);
	s_pCubeCheckRet = (void *)(pFound + NGP_POOLCHECK_CUBE_RET);
	return s_bStandIn ? "on" : "counting only (NGP_RESET_STANDIN=0): failed pool checks get the real result";
}

// Puts one hook table's originals back; a slot that holds another hook now
// counts as left (CryGame must stay loaded).
static void NGP_PoolUnhookTable(NGP_PoolHook *aHook, LONG nHook, int nSlot, void *pHook, int *pnRestored,
	int *pnLeft)
{
	// the vtables are d3d9.dll's own: still mapped
	for (int i = 0; i < nHook; i++)
	{
		if (!aHook[i].bPatched)
			continue;
		void **ppSlot = &aHook[i].pVtbl[nSlot];
		if (*ppSlot == pHook && NGP_PatchSlot(ppSlot, aHook[i].pfnOrig))
			(*pnRestored)++;
		else
			(*pnLeft)++;
	}
}

int NGP_PoolCheckUnhook(int *pnLeft)
{
	int nRestored = 0, nLeft = 0;
	bool bArmed = s_pTexCheckRet != NULL;  // the lock exists once armed
	if (bArmed)
		EnterCriticalSection(&s_csPoolHook);
	s_bUnhooked = true;
	NGP_PoolUnhookTable(s_aTexHook, s_nTexHook, NGP_SLOT(IDirect3DTexture9Vtbl, GetSurfaceLevel),
		(void *)NGP_HookGetSurfaceLevel, &nRestored, &nLeft);
	NGP_PoolUnhookTable(s_aCubeHook, s_nCubeHook, NGP_SLOT(IDirect3DCubeTexture9Vtbl, GetCubeMapSurface),
		(void *)NGP_HookGetCubeMapSurface, &nRestored, &nLeft);
	if (bArmed)
		LeaveCriticalSection(&s_csPoolHook);
	if (pnLeft)
		*pnLeft = nLeft;
	return nRestored;
}

int NGP_PoolCheckState()
{
	if (!s_pTexCheckRet)
		return -1;
	return s_bStandIn ? 1 : 0;
}

void NGP_PoolCheckCounts(int *pnStandIns, int *pnPassedOn)
{
	*pnStandIns = s_nStandIns;
	*pnPassedOn = s_nPassedOn;
}
