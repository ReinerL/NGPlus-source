//////////////////////////////////////////////////////////////////////
// [NGP] Internal to the D3D9 device watch: shared by NGPDeviceWatch.cpp
// (device hooks, Reset recovery, retries) and NGPDeviceResTrack.cpp
// (default-pool resources alive). Include after <d3d9.h> with CINTERFACE.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_DEVICE_WATCH_INT_H
#define NGP_DEVICE_WATCH_INT_H

#include "NGPDeviceWatch.h"

//////////////////////////////////////////////////////////////////////
// Log and names (NGPDeviceWatchUtil.cpp)

// Where NGP_WatchLog goes; NULL: nowhere (before the first tick, after
// the shutdown).
void NGP_WatchSetLog(NGP_DeviceWatchLogFn pfnLog);

// "[NGP] D3DWATCH ..." to the game log.
void NGP_WatchLog(const char *pszFmt, ...);

// "D3D_OK", "DEVICELOST", ... or the hex code.
const char *NGP_HrName(HRESULT hr);

// "Module.dll+0x1234" for a code address.
void NGP_AddrName(void *pAddr, char *pszOut, int nSize);

// "game window active" / "another app active" / "no window active".
const char *NGP_FocusName();

// Writes one vtable slot.
bool NGP_PatchSlot(void **ppSlot, void *pHook);

// Compares code with a signature; 0x100 in pSig: any byte.
bool NGP_MatchSig(const unsigned char *p, const short *pSig, int nSig);

// True when a dynamic default-pool vertex buffer created from return
// address pCreator moves out of the default pool (NGPDeviceDynVB.cpp).
bool NGP_DynVBMoved(void *pCreator);

// Where a moved buffer goes: D3DPOOL_MANAGED (its usage without
// D3DUSAGE_DYNAMIC), or D3DPOOL_SYSTEMMEM with NGP_DYNVB_POOL=sysmem or
// NGP_DYNVB_SYSMEM=1 (the placement of 2026-10-13..18).
D3DPOOL NGP_DynVBPool();

// "managed" / "system".
const char *NGP_DynVBPoolName();

// Index of a method in a CINTERFACE vtable struct.
#define NGP_SLOT(vtbl_type, method) (offsetof(vtbl_type, method) / sizeof(void *))

//////////////////////////////////////////////////////////////////////
// Default-pool resources (NGPDeviceResTrack.cpp)

enum
{
	NGP_RES_TEXTURE, NGP_RES_VOLUMETEX, NGP_RES_CUBETEX, NGP_RES_VB, NGP_RES_IB,
	NGP_RES_RENDERTARGET, NGP_RES_DEPTH, NGP_RES_OFFSCREEN, NGP_RES_SWAPCHAIN,
	NGP_RES_STATEBLOCK, NGP_RES_QUERY,
	// a dynamic vertex buffer moved out of the default pool (NGP_DynVBMoved):
	// counted alive, never a Reset blocker, left out of the dump's groups
	NGP_RES_VB_MOVED,
	NGP_RES_TYPES
};

void NGP_ResTrackInit();

// Or-ed into a type: log the resource's creation and last Release
// (NGP_RES_TRACE=1 in the environment, see NGP_ResTraceOn).
#define NGP_RES_TRACED 0x100
#define NGP_RES_TYPE(n) ((n) & 0xFF)
bool NGP_ResTraceOn();

// Tracks a new resource and hooks the Release of its interface (once per
// vtable) to see its last Release.
void NGP_Track(void *pObj, int nType, void *pCreator, unsigned int nInfo);

// Logs the tracked resources alive, grouped by type and creator.
void NGP_ResDump();

// Forgets every tracked resource (another device).
void NGP_ResTrackClear();

// Tracked resources of type nType alive now.
int NGP_ResAlive(int nType);

// Puts back every Release slot the tracking patched and stops tracking;
// returns how many slots it restored.
int NGP_ResTrackUnhook();

// True when pObj is tracked alive as a resource of type nType (created in
// D3DPOOL_DEFAULT after the watch armed); *pnInfo: its width << 16 | height
// or length.
bool NGP_ResTrackedAs(void *pObj, int nType, unsigned int *pnInfo);

//////////////////////////////////////////////////////////////////////
// Nested resets (NGPDeviceNest.cpp)

// Points the renderer's calls of Reset3DEnvironment (pReset3D) to a thunk
// that counts the ones running; returns a line for the log.
const char *NGP_NestGuardArm(void *pReset3D);

// Puts the original calls back; returns how many.
int NGP_NestGuardDisarm();

// Reset3DEnvironments running now (0 while the guard is not armed).
int NGP_NestGuardDepth();

// From the frame tick, which never runs inside Reset3DEnvironment: a count
// left above 0 (an exception through the thunk) goes back to 0; returns it.
int NGP_NestGuardRepair();

// Calls patched; 0: not armed.
int NGP_NestGuardCalls();

// A failed device check inside a Reset3DEnvironment is answered D3D_OK
// (false with NGP_RESET_NEST_GUARD=0).
bool NGP_NestGuardOn();

//////////////////////////////////////////////////////////////////////
// No Reset while a render list is open; where a Reset came from; the
// frames after one (NGPDeviceGuard.cpp)

// Finds the renderer's EF_Query (vtable slot 124) for the render list
// level; returns a line for the log.
const char *NGP_ListGuardArm(void *pRenderer);
void NGP_ListGuardShutdown();

// SRendItem::m_RecurseLevel (EF_Query(EFQ_RecurseLevel)): above 0 while a
// render list is open (EF_StartEf .. EF_EndEf3D). 0 when not armed.
int NGP_RenderListDepth();

// A device check of the renderer inside a render list that reports
// DEVICENOTRESET is answered D3D_OK (false when not armed, with
// NGP_RESET_LIST_GUARD=0, or after the level stayed above 0 at frame starts).
bool NGP_ListGuardOn();

// 1: armed and on, 0: armed, counting only, -1: not armed.
int NGP_ListGuardState();

// Counts a DEVICENOTRESET check inside a render list.
void NGP_ListGuardCountCheck();

// DEVICENOTRESET checks inside a render list, Resets begun inside one,
// Resets begun with CryAnimation on the stack (the window of
// CryModelSubmesh::Deform).
void NGP_ListGuardCounts(int *pnChecks, int *pnListResets, int *pnSkinResets);

// True when CryAnimation.dll has a return address on the stack now. pFrom:
// where the scan starts, the calling hook's return address slot
// (_AddressOfReturnAddress), so its own frames are left out; NULL: here.
bool NGP_StackHasCryAnimation(const void *pFrom);

// Before a Reset of Reset3DEnvironment: names where it came from (the
// renderer's call sites on the stack, the first modules outside it, the
// retry timer, a render list open) and counts it. pFrom as above.
void NGP_ResetOriginCollect(bool bRetry, const void *pFrom);
const char *NGP_ResetOriginText();
bool NGP_ResetOriginInList();

// Once a frame (the watch's tick): the frame time, and for 300 frames after
// each Reset a line every 30 (time, vertex budget, creates and device checks
// a frame, render list level at the frame start); any frame over 2 s.
void NGP_FrameHealthTick(int nResets);

enum { NGP_FH_COUNT_VB, NGP_FH_COUNT_TCL };
void NGP_FrameHealthCount(int nWhat);

//////////////////////////////////////////////////////////////////////
// The renderer's default-pool textures after a failed Reset
// (NGPDevicePoolCheck.cpp)

// Finds the pool check in InvalidateDeviceObjects (pInvalidate) and arms
// the stand-in; returns a line for the log.
const char *NGP_PoolCheckArm(void *pInvalidate);

// Hooks the pool check's method (GetSurfaceLevel / GetCubeMapSurface) in the
// vtable of a new texture of type nType (NGP_RES_TEXTURE / NGP_RES_CUBETEX),
// once per vtable; nothing before NGP_PoolCheckArm armed it.
void NGP_PoolCheckHookOf(void *pTex, int nType);

// Puts the original methods back; returns how many, *pnLeft the slots that
// hold another hook now (CryGame must stay loaded).
int NGP_PoolCheckUnhook(int *pnLeft);

// 1: armed, failed pool checks on tracked default-pool textures get the
// stand-in; 0: armed, the real result passed on (NGP_RESET_STANDIN=0);
// -1: not armed.
int NGP_PoolCheckState();

// Stand-ins handed out, failed checks passed on (NGP_RESET_STANDIN=0).
void NGP_PoolCheckCounts(int *pnStandIns, int *pnPassedOn);

//////////////////////////////////////////////////////////////////////
// Device and window state at a Reset (NGPDeviceWatchDiag.cpp)

// Before every Reset: presentation parameters, window and adapter monitor,
// references to the swap chain's surfaces, bound default-pool resources
// held elsewhere. Kept for NGP_ResetDiagPrint.
void NGP_ResetDiagCollect(void *pD3DDevice, const D3DPRESENT_PARAMETERS *pPP);

// Logs what the last NGP_ResetDiagCollect found (after a failed Reset).
void NGP_ResetDiagPrint();

#endif // NGP_DEVICE_WATCH_INT_H
