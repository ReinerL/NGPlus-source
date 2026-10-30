//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch: nested resets (CRYGAME_DLL_SPEC.md, section 34;
// NGPDeviceWatchInt.h).
//
// CD3D9Renderer::RestoreDeviceObjects (retail XRenderD3D9.dll), the second
// half of Reset3DEnvironment, ends by recreating the video buffers of the
// dynamic leaf buffers: CreateVidVertices -> CreateBuffer -> WaitForDevice ->
// EF_Query(EFQ_DeviceLost) -> CheckDeviceLost -> TestCooperativeLevel. When
// the device reports DEVICENOTRESET again at that moment (a fullscreen focus
// flap, the second display change of a fullscreen -> borderless switch),
// CheckDeviceLost runs Reset3DEnvironment inside the unfinished one.
// m_bDeviceObjectsRestored is still clear there (Reset3DEnvironment sets it
// after the restore), so the inner one skips InvalidateDeviceObjects and
// resets with every object the outer restore just made alive:
// D3DERR_INVALIDCALL, and the outer restore goes on calling a device whose
// Reset failed. The three calls of Reset3DEnvironment are pointed to a thunk
// that counts the ones running; NGPDeviceWatch.cpp answers a failed
// TestCooperativeLevel with D3D_OK while one runs. NGP_RESET_NEST_GUARD=0 in
// the environment: the calls are still counted, nested checks get the real
// result (vanilla), for comparisons.
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <d3d9.h>
#include "NGPDeviceWatchInt.h"

#define NGP_RESET3D_CALLS	3	// Reset (after loading), ChangeResolution, CheckDeviceLost
static void *s_pfnReset3D = NULL;                  // CD3D9Renderer::Reset3DEnvironment
static LONG s_nInReset3D = 0;                      // >0 while one runs (its Reset and the restore)
static unsigned char *s_apReset3DCall[NGP_RESET3D_CALLS];  // its call instructions (E8 rel32)
static int s_anReset3DRel[NGP_RESET3D_CALLS];      // their original rel32
static int s_nReset3DCalls = 0;                    // patched calls
static bool s_bNestGuard = false;                  // nested failed checks answered D3D_OK

// thiscall, no arguments, HRESULT in eax: counts around the original
__declspec(naked) static void NGP_Reset3DThunk()
{
	__asm
	{
		inc dword ptr s_nInReset3D
		call dword ptr s_pfnReset3D
		dec dword ptr s_nInReset3D
		ret
	}
}

static bool NGP_PatchRel32(unsigned char *pCall, int nRel)
{
	DWORD nOld;
	if (!VirtualProtect(pCall + 1, sizeof(int), PAGE_EXECUTE_READWRITE, &nOld))
		return false;
	memcpy(pCall + 1, &nRel, sizeof(int));
	VirtualProtect(pCall + 1, sizeof(int), nOld, &nOld);
	FlushInstructionCache(GetCurrentProcess(), pCall, 5);
	return true;
}

// Exactly the retail number of calls, or nothing is patched: an E8 byte
// inside another instruction must never be rewritten.
const char *NGP_NestGuardArm(void *pReset3D)
{
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod || !pReset3D)
		return "off: no Reset3DEnvironment";
	if (s_nReset3DCalls)
		return "on (already)";
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	unsigned char *apFound[NGP_RESET3D_CALLS + 1];
	int nFound = 0;
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
			continue;
		unsigned char *p = (unsigned char *)hMod + pSec->VirtualAddress;
		unsigned char *pEnd = p + pSec->Misc.VirtualSize - 5;
		for (; p < pEnd; p++)
		{
			if (p[0] != 0xE8 || (unsigned int)p + 5 + *(int *)(p + 1) != (unsigned int)pReset3D)
				continue;
			if (nFound <= NGP_RESET3D_CALLS)
				apFound[nFound] = p;
			nFound++;
		}
	}
	if (nFound != NGP_RESET3D_CALLS)
	{
		static char szWhy[64];
		_snprintf(szWhy, sizeof(szWhy) - 1, "off: %d calls of Reset3DEnvironment, not %d", nFound, NGP_RESET3D_CALLS);
		szWhy[sizeof(szWhy) - 1] = 0;
		return szWhy;
	}
	s_pfnReset3D = pReset3D;
	for (int i = 0; i < nFound; i++)
	{
		int nOrig = *(int *)(apFound[i] + 1);
		int nRel = (int)((unsigned int)NGP_Reset3DThunk - ((unsigned int)apFound[i] + 5));
		if (!NGP_PatchRel32(apFound[i], nRel))
			continue;
		s_apReset3DCall[s_nReset3DCalls] = apFound[i];
		s_anReset3DRel[s_nReset3DCalls] = nOrig;
		s_nReset3DCalls++;
	}
	char sz[8];
	DWORD n = GetEnvironmentVariableA("NGP_RESET_NEST_GUARD", sz, sizeof(sz));
	s_bNestGuard = !(n && n < sizeof(sz) && sz[0] == '0');
	if (s_nReset3DCalls != nFound)
		return "partly: a call of Reset3DEnvironment could not be patched";
	return s_bNestGuard ? "on" : "counting only (NGP_RESET_NEST_GUARD=0): nested checks get the real result";
}

int NGP_NestGuardDisarm()
{
	int nRestored = 0;
	for (int i = 0; i < s_nReset3DCalls; i++)
		if (NGP_PatchRel32(s_apReset3DCall[i], s_anReset3DRel[i]))
			nRestored++;
	s_nReset3DCalls = 0;
	s_bNestGuard = false;
	return nRestored;
}

int NGP_NestGuardRepair()
{
	LONG n = s_nInReset3D;
	if (n)
		s_nInReset3D = 0;
	return (int)n;
}

int NGP_NestGuardDepth()
{
	return (int)s_nInReset3D;
}

int NGP_NestGuardCalls()
{
	return s_nReset3DCalls;
}

bool NGP_NestGuardOn()
{
	return s_bNestGuard;
}
