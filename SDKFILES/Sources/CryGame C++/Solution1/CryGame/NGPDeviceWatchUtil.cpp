//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch: log and names shared by NGPDeviceWatch.cpp and
// NGPDeviceResTrack.cpp (NGPDeviceWatchInt.h).
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <d3d9.h>
#include "NGPDeviceWatchInt.h"

//////////////////////////////////////////////////////////////////////
// Log

static NGP_DeviceWatchLogFn s_pfnLog = NULL;

void NGP_WatchSetLog(NGP_DeviceWatchLogFn pfnLog)
{
	s_pfnLog = pfnLog;
}

void NGP_WatchLog(const char *pszFmt, ...)
{
	if (!s_pfnLog)
		return;
	char szLine[512];
	int n = _snprintf(szLine, sizeof(szLine) - 1, "[NGP] D3DWATCH ");
	va_list args;
	va_start(args, pszFmt);
	_vsnprintf(szLine + n, sizeof(szLine) - 1 - n, pszFmt, args);
	va_end(args);
	szLine[sizeof(szLine) - 1] = 0;
	s_pfnLog(szLine);
}

const char *NGP_HrName(HRESULT hr)
{
	static char szHex[16];
	switch (hr)
	{
	case D3D_OK: return "D3D_OK";
	case D3DERR_DEVICELOST: return "DEVICELOST";
	case D3DERR_DEVICENOTRESET: return "DEVICENOTRESET";
	case D3DERR_INVALIDCALL: return "INVALIDCALL";
	case D3DERR_DRIVERINTERNALERROR: return "DRIVERINTERNALERROR";
	case D3DERR_OUTOFVIDEOMEMORY: return "OUTOFVIDEOMEMORY";
	case E_OUTOFMEMORY: return "E_OUTOFMEMORY";
	}
	_snprintf(szHex, sizeof(szHex) - 1, "0x%08X", (unsigned int)hr);
	szHex[sizeof(szHex) - 1] = 0;
	return szHex;
}

void NGP_AddrName(void *pAddr, char *pszOut, int nSize)
{
	MEMORY_BASIC_INFORMATION mbi;
	char szPath[MAX_PATH];
	if (pAddr && VirtualQuery(pAddr, &mbi, sizeof(mbi)) && mbi.AllocationBase
		&& GetModuleFileNameA((HMODULE)mbi.AllocationBase, szPath, sizeof(szPath)))
	{
		const char *pszName = strrchr(szPath, '\\');
		pszName = pszName ? pszName + 1 : szPath;
		_snprintf(pszOut, nSize - 1, "%s+0x%X", pszName,
			(unsigned int)((char *)pAddr - (char *)mbi.AllocationBase));
	}
	else
		_snprintf(pszOut, nSize - 1, "0x%08X", (unsigned int)pAddr);
	pszOut[nSize - 1] = 0;
}

// Which window has the focus, for the log.
const char *NGP_FocusName()
{
	HWND hFg = GetForegroundWindow();
	if (!hFg)
		return "no window active";
	DWORD nPid = 0;
	GetWindowThreadProcessId(hFg, &nPid);
	return nPid == GetCurrentProcessId() ? "game window active" : "another app active";
}

//////////////////////////////////////////////////////////////////////
// Vtable patching

bool NGP_PatchSlot(void **ppSlot, void *pHook)
{
	// one writer at a time: two threads patching slots on the same page could
	// put the page's old protection back under each other's write
	static LONG s_nPatching = 0;
	while (InterlockedExchange(&s_nPatching, 1))
		Sleep(0);
	DWORD nOld;
	bool bDone = VirtualProtect(ppSlot, sizeof(void *), PAGE_EXECUTE_READWRITE, &nOld) != 0;
	if (bDone)
	{
		*ppSlot = pHook;
		VirtualProtect(ppSlot, sizeof(void *), nOld, &nOld);
		FlushInstructionCache(GetCurrentProcess(), ppSlot, sizeof(void *));
	}
	InterlockedExchange(&s_nPatching, 0);
	return bDone;
}

// Compares code with a signature; 0x100 in pSig: any byte.
bool NGP_MatchSig(const unsigned char *p, const short *pSig, int nSig)
{
	for (int i = 0; i < nSig; i++)
		if (pSig[i] != 0x100 && p[i] != (unsigned char)pSig[i])
			return false;
	return true;
}
