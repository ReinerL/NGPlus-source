//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch: no Reset while a render list is open, where
// each Reset came from, and the frames after one (CRYGAME_DLL_SPEC.md,
// section 34; NGPDeviceWatchInt.h).
//
// The retail renderer checks its device (CheckDeviceLost, which resets a
// device that reports DEVICENOTRESET right there) at four places: BeginFrame,
// after Present, at the start of every render list flush (EF_PipeLine), and
// in EF_Query(EFQ_DeviceLost), which WaitForDevice asks in every
// CreateBuffer. The last two run while a render list is open (EF_StartEf ..
// EF_EndEf3D: the frame's render items and the characters' skinning in
// flight). CryModelSubmesh::Deform (retail CryAnimation) keeps its leaf
// buffer's CVertexBuffer in a local across RealizeDecals, which can make a
// buffer: a Reset there deletes that CVertexBuffer (InvalidateDeviceObjects
// unloads every dynamic leaf buffer) and Deform's UpdateBuffer then writes
// the skinned vertices through the freed object. While a render list is
// open, NGP_HookTCL answers a device check of the renderer that reports
// DEVICENOTRESET (the one result that makes CheckDeviceLost reset) with
// D3D_OK (NGPDeviceWatch.cpp): the frame ends on the lost device, and the
// next check outside the lists (after Present, BeginFrame, the retry timer)
// resets. DEVICELOST goes on unchanged: the renderer marks the device lost
// and WaitForDevice waits for the player, as in vanilla. A render list level
// left above 0 at three frame starts in a row turns the guard off.
// NGP_RESET_LIST_GUARD=0 in the environment passes the real result on
// (vanilla), for comparisons; the counting and the log stay.
//////////////////////////////////////////////////////////////////////

#define CINTERFACE
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <d3d9.h>
#include "NGPDeviceWatchInt.h"

#define NGP_REND_EFQUERY_SLOT	124		// IRenderer::EF_Query in the renderer's vtable
#define NGP_EFQ_RECURSE_LEVEL	19		// EFQ_RecurseLevel (IRenderer.h): SRendItem::m_RecurseLevel
#define NGP_REND_VB_CUR			0xA7DC	// int m_CurVertBufferSize
#define NGP_REND_VB_MAX			0xA7D8	// int m_MaxVertBufferSize (d3d9_pip_buff_size MB)

// thiscall EF_Query(int nQuery, int nParam), callee pops: a __fastcall
// pointer is call-compatible (ecx = this, edx unused, the rest on the stack)
typedef void *(__fastcall *NGP_PFN_EFQUERY)(void *pThis, void *pEdx, int nQuery, int nParam);
static NGP_PFN_EFQUERY s_pfnEFQuery = NULL;   // NULL: the guard is not armed
static void *s_pGuardRenderer = NULL;
static bool s_bListGuard = false;            // failed checks inside a render list answered D3D_OK
static int s_nListChecks = 0;                // DEVICENOTRESET checks inside a render list
static int s_nListResets = 0;                // Resets that began inside a render list
static int s_nSkinResets = 0;                // Resets that began with CryAnimation on the stack
static bool s_bBudget = false;               // the vertex budget fields are where CreateBuffer reads them

const char *NGP_ListGuardArm(void *pRenderer)
{
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod || !pRenderer)
		return "off: no renderer";
	void *pfn = (*(void ***)pRenderer)[NGP_REND_EFQUERY_SLOT];
	MEMORY_BASIC_INFORMATION mbi;
	if (!pfn || !VirtualQuery(pfn, &mbi, sizeof(mbi)) || (HMODULE)mbi.AllocationBase != hMod)
		return "off: the renderer's EF_Query slot is not in XRenderD3D9.dll";
	int nLevel = (int)(INT_PTR)((NGP_PFN_EFQUERY)pfn)(pRenderer, NULL, NGP_EFQ_RECURSE_LEVEL, 0);
	if (nLevel != 0)
	{
		static char szWhy[96];
		_snprintf(szWhy, sizeof(szWhy) - 1, "off: EF_Query(EFQ_RecurseLevel) is %d outside the frame, not 0", nLevel);
		szWhy[sizeof(szWhy) - 1] = 0;
		return szWhy;
	}
	s_pfnEFQuery = (NGP_PFN_EFQUERY)pfn;
	s_pGuardRenderer = pRenderer;
	char sz[8];
	DWORD n = GetEnvironmentVariableA("NGP_RESET_LIST_GUARD", sz, sizeof(sz));
	s_bListGuard = !(n && n < sizeof(sz) && sz[0] == '0');
	return s_bListGuard ? "on" : "counting only (NGP_RESET_LIST_GUARD=0): checks inside a render list get the real result";
}

void NGP_ListGuardShutdown()
{
	s_pfnEFQuery = NULL;
	s_pGuardRenderer = NULL;
	s_bListGuard = false;
	s_bBudget = false;
}

int NGP_RenderListDepth()
{
	if (!s_pfnEFQuery || !s_pGuardRenderer)
		return 0;
	return (int)(INT_PTR)s_pfnEFQuery(s_pGuardRenderer, NULL, NGP_EFQ_RECURSE_LEVEL, 0);
}

int NGP_ListGuardState()
{
	if (!s_pfnEFQuery)
		return -1;
	return s_bListGuard ? 1 : 0;
}

bool NGP_ListGuardOn()
{
	return s_pfnEFQuery && s_bListGuard;
}

void NGP_ListGuardCountCheck()
{
	s_nListChecks++;
}

void NGP_ListGuardCounts(int *pnChecks, int *pnListResets, int *pnSkinResets)
{
	*pnChecks = s_nListChecks;
	*pnListResets = s_nListResets;
	*pnSkinResets = s_nSkinResets;
}

//////////////////////////////////////////////////////////////////////
// The stack: return-address candidates (values just after a call in a
// loaded module's code), named where the retail renderer's call sites are
// known.

#define NGP_STACK_SCAN		0x4000	// bytes of the stack above the scan
#define NGP_STACK_MODULES	9

struct NGP_StackModule
{
	const char *pszName;
	unsigned char *pBase, *pEnd;
};
static NGP_StackModule s_aStackMod[NGP_STACK_MODULES] =
{
	{ "XRenderD3D9.dll" }, { "CryAnimation.dll" }, { "Cry3DEngine.dll" }, { "CrySystem.dll" },
	{ "CryEntitySystem.dll" }, { "CryScriptSystem.dll" }, { "FarCry.exe" }, { "d3d9.dll" }, { NULL }
};
#define NGP_SMOD_RENDERER	0
#define NGP_SMOD_ANIMATION	1
#define NGP_SMOD_D3D9		7
#define NGP_SMOD_SELF		8	// CryGame.dll, by an address of ours

// The retail renderer's call sites, by return address: the device checks,
// what waits for the device, the resets. Checked against the code bytes
// before the return address once (an E8 rel32 call: its opcode 5 bytes
// before, the rel32 not compared: the watch patches some); a site whose
// bytes differ (another build) is left out and shows as an offset.
struct NGP_StackLabel
{
	unsigned int nRet;
	const char *pCall;
	int nCall;
	const char *pszName;
	bool bOk;
};
static NGP_StackLabel s_aLabel[] =
{
	{ 0x5047C, "\xFF\x51\x40", 3, "Reset3DEnvironment" },
	{ 0x660F1, "\xE8", 1, "CheckDeviceLost" },
	{ 0x65C49, "\xE8", 1, "Reset after loading" },
	{ 0x65E2A, "\xE8", 1, "ChangeResolution" },
	{ 0x6B467, "\xFF\x90\x64\x03\x00\x00", 6, "BeginFrame" },
	{ 0x6F9E6, "\xFF\x92\x64\x03\x00\x00", 6, "after Present" },
	{ 0x390F2, "\xFF\x90\x64\x03\x00\x00", 6, "EF_PipeLine (a render list flush)" },
	{ 0x789B9, "\xFF\x90\x64\x03\x00\x00", 6, "EF_Query(EFQ_DeviceLost)" },
	{ 0x65B90, "\xFF\x90\xF0\x01\x00\x00", 6, "WaitForDevice" },
	{ 0x65C04, "\xFF\x92\xF0\x01\x00\x00", 6, "WaitForDevice" },
	{ 0x65829, "\xFF\x92\xBC\x03\x00\x00", 6, "CreateBuffer" },
	{ 0x65627, "\xFF\x92\xBC\x03\x00\x00", 6, "CreateBuffer (stream)" },
	{ 0x39622, "\xE8", 1, "EF_ObjectChange (render items)" },
	{ 0x2A3F0, "\xFF\x52\x64", 3, "mfCheckUpdate (skinning)" },
	{ 0x3B724, "\xE8", 1, "EF_EndEf3D" },
};
#define NGP_STACK_LABELS (int)(sizeof(s_aLabel) / sizeof(s_aLabel[0]))
static bool s_bStackInit = false;

static void NGP_StackInit()
{
	if (s_bStackInit)
		return;
	s_bStackInit = true;
	for (int m = 0; m < NGP_STACK_MODULES; m++)
	{
		HMODULE hMod = NULL;
		if (m == NGP_SMOD_SELF)
		{
			MEMORY_BASIC_INFORMATION mbi;
			if (VirtualQuery((void *)NGP_StackInit, &mbi, sizeof(mbi)))
				hMod = (HMODULE)mbi.AllocationBase;
			s_aStackMod[m].pszName = "CryGame.dll";
		}
		else
			hMod = GetModuleHandleA(s_aStackMod[m].pszName);
		if (!hMod)
			continue;
		IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
		IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
		s_aStackMod[m].pBase = (unsigned char *)hMod;
		s_aStackMod[m].pEnd = (unsigned char *)hMod + pNt->OptionalHeader.SizeOfImage;
	}
	unsigned char *pRend = s_aStackMod[NGP_SMOD_RENDERER].pBase;
	for (int i = 0; i < NGP_STACK_LABELS; i++)
	{
		NGP_StackLabel &l = s_aLabel[i];
		unsigned char *pRet = pRend ? pRend + l.nRet : NULL;
		bool bRel32 = l.nCall == 1 && (unsigned char)l.pCall[0] == 0xE8;
		l.bOk = pRet && pRet < s_aStackMod[NGP_SMOD_RENDERER].pEnd
			&& !memcmp(pRet - (bRel32 ? 5 : l.nCall), l.pCall, l.nCall);
	}
}

// The module index of a code address, or -1.
static int NGP_StackModuleOf(const unsigned char *p)
{
	for (int m = 0; m < NGP_STACK_MODULES; m++)
		if (s_aStackMod[m].pBase && p >= s_aStackMod[m].pBase + 0x1000 && p < s_aStackMod[m].pEnd)
			return m;
	return -1;
}

// True when the bytes before p end a call instruction (E8 rel32, FF /2).
static bool NGP_AfterCall(const unsigned char *p)
{
	if (p[-5] == 0xE8)
		return true;
	if (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10 && (p[-1] & 0xC0) != 0x40 && (p[-1] & 0xC0) != 0x80)
		return true;  // call reg / [reg]
	if (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10)
		return true;  // call [reg+disp8], [sib]
	if (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10)
		return true;  // call [reg+disp32], [disp32]
	if (p[-4] == 0xFF && (p[-3] & 0x38) == 0x10)
		return true;  // call [sib+disp8]
	if (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10)
		return true;  // call [sib+disp32]
	return false;
}

// Return-address candidates on this thread's stack, newest first, in
// s_apScan with the module of each in s_anScanMod; CryGame's own frames (the
// hooks, the scan's callers) are left out. File statics, not locals: arrays
// on the stack would lie in the range scanned and the scan would read back
// what it just wrote. The stack top is the thread's StackBase (TIB); a code
// page that cannot be read ends the scan. pFrom (a hook's own return address
// slot, NULL: this function's esp) is where the scan starts: below it lie
// the hooks' frames, whose locals not yet written hold return addresses that
// earlier calls at that depth left there (the frame's Lua calls showed in
// the origin of Resets after Present, 2026-10-28). Frames above it can hold
// such values too: the names at the head are call sites, the rest hints.
#define NGP_SCAN_MAX	64
static unsigned char *s_apScan[NGP_SCAN_MAX];
static int s_anScanMod[NGP_SCAN_MAX];

static int NGP_StackReturns(const void *pFrom)
{
	NGP_StackInit();
	unsigned char *pEsp, *pTop;
	__asm
	{
		mov pEsp, esp
		mov eax, fs:[4]
		mov pTop, eax
	}
	if (pFrom && (const unsigned char *)pFrom > pEsp && (const unsigned char *)pFrom < pTop)
		pEsp = (unsigned char *)pFrom;
	unsigned char *pEnd = pEsp + NGP_STACK_SCAN;
	if (pEnd > pTop || pEnd < pEsp)
		pEnd = pTop;
	int n = 0;
	__try
	{
		for (unsigned char **pp = (unsigned char **)pEsp; (unsigned char *)(pp + 1) <= pEnd && n < NGP_SCAN_MAX; pp++)
		{
			unsigned char *p = *pp;
			int m = NGP_StackModuleOf(p);
			if (m < 0 || m == NGP_SMOD_SELF || !NGP_AfterCall(p))
				continue;
			s_apScan[n] = p;
			s_anScanMod[n] = m;
			n++;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
	return n;
}

bool NGP_StackHasCryAnimation(const void *pFrom)
{
	int n = NGP_StackReturns(pFrom);
	for (int i = 0; i < n; i++)
		if (s_anScanMod[i] == NGP_SMOD_ANIMATION)
			return true;
	return false;
}

static const char *NGP_StackLabelOf(const unsigned char *p)
{
	unsigned char *pRend = s_aStackMod[NGP_SMOD_RENDERER].pBase;
	for (int i = 0; i < NGP_STACK_LABELS; i++)
		if (s_aLabel[i].bOk && p == pRend + s_aLabel[i].nRet)
			return s_aLabel[i].pszName;
	return NULL;
}

//////////////////////////////////////////////////////////////////////
// Where a Reset came from

static char s_szOrigin[640];
static bool s_bOriginInList = false;

static void NGP_OriginAdd(char *&p, int &nLeft, const char *pszFmt, const char *pszArg)
{
	if (nLeft <= 1)
		return;
	int n = _snprintf(p, nLeft - 1, pszFmt, pszArg);
	if (n < 0)
		n = nLeft - 1;
	p += n;
	nLeft -= n;
	*p = 0;
}

void NGP_ResetOriginCollect(bool bRetry, const void *pFrom)
{
	int n = NGP_StackReturns(pFrom);
	int nList = NGP_RenderListDepth();
	char *p = s_szOrigin;
	int nLeft = sizeof(s_szOrigin);
	s_szOrigin[0] = 0;
	const char *pszLast = NULL;
	int nForeign = 0;
	bool bAnim = false;
	for (int i = 0; i < n; i++)
	{
		if (s_anScanMod[i] == NGP_SMOD_ANIMATION)
			bAnim = true;
		if (s_anScanMod[i] == NGP_SMOD_D3D9 || nForeign >= 5)
			continue;
		if (s_anScanMod[i] == NGP_SMOD_RENDERER)
		{
			const char *pszName = NGP_StackLabelOf(s_apScan[i]);
			if (pszName && pszName != pszLast)
			{
				NGP_OriginAdd(p, nLeft, s_szOrigin[0] ? " <- %s" : "%s", pszName);
				pszLast = pszName;
			}
			continue;
		}
		char szAddr[96];
		NGP_AddrName(s_apScan[i], szAddr, sizeof(szAddr));
		NGP_OriginAdd(p, nLeft, s_szOrigin[0] ? " <- %s" : "%s", szAddr);
		pszLast = NULL;
		nForeign++;
	}
	if (bRetry)
		NGP_OriginAdd(p, nLeft, "%s", "; the retry timer");
	if (nList > 0)
	{
		char szList[48];
		_snprintf(szList, sizeof(szList) - 1, "; inside a render list (level %d)", nList);
		szList[sizeof(szList) - 1] = 0;
		NGP_OriginAdd(p, nLeft, "%s", szList);
	}
	if (!s_szOrigin[0])
		NGP_OriginAdd(p, nLeft, "%s", "unknown");
	s_bOriginInList = nList > 0;
	if (s_bOriginInList)
		s_nListResets++;
	if (bAnim)
		s_nSkinResets++;
}

const char *NGP_ResetOriginText()
{
	return s_szOrigin;
}

bool NGP_ResetOriginInList()
{
	return s_bOriginInList;
}

//////////////////////////////////////////////////////////////////////
// The frames after a Reset

#define NGP_FH_FRAMES		300		// frames logged after a Reset
#define NGP_FH_GROUP		30		// frames a line
#define NGP_FH_SLOW_MS		2000.0	// a frame this long is logged at any time
#define NGP_FH_SLOW_LINES	20
#define NGP_FH_STUCK_FRAMES	3		// frame starts in a row with a render list open: the guard goes off

static LARGE_INTEGER s_qFreq, s_qLast;
static int s_nFHResets = -1;       // Resets at the last tick
static int s_nFHLeft = 0;          // frames still to log
static int s_nFHFrame = 0;         // frames since the Reset
static int s_nFHGroup = 0;         // frames in the group
static double s_dFHSum = 0, s_dFHMax = 0;
static int s_nFHMaxLevel = 0;      // the highest render list level at a frame start in the group
static int s_nCountVB = 0, s_nCountTCL = 0;  // vertex buffers made, device checks (all callers)
static int s_nFHVB0 = 0, s_nFHTCL0 = 0;
static int s_nSlowLines = 0;
static int s_nLevelLines = 0;
static int s_nStuckFrames = 0;     // frame starts in a row with the render list level above 0

// Finds the vertex budget fields where CreateBuffer compares them:
//   mov eax,[edi+0A7DCh] / mov ecx,[edi+0A7D8h]
static void NGP_FrameHealthArm()
{
	static bool s_bTried = false;
	if (s_bTried || !s_pfnEFQuery)
		return;
	s_bTried = true;
	static const unsigned char s_aBudget[] = { 0x8B, 0x87, 0xDC, 0xA7, 0x00, 0x00, 0x8B, 0x8F, 0xD8, 0xA7, 0x00, 0x00 };
	HMODULE hMod = GetModuleHandleA("XRenderD3D9.dll");
	if (!hMod)
		return;
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)((char *)hMod + pDos->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	int nFound = 0;
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
			continue;
		const unsigned char *p = (const unsigned char *)hMod + pSec->VirtualAddress;
		const unsigned char *pEnd = p + pSec->Misc.VirtualSize - sizeof(s_aBudget);
		for (; p < pEnd; p++)
			if (p[0] == 0x8B && !memcmp(p, s_aBudget, sizeof(s_aBudget)))
				nFound++;
	}
	s_bBudget = nFound > 0;
}

void NGP_FrameHealthCount(int nWhat)
{
	if (nWhat == NGP_FH_COUNT_VB)
		s_nCountVB++;
	else
		s_nCountTCL++;
}

static void NGP_FrameHealthLine(int nResets)
{
	char szBudget[64] = "vertex budget not known";
	if (s_bBudget && s_pGuardRenderer)
	{
		int nCur = *(int *)((char *)s_pGuardRenderer + NGP_REND_VB_CUR);
		int nMax = *(int *)((char *)s_pGuardRenderer + NGP_REND_VB_MAX);
		_snprintf(szBudget, sizeof(szBudget) - 1, "vertex buffers %d of %d KB", nCur / 1024, nMax / 1024);
		szBudget[sizeof(szBudget) - 1] = 0;
	}
	double dGroup = s_nFHGroup ? (double)s_nFHGroup : 1.0;
	NGP_WatchLog("after Reset #%d, frames %d..%d: %.1f ms a frame (longest %.1f), %s, %.1f vertex buffers made "
		"and %.1f device checks a frame, render list level at a frame start up to %d",
		nResets, s_nFHFrame - s_nFHGroup + 1, s_nFHFrame, s_dFHSum / dGroup, s_dFHMax, szBudget,
		(s_nCountVB - s_nFHVB0) / dGroup, (s_nCountTCL - s_nFHTCL0) / dGroup, s_nFHMaxLevel);
	s_nFHGroup = 0;
	s_dFHSum = s_dFHMax = 0;
	s_nFHMaxLevel = 0;
	s_nFHVB0 = s_nCountVB;
	s_nFHTCL0 = s_nCountTCL;
}

void NGP_FrameHealthTick(int nResets)
{
	NGP_FrameHealthArm();
	LARGE_INTEGER q;
	QueryPerformanceCounter(&q);
	if (!s_qFreq.QuadPart)
		QueryPerformanceFrequency(&s_qFreq);
	double dMs = (s_qLast.QuadPart && s_qFreq.QuadPart) ? (double)(q.QuadPart - s_qLast.QuadPart) * 1000.0 / (double)s_qFreq.QuadPart : 0;
	s_qLast = q;
	// a frame starts outside every render list: a level left above 0 means
	// the lists are not cleared at EF_StartEf and carry items over
	int nLevel = NGP_RenderListDepth();
	if (nLevel != 0 && s_nLevelLines < 10)
	{
		s_nLevelLines++;
		NGP_WatchLog("render list level %d at a frame start: the render lists are not cleared (%d Resets so far)", nLevel, nResets);
	}
	// A level that stays above 0 would make every failed device check an
	// answered one, and the device would never be reset: the guard goes off.
	if (nLevel != 0)
	{
		if (++s_nStuckFrames >= NGP_FH_STUCK_FRAMES && s_bListGuard)
		{
			s_bListGuard = false;
			NGP_WatchLog("render list guard off: the render list level stays %d at %d frame starts in a row", nLevel, s_nStuckFrames);
		}
	}
	else
		s_nStuckFrames = 0;
	if (dMs > NGP_FH_SLOW_MS && s_nSlowLines < NGP_FH_SLOW_LINES)
	{
		s_nSlowLines++;
		NGP_WatchLog("slow frame: %.0f ms (%d Resets so far, render list level %d at the next frame start)", dMs, nResets, nLevel);
	}
	if (s_nFHResets < 0)
		s_nFHResets = nResets;
	if (nResets != s_nFHResets)
	{
		// the frame of the Reset itself is not counted
		s_nFHResets = nResets;
		s_nFHLeft = NGP_FH_FRAMES;
		s_nFHFrame = 0;
		s_nFHGroup = 0;
		s_dFHSum = s_dFHMax = 0;
		s_nFHMaxLevel = 0;
		s_nFHVB0 = s_nCountVB;
		s_nFHTCL0 = s_nCountTCL;
		return;
	}
	if (!s_nFHLeft)
		return;
	s_nFHLeft--;
	s_nFHFrame++;
	s_nFHGroup++;
	s_dFHSum += dMs;
	if (dMs > s_dFHMax)
		s_dFHMax = dMs;
	if (nLevel > s_nFHMaxLevel)
		s_nFHMaxLevel = nLevel;
	if (s_nFHGroup >= NGP_FH_GROUP || !s_nFHLeft)
		NGP_FrameHealthLine(nResets);
}
