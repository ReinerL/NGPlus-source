//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch: the device and window state at a Reset, logged
// when the Reset fails (NGPDeviceWatchInt.h). It answers what the tracking
// of default-pool resources cannot: resources made before the watch armed,
// references to the swap chain's own surfaces, the presentation parameters
// against the window and the adapter's monitor.
//
// Collected before every Reset (a few per session) and kept until the
// result is known: after a failed Reset only Release, TestCooperativeLevel
// and Reset are valid calls on the device.
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <d3d9.h>
#include "NGPDeviceWatchInt.h"

#define NGP_DIAG_LINES 48
#define NGP_DIAG_LINE 240
static char s_aDiag[NGP_DIAG_LINES][NGP_DIAG_LINE];
static int s_nDiag = 0;

static void NGP_DiagAdd(const char *pszFmt, ...)
{
	if (s_nDiag >= NGP_DIAG_LINES)
		return;
	va_list args;
	va_start(args, pszFmt);
	_vsnprintf(s_aDiag[s_nDiag], NGP_DIAG_LINE - 1, pszFmt, args);
	va_end(args);
	s_aDiag[s_nDiag][NGP_DIAG_LINE - 1] = 0;
	s_nDiag++;
}

static void NGP_DiagMonitor(HMONITOR hMon, char *pszOut, int nSize)
{
	MONITORINFOEXA mi;
	memset(&mi, 0, sizeof(mi));
	mi.cbSize = sizeof(mi);
	if (hMon && GetMonitorInfoA(hMon, (MONITORINFO *)&mi))
		_snprintf(pszOut, nSize - 1, "%s (%dx%d at %d,%d)", mi.szDevice, mi.rcMonitor.right - mi.rcMonitor.left,
			mi.rcMonitor.bottom - mi.rcMonitor.top, mi.rcMonitor.left, mi.rcMonitor.top);
	else
		_snprintf(pszOut, nSize - 1, "no monitor");
	pszOut[nSize - 1] = 0;
}

static void NGP_DiagWindow(IDirect3DDevice9 *pDev, const D3DPRESENT_PARAMETERS *pPP)
{
	D3DDEVICE_CREATION_PARAMETERS cp;
	memset(&cp, 0, sizeof(cp));
	IDirect3DDevice9_GetCreationParameters(pDev, &cp);
	if (pPP)
		NGP_DiagAdd("  present parameters: %ux%u format %u, %u back buffer(s), multisample %u/%u, swap effect %u, "
			"window %p, %s, auto depth %u format %u, flags 0x%X, refresh %u, interval 0x%X",
			pPP->BackBufferWidth, pPP->BackBufferHeight, (unsigned int)pPP->BackBufferFormat, pPP->BackBufferCount,
			(unsigned int)pPP->MultiSampleType, pPP->MultiSampleQuality, (unsigned int)pPP->SwapEffect,
			pPP->hDeviceWindow, pPP->Windowed ? "windowed" : "fullscreen", pPP->EnableAutoDepthStencil,
			(unsigned int)pPP->AutoDepthStencilFormat, pPP->Flags, pPP->FullScreen_RefreshRateInHz,
			pPP->PresentationInterval);
	HWND hWnd = (pPP && pPP->hDeviceWindow) ? pPP->hDeviceWindow : cp.hFocusWindow;
	RECT rcWnd, rcClient;
	memset(&rcWnd, 0, sizeof(rcWnd));
	memset(&rcClient, 0, sizeof(rcClient));
	bool bWnd = hWnd && IsWindow(hWnd);
	if (bWnd)
	{
		GetWindowRect(hWnd, &rcWnd);
		GetClientRect(hWnd, &rcClient);
	}
	char szMon[96];
	NGP_DiagMonitor(bWnd ? MonitorFromWindow(hWnd, MONITOR_DEFAULTTONULL) : NULL, szMon, sizeof(szMon));
	NGP_DiagAdd("  window %p: %s%s, rect %d,%d %dx%d, client %dx%d, on %s; focus window %p",
		hWnd, !bWnd ? "not a window" : (IsWindowVisible(hWnd) ? "visible" : "hidden"),
		(bWnd && IsIconic(hWnd)) ? ", minimised" : "", rcWnd.left, rcWnd.top, rcWnd.right - rcWnd.left,
		rcWnd.bottom - rcWnd.top, rcClient.right - rcClient.left, rcClient.bottom - rcClient.top, szMon,
		cp.hFocusWindow);
	IDirect3D9 *pD3D = NULL;
	if (FAILED(IDirect3DDevice9_GetDirect3D(pDev, &pD3D)) || !pD3D)
		return;
	D3DDISPLAYMODE dm;
	memset(&dm, 0, sizeof(dm));
	IDirect3D9_GetAdapterDisplayMode(pD3D, cp.AdapterOrdinal, &dm);
	NGP_DiagMonitor(IDirect3D9_GetAdapterMonitor(pD3D, cp.AdapterOrdinal), szMon, sizeof(szMon));
	HRESULT hrType = pPP ? IDirect3D9_CheckDeviceType(pD3D, cp.AdapterOrdinal, cp.DeviceType, dm.Format,
		pPP->BackBufferFormat, pPP->Windowed) : E_FAIL;
	NGP_DiagAdd("  adapter %u (device type %u, behaviour 0x%X) drives %s, mode %ux%u format %u %u Hz; "
		"CheckDeviceType for the back buffer: %s", cp.AdapterOrdinal, (unsigned int)cp.DeviceType,
		cp.BehaviorFlags, szMon, dm.Width, dm.Height, (unsigned int)dm.Format, dm.RefreshRate, NGP_HrName(hrType));
	IDirect3D9_Release(pD3D);
}

// Our reference given back under a guard; (ULONG)-1 when Release faulted.
static ULONG NGP_DiagRelease(void *pObj)
{
	IUnknown *p = (IUnknown *)pObj;
	__try
	{
		return p->lpVtbl->Release(p);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return (ULONG)-1;
	}
}

// The swap chain's surfaces: references besides the device's own ones keep
// a Reset from working (the renderer drops its own in InvalidateDeviceObjects).
// A back buffer may count for its swap chain (container references).
static void NGP_DiagSwapChain(IDirect3DDevice9 *pDev)
{
	long nBack = -1, nDepth = -1, nTarget = -1, nChain = -1;
	IDirect3DSurface9 *pSurf = NULL;
	if (SUCCEEDED(IDirect3DDevice9_GetBackBuffer(pDev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &pSurf)) && pSurf)
		nBack = (long)NGP_DiagRelease(pSurf);
	pSurf = NULL;
	if (SUCCEEDED(IDirect3DDevice9_GetDepthStencilSurface(pDev, &pSurf)) && pSurf)
		nDepth = (long)NGP_DiagRelease(pSurf);
	pSurf = NULL;
	if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(pDev, 0, &pSurf)) && pSurf)
		nTarget = (long)NGP_DiagRelease(pSurf);
	IDirect3DSwapChain9 *pChain = NULL;
	if (SUCCEEDED(IDirect3DDevice9_GetSwapChain(pDev, 0, &pChain)) && pChain)
		nChain = (long)NGP_DiagRelease(pChain);
	NGP_DiagAdd("  references the game holds: back buffer %ld, depth surface %ld, render target 0 %ld, swap chain %ld "
		"(-1: none set)", nBack, nDepth, nTarget, nChain);
}

static bool NGP_DiagVBDesc(IDirect3DVertexBuffer9 *pVB, D3DVERTEXBUFFER_DESC *pDesc)
{
	__try
	{
		return SUCCEEDED(IDirect3DVertexBuffer9_GetDesc(pVB, pDesc));
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

static bool NGP_DiagIBDesc(IDirect3DIndexBuffer9 *pIB, D3DINDEXBUFFER_DESC *pDesc)
{
	__try
	{
		return SUCCEEDED(IDirect3DIndexBuffer9_GetDesc(pIB, pDesc));
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

// Type, pool and size of a texture's first level.
static bool NGP_DiagTexDesc(IDirect3DBaseTexture9 *pTex, D3DRESOURCETYPE *pType, D3DPOOL *pPool, UINT *pW, UINT *pH)
{
	__try
	{
		*pType = IDirect3DBaseTexture9_GetType(pTex);
		D3DSURFACE_DESC d;
		memset(&d, 0, sizeof(d));
		if (*pType == D3DRTYPE_TEXTURE)
			IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)pTex, 0, &d);
		else if (*pType == D3DRTYPE_CUBETEXTURE)
			IDirect3DCubeTexture9_GetLevelDesc((IDirect3DCubeTexture9 *)pTex, 0, &d);
		else if (*pType == D3DRTYPE_VOLUMETEXTURE)
		{
			D3DVOLUME_DESC v;
			memset(&v, 0, sizeof(v));
			IDirect3DVolumeTexture9_GetLevelDesc((IDirect3DVolumeTexture9 *)pTex, 0, &v);
			d.Pool = v.Pool;
			d.Width = v.Width;
			d.Height = v.Height;
		}
		*pPool = d.Pool;
		*pW = d.Width;
		*pH = d.Height;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

// Default-pool resources still bound to the device with references left
// after ours: made before the watch armed (not tracked) and not released by
// the renderer -- or only the device's own binding, where it counts one.
static int NGP_DiagBound(IDirect3DDevice9 *pDev)
{
	int nHeld = 0;
	for (UINT i = 0; i < 16; i++)
	{
		IDirect3DVertexBuffer9 *pVB = NULL;
		UINT nOffset = 0, nStride = 0;
		if (FAILED(IDirect3DDevice9_GetStreamSource(pDev, i, &pVB, &nOffset, &nStride)) || !pVB)
			continue;
		D3DVERTEXBUFFER_DESC d;
		memset(&d, 0, sizeof(d));
		bool bDesc = NGP_DiagVBDesc(pVB, &d);
		ULONG n = NGP_DiagRelease(pVB);
		if (bDesc && d.Pool == D3DPOOL_DEFAULT && n > 0)
		{
			NGP_DiagAdd("  stream %u: default-pool vertex buffer %p, %u bytes, usage 0x%X, %d references left", i,
				pVB, d.Size, d.Usage, (int)n);
			nHeld++;
		}
	}
	IDirect3DIndexBuffer9 *pIB = NULL;
	if (SUCCEEDED(IDirect3DDevice9_GetIndices(pDev, &pIB)) && pIB)
	{
		D3DINDEXBUFFER_DESC d;
		memset(&d, 0, sizeof(d));
		bool bDesc = NGP_DiagIBDesc(pIB, &d);
		ULONG n = NGP_DiagRelease(pIB);
		if (bDesc && d.Pool == D3DPOOL_DEFAULT && n > 0)
		{
			NGP_DiagAdd("  indices: default-pool index buffer %p, %u bytes, usage 0x%X, %d references left", pIB,
				d.Size, d.Usage, (int)n);
			nHeld++;
		}
	}
	for (DWORD s = 0; s < 20; s++)
	{
		DWORD nSampler = s < 16 ? s : D3DVERTEXTEXTURESAMPLER0 + (s - 16);
		IDirect3DBaseTexture9 *pTex = NULL;
		if (FAILED(IDirect3DDevice9_GetTexture(pDev, nSampler, &pTex)) || !pTex)
			continue;
		D3DRESOURCETYPE nType = D3DRTYPE_TEXTURE;
		D3DPOOL nPool = D3DPOOL_MANAGED;
		UINT w = 0, h = 0;
		bool bDesc = NGP_DiagTexDesc(pTex, &nType, &nPool, &w, &h);
		ULONG n = NGP_DiagRelease(pTex);
		if (bDesc && nPool == D3DPOOL_DEFAULT && n > 0)
		{
			NGP_DiagAdd("  sampler %u: default-pool texture %p (type %u, %ux%u), %d references left", nSampler, pTex,
				(unsigned int)nType, w, h, (int)n);
			nHeld++;
		}
	}
	return nHeld;
}

void NGP_ResetDiagCollect(void *pD3DDevice, const D3DPRESENT_PARAMETERS *pPP)
{
	IDirect3DDevice9 *pDev = (IDirect3DDevice9 *)pD3DDevice;
	s_nDiag = 0;
	if (!pDev)
		return;
	__try
	{
		NGP_DiagWindow(pDev, pPP);
		NGP_DiagSwapChain(pDev);
		if (!NGP_DiagBound(pDev))
			NGP_DiagAdd("  no default-pool buffer or texture bound to the device has references left");
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		NGP_DiagAdd("  (the state probe faulted after %d lines)", s_nDiag);
	}
}

// The module the first slot of an object's vtable is in; NULL when unreadable.
static HMODULE NGP_DiagModuleOfVtbl(void *pObj)
{
	MEMORY_BASIC_INFORMATION mbi;
	void *pSlot = NULL;
	__try
	{
		pSlot = **(void ***)pObj;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return NULL;
	}
	if (!VirtualQuery(pSlot, &mbi, sizeof(mbi)))
		return NULL;
	return (HMODULE)mbi.AllocationBase;
}

int NGP_DeviceWatchWindowed(void *pD3DDevice)
{
	IDirect3DDevice9 *pDev = (IDirect3DDevice9 *)pD3DDevice;
	if (!pDev)
		return -1;
	// only a Direct3D 9 device: the OpenGL renderer's EF_Query(EFQ_D3DDevice) is something else
	HMODULE hD3D9 = GetModuleHandleA("d3d9.dll");
	if (!hD3D9 || NGP_DiagModuleOfVtbl(pDev) != hD3D9)
		return -1;
	IDirect3DSwapChain9 *pChain = NULL;
	if (FAILED(IDirect3DDevice9_GetSwapChain(pDev, 0, &pChain)) || !pChain)
		return -1;
	D3DPRESENT_PARAMETERS pp;
	memset(&pp, 0, sizeof(pp));
	HRESULT hr = IDirect3DSwapChain9_GetPresentParameters(pChain, &pp);
	IDirect3DSwapChain9_Release(pChain);
	if (FAILED(hr))
		return -1;
	return pp.Windowed ? 1 : 0;
}

void NGP_ResetDiagPrint()
{
	for (int i = 0; i < s_nDiag; i++)
		NGP_WatchLog("%s", s_aDiag[i]);
}
