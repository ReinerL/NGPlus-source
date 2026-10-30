//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch -- see NGPDeviceWatch.h.
//
// Hooks are vtable patches: the device vtable (TestCooperativeLevel, Reset,
// Present, the resource create calls) and, for every interface a tracked
// resource has, its Release slot. The C interface of d3d9.h (lpVtbl structs)
// names the slots, so no slot index is hard-coded.
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stddef.h>
#include <d3d9.h>
#include "NGPDeviceWatch.h"
#include "NGPDeviceWatchInt.h"

extern "C" void *_ReturnAddress(void);
#pragma intrinsic(_ReturnAddress)
extern "C" void *_AddressOfReturnAddress(void);
#pragma intrinsic(_AddressOfReturnAddress)

// A create call that failed (e.g. on a lost device), for the log.
static void NGP_CreateFailed(const char *pszWhat, HRESULT hr, void *pCreator)
{
	static int s_nFailed = 0;
	if (++s_nFailed > 20 && (s_nFailed % 100) != 0)
		return;
	char szFrom[96];
	NGP_AddrName(pCreator, szFrom, sizeof(szFrom));
	NGP_WatchLog("%s failed: %s (from %s; %d failed creates)", pszWhat, NGP_HrName(hr), szFrom, s_nFailed);
}

//////////////////////////////////////////////////////////////////////
// Device hooks

typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_TCL)(IDirect3DDevice9 *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_RESET)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_PRESENT)(IDirect3DDevice9 *, CONST RECT *, CONST RECT *, HWND, CONST RGNDATA *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATETEX)(IDirect3DDevice9 *, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9 **, HANDLE *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATEVOLTEX)(IDirect3DDevice9 *, UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9 **, HANDLE *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATECUBETEX)(IDirect3DDevice9 *, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9 **, HANDLE *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATEVB)(IDirect3DDevice9 *, UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9 **, HANDLE *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATEIB)(IDirect3DDevice9 *, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9 **, HANDLE *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATERT)(IDirect3DDevice9 *, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9 **, HANDLE *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATEOFFSCREEN)(IDirect3DDevice9 *, UINT, UINT, D3DFORMAT, D3DPOOL, IDirect3DSurface9 **, HANDLE *);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATESWAP)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *, IDirect3DSwapChain9 **);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATESB)(IDirect3DDevice9 *, D3DSTATEBLOCKTYPE, IDirect3DStateBlock9 **);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_ENDSB)(IDirect3DDevice9 *, IDirect3DStateBlock9 **);
typedef HRESULT (STDMETHODCALLTYPE *NGP_PFN_CREATEQUERY)(IDirect3DDevice9 *, D3DQUERYTYPE, IDirect3DQuery9 **);

static NGP_PFN_TCL s_pfnTCL;
static NGP_PFN_RESET s_pfnReset;
static NGP_PFN_PRESENT s_pfnPresent;
static NGP_PFN_CREATETEX s_pfnCreateTexture;
static NGP_PFN_CREATEVOLTEX s_pfnCreateVolumeTexture;
static NGP_PFN_CREATECUBETEX s_pfnCreateCubeTexture;
static NGP_PFN_CREATEVB s_pfnCreateVertexBuffer;
static NGP_PFN_CREATEIB s_pfnCreateIndexBuffer;
static NGP_PFN_CREATERT s_pfnCreateRenderTarget;
static NGP_PFN_CREATERT s_pfnCreateDepthStencilSurface;
static NGP_PFN_CREATEOFFSCREEN s_pfnCreateOffscreenPlainSurface;
static NGP_PFN_CREATESWAP s_pfnCreateAdditionalSwapChain;
static NGP_PFN_CREATESB s_pfnCreateStateBlock;
static NGP_PFN_ENDSB s_pfnEndStateBlock;
static NGP_PFN_CREATEQUERY s_pfnCreateQuery;

static HRESULT s_hrLastPresent = D3D_OK;
static int s_nResets = 0;
static int s_nResetFailsTotal = 0;

//////////////////////////////////////////////////////////////////////
// Reset recovery (retail XRenderD3D9.dll).
//
// CD3D9Renderer::Reset3DEnvironment releases the renderer's device objects
// (InvalidateDeviceObjects) only while its m_bDeviceObjectsRestored flag is
// set, and clears the flag before it calls Reset. When that Reset fails --
// the focus went away again in the middle of it -- the objects created
// before the next try (the dynamic vertex buffer of a character the level
// is still loading) are never released, and every later Reset fails with
// D3DERR_INVALIDCALL: the game waits for its device forever. After a failed
// Reset from that call site the watch sets the flag again, so the next try
// releases everything first, the way the first one did.

// Reset3DEnvironment up to its Reset call:
//   push esi / mov esi,ecx / mov al,[esi+1B6BDh] / test al,al / je +0Ch /
//   mov byte [esi+1B6BDh],0 / call InvalidateDeviceObjects (rel32) /
//   mov eax,[esi+1C698h] / mov ecx,[eax] / lea edx,[esi+1B6C0h] /
//   push edx / push eax / call [ecx+40h]
static const unsigned char s_aReset3DHead[] = {
	0x56, 0x8B, 0xF1, 0x8A, 0x86, 0xBD, 0xB6, 0x01, 0x00, 0x84, 0xC0, 0x74, 0x0C,
	0xC6, 0x86, 0xBD, 0xB6, 0x01, 0x00, 0x00, 0xE8 };
static const unsigned char s_aReset3DTail[] = {
	0x8B, 0x86, 0x98, 0xC6, 0x01, 0x00, 0x8B, 0x08, 0x8D, 0x96, 0xC0, 0xB6, 0x01, 0x00,
	0x52, 0x50, 0xFF, 0x51, 0x40 };
#define NGP_REND_OBJECTS_RESTORED	0x1B6BD	// bool m_bDeviceObjectsRestored
#define NGP_REND_D3D_DEVICE			0x1C698	// IDirect3DDevice9 *m_pd3dDevice

static void *s_pReset3DCallRet = NULL;            // return address of its Reset call
static void *s_pReset3DFunc = NULL;               // Reset3DEnvironment itself
static void *s_pInvalidate = NULL;                // InvalidateDeviceObjects, which it calls
static unsigned char *s_pbObjectsRestored = NULL;  // the renderer's flag; NULL: recovery off

//////////////////////////////////////////////////////////////////////
// Nested resets: a device check inside an unfinished Reset3DEnvironment
// (its object restore reaches CheckDeviceLost through WaitForDevice) must
// not reset the device again; NGPDeviceNest.cpp counts the Reset3DEnvironments
// running, NGP_HookTCL answers a failed check with D3D_OK while one runs.
static int s_nNestedChecks = 0;                    // failed checks inside a Reset3DEnvironment
static bool s_bResetOwed = false;                  // a failed check was answered D3D_OK: the next
                                                   // one outside reports DEVICENOTRESET
static int s_nOwedResets = 0;                      // such reports made

// Autotest (Game:NGPDeviceTest, -DEVMODE; NGP_DEVTEST_* in NGPDeviceWatch.h):
// START: the next device check outside a Reset3DEnvironment reports
// DEVICENOTRESET, so the renderer resets; then s_nTestAfterStart.
// NESTED_CHECK: during that reset's object restore, after its first vertex
// buffer, the watch makes one more device check (CheckDeviceLost, as the leaf
// buffer restore reaches it) and NESTED_FAKE reports DEVICENOTRESET to it.
// LATE: the first device check inside a Reset3DEnvironment after the restore
// cleared m_bDeviceLost (the leaf buffers' WaitForDevice: where a second
// focus loss shows) reports DEVICENOTRESET -- the double loss of 2026-10-14.
// IN_LIST: the next device check inside a render list (EF_PipeLine's, a
// WaitForDevice in the scene) reports DEVICENOTRESET; IN_SKIN: the next one
// with CryAnimation on the stack (a buffer made in CryModelSubmesh::Deform).
// When the render list guard answers such a check D3D_OK, the next check
// outside the lists reports DEVICENOTRESET (s_bTestOwedOutside).
enum { NGP_TEST_IDLE, NGP_TEST_START, NGP_TEST_NESTED_CHECK, NGP_TEST_NESTED_FAKE, NGP_TEST_LATE,
	NGP_TEST_IN_LIST, NGP_TEST_IN_SKIN };
static int s_nTestStage = NGP_TEST_IDLE;
static bool s_bTestFailVideoTexture = false;  // NGP_DEVTEST_FAIL_VIDEO_TEXTURE staged
static int s_nTestAfterStart = NGP_TEST_IDLE;
static bool s_bTestOwedOutside = false;       // a staged check answered inside a render list

// CD3D9Renderer::CheckDeviceLost (virtual, not in IRenderer): Test-
// CooperativeLevel; DEVICELOST sets m_bDeviceLost; DEVICENOTRESET runs
// Reset3DEnvironment and clears m_bDeviceLost when it succeeds.
//   push esi / mov esi,ecx / mov eax,[esi+1C698h] / mov ecx,[eax] / push eax /
//   call [ecx+0Ch] / test eax,eax / jge xx / cmp eax,88760868h / jne xx /
//   mov ecx,esi / call RestoreGamma (rel32) / mov byte [esi+150h],1 /
//   mov al,1 / pop esi / ret
// 0x100: any byte.
static const short s_aCheckLostSig[] = {
	0x56, 0x8B, 0xF1, 0x8B, 0x86, 0x98, 0xC6, 0x01, 0x00, 0x8B, 0x08, 0x50, 0xFF, 0x51, 0x0C,
	0x85, 0xC0, 0x7D, 0x100, 0x3D, 0x68, 0x08, 0x76, 0x88, 0x75, 0x100, 0x8B, 0xCE,
	0xE8, 0x100, 0x100, 0x100, 0x100, 0xC6, 0x86, 0x50, 0x01, 0x00, 0x00, 0x01, 0xB0, 0x01, 0x5E, 0xC3 };
#define NGP_REND_DEVICE_LOST		0x150	// bool m_bDeviceLost
#define NGP_REND_CHECKLOST_SLOT		217		// CheckDeviceLost in the renderer's vtable

static void *s_pfnCheckDeviceLost = NULL;          // NULL: retries off
static void *s_pRenderer = NULL;
static unsigned char *s_pbDeviceLost = NULL;

// The renderer waits for a lost device in WaitForDevice: a message loop on
// its window that only checks m_bDeviceLost. Only the window procedure tries
// to get the device back (CheckDeviceLost on activation); when that one
// try fails the game waits forever. The watch subclasses the window and
// retries CheckDeviceLost on a timer while the device is lost and the game
// has the focus -- WaitForDevice dispatches the timer messages too.
#define NGP_RETRY_TIMER_ID		0x4E47	// 'NG'
#define NGP_RETRY_TIMER_MS		250
static HWND s_hWatchWnd = NULL;
static WNDPROC s_pfnOrigWndProc = NULL;
static bool s_bWatchWndUnicode = false;            // the window takes the W messages
static bool s_bShutDown = false;                   // NGP_DeviceWatchShutdown ran
static int s_nRetries = 0;                      // retries since the device was lost
static bool s_bInRetry = false;                    // the retry timer's CheckDeviceLost runs
static int s_nInReset = 0;                         // >0 while a device Reset runs: d3d9 dispatches
                                                   // window messages inside it, retries must wait
static HRESULT s_hrLastTCL = D3D_OK;               // last TestCooperativeLevel result
static HRESULT s_hrLastReset = D3D_OK;             // last Reset result
static int s_nResetFails = 0;                      // Resets failed in a row
static unsigned int s_nFirstWinW = 0, s_nFirstWinH = 0;  // back buffer of the first windowed
                                                   // Reset that worked (autotest boot_borderless)
static bool s_bUsableSinceFail = false;            // TestCooperativeLevel D3D_OK since the last
                                                   // failed Reset, without a Reset that worked
static int s_nRehookedAtReset = 0;                 // Resets after which d3d9 had rewritten device slots

static int NGP_HookDevice(void *pD3DDevice);



// thiscall without arguments, result in al: a __fastcall pointer is call-
// compatible (ecx = this, edx unused, the callee pops nothing). Not an __asm
// call: the compiler takes that for a call that touches nothing of ours,
// while the renderer comes back into the hooks inside it, and /O2 moved the
// retry's s_bInRetry = false above it (the merged CryGame.dll of 2026-10-28).
typedef bool (__fastcall *NGP_PFN_CHECKLOST)(void *pThis, void *pEdx);

static bool NGP_CallCheckDeviceLost()
{
	return ((NGP_PFN_CHECKLOST)s_pfnCheckDeviceLost)(s_pRenderer, NULL);
}

static bool NGP_GameHasFocus()
{
	HWND hFg = GetForegroundWindow();
	DWORD nPid = 0;
	if (hFg)
		GetWindowThreadProcessId(hFg, &nPid);
	return nPid == GetCurrentProcessId();
}

static LRESULT CALLBACK NGP_WatchWndProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam)
{
	if (nMsg == WM_TIMER && wParam == NGP_RETRY_TIMER_ID)
	{
		if (s_pfnCheckDeviceLost && s_pbDeviceLost && *s_pbDeviceLost)
		{
			if (s_nInReset || NGP_NestGuardDepth() || s_bInRetry || NGP_RenderListDepth() > 0)
			{
				// inside a Reset, the renderer's Reset3DEnvironment (WaitForDevice
				// in its object restore dispatches timers), our own retry or an
				// open render list (NGPDeviceGuard.cpp): CheckDeviceLost must not
				// reset there
			}
			else if (NGP_GameHasFocus())
			{
				s_bInRetry = true;
				s_nRetries++;
				// d3d9 may have rewritten the device's vtable since the last frame
				void *pDevNow = *(void **)((char *)s_pRenderer + NGP_REND_D3D_DEVICE);
				int nRehooked = pDevNow ? NGP_HookDevice(pDevNow) : 0;
				if (nRehooked && s_nRetries <= 3)
					NGP_WatchLog("retry #%d: re-hooked %d device slots", s_nRetries, nRehooked);
				bool bLost = NGP_CallCheckDeviceLost();
				s_bInRetry = false;
				if (!bLost)
					NGP_WatchLog("retry: device back after %d timer %s", s_nRetries, s_nRetries == 1 ? "retry" : "retries");
				else
				{
					if (s_nRetries <= 3 || (s_nRetries % 40) == 0)
						NGP_WatchLog("retry #%d: device still lost (TestCooperativeLevel %s, last Reset %s, %d failed in a row)",
							s_nRetries, NGP_HrName(s_hrLastTCL), NGP_HrName(s_hrLastReset), s_nResetFails);
				}
			}
		}
		else
			s_nRetries = 0;
		return 0;
	}
	if (s_bWatchWndUnicode)
		return CallWindowProcW(s_pfnOrigWndProc, hWnd, nMsg, wParam, lParam);
	return CallWindowProcA(s_pfnOrigWndProc, hWnd, nMsg, wParam, lParam);
}

static LONG NGP_GetWndProc(HWND hWnd, bool bUnicode)
{
	return bUnicode ? GetWindowLongW(hWnd, GWL_WNDPROC) : GetWindowLongA(hWnd, GWL_WNDPROC);
}

static LONG NGP_SetWndProc(HWND hWnd, bool bUnicode, LONG nProc)
{
	return bUnicode ? SetWindowLongW(hWnd, GWL_WNDPROC, nProc) : SetWindowLongA(hWnd, GWL_WNDPROC, nProc);
}

// Subclasses the renderer's window and starts the retry timer. The renderer
// keeps one window for the whole run; a second window while the first one
// lives is left alone (one saved window procedure).
static void NGP_WatchWindow(HWND hWnd)
{
	if (!s_pfnCheckDeviceLost || s_bShutDown || !hWnd || hWnd == s_hWatchWnd || !IsWindow(hWnd))
		return;
	if (s_hWatchWnd && IsWindow(s_hWatchWnd))
		return;
	bool bUnicode = IsWindowUnicode(hWnd) != 0;
	if (NGP_GetWndProc(hWnd, bUnicode) == (LONG)NGP_WatchWndProc)
		return;
	WNDPROC pfnOld = (WNDPROC)NGP_SetWndProc(hWnd, bUnicode, (LONG)NGP_WatchWndProc);
	if (!pfnOld)
		return;
	s_pfnOrigWndProc = pfnOld;
	s_bWatchWndUnicode = bUnicode;
	s_hWatchWnd = hWnd;
	if (SetTimer(hWnd, NGP_RETRY_TIMER_ID, NGP_RETRY_TIMER_MS, NULL))
		NGP_WatchLog("retry timer on window %p (%d ms)", hWnd, NGP_RETRY_TIMER_MS);
	else
		NGP_WatchLog("retry timer on window %p failed (error %u): no retries", hWnd, (unsigned int)GetLastError());
}

// Takes the subclass off and stops the timer; false when another subclass
// went on top of ours (its saved procedure is ours: CryGame must stay loaded).
static bool NGP_UnwatchWindow()
{
	if (!s_hWatchWnd || !IsWindow(s_hWatchWnd))
		return true;
	KillTimer(s_hWatchWnd, NGP_RETRY_TIMER_ID);
	if (NGP_GetWndProc(s_hWatchWnd, s_bWatchWndUnicode) != (LONG)NGP_WatchWndProc)
		return false;
	NGP_SetWndProc(s_hWatchWnd, s_bWatchWndUnicode, (LONG)s_pfnOrigWndProc);
	s_hWatchWnd = NULL;
	return true;
}

// Finds CheckDeviceLost by signature and checks the renderer's vtable
// points to it. Returns a line for the log.
static const char *NGP_ArmRetry(void *pRenderer)
{
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod || !pRenderer)
		return "off: no renderer";
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	const int nSig = sizeof(s_aCheckLostSig) / sizeof(s_aCheckLostSig[0]);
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
			if (p[0] == 0x56 && NGP_MatchSig(p, s_aCheckLostSig, nSig))
			{
				pFound = p;
				nFound++;
			}
		}
	}
	if (nFound != 1)
		return nFound ? "off: CheckDeviceLost found more than once" : "off: CheckDeviceLost not found";
	void **pVtbl = *(void ***)pRenderer;
	if (pVtbl[NGP_REND_CHECKLOST_SLOT] != (void *)pFound)
		return "off: the renderer's vtable does not point to CheckDeviceLost";
	s_pRenderer = pRenderer;
	s_pbDeviceLost = (unsigned char *)pRenderer + NGP_REND_DEVICE_LOST;
	s_pfnCheckDeviceLost = (void *)pFound;
	return "on";
}

// Finds Reset3DEnvironment in the renderer's code and checks that pRenderer
// is the object it works on. Returns a line for the log.
static const char *NGP_ArmResetRecovery(void *pRenderer, void *pDevice)
{
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod)
		return "off: no XRenderD3D9.dll";
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	const unsigned char *pFound = NULL;
	int nFound = 0;
	const int nHead = sizeof(s_aReset3DHead), nTail = sizeof(s_aReset3DTail);
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
			continue;
		const unsigned char *p = (const unsigned char *)hMod + pSec->VirtualAddress;
		const unsigned char *pEnd = p + pSec->Misc.VirtualSize - (nHead + 4 + nTail);
		for (; p < pEnd; p++)
		{
			if (p[0] == s_aReset3DHead[0] && !memcmp(p, s_aReset3DHead, nHead)
				&& !memcmp(p + nHead + 4, s_aReset3DTail, nTail))
			{
				pFound = p;
				nFound++;
			}
		}
	}
	if (nFound != 1)
		return nFound ? "off: Reset3DEnvironment found more than once" : "off: Reset3DEnvironment not found";
	if (!pRenderer || *(void **)((char *)pRenderer + NGP_REND_D3D_DEVICE) != pDevice)
		return "off: the renderer object does not hold this device";
	s_pReset3DCallRet = (void *)(pFound + nHead + 4 + nTail);
	s_pbObjectsRestored = (unsigned char *)pRenderer + NGP_REND_OBJECTS_RESTORED;
	s_pReset3DFunc = (void *)pFound;  // for the nested reset guard (armed next)
	// the call between head and tail: InvalidateDeviceObjects, for the pool check
	s_pInvalidate = (void *)(pFound + nHead + 4 + *(const int *)(pFound + nHead));
	return "on";
}

// True for a return address in d3d9.dll: d3d9's Reset calls the device's
// own TestCooperativeLevel through the (hooked) vtable; such calls must get
// the device's real state.
static bool NGP_CalledFromD3D9(void *pRet)
{
	static HMODULE s_hD3D9Mod = NULL;
	if (!s_hD3D9Mod)
		s_hD3D9Mod = GetModuleHandleA("d3d9.dll");
	MEMORY_BASIC_INFORMATION mbi;
	return s_hD3D9Mod && VirtualQuery(pRet, &mbi, sizeof(mbi)) && (HMODULE)mbi.AllocationBase == s_hD3D9Mod;
}

// Autotest: whether a check the device passed is reported as DEVICENOTRESET
// (the stages above). nList: the render list level (NGPDeviceGuard.cpp);
// pFrom: the TestCooperativeLevel hook's return address slot.
static bool NGP_TestReportsNotReset(int nDepth, int nList, const void *pFrom)
{
	const char *pszWhy = NULL;
	if (s_bTestOwedOutside && nDepth == 0 && nList == 0)
	{
		pszWhy = "the reset owed since the staged check inside a render list, at a check outside the lists";
		s_bTestOwedOutside = false;
	}
	else if (s_nTestStage == NGP_TEST_START && nDepth == 0 && nList == 0)
	{
		pszWhy = "to start a reset";
		s_nTestStage = s_nTestAfterStart;
	}
	else if (s_nTestStage == NGP_TEST_IN_LIST && nDepth == 0 && nList > 0)
	{
		pszWhy = "inside a render list";
		s_nTestStage = NGP_TEST_IDLE;
	}
	else if (s_nTestStage == NGP_TEST_IN_SKIN && nDepth == 0 && nList > 0 && NGP_StackHasCryAnimation(pFrom))
	{
		pszWhy = "inside a render list, CryAnimation on the stack (a buffer made in the skinning)";
		s_nTestStage = NGP_TEST_IDLE;
	}
	else if (s_nTestStage == NGP_TEST_NESTED_FAKE && nDepth > 0)
	{
		pszWhy = "inside Reset3DEnvironment";
		s_nTestStage = NGP_TEST_IDLE;
	}
	else if (s_nTestStage == NGP_TEST_LATE && nDepth > 0 && s_pbDeviceLost && !*s_pbDeviceLost)
	{
		pszWhy = "inside Reset3DEnvironment after its restore cleared m_bDeviceLost: the second loss";
		s_nTestStage = NGP_TEST_IDLE;
	}
	if (!pszWhy)
		return false;
	NGP_WatchLog("test: TestCooperativeLevel reported as DEVICENOTRESET (%s)", pszWhy);
	return true;
}

static HRESULT STDMETHODCALLTYPE NGP_HookTCL(IDirect3DDevice9 *pDev)
{
	if (NGP_CalledFromD3D9(_ReturnAddress()))
		return s_pfnTCL(pDev);  // d3d9's own check inside its Reset: the truth, nothing logged
	HRESULT hr = s_pfnTCL(pDev);
	NGP_FrameHealthCount(NGP_FH_COUNT_TCL);
	const void *pFrom = _AddressOfReturnAddress();  // stack scans start above this hook
	int nDepth = NGP_NestGuardDepth();  // the renderer's Reset3DEnvironments running
	// the render list level (NGPDeviceGuard.cpp), where it decides something
	int nList = 0;
	if (nDepth == 0 && (FAILED(hr) || s_bResetOwed || s_bTestOwedOutside || s_nTestStage != NGP_TEST_IDLE))
		nList = NGP_RenderListDepth();
	bool bTest = false;
	if (SUCCEEDED(hr) && NGP_TestReportsNotReset(nDepth, nList, pFrom))
	{
		hr = D3DERR_DEVICENOTRESET;  // autotest
		bTest = true;
	}
	if (hr != s_hrLastTCL)
	{
		char szFrom[96];
		NGP_AddrName(_ReturnAddress(), szFrom, sizeof(szFrom));
		NGP_WatchLog("TestCooperativeLevel %s -> %s (%s; caller %s)", NGP_HrName(s_hrLastTCL), NGP_HrName(hr),
			NGP_FocusName(), szFrom);
		s_hrLastTCL = hr;
	}
	if (hr == D3DERR_DEVICENOTRESET && nDepth == 0 && nList > 0)
	{
		// A device check inside a render list that would reset: EF_PipeLine's
		// at the start of a flush, WaitForDevice's in a create of the scene or
		// the skinning. A Reset there frees what the frame's render items and
		// CryAnimation's Deform still hold; the frame ends on the lost device
		// and the next check outside the lists resets. DEVICELOST goes on as
		// it is: the renderer marks the device lost and WaitForDevice waits,
		// as in vanilla (only DEVICENOTRESET makes CheckDeviceLost reset).
		NGP_ListGuardCountCheck();
		int nChecks = 0, nListResets = 0, nSkinResets = 0;
		NGP_ListGuardCounts(&nChecks, &nListResets, &nSkinResets);
		if (nChecks <= 10 || (nChecks % 100) == 0)
		{
			// CryAnimation on the stack: a buffer made in the skinning, the
			// Reset that would free what Deform holds
			char szFrom[96];
			NGP_AddrName(_ReturnAddress(), szFrom, sizeof(szFrom));
			NGP_WatchLog("TestCooperativeLevel %s inside a render list (level %d%s; caller %s; %d so far): %s",
				NGP_HrName(hr), nList, NGP_StackHasCryAnimation(pFrom) ? ", CryAnimation on the stack" : "", szFrom, nChecks,
				NGP_ListGuardOn() ? "answered D3D_OK, the reset waits for a check outside the render lists"
				: "passed on (guard off)");
		}
		if (NGP_ListGuardOn())
		{
			if (bTest)
				s_bTestOwedOutside = true;
			return D3D_OK;
		}
	}
	if (nDepth == 0 && nList == 0 && s_bResetOwed)
	{
		// The nested check that was answered D3D_OK: the outer reset ran its
		// restore on a device that wanted another Reset, so creates may have
		// failed. The first check outside asks for one, with the release first.
		s_bResetOwed = false;
		if (SUCCEEDED(hr))
		{
			s_nOwedResets++;
			NGP_WatchLog("TestCooperativeLevel D3D_OK reported as DEVICENOTRESET: the reset owed since a nested "
				"check (%d so far)", s_nOwedResets);
			hr = D3DERR_DEVICENOTRESET;
		}
	}
	if (SUCCEEDED(hr) && s_nResetFails > 0)
		s_bUsableSinceFail = true;
	if (FAILED(hr) && nDepth > 0)
	{
		// a device check inside an unfinished Reset3DEnvironment (NGPDeviceNest.cpp)
		s_nNestedChecks++;
		if (s_nNestedChecks <= 10 || (s_nNestedChecks % 100) == 0)
		{
			char szFrom[96];
			NGP_AddrName(_ReturnAddress(), szFrom, sizeof(szFrom));
			NGP_WatchLog("TestCooperativeLevel %s inside the renderer's Reset3DEnvironment (caller %s; %d so far): %s",
				NGP_HrName(hr), szFrom, s_nNestedChecks,
				NGP_NestGuardOn() ? "answered D3D_OK, the next frame's check resets again" : "passed on (guard off)");
		}
		if (NGP_NestGuardOn())
		{
			s_bResetOwed = true;
			return D3D_OK;
		}
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookReset(IDirect3DDevice9 *pDev, D3DPRESENT_PARAMETERS *pPP)
{
	void *pCaller = _ReturnAddress();
	if (s_nResetFails > 0 && s_nResets < 40)
		NGP_WatchLog("Reset #%d starting (%s)", s_nResets + 1, NGP_FocusName());
	// before the call: after a failed Reset only Release, TestCooperativeLevel
	// and Reset are valid on the device
	NGP_ResetDiagCollect(pDev, pPP);
	// who asked for it: the renderer's call sites on the stack (NGPDeviceGuard.cpp)
	bool bOrigin = pCaller == s_pReset3DCallRet;
	if (bOrigin)
		NGP_ResetOriginCollect(s_bInRetry, _AddressOfReturnAddress());
	int nDepth = NGP_NestGuardDepth();  // the renderer's Reset3DEnvironments running
	s_nInReset++;
	HRESULT hr = s_pfnReset(pDev, pPP);
	s_nInReset--;
	s_nResets++;
	// d3d9 rewrites the device's vtable when a Reset fails; the renderer's
	// next device check, Reset and restore can come before the next frame's
	// re-hook (WaitForDevice in a create), and resources made then would not
	// be tracked: the hooks go back at once
	int nRehooked = NGP_HookDevice(pDev);
	if (nRehooked)
	{
		s_nRehookedAtReset++;
		if (s_nRehookedAtReset <= 10 || (s_nRehookedAtReset % 100) == 0)
			NGP_WatchLog("re-hooked %d device slots right after Reset #%d (%s; %d times)", nRehooked, s_nResets,
				NGP_HrName(hr), s_nRehookedAtReset);
	}
	bool bFirstFail = false, bAfterUsable = false;
	if (FAILED(hr))
	{
		bFirstFail = (s_nResetFails == 0);
		bAfterUsable = !bFirstFail && s_bUsableSinceFail;
		s_nResetFails++;
		s_nResetFailsTotal++;
	}
	s_bUsableSinceFail = false;
	// What blocks a Reset: the first failure; the second, which follows the
	// renderer's second release of its objects (recovery below), so what is
	// left there is the real blocker; one after the device had reported
	// D3D_OK in between; every 100th.
	bool bDump = FAILED(hr) && (s_nResetFails <= 2 || bAfterUsable || (s_nResetFails % 100) == 0);
	bool bLog = s_nResets <= 20 || bDump || SUCCEEDED(hr);
	if (bLog)
	{
		char szFrom[96];
		NGP_AddrName(pCaller, szFrom, sizeof(szFrom));
		NGP_WatchLog("Reset #%d -> %s (%ux%u %s, %s; caller %s%s; %d failed in a row, %d in all)",
			s_nResets, NGP_HrName(hr),
			pPP ? pPP->BackBufferWidth : 0, pPP ? pPP->BackBufferHeight : 0,
			(pPP && pPP->Windowed) ? "windowed" : "fullscreen",
			NGP_FocusName(), szFrom, nDepth > 1 ? ", inside another Reset3DEnvironment" : "",
			s_nResetFails, s_nResetFailsTotal);
		if (bOrigin)
			NGP_WatchLog("  Reset #%d from %s", s_nResets, NGP_ResetOriginText());
		if (bDump)
		{
			if (bAfterUsable)
				NGP_WatchLog("  the device had reported D3D_OK since the last failed Reset");
			NGP_ResDump();
			NGP_ResetDiagPrint();
		}
	}
	else if (bOrigin && NGP_ResetOriginInList())
		NGP_WatchLog("Reset #%d -> %s from %s", s_nResets, NGP_HrName(hr), NGP_ResetOriginText());
	if (FAILED(hr) && s_pbObjectsRestored && pCaller == s_pReset3DCallRet)
	{
		// recovery: the renderer's next try releases its objects again. Also
		// after DEVICELOST: the level load goes on creating objects until the
		// next try. Releasing twice is harmless (InvalidateDeviceObjects uses
		// SAFE_RELEASE and unloads only loaded leaf buffers).
		*s_pbObjectsRestored = 1;
		if (bFirstFail)
			NGP_WatchLog("  recovery: the renderer releases its device objects again before the next Reset");
	}
	s_hrLastReset = hr;
	if (SUCCEEDED(hr))
		s_nResetFails = 0;
	if (SUCCEEDED(hr) && pPP && pPP->Windowed && !s_nFirstWinW)
	{
		s_nFirstWinW = pPP->BackBufferWidth;
		s_nFirstWinH = pPP->BackBufferHeight;
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookPresent(IDirect3DDevice9 *pDev, CONST RECT *pSrc, CONST RECT *pDst, HWND hWnd, CONST RGNDATA *pDirty)
{
	HRESULT hr = s_pfnPresent(pDev, pSrc, pDst, hWnd, pDirty);
	if (hr != s_hrLastPresent)
	{
		NGP_WatchLog("Present %s -> %s (%s)", NGP_HrName(s_hrLastPresent), NGP_HrName(hr), NGP_FocusName());
		s_hrLastPresent = hr;
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateTexture(IDirect3DDevice9 *pDev, UINT w, UINT h, UINT nLevels, DWORD nUsage,
	D3DFORMAT fmt, D3DPOOL pool, IDirect3DTexture9 **ppTex, HANDLE *pShared)
{
	if (s_bTestFailVideoTexture && pool == D3DPOOL_MANAGED && fmt == D3DFMT_X8R8G8B8 && nLevels == 1)
	{
		s_bTestFailVideoTexture = false;
		NGP_WatchLog("test: CreateTexture of a %ux%u managed texture fails on purpose", w, h);
		return D3DERR_INVALIDCALL;  // autotest
	}
	HRESULT hr = s_pfnCreateTexture(pDev, w, h, nLevels, nUsage, fmt, pool, ppTex, pShared);
	if (FAILED(hr))
		NGP_CreateFailed("CreateTexture", hr, _ReturnAddress());
	if (SUCCEEDED(hr) && pool == D3DPOOL_DEFAULT && ppTex)
	{
		NGP_Track(*ppTex, NGP_RES_TEXTURE, _ReturnAddress(), (w << 16) | (h & 0xFFFF));
		NGP_PoolCheckHookOf(*ppTex, NGP_RES_TEXTURE);
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateVolumeTexture(IDirect3DDevice9 *pDev, UINT w, UINT h, UINT d, UINT nLevels,
	DWORD nUsage, D3DFORMAT fmt, D3DPOOL pool, IDirect3DVolumeTexture9 **ppTex, HANDLE *pShared)
{
	HRESULT hr = s_pfnCreateVolumeTexture(pDev, w, h, d, nLevels, nUsage, fmt, pool, ppTex, pShared);
	if (SUCCEEDED(hr) && pool == D3DPOOL_DEFAULT && ppTex)
		NGP_Track(*ppTex, NGP_RES_VOLUMETEX, _ReturnAddress(), (w << 16) | (h & 0xFFFF));
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateCubeTexture(IDirect3DDevice9 *pDev, UINT nEdge, UINT nLevels, DWORD nUsage,
	D3DFORMAT fmt, D3DPOOL pool, IDirect3DCubeTexture9 **ppTex, HANDLE *pShared)
{
	HRESULT hr = s_pfnCreateCubeTexture(pDev, nEdge, nLevels, nUsage, fmt, pool, ppTex, pShared);
	if (SUCCEEDED(hr) && pool == D3DPOOL_DEFAULT && ppTex)
	{
		NGP_Track(*ppTex, NGP_RES_CUBETEX, _ReturnAddress(), (nEdge << 16) | (nEdge & 0xFFFF));
		NGP_PoolCheckHookOf(*ppTex, NGP_RES_CUBETEX);
	}
	return hr;
}

static int s_nDynVBMoved = 0;   // created out of the default pool
static int s_nDynVBSysMem = 0;  // ... in system memory

static HRESULT STDMETHODCALLTYPE NGP_HookCreateVertexBuffer(IDirect3DDevice9 *pDev, UINT nLength, DWORD nUsage, DWORD nFVF,
	D3DPOOL pool, IDirect3DVertexBuffer9 **ppVB, HANDLE *pShared)
{
	HRESULT hr = E_FAIL;
	NGP_FrameHealthCount(NGP_FH_COUNT_VB);
	if (pool == D3DPOOL_DEFAULT && (nUsage & D3DUSAGE_DYNAMIC) && NGP_DynVBMoved(_ReturnAddress()))
	{
		// A managed buffer cannot be dynamic; the renderer's DISCARD /
		// NOOVERWRITE locks work on it as plain ones (NGPDeviceDynVB.cpp).
		D3DPOOL movedPool = NGP_DynVBPool();
		DWORD nMovedUsage = movedPool == D3DPOOL_MANAGED ? (nUsage & ~D3DUSAGE_DYNAMIC) : nUsage;
		hr = s_pfnCreateVertexBuffer(pDev, nLength, nMovedUsage, nFVF, movedPool, ppVB, pShared);
		if (SUCCEEDED(hr))
		{
			if (ppVB)
				NGP_Track(*ppVB, NGP_RES_VB_MOVED, _ReturnAddress(), nLength);
			if (movedPool == D3DPOOL_SYSTEMMEM)
				s_nDynVBSysMem++;
			if (++s_nDynVBMoved <= 10 || (s_nDynVBMoved % 100) == 0)
			{
				char szFrom[96];
				NGP_AddrName(_ReturnAddress(), szFrom, sizeof(szFrom));
				NGP_WatchLog("dynamic vertex buffer of %u bytes in %s memory (from %s; %d so far, %d alive)",
					nLength, NGP_DynVBPoolName(), szFrom, s_nDynVBMoved, NGP_ResAlive(NGP_RES_VB_MOVED));
			}
			return hr;
		}
		NGP_CreateFailed(movedPool == D3DPOOL_MANAGED ? "CreateVertexBuffer (managed, video memory next)"
			: "CreateVertexBuffer (system memory, video memory next)", hr, _ReturnAddress());
	}
	hr = s_pfnCreateVertexBuffer(pDev, nLength, nUsage, nFVF, pool, ppVB, pShared);
	if (FAILED(hr))
		NGP_CreateFailed("CreateVertexBuffer", hr, _ReturnAddress());
	if (SUCCEEDED(hr) && pool == D3DPOOL_DEFAULT && ppVB)
		NGP_Track(*ppVB, NGP_RES_VB | (((nUsage & D3DUSAGE_DYNAMIC) && NGP_ResTraceOn()) ? NGP_RES_TRACED : 0),
			_ReturnAddress(), nLength);
	if (SUCCEEDED(hr) && pool == D3DPOOL_DEFAULT && s_nTestStage == NGP_TEST_NESTED_CHECK && NGP_NestGuardDepth() > 0)
	{
		// autotest: a device check in the middle of the object restore, with
		// objects made, as the leaf buffer restore makes it
		s_nTestStage = NGP_TEST_NESTED_FAKE;
		NGP_WatchLog("test: device check inside the object restore (after a %u-byte vertex buffer)", nLength);
		NGP_CallCheckDeviceLost();
		if (s_nTestStage == NGP_TEST_NESTED_FAKE)
			s_nTestStage = NGP_TEST_IDLE;  // TestCooperativeLevel was not called
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateIndexBuffer(IDirect3DDevice9 *pDev, UINT nLength, DWORD nUsage, D3DFORMAT fmt,
	D3DPOOL pool, IDirect3DIndexBuffer9 **ppIB, HANDLE *pShared)
{
	HRESULT hr = s_pfnCreateIndexBuffer(pDev, nLength, nUsage, fmt, pool, ppIB, pShared);
	if (FAILED(hr))
		NGP_CreateFailed("CreateIndexBuffer", hr, _ReturnAddress());
	if (SUCCEEDED(hr) && pool == D3DPOOL_DEFAULT && ppIB)
		NGP_Track(*ppIB, NGP_RES_IB, _ReturnAddress(), nLength);
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateRenderTarget(IDirect3DDevice9 *pDev, UINT w, UINT h, D3DFORMAT fmt,
	D3DMULTISAMPLE_TYPE ms, DWORD nMsQuality, BOOL bLockable, IDirect3DSurface9 **ppSurf, HANDLE *pShared)
{
	HRESULT hr = s_pfnCreateRenderTarget(pDev, w, h, fmt, ms, nMsQuality, bLockable, ppSurf, pShared);
	if (SUCCEEDED(hr) && ppSurf)
		NGP_Track(*ppSurf, NGP_RES_RENDERTARGET, _ReturnAddress(), (w << 16) | (h & 0xFFFF));
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateDepthStencilSurface(IDirect3DDevice9 *pDev, UINT w, UINT h, D3DFORMAT fmt,
	D3DMULTISAMPLE_TYPE ms, DWORD nMsQuality, BOOL bDiscard, IDirect3DSurface9 **ppSurf, HANDLE *pShared)
{
	HRESULT hr = s_pfnCreateDepthStencilSurface(pDev, w, h, fmt, ms, nMsQuality, bDiscard, ppSurf, pShared);
	if (SUCCEEDED(hr) && ppSurf)
		NGP_Track(*ppSurf, NGP_RES_DEPTH, _ReturnAddress(), (w << 16) | (h & 0xFFFF));
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateOffscreenPlainSurface(IDirect3DDevice9 *pDev, UINT w, UINT h, D3DFORMAT fmt,
	D3DPOOL pool, IDirect3DSurface9 **ppSurf, HANDLE *pShared)
{
	HRESULT hr = s_pfnCreateOffscreenPlainSurface(pDev, w, h, fmt, pool, ppSurf, pShared);
	if (SUCCEEDED(hr) && pool == D3DPOOL_DEFAULT && ppSurf)
		NGP_Track(*ppSurf, NGP_RES_OFFSCREEN, _ReturnAddress(), (w << 16) | (h & 0xFFFF));
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateAdditionalSwapChain(IDirect3DDevice9 *pDev, D3DPRESENT_PARAMETERS *pPP,
	IDirect3DSwapChain9 **ppSwap)
{
	HRESULT hr = s_pfnCreateAdditionalSwapChain(pDev, pPP, ppSwap);
	if (SUCCEEDED(hr) && ppSwap)
		NGP_Track(*ppSwap, NGP_RES_SWAPCHAIN, _ReturnAddress(), 0);
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateStateBlock(IDirect3DDevice9 *pDev, D3DSTATEBLOCKTYPE type, IDirect3DStateBlock9 **ppSB)
{
	HRESULT hr = s_pfnCreateStateBlock(pDev, type, ppSB);
	if (SUCCEEDED(hr) && ppSB)
		NGP_Track(*ppSB, NGP_RES_STATEBLOCK, _ReturnAddress(), 0);
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookEndStateBlock(IDirect3DDevice9 *pDev, IDirect3DStateBlock9 **ppSB)
{
	HRESULT hr = s_pfnEndStateBlock(pDev, ppSB);
	if (SUCCEEDED(hr) && ppSB)
		NGP_Track(*ppSB, NGP_RES_STATEBLOCK, _ReturnAddress(), 0);
	return hr;
}

static HRESULT STDMETHODCALLTYPE NGP_HookCreateQuery(IDirect3DDevice9 *pDev, D3DQUERYTYPE type, IDirect3DQuery9 **ppQuery)
{
	HRESULT hr = s_pfnCreateQuery(pDev, type, ppQuery);
	if (SUCCEEDED(hr) && ppQuery && *ppQuery)  // ppQuery NULL: a support check
		NGP_Track(*ppQuery, NGP_RES_QUERY, _ReturnAddress(), 0);
	return hr;
}

//////////////////////////////////////////////////////////////////////
// Device vtable

struct NGP_DevHook
{
	int nSlot;
	void *pHook;
	void **ppOrig;          // the s_pfn* original it calls
	const char *pszName;
};

#define NGP_DEV_HOOK(method, hook, orig_var) \
	{ NGP_SLOT(IDirect3DDevice9Vtbl, method), (void *)hook, (void **)&orig_var, #method }

static NGP_DevHook s_aDevHook[] =
{
	NGP_DEV_HOOK(TestCooperativeLevel, NGP_HookTCL, s_pfnTCL),
	NGP_DEV_HOOK(Reset, NGP_HookReset, s_pfnReset),
	NGP_DEV_HOOK(Present, NGP_HookPresent, s_pfnPresent),
	NGP_DEV_HOOK(CreateTexture, NGP_HookCreateTexture, s_pfnCreateTexture),
	NGP_DEV_HOOK(CreateVolumeTexture, NGP_HookCreateVolumeTexture, s_pfnCreateVolumeTexture),
	NGP_DEV_HOOK(CreateCubeTexture, NGP_HookCreateCubeTexture, s_pfnCreateCubeTexture),
	NGP_DEV_HOOK(CreateVertexBuffer, NGP_HookCreateVertexBuffer, s_pfnCreateVertexBuffer),
	NGP_DEV_HOOK(CreateIndexBuffer, NGP_HookCreateIndexBuffer, s_pfnCreateIndexBuffer),
	NGP_DEV_HOOK(CreateRenderTarget, NGP_HookCreateRenderTarget, s_pfnCreateRenderTarget),
	NGP_DEV_HOOK(CreateDepthStencilSurface, NGP_HookCreateDepthStencilSurface, s_pfnCreateDepthStencilSurface),
	NGP_DEV_HOOK(CreateOffscreenPlainSurface, NGP_HookCreateOffscreenPlainSurface, s_pfnCreateOffscreenPlainSurface),
	NGP_DEV_HOOK(CreateAdditionalSwapChain, NGP_HookCreateAdditionalSwapChain, s_pfnCreateAdditionalSwapChain),
	NGP_DEV_HOOK(CreateStateBlock, NGP_HookCreateStateBlock, s_pfnCreateStateBlock),
	NGP_DEV_HOOK(EndStateBlock, NGP_HookEndStateBlock, s_pfnEndStateBlock),
	NGP_DEV_HOOK(CreateQuery, NGP_HookCreateQuery, s_pfnCreateQuery)
};
#define NGP_DEV_HOOKS (int)(sizeof(s_aDevHook) / sizeof(s_aDevHook[0]))

static HMODULE s_hD3D9 = NULL;
static void *s_pDevice = NULL;          // the device the hooks went into
static bool s_bArmed = false;
static unsigned int s_nForeignSlots = 0;  // bit per s_aDevHook entry: logged once

static bool NGP_InModule(void *pAddr, HMODULE hMod)
{
	MEMORY_BASIC_INFORMATION mbi;
	return pAddr && hMod && VirtualQuery(pAddr, &mbi, sizeof(mbi)) && (HMODULE)mbi.AllocationBase == hMod;
}

// Hooks every device slot that is not hooked; returns how many it patched.
// d3d9 keeps the device's vtable per device and rewrites slots of it when the
// device state changes (seen after a failed Reset), so this runs every frame
// and before every retry; the d3d9 code then in the slot is the original to
// call. A slot pointing elsewhere after the first hook belongs to another
// hook chained on top of ours (an overlay): hooking over it again would make
// the two call each other, so it stays.
static int NGP_HookDevice(void *pD3DDevice)
{
	void **pVtbl = (void **)((IDirect3DDevice9 *)pD3DDevice)->lpVtbl;
	int nPatched = 0;
	for (int i = 0; i < NGP_DEV_HOOKS; i++)
	{
		NGP_DevHook &h = s_aDevHook[i];
		void **ppSlot = &pVtbl[h.nSlot];
		void *pNow = *ppSlot;
		if (pNow == h.pHook)
			continue;
		if (*h.ppOrig && !NGP_InModule(pNow, s_hD3D9))
		{
			if (!(s_nForeignSlots & (1u << i)))
			{
				s_nForeignSlots |= 1u << i;
				char szNow[96];
				NGP_AddrName(pNow, szNow, sizeof(szNow));
				NGP_WatchLog("%s now goes to %s (another hook on top of ours): left as it is", h.pszName, szNow);
			}
			continue;
		}
		*h.ppOrig = pNow;
		if (NGP_PatchSlot(ppSlot, h.pHook))
			nPatched++;
	}
	return nPatched;
}

// Puts the originals back into the slots that still hold our hooks.
static int NGP_UnhookDevice(void *pD3DDevice)
{
	void **pVtbl = (void **)((IDirect3DDevice9 *)pD3DDevice)->lpVtbl;
	int nRestored = 0;
	for (int i = 0; i < NGP_DEV_HOOKS; i++)
	{
		void **ppSlot = &pVtbl[s_aDevHook[i].nSlot];
		if (*ppSlot == s_aDevHook[i].pHook && *s_aDevHook[i].ppOrig && NGP_PatchSlot(ppSlot, *s_aDevHook[i].ppOrig))
			nRestored++;
	}
	return nRestored;
}

// Only the retail Direct3D 9 renderer: with r_Driver=Direct3D8 or OpenGL the
// object is not an IDirect3DDevice9 and its slots mean other methods.
static bool NGP_IsD3D9Device(void *pD3DDevice)
{
	s_hD3D9 = GetModuleHandleA("d3d9.dll");
	if (!GetModuleHandleA("XRenderD3D9.dll") || !s_hD3D9)
		return false;
	void **pVtbl = *(void ***)pD3DDevice;
	return NGP_InModule(pVtbl[0], s_hD3D9);
}

void NGP_DeviceWatchTick(void *pD3DDevice, void *pRenderer, void *hWnd, NGP_DeviceWatchLogFn pfnLog)
{
	static bool s_bChecked = false;
	static bool s_bOff = false;
	static int s_nRehooks = 0;
	if (!pD3DDevice || s_bShutDown)
		return;
	NGP_WatchSetLog(pfnLog);
	if (!s_bChecked)
	{
		s_bChecked = true;
		s_bOff = !NGP_IsD3D9Device(pD3DDevice);
		if (s_bOff)
			NGP_WatchLog("off: not the Direct3D 9 renderer");
		else
			NGP_ResTrackInit();
	}
	if (s_bOff)
		return;
	int nLeft = NGP_NestGuardRepair();  // the frame tick never runs inside Reset3DEnvironment
	if (nLeft)
		NGP_WatchLog("nested reset guard: %d Reset3DEnvironment count(s) left over, set back to 0", nLeft);
	if (s_pDevice && pD3DDevice != s_pDevice)
	{
		NGP_ResTrackClear();
		NGP_WatchLog("device changed (%p -> %p): tracked resources forgotten", s_pDevice, pD3DDevice);
	}
	s_pDevice = pD3DDevice;
	int nPatched = NGP_HookDevice(pD3DDevice);
	if (!s_bArmed)
	{
		s_bArmed = true;
		char szReset[96];
		NGP_AddrName((void *)s_pfnReset, szReset, sizeof(szReset));
		NGP_WatchLog("armed: device %p, %d slots hooked (Reset was %s); default-pool resources tracked from now on",
			pD3DDevice, nPatched, szReset);
		NGP_WatchLog("Reset recovery %s", NGP_ArmResetRecovery(pRenderer, pD3DDevice));
		NGP_WatchLog("device retry %s", NGP_ArmRetry(pRenderer));
		NGP_WatchLog("nested reset guard %s",
			s_pbObjectsRestored ? NGP_NestGuardArm(s_pReset3DFunc) : "off: Reset3DEnvironment not found");
		NGP_WatchLog("pool check after a failed Reset %s",
			s_pInvalidate ? NGP_PoolCheckArm(s_pInvalidate) : "off: Reset3DEnvironment not found");
		NGP_WatchLog("render list guard %s",
			s_pfnCheckDeviceLost ? NGP_ListGuardArm(pRenderer) : "off: CheckDeviceLost not found");
	}
	else if (nPatched && (++s_nRehooks <= 20 || (s_nRehooks % 100) == 0))
		NGP_WatchLog("re-hooked %d device slots (d3d9 rewrote its device vtable; %d times)", nPatched, s_nRehooks);
	NGP_WatchWindow((HWND)hWnd);
	NGP_FrameHealthTick(s_nResets);
}

void NGP_DeviceWatchGetStats(NGP_DeviceWatchStats *pStats)
{
	pStats->nResets = s_nResets;
	pStats->nResetFails = s_nResetFailsTotal;
	pStats->nNestedChecks = s_nNestedChecks;
	pStats->nNestCalls = NGP_NestGuardCalls();
	pStats->nNestGuard = NGP_NestGuardOn() ? 1 : 0;
	pStats->nTestPending = s_nTestStage != NGP_TEST_IDLE ? 1 : 0;
	pStats->nOwedResets = s_nOwedResets;
	pStats->nFirstWinW = (int)s_nFirstWinW;
	pStats->nFirstWinH = (int)s_nFirstWinH;
	pStats->nPoolCheck = NGP_PoolCheckState();
	NGP_PoolCheckCounts(&pStats->nStandIns, &pStats->nStandInsPassed);
	pStats->nDeviceLost = s_pbDeviceLost ? (*s_pbDeviceLost ? 1 : 0) : -1;
	pStats->nRehookedAtReset = s_nRehookedAtReset;
	pStats->nDynVBMoved = s_nDynVBMoved;
	pStats->nDynVBSysMem = s_nDynVBSysMem;
	pStats->nDynVBAlive = NGP_ResAlive(NGP_RES_VB_MOVED);
	pStats->nDynVBManaged = NGP_DynVBPool() == D3DPOOL_MANAGED ? 1 : 0;
	pStats->nListGuard = NGP_ListGuardState();
	NGP_ListGuardCounts(&pStats->nListChecks, &pStats->nListResets, &pStats->nSkinResets);
	pStats->pszLastResetFrom = NGP_ResetOriginText();
}

int NGP_DeviceWatchReady()
{
	if (!s_bArmed || s_bShutDown || !s_pDevice || !s_pfnTCL)
		return -1;
	if (s_nInReset > 0 || FAILED(s_hrLastReset) || (s_pbDeviceLost && *s_pbDeviceLost))
		return 0;
	// the original method: the hook would log a change the renderer never saw
	return SUCCEEDED(s_pfnTCL((IDirect3DDevice9 *)s_pDevice)) ? 1 : 0;
}

bool NGP_DeviceWatchTest(int nScenario)
{
	if (nScenario == NGP_DEVTEST_CANCEL)
	{
		if (s_nTestStage != NGP_TEST_IDLE || s_bTestFailVideoTexture || s_bTestOwedOutside)
			NGP_WatchLog("test: the staged scenario dropped");
		s_nTestStage = NGP_TEST_IDLE;
		s_bTestFailVideoTexture = false;
		s_bTestOwedOutside = false;
		return true;
	}
	if (nScenario == NGP_DEVTEST_FAIL_VIDEO_TEXTURE)
	{
		if (!s_bArmed || s_bShutDown)
			return false;
		s_bTestFailVideoTexture = true;
		NGP_WatchLog("test: the next managed X8R8G8B8 texture fails to be made");
		return true;
	}
	if (!s_bArmed || s_bShutDown || !NGP_NestGuardCalls() || !s_pfnCheckDeviceLost)
		return false;
	const char *pszName;
	switch (nScenario)
	{
	case NGP_DEVTEST_NESTED:
		s_nTestStage = NGP_TEST_START;
		s_nTestAfterStart = NGP_TEST_NESTED_CHECK;
		pszName = "nested device check";
		break;
	case NGP_DEVTEST_DOUBLE:
		s_nTestStage = NGP_TEST_START;
		s_nTestAfterStart = NGP_TEST_LATE;
		pszName = "double loss";
		break;
	case NGP_DEVTEST_DOUBLE_NEXT:
		s_nTestStage = NGP_TEST_LATE;
		pszName = "second loss inside the next reset";
		break;
	case NGP_DEVTEST_RESET:
		s_nTestStage = NGP_TEST_START;
		s_nTestAfterStart = NGP_TEST_IDLE;
		pszName = "reset";
		break;
	case NGP_DEVTEST_IN_LIST:
	case NGP_DEVTEST_IN_SKIN:
		if (NGP_ListGuardState() < 0)
			return false;  // no render list level to test with
		s_nTestStage = nScenario == NGP_DEVTEST_IN_LIST ? NGP_TEST_IN_LIST : NGP_TEST_IN_SKIN;
		s_bTestOwedOutside = false;
		pszName = nScenario == NGP_DEVTEST_IN_LIST ? "device check inside a render list"
			: "device check inside the skinning (CryAnimation on the stack)";
		break;
	default:
		return false;
	}
	int nPool = NGP_PoolCheckState();
	int nList = NGP_ListGuardState();
	NGP_WatchLog("test: %s armed (guard %s, pool check stand-in %s, render list guard %s)", pszName,
		NGP_NestGuardOn() ? "on" : "off", nPool > 0 ? "on" : (nPool == 0 ? "off" : "not armed"),
		nList > 0 ? "on" : (nList == 0 ? "off" : "not armed"));
	return true;
}

// Keeps CryGame.dll loaded until the process ends: a reference of our own.
static void NGP_PinCryGame()
{
	MEMORY_BASIC_INFORMATION mbi;
	char szPath[MAX_PATH];
	if (VirtualQuery((void *)NGP_PinCryGame, &mbi, sizeof(mbi))
		&& GetModuleFileNameA((HMODULE)mbi.AllocationBase, szPath, sizeof(szPath)))
		LoadLibraryA(szPath);
}

void NGP_DeviceWatchShutdown(void *pD3DDevice)
{
	if (s_bShutDown)
		return;
	s_bShutDown = true;
	if (!s_bArmed)
		return;
	// no more retries or recovery: the renderer goes away after the game
	s_pfnCheckDeviceLost = NULL;
	s_pbDeviceLost = NULL;
	s_pbObjectsRestored = NULL;
	s_nTestStage = NGP_TEST_IDLE;
	NGP_ListGuardShutdown();
	bool bWindow = NGP_UnwatchWindow();
	bool bDevice = pD3DDevice && pD3DDevice == s_pDevice;
	int nDevice = bDevice ? NGP_UnhookDevice(pD3DDevice) : 0;
	int nRelease = NGP_ResTrackUnhook();
	int nCalls = NGP_NestGuardCalls();
	int nCallsBack = NGP_NestGuardDisarm();
	int nPoolLeft = 0;
	int nPool = NGP_PoolCheckUnhook(&nPoolLeft);
	bool bPin = !bWindow || !bDevice || nCallsBack != nCalls || nPoolLeft;
	if (bPin)
		NGP_PinCryGame();
	NGP_WatchLog("shut down: %d device, %d Release and %d pool check slots, %d Reset3DEnvironment calls restored%s%s",
		nDevice, nRelease, nPool, nCallsBack, bWindow ? "" : "; another subclass sits on the game window",
		bPin ? "; CryGame.dll stays loaded to the end (a hook could not be taken off)" : "");
	NGP_WatchSetLog(NULL);
}
