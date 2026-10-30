//////////////////////////////////////////////////////////////////////
// [NGP] D3D9 device watch (CRYGAME_DLL_SPEC.md, section 34).
//
// The retail renderer loses its D3D9 device when a fullscreen game loses
// the focus, and must Reset it to draw again. Reset only succeeds once every
// D3DPOOL_DEFAULT resource (and render target, depth surface, extra swap
// chain, state block) of the device is released. The watch hooks the
// device's TestCooperativeLevel / Reset / Present and the calls that create
// such resources, and logs device loss, every Reset result and, when a Reset
// fails, the tracked resources still alive by type and creating module.
//
// Recovery. The fix: the renderer's CreateBuffer makes its dynamic vertex
// buffers in managed memory, which a Reset does not need released -- now
// and then one of them is not released before a Reset, and every later
// Reset failed with D3DERR_INVALIDCALL (the game waited for its device
// forever). Not in system memory: NVIDIA's driver reads the index buffer on
// its own thread for every draw from one, and that read crashed after a
// display driver reset (2026-10-18). Its other dynamic buffers stay in video
// memory (vegetation drew spikes from system memory). Safety nets:
// after a failed Reset the renderer's next try releases its objects again
// (it skips that on a retry), the device is retried on a window timer while
// the renderer waits for it (WaitForDevice only waits), and the hooks are
// put back when d3d9 rewrites the device's per-device vtable.
//
// Nested resets: the renderer's object restore after a Reset reaches its
// device check (CreateBuffer -> WaitForDevice -> CheckDeviceLost); a device
// that reports DEVICENOTRESET again there made it reset inside the
// unfinished reset, with the restored objects alive -- INVALIDCALL, and the
// device lost for good. While Reset3DEnvironment runs, a failed device check
// is answered D3D_OK; the next frame's check resets again (NGPDeviceNest.cpp).
// A failed Reset logs the device and window state collected just before it
// (NGPDeviceWatchDiag.cpp).
//
// After a failed Reset the device answers the renderer's pool check of its
// textures (GetSurfaceLevel) with D3DERR_INVALIDCALL, so its default-pool
// textures were never released and every later Reset failed; the check of a
// texture the watch saw created in the default pool gets a stand-in surface
// that reports the default pool, and the renderer releases it
// (NGPDevicePoolCheck.cpp).
//
// No Reset while a render list is open: the renderer checks its device at
// every list flush and in every create; a Reset there freed what the frame's
// render items and CryAnimation's skinning still hold. Such a check that
// reports DEVICENOTRESET is answered D3D_OK and the next check outside the
// lists resets; each Reset logs where it came from, and the frames after it
// are logged (NGPDeviceGuard.cpp).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_DEVICE_WATCH_H
#define NGP_DEVICE_WATCH_H

// Receives one finished log line (no newline).
typedef void (*NGP_DeviceWatchLogFn)(const char *pszLine);

// Once a frame (CXGame::Update). Installs the hooks on the first call that
// gets a device; later calls re-patch the device if its hooks are gone.
// pRenderer: the IRenderer (the retail CD3D9Renderer object) and hWnd its
// window, for the recovery.
void NGP_DeviceWatchTick(void *pD3DDevice, void *pRenderer, void *hWnd, NGP_DeviceWatchLogFn pfnLog);

// Counters for the autotest (Game:NGPDeviceTest "stats").
struct NGP_DeviceWatchStats
{
	int nResets;           // device Resets
	int nResetFails;       // failed Resets in all
	int nNestedChecks;     // failed device checks inside a Reset3DEnvironment
	int nNestCalls;        // Reset3DEnvironment calls bracketed; 0: nested reset guard off
	int nNestGuard;        // 1: nested failed checks answered D3D_OK
	int nTestPending;      // 1: the nested-check scenario has not finished
	int nOwedResets;       // resets asked for after a nested check was answered D3D_OK
	int nFirstWinW;        // back buffer of the first windowed Reset that worked (0: none yet)
	int nFirstWinH;
	int nPoolCheck;        // 1: stand-in armed, 0: armed, failures passed on, -1: off
	int nStandIns;         // stand-in surfaces handed to the renderer's pool check
	int nStandInsPassed;   // failed pool checks passed on (NGP_RESET_STANDIN=0)
	int nDeviceLost;       // the renderer's m_bDeviceLost now (-1: not known)
	int nRehookedAtReset;  // Resets after which d3d9 had rewritten device slots (put back at once)
	int nDynVBMoved;       // CreateBuffer's dynamic vertex buffers made out of the default pool
	int nDynVBSysMem;      // ... of them in system memory
	int nDynVBAlive;       // ... alive now
	int nDynVBManaged;     // 1: they go to managed memory, 0: to system memory
	int nListGuard;        // 1: failed checks inside a render list answered D3D_OK, 0: counted only, -1: off
	int nListChecks;       // device checks inside a render list that reported DEVICENOTRESET
	int nListResets;       // Resets begun inside a render list
	int nSkinResets;       // Resets begun with CryAnimation on the stack (CryModelSubmesh::Deform)
	const char *pszLastResetFrom;  // where the last Reset of Reset3DEnvironment came from ("" before one)
};
void NGP_DeviceWatchGetStats(NGP_DeviceWatchStats *pStats);

// 1 when the device presents windowed, 0 fullscreen, -1 not known (its
// swap chain's present parameters). For the screen mode (NGPWindowMode.cpp).
int NGP_DeviceWatchWindowed(void *pD3DDevice);

// 1 when the device can be used to make resources (TestCooperativeLevel
// D3D_OK, the renderer's m_bDeviceLost clear, no Reset running, the last
// Reset worked), 0 when not, -1 when the watch does not know (not armed:
// not the retail D3D9 renderer). After a Reset that failed, even managed
// textures cannot be made (2026-10-18 19:22).
int NGP_DeviceWatchReady();

// Autotest scenarios (-DEVMODE, Game:NGPDeviceTest):
enum
{
	// the next device check reports DEVICENOTRESET, so the renderer resets,
	// and one device check the watch makes inside that reset's object restore,
	// after its first default-pool vertex buffer, reports DEVICENOTRESET too
	NGP_DEVTEST_NESTED,
	// a double loss: the next device check reports DEVICENOTRESET, and inside
	// that reset the first check after the restore cleared m_bDeviceLost (the
	// leaf buffers' WaitForDevice, where a second focus loss shows) reports
	// DEVICENOTRESET too
	NGP_DEVTEST_DOUBLE,
	// the second half of NGP_DEVTEST_DOUBLE in the next reset that comes,
	// whatever starts it (a real focus loss in fullscreen)
	NGP_DEVTEST_DOUBLE_NEXT,
	// one reset: the next device check reports DEVICENOTRESET
	NGP_DEVTEST_RESET,
	// the next managed X8R8G8B8 texture with one level (a video or save
	// thumbnail texture of DownLoadToVideoMemory) fails to be made, as it
	// does after a Reset that failed: the renderer keeps the texture without
	// a Direct3D texture
	NGP_DEVTEST_FAIL_VIDEO_TEXTURE,
	// the next device check inside a render list (EF_PipeLine's at a flush,
	// WaitForDevice's in a create of the scene) reports DEVICENOTRESET; with
	// the render list guard on it is answered D3D_OK and the next check
	// outside the lists reports DEVICENOTRESET instead
	NGP_DEVTEST_IN_LIST,
	// the same for the next check with CryAnimation on the stack (a buffer
	// made in CryModelSubmesh::Deform, e.g. a character's first decal)
	NGP_DEVTEST_IN_SKIN,
	// whatever is staged is dropped
	NGP_DEVTEST_CANCEL
};
// Returns false when the watch cannot run it (not armed, no guard calls).
bool NGP_DeviceWatchTest(int nScenario);

// When the game shuts down (~CXGame), while the renderer and its device
// still exist: CrySystem unloads CryGame.dll before it releases the
// renderer, so every hook goes back to the original -- device slots,
// Release slots, the window procedure and its timer. A hook that cannot be
// taken off (another subclass on top of ours) keeps CryGame.dll loaded.
void NGP_DeviceWatchShutdown(void *pD3DDevice);

#endif // NGP_DEVICE_WATCH_H
