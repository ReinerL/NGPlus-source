//////////////////////////////////////////////////////////////////////
// [NGP] Photo mode. See NGPPhotoMode.h and
// Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 83.
//
// Calls only what CryGame already calls on the retail engine: CCamera's
// inline members, ISystem::GetViewCamera / SetViewCamera, ICVar::Set,
// ISoundSystem::Pause and CScriptTimerMgr::Pause (CXGame::MenuOn),
// IInput::KeyPressed / MousePressed and IActionMap::GetBinding
// (CScriptObjectInput::NGPIsUseHeld), IEntity::DrawCharacter.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <IEntitySystem.h>
#include "Game.h"
#include "XClient.h"
#include "XPlayer.h"
#include "ScriptTimerMgr.h"
#include "NGPKillCam.h"
#include "NGPPhotoMode.h"

// Client updates of the warm-up before the world stops.
#define NGP_PHOTO_WARMUP_FRAMES 2
// After the body changes between first and third person in phase 2, the
// frames counted from the next one that run unpaused with the clock held
// (this count less one: two): the player is updated in its new mode (its
// weapon, its camera) before everything stops again.
#define NGP_PHOTO_REFRESH_FRAMES 3
// Frames of the settle: the first pays the held-back time; then the
// particles' 20-frame step average (Cry3DEngine CPartManager::Render) must
// hold normal frames only before they move again.
#define NGP_PHOTO_SETTLE_FRAMES 24
#define NGP_PHOTO_FOVMUL_MIN 0.05f
#define NGP_PHOTO_FOVMUL_MAX 2.0f
// The slowest run of time: a step of at least NGP_TIMESCALE_MIN_STEP
// (Game.cpp) is still a run at 15 fps.
#define NGP_PHOTO_RUN_MIN 0.01f

struct SNGPPhoto
{
	int      nPhase;
	int      nFrames;			// frames into the phase
	int      nRefresh;			// phase 2: unpaused frames left after a body switch
	CCamera  startCam;			// the view camera when photo mode started
	bool     bCam;				// Lua's photo camera holds the view
	bool     bCamUsed;			// it held the view at some point (the settle shows the start view)
	bool     bViewBack;			// Lua dropped its camera in phase 2: the start view once
	Vec3     vPos;
	Vec3     vAngles;
	float    fFovMul;
	bool     bParticles;		// e_particles_debug is ours
	int      nParticlesDebug;	// its value before
	bool     bMotionBlur;		// r_MotionBlur is ours (off while photo mode is on)
	int      nMotionBlur;		// its value before
	bool     bStartFirst;		// the body was in first person at the start
	bool     bThird;			// this module put the body in third person
	bool     bHidden;			// the body is hidden
	EntityId nPlayer;			// the player entity photo mode started on
	bool     bSoundPaused;
	bool     bTimersPaused;
	float    fRun;				// phase 2: the share of real speed time runs at (0 = stopped)
	bool     bPlay;				// and the player plays meanwhile (slow play from the eyes)
};

static SNGPPhoto g_NGPPhoto;

int NGP_PhotoPhase()
{
	return g_NGPPhoto.nPhase;
}

bool NGP_PhotoPauses()
{
	if (g_NGPPhoto.nPhase == NGP_PHOTO_SETTLE)
		return true;
	return g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN && g_NGPPhoto.fRun <= 0.0f && g_NGPPhoto.nRefresh <= 0;
}

bool NGP_PhotoHoldsClock()
{
	return g_NGPPhoto.nPhase == NGP_PHOTO_WARMUP || (g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN && g_NGPPhoto.fRun <= 0.0f);
}

float NGP_PhotoRunScale()
{
	return g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN ? g_NGPPhoto.fRun : 0.0f;
}

bool NGP_PhotoPlaying()
{
	return g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN && g_NGPPhoto.fRun > 0.0f && g_NGPPhoto.bPlay;
}

bool NGP_PhotoBodyHidden()
{
	return g_NGPPhoto.bHidden;
}

bool NGP_PhotoThird()
{
	return g_NGPPhoto.bThird || !g_NGPPhoto.bStartFirst;
}

static void NGP_PhotoLog(CXGame *pGame, const char *szText, const char *szWhy)
{
	if (pGame && pGame->GetSystem())
		pGame->GetSystem()->GetILog()->Log("\001[NGP] PHOTO %s%s%s", szText, szWhy ? ": " : "", szWhy ? szWhy : "");
}

// A Lua function without arguments, when it exists.
static void NGP_PhotoCallLua(CXGame *pGame, const char *szFunc)
{
	IScriptSystem *pScript = pGame->GetScriptSystem();
	if (!pScript)
		return;
	HSCRIPTFUNCTION hFunc = pScript->GetFunctionPtr(szFunc);
	if (!hFunc)
		return;
	pScript->BeginCall(hFunc);
	pScript->EndCall();
	pScript->ReleaseFunc(hFunc);
}

// The local player's container, or NULL.
static CPlayer *NGP_PhotoPlayer(CXGame *pGame)
{
	IEntity *pEnt = pGame->GetMyPlayer();
	if (!pEnt || !pEnt->GetContainer())
		return NULL;
	CPlayer *pPlayer = NULL;
	if (!pEnt->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer))
		return NULL;
	return pPlayer;
}

// The player photo mode started on, or NULL (a load gave another entity).
static CPlayer *NGP_PhotoOwnPlayer(CXGame *pGame)
{
	CPlayer *pPlayer = NGP_PhotoPlayer(pGame);
	if (!pPlayer || pPlayer->GetEntity()->GetId() != g_NGPPhoto.nPlayer)
		return NULL;
	return pPlayer;
}

// Any key bound to the photo action in the "default" map went down this
// frame. Read from the bindings, not through the action map: no action map
// runs while the kill camera holds the input or the game is paused.
static bool NGP_PhotoKeyPressed(CXGame *pGame)
{
	IActionMapManager *pMgr = pGame->GetActionMapManager();
	IInput *pInput = pGame->GetSystem()->GetIInput();
	if (!pMgr || !pInput)
		return false;
	IActionMap *pMap = pMgr->GetActionMap("default");
	if (!pMap)
		return false;
	for (int i = 0; i < MAX_BINDS_PER_ACTION; i++)
	{
		int nKey = 0, nMod = 0;
		pMap->GetBinding(ACTION_PHOTO_MODE, i, nKey, nMod);
		if (nKey == 0 || nKey == XKEY_NULL)
			continue;
		bool bMouse = (nKey >= XKEY_MOUSE1 && nKey <= XKEY_MWHEEL_DOWN);
		if (bMouse ? pInput->MousePressed(nKey) : pInput->KeyPressed(nKey))
			return true;
	}
	return false;
}

static bool NGP_PhotoConsoleOpen(CXGame *pGame)
{
	IConsole *pConsole = pGame->GetSystem()->GetIConsole();
	return pConsole && pConsole->IsOpened();
}

// The particles held (e_particles_debug 2) or as they were.
static void NGP_PhotoHoldParticles(CXGame *pGame, bool bHold)
{
	if (!g_NGPPhoto.bParticles)
		return;
	IConsole *pConsole = pGame->GetSystem()->GetIConsole();
	ICVar *pDebug = pConsole ? pConsole->GetCVar("e_particles_debug") : NULL;
	if (pDebug)
		pDebug->Set(bHold ? 2 : g_NGPPhoto.nParticlesDebug);
}

// r_MotionBlur off for the whole of photo mode, or back as it was. The
// renderer's simple motion blur draws the last frame over the new one with
// an alpha of 1 - 75 x the frame time x r_MotionBlurAmount
// (RenderDll D3DScreenRender.cpp; Cry3DEngine sets the effect from the
// CVar every frame): about 1 - 1 in play, about 1 with the clock held or
// running slowly, so the screen kept the old frame and smeared every move
// of the camera. A photo wants no blur anyway.
static void NGP_PhotoHoldMotionBlur(CXGame *pGame, bool bHold)
{
	IConsole *pConsole = pGame->GetSystem() ? pGame->GetSystem()->GetIConsole() : NULL;
	ICVar *pBlur = pConsole ? pConsole->GetCVar("r_MotionBlur") : NULL;
	if (bHold)
	{
		g_NGPPhoto.bMotionBlur = (pBlur != NULL);
		if (!pBlur)
			return;
		g_NGPPhoto.nMotionBlur = pBlur->GetIVal();
		pBlur->Set(0);
		return;
	}
	if (g_NGPPhoto.bMotionBlur && pBlur)
		pBlur->Set(g_NGPPhoto.nMotionBlur);
	g_NGPPhoto.bMotionBlur = false;
}

// Time running in phase 2 or stopped again: particles and script timers
// with it (the sounds stay paused).
static void NGP_PhotoRunState(CXGame *pGame, bool bRun)
{
	NGP_PhotoHoldParticles(pGame, !bRun);
	if (g_NGPPhoto.bTimersPaused && pGame->m_pScriptTimerMgr)
		pGame->m_pScriptTimerMgr->Pause(!bRun);
}

// The body as it was: shown, and in first person when this module put it
// in third (a body the kill camera put there stays).
static void NGP_PhotoRestoreBody(CXGame *pGame)
{
	CPlayer *pPlayer = NGP_PhotoOwnPlayer(pGame);
	if (pPlayer && g_NGPPhoto.bHidden)
		pPlayer->GetEntity()->DrawCharacter(0, ETY_DRAW_NORMAL);
	g_NGPPhoto.bHidden = false;
	if (pPlayer && g_NGPPhoto.bThird)
		NGP_SetPlayerThirdPerson(pGame, false);
	g_NGPPhoto.bThird = false;
}

// Phase 0: the particles, sounds and timers as they were.
static void NGP_PhotoEnd(CXGame *pGame)
{
	ISystem *pSystem = pGame->GetSystem();
	NGP_PhotoHoldParticles(pGame, false);
	g_NGPPhoto.bParticles = false;
	NGP_PhotoHoldMotionBlur(pGame, false);
	if (g_NGPPhoto.bSoundPaused && pSystem->GetISoundSystem())
		pSystem->GetISoundSystem()->Pause(false);
	g_NGPPhoto.bSoundPaused = false;
	if (g_NGPPhoto.bTimersPaused && pGame->m_pScriptTimerMgr)
		pGame->m_pScriptTimerMgr->Pause(false);
	g_NGPPhoto.bTimersPaused = false;
	g_NGPPhoto.nPhase = NGP_PHOTO_OFF;
	g_NGPPhoto.nFrames = 0;
	g_NGPPhoto.nRefresh = 0;
	g_NGPPhoto.bCam = false;
	g_NGPPhoto.bCamUsed = false;
	g_NGPPhoto.fRun = 0.0f;
	g_NGPPhoto.bPlay = false;
}

const char *NGP_PhotoStart(CXGame *pGame)
{
	if (!pGame || pGame->m_bEditor)
		return "editor";
	if (pGame->IsMultiplayer())
		return "multiplayer";
	if (g_NGPPhoto.nPhase != NGP_PHOTO_OFF)
		return "already on";
	if (!pGame->m_pClient || !pGame->m_pClient->IsConnected() || pGame->m_bIsLoadingLevelFromFile)
		return "no game";
	if (pGame->m_bMenuOverlay)
		return "menu";
	CPlayer *pPlayer = NGP_PhotoPlayer(pGame);
	if (!pPlayer)
		return "no player";
	ISystem *pSystem = pGame->GetSystem();

	g_NGPPhoto.startCam = pSystem->GetViewCamera();
	g_NGPPhoto.bCam = false;
	g_NGPPhoto.bCamUsed = false;
	g_NGPPhoto.bViewBack = false;
	g_NGPPhoto.fFovMul = 1.0f;

	ICVar *pDebug = pSystem->GetIConsole() ? pSystem->GetIConsole()->GetCVar("e_particles_debug") : NULL;
	g_NGPPhoto.bParticles = (pDebug != NULL);
	if (pDebug)
	{
		g_NGPPhoto.nParticlesDebug = pDebug->GetIVal();
		pDebug->Set(2);
	}
	NGP_PhotoHoldMotionBlur(pGame, true);

	// The body stays as it is: a first-person view keeps its weapon in
	// hand (a shot from the eyes); Lua puts it in third person when the
	// camera leaves them (NGP_PhotoSetThird).
	g_NGPPhoto.nPlayer = pPlayer->GetEntity()->GetId();
	g_NGPPhoto.bStartFirst = pPlayer->m_bFirstPerson;
	g_NGPPhoto.bHidden = false;
	g_NGPPhoto.bThird = false;
	g_NGPPhoto.bSoundPaused = false;
	g_NGPPhoto.bTimersPaused = false;
	g_NGPPhoto.fRun = 0.0f;
	g_NGPPhoto.bPlay = false;
	g_NGPPhoto.nRefresh = 0;
	g_NGPPhoto.nPhase = NGP_PHOTO_WARMUP;
	g_NGPPhoto.nFrames = 0;
	NGP_PhotoLog(pGame, "start", pDebug ? NULL : "no e_particles_debug, particles move");
	return NULL;
}

void NGP_PhotoStop(CXGame *pGame, const char *szWhy)
{
	if (g_NGPPhoto.nPhase != NGP_PHOTO_WARMUP && g_NGPPhoto.nPhase != NGP_PHOTO_FROZEN)
		return;
	if (g_NGPPhoto.fRun > 0.0f)
		NGP_PhotoRunState(pGame, false);	// the settle holds the particles
	g_NGPPhoto.fRun = 0.0f;
	g_NGPPhoto.bPlay = false;
	g_NGPPhoto.nRefresh = 0;
	NGP_PhotoRestoreBody(pGame);
	g_NGPPhoto.bCam = false;
	g_NGPPhoto.nPhase = NGP_PHOTO_SETTLE;
	g_NGPPhoto.nFrames = 0;
	NGP_PhotoLog(pGame, "stop", szWhy);
	NGP_PhotoCallLua(pGame, "NGP_PhotoMode_OnStop");
}

void NGP_PhotoFrame(CXGame *pGame)
{
	if (g_NGPPhoto.nPhase == NGP_PHOTO_OFF)
		return;
	if (pGame->m_bEditor || pGame->IsMultiplayer() || !pGame->m_pClient)
	{
		NGP_PhotoReset(pGame, "no single-player game");
		return;
	}
	g_NGPPhoto.nFrames++;
	if (g_NGPPhoto.nRefresh > 0)
		g_NGPPhoto.nRefresh--;
	if (g_NGPPhoto.nPhase == NGP_PHOTO_WARMUP && g_NGPPhoto.nFrames > NGP_PHOTO_WARMUP_FRAMES)
	{
		ISystem *pSystem = pGame->GetSystem();
		if (pSystem->GetISoundSystem())
		{
			pSystem->GetISoundSystem()->Pause(true, true);
			g_NGPPhoto.bSoundPaused = true;
		}
		if (pGame->m_pScriptTimerMgr)
		{
			pGame->m_pScriptTimerMgr->Pause(true);
			g_NGPPhoto.bTimersPaused = true;
		}
		g_NGPPhoto.nPhase = NGP_PHOTO_FROZEN;
		g_NGPPhoto.nFrames = 0;
		NGP_PhotoLog(pGame, "frozen", NULL);
	}
	else if (g_NGPPhoto.nPhase == NGP_PHOTO_SETTLE && g_NGPPhoto.nFrames > NGP_PHOTO_SETTLE_FRAMES)
	{
		NGP_PhotoEnd(pGame);
		NGP_PhotoLog(pGame, "off", NULL);
	}
}

void NGP_PhotoBeforeRender(CXGame *pGame)
{
	if (pGame->m_bEditor || pGame->IsMultiplayer())
		return;
	if (g_NGPPhoto.nPhase == NGP_PHOTO_OFF)
	{
		// -DEVMODE only: photo mode is the user's own tool, never a player's
		if (pGame->IsDevModeEnable()
				&& pGame->m_pClient && pGame->m_pClient->IsConnected() && !pGame->m_bMenuOverlay && !pGame->m_bUIOverlay
				&& !pGame->m_bIsLoadingLevelFromFile && pGame->GetMyPlayer()
				&& !NGP_PhotoConsoleOpen(pGame) && NGP_PhotoKeyPressed(pGame))
			NGP_PhotoCallLua(pGame, "NGP_PhotoMode_OnKey");
		return;
	}
	if (g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN && !NGP_PhotoConsoleOpen(pGame))
	{
		// The exit keys in C++: a broken Lua tick never keeps the world stopped.
		IInput *pInput = pGame->GetSystem()->GetIInput();
		if (pInput && pInput->KeyPressed(XKEY_ESCAPE))
			NGP_PhotoStop(pGame, "Esc");
		else if (NGP_PhotoKeyPressed(pGame))
			NGP_PhotoStop(pGame, "the photo key");
		else
			NGP_PhotoCallLua(pGame, "NGP_PhotoMode_Tick");
	}
	// The view: Lua's camera once it left the eyes; otherwise what the view
	// already is (paused: the last frame's; time running or a refresh: the
	// player's own, which keeps the first-person weapon in place). The
	// settle shows the start view when the camera had left it: no client
	// update sets the view in a pause.
	ISystem *pSystem = pGame->GetSystem();
	// Slow play: the client update just set the player's own view; it is
	// the start view from now on (the zoom at the eyes, the camera leaving
	// them and the settle start from where the player is now).
	if (NGP_PhotoPlaying() && !g_NGPPhoto.bCam)
		g_NGPPhoto.startCam = pSystem->GetViewCamera();
	if (g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN && g_NGPPhoto.bCam)
	{
		CCamera cam = g_NGPPhoto.startCam;
		cam.SetPos(g_NGPPhoto.vPos);
		cam.SetAngle(g_NGPPhoto.vAngles);
		cam.SetFov(g_NGPPhoto.startCam.GetFov() * g_NGPPhoto.fFovMul);
		cam.Update();
		pSystem->SetViewCamera(cam);
	}
	else if (g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN && g_NGPPhoto.bViewBack)
		pSystem->SetViewCamera(g_NGPPhoto.startCam);
	else if (g_NGPPhoto.nPhase == NGP_PHOTO_SETTLE && g_NGPPhoto.bCamUsed)
		pSystem->SetViewCamera(g_NGPPhoto.startCam);
	g_NGPPhoto.bViewBack = false;
}

void NGP_PhotoAfterRender(CXGame *pGame)
{
	if (g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN)
		NGP_PhotoCallLua(pGame, "NGP_PhotoMode_Draw");
}

void NGP_PhotoSetCamera(const Vec3 &vPos, const Vec3 &vAngles, float fFovMul)
{
	// NaN fails both tests and becomes 1
	if (!(fFovMul >= NGP_PHOTO_FOVMUL_MIN))
		fFovMul = (fFovMul > 0.0f) ? NGP_PHOTO_FOVMUL_MIN : 1.0f;
	if (fFovMul > NGP_PHOTO_FOVMUL_MAX)
		fFovMul = NGP_PHOTO_FOVMUL_MAX;
	g_NGPPhoto.vPos = vPos;
	g_NGPPhoto.vAngles = vAngles;
	g_NGPPhoto.fFovMul = fFovMul;
	g_NGPPhoto.bCam = true;
	g_NGPPhoto.bCamUsed = true;
}

void NGP_PhotoClearCamera()
{
	// In the pause no client update sets the view again: back to the start
	// view once (at the eyes after a zoom back to x1, or the reset key).
	if (g_NGPPhoto.bCam && g_NGPPhoto.nPhase == NGP_PHOTO_FROZEN)
		g_NGPPhoto.bViewBack = true;
	g_NGPPhoto.bCam = false;
}

bool NGP_PhotoStartView(Vec3 &vPos, Vec3 &vAngles, float &fFov)
{
	if (g_NGPPhoto.nPhase == NGP_PHOTO_OFF)
		return false;
	vPos = g_NGPPhoto.startCam.GetPos();
	vAngles = g_NGPPhoto.startCam.GetAngles();
	fFov = g_NGPPhoto.startCam.GetFov();
	return true;
}

int NGP_PhotoSetRun(CXGame *pGame, float fScale, bool bPlay)
{
	if (g_NGPPhoto.nPhase != NGP_PHOTO_FROZEN)
		return 0;
	g_NGPPhoto.bPlay = bPlay && fScale > 0.0f;
	if (!(fScale > 0.0f))	// NaN too
		fScale = 0.0f;
	else if (fScale < NGP_PHOTO_RUN_MIN)
		fScale = NGP_PHOTO_RUN_MIN;
	else if (fScale > 1.0f)
		fScale = 1.0f;
	bool bWas = g_NGPPhoto.fRun > 0.0f;
	bool bNow = fScale > 0.0f;
	g_NGPPhoto.fRun = fScale;
	if (bWas != bNow)
	{
		NGP_PhotoRunState(pGame, bNow);
		NGP_PhotoLog(pGame, bNow ? "time runs" : "time stopped", NULL);
	}
	return 1;
}

int NGP_PhotoSetThird(CXGame *pGame, bool bThird)
{
	if (g_NGPPhoto.nPhase != NGP_PHOTO_WARMUP && g_NGPPhoto.nPhase != NGP_PHOTO_FROZEN)
		return 0;
	CPlayer *pPlayer = NGP_PhotoOwnPlayer(pGame);
	if (!pPlayer)
		return 0;
	if (!g_NGPPhoto.bStartFirst)
		return 1;	// already in third person at the start (the kill camera's): left alone
	if (bThird == g_NGPPhoto.bThird)
		return 1;
	if (!bThird && g_NGPPhoto.bHidden)
	{
		pPlayer->GetEntity()->DrawCharacter(0, ETY_DRAW_NORMAL);
		g_NGPPhoto.bHidden = false;
	}
	NGP_SetPlayerThirdPerson(pGame, bThird);
	g_NGPPhoto.bThird = bThird;
	g_NGPPhoto.nRefresh = NGP_PHOTO_REFRESH_FRAMES;
	return 1;
}

int NGP_PhotoSetBody(CXGame *pGame, bool bShow)
{
	if (g_NGPPhoto.nPhase != NGP_PHOTO_WARMUP && g_NGPPhoto.nPhase != NGP_PHOTO_FROZEN)
		return 0;
	CPlayer *pPlayer = NGP_PhotoOwnPlayer(pGame);
	if (!pPlayer || !NGP_PhotoThird())
		return 0;	// the first-person view has no body to hide
	pPlayer->GetEntity()->DrawCharacter(0, bShow ? ETY_DRAW_NORMAL : ETY_DRAW_NONE);
	g_NGPPhoto.bHidden = !bShow;
	return 1;
}

void NGP_PhotoReset(CXGame *pGame, const char *szWhy)
{
	if (g_NGPPhoto.nPhase == NGP_PHOTO_OFF)
		return;
	NGP_PhotoRestoreBody(pGame);
	NGP_PhotoEnd(pGame);
	pGame->NGP_TimeScaleRelease();	// the clock now, not at the next frame's tick
	NGP_PhotoLog(pGame, "reset", szWhy);
}

void NGP_PhotoShutdown(CXGame *pGame)
{
	if (g_NGPPhoto.nPhase == NGP_PHOTO_OFF || !pGame || !pGame->GetSystem())
		return;
	NGP_PhotoHoldParticles(pGame, false);
	g_NGPPhoto.bParticles = false;
	NGP_PhotoHoldMotionBlur(pGame, false);	// VF_DUMPTODISK: never written as 0
	g_NGPPhoto.nPhase = NGP_PHOTO_OFF;
}
