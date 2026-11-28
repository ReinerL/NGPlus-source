//////////////////////////////////////////////////////////////////////
//
//	Game source code
//	
//	File: Game.cpp
// 
//	History:
//	-August 02,2001: Create by Alberto Demichelis
//	-Sep 24,2001 : Modified by Petar Kotevski
//
//////////////////////////////////////////////////////////////////////
 
#include "stdafx.h"
#include <IStreamEngine.h>
#include <ICryPak.h>
#include "Game.h"
#include "XNetwork.h"
#include "XServer.h"
#include "XClient.h"

#include "UIHud.h"

#include "WeaponSystemEx.h"
#include "WeaponClass.h"

#include "XVehicleSystem.h"
#include "PlayerSystem.h"
#include "XServer.h"

#include "XSystemBase.h"

#include "UISystem.h"
#include "Flock.h" 

#include "EntityClassRegistry.h"
#include "ScriptObjectGame.h"
#include "ScriptObjectInput.h"

#include "ScriptObjectLanguage.h"
#include "ScriptObjectPlayer.h"
#include "ScriptObjectSpectator.h"					// CScriptObjectSpectator
#include "ScriptObjectAdvCamSystem.h"				// CScriptObjectAdvCamSystem
#include "ScriptObjectSynched2DTable.h"			// CScriptObjectSynched2DTable
#include "ScriptObjectVehicle.h"
#include "ScriptObjectRenderer.h"
#include "ScriptObjectStream.h"
#include "ScriptObjectWeaponClass.h"
#include "ScriptObjectAI.h"

#include "ScriptObjectUI.h"
#include "NGPScreenCapture.h"					// [NGP] autotest screenshots
#include "NGPHeapCheck.h"						// [NGP] CrySystem free-list watchdog
#include "NGPEnginePatch.h"						// [NGP] runtime fixes of retail engine bugs
#include "NGPDeviceWatch.h"						// [NGP] D3D9 device loss / Reset diagnostics
#include "NGPSkyGuard.h"						// [NGP] the sky kept out of the renderer's object overflow
#include "NGPTreeBudget.h"						// [NGP] far vegetation to sprites before the object pool fills (section 130)
#include "NGPSkyProbe.h"						// [NGP] sky probe (NGP_SKY_PROBE=1 only)
#include "NGPRenderItemCheck.h"					// [NGP] character render items checked before EF_ObjectChange
#include "NGPWindowMode.h"						// [NGP] fullscreen / windowed / borderless
#include "NGPMouseCapture.h"						// [NGP] mouse capture only during play (windowed / borderless)
#include "NGPCrashReport.h"						// [NGP] thread report on a crash
#include "NGPMemWatch.h"						// [NGP] address space lines in log.txt (section 118)
#include "NGPWeaponMaterials.h"					// [NGP] weapon material presets
#include "NGPWeaponModels.h"						// [NGP] section 96 HD weapon models
#include "NGPVanillaIsolation.h"				// [NGP] own cfgs, vanilla repair, mod language
#include "NGPShaderCacheTime.h"				// [NGP] shader cache times across daylight saving time
#include "NGPKeyboardLayout.h"					// [NGP] keyboard layout switching while the game runs
#include "NGPInputFocus.h"						// [NGP] keys let go on focus changes
#include "NGPSoundSpeed.h"						// [NGP] sound speed in slow motion (Adrenaline)
#include "NGPSoundOcclusion.h"					// [NGP] section 123: muffled sound through walls
#include "NGPRoomReverb.h"						// [NGP] section 126: room reverb
#include "NGPHeapGuard.h"						// [NGP] CrySystem node allocator lock, stream proxies off the worker
#include "NGPAITargetGuard.h"					// [NGP] dangling AI targets cleared before the AI update (section 125)
#include "NGPLoadingScreen.h"					// [NGP] NGPlus level loading screen
#include "NGPScorch.h"							// [NGP] burnt ground under vehicle wrecks
#include "NGPBloodPool.h"						// [NGP] blood pools drawn by NGPlus
#include "NGPVehicleBlood.h"					// [NGP] blood on vehicles
#include "NGPFlatTyre.h"						// [NGP] flat tyres that turn
#include "NGPKillCam.h"						// [NGP] kill camera: the view camera Lua places
#include "NGPThirdPerson.h"					// [NGP] third person: the eased camera starts anew
#include "NGPCover.h"						// [NGP] cover: out of it on a new level
#include "NGPHold.h"	// [NGP] held AIs: reset on a load
#include "NGPFpBody.h"						// [NGP] first-person body: reset on a level load
#include "NGPCharViewDist.h"			// [NGP] character view distance: the sweep, reset on a level load
#include "NGPObjViewDist.h"			// [NGP] object draw distance: e_obj_view_dist_ratio (section 120)
#include "NGPPhotoMode.h"						// [NGP] photo mode: the world stopped, a free camera
#include "NGPCharDecals.h"						// [NGP] character decal records: dropped on an editor reset

#include "ScriptObjectBoids.h"
#include "ScriptTimerMgr.h"

#include "IngameDialog.h"
#include <IEntitySystem.h>
#include <ISound.h>

#include "TagPoint.h"
//#include "XPath.h"

#include "XPlayer.h"
#include "XVehicle.h"

#include <IMovieSystem.h>
#include "CMovieUser.h"

#include "TimeDemoRecorder.h"
#include "GameMods.h"

#ifdef WIN32
#include <winioctl.h>
#include <tchar.h>

typedef std::basic_string< TCHAR > tstring;
typedef std::vector< TCHAR > tvector;
#endif
 
//////////////////////////////////////////////////////////////////////////
// Pointer to Global ISystem.
static ISystem* gISystem = 0;
ISystem* GetISystem()
{
	return gISystem;
}

//////////////////////////////////////////////////////////////////////
// [NGP] Heap guard (NGPHeapGuard.cpp): CrySystem's STLport node allocator
// and CryMalloc's buckets (every module's new, Lua) locked against its
// stream worker and FMOD threads, stream proxies whose
// last reference goes away on another thread destroyed on the main one,
// double frees skipped. ngp_heap_guard 0 turns all of it off (red test
// runs; not saved). CRYGAME_DLL_SPEC.md section 51.
static ICVar *s_pNGPHeapGuardVar = NULL;

static void NGP_HeapGuardLog(const char *pszLine)
{
	if (gISystem && gISystem->GetILog())
		gISystem->GetILog()->Log("\001%s", pszLine);	// \001: verbosity 1, reaches log.txt
}

// From CXGame::Init, before the game loads anything: the calling thread is
// the main thread.
static void NGP_HeapGuardInit(ISystem *pSystem)
{
	IConsole *pConsole = pSystem->GetIConsole();
	if (pConsole && !s_pNGPHeapGuardVar)
		s_pNGPHeapGuardVar = pConsole->CreateVariable("ngp_heap_guard", "1", 0,
			"1: CrySystem's STLport pool and CryMalloc's small blocks locked, stream proxies released off the main thread\n"
			"destroyed on it, double frees skipped. 0: off, as the retail engine (test runs).");
	// The free-list watchdog (NGPHeapCheck.cpp) finds the table by the code
	// whose first bytes the guard replaces: it looks first (it also knows the
	// hooked form).
	NGP_HeapCheckArm(NULL, 0);
	char szInfo[512];
	NGP_HeapGuardInstall(szInfo, sizeof(szInfo));
	pSystem->GetILog()->Log("\001[NGP] HEAPGUARD %s", szInfo);
}

// From CXGame::Update, every frame: the mode from the CVar (diagnostics
// with -DEVMODE), the deferred proxies destroyed, new diagnostics logged.
static void NGP_HeapGuardUpdate(CXGame *pGame)
{
	NGP_HeapGuardSetMode(s_pNGPHeapGuardVar ? s_pNGPHeapGuardVar->GetIVal() : 1, pGame->IsDevModeEnable());
	NGP_HeapGuardTick(NGP_HeapGuardLog);
}

//////////////////////////////////////////////////////////////////////////////////////////////
// DLL Interface

//////////////////////////////////////////////////////////////////////
// interface of the DLL
IGame* CreateGameInstance()
{
	CXGame *pGame = new CXGame();
	return pGame;
}

//////////////////////////////////////////////////////////////////////////////////////////////
// CTagPointManager

class CTagPointManager : public ITagPointManager
{
public:
	CTagPointManager( IGame *pGame )  { m_pGame = (CXGame*) pGame; };
	virtual ~CTagPointManager() {};

	// This function creates a tag point in the game world
	virtual ITagPoint *CreateTagPoint(const string &name, const Vec3 &pos, const Vec3 &angles) 
	{
		return m_pGame->CreateTagPoint( name, pos, angles );
	};

	// Retrieves a tag point by name
	virtual ITagPoint *GetTagPoint(const string &name)
	{
		return m_pGame->GetTagPoint( name );
	}

	// Deletes a tag point from the game
	virtual void RemoveTagPoint(ITagPoint *pPoint)
	{
		m_pGame->RemoveTagPoint( pPoint );
	}

	virtual void AddRespawnPoint(ITagPoint *pPoint)
	{
		m_pGame->AddRespawnPoint( pPoint );
	}

	virtual void RemoveRespawnPoint(ITagPoint *pPoint)
	{
		m_pGame->RemoveRespawnPoint( pPoint );
	}

private:
	CXGame *m_pGame;
};

//////////////////////////////////////////////////////////////////////////////////////////////
// CXGame
//!constructor
CXGame::CXGame()
{
	m_pTimeDemoRecorder = NULL;
	m_pScriptObjectGame = NULL;
	m_pScriptTimerMgr = NULL;
	m_pScriptSystem = NULL;
	m_pServer = NULL;
	m_pClient = NULL;
	m_pLog = NULL;
	m_pServerSnooper = NULL;
	m_pNETServerSnooper = 0;
	m_pRConSystem = 0;
	m_pWeaponSystemEx = NULL;
	m_mapTagPoints.clear();
	m_bMenuInitialized = false;
	m_pCurrentUI = 0;	
	m_pIActionMapManager=NULL;
	m_pIngameDialogMgr = new CIngameDialogMgr();
	m_pUISystem = 0;
	mp_model = 0;
#if !defined(LINUX)
	// to avoid all references to movie user in this file
	m_pMovieUser = new CMovieUser(this);
#endif
	m_nPlayerIconTexId = -1;
	m_nVehicleIconTexId = -1;
	m_nBuildingIconTexId = -1;
	m_nUnknownIconTexId = -1;
	m_bMenuOverlay = false;
	m_bUIOverlay = false;
	m_bUIExclusiveInput = false;
	m_bHideLocalPlayer = false;
	m_pCVarCheatMode=NULL;

	m_fTimeGran=m_fFixedStep=m_fTimeGran2FixedStep=m_frFixedStep = 0;
	m_iFixedStep2TimeGran = 0;
	g_language=0;
	g_playerprofile=0;
	g_serverprofile=0;

	m_tPlayerPersistentData.m_bDataSaved=false;
	m_fFadingStartTime=-1.0f;
	cv_game_physics_quality=NULL;
	m_bMapLoadedFromCheckpoint=false;
	m_bSynchronizing = false;

	//m_fTimeToSaveThumbnail = 0;
	m_fNGPThumbDue = 0.0f;			// [NGP] save thumbnails
	m_fNGPLevelStartTime = -1.0f;
	m_fNGPPlaySince = -1.0f;
	m_fNGPTimeScale = 1.0f;			// [NGP] slow motion
	m_fNGPSoundSpeed = 1.0f;		// [NGP] sound speed in slow motion
	m_fNGPPlayerSpeed = 0.0f;		// [NGP] the player's speed in slow motion
	m_fNGPAimSpread = 1.0f;			// [NGP] the player's aim in slow motion
	m_fNGPAimSettle = 0.0f;			// off
	m_bNGPSlowNow = false;
	m_bNGPTimeScaleOn = false;
	m_fNGPTimeScaleSavedStep = 0.0f;
	m_fNGPTimeScaleLast = -1.0f;
	for (int nThumb = 0; nThumb < NGP_THUMB_SLOTS; nThumb++)
	{
		m_nNGPThumbTexId[nThumb] = 0;
		m_nNGPThumbTexW[nThumb] = 0;
		m_nNGPThumbTexH[nThumb] = 0;
	}
	m_pGameMods = NULL;
	m_bLastDoLateSwitch = 0;
	m_bLastCDAuthentication = 0;
	m_bAllowQuicksave = true;

	m_sGameName = "FarCry";
	m_pTagPointManager = new CTagPointManager( this );
	m_nDEBUG_TIMING = 0;
	m_fDEBUG_STARTTIMER = 0;
}

//////////////////////////////////////////////////////////////////////
//!destructor
CXGame::~CXGame()
{
	// [NGP] The device watch's hooks point into CryGame.dll, which CrySystem
	// unloads before it releases the renderer: take them off first. The
	// watch's window subclass went on last (first frame; the screen mode's
	// at CXGame::Init), so it comes off first. The renderer's call of
	// EF_ObjectChange points into CryGame.dll too.
	NGP_RenderItemCheckShutdown();
	NGP_SkyProbeShutdown();
	NGP_TreeBudgetShutdown(m_pSystem);	// [NGP] section 130: the player's sprite ratio back in the cvar
	NGP_SkyGuardShutdown();	// [NGP] the renderer's overflow branch back	// [NGP] sky probe: the CRESky vtable slots back
	NGP_DeviceWatchShutdown(m_pSystem && m_pSystem->GetIRenderer() ? m_pSystem->GetIRenderer()->EF_Query(EFQ_D3DDevice) : NULL);
	NGP_KeyboardLayoutShutdown(m_pSystem);	// [NGP] CryInput's listener list points into CryGame.dll
	NGP_InputFocusShutdown();	// [NGP] the window subclass may outlive the game
	NGP_WindowModeShutdown();
	NGP_PhotoShutdown(this);	// [NGP] photo mode: e_particles_debug back
	NGP_TimeScaleRelease();	// [NGP] slow motion: give fixed_time_step back
	NGP_PngShutdown();	// [NGP] GDI+ of photo mode's PNG files
	NGP_RoomReverbShutdown();	// [NGP] section 126: our DSP unit freed while crysound lives
	NGP_SoundOcclusionShutdown();	// [NGP] section 123: twins freed, CrySoundSystem's slots back (before the sound speed's)
	NGP_SoundSpeedShutdown();	// [NGP] CrySoundSystem's import slots point into CryGame.dll
	NGP_WeaponMaterialsShutdown();	// [NGP] weapon material XML back to CrySystem
	NGP_ScorchShutdown(m_pSystem);	// [NGP] the 3D engine's render callback points into CryGame.dll; marks freed while the renderer lives
	NGP_BloodPoolShutdown();	// [NGP] blood pools: their meshes freed while the renderer lives
	NGP_VehicleBloodShutdown();	// [NGP] blood on vehicles: the same

	m_pScriptSystem->BeginCall("Shutdown");
	m_pScriptSystem->PushFuncParam(0);
	m_pScriptSystem->EndCall();

	if (m_pIngameDialogMgr)
		delete m_pIngameDialogMgr;
	m_pIngameDialogMgr=NULL;

#if !defined(LINUX)
	if (m_pMovieUser)
	{
		if (m_pSystem)
		{
			IMovieSystem *pMovieSystem=m_pSystem->GetIMovieSystem();
			if (pMovieSystem)
			{
				if (pMovieSystem->GetUser()==m_pMovieUser)
					pMovieSystem->SetUser(NULL);
			}
		}
		delete m_pMovieUser;
	}
#endif
	m_pMovieUser=NULL;

	// shutdown the client if there is one
	ShutdownClient();

	// shutdown the server if there is one
	ShutdownServer();

	if (m_pUISystem)
	{
		m_pUISystem->Release();
	}
	SAFE_DELETE(m_pUISystem);


	CScriptObjectUI::ReleaseTemplate();
	CScriptObjectPlayer::ReleaseTemplate();
	CScriptObjectFireParam::ReleaseTemplate();
	CScriptObjectWeaponClass::ReleaseTemplate();
	CScriptObjectVehicle::ReleaseTemplate();
	CScriptObjectSpectator::ReleaseTemplate();
	CScriptObjectAdvCamSystem::ReleaseTemplate();
	CScriptObjectSynched2DTable::ReleaseTemplate();
	CScriptObjectBoids::ReleaseTemplate();
	CScriptObjectRenderer::ReleaseTemplate();
	CScriptObjectGame::ReleaseTemplate();
	CScriptObjectInput::ReleaseTemplate();
	CScriptObjectLanguage::ReleaseTemplate();

	CScriptObjectAI::ReleaseTemplate();
	CScriptObjectServer::ReleaseTemplate();
	CScriptObjectServerSlot::ReleaseTemplate();
	CScriptObjectClient::ReleaseTemplate();
	CScriptObjectStream::ReleaseTemplate();

	cl_scope_flare->Release();
	cl_ThirdPersonRange->Release();

	cl_ThirdPersonOffs->Release();
	cl_ThirdPersonOffsAngHor->Release();
	cl_ThirdPersonOffsAngVert->Release();

	cl_display_hud->Release();
  cl_motiontracker->Release();
  cl_hud_pickup_icons->Release();
  cl_msg_notification->Release();
  cl_hud_name->Release();
	ai_num_of_bots->Release();
	p_name->Release();
	p_model->Release();
	mp_model->Release();
	p_color->Release();
	p_always_run->Release();
	g_language->Release();
	g_playerprofile->Release();
	g_serverprofile->Release();
	g_GC_Frequence->Release();
	p_speed_run->Release();
	p_sprint_scale->Release();

	p_sprint_decoy->Release();
	p_sprint_restore_run->Release();
	p_sprint_restore_idle->Release();

	p_speed_walk->Release();
	p_speed_crouch->Release();
	p_speed_prone->Release();
	p_jump_force->Release();
	p_jump_run_time->Release();
	p_jump_walk_time->Release();
//	p_lean->Release();
	p_lean_offset->Release();
	p_bob_pitch->Release();
	p_bob_roll->Release();
	p_bob_length->Release();
	p_bob_weapon->Release();
	p_bob_fcoeff->Release();
	p_weapon_switch->Release();

	cv_game_physics_quality->Release();

	m_jump_vel->Release();
	m_jump_arc->Release();

	b_camera->Release();

//	f_update->Release();
//	f_draw->Release();
//	f_drawDbg->Release();

	sv_timeout->Release();
	cl_timeout->Release();
	cl_loadtimeout->Release();

	g_LevelName->Release();
	g_GameType->Release();
	g_LeftHanded->Release();

	p_DeadBody->Release();
	p_HitImpulse->Release();
	p_RotateHead->Release();
	a_DrawArea->Release();
	a_LogArea->Release();

	m_pCVarCheatMode->Release();

	pl_JumpNegativeImpulse->Release();

	if (m_pRenderer && (m_nPlayerIconTexId>=0))
		m_pRenderer->RemoveTexture(m_nPlayerIconTexId);
	if (m_pRenderer && (m_nVehicleIconTexId>=0))
		m_pRenderer->RemoveTexture(m_nVehicleIconTexId);
	if (m_pRenderer && (m_nBuildingIconTexId>=0))
		m_pRenderer->RemoveTexture(m_nBuildingIconTexId);
	if (m_pRenderer && (m_nUnknownIconTexId>=0))
		m_pRenderer->RemoveTexture(m_nUnknownIconTexId);
	for (int nThumb = 0; nThumb < NGP_THUMB_SLOTS; nThumb++)	// [NGP] load-menu save thumbnails
	{
		if (m_pRenderer && (m_nNGPThumbTexId[nThumb]>0))
			m_pRenderer->RemoveTexture(m_nNGPThumbTexId[nThumb]);
	}

	SAFE_DELETE(m_pUIHud);
	SAFE_DELETE(m_pWeaponSystemEx);
	SAFE_DELETE(m_pVehicleSystem);
	SAFE_DELETE(m_pPlayerSystem);

	SAFE_DELETE(m_pFlockManager);

	CScriptObjectPlayer::ReleaseTemplate();
	
	//shutdown script stuff
	SAFE_DELETE(m_pScriptObjectGame);	
	SAFE_DELETE(m_pScriptObjectInput);

	SAFE_DELETE(m_pScriptObjectBoids);
	SAFE_DELETE(m_pScriptObjectLanguage);
	SAFE_DELETE(m_pScriptObjectAI);


	// Release the action map
	SAFE_RELEASE(m_pIActionMapManager);
	SAFE_DELETE(m_pScriptTimerMgr);
	// release the tags
	if (!m_mapTagPoints.empty())
	{
		TagPointMap::iterator ti;
		for (ti=m_mapTagPoints.begin();ti!=m_mapTagPoints.end();ti++)
			delete ti->second;
	}

	SAFE_RELEASE(m_pServerSnooper);
	SAFE_RELEASE(m_pNETServerSnooper);
	SAFE_RELEASE(m_pRConSystem);
	SAFE_DELETE(m_pTimeDemoRecorder);
	SAFE_DELETE(m_pGameMods);

	delete m_pTagPointManager;

	// [NGP] The crash report's filter and helper thread live in CryGame.dll:
	// CrySystem's own handler takes over for the rest of the shutdown.
	NGP_CrashReportShutdown();

	// [NGP] Last: CrySystem's allocator entries and the stream proxy vtable
	// point into CryGame.dll, which goes away right after this; the game's
	// own teardown above still ran with the allocator locked.
	NGP_HeapGuardShutdown(NGP_HeapGuardLog);
}

//////////////////////////////////////////////////////////////////////////
bool CXGame::InitClassRegistry()
{
	m_EntityClassRegistry.Init( m_pSystem );
	CPlayerSystem *pPlayerSystem = GetPlayerSystem();
	CVehicleSystem *pVehicleSystem = GetVehicleSystem();
	CWeaponSystemEx *pWeaponSystemEx = GetWeaponSystemEx();	// m10

	assert( pPlayerSystem );
	assert( pVehicleSystem );
	assert( pWeaponSystemEx );

	// Enumerate entity classes.
	EntityClass *entCls = NULL;
	m_EntityClassRegistry.MoveFirst();
	do {
		entCls = m_EntityClassRegistry.Next();
		if (entCls)
		{
			const char* entity_type = entCls->strGameType.c_str();
			EntityClassId ClassId = entCls->ClassId;
			if(strcmp("Player",entity_type)==0)
				pPlayerSystem->AddPlayerClass(ClassId);

			if(strcmp("Vehicle",entity_type)==0)
				pVehicleSystem->AddVehicleClass(ClassId);

			if(strcmp("Projectile",entity_type)==0)
			{
				// cannot be loaded at that point - other scripts must be loaded before
				pWeaponSystemEx->AddProjectileClass(ClassId);
			}
		}
	} while (entCls);
	return true;
}

//////////////////////////////////////////////////////////////////////////
void CXGame::SoftReset()
{
	m_pLog->Log("Soft Reset Begin");
	//allow to reload scripts with(LoadScript)
	m_pScriptSystem->SetGlobalToNull("_localplayer");
	if(m_pScriptSystem)
		m_pScriptSystem->UnloadScripts();

	std::vector<string> vLoadedWeapons;

	for (int i = 0; i != m_pWeaponSystemEx->GetNumWeaponClasses(); ++i)
		vLoadedWeapons.push_back(m_pWeaponSystemEx->GetWeaponClass(i)->GetName());

	m_pWeaponSystemEx->Reset();
#if !defined(LINUX)
	if (m_pSystem->GetIMovieSystem())
		m_pSystem->GetIMovieSystem()->StopAllSequences();
#endif
	m_pScriptObjectGame->Reset();

	m_pScriptSystem->ForceGarbageCollection();
	//m_p3DEngine->ClearRenderResources();

	m_iLastCmdIdx = 0;

	m_pWeaponSystemEx->Init(this);

	for (std::vector<string>::iterator i = vLoadedWeapons.begin(); i != vLoadedWeapons.end(); ++i)
		AddWeapon((*i).c_str());

	//if (GetMyPlayer())
	//	GetMyPlayer()->SetNeedUpdate(true);

	if (m_pCurrentUI) 
	{
		m_pCurrentUI->Reset();
		m_pCurrentUI->Init(m_pScriptSystem);
	}

	m_pLog->Log("Soft Reset End");
}

//////////////////////////////////////////////////////////////////////
//!reset the game before a level reloading
//!this function allow the reloading of all scripts
//!and wipe out all textures from the 3dengine
void CXGame::Reset()
{
	m_pEntitySystem->Reset();

	// Unload all music.
	if (m_pSystem->GetIMusicSystem())
		m_pSystem->GetIMusicSystem()->Unload();

	//allow to reload scripts with(LoadScript)
	m_pScriptSystem->SetGlobalToNull("_localplayer");
	if(m_pScriptSystem)
		m_pScriptSystem->UnloadScripts();

	m_pWeaponSystemEx->Reset();
	m_XSurfaceMgr.Reset();
	m_XAreaMgr.Clear();
	ClearTagPoints();
#if !defined(LINUX)
	if (m_pSystem->GetIMovieSystem())
		m_pSystem->GetIMovieSystem()->Reset(false);
#endif
	m_pScriptObjectGame->Reset();

	m_pScriptSystem->ForceGarbageCollection();
	m_p3DEngine->ClearRenderResources();

	// Must reset all timers.
	m_pScriptTimerMgr->Reset();

	//clen up the input buffer
	if (m_pSystem->GetIInput())
	{
		m_pSystem->GetIInput()->Update(true);
		m_pSystem->GetIInput()->Update(true);
	}
	if (m_pIActionMapManager)
		m_pIActionMapManager->Reset();

	m_iLastCmdIdx = 0;

	//////////////////////////////////////////////////////////////////////////
	// Reset UI.
	//////////////////////////////////////////////////////////////////////////
	if (m_pUISystem)
	{
		m_pUISystem->UnloadAllModels();
		m_pUISystem->StopAllVideo();
		m_p3DEngine->Enable(1);
		//m_pSystem->GetILog()->Log("UISystem: Enabled 3D Engine!");
	}
	if (m_pCurrentUI) 
		m_pCurrentUI->Reset();
	if (m_pUIHud)
		m_pUIHud->Reset();

	if (GetMyPlayer())
		GetMyPlayer()->SetNeedUpdate(true);
}

IXSystem *CXGame::GetXSystem(){return m_pServer?m_pServer->m_pISystem:m_pClient?m_pClient->m_pISystem:NULL;}

//////////////////////////////////////////////////////////////////////
// [NGP] Log sink of the screen mode (NGPWindowMode.cpp).
static void NGP_WindowModeLog(const char *pszLine)
{
	if (gISystem && gISystem->GetILog())
		gISystem->GetILog()->Log("\001%s", pszLine);
}

//////////////////////////////////////////////////////////////////////
// [NGP] The time CryPak gives for a game path, as the renderer reads a
// shader's source and cache (FOpen + GetModificationTime), in whole seconds
// since 1601 (NGPShaderCacheTime.cpp).
static bool NGP_ShaderPakTime(const char *sPath, __int64 &nSec)
{
	ICryPak *pPak = gISystem ? gISystem->GetIPak() : NULL;
	if (!pPak)
		return false;
	FILE *f = pPak->FOpen(sPath, "rb");
	if (!f)
		return false;
	FILETIME ft = pPak->GetModificationTime(f);
	pPak->FClose(f);
	nSec = (((__int64)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000;
	return true;
}

//////////////////////////////////////////////////////////////////////
// [NGP] Log sink of the D3D9 device watch (NGPDeviceWatch.cpp).
static ISystem *s_pNGPWatchSystem = NULL;

static void NGP_DeviceWatchLog(const char *pszLine)
{
	if (s_pNGPWatchSystem && s_pNGPWatchSystem->GetILog())
		s_pNGPWatchSystem->GetILog()->Log("%s", pszLine);	// : verbosity 1, reaches log.txt
}

// [NGP] Log sink of the sky probe (NGPSkyProbe.cpp).
static void NGP_SkyProbeLog(const char *pszFmt, ...)
{
	char sz[512];
	va_list args;
	va_start(args, pszFmt);
	_vsnprintf(sz, sizeof(sz), pszFmt, args);
	va_end(args);
	sz[sizeof(sz) - 1] = 0;
	NGP_DeviceWatchLog(sz);
}

//////////////////////////////////////////////////////////////////////
//! Initialize the game. This must be called before calling other functions of this class.
bool CXGame::Init(struct ISystem *pSystem,bool bDedicatedSrv,bool bInEditor,const char *szGameMod)
{	
	// Setup the system and 3D Engine pointers
	m_pSystem	= pSystem;

	m_pGameMods = new CGameMods(this);

	gISystem = pSystem;
	NGP_HeapGuardInit(pSystem);	// [NGP] first: every later load runs with the allocator locked
	{
		// [NGP] AI target guard (NGPAITargetGuard.cpp, section 125)
		char szNGPInfo[256];
		NGP_AITargetGuardInit(pSystem, szNGPInfo, sizeof(szNGPInfo));
		pSystem->GetILog()->Log("\001[NGP] AITargetGuard %s", szNGPInfo);
	}
	m_bDedicatedServer=bDedicatedSrv;
	m_XAreaMgr.Init( pSystem );
	m_bEditor=bInEditor;


	m_bRelaunch=false;
	m_bMovieSystemPaused = false;
	m_bIsLoadingLevelFromFile=false;
	
	m_bOK = false;
	m_bUpdateRet = true;
	m_pClient	= NULL;
	m_pServer	= NULL;

  m_pSystem->GetILog()->Log("Game Initialization");
#if !defined(LINUX)	
	IMovieSystem *pMovieSystem=m_pSystem->GetIMovieSystem();
	if (pMovieSystem)
		pMovieSystem->SetUser(m_pMovieUser);
#endif
	if (!m_pTimeDemoRecorder)
		m_pTimeDemoRecorder = new CTimeDemoRecorder(pSystem);
  
	m_pUIHud = NULL;
	m_pNetwork= m_pSystem->GetINetwork();
	m_pLog= m_pSystem->GetILog();
	m_p3DEngine	= m_pSystem->GetI3DEngine();
	m_pRenderer = m_pSystem->GetIRenderer();
	m_pScriptSystem=pSystem->GetIScriptSystem();
	m_pEntitySystem=m_pSystem->GetIEntitySystem();

	// [NGP] ngp_screen_mode (NGPWindowMode.cpp); the editor owns its viewports.
	if (!m_bEditor && !m_bDedicatedServer)
	{
		NGP_WindowModeInit(m_pSystem, NGP_WindowModeLog);
		// [NGP] the mouse CryInput took at its init, free until play (NGPMouseCapture.cpp)
		NGP_MouseCaptureInit(m_pSystem, NGP_WindowModeLog);
		// [NGP] the layout hotkeys, which the exclusive keyboard keeps from Windows (NGPKeyboardLayout.cpp)
		NGP_KeyboardLayoutInit(m_pSystem, NGP_WindowModeLog);
		// [NGP] keys released in another window let go on focus changes (NGPInputFocus.cpp)
		NGP_InputFocusInit(m_pSystem, NGP_WindowModeLog);
		// [NGP] sound speed in slow motion (NGPSoundSpeed.cpp): before the UI starts any sound
		NGP_SoundSpeedInit(NGP_WindowModeLog);
		// [NGP] muffled sound through walls (NGPSoundOcclusion.cpp, section 123): rides on the sound speed hooks
		NGP_SoundOcclusionInit(m_pSystem, NGP_WindowModeLog);
		// [NGP] room reverb (NGPRoomReverb.cpp, section 126): a DSP unit of crysound's mixer; after the occlusion (its hooks feed it)
		NGP_RoomReverbInit(m_pSystem, NGP_WindowModeLog);
	}
	// [NGP] Section 128: the physical world's entity grid is set only by the
	// 3D engine's level load (SetupEntityGrid); CPhysicalWorld::Init leaves its
	// axis and cells unset, and a ray cast before the first level read them
	// (boot crash in RayWorldIntersection, CryPhysics.dll+0xC1710). An empty
	// one-cell grid until then; the level load replaces it.
	if (!m_bEditor && m_pSystem->GetIPhysicalWorld())
	{
		m_pSystem->GetIPhysicalWorld()->SetupEntityGrid(2, vectorf(0, 0, 0), 1, 1, 2048.0f, 2048.0f);
		NGP_WindowModeLog("[NGP] PHYSGRID empty one-cell entity grid until the first level");
	}
	// [NGP] D3D9 device watch armed before the game init loads anything (the
	// first frame used to arm it): the models loaded here get the watch's
	// system-memory dynamic buffers and default-pool tracking too. The window
	// joins at the first frame (NGP_DeviceWatchTick in Update): its subclass
	// still goes on top of the screen mode's, the order ~CXGame takes them off.
	s_pNGPWatchSystem = m_pSystem;
	if (!m_bEditor && m_pRenderer)
		NGP_DeviceWatchTick(m_pRenderer->EF_Query(EFQ_D3DDevice), m_pRenderer, NULL, NGP_DeviceWatchLog);
	// [NGP] ngp_wmtl* (NGPWeaponMaterials.cpp); also in the editor, for the preview.
	if (!m_bDedicatedServer)
		NGP_WeaponMaterialsInit(m_pSystem);
	// [NGP] section 96 ngp_wmodel_hd (NGPWeaponModels.cpp). Not on a dedicated
	// server: without the CVar every path stays the game's.
	if (!m_bDedicatedServer)
		NGP_WeaponModelsInit(m_pSystem);

	// Register game rendering callback.
	//[Timur] m_p3DEngine->SetRenderCallback( OnRenderCallback,this );
	// [NGP] The callback draws the burnt ground under vehicle wrecks (NGPScorch.cpp)
	// and the blood pools seen from outdoors. Also in the Sandbox editor, which
	// runs NGPlus in its game mode and has no render callback of its own; there
	// the marks never burn the level's grass or terrain (section 101).
	if (!m_bDedicatedServer)
		NGP_ScorchInit(m_pSystem, m_bEditor);
	// [NGP] Blood pools drawn by NGPlus (NGPBloodPool.cpp): their containers draw through it.
	NGP_BloodPoolInit(m_pSystem);
	NGP_VehicleBloodInit(m_pSystem);	// [NGP] blood on vehicles
	
	// init subsystems
#ifndef _XBOX
	m_pServerSnooper=m_pNetwork->CreateServerSnooper(this);
	m_pNETServerSnooper=m_pNetwork->CreateNETServerSnooper(this);
	m_pRConSystem=m_pNetwork->CreateRConSystem();
#endif
	m_pWeaponSystemEx = new CWeaponSystemEx();
	m_pVehicleSystem = new CVehicleSystem();
	m_pPlayerSystem = new CPlayerSystem();
	m_pFlockManager = new CFlockManager(m_pSystem);

	CScriptObjectUI::InitializeTemplate(m_pScriptSystem);

	// init is not necessary for now, but add here if it later is
	m_pScriptObjectGame=new CScriptObjectGame;
	CScriptObjectGame::InitializeTemplate(m_pScriptSystem);

	m_pScriptObjectInput=new CScriptObjectInput;
	CScriptObjectInput::InitializeTemplate(m_pScriptSystem);
	m_pScriptObjectLanguage=new CScriptObjectLanguage;
	CScriptObjectLanguage::InitializeTemplate(m_pScriptSystem);
	m_pScriptObjectBoids = new CScriptObjectBoids;
	CScriptObjectBoids::InitializeTemplate(m_pScriptSystem);
	m_pScriptObjectAI = new CScriptObjectAI;
	CScriptObjectAI::InitializeTemplate(m_pScriptSystem);
	CScriptObjectServer::InitializeTemplate(m_pScriptSystem);

	CScriptObjectPlayer::InitializeTemplate(m_pScriptSystem);
	CScriptObjectFireParam::InitializeTemplate(m_pScriptSystem);
	CScriptObjectWeaponClass::InitializeTemplate(m_pScriptSystem);
	CScriptObjectVehicle::InitializeTemplate(m_pScriptSystem);
	CScriptObjectSpectator::InitializeTemplate(m_pScriptSystem);
	CScriptObjectAdvCamSystem::InitializeTemplate(m_pScriptSystem);
	CScriptObjectSynched2DTable::InitializeTemplate(m_pScriptSystem);
	CScriptObjectRenderer::InitializeTemplate(m_pScriptSystem);


	m_pScriptObjectGame->Init(m_pScriptSystem, this);
	m_pScriptObjectInput->Init(m_pScriptSystem,this,m_pSystem);


	m_pScriptObjectBoids->Init(m_pScriptSystem,m_pSystem,m_pFlockManager);
	m_pScriptObjectLanguage->Init(m_pScriptSystem,&m_StringTableMgr);
	m_pScriptObjectAI->Init(m_pScriptSystem,m_pSystem,this);

	CScriptObjectServerSlot::InitializeTemplate(m_pScriptSystem);
	CScriptObjectClient::InitializeTemplate(m_pScriptSystem);
	CScriptObjectStream::InitializeTemplate(m_pScriptSystem);
	
	m_pScriptTimerMgr=new CScriptTimerMgr(m_pScriptSystem,m_pSystem->GetIEntitySystem(),this);

// making some constants accessable to the script
	m_pScriptSystem->SetGlobalValue("FireActivation_OnPress",ePressing);
	m_pScriptSystem->SetGlobalValue("FireActivation_OnRelease",eReleasing);
	m_pScriptSystem->SetGlobalValue("FireActivation_OnHold",eHolding);
	
	m_pScriptSystem->SetGlobalValue("ENTITYTYPE_PLAYER", ENTITYTYPE_PLAYER);
	m_pScriptSystem->SetGlobalValue("ENTITYTYPE_WAYPOINT", ENTITYTYPE_WAYPOINT);
	m_pScriptSystem->SetGlobalValue("ENTITYTYPE_OWNTEAM", ENTITYTYPE_OWNTEAM);

/*	m_pScriptSystem->SetGlobalValue("CMD_GO", CMD_GO);
	m_pScriptSystem->SetGlobalValue("CMD_ATTACK", CMD_ATTACK);
	m_pScriptSystem->SetGlobalValue("CMD_DEFEND", CMD_DEFEND);
	m_pScriptSystem->SetGlobalValue("CMD_COVER", CMD_COVER);
	m_pScriptSystem->SetGlobalValue("CMD_BARRAGEFIRE", CMD_BARRAGEFIRE);*/

	InitConsoleVars();

	// [NGP] Undo NGPlus state left in vanilla's cfgs and a g_language no
	// root pak serves; before SetCurrentMod, which reads the mod language.
	if (!m_bDedicatedServer)
		NGP_RepairVanillaCfgs(m_pSystem);

	if (szGameMod && szGameMod[0])
	{
		// apply the mod without restarting as the game just started!
		GetModsInterface()->SetCurrentMod(szGameMod,false);
		// [NGP] The mod folder and the mod language's pak may bring a
		// German pak's marker (InitConsoleVars checked the booted paks).
		NGP_ApplyGoreLock("mod language");
	}

	// [NGP] Compiled shader caches put in step with their sources, read
	// through CryPak as the renderer reads them (the mod's files are in it
	// from here on), before a level loads a shader: else in a daylight saving
	// season of the other state than a cache's date every load of a shader
	// compiles its programs again (NGPShaderCacheTime.cpp).
	if (!m_bDedicatedServer)
		NGP_ShaderCacheTimesFix("", NGP_ShaderPakTime, NGP_WindowModeLog);
	
	InitClassRegistry();
		
	// execute the "main"-script (to pre-load other scripts, etc.)
	m_pScriptSystem->ExecuteFile("scripts/main.lua");
	m_pScriptSystem->BeginCall("Init");
	m_pScriptSystem->PushFuncParam(0);
	m_pScriptSystem->EndCall();

	// initialize the surface-manager
	m_XSurfaceMgr.Init(m_pScriptSystem,m_p3DEngine,GetSystem()->GetIPhysicalWorld());
	
	// init key-bindings
	if(!m_bDedicatedServer)
		InitInputMap();

	// create various console-commands/variables
	InitConsoleCommands();
	
	// loading the main language-string-table
	if (!m_StringTableMgr.Load(GetSystem(),*m_pScriptObjectLanguage,g_language->GetString()))
		m_pLog->Log("cannot load language file [%s]",g_language->GetString());
		
	// creating HUD interface
	m_pLog->Log("Initializing UI");
	m_pUIHud = new CUIHud(this,m_pSystem);

	// [NGP] NGPlus's own system.cfg / game.cfg over the root ones CrySystem
	// booted with (VANILLA_ISOLATION_SPEC.md). Before the first quit there is
	// no mod copy yet: the root game.cfg, and the root values stay.
	{
		string sModSystemCfg = NGP_ModCfgPath("system.cfg");
		string sModGameCfg = NGP_ModCfgPath("game.cfg");
		if (!NGP_PathExists(sModSystemCfg.c_str()))
			sModSystemCfg = "";
		if (!NGP_PathExists(sModGameCfg.c_str()))
			sModGameCfg = "game.cfg";
		m_pLog->Log("\001[NGP] Configuration: system '%s', game '%s'",
			sModSystemCfg.empty() ? "(root boot)" : sModSystemCfg.c_str(), sModGameCfg.c_str());
		LoadConfiguration(sModSystemCfg, sModGameCfg);
	}

	//////////////////////////////////////////////////////////////////////////
	// Materials
	// load materials (once before all, this info stays till we quit the game - no need to load material later)
	// first load normal materials
	m_XSurfaceMgr.LoadMaterials("scripts/materials");
 
	if(!m_bDedicatedServer)
	{
		m_pSystem->GetIConsole()->ShowConsole(0);
		// [NGP] Vanilla had `if (!bInEditor)` gating this whole block. The
		// gate skipped CUISystem::Create -- which is what loads UISystem.lua
		// and registers the `UI` script-object globally. Without `UI` in the
		// Sandbox editor's game-mode, every NGPlus screen (PDA, PerkModal,
		// NGPlusOptions, PerksScreen) failed to register and TAB silently
		// did nothing. Removed the gate around creation so `UI` is available
		// in editor too. The m_bMenuOverlay assignment below stays editor-
		// gated so the main menu does NOT pop up over editor work
		// (UI:OnInit also ends with DeactivateAllScreens, keeping the
		// initial state clean).
		//-------------------------------------------------------------------------------------------------
		m_pUISystem = new CUISystem;

		if (m_pUISystem)
		{
			m_pUISystem->Create(this, m_pSystem, m_pScriptSystem, "Scripts/MenuScreens/UISystem.lua", 1);
		}
		else
		{
			m_pLog->Log("Failed to create UI System!");
		}
		//-------------------------------------------------------------------------------------------------

		//-------------------------------------------------------------------------------------------------
		if (m_pUISystem && !bInEditor)  // [NGP] menu overlay stays game-only
		{
			m_bMenuOverlay = 1;
		}
		//-------------------------------------------------------------------------------------------------
	}
	else
		m_pSystem->GetIConsole()->ShowConsole(true);

	// load textures used as icons by the mini-map
	if (m_pRenderer)
	{
		ITexPic *pPic;
		pPic=m_pRenderer->EF_LoadTexture("gui/map_player", FT_NOREMOVE, 0, eTT_Base);
		if (pPic && pPic->IsTextureLoaded())
			m_nPlayerIconTexId=pPic->GetTextureID();
		pPic=m_pRenderer->EF_LoadTexture("gui/map_vehicle", FT_NOREMOVE, 0, eTT_Base);
		if (pPic && pPic->IsTextureLoaded())
			m_nVehicleIconTexId=pPic->GetTextureID();
		pPic=m_pRenderer->EF_LoadTexture("gui/map_building", FT_NOREMOVE, 0, eTT_Base);
		if (pPic && pPic->IsTextureLoaded())
			m_nBuildingIconTexId=pPic->GetTextureID();
		pPic=m_pRenderer->EF_LoadTexture("gui/map_unknown", FT_NOREMOVE, 0, eTT_Base);
		if (pPic && pPic->IsTextureLoaded())
			m_nUnknownIconTexId=pPic->GetTextureID();
	}

	if(!bInEditor)
		m_pEntitySystem->SetDynamicEntityIdMode(true);	

#if !defined(_XBOX) && !defined(PS2) && !defined(LINUX)
	SetCursor(NULL);
#endif

	//////////////////////////////////////////////////////////////////////////
	
	DevModeInit();
	m_bOK = true;	
	e_deformable_terrain = NULL;

	return (true);
}

//////////////////////////////////////////////////////////////////////
//! game-mainloop
bool CXGame::Run(bool &bRelaunch)
{
    //_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF | _CRTDBG_LEAK_CHECK_DF);
	
	if(m_bDedicatedServer)
	{
		return Update();
	}
	else 
	{
		//static float fLastFrame=0;
		m_bRelaunch=false;
		while(1) 
		{		
			if (!Update()) 
				break;
		}

		bRelaunch=m_bRelaunch;
	}
	return true;
}

#if !defined(_XBOX) && !defined(PS2) && !defined(LINUX)
#include <Mmsystem.h>
#include ".\game.h"
#pragma comment (lib , "Winmm.lib")
#else
#define GetCurrentTime() ((unsigned int)(GetSystem()->GetITimer()->GetCurrTime() * 1000.f))
#endif

//////////////////////////////////////////////////////////////////////////
bool CXGame::IsInPause(IProcess *pProcess)
{
	bool bPause = (m_bMenuOverlay && (!IsMultiplayer()));
	//check if the game is in pause or in menu mode
	if ((pProcess->GetFlags() & PROC_MENU) && !IsMultiplayer())
		bPause=true;
	// [NGP] photo mode stops the world with the engine's own pause (NGPPhotoMode.h)
	if (NGP_PhotoPauses() && !IsMultiplayer())
		bPause=true;

	return (bPause);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Checks CrySystem's small-block free lists once a frame and logs
// the first frame a list is broken (NGPHeapCheck.cpp): the crash that
// follows such damage comes much later, at an unrelated allocation.
static void NGP_HeapCheckTick(ISystem *pSystem)
{
	static bool s_bLogged = false;
	if (!s_bLogged)
	{
		char szInfo[160];
		NGP_HeapCheckArm(szInfo, sizeof(szInfo));
		pSystem->GetILog()->Log("\001[NGP] HEAPCHK %s", szInfo);	// \001: verbosity 1, reaches log.txt
		s_bLogged = true;
	}
	char szReport[256];
	if (NGP_HeapCheckRun(szReport, sizeof(szReport)) >= 0)
		pSystem->GetILog()->LogError("[NGP] HEAPCHK broken free list in CrySystem.dll: %s", szReport);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Full walk of CrySystem's free lists at a named place of a level
// load (NGPHeapCheck.h): a level load runs in one frame, so the per-frame
// check cannot tell its steps apart.
void NGP_HeapCheckAt(ISystem *pSystem, const char *szWhere)
{
	// [NGP] Also the heap guard's frame work (NGPHeapGuard.cpp): a level load
	// is one long frame, and stream proxies released off the main thread
	// meanwhile wait for the main thread.
	NGP_HeapGuardTick(NGP_HeapGuardLog);
	if (!pSystem || !NGP_HeapCheckArm(NULL, 0))
		return;
	LARGE_INTEGER nFreq, nStart, nEnd;
	QueryPerformanceFrequency(&nFreq);
	QueryPerformanceCounter(&nStart);
	char szReport[256];
	int nNodes = 0;
	int nBroken = NGP_HeapCheckFull(szReport, sizeof(szReport), &nNodes);
	QueryPerformanceCounter(&nEnd);
	double fMs = (double)(nEnd.QuadPart - nStart.QuadPart) * 1000.0 / (double)nFreq.QuadPart;
	if (nBroken >= 0)
		pSystem->GetILog()->LogError("[NGP] HEAPCHK broken free list in CrySystem.dll at %s: %s", szWhere, szReport);
	else
		pSystem->GetILog()->Log("\001[NGP] HEAPCHK at %s: sound, %d free nodes, %.1f ms", szWhere, nNodes, fMs);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Slow motion (Adrenaline perk). CTimer::Update advances by
// fixed_time_step instead of the measured frame time while that CVar is not
// 0, so setting it to (real length of the last frame) x scale before every
// system update slows the whole game clock by the scale. The mouse look reads
// mouse deltas, not the frame time, so aiming stays at full speed.
// A frame longer than this (a hitch, the first frame after a pause) counts as
// this long, so slow motion never jumps the game clock.
#define NGP_TIMESCALE_MAX_DT 0.1f
// fixed_time_step 0 means "off" to CTimer: never hand it a 0 step.
#define NGP_TIMESCALE_MIN_STEP 0.0001f
// Lag of the game clock behind the real one below which giving
// fixed_time_step back is no visible jump.
#define NGP_TIMESCALE_SYNC_LAG 0.02f
//
// The lag: CTimer in fixed-step mode only adds the steps to its current time
// and leaves its real-time base alone; back at fixed_time_step 0 it reads
// current = counter - base again, so everything slow motion held back (and
// the clamped long frames) would come back as ONE frame of a second or two
// (physics, AI and entities all stepped by it). After slow motion the CVar
// therefore stays ours, stepping at real speed, until the lag is gone (a
// level load resets the timer) or a frame comes where nothing simulates: a
// pause (CSystem::Update skips physics, AI, entities and the movie system)
// or a level load. There the lag is paid in one jump nobody sees. The game
// clock lags the async clock meanwhile; nothing compares the two.

void CXGame::NGP_TimeScaleTick(bool bPause)
{
	if (!m_pSystem || !m_pSystem->GetITimer())
		return;
	ITimer *pTimer = m_pSystem->GetITimer();
	float fNow = pTimer->GetAsyncCurTime();
	float fRawDt = (m_fNGPTimeScaleLast < 0.0f) ? 0.0f : fNow - m_fNGPTimeScaleLast;
	m_fNGPTimeScaleLast = fNow;
	// The async clock restarts on every level load (ITimer::Reset).
	if (fRawDt < 0.0f)
		fRawDt = 0.0f;

	if (m_bEditor || IsMultiplayer())
	{
		m_bNGPSlowNow = false;
		NGP_TimeScaleRelease();
		NGP_SoundSpeedSetFactor(1.0f);
		return;
	}
	// [NGP] Photo mode holds the game clock (NGPPhotoMode.h): the renderer's
	// shader clock and every _time reader stand still. Its settle phase is a
	// pause, where the release below pays the time held back.
	if (NGP_PhotoHoldsClock())
	{
		m_bNGPSlowNow = false;
		NGP_SoundSpeedSetFactor(1.0f);
		ICVar *pHold = m_pSystem->GetIConsole() ? m_pSystem->GetIConsole()->GetCVar("fixed_time_step") : NULL;
		if (!pHold)
			return;
		if (!m_bNGPTimeScaleOn)
		{
			m_fNGPTimeScaleSavedStep = pHold->GetFVal();
			m_bNGPTimeScaleOn = true;
		}
		pHold->Set(NGP_PHOTO_FREEZE_STEP);
		return;
	}
	// [NGP] Photo mode's run of time (the run key held) takes the place of
	// the slow motion's scale while it lasts.
	float fPhotoRun = NGP_PhotoRunScale();
	float fScale = (fPhotoRun > 0.0f) ? fPhotoRun : m_fNGPTimeScale;
	bool bScaled = (fScale < 0.999f || fScale > 1.001f);
	// A hidden HUD (cl_display_hud 0) is a cutscene with the NO_HUD flag (or
	// the console): it plays at normal speed until the HUD is back.
	bool bHudOff = (cl_display_hud && cl_display_hud->GetIVal() == 0);
	bool bSlow = bScaled && !bPause && !bHudOff && !m_bIsLoadingLevelFromFile;
	// [NGP] the player moves faster than the world in the same frames
	// (NGP_PlayerSpeedMul, CPlayer movement); not in photo mode's run
	m_bNGPSlowNow = bSlow && fPhotoRun <= 0.0f;
	// [NGP] The sounds slow down in the same frames (the pause menu's own
	// sounds, a cutscene's and a loading screen's play at normal speed).
	NGP_SoundSpeedSetFactor(bSlow ? m_fNGPSoundSpeed : 1.0f);
	if (!bSlow && !m_bNGPTimeScaleOn)
		return;		// the engine's own clock

	ICVar *pStep = m_pSystem->GetIConsole() ? m_pSystem->GetIConsole()->GetCVar("fixed_time_step") : NULL;
	if (!pStep)
		return;

	if (!bSlow)
	{
		// GetCurrTime is the clock of the last timer update, which ran right
		// after the previous call here (fNow - fRawDt on the async clock).
		float fLag = (fNow - fRawDt) - pTimer->GetCurrTime();
		if (fLag < NGP_TIMESCALE_SYNC_LAG || bPause || m_bIsLoadingLevelFromFile
				|| m_fNGPTimeScaleSavedStep != 0.0f)	// a fixed step of its own: no real-time clock to catch up with
		{
			NGP_TimeScaleRelease();
			return;
		}
		pStep->Set(fRawDt < NGP_TIMESCALE_MIN_STEP ? NGP_TIMESCALE_MIN_STEP : fRawDt);
		return;
	}

	if (!m_bNGPTimeScaleOn)
	{
		m_fNGPTimeScaleSavedStep = pStep->GetFVal();
		m_bNGPTimeScaleOn = true;
	}
	float fDt = fRawDt;
	if (fDt > NGP_TIMESCALE_MAX_DT)
		fDt = NGP_TIMESCALE_MAX_DT;
	float fStep = fDt * fScale;
	if (fStep < NGP_TIMESCALE_MIN_STEP)
		fStep = NGP_TIMESCALE_MIN_STEP;
	pStep->Set(fStep);
}

// Gives fixed_time_step back the value it had before slow motion took it.
void CXGame::NGP_TimeScaleRelease()
{
	if (!m_bNGPTimeScaleOn)
		return;
	m_bNGPTimeScaleOn = false;
	ICVar *pStep = (m_pSystem && m_pSystem->GetIConsole()) ? m_pSystem->GetIConsole()->GetCVar("fixed_time_step") : NULL;
	if (pStep)
		pStep->Set(m_fNGPTimeScaleSavedStep);
}

//////////////////////////////////////////////////////////////////////
//! update all game and children
bool CXGame::Update()
{
	// [NGP] Runtime fixes of retail engine bugs (NGPEnginePatch.cpp), once,
	// before the first frame draws anything.
	static bool s_bNGPPatched = false;
	if (!s_bNGPPatched)
	{
		s_bNGPPatched = true;
		char szInfo[160];
		NGP_PatchBoxOcclusionLoop(szInfo, sizeof(szInfo));
		m_pSystem->GetILog()->Log("\001[NGP] ENGINEPATCH %s", szInfo);
		NGP_PatchPhysicsFanLimit(szInfo, sizeof(szInfo));
		m_pSystem->GetILog()->Log("\001[NGP] ENGINEPATCH %s", szInfo);
		// CryAnimation's character decals: found here, set by Lua (section 113).
		NGP_PatchCharDecals(szInfo, sizeof(szInfo));
		m_pSystem->GetILog()->Log("\001[NGP] ENGINEPATCH %s", szInfo);
		// After CrySystem's own handler is in (NGPCrashReport.cpp).
		NGP_InstallCrashReport();
		m_pSystem->GetILog()->Log("\001[NGP] CRASHREPORT armed: Mods/FarCryNGPlus/crash_report.txt; %s",
			NGP_CrashReportHelperInfo());
	}
	NGP_HeapCheckTick(m_pSystem);	// [NGP]
	// [NGP] Section 118: how much of the 2 GB address space is left, every 30 s and when the
	// window is minimized or comes back (NGPMemWatch.cpp). Not in the editor.
	if (!m_bEditor)
	{
		char szNGPMem[600];
		if (NGP_MemWatchTick(GetTickCount(), m_pSystem->GetIRenderer() ? m_pSystem->GetIRenderer()->GetHWND() : NULL,
			szNGPMem, sizeof(szNGPMem)))
			m_pSystem->GetILog()->Log("\001[NGP] %s", szNGPMem);
	}
	NGP_HeapGuardUpdate(this);	// [NGP] deferred stream proxies, ngp_heap_guard
	NGP_CharDecalUpdate(m_pSystem);	// [NGP] ends a burst of character decals (section 113)
	// [NGP] Character view distance (NGPCharViewDist.cpp): the sweep over the AI
	// characters, four times a second. Not in the editor.
	if (!m_bEditor)
		NGP_CharViewDistUpdate(this);
	// [NGP] Object draw distance and character detail (NGPObjViewDist.cpp,
	// section 120): writes e_obj_view_dist_ratio / ca_LodBias when the wanted
	// value changes. Not in the editor.
	if (!m_bEditor)
		NGP_ObjViewDistUpdate(this);
	// [NGP] D3D9 device watch: device loss, Reset results, resources blocking a
	// Reset, and the recovery of a Reset the retail renderer cannot finish.
	// Not in the editor: its viewports are MFC windows.
	s_pNGPWatchSystem = m_pSystem;
	if (!m_bEditor)
	{
		NGP_DeviceWatchTick(m_pSystem->GetIRenderer() ? m_pSystem->GetIRenderer()->EF_Query(EFQ_D3DDevice) : NULL,
			m_pSystem->GetIRenderer(), m_pSystem->GetIRenderer() ? m_pSystem->GetIRenderer()->GetHWND() : NULL,
			NGP_DeviceWatchLog);
		NGP_RenderItemCheckTick(m_pSystem->GetIRenderer());
		// [NGP] section 130: the sky kept out of the renderer's object overflow (NGPSkyGuard.h), once the renderer has its device (not tied to the device watch: an overlay on the device turns the watch off)
		if (m_pSystem->GetIRenderer() && m_pSystem->GetIRenderer()->EF_Query(EFQ_D3DDevice))
			NGP_SkyGuardTick(m_pSystem->GetIRenderer(), NGP_SkyProbeLog);
		// [NGP] section 130: far vegetation to sprites while the last frame's render objects near the pool's end (NGPTreeBudget.h); in single-player play only
		NGP_TreeBudgetTick(m_pSystem, GetMyPlayer() && !m_bMenuOverlay && !IsMultiplayer(), NGP_SkyProbeLog);
		// [NGP] sky probe (NGP_SKY_PROBE=1 only): frames of a running level whose main pass drew no sky
		if (GetMyPlayer())
			NGP_SkyProbeTick(m_pSystem->GetIRenderer(), NGP_SkyProbeLog);
	}
	// [NGP] Screen mode: r_Fullscreen / size from ngp_screen_mode, borderless window.
	if (!m_bEditor && !m_bDedicatedServer)
	{
		NGP_WindowModeTick(m_pSystem);
		// [NGP] Windowed / borderless: the mouse is captured only during play (NGPMouseCapture.cpp):
		// a level runs (intro videos and the main menu have no player) and no menu or UI
		// overlay with the cursor is up (pause menu, PDA, load page).
		bool bNGPPlaying = GetMyPlayer() && !m_bMenuOverlay
			&& !(m_bUIOverlay && m_pUISystem && m_pUISystem->IsMouseCursorVisible());
		NGP_MouseCaptureTick(m_pSystem, NGP_WindowModeCurrent(), bNGPPlaying);
		// [NGP] Section 123: looping sounds priced again and cross-faded, on the
		// real clock (the async clock restarts on a level load: no step then).
		{
			static float s_fNGPOccLast = -1.0f;
			float fNGPOccNow = m_pSystem->GetITimer() ? m_pSystem->GetITimer()->GetAsyncCurTime() : 0.0f;
			float fNGPOccDt = (s_fNGPOccLast < 0.0f || fNGPOccNow < s_fNGPOccLast) ? 0.0f : fNGPOccNow - s_fNGPOccLast;
			s_fNGPOccLast = fNGPOccNow;
			if (fNGPOccDt > NGP_OCC_TICK_MAX_DT)
				fNGPOccDt = NGP_OCC_TICK_MAX_DT;
			NGP_SoundOcclusionTick(fNGPOccDt, !IsMultiplayer());
			// [NGP] section 126: the room measured by rays, only while a level runs
			// (the main menu has no player and no level to measure)
			NGP_RoomReverbTick(fNGPOccDt, !IsMultiplayer() && GetMyPlayer() != NULL, bNGPPlaying);
		}
		// [NGP] The keyboard layout changed (a hotkey, or another window): CryInput's
		// key names are built again (NGPKeyboardLayout.cpp); then the key names of
		// Options > Controls, and Lua (NGP_OnKeyboardLayout, KeyboardLayout.lua).
		if (NGP_KeyboardLayoutTick(m_pSystem))
		{
			m_StringTableMgr.NGPRefreshControls();
			HSCRIPTFUNCTION hNGPLayout = m_pScriptSystem->GetFunctionPtr("NGP_OnKeyboardLayout");
			if (hNGPLayout)
			{
				NGPKeyboardLayoutInfo NGPInfo;
				NGP_KeyboardLayoutGetInfo(&NGPInfo);
				m_pScriptSystem->BeginCall(hNGPLayout);
				m_pScriptSystem->PushFuncParam((int)(NGPInfo.nHKL & 0xFFFF));	// the language id
				m_pScriptSystem->EndCall();
				m_pScriptSystem->ReleaseFunc(hNGPLayout);
			}
		}
	}
	// [NGP] Weapon material presets on the weapon models (NGPWeaponMaterials.cpp).
	if (!m_bDedicatedServer)
		NGP_WeaponMaterialsTick(m_pSystem, m_pWeaponSystemEx);

	if (!m_nDEBUG_TIMING)
	{
		m_fDEBUG_STARTTIMER = m_pSystem->GetITimer()->GetAsyncCurTime();
		m_nDEBUG_TIMING = 1;
	}

	if (!m_bEditor)
	{
		if (!m_bMenuOverlay || !m_pUISystem || m_pUISystem->GetScriptObjectUI()->CanRenderGame())
		{
			m_p3DEngine->Enable(1);
		}
		else
		{
			m_p3DEngine->Enable(0);
		}
	}

	bool bRenderFrame = (!m_pSystem->GetViewCamera().GetPos().IsZero() || m_bMenuOverlay || m_bUIOverlay) 
											&& g_Render->GetIVal() != 0;

	//////////////////////////////////////////////////////////////////////////
	// Start Profiling frame
	m_pSystem->GetIProfileSystem()->StartFrame();
	//////////////////////////////////////////////////////////////////////////
	FUNCTION_PROFILER( m_pSystem,PROFILE_GAME );

	ITimer *pTimer=m_pSystem->GetITimer();
	pTimer->MeasureTime("EnterGameUp");
	//Timur[10/2/2002]
	// Cannot Run Without System.
	assert( m_pSystem );

	float	maxFPS=g_maxfps->GetFVal();
	if(maxFPS>0)
	{
//		float	extraTime = pTimer->GetAsyncCurTime() + 1.0f/maxFPS - pTimer->GetFrameTime();
//		while(extraTime - pTimer->GetAsyncCurTime() > 0)
//			;
		DWORD	extraTime = (DWORD)((1.0f/maxFPS - pTimer->GetFrameTime())*1000.0f);
#if !defined(LINUX)
		if(extraTime>0&&extraTime<300)//thread sleep not process sleep
			Sleep(extraTime);
#endif
	}

	PhysicsVars *pVars = m_pSystem->GetIPhysicalWorld()->GetPhysVars();
	float fTimeGran=pVars->timeGranularity,	fFixedStep=g_MP_fixed_timestep->GetFVal();
	if (fTimeGran!=m_fTimeGran || fFixedStep!=m_fFixedStep)
	{
		m_fTimeGran = fTimeGran; m_fFixedStep = fFixedStep;
		if (fFixedStep>0)
		{
			m_fTimeGran2FixedStep = fTimeGran/fFixedStep;
			m_iFixedStep2TimeGran = (int)(fFixedStep/fTimeGran+0.5f);
			m_frFixedStep = 1.0f/fFixedStep;
		}
		else
			m_iFixedStep2TimeGran = 0;
		m_frTimeGran = 1.0f/fTimeGran;
	}
	pVars->bMultiplayer = IsMultiplayer() ? 1:0;

	//check what is the current process 
	//bool bPause=false;
	IProcess *pProcess=m_pSystem->GetIProcess();
	if (!pProcess)
		return false;

	// [NGP] photo mode's phases move on before the pause is decided (NGPPhotoMode.h)
	NGP_PhotoFrame(this);
	bool bPause=IsInPause(pProcess);
	if (m_bIsLoadingLevelFromFile)
		bPause=false;
#if !defined(LINUX)	
	// Pauses or unpauses movie system.
	if (bPause != m_bMovieSystemPaused)
	{
		m_bMovieSystemPaused = bPause;
		if (bPause)
			m_pSystem->GetIMovieSystem()->Pause();
		else
			m_pSystem->GetIMovieSystem()->Resume();
	}
#endif
	// [marco] check current sound and vis areas
	// for music etc.	
	CheckSoundVisAreas();

	//int nStartGC=m_pScriptSystem->GetCGCount();
	pTimer->MeasureTime("SomeStuff");
	// update system
	int nPauseMode=0;
	if (bPause)
		nPauseMode=1;
	// TODO: Add pause mode for a cutscene currently playing (pausemode 2)

	// [NGP] Slow motion: the timer update inside m_pSystem->Update reads it.
	NGP_TimeScaleTick(bPause);

	// [NGP] An AI target that is no live AI object, cleared before the AI
	// update inside m_pSystem->Update runs Navigate on it (section 125).
	NGP_AITargetGuardTick(m_pSystem, NGP_HeapGuardLog);

	if (IsMultiplayer()) {
		pe_params_flags pf; pf.flagsOR = pef_update;
		for(ListOfPlayers::iterator	pl=m_DeadPlayers.begin(); pl!=m_DeadPlayers.end(); pl++)
			if ((*pl)->GetEntity() && (*pl)->GetEntity()->GetPhysics())
				(*pl)->GetEntity()->GetPhysics()->SetParams(&pf);
	}
	
	if (!m_pSystem->Update(IsMultiplayer() ? ESYSUPDATE_MULTIPLAYER:0, nPauseMode)) //Update returns false when quitting
		return (false);

	if (IsMultiplayer()) {
		pe_params_flags pf; pf.flagsAND = ~pef_update;
		for(ListOfPlayers::iterator	pl=m_DeadPlayers.begin(); pl!=m_DeadPlayers.end(); pl++)
			if ((*pl)->GetEntity() && (*pl)->GetEntity()->GetPhysics())
				(*pl)->GetEntity()->GetPhysics()->SetParams(&pf);
	}

	pTimer->MeasureTime("SysUpdate");
	
	// [marco] after system update, retrigger areas if necessary
	if (!bPause)
		RetriggerAreas();

	if (!bPause || (m_pClient && !m_pClient->IsConnected()))
	{	// network start
		FRAME_PROFILER( "GameUpdate:Client",m_pSystem,PROFILE_GAME );

		// update client
		if (m_pClient)
		{
			m_pClient->UpdateClientNetwork();
			pTimer->MeasureTime("Net");

			assert(m_pClient);
			m_pClient->Update();
			
			if(m_pClient->DestructIfMarked())			//  to make sure the client is only released in one place - here
				m_pClient=0;
		}

		pTimer->MeasureTime("ClServ Up");

		////////UPDATE THE NETWORK 
		// [Anton] moved from after the rendering, so that the server has access to the most recent physics data
		// update server
		if (m_pServer)
		{
			FRAME_PROFILER( "GameUpdate:Server",m_pSystem,PROFILE_GAME );

			m_pServer->Update();
		}

		pTimer->MeasureTime("EndServUp");
	}

	m_pNetwork->UpdateNetwork();	// used to update things like the UBI.com services

	DWORD dwCurrentTimeInMS=GetCurrentTime();

	if (!m_pSystem->IsDedicated())
	{
		if(m_pServerSnooper)
			m_pServerSnooper->Update(dwCurrentTimeInMS);

		if(m_pNETServerSnooper)
			m_pNETServerSnooper->Update(dwCurrentTimeInMS);
	}

	if(m_pRConSystem)
	{
		if (m_pClient)
			m_pRConSystem->Update( dwCurrentTimeInMS,m_pClient->GetNetworkClient() );
		else
			m_pRConSystem->Update(dwCurrentTimeInMS);
	}

	// network end

	// [NGP] Photo mode: its key in play; in the pause its exit keys, Lua's
	// camera and the view camera the client update would have set (NGPPhotoMode.h).
	NGP_PhotoBeforeRender(this);

	// [NGP] Flat tyres: their objects take the real wheels' slots (the
	// entities' update put the physics there) and the flat shape for the
	// turned wheel, before the render (NGPFlatTyre.h, section 119).
	NGP_FlatTyresFrame(m_pSystem);

	// system rendering
	if (bRenderFrame)
	{	
		// render begin must be always called anyway to clear buffer, draw buttons etc.
		// even in menu mode
		m_pSystem->RenderBegin();
		NGP_LoadingGameFrame(true);	// [NGP] no own loading frame inside this one
		
		m_pSystem->Render();
		pTimer->MeasureTime("3SysRend");

		NGP_TakeSaveThumbnailIfDue(); // [NGP] scene drawn, HUD and menus not yet
		NGP_PhotoAfterRender(this);	// [NGP] photo mode's hint over the scene (no HUD runs in its pause)
	}
		
	// update the HUD	
	if (m_pCurrentUI && !bPause && m_pClient && m_pClient->m_bDisplayHud)		
	{
		FRAME_PROFILER( "GameUpdate:HUD",m_pSystem,PROFILE_GAME );

		// update hud itself
		if(!m_pCurrentUI->Update())
			m_bUpdateRet = false;

    // update ingame-dialog-manager
		if (m_pIngameDialogMgr)
			m_pIngameDialogMgr->Update();
	
    pTimer->MeasureTime("HUD Up");
	}

	// [NGP] Free mouse: the menu cursor to the system cursor, after the input
	// update above moved it by the mouse deltas (NGPMouseCapture.cpp).
	if (!m_bEditor && !m_bDedicatedServer)
		NGP_MouseCaptureSyncCursor();

	if (m_pUISystem && m_pUISystem->IsEnabled())
	{
		FRAME_PROFILER("GameUpdate:UI", m_pSystem, PROFILE_GAME);

		if (m_bMenuOverlay || m_bUIOverlay)
		{
			m_pUISystem->Update();
			m_pUISystem->Draw();
		}
	}

	if(a_DrawArea->GetIVal())
  {
		m_XAreaMgr.DrawAreas( m_pSystem );
    pTimer->MeasureTime("XAreaDraw");
  }

	 // print time profiling results
#ifndef PS2
	pTimer->MeasureTime((const char*)-1);
#else
	pTimer->MeasureTime("Time");
#endif

	pTimer->MeasureTime("3TimeProf");

	//NETWORK DEBUGGING
	if(m_pClient && m_pClient->cl_netstats->GetIVal()!=0)
	{
		m_pClient->DrawNetStats();
	}
	if(m_pServer && m_pServer->sv_netstats->GetIVal()!=0)
	{
		m_pServer->DrawNetStats(m_pRenderer);
	}

	pTimer->MeasureTime("NetStats");

	// end of frame
	if (bRenderFrame)
  {	
		// same thing as for render begin		
		if (m_pTimeDemoRecorder)
			m_pTimeDemoRecorder->RenderInfo();

		NGP_LoadingOverlay(this); // [NGP] a load not finished yet: its screen over the frame
		NGP_FlushScreenShots(); // [NGP] autotest: frame drawn, not yet presented

		m_pSystem->RenderEnd();
		NGP_LoadingGameFrame(false);	// [NGP]
	}
  pTimer->MeasureTime("3Rend Up");
	
	// get messages from process
	//char *szProcessMessage = m_pSystem->GetIProcess()->GetPMessage();
	// process messages from process
	{
		if (m_fFadingStartTime>0)
		{
			if (((m_pSystem->GetITimer()->GetCurrTime())-m_fFadingStartTime)>1.5f)
			{
				m_fFadingStartTime=-1;
				SendMessage(m_szLoadMsg);
			}
		}

		while(!m_qMessages.empty())
		{
			string smsg=m_qMessages.front();
			m_qMessages.pop();
			ProcessPMessages(smsg.c_str());		
		}

		// the messages can switch the game to menu or viceversa
		bPause=IsInPause(pProcess);
	}
	
	//update script timers
	if(m_pScriptTimerMgr)
		m_pScriptTimerMgr->Update( (unsigned long)(pTimer->GetCurrTime()*1000) );
	
	pTimer->MeasureTime("ScrTimerUp");

	if(g_GC_Frequence->GetFVal()>0)
	{
		// Change Script Garbage collection frequency.
		m_pSystem->SetGCFrequency(g_GC_Frequence->GetFVal());
	}

	//////////////////////////////////////////////////////////////////////////
	// Special update function for developers mode.
	//////////////////////////////////////////////////////////////////////////
	if (IsDevModeEnable())		
		DevModeUpdate();
	//////////////////////////////////////////////////////////////////////////

	//////////////////////////////////////////////////////////////////////////

	pTimer->MeasureTime("EndGameUp");

	//////////////////////////////////////////////////////////////////////////
	// End Profiling Frame
	m_pSystem->GetIProfileSystem()->EndFrame();
	//////////////////////////////////////////////////////////////////////////

	return (m_bUpdateRet);
}

void CXGame::UpdateDuringLoading()
{
/*	// to find areas where the function should be called more often
	{
		static DWORD dwTime=GetTickCount();

		DWORD dwNewTime=GetTickCount();

		DWORD dwRelative = dwNewTime-dwTime;

		if(dwRelative>1000)
			m_pSystem->GetILog()->Log(">>>>>>>>>>>>>>>>>>>>>>>>>>>>>>> UpdateDuringLoading %d",dwRelative);
		else 
			m_pSystem->GetILog()->Log("UpdateDuringLoading %d",dwRelative);

		dwTime=dwNewTime;
	}
*/

	if(m_pServer)
		m_pServer->UpdateXServerNetwork();

	// [NGP] Called on every IConsole::TickProgressBar: the NGPlus loading
	// screen draws its frames here (NGPLoadingScreen.cpp).
	NGP_LoadingTick(this);
}



//////////////////////////////////////////////////////////////////////////
bool CXGame::ParseLevelName(const char *szMsg,char *szLevelName,char *szMissionName)
{	
	const char *szPtr=szMsg;
	char *szDest;

	// get level & mission-name
	szPtr=szMsg+11; //skip "StartLevel "
	//find the level name
	memset(szLevelName,0,32);
	szDest=szLevelName;
	while ((*szPtr) && (*szPtr!=' '))		
		*szDest++=*szPtr++;		

	//find the mission name
	memset(szMissionName,0,32);

	if (*szPtr) //if not eos
	{
		szPtr++; //skip space
		szDest=szMissionName;			
		while (*szPtr)		
			*szDest++=*szPtr++;					
	}

	return (true);
}

//////////////////////////////////////////////////////////////////////
//Process the process messages
//it is needed for example to perform actions that must be done
//the next frame
void CXGame::ProcessPMessages(const char *szMsg)
{
	if (!szMsg) 
		return;

	if ((stricmp(szMsg,"EndDemo") == 0) || (stricmp(szMsg,"EndDemoQuit") == 0))	// used for demos (e3, magazine demos)
	{ 
		ITexPic * pPic = m_pRenderer->EF_LoadTexture("Textures/end_screen.dds", FT_NORESIZE, 0, eTT_Base);
		int img = -1;

		if (pPic)
		{
			img = pPic->GetTextureID();
		}

		GetSystem()->GetIRenderer()->BeginFrame();
		//GetSystem()->GetIRenderer()->Draw2dImage(0,0,(float)(GetSystem()->GetIRenderer()->GetWidth()),(float)(GetSystem()->GetIRenderer()->GetHeight()),img,0,1.0f,1.0f,0);
		// hack! hardcoded to fix the incorrect d3d9 renderer matrix
		GetSystem()->GetIRenderer()->SetState(GS_NODEPTHTEST);
		GetSystem()->GetIRenderer()->Draw2dImage(0,0,(float)(800),(float)(600),img,0,1.0f,1.0f,0);
		GetSystem()->GetIRenderer()->Update();
		float	time = GetSystem()->GetITimer()->GetCurrTime();
		// wait a bit and then quit the game
		while((GetSystem()->GetITimer()->GetCurrTime()-time) < 7)
		{
			GetSystem()->GetITimer()->Update();
		}

		if (stricmp(szMsg,"EndDemoQuit") == 0)
		{
			m_bUpdateRet = false;
		}
		else
		{
			this->SendMessage("Switch");
		}
		return;
	}
	else
	if (stricmp(szMsg,"Quit-Yes") == 0)	// quit message
	{
		m_bUpdateRet = false;
		return;
	}
	else
	if (stricmp(szMsg,"Relaunch") == 0)	// relaunch message
	{
		m_bRelaunch = true;
		m_bUpdateRet = false;
		return;
	}
	else
	if (stricmp(szMsg,"Switch")==0)	// switch process (menu <> game)
	{
		//clear the current message
//		::OutputDebugString("###############switch#############\n");
		//m_pSystem->GetIProcess()->SetPMessage("");				

    if(m_bEditor) return; // we are probably in the editor?

		// [NGP] Esc in photo mode leaves photo mode (NGPPhotoMode.cpp reads the
		// key), it does not open the menu over the stopped world. A switch for
		// another reason (a script's menu) goes on.
		if (NGP_PhotoPhase() != NGP_PHOTO_OFF && m_pSystem->GetIInput()
				&& m_pSystem->GetIInput()->KeyPressed(XKEY_ESCAPE))
			return;

		if (m_bMenuOverlay)				// we're in menu-mode; switch to game
		{
			//check if a game is currently running before switching to
			//the 3d-engine

			CPlayer *pPlayer = 0;
			if (GetMyPlayer())
			{
				GetMyPlayer()->GetContainer()->QueryContainerInterface(CIT_IPLAYER,(void **)&pPlayer);
			}
			// there must be a client for us to be able to go out of the menu
			// if this is a singleplayer game, and the player is alive, we can go back to game
			// otherwise, if this is not multiplayer game and the player is dead, it is locked in the menu
			// also, the client must not be loading, or waiting to connect
			if (m_pClient && m_pClient->IsConnected() && m_pUISystem->GetScriptObjectUI()->CanSwitch(0))
			{
				if (IsMultiplayer() || (!pPlayer || pPlayer->m_stats.health > 0))
				{
					MenuOff();
				}
			}
		}	
		else if (m_pUISystem->GetScriptObjectUI()->CanSwitch(1))
		{
//			::OutputDebugString("->menu\n");
      // quit if menu disabled (usefull during development)
			ICVar * pCvarNoMenu = m_pSystem->GetIConsole()->CreateVariable("g_NoMenu","0",0);

      if(pCvarNoMenu && pCvarNoMenu->GetIVal())
			{
				m_pSystem->Quit();

				return;
			}

			MenuOn();
		}			
	}
	else if (stricmp(szMsg, "EndCutScene")==0)
	{
		if (m_bMenuOverlay)				// we're in menu-mode; switch to game
		{
			if (m_pClient)
			{
				MenuOff();
			}
			else if(!IsMultiplayer())
			{
				// there's no game, so lets quit...
				// exit from game-must be prompted with "Are you Sure?"
				m_pSystem->Quit();
			}
		}	
	}
	else if (stricmp(szMsg,"LoadLastCheckPoint")==0)
	{		
		// the loading funciotn calls game->update 20 times(??)
		// and the script menu system allows to click the reload
		// button again during game->update, so be sure that the game isn't
		// loading already
		if (!m_bIsLoadingLevelFromFile) 
		{	
			LoadLatest();
		}
	}
	else if (strnicmp(szMsg,"StartLevelFade",14)==0)		 // start a level with fade out
	{
		if (!m_bEditor)
		{
			ICVar *g_LevelStated = GetISystem()->GetIConsole()->GetCVar("g_LevelStated");

			if (g_LevelStated && g_LevelStated->GetIVal() && m_pClient && m_pClient->IsConnected())
			{
				HSCRIPTFUNCTION pfnDisplayLevelStats = m_pScriptSystem->GetFunctionPtr("Game", "DisplayTimeZone");

				if (pfnDisplayLevelStats)
				{
					m_pScriptSystem->BeginCall(pfnDisplayLevelStats);
					m_pScriptSystem->PushFuncParam(GetScriptObject());
					m_pScriptSystem->EndCall();

					m_pScriptSystem->ReleaseFunc(pfnDisplayLevelStats);
				}
			}
			else
			{
				m_p3DEngine->ResetScreenFx();
				m_p3DEngine->SetScreenFx("ScreenFade",1);
				float fFadeTime=1.5f;
				m_p3DEngine->SetScreenFxParam("ScreenFade","ScreenFadeTime", &fFadeTime);
				m_fFadingStartTime=m_pSystem->GetITimer()->GetCurrTime();
				AllowQuicksave(false);
				sprintf(m_szLoadMsg,"StartLevel%s",szMsg+14); // skip levelfade
				// disable input handling during fading to load
				m_pSystem->GetIInput()->EnableEventPosting(0);
			}
		}
		else
			m_pSystem->GetILog()->Log("Skipping Load Level in editor (%s)",szMsg);		
	}
	else if (strnicmp(szMsg,"StartLevel",10)==0)		 // start a level
	{
		if (!m_bEditor)
		{
			ICVar *g_LevelStated = GetISystem()->GetIConsole()->GetCVar("g_LevelStated");

			if (g_LevelStated && g_LevelStated->GetIVal() && m_pClient && m_pClient->IsConnected())
			{
				HSCRIPTFUNCTION pfnDisplayLevelStats = m_pScriptSystem->GetFunctionPtr("Game", "DisplayTimeZone");

				if (pfnDisplayLevelStats)
				{
					m_pScriptSystem->BeginCall(pfnDisplayLevelStats);
					m_pScriptSystem->PushFuncParam(GetScriptObject());
					m_pScriptSystem->EndCall();

					m_pScriptSystem->ReleaseFunc(pfnDisplayLevelStats);
				}
			}
			else
			{
				char szLevelName[32];
				char szMissionName[32];

				m_p3DEngine->ResetScreenFx();
				// always disable cryvision at start
				m_p3DEngine->SetScreenFx("NightVision",0);

				// reset fading in case someone will load a level
				// while the current one is fading out
				m_fFadingStartTime=-1; 
				m_p3DEngine->SetScreenFx("ScreenFade",0);

				ParseLevelName(szMsg,szLevelName,szMissionName);

				bool listen = false;
				if (strcmp(szMissionName, "listen")==0)
				{
					szMissionName[0] = 0;

					//strcpy( szMissionName,"" );
					listen = true;
				};

				// disable input handling during load
				m_pSystem->GetIInput()->EnableEventPosting(0);
				m_pSystem->GetIInput()->GetIKeyboard()->ClearKeyState();
				LoadLevelCS(false, szLevelName, szMissionName, listen);
				// finished loading, reenable input handling			
				m_pSystem->GetIInput()->EnableEventPosting(1);
				m_pSystem->GetIInput()->GetIKeyboard()->ClearKeyState();
			}
		}
		else		
			m_pSystem->GetILog()->Log("Skipping Load Level in editor (%s)",szMsg);		
	}			
	else
	if (strnicmp(szMsg,"SaveGame", 8)==0)		// save current game
	{
		if(!m_bEditor)
		{
			//clear the current message
//			m_pSystem->GetIProcess()->SetPMessage("");				
			const char *sname="quicksave";
			if(strlen(szMsg)>8) { 
				sname=szMsg+9;
			}
			Save(sname, NULL, NULL);			
		}
	}
	else
	if (strnicmp(szMsg,"LoadGame", 8)==0)		// load game
	{
		if(!m_bEditor)
		{
      m_p3DEngine->ResetScreenFx();
			//clear the current message
//			m_pSystem->GetIProcess()->SetPMessage("");				
			const char *sname="quicksave";
			if(strlen(szMsg)>8)
			{
				sname=szMsg+9;
			}

			// disable input handling during load
			m_pSystem->GetIInput()->EnableEventPosting(0);
			//m_pSystem->GetIInput()->GetIKeyboard()->ClearKeyState();
			// get out of all the areas localplayer is in - on load it will be retrigererd
			IEntity *pIMyPlayer = GetMyPlayer();
			if( pIMyPlayer )
			{
				IEntityContainer *pIContainer = pIMyPlayer->GetContainer();
				if (pIContainer)
				{
					CPlayer *pPlayer = NULL;
					if (pIContainer->QueryContainerInterface(CIT_IPLAYER, (void**)&pPlayer))
						m_XAreaMgr.ExitAllAreas( pPlayer->m_AreaUser );
				}
			}

			if (Load(sname))
			{
				//if loaded successfull, switch to 3d engine 			
				if(m_pClient)
				{
					m_pSystem->SetIProcess(m_p3DEngine);
					m_pSystem->GetIProcess()->SetFlags(PROC_3DENGINE);								
				}
			}

			// finished loading, reenable input
			m_pSystem->GetIInput()->EnableEventPosting(1);
			//m_pSystem->GetIInput()->GetIKeyboard()->ClearKeyState();
		}
	}
// 	else
//	if (stricmp(szMsg,"ConnectTo")==0)
//	{
//	}
}

//////////////////////////////////////////////////////////////////////////
/*! Load a level on the local machine (connecting with a local client)
	@param dedicated if true the local client will not be created
	@param keepclient if true the current client server connection will be kept
	@param szMapName name of the level that has to be loaded
	@param szMissionName name of the mission that has to be loaded
	@param listen allow external clients to connect
*/
// [NGP] Defined in ScriptObjectGame.cpp — see GameLoading.cpp note.
extern void NGP_ClearBulletSnapshotsCPP();

//////////////////////////////////////////////////////////////////////////
void CXGame::LoadLevelCS(bool keepclient, const char *szMapName, const char *szMissionName, bool listen)
{
	// need to reset timers as well
	m_pScriptTimerMgr->Reset();

	// [NGP] Flush bullet-snapshot map on level transition — entity id space
	// resets and stale entries would alias new bullet ids.
	NGP_ClearBulletSnapshotsCPP();
	NGP_ResetSaveThumbnail(); // [NGP] no thumbnail of the previous level's save
	NGP_PhotoReset(this, "level load"); // [NGP] no photo mode into the next level
	NGP_ViewCamReset(this, "level load"); // [NGP] no kill camera into the next level
	NGP_ThirdPersonReset(); // [NGP] third person: the camera distance anew
	NGP_CoverReset();	// [NGP] cover: out of it
	NGP_HoldResetAll(this, "level load"); // [NGP] no held AI across a load
	NGP_FpBodyReset(); // [NGP] the first-person body looks the new character up
	NGP_CharViewDistReset(); // [NGP] the entity ids start over: the character view distance meets the characters anew
	NGP_SoundOcclusionReset(); // [NGP] section 123: the loops followed go with the level
	NGP_RoomReverbReset(); // [NGP] section 126: the voices and the tail go with the level
	NGP_FlatTyresClear(); // [NGP] the entity ids start over: no flat tyre of the old level (section 119)

	if (m_pUISystem)
	{
		m_pUISystem->GetScriptObjectUI()->OnSwitch(0);
		m_pUISystem->StopAllVideo();
		m_p3DEngine->Enable(1);

		m_pSystem->GetILog()->Log("UISystem: Enabled 3D Engine!");
	}
#if !defined(LINUX)	
	if (m_pSystem->GetIMovieSystem())
		m_pSystem->GetIMovieSystem()->StopAllCutScenes();
	//m_lstPlayedCutScenes.clear();
#endif		
	bool bDedicated=GetSystem()->IsDedicated();

	string strGameType = g_GameType->GetString();

	AutoSuspendTimeQuota AutoSuspender(GetSystem()->GetStreamEngine());

	assert( szMissionName != 0 );
	
	string sLevelFolder = szMapName;
	if (sLevelFolder.find('\\') == string::npos && sLevelFolder.find('/') == string::npos)
	{
		// This is just a map name, not a folder.
		sLevelFolder = GetLevelsFolder() + "/" + sLevelFolder;
	}

	IConsole *pConsole=GetSystem()->GetIConsole();
	IInput *pInput=GetSystem()->GetIInput();					// might be 0 (e.g. dedicated server)

	if(pInput)
		pInput->SetMouseExclusive(false);
	
	//if(!*szMissionName) szMissionName = "Multiplayer";

	if (!IsMultiplayer())
	{
		m_pSystem->GetIConsole()->Clear();
		m_pSystem->GetIConsole()->SetScrollMax(600);
		NGP_LoadingShowConsole(this, true);	// [NGP] stays hidden under the NGPlus loading screen

		string sLoadingScreenTexture = string("levels/") + string(szMapName) + string("/loadscreen_") + string(szMapName) + ".dds";

		m_pSystem->GetILog()->UpdateLoadingScreen("");	// just to draw the console
	}

	if (m_pClient && !keepclient)
	{
		ShutdownClient();
	}

	// [NGP] The NGPlus loading screen takes the load, or the console as before
	// (NGPLoadingScreen.cpp, CRYGAME_DLL_SPEC 57). After ShutdownClient: its
	// disconnect resets the bar (XClient), which would end the screen at once.
	if (!IsMultiplayer())
	{
		string sLoadingScreenTexture = string("levels/") + string(szMapName) + string("/loadscreen_") + string(szMapName) + ".dds";
		NGP_LoadingImage(this, szMapName, sLoadingScreenTexture.c_str());
		NGP_LoadingProgress(this, 0x7fffffff);
	}

	// start server
	if((!m_pServer || !keepclient) && !StartupServer(listen))
	{
		m_pLog->LogToConsole("Unable to load the level %s,%s [startup server failed]", sLevelFolder.c_str(),szMissionName);
		if(pInput)
			pInput->SetMouseExclusive(true);
		LoadingError("@LoadLevelError");
		return;
	}

	bool bNeedClient = !bDedicated && ((keepclient && !m_pClient) || !keepclient);

	//create local client(must be before the level is loaded)
	if(bNeedClient)
	{
		if(!StartupLocalClient())
		{
			m_pLog->LogToConsole("Unable to load the level %s,mission %s [startup client failed]", sLevelFolder.c_str(),szMissionName);
			if(pInput)
				pInput->SetMouseExclusive(true);
			LoadingError("@LoadLevelError");
			return;
		}
	}

	const char *szMission = szMissionName;
	if (!*szMissionName)
		szMission=strGameType.c_str();

	// KIRILL lets reset - they will be spawned anyway
	m_pSystem->GetAISystem()->Reset();
	
	// refresh the current server info for incoming queries during loading
	m_pServer->GetServerInfo();

	// load the level
	if(!m_pServer->m_pISystem->LoadLevel( sLevelFolder.c_str(),szMission,false))
	{
		m_pLog->LogToConsole("Unable to load the level %s,mission %s \n", sLevelFolder.c_str(),szMissionName);
		if (pInput)
			pInput->SetMouseExclusive(true);
		LoadingError("@LoadLevelError");
		return;
	}

// start and connect a local client
	if(bNeedClient)
	{
		if(m_pClient)
		{
			if (IsMultiplayer() && m_pServer->m_pIServer->GetServerType()!=eMPST_LAN)
     		m_pClient->XConnect("127.0.0.1",false,true);
			else
				m_pClient->XConnect("127.0.0.1");
		}
	}
	
	if(m_pClient)
    m_pClient->OnMapChanged();
	if(m_pServer)
    m_pServer->OnMapChanged(); 
	if(pInput)
		pInput->SetMouseExclusive(true);
	AllowQuicksave(true);
};

//////////////////////////////////////////////////////////////////////////
bool CXGame::GetLevelMissions( const char *szLevelDir,std::vector<string> &missions )
{
	string sLevelPath = szLevelDir;
	
	if (!szLevelDir || sLevelPath.empty())	
		return false;

	string sEPath = sLevelPath+string("/levelinfo.xml");
	string sPaks = sLevelPath + "/*.pak";
	//GetSystem()->GetIPak()->OpenPacks(sPaks.c_str());	
	OpenPacks(sPaks.c_str());

	XmlNodeRef root = GetSystem()->LoadXmlFile( sEPath.c_str() );
	bool bResult = false;
	if (root)
	{
		XmlNodeRef missionsNode = root->findChild( "Missions" );
		if (missionsNode)
		{
			// we found a mission node - the level is valid
			bResult = true;
			for (int i = 0; i < missionsNode->getChildCount(); i++)
			{
				XmlNodeRef missionNode = missionsNode->getChild(i);
				if (missionNode->isTag( "Mission" ))
				{
					const char *sMissionName = missionNode->getAttr( "Name" );
					if (sMissionName)
						missions.push_back( sMissionName );
				}
			}
		}
	}
	//GetSystem()->GetIPak()->
	ClosePacks(sPaks.c_str());
	return bResult;
}

//////////////////////////////////////////////////////////////////////////
bool CXGame::IsMultiplayer()
{
	// cannot be in multiplayer when in editor
	if (m_bEditor)
		return false;

	bool bServer=IsServer();
	bool bClient=IsClient();

	if(!bServer && !bClient)
		return false;

	return !bServer || !bClient || m_pServer->m_bListen;
};

//////////////////////////////////////////////////////////////////////////
// [NGP] The Sandbox editor's switch into or out of game mode (section 101).
// Only the editor calls ResetState: CGameEngine::SetGameMode on Ctrl+G and on
// the way back, SetSimulationMode on Ctrl+P (Editor/GameEngine.cpp). Before
// it the editor cleared the 3D engine's particles and decals (the characters'
// too) and, on the way back, removed the entities spawned in game mode; the
// level's own entities stay and get OnReset below. What NGPlus keeps outside
// those entities goes here, the way a level load drops it (LoadLevelCS), and
// then NGP_OnEditorReset (EditorMode.lua) resets the Lua modules and the
// fields kills left on the level's AIs, before their OnReset reads them.
static void NGP_EditorReset(CXGame *pGame)
{
	ISystem *pSystem = pGame->GetSystem();
	NGP_ClearBulletSnapshotsCPP();
	NGP_PhotoReset(pGame, "editor reset");
	NGP_ViewCamReset(pGame, "editor reset");
	NGP_HoldResetAll(pGame, "editor reset");
	NGP_CharDecalForgetAll();
	NGP_VehicleBloodClear();
	NGP_FlatTyresClear();
	NGP_ScorchClear(pSystem);

	IScriptSystem *pSS = pSystem->GetIScriptSystem();
	HSCRIPTFUNCTION hFunc = pSS ? pSS->GetFunctionPtr("NGP_OnEditorReset") : NULL;
	if (!hFunc)
		return;
	pSS->BeginCall(hFunc);
	pSS->EndCall();
	pSS->ReleaseFunc(hFunc);
}

void CXGame::ResetState(void)
{
//	m_PlayersWithLighs.clear();
	if (m_bEditor)
		NGP_EditorReset(this);	// [NGP] before the entities' OnReset
	m_pSystem->GetIEntitySystem()->ResetEntities();
	if (GetMyPlayer())
	{
		m_XAreaMgr.ReTriggerArea(GetMyPlayer(), GetMyPlayer()->GetPos(),false);
		GetMyPlayer()->SetNeedUpdate(true);
	}

	m_pSystem->GetIInput()->Update(1);	// flush the keyboard buffers
	m_pSystem->GetIInput()->Update(1);	// flush the keyboard buffers
	m_pSystem->GetIInput()->GetIKeyboard()->ClearKeyState();
}

//////////////////////////////////////////////////////////////////////////
bool CXGame::ConstrainToSandbox(IEntity *pEntity)
{
	bool bPosChanged = false;
	if (IsMultiplayer())
	{
		Vec3 vPos, vBounds[2]={Vec3(0,0,0),Vec3(0,0,0)};
		IPhysicalEntity *pPhysEnt = pEntity->GetPhysics();
		if (pPhysEnt)
		{
			pe_status_pos sp;
			pPhysEnt->GetStatus(&sp);
			vPos = sp.pos;
		}
		else
			vPos=pEntity->GetPos();
		
		vBounds[1].x = vBounds[1].y = (float)m_p3DEngine->GetTerrainSize();
		vBounds[0].z = -100; vBounds[1].z = 500;
		for(int i=0;i<3;i++) 
			if (!inrange(vPos[i], vBounds[0][i],vBounds[1][i]))
			{
				vPos[i] = vBounds[isneg((vBounds[0][i]+vBounds[1][i])*0.5f-vPos[i])][i];
				bPosChanged = true;
			}

		if (bPosChanged)
		{
			if (pPhysEnt)
			{
				pe_params_pos pp;
				pp.pos = vPos;
				pPhysEnt->SetParams(&pp);
			}
			else
				pEntity->SetPos(vPos);
		}
	}
	return bPosChanged;
}

//////////////////////////////////////////////////////////////////////////
void CXGame::GotoMenu(bool bTriggerOnSwitch)
{
	if(m_bEditor)
		return;

	if(!m_pUISystem)			// e.g. dedicated server
		return;

	if (!IsInMenu())
	{
		DeleteMessage("Switch");
		SendMessage("Switch");
	}
	else if (bTriggerOnSwitch)
	{
		m_pUISystem->GetScriptObjectUI()->OnSwitch(1);
	}
}

//////////////////////////////////////////////////////////////////////////
void CXGame::GotoGame(bool bTriggerOnSwitch)
{
	if (m_bEditor)
	{
		return;
	}

	if (IsInMenu())
	{
		DeleteMessage("Switch");
		SendMessage("Switch");
	}
	else if (bTriggerOnSwitch)
	{
		m_pUISystem->GetScriptObjectUI()->OnSwitch(0);
	}
}

//////////////////////////////////////////////////////////////////////////
void CXGame::MenuOn()
{
	// stop sounds and timers affected by game pause
	m_pSystem->GetISoundSystem()->Pause(true,true); 
	m_pScriptTimerMgr->Pause(true);

	if (m_pSystem->GetIMusicSystem())
	{
		m_pSystem->GetIMusicSystem()->Pause(true);
		//m_pSystem->GetIMusicSystem()->Silence();
	}

	if (m_pUISystem && m_pUISystem->IsEnabled())
	{
		m_pSystem->GetIInput()->AddEventListener(m_pUISystem);
		m_pSystem->GetIInput()->ClearKeyState();
		m_pUISystem->GetScriptObjectUI()->OnSwitch(1);
	}

	m_bMenuOverlay = 1;

	if (!m_bEditor)
	{
		if (m_pUISystem->GetScriptObjectUI()->CanRenderGame())
		{
			m_pSystem->GetILog()->Log("UISystem: Enabled 3D Engine!");
			m_p3DEngine->Enable(1);
		}
		else
		{
			m_pSystem->GetILog()->Log("UISystem: Disabled 3D Engine!");
			m_p3DEngine->Enable(0);
		}
	}
	
	_SmartScriptObject pClientStuff(m_pScriptSystem, true);

	if(m_pScriptSystem->GetGlobalValue("ClientStuff",pClientStuff))
	{
		m_pScriptSystem->BeginCall("ClientStuff","OnPauseGame");
		m_pScriptSystem->PushFuncParam(pClientStuff);
		m_pScriptSystem->EndCall();
	}
}

//////////////////////////////////////////////////////////////////////////
void CXGame::MenuOff()
{
	// resume sounds and timers affected by game pause
	m_pSystem->GetISoundSystem()->Pause(false);
	m_pSystem->GetIMusicSystem()->Pause(false);
	m_pScriptTimerMgr->Pause(false);


	if (m_pUISystem && m_pUISystem->IsEnabled())
	{
		m_pSystem->GetIInput()->RemoveEventListener(m_pUISystem);
		m_pSystem->GetIInput()->ClearKeyState();
		m_pUISystem->GetScriptObjectUI()->OnSwitch(0);

		if (GetMyPlayer())
			m_XAreaMgr.ReTriggerArea(GetMyPlayer(), GetMyPlayer()->GetPos(),false);
		//					m_XAreaMgr.ReTriggerArea(GetMyPlayer(), m_pSystem->GetISoundSystem()->GetListenerPos(),false);
	}

	m_bMenuOverlay = 0;

	m_pSystem->SetIProcess(m_p3DEngine);
	m_pSystem->GetIProcess()->SetFlags(PROC_3DENGINE);

	if (!m_bEditor)
	{
		m_pSystem->GetILog()->Log("UISystem: Enabled 3D Engine!");
		m_p3DEngine->Enable(1);
	}

	_SmartScriptObject pClientStuff(m_pScriptSystem, true);

	if(m_pScriptSystem->GetGlobalValue("ClientStuff",pClientStuff))
	{
		m_pScriptSystem->BeginCall("ClientStuff","OnResumeGame");
		m_pScriptSystem->PushFuncParam(pClientStuff);
		m_pScriptSystem->EndCall();
	}
}

//////////////////////////////////////////////////////////////////////////
void CXGame::DeleteMessage(const char *szMessage)
{
	StringQueue NewQueue;

	while(!m_qMessages.empty())
	{
		string qMessage = m_qMessages.front();

		m_qMessages.pop();

		if (qMessage != szMessage)
		{
			NewQueue.push(qMessage);
		}
	}

	m_qMessages = NewQueue;
}

//////////////////////////////////////////////////////////////////////////
IScriptObject *CXGame::GetScriptObject()
{
	if (!m_pScriptObjectGame)
	{
		return 0;
	}
	
	return m_pScriptObjectGame->GetScriptObject();
}


void CXGame::PlaySubtitle(ISound * pSound)
{
#if !defined(LINUX)	
	if (m_pMovieUser)
		m_pMovieUser->PlaySubtitles(pSound);
#endif
}

vector2f CXGame::GetSubtitleSize(const string &szMessage, float sizex, float sizey, const string &szFontName, const string &szFontEffect)
{
	IFFont *pFont = m_pSystem->GetICryFont()->GetFont(szFontName.c_str());

	pFont->Reset();
	pFont->SetEffect(szFontEffect.c_str());
	pFont->SetSize(vector2f(sizex, sizey));

	wstring szwString;

	m_StringTableMgr.Localize(szMessage, szwString);

	return pFont->GetTextSizeW(szwString.c_str());
}

void CXGame::WriteSubtitle(const string &szMessage, float x, float y, float sizex, float sizey, const color4f &cColor, const string &szFontName, const string &szFontEffect)
{
	IFFont *pFont = m_pSystem->GetICryFont()->GetFont(szFontName.c_str());

	pFont->Reset();
	pFont->SetEffect(szFontEffect.c_str());
	pFont->SetSize(vector2f(sizex, sizey));
	pFont->SetColor(cColor);

	wstring szwString;

	m_StringTableMgr.Localize(szMessage, szwString);

	pFont->DrawStringW(x, y, szwString.c_str());
}

//////////////////////////////////////////////////////////////////////////
IGameMods* CXGame::GetModsInterface()
{
	return m_pGameMods;	
};

//////////////////////////////////////////////////////////////////////////
void CXGame::LoadingError(const char *szError)
{
	m_pRenderer->ClearColorBuffer(Vec3(0,0,0));
	NGP_LoadingProgress(this, 0);	// [NGP] ends the NGPlus loading screen too
	m_pSystem->GetIConsole()->ShowConsole(false);
	m_pSystem->GetIConsole()->SetScrollMax(600/2);

	m_pScriptSystem->BeginCall("Game", "OnLoadingError");
	m_pScriptSystem->PushFuncParam(GetScriptObject());
	m_pScriptSystem->PushFuncParam(szError);
	m_pScriptSystem->EndCall();
}
//------------------------------------------------------------------------------------------------- 
bool CXGame::GetCDPath(string &szCDPath)
{
	bool bRet( false );
#ifdef WIN32
	DWORD nBufferSize( GetLogicalDriveStrings( 0, 0 ) );
	if( 0 < nBufferSize )
	{
		// get list of all available logical drives
		tvector rawDriveLetters( nBufferSize + 1 );
		GetLogicalDriveStrings( nBufferSize, &rawDriveLetters[ 0 ] );

		// quickly scan all drives
		tvector::size_type i( 0 );
		while( true )
		{
			// check if current drive is cd/dvd drive
			if( DRIVE_CDROM == GetDriveType( &rawDriveLetters[ i ] ) )
			{
				// get volume name
				tvector cdVolumeName( MAX_VOLUME_ID_SIZE + 1 );
				if( FALSE != GetVolumeInformation( &rawDriveLetters[ i ],
					&cdVolumeName[ 0 ], (DWORD) cdVolumeName.size(), 0, 0, 0, 0, 0 ) )
				{
					// check volume name to verify it's Far Cry's game cd/dvd
					tstring cdVolumeLabel( &cdVolumeName[ 0 ] );
					tstring farCryDisk1Label( _T( "FARCRY_1" ) );
					if( cdVolumeLabel == farCryDisk1Label  )
					{
						// found Far Cry's game cd/dvd, copy information and bail out
						szCDPath = &rawDriveLetters[ i ];
						bRet = true;
						break;
					}
				}
			}

			// proceed to next drive
			while( 0 != rawDriveLetters[ i ] )
			{
				++i;
			}
			++i; // skip null termination of current drive

			// check if we're out of drive letters
			if( 0 == rawDriveLetters[ i ] )
			{
				// double null termination found, bail out
				break;
			}
		}
	}
#endif
	return( bRet );
}

ITagPointManager* CXGame::GetTagPointManager()
{
	return m_pTagPointManager;
}

//////////////////////////////////////////////////////////////////////
// [NGP] Writes the screenshots Game:NGPScreenShot queued this frame. Called
// right before RenderEnd(): scene, HUD and UI are drawn, the frame is not
// presented yet, so the back buffer holds exactly what the player sees.
// [NGP] Whether the renderer's device is lost: a fullscreen game whose window
// lost the focus has no frame to read back until the device is reset
// (CRYGAME_DLL_SPEC.md section 34). Asked between the 3D scene and the HUD,
// so not through EF_Query(EFQ_DeviceLost): that runs the renderer's
// CheckDeviceLost, which resets a device that asks for it right there. The
// device watch reads the state without acting on it; EF_Query only when the
// watch is not armed (another renderer).
static bool NGP_RendererDeviceLost(IRenderer *pRenderer)
{
	int nReady = NGP_DeviceWatchReady();
	if (nReady >= 0)
		return nReady == 0;
	int *pLost = pRenderer ? (int *)pRenderer->EF_Query(EFQ_DeviceLost) : NULL;
	return pLost && (*pLost & 0xFF);
}

void CXGame::NGP_FlushScreenShots()
{
	if (m_vNGPShotQueue.empty())
		return;
	void *pDevice = m_pSystem->GetIRenderer() ? m_pSystem->GetIRenderer()->EF_Query(EFQ_D3DDevice) : NULL;
	bool bLost = NGP_RendererDeviceLost(m_pSystem->GetIRenderer());
	for (size_t i = 0; i < m_vNGPShotQueue.size(); i++)
	{
		const char *pszError = NULL;
		const char *pszFile = m_vNGPShotQueue[i].c_str();
		// [NGP] a .png name writes PNG (photo mode), any other TGA
		size_t nLen = strlen(pszFile);
		bool bPng = nLen > 4 && stricmp(pszFile + nLen - 4, ".png") == 0;
		if (bLost)
			m_pSystem->GetILog()->Log("\001[NGP] Screenshot %s skipped: the D3D device is lost", pszFile);
		else if (!(bPng ? NGP_WriteBackBufferPNG(pDevice, pszFile, &pszError) : NGP_WriteBackBufferTGA(pDevice, pszFile, &pszError)))
			m_pSystem->GetILog()->LogError("[NGP] Screenshot %s failed: %s", pszFile, pszError ? pszError : "?");
	}
	m_vNGPShotQueue.clear();
}

//////////////////////////////////////////////////////////////////////
// [NGP] Savegame thumbnails. See Mods/FarCryNGPlus/specs/SAVE_THUMBNAILS_SPEC.md.
static const float NGP_THUMB_DELAY = 1.0f;				// after the save
static const float NGP_THUMB_LEVEL_SETTLE = 5.0f;	// after the first played frame (fade-in)
static const float NGP_THUMB_PLAY_SETTLE = 1.0f;	// after a menu / overlay closed (the first
																									// frames blend with the one before)
static const int NGP_THUMB_W = 512;								// power of two: the load menu
static const int NGP_THUMB_H = 256;								// shows it stretched to the screen's shape

// Called by Save() after the .sav is written (path with backslashes).
void CXGame::NGP_RequestSaveThumbnail(const string &sSaveFile)
{
	string sThumb = sSaveFile;
	size_t nDot = sThumb.rfind('.');
	if (nDot != string::npos)
		sThumb.erase(nDot);
	sThumb += ".tga";
	// An older picture of this checkpoint must never stand for the new save,
	// also when this one is not taken (level left before it was due).
	::DeleteFile(sThumb.c_str());
	m_sNGPThumbFile = sThumb;
	m_sNGPThumbSave = sSaveFile;
	m_fNGPThumbDue = m_pSystem->GetITimer()->GetAsyncCurTime() + NGP_THUMB_DELAY;
}

// Level load / savegame load: a pending thumbnail would show the next level.
void CXGame::NGP_ResetSaveThumbnail()
{
	m_sNGPThumbFile = "";
	m_fNGPLevelStartTime = -1.0f;
	m_fNGPPlaySince = -1.0f;
}

// Every rendered frame, right after the 3D scene and before the HUD and the
// menus: the back buffer holds what the player sees, without the interface.
void CXGame::NGP_TakeSaveThumbnailIfDue()
{
	// a lost device counts as not playing: no frame to read, and the frames
	// right after its reset settle like those after a menu
	bool bPlaying = m_pClient && !m_bIsLoadingLevelFromFile && !m_bMenuOverlay && !m_bUIOverlay && !m_bEditor
		&& !NGP_RendererDeviceLost(m_pSystem->GetIRenderer())
		&& NGP_PhotoPhase() == NGP_PHOTO_OFF;	// [NGP] photo mode's camera is not the player's view
	if (!bPlaying)
	{
		m_fNGPPlaySince = -1.0f;
		return;
	}
	float fNow = m_pSystem->GetITimer()->GetAsyncCurTime();
	if (m_fNGPLevelStartTime < 0.0f)
		m_fNGPLevelStartTime = fNow;
	if (m_fNGPPlaySince < 0.0f)
		m_fNGPPlaySince = fNow;
	if (m_sNGPThumbFile.empty())
		return;
	if (fNow < m_fNGPThumbDue || fNow < m_fNGPLevelStartTime + NGP_THUMB_LEVEL_SETTLE || fNow < m_fNGPPlaySince + NGP_THUMB_PLAY_SETTLE)
		return;
	// The save was deleted while its picture waited (the load page's Delete
	// in the pause menu right after a checkpoint): no picture. Written, it
	// would lie next to no save until the next save of that name.
	if (::GetFileAttributes(m_sNGPThumbSave.c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		m_pSystem->GetILog()->Log("[NGP] Save thumbnail %s dropped: its save is gone", m_sNGPThumbFile.c_str());
		m_sNGPThumbFile = "";
		return;
	}

	void *pDevice = m_pSystem->GetIRenderer() ? m_pSystem->GetIRenderer()->EF_Query(EFQ_D3DDevice) : NULL;
	const char *pszError = NULL;
	int nLuma = 0;
	if (NGP_WriteBackBufferThumbTGA(pDevice, m_sNGPThumbFile.c_str(), NGP_THUMB_W, NGP_THUMB_H, &nLuma, &pszError))
		m_pSystem->GetILog()->Log("[NGP] Save thumbnail %s (mean brightness %d)", m_sNGPThumbFile.c_str(), nLuma);
	else
		m_pSystem->GetILog()->LogError("[NGP] Save thumbnail %s failed: %s", m_sNGPThumbFile.c_str(), pszError ? pszError : "?");
	m_sNGPThumbFile = "";
}
