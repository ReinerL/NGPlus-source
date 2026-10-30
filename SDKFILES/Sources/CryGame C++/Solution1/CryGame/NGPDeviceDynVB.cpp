//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch: which dynamic vertex buffers move out of the
// default pool, and where to (CRYGAME_DLL_SPEC.md, section 34;
// NGPDeviceWatchInt.h).
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stddef.h>
#include <d3d9.h>
#include "NGPDeviceWatchInt.h"

// The dynamic vertex buffers of CD3D9Renderer::CreateBuffer move out of the
// default pool. Every D3DPOOL_DEFAULT resource must be released before a
// Reset, and the renderer makes such buffers all the time (~1700
// short-lived ones in a few minutes; mesh pieces, ~50 alive in a level);
// when one is alive during a Reset and InvalidateDeviceObjects does not
// release it, every later Reset fails -- after a focus loss in fullscreen or
// a resolution change (section 34). A managed or system-memory buffer
// survives a Reset. Only these: the renderer gives some draws (vegetation,
// from its other buffers) inexact vertex ranges, harmless in video memory,
// but D3D copies a system-memory buffer's vertices by that range -- with
// every dynamic buffer in system memory vegetation drew stretched spikes
// and the frame rate fell ~10 %.
//
// Managed, not system memory: for every draw from a system-memory vertex
// buffer NVIDIA's driver reads the index buffer on its own thread through a
// pointer of its own to find the vertices to copy (nvd3dum.dll
// 32.0.16.1062, the function at +0x14F1040: once per draw, for no draw from
// a default-pool or managed buffer; tools/nv_sysmem_scan_check.py). After a
// display driver reset (TDR) on 2026-10-18 that pointer led to memory no
// longer mapped and the driver's thread crashed in that read, two working
// Resets after the TDR. A managed buffer is drawn from video memory like a
// default-pool one (no copy by vertex range either) and takes the
// renderer's DISCARD / NOOVERWRITE locks as plain locks, each draw seeing
// what was written before it (desktop bench, same driver).
//
// CreateBuffer's call is found by signature (the 0x100 bytes: a table
// address); not found -> no buffer moves (log "off").
// Environment: NGP_DYNVB_DEFAULT=1: none move; NGP_DYNVB_ALL=1: every
// dynamic buffer moves; NGP_DYNVB_POOL=sysmem: into system memory (the
// placement of 2026-10-13..18); NGP_DYNVB_SYSMEM=1: every dynamic buffer
// into system memory (the first version, with the spikes).
//   mov ecx,[esp+2Ch] / push ecx / mov ecx,[esp+20h] / push ecx /
//   mov ecx,[ebp*4+table] / imul ecx,eax / push ecx / push edi /
//   call [edx+68h] (IDirect3DDevice9::CreateVertexBuffer)
static const short s_aCreateBufferSig[] = {
	0x4C, 0x24, 0x2C, 0x51, 0x8B, 0x4C, 0x24, 0x20, 0x51, 0x8B, 0x0C, 0xAD,
	0x100, 0x100, 0x100, 0x100, 0x0F, 0xAF, 0xC8, 0x51, 0x57, 0xFF, 0x52, 0x68 };
enum { NGP_DYNVB_SITE = 0, NGP_DYNVB_NEVER, NGP_DYNVB_ALWAYS };
static int s_nDynVBPolicy = -1;          // -1: not decided yet
static D3DPOOL s_nDynVBPool = D3DPOOL_MANAGED;
static void *s_pCreateBufferRet = NULL;  // return address of CreateBuffer's call

static bool NGP_EnvIsOne(const char *pszName)
{
	char sz[8];
	DWORD n = GetEnvironmentVariableA(pszName, sz, sizeof(sz));
	return n && n < sizeof(sz) && sz[0] == '1';
}

static bool NGP_EnvIs(const char *pszName, const char *pszValue)
{
	char sz[16];
	DWORD n = GetEnvironmentVariableA(pszName, sz, sizeof(sz));
	return n && n < sizeof(sz) && !lstrcmpiA(sz, pszValue);
}

static const char *NGP_FindCreateBuffer()
{
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod)
		return "off: no XRenderD3D9.dll";
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	const int nSig = sizeof(s_aCreateBufferSig) / sizeof(s_aCreateBufferSig[0]);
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
			if (p[0] == 0x4C && NGP_MatchSig(p, s_aCreateBufferSig, nSig))
			{
				pFound = p;
				nFound++;
			}
		}
	}
	if (nFound != 1)
		return nFound ? "off: CreateBuffer's call found more than once" : "off: CreateBuffer's call not found";
	s_pCreateBufferRet = (void *)(pFound + nSig);
	return "CreateBuffer's dynamic buffers";
}

static void NGP_DynVBDecide()
{
	const char *pszWhat;
	s_nDynVBPool = D3DPOOL_MANAGED;
	if (NGP_EnvIsOne("NGP_DYNVB_DEFAULT"))
	{
		s_nDynVBPolicy = NGP_DYNVB_NEVER;
		pszWhat = "none (NGP_DYNVB_DEFAULT=1)";
	}
	else if (NGP_EnvIsOne("NGP_DYNVB_SYSMEM"))
	{
		s_nDynVBPolicy = NGP_DYNVB_ALWAYS;
		s_nDynVBPool = D3DPOOL_SYSTEMMEM;
		pszWhat = "all dynamic buffers (NGP_DYNVB_SYSMEM=1)";
	}
	else if (NGP_EnvIsOne("NGP_DYNVB_ALL"))
	{
		s_nDynVBPolicy = NGP_DYNVB_ALWAYS;
		pszWhat = "all dynamic buffers (NGP_DYNVB_ALL=1)";
	}
	else
	{
		s_nDynVBPolicy = NGP_DYNVB_SITE;
		pszWhat = NGP_FindCreateBuffer();
	}
	if (NGP_EnvIs("NGP_DYNVB_POOL", "sysmem"))
		s_nDynVBPool = D3DPOOL_SYSTEMMEM;
	if (s_nDynVBPolicy == NGP_DYNVB_NEVER)
		NGP_WatchLog("vertex buffers out of the default pool: %s", pszWhat);
	else
		NGP_WatchLog("vertex buffers out of the default pool: %s; into %s memory%s", pszWhat, NGP_DynVBPoolName(),
			NGP_EnvIs("NGP_DYNVB_POOL", "sysmem") ? " (NGP_DYNVB_POOL=sysmem)" : "");
}

bool NGP_DynVBMoved(void *pCreator)
{
	if (s_nDynVBPolicy < 0)
		NGP_DynVBDecide();
	if (s_nDynVBPolicy == NGP_DYNVB_SITE)
		return s_pCreateBufferRet && pCreator == s_pCreateBufferRet;
	return s_nDynVBPolicy == NGP_DYNVB_ALWAYS;
}

D3DPOOL NGP_DynVBPool()
{
	if (s_nDynVBPolicy < 0)
		NGP_DynVBDecide();
	return s_nDynVBPool;
}

const char *NGP_DynVBPoolName()
{
	return s_nDynVBPool == D3DPOOL_SYSTEMMEM ? "system" : "managed";
}
