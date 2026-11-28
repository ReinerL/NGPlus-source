
//////////////////////////////////////////////////////////////////////
//
//	Crytek Source code 
//	Copyright (c) Crytek 2001-2004 
// 
//	File: ScriptObjectGame.cpp
//  Description:	
//		Implementation of many misc single and multi player game 
//		script functions. Heavily modified by all programmers during 
//		FC development.
//
//	History: 
//	- February 2005: Modified by Marco Corbetta for SDK release
//	- October 2006: Modified by Marco Corbetta for SDK 1.4 release
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#if defined LINUX
#include <sys/io.h>
#else
#include <io.h>
#endif
#include "Game.h"
#include "XServer.h"
#include "ScriptObjectGame.h"
#include "UIHud.h"
#include "ScriptObjectRenderer.h"
#include "PlayerSystem.h"
#include "Xplayer.h"
#include "Spectator.h"
#include "IngameDialog.h"
#include "XSystemBase.h"
#include "Flock.h"

#include <IEntitySystem.h>
#include "ScriptObjectVector.h"
#include "ScriptTimerMgr.h"
#include <ISound.h>

#include "WeaponClass.h"
#include "WeaponSystemEx.h"
#include "ScriptObjectWeaponClass.h"  // [NGP] NGPWriteFireParamsTable (weapon tiers)
#include "ScriptObjectAI.h"  // [NGP] NGP_IsAllyOfPlayer (GetEntitiesInRange's `ally` field)
#include "XVehicle.h"  // [NGP] CVehicle::WeaponState for mounted-weapon fire dispatch
#include <map>  // [NGP] g_BulletSnapshots for ballistics V2

// for the definition of AIObjectPlayer
#include <IAISystem.h>
#include <IAgent.h>
#include <ICryPak.h>

#include "GameMods.h"

#if !defined(LINUX)
#	include <direct.h>
#	pragma comment (lib, "version.lib")
#else
	#include <sys/stat.h>
#endif

#include <float.h>  // [NGP] _finite() for NaN / Inf guards in ballistics V2 bindings

// [NGP] Profile name guard (save / config / profile-delete paths).
#include "NGPProfileName.h"
#include "NGPScreenCapture.h"	// [NGP] save thumbnails (TGA reader)
#include "NGPIconStudio.h"	// [NGP] pickup icon studio
#include "NGPHeapCheck.h"	// [NGP] CrySystem free-list watchdog
#include "NGPHeapGuard.h"	// [NGP] CrySystem allocator lock, stream proxies off the worker
#include "NGPCrashReport.h"	// [NGP] crash on a small stack (autotest)
#include "NGPRendererTexture.h"	// [NGP] a thumbnail texture without a Direct3D texture
#include <IStreamEngine.h>	// [NGP] heap guard test: a stream proxy released on another thread
#include "NGPAITargetGuard.h"	// [NGP] AI target guard (section 125)
#include "NGPEnginePatch.h"	// [NGP] runtime fixes of retail engine bugs
#include "NGPKeyboardLayout.h"	// [NGP] keyboard layout switching (autotest info)
#include "NGPKeyNames.h"	// [NGP] the layout's code page (autotest info)
#include "NGPSoundSpeed.h"	// [NGP] sound speed in slow motion
#include "NGPSoundOcclusion.h"	// [NGP] section 123: muffled sound through walls
#include "NGPRoomReverb.h"	// [NGP] section 126: room reverb
#include <tlhelp32.h>	// [NGP] Game:NGPFindModule (install guard)
#include "NGPDismember.h"	// [NGP] dismemberment: character submeshes
#include "NGPScorch.h"	// [NGP] burnt ground under vehicle wrecks
#include "NGPDefaultKeyStrip.h"	// [NGP] default-key brackets out of control hints
#include "NGPBloodPool.h"	// [NGP] blood pools drawn by NGPlus
#include "NGPVehicleBlood.h"	// [NGP] blood on vehicles
#include "NGPFlatTyreMath.h"	// [NGP] flat tyres
#include "NGPFlatTyre.h"	// [NGP] flat tyres
#include "NGPDeathTone.h"	// [NGP] death animations: ragdoll tone
#include "NGPKillCam.h"	// [NGP] kill camera: the view camera Lua places
#include "NGPPhotoMode.h"	// [NGP] photo mode: the world stopped, a free camera
#include "NGPThirdPerson.h"	// [NGP] third person: the mode, the shoulder camera
#include "NGPCover.h"	// [NGP] cover: the mode, the key (tests), the state
#include "NGPWindowMode.h"	// [NGP] screen mode (desktop size)
#include "NGPMouseCapture.h"	// [NGP] mouse capture state (screen info)
#include "NGPWeaponMaterials.h"	// [NGP] weapon material presets
#include "NGPWeaponModels.h"	// [NGP] section 96 HD weapon models
#include "NGPDeviceWatch.h"	// [NGP] D3D9 device watch (autotest counters)
#include "NGPRenderItemCheck.h"	// [NGP] render items of characters skipped (autotest counters)
#include "NGPLoadingScreen.h"	// [NGP] NGPlus level loading screen
#include "NGPAISight.h"	// [NGP] Game:NGPAISeesPoint (body discovery)
#include "NGPHeldWeaponRay.h"	// [NGP] Game:NGPRayHeldWeapon (section 116, weapon knockout)
#include "NGPAIAim.h"	// [NGP] Game:NGPSetAIAim (the AI aim model, section 104)
#include "NGPCharDecals.h"	// [NGP] character decals across dismemberment (section 100)
#include "NGPSaveHeaders.h"	// [NGP] save list: headers from the start of a file, cached (section 115)
#include <IStatObj.h>	// [NGP] grenade shockwave sphere bounds (NGPSetupShockwave)

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

_DECLARE_SCRIPTABLEEX(CScriptObjectGame)

//////////////////////////////////////////////////////////////////////
CScriptObjectGame::CScriptObjectGame()
{
	m_pGame=NULL;
	m_fLastServerRefresh=0;
	m_bNGPStripDefaultKey=false;
}

//////////////////////////////////////////////////////////////////////
CScriptObjectGame::~CScriptObjectGame()
{
	while(!m_vRenderersObjs.empty())
	{
		CScriptObjectRenderer *p=m_vRenderersObjs.back();
		m_vRenderersObjs.pop_back();
		delete p;
	}
	if(m_psoNavigationPoint)
		m_psoNavigationPoint->Release();
	if(m_psoVector)
		m_psoVector->Release();
	
	//! Release players pool.
	for (unsigned int i = 0; i < m_pPlayersPool.size(); i++)
	{
		if (m_pPlayersPool[i])
			m_pPlayersPool[i]->Release();
	}
}

//////////////////////////////////////////////////////////////////////
void CScriptObjectGame::Init(IScriptSystem *pScriptSystem,CXGame *pGame)
{
	m_pGame=pGame;
	m_pSystem=pGame->GetSystem();
	m_pConsole=m_pSystem->GetIConsole();
	m_pRenderer=m_pSystem->GetIRenderer();
	m_p3DEngine=m_pSystem->GetI3DEngine();
	m_pEntitySystem=m_pSystem->GetIEntitySystem();
	m_pPhysicalWorld=m_pSystem->GetIPhysicalWorld();
	m_pInput=m_pSystem->GetIInput();
	InitGlobal(pScriptSystem,"Game",this);
	m_psoNavigationPoint=pScriptSystem->CreateObject();
	m_psoVector=pScriptSystem->CreateObject();
	m_pScriptSystem->SetGlobalValue("PICK_SELONLY", PICK_SELONLY);
	m_pScriptSystem->SetGlobalValue("PICK_SELADD", PICK_SELADD);
	m_pScriptSystem->SetGlobalValue("PICK_SELSUB", PICK_SELSUB);

	m_pScriptSystem->SetGlobalValue("VF_REQUIRE_NET_SYNC", VF_REQUIRE_NET_SYNC);

	// player's vehicle states
	m_pScriptSystem->SetGlobalValue("PVS_OUT", CPlayer::PVS_OUT );
	m_pScriptSystem->SetGlobalValue("PVS_DRIVER", CPlayer::PVS_DRIVER );
	m_pScriptSystem->SetGlobalValue("PVS_GUNNER", CPlayer::PVS_GUNNER );
	m_pScriptSystem->SetGlobalValue("PVS_PASSENGER", CPlayer::PVS_PASSENGER );

	// entity classes
	m_pScriptSystem->SetGlobalValue("SPECTATOR_CLASS_ID",SPECTATOR_CLASS_ID);
	m_pScriptSystem->SetGlobalValue("ADVCAMSYSTEM_CLASS_ID",ADVCAMSYSTEM_CLASS_ID);
	m_pScriptSystem->SetGlobalValue("PLAYER_CLASS_ID",PLAYER_CLASS_ID);
	m_pScriptSystem->SetGlobalValue("SYNCHED2DTABLE_CLASS_ID",SYNCHED2DTABLE_CLASS_ID);	

	m_pGetTagPoint.Create( pScriptSystem );

}

//////////////////////////////////////////////////////////////////////
void CScriptObjectGame::Reset()
{
	if(m_vRenderersObjs.size())
	{
		while(!m_vRenderersObjs.empty())
		{
			CScriptObjectRenderer *p=m_vRenderersObjs.back();
			m_vRenderersObjs.pop_back();
			delete p;
		}
	}
}

////////////////////////////////////////////////////////////////////// 
void CScriptObjectGame::OnNETServerFound(CIPAddress &ip, SXServerInfos &pServerInfo)
{
	_SmartScriptObject pServer(m_pScriptSystem);

	pServer->SetValue("Name", pServerInfo.strName.c_str());
	pServer->SetValue("Map", pServerInfo.strMap.c_str());
	pServer->SetValue("Players", (int)pServerInfo.nPlayers);
	pServer->SetValue("MaxPlayers", (int)pServerInfo.nMaxPlayers);
	pServer->SetValue("GameType", pServerInfo.strGameType.c_str());
	pServer->SetValue("Mod", pServerInfo.strMod.c_str());
	pServer->SetValue("Ping", (int)pServerInfo.nPing);
	pServer->SetValue("IP", pServerInfo.IP.GetAsString(true));
	pServer->SetValue("Password", (int)((pServerInfo.nServerFlags&SXServerInfos::FLAG_PASSWORD) ? 1 : 0));
	pServer->SetValue("CheatsEnabled", (int)((pServerInfo.nServerFlags&SXServerInfos::FLAG_CHEATS) ? 1 : 0));
	char str[80];
	pServerInfo.VersionInfo.ToString(str);
	pServer->SetValue("GameVersion", str);
	pServer->SetValue("InternetServer", (int)((pServerInfo.nServerFlags&SXServerInfos::FLAG_NET) ? 1 : 0));
	pServer->SetValue("ComputerType", (int)pServerInfo.nComputerType);
	pServer->SetValue("PunkBuster", (int)((pServerInfo.nServerFlags & SXServerInfos::FLAG_PUNKBUSTER) ? 1 : 0) );

	HSCRIPTFUNCTION pfOnNETServerFound = 0;

	if (m_pScriptThis->GetValue("OnNETServerFound", pfOnNETServerFound))
	{
		m_pScriptSystem->BeginCall(pfOnNETServerFound);
		m_pScriptSystem->PushFuncParam(GetScriptObject());
		m_pScriptSystem->PushFuncParam(pServer);
		m_pScriptSystem->EndCall();
	}
	m_pScriptSystem->ReleaseFunc(pfOnNETServerFound);
}

////////////////////////////////////////////////////////////////////// 
void CScriptObjectGame::OnNETServerTimeout(CIPAddress &ip)
{
	_SmartScriptObject pServer(m_pScriptSystem);

	pServer->SetValue("Name", "");
	pServer->SetValue("Map", "");
	pServer->SetValue("Players", 0);
	pServer->SetValue("MaxPlayers", 0);
	pServer->SetValue("GameType", "");
	pServer->SetValue("Mod", "");
	pServer->SetValue("Ping", 0);
	pServer->SetValue("IP", ip.GetAsString(true));
	pServer->SetValue("Password", 0);
	pServer->SetValue("CheatsEnabled", 0);
	pServer->SetValue("GameVersion", "");
	pServer->SetValue("InternetServer", 0);
	pServer->SetValue("ComputerType", 0);
	pServer->SetValue("PunkBuster", 0);

	HSCRIPTFUNCTION pfOnNETServerTimeout = 0;

	if (m_pScriptThis->GetValue("OnNETServerTimeout", pfOnNETServerTimeout))
	{
		m_pScriptSystem->BeginCall(pfOnNETServerTimeout);
		m_pScriptSystem->PushFuncParam(GetScriptObject());
		m_pScriptSystem->PushFuncParam(pServer);
		m_pScriptSystem->EndCall();
	}
	m_pScriptSystem->ReleaseFunc(pfOnNETServerTimeout);
}

////////////////////////////////////////////////////////////////////// 
void CScriptObjectGame::InitializeTemplate(IScriptSystem *pSS)
{
	_ScriptableEx<CScriptObjectGame>::InitializeTemplate(pSS);
	REG_FUNC(CScriptObjectGame,GetCDPath);
	REG_FUNC(CScriptObjectGame,GetUserName);
	REG_FUNC(CScriptObjectGame,Load);
	REG_FUNC(CScriptObjectGame,GetPlayers);
	REG_FUNC(CScriptObjectGame,SetHUDFont);//<<FIXME>> move to Client
	REG_FUNC(CScriptObjectGame,WriteHudNumber);//<<FIXME>> move to Client
	REG_FUNC(CScriptObjectGame,WriteHudString);//<<FIXME>> move to Client
	REG_FUNC(CScriptObjectGame,WriteHudStringFixed);//<<FIXME>> move to Client
	REG_FUNC(CScriptObjectGame,GetHudStringSize);//<<FIXME>> move to Client
	REG_FUNC(CScriptObjectGame,GetServerList);
	REG_FUNC(CScriptObjectGame,GetMaterialIDByName);
	REG_FUNC(CScriptObjectGame,ReloadMaterialPhysics);
	REG_FUNC(CScriptObjectGame,GetActions);
	REG_FUNC(CScriptObjectGame,IsPlayer);
	REG_FUNC(CScriptObjectGame,GetEntitiesScreenSpace);
	REG_FUNC(CScriptObjectGame,GetEntitiesInRange); // [NGP]
	REG_FUNC(CScriptObjectGame,GetVehiclesInRange); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPSetupShockwave); // [NGP] grenade shockwave
	REG_FUNC(CScriptObjectGame,NGPGetEffectParams); // [NGP] grenade shockwave (autotest)
	REG_FUNC(CScriptObjectGame,NGPSetupHeatHaze); // [NGP] fire heat haze
	REG_FUNC(CScriptObjectGame,NGPCompareShots); // [NGP] autotest: two screenshots in a rectangle
	REG_FUNC(CScriptObjectGame,NGPFpBody);       // [NGP] first-person body
	REG_FUNC(CScriptObjectGame,NGPFpBodyPart);   // [NGP] first-person body
	REG_FUNC(CScriptObjectGame,NGPFpBodyInfo);   // [NGP] first-person body
	REG_FUNC(CScriptObjectGame,NGPSetCharViewDist);  // [NGP] character view distance
	REG_FUNC(CScriptObjectGame,NGPCharViewDistInfo); // [NGP] character view distance
	REG_FUNC(CScriptObjectGame,NGPSetObjViewDist);   // [NGP] object draw distance (section 120)
	REG_FUNC(CScriptObjectGame,NGPSetCharLod);       // [NGP] character detail (section 120)
	REG_FUNC(CScriptObjectGame,NGPObjViewDistInfo);  // [NGP] object draw distance and character detail (section 120)
	REG_FUNC(CScriptObjectGame,NGPTreeBudget);       // [NGP] tree budget (section 130)
	REG_FUNC(CScriptObjectGame,NGPVegetSpriteBase);  // [NGP] tree budget (section 130)
	REG_FUNC(CScriptObjectGame,NGPTreeBudgetInfo);   // [NGP] tree budget (section 130)
	REG_FUNC(CScriptObjectGame,GetTerrainSize); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPMakeDir); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPReadTextFile); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPLocalize); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPScreenShot); // [NGP] autotest
	REG_FUNC(CScriptObjectGame,NGPScreenShotPending); // [NGP] autotest
	REG_FUNC(CScriptObjectGame,NGPSaveThumbnail); // [NGP] save thumbnails
	REG_FUNC(CScriptObjectGame,NGPProfileThumbnail); // [NGP] save thumbnails of any profile
	REG_FUNC(CScriptObjectGame,NGPSaveThumbnailPending); // [NGP] save thumbnails
	REG_FUNC(CScriptObjectGame,NGPDrawSaveThumbnail); // [NGP] save thumbnails
	REG_FUNC(CScriptObjectGame,NGPUIClick); // [NGP] autotest
	REG_FUNC(CScriptObjectGame,NGPUIWheel); // [NGP] autotest
	REG_FUNC(CScriptObjectGame,NGPUITakeWheel); // [NGP] load page wheel
	REG_FUNC(CScriptObjectGame,NGPGetScreenInfo); // [NGP] screen mode
	REG_FUNC(CScriptObjectGame,NGPLoadingScreenStats); // [NGP] loading screen (autotest)
	REG_FUNC(CScriptObjectGame,NGPLoadingScreenPreview); // [NGP] loading screen over normal frames
	REG_FUNC(CScriptObjectGame,NGPLoadingScreenShots); // [NGP] loading screen screenshots (autotest)
	REG_FUNC(CScriptObjectGame,NGPSetParticleQ0); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPFreezeStuckOrientation); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPFreezeAtRest); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPGetParticleHitPart); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPGetBoneTransform); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPCharDecal); // [NGP] section 100
	REG_FUNC(CScriptObjectGame,NGPCharDecalReplay); // [NGP] section 100
	REG_FUNC(CScriptObjectGame,NGPCharDecalCopy); // [NGP] section 100
	REG_FUNC(CScriptObjectGame,NGPCharDecalForget); // [NGP] section 100
	REG_FUNC(CScriptObjectGame,NGPIsEditor); // [NGP] section 101
	REG_FUNC(CScriptObjectGame,NGPCharDecalCount); // [NGP] section 100
	REG_FUNC(CScriptObjectGame,NGPCharDecalBurst); // [NGP] section 113
	REG_FUNC(CScriptObjectGame,NGPCharDecalLimit); // [NGP] section 113
	REG_FUNC(CScriptObjectGame,NGPCharBoneFrame); // [NGP] section 100
	REG_FUNC(CScriptObjectGame,NGPCharPlaceByBone); // [NGP] section 100
	REG_FUNC(CScriptObjectGame,NGPCharSubmesh); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPPreloadCharModel); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPCharSubmeshRemove); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPCharSubmeshShow); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPCharSubmeshes); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPCharBonePhys); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPCharBoneHit); // [NGP] dismemberment of the living
	REG_FUNC(CScriptObjectGame,NGPCharBonePart); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPCharBleed); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPCharBleedStop); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPEntityBleed); // [NGP] dismemberment
	REG_FUNC(CScriptObjectGame,NGPScorchFootprint); // [NGP] burnt ground
	REG_FUNC(CScriptObjectGame,NGPScorchCreate); // [NGP] burnt ground
	REG_FUNC(CScriptObjectGame,NGPScorchAlpha); // [NGP] burnt ground
	REG_FUNC(CScriptObjectGame,NGPScorchRemove); // [NGP] burnt ground
	REG_FUNC(CScriptObjectGame,NGPScorchClear); // [NGP] burnt ground
	REG_FUNC(CScriptObjectGame,NGPScorchBurn); // [NGP] burnt ground
	REG_FUNC(CScriptObjectGame,NGPScorchInfo); // [NGP] burnt ground
	REG_FUNC(CScriptObjectGame,NGPBloodPoolCreate); // [NGP] blood pools
	REG_FUNC(CScriptObjectGame,NGPBloodRibbonCreate); // [NGP] the ribbon trail
	REG_FUNC(CScriptObjectGame,NGPBloodPoolAlpha); // [NGP] blood pools
	REG_FUNC(CScriptObjectGame,NGPBloodRibbonFade); // [NGP] a piece smear's ends
	REG_FUNC(CScriptObjectGame,NGPBloodPoolInfo); // [NGP] blood pools
	REG_FUNC(CScriptObjectGame,NGPSetupBloodSpray); // [NGP] the blood a hit throws
	REG_FUNC(CScriptObjectGame,NGPVehicleBloodRay); // [NGP] vehicle blood
	REG_FUNC(CScriptObjectGame,NGPVehicleBloodAdd); // [NGP] vehicle blood
	REG_FUNC(CScriptObjectGame,NGPVehicleBloodAlpha); // [NGP] vehicle blood
	REG_FUNC(CScriptObjectGame,NGPVehicleBloodRemove); // [NGP] vehicle blood
	REG_FUNC(CScriptObjectGame,NGPVehicleBloodInfo); // [NGP] vehicle blood
	REG_FUNC(CScriptObjectGame,NGPVehicleBloodClear); // [NGP] vehicle blood
	REG_FUNC(CScriptObjectGame,NGPFlatTyre); // [NGP] flat tyres
	REG_FUNC(CScriptObjectGame,NGPFlatTyreInfo); // [NGP] flat tyres
	REG_FUNC(CScriptObjectGame,NGPFlatTyreClear); // [NGP] flat tyres
	REG_FUNC(CScriptObjectGame,NGPRagdollTone); // [NGP] death animations
	REG_FUNC(CScriptObjectGame,NGPRagdollPush); // [NGP] death animations
	REG_FUNC(CScriptObjectGame,NGPCharDecalLod); // [NGP] character decals
	REG_FUNC(CScriptObjectGame,NGPSetEntityQuat); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPSetEntityPosQuat); // [NGP]
	REG_FUNC(CScriptObjectGame,NGPCacheBulletSnapshot);   // [NGP] ballistics V2
	REG_FUNC(CScriptObjectGame,NGPReleaseBulletSnapshot); // [NGP] ballistics V2
	REG_FUNC(CScriptObjectGame,NGPClearBulletSnapshots);  // [NGP] ballistics V2 (level-transition leak guard)
	REG_FUNC(CScriptObjectGame,NGPRayCast);               // [NGP] ballistics V2
	REG_FUNC(CScriptObjectGame,NGPRayHeldWeapon);         // [NGP] section 116: a shot at the gun in a character's hands
	REG_FUNC(CScriptObjectGame,NGPAISeesPoint);           // [NGP] body discovery: the AI's sight ray
	REG_FUNC(CScriptObjectGame,NGPLoadingSave);           // [NGP] saved bodies: a Dead state entered by a save's load
	REG_FUNC(CScriptObjectGame,NGPApplyBulletHit);        // [NGP] ballistics V2
	REG_FUNC(CScriptObjectGame,NGPSetEntityRotFromDir);   // [NGP] ballistics V2 (orientation, gimbal-lock-free)
	REG_FUNC(CScriptObjectGame,NGPGetCameraForward);      // [NGP] sniper predictor (camera-axis aim vector)
	REG_FUNC(CScriptObjectGame,NGPGetWeaponBaseParams);   // [NGP] weapon tiers: class base params
	REG_FUNC(CScriptObjectGame,NGPWorldToScreen);         // [NGP] sniper predictor (world pos -> HUD virtual 800x600)
	REG_FUNC(CScriptObjectGame,NGPGetPhysInfo);           // [NGP] pickup buoyancy tuning (mass, hull volume, submerged fraction)
	REG_FUNC(CScriptObjectGame,NGPLivingInfo);            // [NGP] what holds a living character up (the log of AIs in the air)
	REG_FUNC(CScriptObjectGame,NGPHeapCheck);             // [NGP] CrySystem free-list watchdog (autotest)
	REG_FUNC(CScriptObjectGame,NGPHeapGuard);             // [NGP] heap guard state and counters (autotest)
	REG_FUNC(CScriptObjectGame,NGPHeapGuardTest);         // [NGP] -DEVMODE heap guard tests (autotest)
	REG_FUNC(CScriptObjectGame,NGPEnginePatched);         // [NGP] Cry3DEngine loop fix in place (autotest)
	REG_FUNC(CScriptObjectGame,NGPPhysicsPatched);        // [NGP] CryPhysics fan bound in place (autotest)
	REG_FUNC(CScriptObjectGame,NGPAITargetGuard);         // [NGP] AI target guard state (autotest, section 125)
	REG_FUNC(CScriptObjectGame,NGPAITargetGuardTest);     // [NGP] a stale AI target planted (autotest, -DEVMODE)
	REG_FUNC(CScriptObjectGame,NGPKeyboardLayout);        // [NGP] keyboard layout and its switches (autotest)
	REG_FUNC(CScriptObjectGame,NGPCrashTest);             // [NGP] -DEVMODE crash on purpose (autotest)
	REG_FUNC(CScriptObjectGame,NGPHoldFire);              // [NGP] -DEVMODE fire key hold (autotest)
	REG_FUNC(CScriptObjectGame,NGPHoldAction);            // [NGP] -DEVMODE any action's key hold (autotest)
	REG_FUNC(CScriptObjectGame,NGPDeviceTest);            // [NGP] -DEVMODE D3D9 device watch test (autotest)
	REG_FUNC(CScriptObjectGame,NGPTriggerFireMode);       // [NGP] -DEVMODE fire mode key press (autotest)
	REG_FUNC(CScriptObjectGame,NGPTriggerAction);         // [NGP] -DEVMODE press of any action's key (autotest)
	REG_FUNC(CScriptObjectGame,NGPRealTime);              // [NGP] real-time clock no level load resets
	REG_FUNC(CScriptObjectGame,NGPSaveHeaderStats);       // [NGP] save list header reads (menu_clicks suite, section 115)
	REG_FUNC(CScriptObjectGame,NGPWriteHudStringF);       // [NGP] HUD text at float coordinates (HUD sway)
	REG_FUNC(CScriptObjectGame,NGPHudStripDefaultKey);    // [NGP] HUD text without "(Default G)" (bottom-left messages)
	REG_FUNC(CScriptObjectGame,NGPSetTimeScale);          // [NGP] slow motion (Adrenaline perk)
	REG_FUNC(CScriptObjectGame,NGPSetViewCamera);         // [NGP] kill camera: the view camera Lua places
	REG_FUNC(CScriptObjectGame,NGPClearViewCamera);       // [NGP] kill camera: the player's own view again
	REG_FUNC(CScriptObjectGame,NGPViewCamera);            // [NGP] kill camera state (autotest)
	REG_FUNC(CScriptObjectGame,NGPSetPlayerThirdPerson);  // [NGP] kill camera: the player's body in third person
	REG_FUNC(CScriptObjectGame,NGPGetPlayerEye);          // [NGP] kill camera: the player's eye (a dead one's head)
	REG_FUNC(CScriptObjectGame,NGPThirdPerson);           // [NGP] third person: the mode and its camera numbers
	REG_FUNC(CScriptObjectGame,NGPThirdPersonView);       // [NGP] third person: the view switched without the gates
	REG_FUNC(CScriptObjectGame,NGPThirdPersonInfo);       // [NGP] third person: the last camera (tests)
	REG_FUNC(CScriptObjectGame,NGPCover);                 // [NGP] cover: the mode and its numbers
	REG_FUNC(CScriptObjectGame,NGPCoverToggle);           // [NGP] cover: the key's toggle (tests)
	REG_FUNC(CScriptObjectGame,NGPCoverInfo);             // [NGP] cover: the state (tests)
	REG_FUNC(CScriptObjectGame,NGPPhotoMode);             // [NGP] photo mode on / off
	REG_FUNC(CScriptObjectGame,NGPPhotoState);            // [NGP] photo mode: the phase and the start view
	REG_FUNC(CScriptObjectGame,NGPPhotoPhase);            // [NGP] photo mode: the phase alone (every HUD frame)
	REG_FUNC(CScriptObjectGame,NGPPhotoCamera);           // [NGP] photo mode: the free camera
	REG_FUNC(CScriptObjectGame,NGPPhotoRun);              // [NGP] photo mode: time runs slowly / stops
	REG_FUNC(CScriptObjectGame,NGPPhotoView);             // [NGP] photo mode: the body in third / first person
	REG_FUNC(CScriptObjectGame,NGPPhotoBody);             // [NGP] photo mode: the body shown / hidden
	REG_FUNC(CScriptObjectGame,NGPMouseDelta);            // [NGP] this frame's mouse deltas
	REG_FUNC(CScriptObjectGame,NGPSetEnemyBullets);       // [NGP] AI shots as bullets (Adrenaline perk)
	REG_FUNC(CScriptObjectGame,NGPSetAIAim);              // [NGP] the AI aim model's numbers (section 104)
	REG_FUNC(CScriptObjectGame,NGPSetSoundSpeed);         // [NGP] sound speed in slow motion (Adrenaline perk)
	REG_FUNC(CScriptObjectGame,NGPSetPlayerSpeed);        // [NGP] the player's speed in slow motion (Adrenaline perk)
	REG_FUNC(CScriptObjectGame,NGPPlayerSpeedMul);        // [NGP] the player's movement multiplier this frame (autotest)
	REG_FUNC(CScriptObjectGame,NGPSetPlayerAim);          // [NGP] the player's aim in slow motion (Adrenaline perk)
	REG_FUNC(CScriptObjectGame,NGPPlayerAim);             // [NGP] the player's aim multipliers and accuracy accumulator (autotest)
	REG_FUNC(CScriptObjectGame,NGPSetPlayerInaccuracy);   // [NGP] -DEVMODE the player's accuracy accumulator (autotest)
	REG_FUNC(CScriptObjectGame,NGPPlaySoundKept);         // [NGP] a sound kept at its speed (Adrenaline heartbeat)
	REG_FUNC(CScriptObjectGame,NGPPlaySoundFrom);         // [NGP] a sound played from an offset (talk lines heard late)
	REG_FUNC(CScriptObjectGame,NGPSoundInfo);             // [NGP] sound speed state (autotest)
	REG_FUNC(CScriptObjectGame,NGPSoundChannel);          // [NGP] a channel's frequencies (autotest)
	REG_FUNC(CScriptObjectGame,NGPLoadMusic);             // [NGP] -DEVMODE music library load (autotest)
	REG_FUNC(CScriptObjectGame,NGPSetSoundOcclusion);     // [NGP] section 123: muffled sound settings (Config)
	REG_FUNC(CScriptObjectGame,NGPSoundOcclusionInfo);    // [NGP] section 123: state (autotest)
	REG_FUNC(CScriptObjectGame,NGPSoundOcclusionQuery);   // [NGP] section 123: the level of a point (autotest)
	REG_FUNC(CScriptObjectGame,NGPSoundOcclusionChannel); // [NGP] section 123: a channel's level (autotest)
	REG_FUNC(CScriptObjectGame,NGPSetRoomReverb);         // [NGP] section 126: room reverb settings
	REG_FUNC(CScriptObjectGame,NGPRoomReverbInfo);        // [NGP] section 126: room reverb state (autotests)
	REG_FUNC(CScriptObjectGame,NGPWeaponMaterialSlots);   // [NGP] weapon material presets (autotest)
	REG_FUNC(CScriptObjectGame,NGPWeaponModelPath);       // [NGP] section 96 HD weapon models (pickups)
	REG_FUNC(CScriptObjectGame,NGPWeaponModelHD);         // [NGP] section 96 HD weapon models (ADS poses)
	REG_FUNC(CScriptObjectGame,NGPWeaponModelSet);        // [NGP] section 96 which HD set a class's model is from
	REG_FUNC(CScriptObjectGame,NGPWeaponMaterialProbe);   // [NGP] -DEVMODE one weapon model's slots (autotest)
	REG_FUNC(CScriptObjectGame,NGPResetSurfaces);         // [NGP] -DEVMODE surface manager reset (autotest)
	REG_FUNC(CScriptObjectGame,NGPGetFireGeometry);       // [NGP] sniper predictor (vanilla fire pos + angles incl. shake)
	REG_FUNC(CScriptObjectGame,NGPIconStudioSetup);       // [NGP] pickup icon studio
	REG_FUNC(CScriptObjectGame,NGPIconStudioSetLight);    // [NGP] pickup icon studio
	REG_FUNC(CScriptObjectGame,NGPIconStudioDraw);        // [NGP] pickup icon studio
	REG_FUNC(CScriptObjectGame,NGPIconStudioRelease);     // [NGP] pickup icon studio
	REG_FUNC(CScriptObjectGame,GetPlayerEntitiesInRadius);
	REG_FUNC(CScriptObjectGame,DrawRadar);
	REG_FUNC(CScriptObjectGame,DrawHalfCircleGauge);
	REG_FUNC(CScriptObjectGame,ShowIngameDialog);
	REG_FUNC(CScriptObjectGame,HideIngameDialog);
	REG_FUNC(CScriptObjectGame,EnableUIOverlay);
	REG_FUNC(CScriptObjectGame,IsUIOverlay);
	REG_FUNC(CScriptObjectGame,GetEntityTeam);
	REG_FUNC(CScriptObjectGame,GetTeamScore);
	REG_FUNC(CScriptObjectGame,GetTeamFlags);
	REG_FUNC(CScriptObjectGame,Connect);
	REG_FUNC(CScriptObjectGame,Reconnect);
	REG_FUNC(CScriptObjectGame,Disconnect);
	REG_FUNC(CScriptObjectGame,GetLevelList);
	REG_FUNC(CScriptObjectGame,LoadLevel);
	REG_FUNC(CScriptObjectGame,GetLevelName);
	REG_FUNC(CScriptObjectGame,LoadLevelListen);
	REG_FUNC(CScriptObjectGame,LoadLevelMPServer);
	REG_FUNC(CScriptObjectGame,GetVersion);
	REG_FUNC(CScriptObjectGame,GetVersionString);
	REG_FUNC(CScriptObjectGame,CreateVariable);
	REG_FUNC(CScriptObjectGame,RemoveVariable);
	REG_FUNC(CScriptObjectGame,SetVariable);
	REG_FUNC(CScriptObjectGame,GetVariable);
	REG_FUNC(CScriptObjectGame,Save);
	REG_FUNC(CScriptObjectGame,Quit);
	REG_FUNC(CScriptObjectGame,IsPointInWater);
	REG_FUNC(CScriptObjectGame,GetWaterHeight);
	REG_FUNC(CScriptObjectGame,RefreshServerList);//<<FIXME>> move to Client
	REG_FUNC(CScriptObjectGame,ClearServerInfo);
	REG_FUNC(CScriptObjectGame,GetServerInfo);
	REG_FUNC(CScriptObjectGame,GetServerListInfo);
	REG_FUNC(CScriptObjectGame,ExecuteRConCommand);
	REG_FUNC(CScriptObjectGame,IsServer);
	REG_FUNC(CScriptObjectGame,IsClient);
	REG_FUNC(CScriptObjectGame,IsMultiplayer);
	REG_FUNC(CScriptObjectGame,SetTimer);
	REG_FUNC(CScriptObjectGame,KillTimer);
	REG_FUNC(CScriptObjectGame,StartRecord);
	REG_FUNC(CScriptObjectGame,StopRecord);
	REG_FUNC(CScriptObjectGame,StartDemoPlay);
	REG_FUNC(CScriptObjectGame,StopDemoPlay);
	REG_FUNC(CScriptObjectGame,DisplayNetworkStats);
	REG_FUNC(CScriptObjectGame,ForceScoreBoard);
	REG_FUNC(CScriptObjectGame,ReloadMaterials);
	REG_FUNC(CScriptObjectGame,GetTagPoint);
	REG_FUNC(CScriptObjectGame,GetMaterialBySurfaceID);
	REG_FUNC(CScriptObjectGame,ReloadWeaponScripts);
	REG_FUNC(CScriptObjectGame,AddWeapon);
	REG_FUNC(CScriptObjectGame,GetWeaponClassIDByName);
	REG_FUNC(CScriptObjectGame,SetThirdPerson);
	REG_FUNC(CScriptObjectGame,SetViewAngles);
	REG_FUNC(CScriptObjectGame,DumpEntities);
	REG_FUNC(CScriptObjectGame,TouchCheckPoint);
	REG_FUNC(CScriptObjectGame,LoadLatestCheckPoint);
	REG_FUNC(CScriptObjectGame,ShowSaveGameMenu);
	REG_FUNC(CScriptObjectGame,GetSaveGameList);
	REG_FUNC(CScriptObjectGame,ToggleMenu);
	REG_FUNC(CScriptObjectGame,ShowMenu);
	REG_FUNC(CScriptObjectGame,HideMenu);
	REG_FUNC(CScriptObjectGame,IsInMenu);
	REG_FUNC(CScriptObjectGame,SendMessage);
	REG_FUNC(CScriptObjectGame,GetEntityClassIDByClassName);
	REG_FUNC(CScriptObjectGame,SetCameraFov);
	REG_FUNC(CScriptObjectGame,GetCameraFov);
	REG_FUNC(CScriptObjectGame,NGPHorPlusFov);           // [NGP] Hor+ FOV for this screen
	REG_FUNC(CScriptObjectGame,NGPFindModule);           // [NGP] a loaded module by name (install guard)
	REG_FUNC(CScriptObjectGame,NGPEntityShadowMaps);     // [NGP] a pickup's sun shadow (ERF_CASTSHADOWMAPS alone)
	REG_FUNC(CScriptObjectGame,NGPShadowBodiesNear);     // [NGP] body shadows: the bodies round a point
	REG_FUNC(CScriptObjectGame,NGPShadowVolume);         // [NGP] body shadows: ERF_CASTSHADOWVOLUME set / taken back
	REG_FUNC(CScriptObjectGame,NGPShadowVolumeForget);   // [NGP] body shadows: the record dropped
	REG_FUNC(CScriptObjectGame,NGPFlashlightShadow);     // [NGP] body shadows: the flashlight casts stencil shadows
	REG_FUNC(CScriptObjectGame,ApplyStormToEnvironment);
	REG_FUNC(CScriptObjectGame,CreateExplosion);
	REG_FUNC(CScriptObjectGame,DrawLabel);
	REG_FUNC(CScriptObjectGame,GetInstantHit);
	REG_FUNC(CScriptObjectGame,GetMeleeHit);
	REG_FUNC(CScriptObjectGame,SaveConfiguration);
	REG_FUNC(CScriptObjectGame,LoadConfiguration);
	REG_FUNC(CScriptObjectGame,LoadConfigurationEx);
	REG_FUNC(CScriptObjectGame,RemoveConfiguration);	
	REG_FUNC(CScriptObjectGame,DrawHealthBar);
	REG_FUNC(CScriptObjectGame,__RespawnEntity);
	REG_FUNC(CScriptObjectGame,ListPlayers);
	REG_FUNC(CScriptObjectGame,LoadScript);
	REG_FUNC(CScriptObjectGame,ForceEntitiesToSleep);
	REG_FUNC(CScriptObjectGame,CreateRenderer);
	REG_FUNC(CScriptObjectGame,SoundEvent);
	REG_FUNC(CScriptObjectGame,CheckMap);
	REG_FUNC(CScriptObjectGame,GetMapDefaultMission);
	REG_FUNC(CScriptObjectGame,CleanUpLevel);
	REG_FUNC(CScriptObjectGame,SavePlayerPos);
	REG_FUNC(CScriptObjectGame,LoadPlayerPos);
	REG_FUNC(CScriptObjectGame,PlaySubtitle);	
	REG_FUNC(CScriptObjectGame,GetModsList);
	REG_FUNC(CScriptObjectGame,LoadMOD);
	REG_FUNC(CScriptObjectGame,GetCurrentModName);
	REG_FUNC(CScriptObjectGame,AddCommand);
	REG_FUNC(CScriptObjectGame,EnableQuicksave);
	REG_FUNC(CScriptObjectGame,GetServerIP);
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetCDPath(IFunctionHandler *pH)
{
	string szCDPath;
	
	if (m_pGame->GetCDPath(szCDPath))
	{
		return pH->EndFunction(szCDPath.c_str());
	}

	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetUserName(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	return pH->EndFunction(m_pSystem->GetUserName());
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ForceEntitiesToSleep(IFunctionHandler *pH)
{
	if (!m_pGame->IsDevModeEnable())
		return (pH->EndFunction());

	IEntity *pLocal=m_pGame->GetMyPlayer();
	IEntityItPtr pEntities=m_pSystem->GetIEntitySystem()->GetEntityIterator();
	pEntities->MoveFirst();
	IEntity *pEnt=NULL;
	while((pEnt=pEntities->Next())!=NULL)
	{		
		if (pEnt==pLocal)
			continue; // do not put to sleep ourselves

		IAIObject *pAI=pEnt->GetAI();
		if (!pAI || (pAI->GetType()==AIOBJECT_PLAYER))
			continue;
		
		pAI->Event(AIEVENT_SLEEP,0);
		pEnt->SetSleep(true);
		
		//Vec3 pos = pEnt->GetPos();
		//m_pSystem->GetILog()->Log("ENTITY class=%s/%d ent=%s/%d pos=(%.1f,%.1f,%.1f)", pClass->strClassName.c_str(), pClass->cTypeID, pEnt->GetName(), pEnt->GetId(), pos.x, pos.y, pos.z);
	}

	return (pH->EndFunction());
}

//////////////////////////////////////////////////////////////////////////
int	CScriptObjectGame::__RespawnEntity(IFunctionHandler *pH)
{
	int id=0;
	pH->GetParam(1,id);
	if(id)
	{
		IEntity *pEnt=m_pEntitySystem->GetEntity(id);
		if(pEnt){
			CEntityDesc ed;
			pEnt->GetEntityDesc(ed);
			m_pEntitySystem->RemoveEntity(id,true);
			m_pEntitySystem->SpawnEntity(ed);
		}

	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ListPlayers(IFunctionHandler *pH)
{
	if (!m_pGame->GetXSystem() || !m_pGame->m_pServer)
	{
		return pH->EndFunctionNull();
	}

	CXServer::XSlotMap &Slots = m_pGame->m_pServer->GetSlotsMap();

	m_pConsole->PrintLine("\tid      name");

	for(CXServer::XSlotMap::iterator it = Slots.begin(); it != Slots.end(); ++it)
	{
		CXServerSlot *Slot = it->second;

		if(Slot->GetPlayerId() != INVALID_WID)
		{
			char szLine[512] = {0};
			sprintf(szLine, "\t%d   %s", Slot->GetID(), Slot->GetName());

			m_pConsole->PrintLine(szLine);
		};
	}

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
//! ReloadWeaponScripts
int CScriptObjectGame::ReloadWeaponScripts(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	m_pGame->ReloadWeaponScripts();

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
//! Make sure the weapon is loaded
int CScriptObjectGame::AddWeapon(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	const char *pszDesc;
	pH->GetParam(1, pszDesc);

	if(pszDesc)
	{	
		m_pGame->GetWeaponSystemEx()->AddWeapon(pszDesc);
	}
	else m_pScriptSystem->RaiseError("Game:AddWeapon parameter is invalid"); 

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
//! ReloadWeaponScripts
int CScriptObjectGame::GetWeaponClassIDByName(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	const char *name;
	pH->GetParam(1, name);

	if(name)
	{
		int val = m_pGame->GetWeaponSystemEx()->GetWeaponClassIDByName(name);
		if (val >= 0)
			return pH->EndFunction(val);
		else
			return pH->EndFunctionNull();
	}
	
	m_pScriptSystem->RaiseError("Game:GetWeaponClassIDByName parameter is invalid"); 

	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ReloadMaterials(IFunctionHandler *pH)
{
	m_pGame->m_XSurfaceMgr.LoadMaterials("scripts/materials",true);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*! set a timer callback
	@param table the object that will receive the OnEvent with ScriptEvent_Timer as eventid
	@param fMilliseconds duration on the timer
	@param pParam optional table that will be passed back by the callback
	@return the timer id
*/
int CScriptObjectGame::SetTimer(IFunctionHandler *pH)
{
	if(pH->GetParamCount()<2)
	{
		m_pScriptSystem->RaiseError("Game.SetTimer wrong number of arguments"); 
		return pH->EndFunctionNull();
	}
	float fMilliseconds;
	IScriptObject *pParam=m_pScriptSystem->CreateEmptyObject();
	IScriptObject *pTable=m_pScriptSystem->CreateEmptyObject();
	pH->GetParam(1,pTable);
	pH->GetParam(2,fMilliseconds);
	if(!pH->GetParam(3,pParam))
	{
		pParam->Release();
		pParam=NULL;
	}
	ITimer *pTimer=m_pGame->GetSystem()->GetITimer();
	return pH->EndFunction(m_pGame->m_pScriptTimerMgr->AddTimer(pTable,(unsigned int)(pTimer->GetCurrTime()*1000),(unsigned int)(fMilliseconds),pParam,true));
}

//////////////////////////////////////////////////////////////////////
/*! snooze a timer event
	@param nTimerID the timer id returned by Game.SetTimer
*/
int CScriptObjectGame::KillTimer(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nTimerID;
	pH->GetParam(1,nTimerID);
	m_pGame->m_pScriptTimerMgr->RemoveTimer(nTimerID);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
//!refresh the server list from the LAN network
int CScriptObjectGame::RefreshServerList(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	m_pGame->RefreshServerList();
	
	return pH->EndFunction();
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::ClearServerInfo(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	INETServerSnooper *pSnooper = m_pGame->GetNETSnooper();
	assert(pSnooper);

	pSnooper->ClearList();

	return pH->EndFunction();
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::GetServerInfo(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);

	INETServerSnooper *pSnooper = m_pGame->GetNETSnooper();
	assert(pSnooper);

	int		iPort;
	char	*szIP = 0;

	if (!pH->GetParam(1, szIP) || !pH->GetParam(2, iPort))
		return pH->EndFunctionNull();

	CIPAddress ip(iPort, szIP);
	pSnooper->AddServer(ip);

	return pH->EndFunction(1);
}


////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::ExecuteRConCommand(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	IRConSystem *pRCon = m_pGame->GetIRConSystem();
	assert(pRCon);

	char *szCommand = 0;

	if(!pH->GetParam(1, szCommand))
		return pH->EndFunctionNull();

	pRCon->ExecuteRConCommand(szCommand);

	return pH->EndFunction(1);
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::GetServerListInfo(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	INETServerSnooper *pSnooper = m_pGame->GetNETSnooper();
	assert(pSnooper);

	if (pH->GetParamType(1) != svtObject)
		return pH->EndFunctionNull();

	std::vector<CIPAddress> vIP;

	IScriptObject *pServerList = m_pScriptSystem->CreateEmptyObject();
	pH->GetParam(1, pServerList);

	pServerList->BeginIteration();
	while(pServerList->MoveNext())
	{
		int		iPort = 0;
		char	*szIP = 0;

		IScriptObject *pServer = m_pScriptSystem->CreateEmptyObject();
		pServer->GetValue("IP", (const char* &)szIP);
		pServer->GetValue("Port", iPort);
		pSnooper->Release();

		if (!szIP || !iPort)
		{
			continue;
		}

		vIP.push_back(CIPAddress(iPort, szIP));
	}
	pServerList->EndIteration();
	pServerList->Release();

	pSnooper->AddServerList(vIP);

	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
/*!return all player entity in game
	@return table filled with all player entity in game
*/
int CScriptObjectGame::GetPlayers(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	_SmartScriptObject pObj(m_pScriptSystem);

	if(!m_pGame->GetXSystem())
	{
		// no multiplayer system
		return pH->EndFunction(*pObj);
	}

	IEntityItPtr	pItor = m_pGame->GetXSystem()->GetEntities();
	IEntity			*pEntity = 0;

	int k = 1;

	while (pEntity = pItor->Next())
	{	
		if (m_pGame->GetXSystem()->GetEntityTeam(pEntity->GetId()) < 0)
		{
			continue;
		}

		pObj->SetAt(k, pEntity->GetScriptObject());

		k++;
	}
	pObj->SetNullAt(k);

	return pH->EndFunction(*pObj);
}

//////////////////////////////////////////////////////////////////////
/*! set the font used by the functions WriteHudStrings and WriteHudNumber
	@param fontname string enumeration the font name
	@param effectname string enumerationg the font shader
*/
int CScriptObjectGame::SetHUDFont(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);
	CUIHud *pHud = m_pGame->GetHud();
	const char *pFontname;
	const char *pEffectname;
	pH->GetParam(1,pFontname);
	pH->GetParam(2,pEffectname);
	pHud->SetFont(pFontname, pEffectname);

	IFFont *pFont = pHud->Getfont();
	if (pFont)
	{
		pFont->Reset();
	}

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
void SetFont(char *pszFontName, char *pszEffectName);

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetHudStringSize(IFunctionHandler *pH)
{
	float xsize = 10.0f, ysize = 10.0f, fWrapWidth=0;

	pH->GetParam(2,xsize);
	pH->GetParam(3,ysize);

	if (pH->GetParamCount() > 3)
	{
		pH->GetParam(4, fWrapWidth);
	}

	wstring swString;
	const char *sStringKey = 0;

	if (pH->GetParam(1,sStringKey))
	{
		m_pGame->m_StringTableMgr.Localize( sStringKey, swString );
		NGP_HudText(swString);	// [NGP] section 79
	}

	IFFont *pFont = m_pGame->GetHud()->Getfont();
	assert(pFont);

	pFont->Reset();
	pFont->SetSize(vector2f(xsize, ysize));

	vector2f l;

	if (fWrapWidth > 0)
	{
		l = pFont->GetWrappedTextSizeW(swString.c_str(), fWrapWidth);
	}
	else
	{
		l = pFont->GetTextSizeW(swString.c_str());
	}

	float x = l.x/m_pRenderer->ScaleCoordX(1);
	float y = l.y/m_pRenderer->ScaleCoordY(1);
	return pH->EndFunction(x,y);
	
	//Timur Old not efficient way.
	//_SmartScriptObject vec(m_pScriptSystem);  
	//vec->SetValue("x", x);
  //vec->SetValue("y", y);
	//return pH->EndFunction(vec);
}

//////////////////////////////////////////////////////////////////////
/*! print a string into the Hud
	@param px x coordinate into the screen(the screen is always normalized to 800x600)
	@param py y coordinate into the screen(the screen is always normalized to 800x600)
	@param number number to print
	@param r red component of the color used to print the number
	@param g green component of the color used to print the number
	@param b blue component of the color used to print the number
	@param bxsize witdh of a single character
	@param ysize height of a single character
*/
int CScriptObjectGame::WriteHudNumber(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(9);
	CUIHud *pHud = m_pGame->GetHud();
	int px,py,number;
	float r,g,b,a,bxsize,ysize;
	pH->GetParam(1,px);
	pH->GetParam(2,py);
	pH->GetParam(3,number);
	pH->GetParam(4,r);
	pH->GetParam(5,g);
	pH->GetParam(6,b);
	pH->GetParam(7,a);
	pH->GetParam(8,bxsize);
	pH->GetParam(9,ysize);
	pHud->WriteNumber(px,py,number,r,g,b,a,bxsize,ysize);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*! print a string into the Hud with variable size fonts(a letter 'm' is wider than 'i')
	@param px x coordinate into the screen(the screen is always normalized to 800x600)
	@param py y coordinate into the screen(the screen is always normalized to 800x600)
	@param string string to print
	@param r red component of the color used to print the number
	@param g green component of the color used to print the number
	@param b blue component of the color used to print the number
	@param a alpha component of the color used to print the number
	@param bxsize witdh of a single character
	@param ysize height of a single character 
	@param bCenter center the message on screen (returns the starting pos if center was true)
	
	*/
int CScriptObjectGame::WriteHudString(IFunctionHandler *pH)
{	
	if(pH->GetParamCount()<9)
	{
		m_pScriptSystem->RaiseError("CScriptObjectGame::WriteHudString wrong number of arguments"); 
		return pH->EndFunction();
	}

	CUIHud *pHud = m_pGame->GetHud();
	int px,py;
	float r,g,b,a,bxsize,ysize;
	//const char *pszStr;
	bool bCenter=false;
	float fWrapWidth=0;

	pH->GetParam(1,px);
	pH->GetParam(2,py);

	wstring swString;
	const char *sStringKey = 0;
	if (pH->GetParam(3,sStringKey))
	{
		m_pGame->m_StringTableMgr.Localize( sStringKey,swString );
		NGP_HudText(swString);	// [NGP] section 79
	}

	pH->GetParam(4,r);
	pH->GetParam(5,g);
	pH->GetParam(6,b);
	pH->GetParam(7,a);
	pH->GetParam(8,bxsize);
	pH->GetParam(9,ysize);
	
	IFFont *pFont=pHud->Getfont();
	pFont->Reset();

	if(pH->GetParamCount()>=10)
	{
		pH->GetParam(10,bCenter);

		if (pH->GetParamCount() >= 11)
		{
			pH->GetParam(11, fWrapWidth);
		}		

		if (bCenter)
		{
			vector2f vLen;
			if (fWrapWidth > 0)
			{
				vLen=pFont->GetWrappedTextSizeW(swString.c_str(), fWrapWidth);
			}
			else
			{
				vLen=pFont->GetTextSizeW(swString.c_str());
			}
			
			vLen.x*=(m_pSystem->GetIRenderer()->GetWidth()/800.0f);
			px=800/2-(int)(vLen.x/2);
		}
	}
	
	pHud->WriteString(px,py,swString.c_str(),r,g,b,a,bxsize,ysize, fWrapWidth);
	return pH->EndFunction(px);
} 

//////////////////////////////////////////////////////////////////////
/*! print a string into the Hud with fixed size(both letter 'm' and 'i' have the same width)
	@param px x coordinate into the screen(the screen is always normalized to 800x600)
	@param py y coordinate into the screen(the screen is always normalized to 800x600)
	@param string string to print
	@param r red component of the color used to print the number
	@param g green component of the color used to print the number
	@param b blue component of the color used to print the number
	@param bxsize witdh of a single character
	@param ysize height of a single character
*/ 
int CScriptObjectGame::WriteHudStringFixed(IFunctionHandler *pH)
{

  CHECK_PARAMETERS(10);
	CUIHud *pHud = m_pGame->GetHud();
	int px,py;
	float r,g,b,a,bxsize,ysize,fWidthScale;

  pH->GetParam(1,px);
  pH->GetParam(2,py);

	wstring swString;	
	const char *sStringKey = 0;
	if (pH->GetParam(3,sStringKey))
	{
		m_pGame->m_StringTableMgr.Localize( sStringKey,swString );
	}

	IFFont *pFont=pHud->Getfont();
	pFont->Reset();
  
  pH->GetParam(4,r);
  pH->GetParam(5,g);
  pH->GetParam(6,b);
  pH->GetParam(7,a);
  pH->GetParam(8,bxsize);
  pH->GetParam(9,ysize);
  pH->GetParam(10,fWidthScale);	
	pHud->WriteStringFixed(px,py,swString.c_str(),r,g,b,a,bxsize,ysize,fWidthScale);
//#endif
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!under development ...right now doesn't do anything
*/
int CScriptObjectGame::DisplayNetworkStats(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	IFFont *pFont=pFont=m_pSystem->GetICryFont()->GetFont("Default");
	pFont->SetCharWidthScale(1.0f);
	vector2f hsize (16,16);		
	pFont->SetSize(hsize);
	pFont->SetSameSize(false);
	color4f hcolor(1,1,1,1.0f);				
	pFont->SetColor(hcolor);
	pFont->DrawString(10,100,"Network stats");
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!Get the list of server on the network with related infos
	@return a table with the server infos
*/
int CScriptObjectGame::GetServerList(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	_SmartScriptObject pObj(m_pScriptSystem);
	int k=1;

	for (ServerInfosVecItor	i=m_pGame->m_ServersInfos.begin();i!=m_pGame->m_ServersInfos.end();i++)
	{

		SXServerInfos tServInfo=(*i).second;

	    _SmartScriptObject pInner(m_pScriptSystem);

			pInner->SetValue("Name", tServInfo.strName.c_str());
			pInner->SetValue("Map", tServInfo.strMap.c_str());
			pInner->SetValue("Players", (int)tServInfo.nPlayers);
			pInner->SetValue("MaxPlayers", (int)tServInfo.nMaxPlayers);
			pInner->SetValue("Mod", tServInfo.strMod.c_str());
			pInner->SetValue("GameType", tServInfo.strGameType.c_str());
			pInner->SetValue("Ping", (int)tServInfo.nPing);
			pInner->SetValue("IP", tServInfo.IP.GetAsString(true));
			pInner->SetValue("Password", (int)((tServInfo.nServerFlags&SXServerInfos::FLAG_PASSWORD) ? 1 : 0));
			pInner->SetValue("CheatsEnabled", (int)((tServInfo.nServerFlags&SXServerInfos::FLAG_CHEATS) ? 1 : 0));
			char str[80];
			tServInfo.VersionInfo.ToString(str);
			pInner->SetValue("GameVersion", str);
			pInner->SetValue("InternetServer", (int)((tServInfo.nServerFlags&SXServerInfos::FLAG_NET) ? 1 : 0));
			pInner->SetValue("ComputerType", (int)tServInfo.nComputerType);
			pInner->SetValue("PunkBuster", (int)((tServInfo.nServerFlags&SXServerInfos::FLAG_PUNKBUSTER) ? 1 : 0) );

		pObj->SetAt(k, *pInner);k++;				
	} //i
	
	return pH->EndFunction(*pObj);
}

//////////////////////////////////////////////////////////////////////
/*!create a local client and connect it to a server
	@param sServer string containing the server name or ip number
	@param bShowConsole (optional, default true)
*/
int CScriptObjectGame::Connect(IFunctionHandler *pH)
{
	bool bDoLateSwitch=false, bDoCDAuthorization=false;
	//if a local server exist shutdown it
	//m_pGame->ShutdownServer();
	
	const char *sServer=NULL;

	if(pH->GetParamCount()!=0)
		pH->GetParam(1,sServer);

	if(pH->GetParamCount()>1)
		pH->GetParam(2,bDoLateSwitch);

	if(pH->GetParamCount()>2)
		pH->GetParam(3,bDoCDAuthorization);

	m_pGame->ShutdownClient();
	m_pGame->ShutdownServer();

	if(sServer==NULL)
	{
		if(!m_pGame->m_pServer)
			return pH->EndFunction();

		sServer = "127.0.0.1";
	}
	bool bReturn = true;

	if (!m_pGame->m_bEditor)
	{
		HSCRIPTFUNCTION pfnOnConnectBegin = m_pScriptSystem->GetFunctionPtr("Game", "OnConnectBegin");

		if (pfnOnConnectBegin)
		{
			m_pScriptSystem->BeginCall(pfnOnConnectBegin);
			m_pScriptSystem->PushFuncParam(m_pGame->GetScriptObject());
			m_pScriptSystem->PushFuncParam(sServer);
			m_pScriptSystem->EndCall(bReturn);

			m_pScriptSystem->ReleaseFunc(pfnOnConnectBegin);
		}
	}

	if (!bReturn)
	{
		return pH->EndFunctionNull();
	}

	m_pGame->StartupClient();

	// if bDoLateSwitch is true then it does the 3 lines below but after the connection is completed.
	m_pGame->m_pClient->XConnect((char *)sServer, bDoLateSwitch, bDoCDAuthorization);

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!create a local client and reconnect to the last server
@param sServer string containing the server name or ip number
@param bShowConsole (optional, default true)
*/
int CScriptObjectGame::Reconnect(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	if (!m_pGame->m_szLastAddress.empty())
	{
		m_pScriptSystem->BeginCall("Game", "Connect");
		m_pScriptSystem->PushFuncParam(this->GetScriptObject());
		m_pScriptSystem->PushFuncParam(m_pGame->m_szLastAddress.c_str());
		m_pScriptSystem->PushFuncParam((int)(m_pGame->m_bLastDoLateSwitch ? 1 : 0));
		m_pScriptSystem->PushFuncParam((int)(m_pGame->m_bLastCDAuthentication ? 1 : 0));
		m_pScriptSystem->EndCall();
	}
	else
	{
		m_pConsole->PrintLine("No previous connect command.");
	}

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!disconnect the current connection to a remote server
@param sCause string describing the cause of the disconnection[optional]
*/
int CScriptObjectGame::Disconnect(IFunctionHandler *pH)
{
	int iCount=pH->GetParamCount();

	if(iCount>1)
	{
		m_pScriptSystem->RaiseError("Game.Disconnect too many parameters");
		return pH->EndFunction();
	}

	const char *sCause=0;

	if(iCount>0)
		pH->GetParam(1,sCause);			// sCause might get 0 when LUA passed a nil value

	if(!sCause)
		sCause="@UserDisconnected";

	m_pGame->ShutdownClient();
	m_pGame->ShutdownServer();

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
// Scans the given vector of strings for presence of szString
// case-insensitive
// returns true when the string is present in the array
bool HasStringI (const std::vector<string> &arrStrings, const char* szString)
{
	for (std::vector<string>::const_iterator it = arrStrings.begin(); it != arrStrings.end(); ++it)
		if (!stricmp(it->c_str(), szString))
			return true;
	return false;
}

//////////////////////////////////////////////////////////////////////////
// Returns the table - list of levels with the given mission in them
int CScriptObjectGame::GetLevelList (IFunctionHandler* pH)
{
	// the first and only parameter is the name of the mission
	// empty name means all levels will be returned
	const char* pszMissionFilter = NULL; 

	if (pH->GetParamCount()>=1 && !pH->GetParam(1,pszMissionFilter))
	{
		m_pScriptSystem->RaiseError (  "CScriptObjectGame::GetLevelList : 1st (%s) of %d arguments couldn't be resolved as mission name string.", ScriptVarTypeAsCStr(pH->GetParamType(1)), pH->GetParamCount());
		return pH->EndFunctionNull();
	}

	_SmartScriptObject pObj(m_pScriptSystem);
	int nLevel = 1;
 
	string sLevelsFolder = m_pGame->GetLevelsFolder();

	struct _finddata_t c_file;
  intptr_t hFile;

	ICryPak *pIPak = m_pSystem->GetIPak();

	if ((hFile = pIPak->FindFirst((sLevelsFolder+string("/*.*")).c_str(),&c_file)) == -1L )					
		return (pH->EndFunction(*pObj));

	// warning: this should be empty here
	std::vector<string> arrMissions;

	do {
		arrMissions.clear();

		if ((strncmp(c_file.name, ".",1)!=0) &&
			(c_file.attrib & _A_SUBDIR)	&& m_pGame->GetLevelMissions( (sLevelsFolder + "/" +c_file.name).c_str(), arrMissions) &&
      (!pszMissionFilter || HasStringI(arrMissions, pszMissionFilter)))
		{
			_SmartScriptObject pLevelObj(m_pScriptSystem);

			pLevelObj->SetValue("Name", c_file.name);

			_SmartScriptObject pMissionObj(m_pScriptSystem);

			for(int i = 0; i < (int)arrMissions.size(); i++)
			{
				static char szIndex[4];
				pMissionObj->SetValue(itoa(i+1, szIndex, 10), arrMissions[i].c_str());
			}

			pLevelObj->SetValue("MissionList", pMissionObj);
			
			// we found a level
			pObj->SetAt (nLevel, pLevelObj);

			++nLevel;
		}

	} while(pIPak->FindNext( hFile, &c_file ) == 0);
	pIPak->FindClose( hFile );

	return pH->EndFunction(*pObj);
}

//////////////////////////////////////////////////////////////////////
/*!Load a level ,start a local client and connect it to the local server, no external connections (sp game)
	@param sMapName the name of the map to load
	@param sMissionName the name of the mission[optional]
*/
int CScriptObjectGame::LoadLevel(IFunctionHandler *pH)
{	
	const char *szMapName;
	const char *szMissionName = "";

	if(m_pGame->m_bDedicatedServer)
		return pH->EndFunction();

	pH->GetParam(1,szMapName);
	if(pH->GetParamCount()==2) pH->GetParam(2,szMissionName);

	ICVar* pVar = m_pSystem->GetIConsole()->GetCVar("g_GameType");
	pVar->Set("Default");

	m_pGame->m_tPlayerPersistentData.m_bDataSaved=false;
	m_pGame->LoadLevelCS(false, szMapName, szMissionName, false);
	
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!Load a level, start a local client and connect it to the local server, and allow external connections
	@param sMapName the name of the map to load
	@param sMissionName the name of the mission[optional]
*/
int CScriptObjectGame::LoadLevelListen(IFunctionHandler *pH)
{	
	const char *szMapName;
	const char *szMissionName = "";

	pH->GetParam(1,szMapName);
	if(pH->GetParamCount()==2) pH->GetParam(2,szMissionName);


	m_pGame->LoadLevelCS(false, szMapName, szMissionName, true);
	
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!Load a level on a mp server, keeping the current clients connected to the current server
	@param sMapName the name of the map to load
	@param sMissionName the name of the mission[optional]
*/
int CScriptObjectGame::LoadLevelMPServer(IFunctionHandler *pH)
{	
	const char *szMapName;
	const char *szMissionName = "";

	pH->GetParam(1,szMapName);
	if(pH->GetParamCount()==2) pH->GetParam(2,szMissionName);

	m_pGame->LoadLevelCS(true, szMapName, szMissionName, true);
	
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*! Get the game version as a string
*/
int CScriptObjectGame::GetVersion(IFunctionHandler *pH)
{
	unsigned int		dwVersion = GAME_VERSION;
	unsigned char		bPrimary = (GAME_VERSION & 0xff000000) >> 24;
	unsigned char		bSecond = (GAME_VERSION & 0xff0000) >> 16;
	unsigned short	wBuild = (GAME_VERSION & 0xffff);

	char szVersionString[128] = {0};

	if (pH->GetParamCount() > 0)
	{
		char *szFormat = 0;

		pH->GetParam(1, szFormat);

		if (szFormat)
		{
			sprintf(szVersionString, szFormat, bPrimary, bSecond, wBuild);

			return pH->EndFunction(szVersionString);
		}
	}

	sprintf(szVersionString, "%d.%02d.%03d", bPrimary, bSecond, wBuild);

	return pH->EndFunction(szVersionString);
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetVersionString(IFunctionHandler *pH)
{
#if !defined(LINUX)
	char szDate[128] = __DATE__;
	
	char *szMonth = szDate;
	char *szDay = szDate + 4;
	char *szYear = szDate + 9;

	unsigned int dwMonth = 0;
	switch(*((int *)szMonth))
	{
	case ' naJ':
		dwMonth = 1;
		break;
	case ' beF':
		dwMonth = 2;
		break;
	case ' raM':
		dwMonth = 3;
		break;
	case ' rpA':
		dwMonth = 4;
		break;
	case ' yaM':
		dwMonth = 5;
		break;
	case ' nuJ':
		dwMonth = 6;
		break;
	case ' luJ':
		dwMonth = 7;
		break;
	case ' guA':
		dwMonth = 8;
		break;
	case ' peS':
		dwMonth = 9;
		break;
	case ' tcO':
		dwMonth = 10;
		break;
	case ' voN':
		dwMonth = 11;
		break;
	case ' ceD':
		dwMonth = 12;
		break;
	default:
		assert(0);
	}

  szDay[2] = 0;

	int iBuild = 0;
	m_pSystem->GetFileVersion();

	// get the .exe file name
	char *szLocalCmdLine = GetCommandLine();
	char *p = szLocalCmdLine+1;
	
	while (*p && *p != '"') ++p;

	string szFileName(szLocalCmdLine+1, p);

	unsigned int dwVersionSize = GetFileVersionInfoSize((char *)szFileName.c_str(), 0);

	if (dwVersionSize)
	{
		unsigned char *pData = new unsigned char [dwVersionSize+1];

		if (!pData)
		{
			assert(0);
		}
		else
		{
			char							szQueryInfoString[256] = {0};
			char							*szFileVersionInfo = 0;
			unsigned int			dwSize;
			PUINT pVersionBuffer = NULL;

			if (GetFileVersionInfo((char *)szFileName.c_str(), 0, dwVersionSize, pData))
			{
				strcpy(szQueryInfoString, "\\VarFileInfo\\Translation");

				if (VerQueryValue(pData, szQueryInfoString, (LPVOID*)&pVersionBuffer, &dwSize) && dwSize == 4)
				{
					UINT dwLang = *pVersionBuffer;
					
					sprintf(szQueryInfoString, "\\StringFileInfo\\%02X%02X%02X%02X\\FileVersion", (dwLang & 0xff00) >> 8, dwLang & 0xff,(dwLang & 0xff000000) >> 24, (dwLang & 0xff0000) >> 16);
				}
				else
				{
					sprintf(szQueryInfoString, "\\StringFileInfo\\%04X04B0\\FileVersion", GetUserDefaultLangID());
				}

				if (VerQueryValue(pData, szQueryInfoString, (void **)&szFileVersionInfo, &dwSize) && szFileVersionInfo)
				{
					char *szTok = strtok(szFileVersionInfo, ".");
					szTok = strtok(0, ".");

					if (szTok)
					{
						szTok = strtok(0, ".");

						if (szTok)
						{
							szTok = strtok(0, ".");

							if (szTok)
							{
								iBuild = atoi(szTok);
							}
						}
					}
					else
					{
						char *szTok = strtok(szFileVersionInfo, ",");
						szTok = strtok(0, ",");

						if (szTok)
						{
							szTok = strtok(0, ",");

							if (szTok)
							{
								szTok = strtok(0, ",");

								if (szTok)
								{
									iBuild = atoi(szTok);
								}
							}
						}
					}
				}
			}

			delete[] pData;
		}
	}

	char szVersionString[128];
	sprintf(szVersionString, "FC%s%d%s%s%d", szDay, dwMonth, szYear, GAME_VERSION_SUFIX, iBuild);
#else
	char szVersionString[ 128 ];
	sprintf( szVersionString, "FC %s %d (LINUX)", __DATE__, GAME_VERSION_SUFIX);
#endif
	return pH->EndFunction(szVersionString);
}

//////////////////////////////////////////////////////////////////////
/*!create a console variable
	@param sName name of the console variable
	@param sDefault the default value[optional]
*/
int CScriptObjectGame::CreateVariable(IFunctionHandler *pH)
{
	int nPCount=pH->GetParamCount();
	const char *sName;
	const char *sDefault;
	const char *sflags;
	int iflags=0;
  pH->GetParam(1,sName);
	if(nPCount>1)
	{
		pH->GetParam(2,sDefault);
		if (nPCount>2)
		{
			switch(pH->GetParamType(3))
			{
			case svtString:
				if (pH->GetParam(3,sflags))
				{
					if (strcmp(sflags, "NetSynch")==0)
						iflags=VF_REQUIRE_NET_SYNC;
				}
				else
					m_pSystem->GetILog()->LogWarning("Game:CreateVariable can't get the 3rd parameter (string)");
				break;
			case svtNumber:
				if (pH->GetParam(3, iflags))
				{
					// do nothing, the flags must be the VF_* flags
				}
				else
					m_pSystem->GetILog()->LogWarning("Game:CreateVariable can't get the 3rd parameter (number)");
				break;
			default:
				m_pSystem->GetILog()->LogWarning("Game:CreateVariable unexpected 3rd (flags) parameter type (%s)", ScriptVarTypeAsCStr(pH->GetParamType(3)));
				break;
			}
			
		}
	}	
	else
	{
		sDefault="0";
	}

	m_pConsole->CreateVariable( sName,sDefault,iflags);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::AddCommand(IFunctionHandler *pH)
{
	int nPCount=pH->GetParamCount();
	const char *sName;
	const char *sCommand;
	const char *sHelp=NULL;
	int iflags=0;
	pH->GetParam(1,sName);
	if (nPCount>1)
	{
		pH->GetParam(2,sCommand);
		if (nPCount>2)
		{
			if (!pH->GetParam(3,sHelp))
				sHelp=NULL;			
		}
		if (sHelp)
			m_pConsole->AddCommand(sName,sCommand,0,sHelp);
		else
			m_pConsole->AddCommand(sName,sCommand,VF_NOHELP,"");
	}
	
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetLevelName(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	return pH->EndFunction(m_pGame->GetLevelName());
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetVariable(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	const char *sName;
	if (!pH->GetParam(1,sName))
	{
		m_pScriptSystem->RaiseError ("GetVariable invalid parameter type %s, string expected", ScriptVarTypeAsCStr(pH->GetParamType(1)));
		return pH->EndFunctionNull();
	}
	
	ICVar* pVar = m_pSystem->GetIConsole()->GetCVar(sName);
	if (!pVar)
	{
		m_pScriptSystem->RaiseError("GetVariable invalid variable name \"%s\": no such variable found", sName);
		return pH->EndFunctionNull();
	}

	switch (pVar->GetType())
	{
	case CVAR_INT:
		return pH->EndFunction(pVar->GetIVal());
	case CVAR_FLOAT:
		return pH->EndFunction(pVar->GetFVal());
	case CVAR_STRING:
		return pH->EndFunction(pVar->GetString());
	default:
		return pH->EndFunctionNull();
	}
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::SetVariable(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);
	const char *sName;
	if (!pH->GetParam(1,sName))
	{
		m_pScriptSystem->RaiseError ("SetVariable invalid parameter type %s, string expected", ScriptVarTypeAsCStr(pH->GetParamType(1)));
		return pH->EndFunctionNull();
	}

	ICVar* pVar = m_pSystem->GetIConsole()->GetCVar(sName);
	if (!pVar)
	{
		m_pScriptSystem->RaiseError("SetVariable invalid variable name \"%s\": no such variable found", sName);
		return pH->EndFunctionNull();
	}

	if ((pVar->GetFlags() & VF_CHEAT) && (!m_pGame->IsDevModeEnable()))
	{		
		// [martin] hid this message because we don't want to help hacking
		// m_pSystem->GetILog()->LogWarning ("\001 Variable %s is cheat protected.", sName);		
		return pH->EndFunctionNull();
	}

	switch (pH->GetParamType(2))
	{
	case svtNull:
		pVar->Set("");
		break;
	case svtString:
		{
			const char *pVal;
			if (!pH->GetParam(2, pVal))
			{
				m_pScriptSystem->RaiseError("SetVariable cannot retrieve the variable %s string value", sName);
				return pH->EndFunctionNull();
			}
			pVar->Set(pVal);
		}
		break;
	case svtNumber:
		{
			int nVal;
			float fVal;
			if (pH->GetParam(2, fVal))
				pVar->Set(fVal);
			else
			if (pH->GetParam(2, nVal))
				pVar->Set(nVal);
			else
			{
				m_pScriptSystem->RaiseError("SetVariable cannot retrieve the variable %s numeric value", sName);
				return pH->EndFunctionNull();
			}
		}
		break;

	default:
		m_pScriptSystem->RaiseError ("SetVariable cannot set the variable %s value: unsupported type %s", sName, ScriptVarTypeAsCStr(pH->GetParamType(2)));
		break;
	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!save the game on a file
	@param sFileName the name of the target file[optional] the default "is farcry_save.sav"
*/
int CScriptObjectGame::Save(IFunctionHandler *pH)
{
	const char *sFileName="";
	if(pH->GetParamCount()) pH->GetParam(1,sFileName);
	m_pGame->Save(sFileName, NULL, NULL);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!load the game from a file
	@param sFileName the name of the target file[optional] the default "is farcry_save.sav"
*/
int CScriptObjectGame::Load(IFunctionHandler *pH)
{
	const char *sFileName="";
	if(pH->GetParamCount()) pH->GetParam(1,sFileName);
	m_pGame->Load(sFileName);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ShowSaveGameMenu(IFunctionHandler *pH)
{
	return pH->EndFunction(!m_pGame->m_bEditor && !m_pGame->m_strLastSaveGame.empty() && !m_pGame->m_bMenuOverlay);
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::LoadLatestCheckPoint(IFunctionHandler *pH)
{
	m_pGame->LoadLatest();
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
// call with the number of the checkpoint to cause a game to be saved for it
int CScriptObjectGame::TouchCheckPoint(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(3);
	int cp = 0;
	_VERIFY(pH->GetParam(1, cp)); 
    _SmartScriptObject tpos(m_pScriptSystem, true);
    _VERIFY(pH->GetParam(2, tpos));
    _SmartScriptObject tangles(m_pScriptSystem, true);
    _VERIFY(pH->GetParam(3, tangles));
    float x, y, z, xa, ya, za;
    _VERIFY(tpos->GetValue("x", x));
    _VERIFY(tpos->GetValue("y", y));
    _VERIFY(tpos->GetValue("z", z));
    _VERIFY(tangles->GetValue("x", xa));
    _VERIFY(tangles->GetValue("y", ya));
    _VERIFY(tangles->GetValue("z", za));
    Vec3 pos(x, y, z);
    Vec3 angles(xa, ya, za);
	char buf[1024];
	if (m_pGame->m_pServer)
	{
		//[kirill]
		//this is moved here from bool CXGame::LoadFromStream(CStream &stm, bool isdemo)
		//instedad of overriding player's health on loading let's save desired value 
		//this change needed for quickload to use restore health 
		int playerCurHealth;
		IEntity *pLocalEnt=m_pGame->GetMyPlayer();
		CPlayer *pPlayer=NULL;
		IEntityContainer *pLocalCnt=pLocalEnt->GetContainer();
		if (pLocalCnt && pLocalCnt->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer))
		{
			playerCurHealth = pPlayer->m_stats.health;
			// [NGP] "Half of the hit points" was the literal 128 of the vanilla
			// 0..255 scale. NGPlus sets max_health (100 + perks / stats), so 128
			// meant a full player after every checkpoint load: half of
			// max_health instead (see Mods/FarCryNGPlus/specs/LOAD_MENU_SPEC.md).
			int nHalfHealth = pPlayer->m_stats.maxHealth / 2;
			if (nHalfHealth < 1)
				nHalfHealth = 1;
			if(m_pGame->p_restorehalfhealth->GetIVal())
			{
				// [kirill]
				// this was requested by UBI. It's expected here that current health value is the maximum
				//Everytime Jack dies he should respawn with half of his hit points instead of full health.
				//Same mechanics for Val, she should get half her hit points everytime Jack respawns.
				pPlayer->m_stats.health = nHalfHealth;
			}
			if (pPlayer->m_stats.health < nHalfHealth)
				pPlayer->m_stats.health = nHalfHealth;
		}
		//this is moved over

		sprintf(buf, "checkpoint_%s_%s_%d", m_pGame->g_LevelName->GetString(), m_pGame->m_pServer->m_GameContext.strMission.c_str(), cp);
		m_pGame->Save(buf, &pos, &angles);

		//[kirill]
		//restore player's health to current value (used some forced value for "checkpointRestoreHealth" trick)
		if( pPlayer )
			pPlayer->m_stats.health = playerCurHealth;
	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!remove a console variable
	@param sName the name of the variable
*/
int CScriptObjectGame::RemoveVariable(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *sName;
	pH->GetParam(1,sName);
	m_pConsole->UnregisterVariable(sName,true);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!quit the game
*/
int CScriptObjectGame::Quit(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	//m_pConsole->Exit(NULL);
	m_pSystem->Quit();
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*!return !=nil if the specified coordinate is under the water level
	@param vPosition a table with the x,y,z fields containing the position that has to be tested
	@return !=nil(true) nil(false)
*/
int CScriptObjectGame::IsPointInWater(IFunctionHandler *pH)
{
	CScriptObjectVector vPosition(m_pScriptSystem,true);

	CHECK_PARAMETERS(1);

	pH->GetParam(1, *vPosition);

	if (m_pSystem->GetI3DEngine()->IsPointInWater(vPosition.Get()))
		return pH->EndFunction(true);
	else
		return pH->EndFunction(false);
}

//////////////////////////////////////////////////////////////////////
/*!return the height of the water level
	@return the z value of the water level
*/
int CScriptObjectGame::GetWaterHeight(IFunctionHandler *pH)
{	
	if (pH->GetParamCount()>0) 
	{
		CScriptObjectVector vPosition(m_pScriptSystem,true);
		pH->GetParam(1, *vPosition);		
		return pH->EndFunction(m_pSystem->GetI3DEngine()->GetWaterLevel(&vPosition.Get()));
	}

	return pH->EndFunction(m_pSystem->GetI3DEngine()->GetWaterLevel());
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetActions(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	_SmartScriptObject pObj(m_pScriptSystem);
	ActionsEnumMap &ActionsMap=m_pGame->GetActionsEnumMap();
	ActionsEnumMapItor It=ActionsMap.begin();
	int i=1;
	while (It!=ActionsMap.end())
	{
		_SmartScriptObject pVal(m_pScriptSystem);
		_SmartScriptObject pStrTbl(m_pScriptSystem);
		pVal->SetValue("name", It->first.c_str());
		pVal->SetValue("id", It->second.nId);
		pVal->SetValue("desc", It->second.sDesc.c_str());
		pVal->SetValue("configurable", It->second.bConfigurable);
		switch(It->second.nType)
		{
		case ACTIONTYPE_MOVEMENT:
			pVal->SetValue("type", "movement");
			break;
		case ACTIONTYPE_COMBAT:
			pVal->SetValue("type", "combat");
			break;
		case ACTIONTYPE_GAME:
			pVal->SetValue("type", "game");
			break;
		case ACTIONTYPE_MULTIPLAYER:
			pVal->SetValue("type", "multiplayer");
			break;
		case ACTIONTYPE_DEBUG:
			pVal->SetValue("type", "debug");
			break;
		default:
			pVal->SetValue("type", "misc");
		}

		int j=1;
		for (Vec2StrIt StrIt=It->second.vecSetToActionMap.begin();StrIt!=It->second.vecSetToActionMap.end();++StrIt)
		{
			pStrTbl->SetAt(j, (*StrIt).c_str());
			j++;
		}
		pVal->SetValue("actionmaps", pStrTbl);
		pObj->SetAt(i, pVal);
		i++;
		++It;
	}
	return pH->EndFunction(pObj);
}

//////////////////////////////////////////////////////////////////////
/*!return true if a certain entity is a player
	@param the entity id
	@return !=nil(true) nil(false)
*/
int CScriptObjectGame::IsPlayer(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nEntityId;
	pH->GetParam(1, nEntityId);
	IEntity *pEnt=m_pSystem->GetIEntitySystem()->GetEntity(nEntityId);
	if (!pEnt)
		return pH->EndFunctionNull();
	return pH->EndFunction(m_pGame->GetPlayerSystem()->IsPlayerClass(pEnt->GetClassId()));
}

//////////////////////////////////////////////////////////////////////
/*!return true if the local host is a server
	@return !=nil(true) nil(false)
*/
int CScriptObjectGame::IsServer(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	return pH->EndFunction(m_pGame->IsServer());
}

//////////////////////////////////////////////////////////////////////
/*!return true if the local host is a client
	@return !=nil(true) nil(false)
*/
int CScriptObjectGame::IsClient(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	return pH->EndFunction(m_pGame->IsClient());
}

//////////////////////////////////////////////////////////////////////
/*!return true if we are in multiplayer mode (being either a server or a client)
	@return !=nil(true) nil(false)
*/
int CScriptObjectGame::IsMultiplayer(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	return pH->EndFunction(m_pGame->IsMultiplayer());
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetEntitiesScreenSpace(IFunctionHandler *pH)
{
	const char *pszBoneName=NULL;
	if (pH->GetParamCount()>=1)
		pH->GetParam(1, pszBoneName);
	_SmartScriptObject pTable(m_pScriptSystem);
	IEntityItPtr It=m_pSystem->GetIEntitySystem()->GetEntityInFrustrumIterator();
	CCamera Cam=m_pSystem->GetViewCamera();
	Vec3 CamVec=Cam.GetAngles();
	CamVec=ConvertToRadAngles(CamVec);
	int i=1;
	IEntity *pEnt;
	ray_hit RayHit;
	IEntity *pLocal=m_pGame->GetMyPlayer();
	while (pEnt=It->Next())
	{
		if (pEnt==pLocal)
			continue;
		if (!pEnt->IsTrackable())
			continue;
		IPhysicalEntity *pPE=pEnt->GetPhysics();
		if (!pPE)
			continue;
		CPlayer *pPlayer;
		IEntityContainer *pCnt=pEnt->GetContainer();
		if (!pCnt)
			continue;
		if (!pCnt->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer))
			continue;
		if (!pPlayer->IsAlive() || !pPlayer->IsVisible()) // [tiago]: make sure only visible stuff is processed
			continue;

		pe_status_dynamics dynStats;

		Vec3 Min, Max;
		pEnt->GetBBox(Min, Max);
		Vec3 Center=(Max-Min)/2+Min;

		Vec3 Position;
		Vec3 Velocity;
		_SmartScriptObject pEntity(m_pScriptSystem);
		CScriptObjectVector pPosition(m_pScriptSystem);
		CScriptObjectVector pVelocity(m_pScriptSystem);
		float px, py, pz;
		float x, y, z;

		if (!pPE->GetStatus(&dynStats))
		{
			dynStats.v.Set(0,0,0);
		}
		else	
		{
			if (pszBoneName)	// if we want a bone instead of bbox-center lets do so...
			{
				IEntityCharacter *pIChar=pEnt->GetCharInterface();
				if (pIChar)
				{
					ICryCharInstance *cmodel=pIChar->GetCharacter(0);    
					if (cmodel)
					{
						ICryBone *pBone = cmodel->GetBoneByName(pszBoneName);
						if (pBone)
						{
							Center=pBone->GetBonePosition();

							Matrix44 m;
							m.SetIdentity();
							m=GetTranslationMat(pEnt->GetPos())*m;
							m=Matrix44::CreateRotationZYX(-pEnt->GetAngles()*gf_DEGTORAD)*m; //NOTE: angles in radians and negated 

							Center=m.TransformPointOLD(Center);
						}
					} 
				} 
			}
		}

		Vec3 diff(Center-Cam.GetPos());

		if(GetLengthSquared(diff)>700*700)
			continue;
		if (m_pSystem->GetIPhysicalWorld()->RayWorldIntersection(vectorf(Cam.GetPos()), diff, 
			ent_terrain|ent_static,0, &RayHit, 1,pPE))
			continue;
		m_pSystem->GetIRenderer()->ProjectToScreen(Center.x, Center.y, Center.z, &px, &py, &pz);
		Position.x=(float)px*8.0f;
		Position.y=(float)py*6.0f;
		Position.z=(float)pz;
		if ((Position.x>=0.0f) &&
				(Position.y>=0.0f) &&
				(Position.x<=800.0f) &&
				(Position.y<=600.0f) &&
				(Position.z>0.0f))
		{
			Vec3 PrevPos=Center-(Vec3)dynStats.v;
			m_pSystem->GetIRenderer()->ProjectToScreen(PrevPos.x, PrevPos.y, PrevPos.z, &x, &y, &z);
			Velocity.x=(x-px)/100.0f;
			Velocity.y=(y-py)/100.0f;
			Velocity.z=CamVec*(Vec3)dynStats.v;
			pEntity->SetValue("pEntity", pEnt->GetScriptObject());
			pPosition=Position;
			pEntity->SetValue("Position", *pPosition);
			pVelocity=Velocity;
			pEntity->SetValue("Velocity", *pVelocity);
			float fVelLen=cry_sqrtf(Velocity.x*Velocity.x+Velocity.y*Velocity.y);
			pEntity->SetValue("VelLen", fVelLen);
			Vec3 pos2d=Position;
			pos2d.z=0;
			Vec3 screenCenter(400,300,0);
			pEntity->SetValue("DistFromCenter",GetDistance(screenCenter,pos2d));
			pTable->SetAt(i, *pEntity);
			
			i++;
		}		
	}
	return pH->EndFunction(*pTable);
}

// [NGP] ProcessBulletHit was an attempt at Lua-driven hitscan ballistics
// (modify damage curves / penetration from script). It didn't pan out — see
// _archive/BALLISTICS_SPEC.md and memory feedback_ballistics_failed. The
// REG_FUNC was already commented out at line ~233; the body and the .h
// declaration have been removed. If we ever revisit ballistics, the right
// place is inside CWeaponClass::ProcessHit, not a Lua dispatcher.

//////////////////////////////////////////////////////////////////////
// [NGP] Grenade shockwave (SHOCKWAVE_SPEC): makes the particle effect
// cfg.effect a sphere (cfg.geometry) drawn with the material cfg.material of
// the shader template cfg.shader, and sets the effect's numbers from cfg.
// Idempotent, called before every spawn: the material manager is recreated
// on every level load, so the material is created when it is missing (with
// the pull values of that moment); the effect's material, geometry and
// numbers are set on every call. Every emitter of the effect reads its
// process-0 params live.
// Usage: local st = Game:NGPSetupShockwave(cfg)
//   cfg: effect, material, shader, geometry (strings); pull, pull_inside,
//        edge_soft, max_shift (material, read when it is created); size, size_speed,
//        life, fade_in (effect, every call). The sphere's object scale makes
//        size the radius in metres.
//   st:  ready = 1 when the effect can be spawned, created = 1 when this call
//        made the material, shader = template name of the material's shader,
//        object_radius = sphere radius in object units, error = why not ready
int CScriptObjectGame::NGPSetupShockwave(IFunctionHandler *pH)
{
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, *pCfg) || !m_p3DEngine || !m_pRenderer)
		return pH->EndFunctionNull();

	_SmartScriptObject pRes(m_pScriptSystem);
	const char *sEffect = NULL;
	const char *sMtl = NULL;
	const char *sShader = NULL;
	const char *sGeom = NULL;
	pCfg->GetValue("effect", sEffect);
	pCfg->GetValue("material", sMtl);
	pCfg->GetValue("shader", sShader);
	pCfg->GetValue("geometry", sGeom);
	if (!sEffect || !sMtl || !sShader || !sGeom)
	{
		pRes->SetValue("error", "cfg lacks effect, material, shader or geometry");
		return pH->EndFunction(*pRes);
	}

	IParticleEffect *pEffect = m_p3DEngine->FindParticleEffect(sEffect);
	if (!pEffect)
	{
		pRes->SetValue("error", "particle effect not found");
		return pH->EndFunction(*pRes);
	}

	IMatInfo *pMtl = m_p3DEngine->FindMaterial(sMtl);
	if (!pMtl)
	{
		// Shader params of the material: names as the shader's User params, lower case.
		static const char *s_pParams[4][2] = {
			{ "pull", "pull" }, { "pull_inside", "pullinside" }, { "edge_soft", "edgesoft" }, { "max_shift", "maxshift" } };
		SInputShaderResources sr;
		sr.m_Opacity = 1.0f;
		sr.m_AlphaRef = 0;
		sr.m_ResFlags = 0;
		for (int i = 0; i < 4; i++)
		{
			float fVal = 0;
			if (!pCfg->GetValue(s_pParams[i][0], fVal))
				continue;	// the shader's Public default
			SShaderParam p;
			memset(&p, 0, sizeof(p));
			p.m_Type = eType_FLOAT;
			strncpy(p.m_Name, s_pParams[i][1], sizeof(p.m_Name) - 1);
			p.m_Value.m_Float = fVal;
			sr.m_ShaderParams.AddElem(p);
		}
		SShaderItem si = m_pRenderer->EF_LoadShaderItem("MaterialContainer", eSH_Misc, true, sShader, 0, &sr, 0);
		if (si.m_pShader)
		{
			pMtl = m_p3DEngine->CreateMatInfo();
			if (pMtl)
			{
				// RenameMatInfo registers the name for FindMaterial (SetName does not).
				m_p3DEngine->RenameMatInfo(pMtl, sMtl);
				pMtl->SetShaderItem(si);
				pMtl->SetFlags(pMtl->GetFlags() & ~MIF_INVALID);
				pRes->SetValue("created", 1);
			}
		}
	}
	if (!pMtl)
	{
		pRes->SetValue("error", "material not created");
		return pH->EndFunction(*pRes);
	}
	IShader *pContainer = pMtl->GetShaderItem().m_pShader;
	IShader *pTempl = pContainer ? pContainer->GetTemplate(-1) : NULL;
	if (pTempl)
		pRes->SetValue("shader", pTempl->GetName());
	// A material of that name from a level's material library (or the
	// renderer's fallback for a missing template) would draw another shader.
	if (!pTempl || stricmp(pTempl->GetName(), sShader) != 0)
	{
		pRes->SetValue("error", "the material has another shader");
		return pH->EndFunction(*pRes);
	}

	// The effect may still hold the material of an earlier level (freed).
	if (pEffect->GetMaterial(0) != pMtl)
		pEffect->SetMaterial(0, pMtl);
	pEffect->SetGeometry(0, sGeom);	// no-op when unchanged
	pEffect->LoadResources(false);	// no-op when loaded; a level load unloads it

	ParticleParams &pp = pEffect->GetParticleParams(0);
	float fVal = 0;
	if (pCfg->GetValue("size", fVal)) pp.fSize = fVal;
	if (pCfg->GetValue("size_speed", fVal)) pp.fSizeSpeed = fVal;
	if (pCfg->GetValue("life", fVal)) pp.fLifeTime = fVal;
	if (pCfg->GetValue("fade_in", fVal)) pp.fFadeInTime = fVal;
	pp.fSize.variation = 0;
	pp.fLifeTime.variation = 0;
	// One still sphere growing linearly, alpha by age only (partpolygon.cpp).
	pp.nCount = 1;
	pp.fSpeed = 0.0f;
	pp.fSpeed.variation = 0;
	pp.fFocus = 0;
	pp.fSpeedFadeOut = 0;
	pp.fSpeedAccel = 0;
	pp.fAirResistance = 0;
	pp.vGravity = Vec3(0, 0, 0);
	pp.vRotation = Vec3(0, 0, 0);
	pp.vRotation.variation = 0;
	pp.vInitAngles = Vec3(0, 0, 0);
	pp.vInitAngles.variation = 0;
	pp.fSizeFadeIn = 0;	// these replace the size outright (particle.cpp)
	pp.fSizeFadeOut = 0;
	pp.nParticleFlags = PART_FLAG_SIZE_LINEAR | PART_FLAG_NO_OFFSET;
	pp.eBlendType = ParticleBlendType_AlphaBased;
	pp.bRealPhysics = false;
	pp.fTailLenght = 0;
	pp.nTailSteps = 0;
	pp.fStretch = 0;
	pp.fPosRandomOffset = 0;
	pp.vPositionOffset = Vec3(0, 0, 0);
	pp.vRandomPositionOffset = Vec3(0, 0, 0);
	pp.fSpawnDelay = 0.0f;
	pp.fSpawnDelay.variation = 0;
	pp.fEmitterLifeTime = 0.0f;
	pp.fEmitterLifeTime.variation = 0;
	pp.fSpawnPeriod = 0;
	pp.fChildSpawnPeriod = 0;
	pp.fChildSpawnTime = 0;
	pEffect->GetParticleParams(1).nCount = 0;	// no child process

	// fObjectScale turns the sphere's object units into metres of fSize.
	float fRadius = 0;
	if (pp.pStatObj)
	{
		Vec3 vMin = pp.pStatObj->GetBoxMin();
		Vec3 vMax = pp.pStatObj->GetBoxMax();
		fRadius = (vMax.x - vMin.x) * 0.5f;
	}
	if (fRadius <= 0)
	{
		pRes->SetValue("error", "sphere geometry not loaded");
		return pH->EndFunction(*pRes);
	}
	pp.fObjectScale = 1.0f / fRadius;
	pRes->SetValue("object_radius", fRadius);
	pRes->SetValue("ready", 1);
	return pH->EndFunction(*pRes);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Autotest: the live process-0 params of a particle effect, as every
// emitter of it reads them (SHOCKWAVE_SPEC). nil when the effect is unknown.
// Usage: local p = Game:NGPGetEffectParams("NGP.shockwave.a")
//   p: size, size_speed, life, fade_in, size_fade_in, size_fade_out,
//      object_scale, count, flags, child_count, statobj (1 when its geometry
//      is loaded), geometry, material (names)
int CScriptObjectGame::NGPGetEffectParams(IFunctionHandler *pH)
{
	const char *sEffect = NULL;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, sEffect) || !sEffect || !m_p3DEngine)
		return pH->EndFunctionNull();
	IParticleEffect *pEffect = m_p3DEngine->FindParticleEffect(sEffect);
	if (!pEffect)
		return pH->EndFunctionNull();
	ParticleParams &pp = pEffect->GetParticleParams(0);
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("size", pp.fSize.value);
	pRes->SetValue("size_speed", pp.fSizeSpeed);
	pRes->SetValue("life", pp.fLifeTime.value);
	pRes->SetValue("fade_in", pp.fFadeInTime);
	pRes->SetValue("size_fade_in", pp.fSizeFadeIn);
	pRes->SetValue("size_fade_out", pp.fSizeFadeOut);
	pRes->SetValue("object_scale", pp.fObjectScale);
	pRes->SetValue("count", pp.nCount);
	pRes->SetValue("flags", pp.nParticleFlags);
	pRes->SetValue("child_count", pEffect->GetParticleParams(1).nCount);
	if (pp.pStatObj)
		pRes->SetValue("statobj", 1);
	const char *sGeom = pEffect->GetGeometry(0);
	pRes->SetValue("geometry", sGeom ? sGeom : "");
	const char *sMtl = pEffect->GetMaterialName(0);
	pRes->SetValue("material", sMtl ? sMtl : "");
	// [NGP] fire heat haze (autotest): the numbers of a haze slot, the children
	pRes->SetValue("size_var", pp.fSize.variation);
	pRes->SetValue("gravity_z", pp.vGravity.z);
	pRes->SetValue("offset_z", pp.vPositionOffset.z);
	pRes->SetValue("spawn_period", pp.fSpawnPeriod);
	pRes->SetValue("spawn_delay", pp.fSpawnDelay.value);
	pRes->SetValue("emit_life", pp.fEmitterLifeTime.value);
	pRes->SetValue("blend", (int)pp.eBlendType);
	pRes->SetValue("speed", pp.fSpeed.value);
	pRes->SetValue("focus", pp.fFocus);
	pRes->SetValue("air_resistance", pp.fAirResistance);
	pRes->SetValue("enabled", pEffect->IsEnabled() ? 1 : 0);
	_SmartScriptObject pChildren(m_pScriptSystem);
	for (int i = 0; i < pEffect->GetChildCount(); i++)
	{
		IParticleEffect *pChild = pEffect->GetChild(i);
		pChildren->SetAt(i + 1, (pChild && pChild->GetName()) ? pChild->GetName() : "");
	}
	pRes->SetValue("children", *pChildren);
	return pH->EndFunction(*pRes);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Returns terrain edge size in world units. Far Cry terrain is a square
// with origin at (0, 0) and max corner at (size, size) — confirmed by
// Game.cpp:1653 which uses these as bounds for entity position clamping.
// Used by NGPlus PDA static map for world->pixel mapping.
// Usage: local size = Game:GetTerrainSize()
int CScriptObjectGame::GetTerrainSize(IFunctionHandler *pH)
{
	int size = 0;
	if (m_p3DEngine)
		size = m_p3DEngine->GetTerrainSize();
	return pH->EndFunction(size);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Create directory recursively via ICryPak::MakeDir.
// Used by NGPlus per-profile state files: when the user picks a Far Cry
// profile that has no NGPlus subfolder yet (e.g. a new profile "Alice"),
// Lua's openfile("...", "w+") would fail because openfile creates files
// but not directories. Calling Game:NGPMakeDir("Mods/FarCryNGPlus/profiles/Alice")
// once at boot or on profile-change ensures the destination exists.
// Usage: local ok = Game:NGPMakeDir("Mods/FarCryNGPlus/profiles/<name>")
// Returns: 1 on success, 0 on failure (missing path, no IPak, MakeDir error).
int CScriptObjectGame::NGPMakeDir(IFunctionHandler *pH)
{
	const char *pszPath = NULL;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, pszPath) || !pszPath)
		return pH->EndFunction(0);
	if (!m_pSystem)
		return pH->EndFunction(0);
	ICryPak *pPak = m_pSystem->GetIPak();
	if (!pPak)
		return pH->EndFunction(0);
	bool ok = pPak->MakeDir(pszPath);
	return pH->EndFunction(ok ? 1 : 0);
}

//////////////////////////////////////////////////////////////////////
// [NGP] The whole text of a real file under the game root, not through
// CryPak (which would find a mod-folder file first: "system.cfg" must be
// the root one). For autotests that compare vanilla's cfgs before and after
// (VANILLA_ISOLATION_SPEC.md). nil for a missing file, a file over 1 MB, or
// a path that leaves the game root (absolute, a drive, "..").
// Usage: local text = Game:NGPReadTextFile("Profiles/Player/default_system.cfg")
int CScriptObjectGame::NGPReadTextFile(IFunctionHandler *pH)
{
	const char *pszPath = NULL;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, pszPath) || !pszPath || !pszPath[0])
		return pH->EndFunctionNull();
	if (pszPath[0] == '/' || pszPath[0] == '\\' || strchr(pszPath, ':') || strstr(pszPath, ".."))
		return pH->EndFunctionNull();
	FILE *pFile = fxopen(pszPath, "rb");
	if (!pFile)
		return pH->EndFunctionNull();
	string sText;
	char buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), pFile)) > 0 && sText.size() <= 1048576)
		sText.append(buf, n);
	fclose(pFile);
	if (sText.size() > 1048576)
		return pH->EndFunctionNull();
	return pH->EndFunction(sText.c_str());
}

//////////////////////////////////////////////////////////////////////
// [NGP] The text a "@key" shows (the localized cell of the loaded string
// tables, else the English one), UTF-8 encoded; nil for an unknown key.
// Lua's Localize only prefixes "@": the lookup happens when a widget draws.
// For autotests that check which language pak is mounted (LOCALIZATION_SPEC.md).
// Usage: local s = Game:NGPLocalize("@Quit")
int CScriptObjectGame::NGPLocalize(IFunctionHandler *pH)
{
	const char *pszKey = NULL;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, pszKey) || !pszKey || pszKey[0] != '@' || strlen(pszKey) > 500)
		return pH->EndFunctionNull();
	wstring sText;
	if (!m_pGame->m_StringTableMgr.LookupString(pszKey, sText))
		return pH->EndFunctionNull();
	int n = WideCharToMultiByte(CP_UTF8, 0, sText.c_str(), (int)sText.size(), NULL, 0, NULL, NULL);
	string sUtf8(n > 0 ? n : 0, '\0');
	if (n > 0)
		WideCharToMultiByte(CP_UTF8, 0, sText.c_str(), (int)sText.size(), &sUtf8[0], n, NULL, NULL);
	return pH->EndFunction(sUtf8.c_str());
}

//////////////////////////////////////////////////////////////////////
// [NGP] Autotest screenshot. Queues the file; CXGame::NGP_FlushScreenShots
// writes the finished frame from the back buffer just before RenderEnd()
// presents it (uncompressed 24-bit TGA). Works on any monitor and under
// other windows. Not IRenderer::ScreenShot (the F12 path), which crashes the
// retail renderer when the window is left of the primary monitor or
// minimised -- see NGPScreenCapture.cpp.
// Returns 1 when queued. Usage: Game:NGPScreenShot("path/shot.tga")
int CScriptObjectGame::NGPScreenShot(IFunctionHandler *pH)
{
	const char *pszFile = NULL;
	if (pH->GetParamCount() >= 1)
		pH->GetParam(1, pszFile);
	if (!pszFile || !pszFile[0] || !m_pGame)
		return pH->EndFunction(0);
	m_pGame->NGP_QueueScreenShot(pszFile);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Autotest: screenshots queued by NGPScreenShot that the end of the
// frame has not written yet. The harness waits for 0 before its next
// action, so a later tick in the same frame cannot change the screen first.
int CScriptObjectGame::NGPScreenShotPending(IFunctionHandler *pH)
{
	return pH->EndFunction(m_pGame ? (int)m_pGame->m_vNGPShotQueue.size() : 0);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Pickup icon studio (NGPIconStudio.cpp,
// Mods/FarCryNGPlus/specs/PICKUP_ICONS_SPEC.md). Dev-only: called by the
// autotest suites "icons" / "icons_samples".
// Game:NGPIconStudioSetup(fov, ambient_r, ambient_g, ambient_b)
int CScriptObjectGame::NGPIconStudioSetup(IFunctionHandler *pH)
{
	float f[4] = { 15.0f, 0.3f, 0.3f, 0.3f };
	int n = pH->GetParamCount();
	for (int i = 0; i < 4 && i < n; i++)
		pH->GetParam(i + 1, f[i]);
	NGP_IconStudioSetup(f[0], f[1], f[2], f[3]);
	return pH->EndFunction(1);
}

// Game:NGPIconStudioSetLight(i, x, y, z, r, g, b, radius, spec) -> 1 / nil
int CScriptObjectGame::NGPIconStudioSetLight(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 9)
		return pH->EndFunctionNull();
	int i = 0;
	float f[8];
	pH->GetParam(1, i);
	for (int k = 0; k < 8; k++)
		pH->GetParam(k + 2, f[k]);
	if (!NGP_IconStudioSetLight(i, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

// Game:NGPIconStudioDraw(model, x, y, w, h, bg, yaw, elev, zoom) -> 1, or
// nil when the model file does not exist or the rectangle leaves the screen.
// Draws at once; call it from a screen's OnUpdate (the UI pass).
int CScriptObjectGame::NGPIconStudioDraw(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 9)
		return pH->EndFunctionNull();
	const char *pszModel = NULL;
	int x = 0, y = 0, w = 0, h = 0, nBg = 0;
	float fYaw = 0.0f, fElev = 0.0f, fZoom = 1.0f;
	pH->GetParam(1, pszModel);
	pH->GetParam(2, x);
	pH->GetParam(3, y);
	pH->GetParam(4, w);
	pH->GetParam(5, h);
	pH->GetParam(6, nBg);
	pH->GetParam(7, fYaw);
	pH->GetParam(8, fElev);
	pH->GetParam(9, fZoom);
	if (!pszModel || !NGP_IconStudioDraw(m_pSystem, pszModel, x, y, w, h, nBg, fYaw, fElev, fZoom))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

// Game:NGPIconStudioRelease()
int CScriptObjectGame::NGPIconStudioRelease(IFunctionHandler *pH)
{
	NGP_IconStudioRelease(m_pSystem);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Load menu: the thumbnail of save `name` (file name without .sav) of
// the current profile, loaded into texture slot `slot` (0..NGP_THUMB_SLOTS-1,
// default 0), as a texture handle for a static widget's SetTexture, or nil
// when the save has none (the slot then keeps its old picture). Draw a slot
// with Game:NGPDrawSaveThumbnail. See
// Mods/FarCryNGPlus/specs/SAVE_THUMBNAILS_SPEC.md.
//
// One texture per slot, owned by CryGame for the session (freed in ~CXGame),
// refilled from the file's pixels on every call: no renderer file cache (a
// checkpoint saved again keeps its file name) and no texture churn per list
// click. The handle's cookie is not USER_DATA_TEXTURE: collecting such a
// userdata removes its texture (CScriptSink::OnCollectUserData), and the
// widget keeps only the id. The sink ignores other cookies; SetTexture does
// not check it.
#define USER_DATA_NGP_THUMBNAIL 0x4E47

int CScriptObjectGame::NGPSaveThumbnail(IFunctionHandler *pH)
{
	return NGPLoadThumbnail(pH, false);
}

// [NGP] Profiles screen: Game:NGPProfileThumbnail(profile, name [, slot]) is
// NGPSaveThumbnail for a save in the folder of `profile` (any valid profile
// name, not only the active one): the newest save's picture of each profile.
// An older CryGame.dll has no such function, so the screen asks for it by
// name (nil there) instead of passing a third argument an old binding would
// ignore and answer with the active profile's picture of the same name.
int CScriptObjectGame::NGPProfileThumbnail(IFunctionHandler *pH)
{
	return NGPLoadThumbnail(pH, true);
}

int CScriptObjectGame::NGPLoadThumbnail(IFunctionHandler *pH, bool bProfileArg)
{
	IRenderer *pRenderer = m_pSystem->GetIRenderer();
	if (!m_pGame || !pRenderer)
		return pH->EndFunctionNull();

	// the arguments: [profile,] name [, slot]
	const int nFirst = bProfileArg ? 2 : 1;
	const char *pszProfile = NULL;
	if (bProfileArg)
	{
		if (pH->GetParamCount() >= 1)
			pH->GetParam(1, pszProfile);
		if (!pszProfile || !NGP_IsValidProfileName(pszProfile))
			return pH->EndFunctionNull();
	}
	const char *pszName = NULL;
	if (pH->GetParamCount() >= nFirst)
		pH->GetParam(nFirst, pszName);
	if (!pszName || !pszName[0])
		return pH->EndFunctionNull();
	int nSlot = 0;
	if (pH->GetParamCount() >= nFirst + 1 && pH->GetParamType(nFirst + 1) == svtNumber)
		pH->GetParam(nFirst + 1, nSlot);
	if (nSlot < 0 || nSlot >= CXGame::NGP_THUMB_SLOTS)
		return pH->EndFunctionNull();
	// Save names are [A-Za-z0-9_] (SaveName in GameLoading.cpp).
	for (const char *p = pszName; *p; p++)
	{
		if (!isalnum((unsigned char)*p) && *p != '_')
			return pH->EndFunctionNull();
	}
	string sProfile = "default";
	if (bProfileArg)
		sProfile = pszProfile;
	else if (m_pGame->g_playerprofile && m_pGame->g_playerprofile->GetString() && NGP_IsValidProfileName(m_pGame->g_playerprofile->GetString()))
		sProfile = m_pGame->g_playerprofile->GetString();
	string sFile = "Mods/FarCryNGPlus/profiles/" + sProfile + "/savegames/" + pszName + ".tga";

	int w = 0, h = 0;
	unsigned char *pPixels = NGP_ReadTGA32(sFile.c_str(), &w, &h);
	if (!pPixels)
		return pH->EndFunctionNull();

	int nTexId = m_pGame->m_nNGPThumbTexId[nSlot];
	// [NGP] Made again when it has no Direct3D texture (made while the device
	// could not make one): the update below would read through NULL
	// (NGPRendererTexture.h).
	bool bLost = nTexId > 0 && NGP_RendererTextureLost(pRenderer, nTexId);
	if (nTexId > 0 && (bLost || w != m_pGame->m_nNGPThumbTexW[nSlot] || h != m_pGame->m_nNGPThumbTexH[nSlot]))
	{
		pRenderer->RemoveTexture(nTexId);
		nTexId = 0;
	}
	if (nTexId <= 0)
	{
		// Created the way the menu's Bink video panel does it (UIVideoPanel.cpp):
		// a dynamic 0888 texture (0888 as the source format means packed 24-bit
		// pixels; the contents are replaced right below).
		nTexId = pRenderer->DownLoadToVideoMemory(pPixels, w, h, eTF_0888, eTF_0888, 0, false, FILTER_LINEAR, 0, NULL, FT_DYNAMIC);
		if (nTexId < 0)
			nTexId = 0;
		m_pGame->m_nNGPThumbTexW[nSlot] = w;
		m_pGame->m_nNGPThumbTexH[nSlot] = h;
		if (nTexId > 0 && NGP_RendererTextureLost(pRenderer, nTexId))
		{
			// [NGP] the device cannot make it now: no thumbnail this time
			NGP_RendererTextureRemade("save thumbnail", nTexId, false);
			pRenderer->RemoveTexture(nTexId);
			nTexId = 0;
		}
		else if (bLost)
			NGP_RendererTextureRemade("save thumbnail", nTexId, nTexId > 0);
	}
	if (nTexId > 0)
		pRenderer->UpdateTextureInVideoMemory(nTexId, pPixels, 0, 0, w, h, eTF_8888);	// 32-bit BGRX
	NGP_FreeTGA32(pPixels);
	m_pGame->m_nNGPThumbTexId[nSlot] = nTexId;
	if (nTexId <= 0)
		return pH->EndFunctionNull();
	USER_DATA pTexture = m_pScriptSystem->CreateUserData(nTexId, USER_DATA_NGP_THUMBNAIL);
	return pH->EndFunction(pTexture);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Load menu: draws thumbnail slot `slot` (filled by NGPSaveThumbnail)
// at x, y, w, h in 800x600 virtual space with alpha a (default 1), the way
// a static widget shows it. Returns 1 when drawn, nil for an empty slot.
// u0, v0, u1, v1: the part of the picture to draw, from its top left (v
// down), default the whole of it; the load page draws the middle of a
// picture whose shape differs from its box (LOAD_MENU_SPEC Thumbnails).
// System:DrawImageColor cannot draw it: it takes USER_DATA_TEXTURE handles
// only (see NGPSaveThumbnail).
// Usage: Game:NGPDrawSaveThumbnail(slot, x, y, w, h [, a [, u0, v0, u1, v1]])
int CScriptObjectGame::NGPDrawSaveThumbnail(IFunctionHandler *pH)
{
	IRenderer *pRenderer = m_pSystem->GetIRenderer();
	if (!m_pGame || !pRenderer || pH->GetParamCount() < 5)
		return pH->EndFunctionNull();
	int nSlot = -1;
	float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f, a = 1.0f;
	pH->GetParam(1, nSlot);
	pH->GetParam(2, x);
	pH->GetParam(3, y);
	pH->GetParam(4, w);
	pH->GetParam(5, h);
	if (pH->GetParamCount() >= 6)
		pH->GetParam(6, a);
	float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
	if (pH->GetParamCount() >= 10)
	{
		pH->GetParam(7, u0);
		pH->GetParam(8, v0);
		pH->GetParam(9, u1);
		pH->GetParam(10, v1);
	}
	if (nSlot < 0 || nSlot >= CXGame::NGP_THUMB_SLOTS || m_pGame->m_nNGPThumbTexId[nSlot] <= 0)
		return pH->EndFunctionNull();
	// the bracket of AI:DrawImageRotated: safe from any HUD / menu draw
	pRenderer->Set2DMode(true, 800, 600);
	pRenderer->SetState(GS_NODEPTHTEST | GS_BLSRC_SRCALPHA | GS_BLDST_ONEMINUSSRCALPHA);
	// texture t runs up the picture: t = 1 - v (a static widget's UV is 0, 1, 1, 0)
	pRenderer->Draw2dImage(x, y, w, h, m_pGame->m_nNGPThumbTexId[nSlot], u0, 1.0f - v0, u1, 1.0f - v1, 0, 1, 1, 1, a);
	pRenderer->Set2DMode(false, 0, 0);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] 1 while the thumbnail of the last save is not written yet.
int CScriptObjectGame::NGPSaveThumbnailPending(IFunctionHandler *pH)
{
	return pH->EndFunction((m_pGame && !m_pGame->m_sNGPThumbFile.empty()) ? 1 : 0);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Autotest UI click. Queues one left click that CUISystem::Update
// feeds in as a real button press (this update) and release (next update),
// so the widget under the UI cursor gets LBUTTONDOWN -> LBUTTONUP -> CLICK.
// Position the cursor with UI:SetMouseXY(x, y) (800x600 virtual) first.
// Only takes effect while the UI system updates (menus, ShowMenu, overlays).
extern void NGP_UIInjectLeftClick();
int CScriptObjectGame::NGPUIClick(IFunctionHandler *pH)
{
	NGP_UIInjectLeftClick();
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Autotest UI wheel: queues `steps` mouse wheel steps (positive down,
// negative up) that CUISystem::Update feeds to OnInputEvent as wheel events.
// Usage: Game:NGPUIWheel(3)
extern void NGP_UIInjectWheel(int nSteps);
int CScriptObjectGame::NGPUIWheel(IFunctionHandler *pH)
{
	int nSteps = 0;
	if (pH->GetParamCount() >= 1)
		pH->GetParam(1, nSteps);
	NGP_UIInjectWheel(nSteps);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Mouse wheel steps the UI system got since the last call (+1 per step
// down, -1 per step up), cleared by the call. For pages drawn in a screen's
// OnUpdate, which no widget-bound wheel message reaches (LOAD_MENU_SPEC.md).
// Usage: local d = Game:NGPUITakeWheel()
extern int NGP_UITakeWheel();
int CScriptObjectGame::NGPUITakeWheel(IFunctionHandler *pH)
{
	return pH->EndFunction(NGP_UITakeWheel());
}

//////////////////////////////////////////////////////////////////////
// [NGP] Screen mode (NGPWindowMode.cpp): the size of the monitor the game
// window is on (Options > Video locks a borderless window to it) and the
// window itself (autotest).
// Usage: local info = Game:NGPGetScreenInfo()
//   info.w, info.h                  -- the monitor
//   info.wnd_x, wnd_y, wnd_w, wnd_h -- the window rectangle (absent before
//   info.wnd_popup                  -- 1: no caption    the window is known)
//   info.mouse                      -- 1 free (menu), 0 captured (play), -1 not decided
//                                      (NGPMouseCapture.cpp)
int CScriptObjectGame::NGPGetScreenInfo(IFunctionHandler *pH)
{
	int nWidth = 0, nHeight = 0;
	NGP_GetDesktopSize(&nWidth, &nHeight);
	_SmartScriptObject pInfo(m_pScriptSystem);
	pInfo->SetValue("w", nWidth);
	pInfo->SetValue("h", nHeight);
	int nX, nY, nW, nH;
	bool bPopup;
	if (NGP_GetWindowInfo(&nX, &nY, &nW, &nH, &bPopup))
	{
		pInfo->SetValue("wnd_x", nX);
		pInfo->SetValue("wnd_y", nY);
		pInfo->SetValue("wnd_w", nW);
		pInfo->SetValue("wnd_h", nH);
		pInfo->SetValue("wnd_popup", bPopup ? 1 : 0);
	}
	pInfo->SetValue("mouse", NGP_MouseCaptureState());
	return pH->EndFunction(*pInfo);
}

//////////////////////////////////////////////////////////////////////
// [NGP] NGPlus loading screen (NGPLoadingScreen.cpp, CRYGAME_DLL_SPEC 57,
// LOADING_SCREEN_SPEC.md).
// Game:NGPLoadingScreenStats() -> { active, preview, level, begins, vanilla,
//   ends, ticks, own_frames, overlay_frames, tex_loaded, tex_missing, perks,
//   tips, shown, shots, lost_waits, map, photo, marker }
// Game:NGPLoadingScreenPreview(level [, save [, progress]]) -> 1 / 0: the
//   screen over normal frames; Game:NGPLoadingScreenPreview() ends it.
// Game:NGPLoadingScreenShots(prefix, p1 [, p2 ...]) -> count: screenshots
//   <prefix>_<i>.tga of the next load's own frames at progress >= p_i.
int CScriptObjectGame::NGPLoadingScreenStats(IFunctionHandler *pH)
{
	return NGP_LoadingScriptStats(m_pGame, pH);
}

int CScriptObjectGame::NGPLoadingScreenPreview(IFunctionHandler *pH)
{
	return NGP_LoadingScriptPreview(m_pGame, pH);
}

int CScriptObjectGame::NGPLoadingScreenShots(IFunctionHandler *pH)
{
	return NGP_LoadingScriptShots(m_pGame, pH);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Set particle physics initial orientation offset (q0).
// q0 is a quaternion in the model's LOCAL frame. Each frame the engine
// builds the rendered orientation as `m_qrot = heading_basis * m_qspin`
// (CryPhysics/particleentity.cpp:138-143), where m_qspin starts at q0
// and integrates from PhysParams.w. The heading_basis aligns local +Y
// with the heading direction; setting q0 to a non-identity rotation
// re-orients the model relative to that basis.
//
// ThrownMachete uses this because machete_bind.cgf has its tip along
// local +X — without q0, particle physics flies the blade sideways
// since auto-orient would put local +Y forward. SetAngles can't fix it
// (engine recomputes m_qrot every frame). q0 is the only Lua-reachable
// hook into m_qspin, but stock CrySystem doesn't expose it via
// SetPhysicParams — so we expose it through CryGame.dll instead.
//
// Lua passes XYZ Euler angles in degrees (same convention as SetAngles).
// Usage: Game:NGPSetParticleQ0(entityId, ax_deg, ay_deg, az_deg)
// Returns: 1 on success, 0 on missing entity / no physics body.
int CScriptObjectGame::NGPSetParticleQ0(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 4)
		return pH->EndFunction(0);
	int entityId = 0;
	float ax = 0.0f, ay = 0.0f, az = 0.0f;
	pH->GetParam(1, entityId);
	pH->GetParam(2, ax);
	pH->GetParam(3, ay);
	pH->GetParam(4, az);

	if (!m_pSystem)
		return pH->EndFunction(0);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entityId);
	if (!pEnt)
		return pH->EndFunction(0);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys)
		return pH->EndFunction(0);

	Ang3 angRad(DEG2RAD(ax), DEG2RAD(ay), DEG2RAD(az));
	quaternionf q;
	q.SetRotationXYZ(angRad);

	pe_params_particle pp;
	pp.q0 = q;
	pPhys->SetParams(&pp);
	return pH->EndFunction(1);
}

// [NGP] Freeze a particle entity at a velocity-derived stuck orientation.
// Used by ThrownMachete on impact to lock the blade in a pose where the
// model's local +X (tip) points along the pre-impact velocity, with three
// post-alignment Euler offsets to fix any model-axis convention mismatch.
//
// Why a dedicated helper instead of separate Lua calls (NGPSetParticleQ0
// + EnablePhysics(0) + SetAngles): see THROWABLE_MACHETE_SPEC.md, the
// V2-orient-impact post-mortem. Six prior Lua-side approaches all had a
// race between physics integration ticks and entity transform sync —
// the stuck pose ended up at a random spin frame instead of the requested
// orientation. Doing q0 + wspin=0 + v=0 + gravity=0 atomically inside one
// SetParams sequence is the cleanest fix: m_qspin is reset to q, no further
// drift integrates, no velocity carries the entity off, no gravity tilts it.
//
// Two-stage quaternion build:
//   q_base  = align local +X with velocity direction (yaw + pitch from atan2).
//   q_off   = caller-supplied XYZ Euler offset, in MODEL space — applied
//             after alignment, so off_x rotates around tip axis (edge
//             orientation), off_y around model's perpendicular (vertical
//             tilt of tip), off_z around model's up (horizontal yaw of tip).
//   q_final = q_base * q_off (post-multiply = local-frame offset).
//
// Usage: Game:NGPFreezeStuckOrientation(entityId, vx, vy, vz, off_x, off_y, off_z)
// All angles in degrees. Returns 1 on success, 0 if entity / physics missing.
int CScriptObjectGame::NGPFreezeStuckOrientation(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 7)
		return pH->EndFunction(0);
	int entityId = 0;
	float vx = 0.0f, vy = 0.0f, vz = 0.0f;
	float offX = 0.0f, offY = 0.0f, offZ = 0.0f;
	pH->GetParam(1, entityId);
	pH->GetParam(2, vx);
	pH->GetParam(3, vy);
	pH->GetParam(4, vz);
	pH->GetParam(5, offX);
	pH->GetParam(6, offY);
	pH->GetParam(7, offZ);

	if (!m_pSystem)
		return pH->EndFunction(0);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entityId);
	if (!pEnt)
		return pH->EndFunction(0);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys)
		return pH->EndFunction(0);

	// Base alignment: yaw + pitch from the forward vector (no roll — that's
	// part of the user offset now).
	float horiz = sqrtf(vx * vx + vy * vy);
	float yawDeg = 0.0f, pitchDeg = 0.0f;
	if (horiz >= 0.001f || fabsf(vz) >= 0.001f) {
		yawDeg   = atan2f(vy, vx) * 57.29578f;
		pitchDeg = -atan2f(vz, horiz) * 57.29578f;
	}

	Ang3 baseRad(0.0f, DEG2RAD(pitchDeg), DEG2RAD(yawDeg));
	quaternionf qBase;
	qBase.SetRotationXYZ(baseRad);

	Ang3 offRad(DEG2RAD(offX), DEG2RAD(offY), DEG2RAD(offZ));
	quaternionf qOff;
	qOff.SetRotationXYZ(offRad);

	quaternionf q = qBase * qOff;

	// Atomic freeze: reset spin orientation to q, zero angular velocity so
	// integration doesn't drift away from q on subsequent ticks, zero linear
	// velocity and gravity so the entity stays in place. All in one SetParams
	// call so no physics tick can sneak between sub-steps.
	pe_params_particle pp;
	pp.q0       = q;
	pp.wspin    = Vec3(0, 0, 0);
	pp.velocity = 0.0f;
	pp.gravity  = Vec3(0, 0, 0);
	pp.waterGravity = Vec3(0, 0, 0);
	pPhys->SetParams(&pp);

	// Belt-and-braces: also nuke v/w via action. SetParams above sets initial
	// values, but if the engine has any cached integrated velocity, the action
	// overrides it.
	pe_action_set_velocity asv;
	asv.v = Vec3(0, 0, 0);
	asv.w = Vec3(0, 0, 0);
	pPhys->Action(&asv);

	return pH->EndFunction(1);
}

// [NGP] Freeze a particle entity at its CURRENT orientation, without rebuilding
// q0 from a velocity vector. Used for thrown machetes that have bounced off a
// hard surface and decelerated to rest - we want them to stay where they
// landed in whatever pose physics left them in (lying flat on ground, propped
// against a wall, etc.) rather than snap-orienting to a velocity-derived pose.
//
// Same atomic SetParams + Action sequence as NGPFreezeStuckOrientation but
// omits q0 and the q_off offsets. The current m_qspin (and therefore m_qrot
// with particle_no_path_alignment) is preserved.
//
// Usage: Game:NGPFreezeAtRest(entityId)
// Returns: 1 on success, 0 on missing entity / no physics body.
int CScriptObjectGame::NGPFreezeAtRest(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 1)
		return pH->EndFunction(0);
	int entityId = 0;
	pH->GetParam(1, entityId);

	if (!m_pSystem)
		return pH->EndFunction(0);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entityId);
	if (!pEnt)
		return pH->EndFunction(0);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys)
		return pH->EndFunction(0);

	pe_params_particle pp;
	pp.wspin    = Vec3(0, 0, 0);
	pp.velocity = 0.0f;
	pp.gravity  = Vec3(0, 0, 0);
	pp.waterGravity = Vec3(0, 0, 0);
	pPhys->SetParams(&pp);

	pe_action_set_velocity asv;
	asv.v = Vec3(0, 0, 0);
	asv.w = Vec3(0, 0, 0);
	pPhys->Action(&asv);

	return pH->EndFunction(1);
}

// [NGP] Returns the collider's part ID (partid[1] from coll_history_item) of
// the most recent particle collision on this entity. Vanilla
// GetParticleCollisionStatus exposes target_material, pos, normal, dir, and
// target but NOT partid - we need it to attach skeleton-tracked decals on
// NPCs the same way vanilla bullets do (Particle:CreateDecal with target_id +
// ipart routes the decal to that body part of the character mesh).
//
// CrySystem (where GetParticleCollisionStatus lives) is not rebuildable; we
// expose the missing field through CryGame instead. Caller still uses vanilla
// GetParticleCollisionStatus for the rest of the hit data.
//
// Usage: local ipart = Game:NGPGetParticleHitPart(self.id)
// Returns: partid[1] on success, -1 if entity / physics / no recent collision.
int CScriptObjectGame::NGPGetParticleHitPart(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 1)
		return pH->EndFunction(-1);
	int entityId = 0;
	pH->GetParam(1, entityId);

	if (!m_pSystem)
		return pH->EndFunction(-1);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entityId);
	if (!pEnt)
		return pH->EndFunction(-1);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys)
		return pH->EndFunction(-1);

	pe_status_collisions sc;
	coll_history_item hit;
	sc.pHistory = &hit;
	if (pPhys->GetStatus(&sc))
		return pH->EndFunction(hit.partid[1]);
	return pH->EndFunction(-1);
}

// [NGP] Returns the world-space position and orientation of a target's bone.
// Lua-side gets full quaternion (not just position via GetBonePos), so we
// can rebuild the bone's world transform each frame and have an attached
// projectile follow both translation AND rotation as the bone animates /
// ragdolls. Stock GetBoneDir only returns one axis vector — not enough.
//
// World matrix = char_world * bone_absolute. Char world is built from the
// target entity's pos + Euler angles (same convention as GetBonePos vanilla
// path, ScriptObjectEntity.cpp:3401). Bone absolute matrix is in object
// (character) coordinates per ICryAnimation.h:215.
//
// Usage: local t = Game:NGPGetBoneTransform(target.id, "Bip01 Head")
//        t.pos = {x,y,z}, t.quat = {x,y,z,w}
// Returns nil if target / character / bone missing.
int CScriptObjectGame::NGPGetBoneTransform(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 2)
		return pH->EndFunctionNull();
	int targetId = 0;
	const char *boneName = NULL;
	pH->GetParam(1, targetId);
	pH->GetParam(2, boneName);
	if (!m_pSystem || !boneName)
		return pH->EndFunctionNull();
	IEntity *pTarget = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)targetId);
	if (!pTarget)
		return pH->EndFunctionNull();
	IEntityCharacter *pIChar = pTarget->GetCharInterface();
	if (!pIChar)
		return pH->EndFunctionNull();
	ICryCharInstance *cmodel = pIChar->GetCharacter(0);
	if (!cmodel)
		return pH->EndFunctionNull();
	ICryBone *pBone = cmodel->GetBoneByName(boneName);
	if (!pBone)
		return pH->EndFunctionNull();

	// Vanilla GetBonePos pattern — pBone->GetAbsoluteMatrix() came back
	// identity (col-3 translation always 0) for all bones in our tests, so
	// the matrix path can't be used. Instead use GetBonePosition() + axes
	// (which DO reflect the current animated pose) and build the world
	// transform from those.
	Vec3 charPos = pTarget->GetPos();
	Vec3 charAng = pTarget->GetAngles();
	// [NGP] a third argument 1: the angles the character is drawn with, as
	// CPlayer::OnDraw places it (a living player's or AI's m_vCharacterAngles:
	// no look pitch; a dead one's yaw), not the entity's (a player's carry his
	// look pitch) (CRYGAME_DLL_SPEC section 90, suite big_grab_kick)
	if (pH->GetParamCount() >= 3)
	{
		int nDrawn = 0;
		pH->GetParam(3, nDrawn);
		CPlayer *pPlayer = NULL;
		if (nDrawn == 1 && pTarget->GetContainer()
			&& pTarget->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer) && pPlayer)
			charAng = pPlayer->IsAlive() ? pPlayer->m_vCharacterAngles : Vec3(0, 0, charAng.z);
	}
	Matrix44 charM = Matrix34::CreateRotationXYZ(Deg2Rad(charAng), charPos);
	charM = GetTransposed44(charM);  // vanilla convention — translation now in row 3

	// Bone position in char-local coords -> world.
	Vec3 bonePosLocal = pBone->GetBonePosition();
	Vec3 bonePos = charM.TransformPointOLD(bonePosLocal);

	// Bone axes in char-local coords. Transform vectors (no translation).
	Vec3 axLocal = pBone->GetBoneAxis('x');
	Vec3 ayLocal = pBone->GetBoneAxis('y');
	Vec3 azLocal = pBone->GetBoneAxis('z');

	// charM after transpose has rotation portion that transforms vectors
	// the same way as the original — we use UntransformVector (just the
	// 3x3 multiply, no translation) on the original (un-transposed) matrix.
	// Simpler: rebuild a 3x3 matrix from char Euler.
	Matrix33 charR;
	charR.SetRotationXYZ(Deg2Rad(charAng));
	Vec3 axWorld(
		charR(0,0)*axLocal.x + charR(0,1)*axLocal.y + charR(0,2)*axLocal.z,
		charR(1,0)*axLocal.x + charR(1,1)*axLocal.y + charR(1,2)*axLocal.z,
		charR(2,0)*axLocal.x + charR(2,1)*axLocal.y + charR(2,2)*axLocal.z);
	Vec3 ayWorld(
		charR(0,0)*ayLocal.x + charR(0,1)*ayLocal.y + charR(0,2)*ayLocal.z,
		charR(1,0)*ayLocal.x + charR(1,1)*ayLocal.y + charR(1,2)*ayLocal.z,
		charR(2,0)*ayLocal.x + charR(2,1)*ayLocal.y + charR(2,2)*ayLocal.z);
	Vec3 azWorld(
		charR(0,0)*azLocal.x + charR(0,1)*azLocal.y + charR(0,2)*azLocal.z,
		charR(1,0)*azLocal.x + charR(1,1)*azLocal.y + charR(1,2)*azLocal.z,
		charR(2,0)*azLocal.x + charR(2,1)*azLocal.y + charR(2,2)*azLocal.z);

	// Gram-Schmidt orthonormalize. Individual axis-normalize alone leaves
	// any small non-orthogonality from animation blending intact, which
	// drives `quaternionf q(rot33)` into a skewed (not just unit-off) quat.
	// The trailing unit-normalize on q masks the magnitude error but not
	// the skew, producing visible rotation jitter on the tracked machete.
	// Sequence: normalize ax; subtract its component from ay then normalize;
	// derive az = ax x ay so it's exactly orthogonal to both. Preserve the
	// original handedness via the sign of az . (ax x ay_orig).
	float lx = sqrtf(axWorld.x*axWorld.x + axWorld.y*axWorld.y + axWorld.z*axWorld.z);
	if (lx > 1e-6f) { axWorld.x/=lx; axWorld.y/=lx; axWorld.z/=lx; }

	float dotxy = axWorld.x*ayWorld.x + axWorld.y*ayWorld.y + axWorld.z*ayWorld.z;
	ayWorld.x -= dotxy*axWorld.x; ayWorld.y -= dotxy*axWorld.y; ayWorld.z -= dotxy*axWorld.z;
	float ly = sqrtf(ayWorld.x*ayWorld.x + ayWorld.y*ayWorld.y + ayWorld.z*ayWorld.z);
	if (ly > 1e-6f) { ayWorld.x/=ly; ayWorld.y/=ly; ayWorld.z/=ly; }

	Vec3 axCrossAy(
		axWorld.y*ayWorld.z - axWorld.z*ayWorld.y,
		axWorld.z*ayWorld.x - axWorld.x*ayWorld.z,
		axWorld.x*ayWorld.y - axWorld.y*ayWorld.x);
	float hand = axCrossAy.x*azWorld.x + axCrossAy.y*azWorld.y + axCrossAy.z*azWorld.z;
	if (hand < 0.0f) {
		azWorld.x = -axCrossAy.x; azWorld.y = -axCrossAy.y; azWorld.z = -axCrossAy.z;
	} else {
		azWorld = axCrossAy;
	}

	// Build orthonormal rotation matrix from axes (columns = axes).
	Matrix33 rot33;
	rot33(0, 0) = axWorld.x; rot33(0, 1) = ayWorld.x; rot33(0, 2) = azWorld.x;
	rot33(1, 0) = axWorld.y; rot33(1, 1) = ayWorld.y; rot33(1, 2) = azWorld.y;
	rot33(2, 0) = axWorld.z; rot33(2, 1) = ayWorld.z; rot33(2, 2) = azWorld.z;
	quaternionf q(rot33);

	// Final unit-normalize (handles slight non-orthogonality).
	float qmag = sqrtf(q.w * q.w + q.v.x * q.v.x + q.v.y * q.v.y + q.v.z * q.v.z);
	if (qmag > 1e-6f) {
		q.w   /= qmag;
		q.v.x /= qmag;
		q.v.y /= qmag;
		q.v.z /= qmag;
	}

	_SmartScriptObject pTable(m_pScriptSystem);
	_SmartScriptObject pPos(m_pScriptSystem), pQuat(m_pScriptSystem);
	pPos->SetValue("x", bonePos.x);
	pPos->SetValue("y", bonePos.y);
	pPos->SetValue("z", bonePos.z);
	pQuat->SetValue("x", q.v.x);
	pQuat->SetValue("y", q.v.y);
	pQuat->SetValue("z", q.v.z);
	pQuat->SetValue("w", q.w);
	pTable->SetValue("pos",  *pPos);
	pTable->SetValue("quat", *pQuat);
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Dismemberment: the submeshes of an entity's character 0 (NGPDismember.cpp,
// CRYGAME_DLL_SPEC section 59). Slot 0 is the entity's own model: it can be
// hidden and shown, not replaced or removed.
//
//   Game:NGPCharSubmesh(entId, file [, visible])        -> the slot it took (first free from 1), or nil
//   Game:NGPCharSubmeshRemove(entId, slot)              -> 1 / nil (slot 1..255)
//   Game:NGPCharSubmeshShow(entId, slot, visible)       -> 1 / nil (slot 0..255)
//   Game:NGPCharSubmeshes(entId) -> { n = slots, [1 + slot] = 1 visible / 0 hidden / -1 empty } or nil
//   Game:NGPCharBonePhys(entId, bone, lock, nocollide) -> bits: 1 joint locked, 2 part changed; nil: no ragdoll / no bone
//   Game:NGPCharBoneHit(entId, bone, on)                -> a living character's hitbox of the bone off (on nil) / back on (1):
//     1 done, 0 the bone has no part; nil: not living, no hit body / no bone
//   Game:NGPPreloadCharModel(file)                      -> 1 when the file is in the body cache (no reference taken), or nil
//   Game:NGPCharBleed(entId, bone, effect, rate, count, x, y, z, dx, dy, dz) -> emitter handle: effect's first process spawned
//     rate times a second (count particles) at (x, y, z) along (dx, dy, dz) in the bone's frame, metres; or nil
//   Game:NGPCharBleedStop(entId, handle)                -> 1 / nil (handle -1: every emitter of the character, always 1)
//   Game:NGPCharBonePart(entId, bone) -> { x, y, z, qx, qy, qz, qw, flags, jflags, jparent }: a corpse's part of the bone in world space,
//     its geometry flags, its joint's flags (-1 none) and parent body id (bone index, -1 root / none); nil if no ragdoll / part
//
// visible: 1 / nil (Lua booleans are 1 / nil). A file needs as many LODs as
// the entity's model (NGPDismember.h).
int CScriptObjectGame::NGPCharSubmesh(IFunctionHandler *pH)
{
	int entId = 0, nVisible = 0;
	const char *pszFile = NULL;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, pszFile))
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 3 && !pH->GetParam(3, nVisible))
		nVisible = 0;
	int nSlot = NGP_DismemberAdd(m_pSystem, entId, pszFile, nVisible != 0);
	if (nSlot < 1)
		return pH->EndFunctionNull();
	return pH->EndFunction(nSlot);
}

int CScriptObjectGame::NGPPreloadCharModel(IFunctionHandler *pH)
{
	const char *pszFile = NULL;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, pszFile))
		return pH->EndFunctionNull();
	if (!NGP_DismemberPreload(m_pSystem, pszFile))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPCharSubmeshRemove(IFunctionHandler *pH)
{
	int entId = 0, nSlot = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, nSlot) || nSlot < 1)
		return pH->EndFunctionNull();
	if (!NGP_DismemberRemove(m_pSystem, entId, (unsigned)nSlot))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPCharSubmeshShow(IFunctionHandler *pH)
{
	int entId = 0, nSlot = 0, nVisible = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, nSlot) || nSlot < 0)
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 3 && !pH->GetParam(3, nVisible))
		nVisible = 0;
	if (!NGP_DismemberShow(m_pSystem, entId, (unsigned)nSlot, nVisible != 0))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPCharSubmeshes(IFunctionHandler *pH)
{
	int entId = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, entId))
		return pH->EndFunctionNull();
	int n = NGP_DismemberCount(m_pSystem, entId);
	if (n < 0)
		return pH->EndFunctionNull();
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->SetValue("n", n);
	for (int i = 0; i < n; ++i)
		pTable->SetAt(i + 1, NGP_DismemberVisible(m_pSystem, entId, (unsigned)i));
	return pH->EndFunction(*pTable);
}

int CScriptObjectGame::NGPCharBonePhys(IFunctionHandler *pH)
{
	int entId = 0, nLock = 0, nNoCollide = 0;
	const char *pszBone = NULL;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, pszBone))
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 3 && !pH->GetParam(3, nLock))
		nLock = 0;
	if (pH->GetParamCount() >= 4 && !pH->GetParam(4, nNoCollide))
		nNoCollide = 0;
	int n = NGP_DismemberBonePhys(m_pSystem, entId, pszBone, nLock != 0, nNoCollide != 0);
	if (n < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(n);
}

int CScriptObjectGame::NGPCharBoneHit(IFunctionHandler *pH)
{
	int entId = 0, nOn = 0;
	const char *pszBone = NULL;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, pszBone))
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 3 && !pH->GetParam(3, nOn))
		nOn = 0;
	int n = NGP_DismemberBoneHit(m_pSystem, entId, pszBone, nOn != 0);
	if (n < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(n);
}

int CScriptObjectGame::NGPCharBleed(IFunctionHandler *pH)
{
	int entId = 0, nCount = 1;
	const char *pszBone = NULL, *pszEffect = NULL;
	float fRate = 0.0f, v[6] = { 0, 0, 0, 0, 0, 1 };
	if (pH->GetParamCount() < 11 || !pH->GetParam(1, entId) || !pH->GetParam(2, pszBone) || !pH->GetParam(3, pszEffect)
		|| !pH->GetParam(4, fRate) || !pH->GetParam(5, nCount))
		return pH->EndFunctionNull();
	for (int i = 0; i < 6; i++)
		if (!pH->GetParam(6 + i, v[i]))
			return pH->EndFunctionNull();
	int nHandle = NGP_DismemberBleed(m_pSystem, entId, pszBone, pszEffect, fRate, nCount, v, v + 3);
	if (nHandle < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(nHandle);
}

// Game:NGPEntityBleed(entId, slot, effect, rate, count, x, y, z, dx, dy, dz)
// -> slot: a severed piece bleeds from its stump (NGP_DismemberEntityBleed);
// Entity:DeleteParticleEmitter(slot) stops it.
int CScriptObjectGame::NGPEntityBleed(IFunctionHandler *pH)
{
	int entId = 0, nSlot = 0, nCount = 1;
	const char *pszEffect = NULL;
	float fRate = 0.0f, v[6] = { 0, 0, 0, 0, 0, 1 };
	if (pH->GetParamCount() < 11 || !pH->GetParam(1, entId) || !pH->GetParam(2, nSlot) || !pH->GetParam(3, pszEffect)
		|| !pH->GetParam(4, fRate) || !pH->GetParam(5, nCount))
		return pH->EndFunctionNull();
	for (int i = 0; i < 6; i++)
		if (!pH->GetParam(6 + i, v[i]))
			return pH->EndFunctionNull();
	int n = NGP_DismemberEntityBleed(m_pSystem, entId, nSlot, pszEffect, fRate, nCount, v, v + 3);
	if (n < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(n);
}

// [NGP] Death animations: muscle tone of a corpse's ragdoll (NGPDeathTone.cpp,
// CRYGAME_DLL_SPEC section 64, DEATH_ANIMS_SPEC.md).
//
//   Game:NGPRagdollTone(entId, ks, kd) -> joints set: the angular spring of every joint but the root
//     (ks stiffness, kd damping; 0, 0.2 is the ragdoll KillCharacter makes); nil when no ragdoll
int CScriptObjectGame::NGPRagdollTone(IFunctionHandler *pH)
{
	int entId = 0;
	float fKs = 0.0f, fKd = 0.2f;
	if (pH->GetParamCount() < 3 || !pH->GetParam(1, entId) || !pH->GetParam(2, fKs) || !pH->GetParam(3, fKd))
		return pH->EndFunctionNull();
	int n = NGP_RagdollTone(m_pSystem, entId, fKs, fKd);
	if (n < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(n);
}

//   Game:NGPRagdollPush(entId, bone, x, y, z) -> 1: the impulse (kg m/s, world) on the ragdoll part of the bone;
//     0 when the bone has no part; nil when no ragdoll / no such bone
int CScriptObjectGame::NGPRagdollPush(IFunctionHandler *pH)
{
	int entId = 0;
	const char *pszBone = NULL;
	float v[3] = { 0, 0, 0 };
	if (pH->GetParamCount() < 5 || !pH->GetParam(1, entId) || !pH->GetParam(2, pszBone))
		return pH->EndFunctionNull();
	for (int i = 0; i < 3; i++)
		if (!pH->GetParam(3 + i, v[i]))
			return pH->EndFunctionNull();
	int n = NGP_RagdollPush(m_pSystem, entId, pszBone, v);
	if (n < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(n);
}

int CScriptObjectGame::NGPCharBleedStop(IFunctionHandler *pH)
{
	int entId = 0, nHandle = -1;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, nHandle))
		return pH->EndFunctionNull();
	if (!NGP_DismemberBleedStop(m_pSystem, entId, nHandle))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPCharBonePart(IFunctionHandler *pH)
{
	int entId = 0;
	const char *pszBone = NULL;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, pszBone))
		return pH->EndFunctionNull();
	SNGPDismemberBone bone;
	if (!NGP_DismemberBonePart(m_pSystem, entId, pszBone, &bone))
		return pH->EndFunctionNull();
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->SetValue("x", bone.fPos[0]);
	pTable->SetValue("y", bone.fPos[1]);
	pTable->SetValue("z", bone.fPos[2]);
	pTable->SetValue("qx", bone.fQ[0]);	// [NGP] the part's orientation (a severed piece, DISMEMBER_SPEC)
	pTable->SetValue("qy", bone.fQ[1]);
	pTable->SetValue("qz", bone.fQ[2]);
	pTable->SetValue("qw", bone.fQ[3]);
	pTable->SetValue("flags", (int)bone.nFlags);
	pTable->SetValue("jflags", bone.nJointFlags);
	pTable->SetValue("jparent", bone.nJointParent);
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Burnt ground under destroyed vehicles' wrecks (NGPScorch.cpp,
// CRYGAME_DLL_SPEC, SCORCH_SPEC): terrain-hugging marks drawn through the
// 3D engine's render callback with a per-mark opacity.
//
//   Game:NGPScorchFootprint(entId) -> { cx, cy, ax, ay, hl, hw, zmin, ground, water, indoor } or nil:
//     the entity's box on the ground along its forward; water is nil when there is none, indoor 1 / nil
//   Game:NGPScorchCreate({ cx, cy, ax, ay, hl, hw, lift, shader [, water, water_clear, water_fade] })
//     -> { id, verts, tris, minx, miny, minz, maxx, maxy, maxz } or { error }; opacity 0
//   Game:NGPScorchAlpha(id, alpha)  -> 1 / nil
//   Game:NGPScorchRemove(id)        -> 1 / nil
//   Game:NGPScorchClear()           -> marks removed
//   Game:NGPScorchBurn(id, { core, remove_h }) -> { points, removed } or nil: burns the ground under the
//     mark until the level or its heightmap loads again (the heightmap points within core flagged burned out:
//     the detail grass leaves them; the level's vegetation within core, up to remove_h tall and not AI cover,
//     taken away)
//   Game:NGPScorchInfo(id)          -> { alpha, verts, tris, submitted, points, removed } or nil
//     (submitted: frames drawn; points / removed: its burn)
//   Game:NGPScorchInfo(id, x, y)    -> the same + burned = 1 / nil, the 3D engine's flag of point x, y
//   Game:NGPScorchInfo([nil, x, y]) -> { marks, callbacks, submitted, level_loads, veg_dirty [, burned] }
//     (render callbacks run, marks drawn, level loads seen, 1 / nil: vegetation of this level burnt)
//////////////////////////////////////////////////////////////////////

int CScriptObjectGame::NGPScorchFootprint(IFunctionHandler *pH)
{
	int entId = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, entId))
		return pH->EndFunctionNull();
	SNGPScorchFoot f;
	if (!NGP_ScorchFootprint(m_pSystem, entId, f))
		return pH->EndFunctionNull();
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->SetValue("cx", f.cx);
	pTable->SetValue("cy", f.cy);
	pTable->SetValue("ax", f.ax);
	pTable->SetValue("ay", f.ay);
	pTable->SetValue("hl", f.hl);
	pTable->SetValue("hw", f.hw);
	pTable->SetValue("zmin", f.zmin);
	pTable->SetValue("ground", f.ground);
	if (f.water > WATER_LEVEL_UNKNOWN + 1)
		pTable->SetValue("water", f.water);
	if (f.bIndoor)
		pTable->SetValue("indoor", 1);
	return pH->EndFunction(*pTable);
}

int CScriptObjectGame::NGPScorchCreate(IFunctionHandler *pH)
{
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, *pCfg))
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	SNGPScorchDesc d;
	memset(&d, 0, sizeof(d));
	d.fWaterLevel = (float)WATER_LEVEL_UNKNOWN;
	const char *pszShader = NULL;
	if (!pCfg->GetValue("cx", d.cx) || !pCfg->GetValue("cy", d.cy) || !pCfg->GetValue("ax", d.ax) || !pCfg->GetValue("ay", d.ay)
		|| !pCfg->GetValue("hl", d.hl) || !pCfg->GetValue("hw", d.hw) || !pCfg->GetValue("shader", pszShader) || !pszShader)
	{
		pRes->SetValue("error", "cfg lacks cx, cy, ax, ay, hl, hw or shader");
		return pH->EndFunction(*pRes);
	}
	d.pszShader = pszShader;
	pCfg->GetValue("lift", d.fLift);
	if (pCfg->GetValue("water", d.fWaterLevel))
	{
		pCfg->GetValue("water_clear", d.fWaterClear);
		pCfg->GetValue("water_fade", d.fWaterFade);
	}
	SNGPScorchMade made;
	NGP_ScorchCreate(m_pSystem, d, made);
	if (!made.nId)
	{
		pRes->SetValue("error", made.pszError ? made.pszError : "failed");
		return pH->EndFunction(*pRes);
	}
	pRes->SetValue("id", made.nId);
	pRes->SetValue("verts", made.nVerts);
	pRes->SetValue("tris", made.nTris);
	pRes->SetValue("minx", made.fMin[0]);
	pRes->SetValue("miny", made.fMin[1]);
	pRes->SetValue("minz", made.fMin[2]);
	pRes->SetValue("maxx", made.fMax[0]);
	pRes->SetValue("maxy", made.fMax[1]);
	pRes->SetValue("maxz", made.fMax[2]);
	return pH->EndFunction(*pRes);
}

int CScriptObjectGame::NGPScorchAlpha(IFunctionHandler *pH)
{
	int nId = 0;
	float fAlpha = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, nId) || !pH->GetParam(2, fAlpha))
		return pH->EndFunctionNull();
	if (!NGP_ScorchAlpha(nId, fAlpha))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPScorchRemove(IFunctionHandler *pH)
{
	int nId = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, nId))
		return pH->EndFunctionNull();
	if (!NGP_ScorchRemove(m_pSystem, nId))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPScorchClear(IFunctionHandler *pH)
{
	return pH->EndFunction(NGP_ScorchClear(m_pSystem));
}

int CScriptObjectGame::NGPScorchBurn(IFunctionHandler *pH)
{
	int nId = 0;
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, nId) || !pH->GetParam(2, *pCfg))
		return pH->EndFunctionNull();
	SNGPScorchBurn b;
	memset(&b, 0, sizeof(b));
	pCfg->GetValue("core", b.fCore);
	pCfg->GetValue("remove_h", b.fRemoveH);
	SNGPScorchBurnt out;
	if (!NGP_ScorchBurn(m_pSystem, nId, b, out))
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("points", out.nPoints);
	pRes->SetValue("removed", out.nRemoved);
	return pH->EndFunction(*pRes);
}

int CScriptObjectGame::NGPScorchInfo(IFunctionHandler *pH)
{
	_SmartScriptObject pTable(m_pScriptSystem);
	int nId = 0;
	if (pH->GetParamCount() >= 1 && pH->GetParam(1, nId))
	{
		float fAlpha = 0;
		int nVerts = 0, nTris = 0, nSubmitted = 0;
		SNGPScorchBurnt burnt;
		if (!NGP_ScorchInfo(nId, fAlpha, nVerts, nTris, nSubmitted, burnt))
			return pH->EndFunctionNull();
		pTable->SetValue("alpha", fAlpha);
		pTable->SetValue("verts", nVerts);
		pTable->SetValue("tris", nTris);
		pTable->SetValue("submitted", nSubmitted);
		pTable->SetValue("points", burnt.nPoints);
		pTable->SetValue("removed", burnt.nRemoved);
		int x = 0, y = 0;
		if (pH->GetParamCount() >= 3 && pH->GetParam(2, x) && pH->GetParam(3, y) && NGP_ScorchIsBurnedOut(m_pSystem, x, y))
			pTable->SetValue("burned", 1);
		return pH->EndFunction(*pTable);
	}
	int nMarks = 0, nCallbacks = 0, nSubmitted = 0, nLevelLoads = 0;
	NGP_ScorchStats(nMarks, nCallbacks, nSubmitted, nLevelLoads);
	pTable->SetValue("marks", nMarks);
	pTable->SetValue("callbacks", nCallbacks);
	pTable->SetValue("submitted", nSubmitted);
	pTable->SetValue("level_loads", nLevelLoads);
	if (NGP_ScorchVegDirty(m_pSystem))
		pTable->SetValue("veg_dirty", 1);
	int x = 0, y = 0;
	if (pH->GetParamCount() >= 3 && pH->GetParam(2, x) && pH->GetParam(3, y) && NGP_ScorchIsBurnedOut(m_pSystem, x, y))
		pTable->SetValue("burned", 1);
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Blood pools and splats drawn by NGPlus (NGPBloodPool.cpp,
// CRYGAME_DLL_SPEC, BLOOD_POOLS_SPEC): an NGPBloodPool entity gets a
// container that draws a mesh cut from the surfaces where its centre ray
// hit with the mod shader.
//
//   Game:NGPBloodPoolCreate(entId, { x, y, z, dx, dy, dz, width, angle, probe, up, down, min_up, min_face, lift,
//       grow_time, age, sun_probe, draw, texture, shader })
//     -> { verts, tris, x, y, z, nx, ny, nz, sun [, indoor] } or { error }, both with
//     { terrain_tris, objects, object_tris, skipped, facing, outside [, full] [, terrain] }: the centre ray from
//     x, y, z along dx, dy, dz (straight down by default); the entity moves to where it hit; opacity 1, growing
//     over grow_time
//   Game:NGPBloodRibbonCreate(entId, desc + { strip = { lx, ly, rx, ry, along, ... }, v0, dv [, frame] })
//     -> as NGPBloodPoolCreate: a section of a dragged body's ribbon trail (BODY_BLOOD_SPEC "The ribbon"),
//     the surfaces under the centre ray's plane cut to the strip's quads, each vertex's place in its colour,
//     the section's start and length on the texture in the custom data; { error = "bad strip" } for a strip
//     of fewer than 2 or more than NGP_RIBBON_MAX_CROSS cross-sections or with a value out of range.
//     frame = { ox, oy, oz, ux, uy, uz, vx, vy, vz }: the strip's x, y along u, v from o, the columns and
//     the lift along u x v (a severed piece's smear on a wall or any surface, BODY_BLOOD_SPEC "Piece
//     smears"); { error = "bad frame" } for other than 9 numbers, axes not of length 1 or not at right angles
//     fade_in, fade_out: the shares of the section over which its start / end fade (a smear run's ends)
//   Game:NGPBloodRibbonFade(entId, fade_in, fade_out) -> 1 / nil: those set after the section was laid
//   Game:NGPBloodPoolAlpha(entId, alpha) -> 1 / nil
//   Game:NGPBloodPoolInfo(entId) -> { alpha, grow, verts, tris, submitted, sun, lamp, ambient } or nil
//     (submitted: frames drawn)
//   Game:NGPBloodPoolInfo() -> { pools, submitted } (containers alive, pools drawn over all frames)
//////////////////////////////////////////////////////////////////////

int CScriptObjectGame::NGPBloodPoolCreate(IFunctionHandler *pH)
{
	return NGPBloodPoolCreateWith(pH, false);
}

int CScriptObjectGame::NGPBloodRibbonCreate(IFunctionHandler *pH)
{
	return NGPBloodPoolCreateWith(pH, true);
}

int CScriptObjectGame::NGPBloodPoolCreateWith(IFunctionHandler *pH, bool bRibbon)
{
	int entId = 0;
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, *pCfg))
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	SNGPBloodPoolDesc d;
	memset(&d, 0, sizeof(d));
	const char *pszShader = NULL;
	if (!pCfg->GetValue("x", d.x) || !pCfg->GetValue("y", d.y) || !pCfg->GetValue("z", d.z)
		|| !pCfg->GetValue("width", d.fWidth) || !pCfg->GetValue("shader", pszShader) || !pszShader)
	{
		pRes->SetValue("error", "desc lacks x, y, z, width or shader");
		return pH->EndFunction(*pRes);
	}
	d.pszShader = pszShader;
	d.dz = -1;
	d.fProbe = 4;
	d.fUp = 0.25f;
	d.fDown = 0.25f;
	d.fMinUp = 0.6f;
	d.fMinFace = 0.6f;
	d.fLift = 0.01f;
	pCfg->GetValue("dx", d.dx);
	pCfg->GetValue("dy", d.dy);
	pCfg->GetValue("dz", d.dz);
	pCfg->GetValue("angle", d.fAngle);
	pCfg->GetValue("probe", d.fProbe);
	pCfg->GetValue("up", d.fUp);
	pCfg->GetValue("down", d.fDown);
	pCfg->GetValue("depth_grow", d.fDepthGrow);
	if (!(d.fDepthGrow >= 0 && d.fDepthGrow < 2))
		d.fDepthGrow = 0;
	pCfg->GetValue("min_up", d.fMinUp);
	pCfg->GetValue("min_face", d.fMinFace);
	pCfg->GetValue("lift", d.fLift);
	// a vanilla decal's texture (System:LoadTexture: a texture id with a
	// cookie, as GetProjectedBloodPos reads GoreDecals)
	int nCookie = 0;
	pCfg->GetUDValue("texture", d.nTexture, nCookie);
	pCfg->GetValue("grow_time", d.fGrowTime);
	// [NGP] a pool laid again from a save: how old it was (its clock starts that long ago)
	pCfg->GetValue("age", d.fAge);
	if (!(d.fAge >= 0 && d.fAge < 1.0e7f))
		d.fAge = 0;
	pCfg->GetValue("sun_probe", d.fSunProbe);
	// a pool that flows (BLOOD_POOLS_SPEC "Flow"): downhill on a slope, its
	// drips over an edge
	pCfg->GetValue("flow", d.nFlow);
	pCfg->GetValue("wall_shader", d.pszWallShader);
	pCfg->GetValue("flow_min_slope", d.fFlowMinSlope);
	pCfg->GetValue("flow_stretch", d.fFlowStretch);
	pCfg->GetValue("flow_spread", d.fFlowSpread);
	pCfg->GetValue("flow_spread_max", d.fFlowSpreadMax);
	pCfg->GetValue("edge_u", d.fEdgeU);
	pCfg->GetValue("edge_arrival", d.fEdgeArrival);
	pCfg->GetValue("stream_max", d.fStreamMax);
	pCfg->GetValue("stream_speed", d.fStreamSpeed);
	pCfg->GetValue("stream_delay", d.fStreamDelay);
	pCfg->GetValue("stream_start", d.fStreamStart);
	pCfg->GetValue("stream_ref", d.fStreamRef);
	pCfg->GetValue("stream_variants", d.nStreamVariants);
	pCfg->GetValue("stream_pick", d.fStreamPick);
	if (!(d.nStreamVariants >= 1 && d.nStreamVariants <= 64))
		d.nStreamVariants = 1;
	if (!(d.fStreamPick >= 0 && d.fStreamPick < 1))
		d.fStreamPick = 0;
	if (!(d.fStreamRef >= 0 && d.fStreamRef < 100))
		d.fStreamRef = 0;
	pCfg->GetValue("drip_depth", d.fDripDepth);
	pCfg->GetValue("drip_wall_face", d.fDripWallFace);
	pCfg->GetValue("drip_speed", d.fDripSpeed);
	pCfg->GetValue("drip_delay", d.fDripDelay);
	if (!(d.fFlowStretch >= 0 && d.fFlowStretch < 5) || !(d.fStreamMax >= 0 && d.fStreamMax < 10)
		|| !(d.fDripDepth >= 0 && d.fDripDepth < 10) || !(d.fDripWallFace >= 0 && d.fDripWallFace < 1)
		|| !(d.fFlowSpread >= 0 && d.fFlowSpread < 5) || !(d.fFlowSpreadMax >= 0 && d.fFlowSpreadMax < 1)
		|| !(d.fEdgeU > 0.5f && d.fEdgeU <= 1) || !(d.fEdgeArrival >= 0 && d.fEdgeArrival <= 1)
		|| !(d.fFlowMinSlope >= 0 && d.fFlowMinSlope <= 1) || !(d.fStreamSpeed >= 0 && d.fStreamSpeed < 10)
		|| !(d.fDripSpeed >= 0 && d.fDripSpeed < 10) || !(d.fStreamDelay >= 0 && d.fStreamDelay < 100)
		|| !(d.fDripDelay >= 0 && d.fDripDelay < 100) || !(d.fStreamStart >= 0 && d.fStreamStart < 1))
		d.nFlow = 0;
	d.nDraw = 3;
	pCfg->GetValue("draw", d.nDraw);
	if (d.nDraw < 1 || d.nDraw > 3)
		d.nDraw = 3;
	// [NGP] a ribbon section (BloodRibbon.lua): its strip, 5 numbers a
	// cross-section, and its place on the texture; NGP_BloodPoolCreate checks them
	if (bRibbon)
	{
		_SmartScriptObject pStrip(m_pScriptSystem, true);
		int nNums = 0;
		if (pCfg->GetValue("strip", *pStrip))
		{
			while (nNums < NGP_RIBBON_MAX_CROSS * 5 && pStrip->GetAt(nNums + 1, d.afStrip[nNums]))
				nNums++;
			float fMore = 0;
			if (nNums == NGP_RIBBON_MAX_CROSS * 5 && pStrip->GetAt(nNums + 1, fMore))
				nNums = -1;
		}
		if (nNums < 10 || (nNums / 5) * 5 != nNums)
		{
			pRes->SetValue("error", "bad strip");
			return pH->EndFunction(*pRes);
		}
		d.nStrip = nNums / 5;
		pCfg->GetValue("v0", d.fStripV0);
		pCfg->GetValue("dv", d.fStripDV);
		// [NGP] the ends of a severed piece's smear run fade (shares of the section)
		pCfg->GetValue("fade_in", d.fFadeIn);
		pCfg->GetValue("fade_out", d.fFadeOut);
		// [NGP] a severed piece's smear (BODY_BLOOD_SPEC.md "Piece smears"):
		// the strip in a plane frame, 9 numbers (origin, u, v)
		_SmartScriptObject pFrame(m_pScriptSystem, true);
		if (pCfg->GetValue("frame", *pFrame))
		{
			int nF = 0;
			while (nF < 9 && pFrame->GetAt(nF + 1, d.afFrame[nF]))
				nF++;
			float fMore = 0;
			if (nF != 9 || pFrame->GetAt(10, fMore))
			{
				pRes->SetValue("error", "bad frame");
				return pH->EndFunction(*pRes);
			}
			d.nFrame = 1;
		}
	}
	SNGPBloodPoolMade made;
	NGP_BloodPoolCreate(m_pSystem, entId, d, made);
	// where the mesh came from and what was left out, made or not (the
	// debug log)
	pRes->SetValue("terrain_tris", made.nTerrainTris);
	pRes->SetValue("objects", made.nObjects);
	pRes->SetValue("object_tris", made.nObjectTris);
	pRes->SetValue("skipped", made.nSkipped);
	pRes->SetValue("facing", made.nFacing);
	pRes->SetValue("outside", made.nOutside);
	if (made.bFull)
		pRes->SetValue("full", 1);
	if (made.bCentreTerrain)
		pRes->SetValue("terrain", 1);
	// the geometry (the debug log): raw normal, frame, box
	pRes->SetValue("rnx", made.fRawNormal[0]);
	pRes->SetValue("rny", made.fRawNormal[1]);
	pRes->SetValue("rnz", made.fRawNormal[2]);
	pRes->SetValue("tx", made.fT[0]);
	pRes->SetValue("ty", made.fT[1]);
	pRes->SetValue("tz", made.fT[2]);
	pRes->SetValue("bx", made.fB[0]);
	pRes->SetValue("by", made.fB[1]);
	pRes->SetValue("bz", made.fB[2]);
	pRes->SetValue("minx", made.fBoxMin[0]);
	pRes->SetValue("miny", made.fBoxMin[1]);
	pRes->SetValue("minz", made.fBoxMin[2]);
	pRes->SetValue("maxx", made.fBoxMax[0]);
	pRes->SetValue("maxy", made.fBoxMax[1]);
	pRes->SetValue("maxz", made.fBoxMax[2]);
	if (made.bFixedNormal)
		pRes->SetValue("fixed_normal", 1);
	if (made.bFixedFrame)
		pRes->SetValue("fixed_frame", 1);
	pRes->SetValue("bad", made.nBadVerts);
	// a flowing pool's slope, stretch, downhill head start, stream at most
	// and its scale, wall triangles
	pRes->SetValue("slope", made.fSlope);
	pRes->SetValue("stretch", made.fStretch);
	pRes->SetValue("spread", made.fSpread);
	pRes->SetValue("stream_max", made.fStreamMax);
	pRes->SetValue("stream_scale", made.fStreamScale);
	pRes->SetValue("stream_pick", made.nStreamPick);
	pRes->SetValue("wall_tris", made.nWallTris);
	if (!made.bMade)
	{
		pRes->SetValue("error", made.pszError ? made.pszError : "failed");
		return pH->EndFunction(*pRes);
	}
	pRes->SetValue("verts", made.nVerts);
	pRes->SetValue("tris", made.nTris);
	pRes->SetValue("x", made.fCentre[0]);
	pRes->SetValue("y", made.fCentre[1]);
	pRes->SetValue("z", made.fCentre[2]);
	pRes->SetValue("nx", made.fNormal[0]);
	pRes->SetValue("ny", made.fNormal[1]);
	pRes->SetValue("nz", made.fNormal[2]);
	pRes->SetValue("sun", made.fSun);
	if (made.bIndoor)
		pRes->SetValue("indoor", 1);
	return pH->EndFunction(*pRes);
}

// [NGP] Game:NGPBloodRibbonFade(entId, fade_in, fade_out) -> 1 / nil: the
// fade of a ribbon section's start and end (shares of it, 0 .. 1), set after
// it was laid (a severed piece's smear run ended, BODY_BLOOD_SPEC.md "Piece
// smears").
int CScriptObjectGame::NGPBloodRibbonFade(IFunctionHandler *pH)
{
	int entId = 0;
	float fIn = 0, fOut = 0;
	if (pH->GetParamCount() < 3 || !pH->GetParam(1, entId) || !pH->GetParam(2, fIn) || !pH->GetParam(3, fOut))
		return pH->EndFunctionNull();
	if (!NGP_BloodRibbonFade(m_pSystem, entId, fIn, fOut))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPBloodPoolAlpha(IFunctionHandler *pH)
{
	int entId = 0;
	float fAlpha = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, fAlpha))
		return pH->EndFunctionNull();
	if (!NGP_BloodPoolAlpha(m_pSystem, entId, fAlpha))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

// [NGP] Is `pszPart` (lower case) inside `pszText`, whatever its case?
static bool NGP_HasPartNoCase(const char *pszText, const char *pszPart)
{
	if (!pszText || !pszPart || !*pszPart)
		return false;
	for (const char *p = pszText; *p; p++)
	{
		const char *a = p, *b = pszPart;
		while (*a && *b && tolower((unsigned char)*a) == *b)
		{
			a++;
			b++;
		}
		if (!*b)
			return true;
	}
	return false;
}

//////////////////////////////////////////////////////////////////////
// [NGP] Usage: local r = Game:NGPSetupBloodSpray(cfg)
//   cfg: shader (the blood spray's sprite shader), texture (a part of the
//        texture name its particles draw with, lower case), effects =
//        { names of the particle effects }
//   The particle libraries load with every level and give no process a
//   shader (partman.cpp: params.pShader = 0), so CSprite::Render draws the
//   default particle shader (ParticleLight). This gives the shader to every
//   process of the effects whose texture names `texture`, so the blood a
//   hit throws is drawn as the stains are (BLOOD_POOLS_SPEC "Hit spray"),
//   and the blend type None: a sprite's render object carries the state of
//   its blend type (CObjManager::AddPolygonToRenderer), which replaces the
//   blend of every pass of its shader (EF_DrawGeneralPasses), so an alpha
//   based sprite drew the multiply body and the added gloss as opaque
//   squares, the gloss's black; None leaves the render object no state and
//   the shader's passes their own (the vertex colour is the same as alpha
//   based: CSpriteManager::SpawnParticle sets no colour flags for either).
//   r: set = processes given it now, ready = processes that have it,
//   missing = effects not found; or error
int CScriptObjectGame::NGPSetupBloodSpray(IFunctionHandler *pH)
{
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, *pCfg) || !m_p3DEngine || !m_pRenderer)
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	const char *pszShader = NULL, *pszTex = NULL;
	_SmartScriptObject pEffects(m_pScriptSystem, true);
	if (!pCfg->GetValue("shader", pszShader) || !pszShader || !pCfg->GetValue("texture", pszTex) || !pszTex
		|| !pCfg->GetValue("effects", *pEffects))
	{
		pRes->SetValue("error", "cfg lacks shader, texture or effects");
		return pH->EndFunction(*pRes);
	}
	IShader *pSh = m_pRenderer->EF_LoadShader(pszShader, eSH_World, EF_SYSTEM);
	if (!pSh || (pSh->GetFlags() & EF_NOTFOUND))
	{
		pRes->SetValue("error", "shader not found");
		return pH->EndFunction(*pRes);
	}
	int nSet = 0, nReady = 0, nMissing = 0;
	for (int i = 1; ; i++)
	{
		const char *pszName = NULL;
		if (!pEffects->GetAt(i, pszName) || !pszName)
			break;
		IParticleEffect *pEffect = m_p3DEngine->FindParticleEffect(pszName);
		if (!pEffect)
		{
			nMissing++;
			continue;
		}
		for (int p = 0; p < IParticleEffect::NUM_PARTICLE_PROCESSES; p++)
		{
			if (!NGP_HasPartNoCase(pEffect->GetTexture(p), pszTex))
				continue;
			ParticleParams &pp = pEffect->GetParticleParams(p);
			if (pp.pShader != pSh || pp.eBlendType != ParticleBlendType_None)
			{
				pp.pShader = pSh;
				pp.eBlendType = ParticleBlendType_None;
				nSet++;
			}
			nReady++;
		}
	}
	pRes->SetValue("set", nSet);
	pRes->SetValue("ready", nReady);
	pRes->SetValue("missing", nMissing);
	return pH->EndFunction(*pRes);
}

int CScriptObjectGame::NGPBloodPoolInfo(IFunctionHandler *pH)
{
	_SmartScriptObject pTable(m_pScriptSystem);
	int entId = 0;
	if (pH->GetParamCount() >= 1 && pH->GetParam(1, entId))
	{
		float fAlpha = 0, fGrow = 0, fSun = 0, fLamp = 0, fAmbient = 0;
		int nVerts = 0, nTris = 0, nSubmitted = 0, nSubmittedCb = 0;
		if (!NGP_BloodPoolInfo(m_pSystem, entId, fAlpha, fGrow, nVerts, nTris, nSubmitted, fSun, fLamp, fAmbient,
			nSubmittedCb))
			return pH->EndFunctionNull();
		pTable->SetValue("alpha", fAlpha);
		pTable->SetValue("grow", fGrow);
		pTable->SetValue("verts", nVerts);
		pTable->SetValue("tris", nTris);
		pTable->SetValue("submitted", nSubmitted);
		pTable->SetValue("sun", fSun);
		pTable->SetValue("lamp", fLamp);
		pTable->SetValue("ambient", fAmbient);
		pTable->SetValue("submitted_cb", nSubmittedCb);
		return pH->EndFunction(*pTable);
	}
	int nPools = 0, nSubmitted = 0;
	NGP_BloodPoolStats(nPools, nSubmitted);
	pTable->SetValue("pools", nPools);
	pTable->SetValue("submitted", nSubmitted);
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Flat tyres that turn (NGPFlatTyre.cpp, CRYGAME_DLL_SPEC section
// 119, TYRES_SPEC "The look"): a punctured wheel drawn by the wheel's
// "cloth" model in a slot of its own, which takes the real wheel slot's place
// and the flat shape for the turned wheel every frame.
//
//   Game:NGPFlatTyre(vehicleId, wheelSlot, slot, share, tread_min, rim_rubber, top_collapse, spread, bulge
//       [, wheel, ground_rate, load_rate])
//     -> 1, or why not (a string): wheelSlot is the wheel's own slot (the physics' part id), wheel its index
//     among the physics' wheels (its ground contact; -1 or none: always squashed along the car's down),
//     ground_rate / load_rate (1/s) how fast the shape follows a new ground and goes round off it, slot the one its
//     model is loaded into, share 0..1 how flat it is; slot -1 removes it (the slot lets go of the model: freed)
//   Game:NGPFlatTyreInfo(vehicleId, wheelSlot) -> { share, slot, verts, inds, format, normals, tangents, taken,
//     updates, skipped, dx, dy, dz, r0, rim, bytes, load, contact, ground, nx, ny, nz, state } or nil;
//     Game:NGPFlatTyreInfo() -> { tyres, updates }
//   Game:NGPFlatTyreClear() -> 1
//////////////////////////////////////////////////////////////////////

int CScriptObjectGame::NGPFlatTyre(IFunctionHandler *pH)
{
	int nEntity = 0, nRealSlot = 0, nSlot = -1;
	float fShare = 0;
	SNGPFlatTyreParams p;
	p.fTreadMin = 0.97f;
	p.fRimRubber = 0.10f;
	p.fTopCollapse = 0.22f;
	p.fSpread = 0.30f;
	p.fBulge = 0.14f;
	if (pH->GetParamCount() < 4 || !pH->GetParam(1, nEntity) || !pH->GetParam(2, nRealSlot) || !pH->GetParam(3, nSlot)
		|| !pH->GetParam(4, fShare))
		return pH->EndFunction("bad arguments");
	if (pH->GetParamCount() >= 9)
	{
		pH->GetParam(5, p.fTreadMin);
		pH->GetParam(6, p.fRimRubber);
		pH->GetParam(7, p.fTopCollapse);
		pH->GetParam(8, p.fSpread);
		pH->GetParam(9, p.fBulge);
	}
	int nWheel = -1;
	float fGroundRate = 12.0f, fLoadRate = 6.0f;
	if (pH->GetParamCount() >= 10)
		pH->GetParam(10, nWheel);
	if (pH->GetParamCount() >= 12)
	{
		pH->GetParam(11, fGroundRate);
		pH->GetParam(12, fLoadRate);
	}
	const char *pszError = NULL;
	if (!NGP_FlatTyreSet(m_pSystem, nEntity, nRealSlot, nWheel, nSlot, fShare, p, fGroundRate, fLoadRate, &pszError))
		return pH->EndFunction(pszError ? pszError : "failed");
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPFlatTyreInfo(IFunctionHandler *pH)
{
	_SmartScriptObject pTable(m_pScriptSystem);
	if (pH->GetParamCount() < 2)
	{
		int nTyres = 0, nUpdates = 0;
		NGP_FlatTyreStats(nTyres, nUpdates);
		pTable->SetValue("tyres", nTyres);
		pTable->SetValue("updates", nUpdates);
		return pH->EndFunction(*pTable);
	}
	int nEntity = 0, nRealSlot = 0;
	SNGPFlatTyreInfo info;
	if (!pH->GetParam(1, nEntity) || !pH->GetParam(2, nRealSlot) || !NGP_FlatTyreInfo(nEntity, nRealSlot, info))
		return pH->EndFunctionNull();
	pTable->SetValue("share", info.fShare);
	pTable->SetValue("slot", info.nSlot);
	pTable->SetValue("verts", info.nVerts);
	pTable->SetValue("inds", info.nInds);
	pTable->SetValue("format", info.nFormat);
	if (info.bNormals)
		pTable->SetValue("normals", 1);
	if (info.bTangents)
		pTable->SetValue("tangents", 1);
	pTable->SetValue("taken", info.nTaken);
	pTable->SetValue("updates", info.nUpdates);
	pTable->SetValue("skipped", info.nSkipped);
	pTable->SetValue("dx", info.afDown[0]);
	pTable->SetValue("dy", info.afDown[1]);
	pTable->SetValue("dz", info.afDown[2]);
	pTable->SetValue("r0", info.fR0);
	pTable->SetValue("rim", info.fRim);
	pTable->SetValue("bytes", info.nBytes);
	pTable->SetValue("load", info.fLoad);
	if (info.bContact)
		pTable->SetValue("contact", 1);
	if (info.bGround)
		pTable->SetValue("ground", 1);
	pTable->SetValue("nx", info.afGroundN[0]);
	pTable->SetValue("ny", info.afGroundN[1]);
	pTable->SetValue("nz", info.afGroundN[2]);
	pTable->SetValue("state", info.pszState ? info.pszState : "");
	return pH->EndFunction(*pTable);
}

int CScriptObjectGame::NGPFlatTyreClear(IFunctionHandler *pH)
{
	NGP_FlatTyresClear();
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Blood on vehicles (NGPVehicleBlood.cpp, CRYGAME_DLL_SPEC section 77,
// BLOOD_POOLS_SPEC "Vehicles"): splats cut from a vehicle's parts, drawn by
// the vehicle (CVehicle::OnDraw).
//
//   Game:NGPVehicleBloodRay(x, y, z, dx, dy, dz) -> { entity, part, x, y, z, nx, ny, nz } or nil: the first of the
//     terrain, static objects and rigid bodies the ray (the vector is its length) meets; entity 0 for the terrain
//     or a brush
//   Game:NGPVehicleBloodAdd(vehicleId, { x, y, z, dx, dy, dz, probe, width, angle, up, down, min_face, lift, on,
//       slot, texture, shader }) -> { id, slot, verts, tris } or { error }, both with { facing, outside [, full] }:
//     on is the entity it lies on (0: the vehicle; a window of it), slot its object slot (-1: the part the ray met)
//   Game:NGPVehicleBloodAlpha(id, alpha) / NGPVehicleBloodRemove(id) -> 1 / nil
//   Game:NGPVehicleBloodInfo(id) -> { alpha, vehicle, on, slot, verts, tris, submitted } or nil
//   Game:NGPVehicleBloodInfo() -> { splats, submitted }
//   Game:NGPVehicleBloodClear() -> 1
//////////////////////////////////////////////////////////////////////

int CScriptObjectGame::NGPVehicleBloodRay(IFunctionHandler *pH)
{
	float x = 0, y = 0, z = 0, dx = 0, dy = 0, dz = 0;
	if (pH->GetParamCount() < 6 || !pH->GetParam(1, x) || !pH->GetParam(2, y) || !pH->GetParam(3, z)
		|| !pH->GetParam(4, dx) || !pH->GetParam(5, dy) || !pH->GetParam(6, dz))
		return pH->EndFunctionNull();
	int nEntity = 0, nPart = -1;
	Vec3 pt, n;
	if (!NGP_VehicleBloodRay(m_pSystem, Vec3(x, y, z), Vec3(dx, dy, dz), nEntity, nPart, pt, n))
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("entity", nEntity);
	pRes->SetValue("part", nPart);
	pRes->SetValue("x", pt.x);
	pRes->SetValue("y", pt.y);
	pRes->SetValue("z", pt.z);
	pRes->SetValue("nx", n.x);
	pRes->SetValue("ny", n.y);
	pRes->SetValue("nz", n.z);
	return pH->EndFunction(*pRes);
}

int CScriptObjectGame::NGPVehicleBloodAdd(IFunctionHandler *pH)
{
	int nVehicle = 0;
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, nVehicle) || !pH->GetParam(2, *pCfg))
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	SNGPVehicleBloodDesc d;
	memset(&d, 0, sizeof(d));
	const char *pszShader = NULL;
	if (!pCfg->GetValue("x", d.x) || !pCfg->GetValue("y", d.y) || !pCfg->GetValue("z", d.z)
		|| !pCfg->GetValue("dx", d.dx) || !pCfg->GetValue("dy", d.dy) || !pCfg->GetValue("dz", d.dz)
		|| !pCfg->GetValue("width", d.fWidth) || !pCfg->GetValue("shader", pszShader) || !pszShader)
	{
		pRes->SetValue("error", "desc lacks x, y, z, dx, dy, dz, width or shader");
		return pH->EndFunction(*pRes);
	}
	d.pszShader = pszShader;
	d.fProbe = 3;
	d.fUp = 0.15f;
	d.fDown = 0.15f;
	d.fMinFace = 0.2f;
	d.fLift = 0.005f;
	d.nSlot = -1;
	pCfg->GetValue("probe", d.fProbe);
	pCfg->GetValue("angle", d.fAngle);
	pCfg->GetValue("up", d.fUp);
	pCfg->GetValue("down", d.fDown);
	pCfg->GetValue("min_face", d.fMinFace);
	pCfg->GetValue("lift", d.fLift);
	pCfg->GetValue("on", d.nOn);
	pCfg->GetValue("slot", d.nSlot);
	int nCookie = 0;
	pCfg->GetUDValue("texture", d.nTexture, nCookie);
	SNGPVehicleBloodMade made;
	NGP_VehicleBloodAdd(m_pSystem, nVehicle, d, made);
	pRes->SetValue("facing", made.nFacing);
	pRes->SetValue("outside", made.nOutside);
	if (made.bFull)
		pRes->SetValue("full", 1);
	if (!made.bMade)
	{
		pRes->SetValue("error", made.pszError ? made.pszError : "failed");
		return pH->EndFunction(*pRes);
	}
	pRes->SetValue("id", made.nId);
	pRes->SetValue("slot", made.nSlot);
	pRes->SetValue("verts", made.nVerts);
	pRes->SetValue("tris", made.nTris);
	return pH->EndFunction(*pRes);
}

int CScriptObjectGame::NGPVehicleBloodAlpha(IFunctionHandler *pH)
{
	int nId = 0;
	float fAlpha = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, nId) || !pH->GetParam(2, fAlpha) || !NGP_VehicleBloodAlpha(nId, fAlpha))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPVehicleBloodRemove(IFunctionHandler *pH)
{
	int nId = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, nId) || !NGP_VehicleBloodRemove(nId))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

int CScriptObjectGame::NGPVehicleBloodInfo(IFunctionHandler *pH)
{
	_SmartScriptObject pTable(m_pScriptSystem);
	int nId = 0;
	if (pH->GetParamCount() >= 1 && pH->GetParam(1, nId))
	{
		float fAlpha = 0;
		int nVehicle = 0, nOn = 0, nSlot = 0, nVerts = 0, nTris = 0, nSubmitted = 0;
		if (!NGP_VehicleBloodInfo(nId, fAlpha, nVehicle, nOn, nSlot, nVerts, nTris, nSubmitted))
			return pH->EndFunctionNull();
		pTable->SetValue("alpha", fAlpha);
		pTable->SetValue("vehicle", nVehicle);
		pTable->SetValue("on", nOn);
		pTable->SetValue("slot", nSlot);
		pTable->SetValue("verts", nVerts);
		pTable->SetValue("tris", nTris);
		pTable->SetValue("submitted", nSubmitted);
		return pH->EndFunction(*pTable);
	}
	int nSplats = 0, nSubmitted = 0;
	NGP_VehicleBloodStats(nSplats, nSubmitted);
	pTable->SetValue("splats", nSplats);
	pTable->SetValue("submitted", nSubmitted);
	return pH->EndFunction(*pTable);
}

int CScriptObjectGame::NGPVehicleBloodClear(IFunctionHandler *pH)
{
	NGP_VehicleBloodClear();
	return pH->EndFunction(1);
}

// [NGP] Set a particle entity's m_qspin (q0) from an explicit quaternion.
// Companion to NGPFreezeStuckOrientation but takes orientation directly
// rather than computing from velocity. Used when tracking a bone: we
// compose bone_world_quat * saved_local_relative each frame in Lua and
// push the result to physics here.
//
// Usage: Game:NGPSetEntityQuat(entityId, qx, qy, qz, qw)
int CScriptObjectGame::NGPSetEntityQuat(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 5)
		return pH->EndFunction(0);
	int entityId = 0;
	float qx = 0, qy = 0, qz = 0, qw = 1;
	pH->GetParam(1, entityId);
	pH->GetParam(2, qx);
	pH->GetParam(3, qy);
	pH->GetParam(4, qz);
	pH->GetParam(5, qw);
	if (!m_pSystem)
		return pH->EndFunction(0);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entityId);
	if (!pEnt)
		return pH->EndFunction(0);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys)
		return pH->EndFunction(0);

	quaternionf q(qw, qx, qy, qz); // Quaternion_tpl ctor takes (w, x, y, z)
	pe_params_particle pp;
	pp.q0 = q;
	pPhys->SetParams(&pp);
	return pH->EndFunction(1);
}

// [NGP] Atomic position + orientation set for bone tracking. Lua-side
// SetPos updates the entity transform but particle physics keeps its own
// m_pos and on the next physics tick syncs the entity back to it -- the
// blade was visually teleporting to the spawn position (NPC's feet).
// Setting pe_params_pos.pos alongside pe_params_particle.q0 in one
// SetParams sequence overrides both physics-side state and entity
// transform consistently.
//
// Usage: Game:NGPSetEntityPosQuat(entityId, px, py, pz, qx, qy, qz, qw)
int CScriptObjectGame::NGPSetEntityPosQuat(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 8)
		return pH->EndFunction(0);
	int entityId = 0;
	float px = 0, py = 0, pz = 0;
	float qx = 0, qy = 0, qz = 0, qw = 1;
	pH->GetParam(1, entityId);
	pH->GetParam(2, px);
	pH->GetParam(3, py);
	pH->GetParam(4, pz);
	pH->GetParam(5, qx);
	pH->GetParam(6, qy);
	pH->GetParam(7, qz);
	pH->GetParam(8, qw);
	if (!m_pSystem)
		return pH->EndFunction(0);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entityId);
	if (!pEnt)
		return pH->EndFunction(0);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys)
		return pH->EndFunction(0);

	quaternionf q(qw, qx, qy, qz);

	// Set physics position + orientation. pe_params_pos accepts both.
	pe_params_pos posp;
	posp.pos = Vec3(px, py, pz);
	posp.q   = q;
	pPhys->SetParams(&posp);

	// Also set particle q0 — pe_params_pos.q updates physics rotation,
	// but particle's m_qspin (used for render with no_path_alignment flag)
	// is governed by pe_params_particle.q0. Keep both in sync.
	pe_params_particle pp;
	pp.q0 = q;
	pPhys->SetParams(&pp);

	// Belt-and-braces: also push entity transform directly (in case the
	// physics → entity sync lags one tick).
	pEnt->SetPos(Vec3(px, py, pz));

	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Like GetEntitiesScreenSpace but:
// - no RayWorldIntersection (sees through walls)
// - range parameter instead of hardcoded 700m
// - adds "dist" field (world distance to player)
// - adds "ally" field (1 = on the player's side, NGP_IsAllyOfPlayer)
// - Position is on screen only for 0 < z <= 1 (in front of the camera)
// Usage: Game:GetEntitiesInRange("Bip01 Head", 20)
int CScriptObjectGame::GetEntitiesInRange(IFunctionHandler *pH)
{
	const char *pszBoneName=NULL;
	float fRange=20.0f;
	if (pH->GetParamCount()>=1)
		pH->GetParam(1, pszBoneName);
	if (pH->GetParamCount()>=2)
		pH->GetParam(2, fRange);
	float fRangeSq=fRange*fRange;
	_SmartScriptObject pTable(m_pScriptSystem);
	// [NGP] Use full entity iterator (not frustum) — we need to find entities behind walls
	IEntityItPtr It=m_pSystem->GetIEntitySystem()->GetEntityIterator();
	CCamera Cam=m_pSystem->GetViewCamera();
	Vec3 CamVec=Cam.GetAngles();
	CamVec=ConvertToRadAngles(CamVec);
	int i=1;
	IEntity *pEnt;
	IEntity *pLocal=m_pGame->GetMyPlayer();
	Vec3 PlayerPos;
	if (pLocal) PlayerPos=pLocal->GetPos();
	while (pEnt=It->Next())
	{
		if (pEnt==pLocal)
			continue;
		// [NGP] Skip non-AI entities (no physics, no container, no CPlayer interface)
		IPhysicalEntity *pPE=pEnt->GetPhysics();
		if (!pPE)
			continue;
		CPlayer *pPlayer;
		IEntityContainer *pCnt=pEnt->GetContainer();
		if (!pCnt)
			continue;
		if (!pCnt->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer))
			continue;
		if (!pPlayer->IsAlive())
			continue;

		// [NGP] Early distance check before expensive bone lookup
		Vec3 EntPos=pEnt->GetPos();
		Vec3 diffEarly(EntPos-PlayerPos);
		if(GetLengthSquared(diffEarly)>fRangeSq)
			continue;

		pe_status_dynamics dynStats;

		Vec3 Min, Max;
		pEnt->GetBBox(Min, Max);
		Vec3 Center=(Max-Min)/2+Min;

		Vec3 Position;
		Vec3 Velocity;
		_SmartScriptObject pEntity(m_pScriptSystem);
		CScriptObjectVector pPosition(m_pScriptSystem);
		CScriptObjectVector pVelocity(m_pScriptSystem);
		float px, py, pz;
		float x, y, z;

		if (!pPE->GetStatus(&dynStats))
		{
			dynStats.v.Set(0,0,0);
		}
		else
		{
			if (pszBoneName)
			{
				IEntityCharacter *pIChar=pEnt->GetCharInterface();
				if (pIChar)
				{
					ICryCharInstance *cmodel=pIChar->GetCharacter(0);
					if (cmodel)
					{
						ICryBone *pBone = cmodel->GetBoneByName(pszBoneName);
						if (pBone)
						{
							Center=pBone->GetBonePosition();

							Matrix44 m;
							m.SetIdentity();
							m=GetTranslationMat(pEnt->GetPos())*m;
							m=Matrix44::CreateRotationZYX(-pEnt->GetAngles()*gf_DEGTORAD)*m;

							Center=m.TransformPointOLD(Center);
						}
					}
				}
			}
		}

		// [NGP] Final distance check on bone/center position
		Vec3 diffPlayer(Center-PlayerPos);
		if(GetLengthSquared(diffPlayer)>fRangeSq)
			continue;

		m_pSystem->GetIRenderer()->ProjectToScreen(Center.x, Center.y, Center.z, &px, &py, &pz);
		Position.x=(float)px*8.0f;
		Position.y=(float)py*6.0f;
		Position.z=(float)pz;
		// [NGP] 0 < z <= 1: in front of the camera and inside the far plane.
		// ProjectToScreen is D3DXVec3Project, which divides by w: a point
		// BEHIND the camera comes back mirrored in x / y with z above 1
		// (z = A + B / z_view, A = zf / (zf - zn)), so a test of z > 0 alone
		// drew the marker of an entity behind the player at the mirrored spot
		// (this scan walks every entity, not the view frustum).
		if ((Position.x>=0.0f) &&
				(Position.y>=0.0f) &&
				(Position.x<=800.0f) &&
				(Position.y<=600.0f) &&
				(Position.z>0.0f) &&
				(Position.z<=1.0f))
		{
			Vec3 PrevPos=Center-(Vec3)dynStats.v;
			m_pSystem->GetIRenderer()->ProjectToScreen(PrevPos.x, PrevPos.y, PrevPos.z, &x, &y, &z);
			Velocity.x=(x-px)/100.0f;
			Velocity.y=(y-py)/100.0f;
			Velocity.z=CamVec*(Vec3)dynStats.v;
			pEntity->SetValue("pEntity", pEnt->GetScriptObject());
			pPosition=Position;
			pEntity->SetValue("Position", *pPosition);
			pVelocity=Velocity;
			pEntity->SetValue("Velocity", *pVelocity);
			float fVelLen=cry_sqrtf(Velocity.x*Velocity.x+Velocity.y*Velocity.y);
			pEntity->SetValue("VelLen", fVelLen);
			Vec3 pos2d=Position;
			pos2d.z=0;
			Vec3 screenCenter(400,300,0);
			pEntity->SetValue("DistFromCenter",GetDistance(screenCenter,pos2d));
			// [NGP] on the player's side (the AI's species test, NGP_IsAllyOfPlayer)
			pEntity->SetValue("ally", NGP_IsAllyOfPlayer(m_pScriptSystem, pEnt, pLocal) ? 1 : 0);
			// [NGP] world distance to player for Lua alpha calculation
			pEntity->SetValue("dist", cry_sqrtf(GetLengthSquared(diffPlayer)));
			pTable->SetAt(i, *pEntity);

			i++;
		}
	}
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Vehicles (entities with a CVehicle container) within range of the
// local player, for the HUD compass. Skips hidden vehicles (abandoned,
// blown up, or not yet shown by the mission) and wrecks (engine health 0).
// Usage: Game:GetVehiclesInRange(150)
//   -> { { id=, class="Buggy", x=, y=, z=, dist= }, ... }
int CScriptObjectGame::GetVehiclesInRange(IFunctionHandler *pH)
{
	float fRange=100.0f;
	if (pH->GetParamCount()>=1)
		pH->GetParam(1, fRange);
	float fRangeSq=fRange*fRange;
	_SmartScriptObject pTable(m_pScriptSystem);
	IEntity *pLocal=m_pGame->GetMyPlayer();
	if (!pLocal)
		return pH->EndFunction(*pTable);
	Vec3 PlayerPos=pLocal->GetPos();
	IEntityItPtr It=m_pSystem->GetIEntitySystem()->GetEntityIterator();
	int i=1;
	IEntity *pEnt;
	while (pEnt=It->Next())
	{
		if (pEnt->IsHidden())
			continue;
		IEntityContainer *pCnt=pEnt->GetContainer();
		if (!pCnt)
			continue;
		CVehicle *pVehicle=NULL;
		if (!pCnt->QueryContainerInterface(CIT_IVEHICLE, (void **)&pVehicle) || !pVehicle)
			continue;
		if (pVehicle->m_fEngineHealth<=0.0f)
			continue;
		Vec3 Pos=pEnt->GetPos();
		float fDistSq=GetLengthSquared(Pos-PlayerPos);
		if (fDistSq>fRangeSq)
			continue;
		_SmartScriptObject pEntry(m_pScriptSystem);
		pEntry->SetValue("id", (int)pEnt->GetId());
		pEntry->SetValue("class", pEnt->GetEntityClassName());
		pEntry->SetValue("x", Pos.x);
		pEntry->SetValue("y", Pos.y);
		pEntry->SetValue("z", Pos.z);
		pEntry->SetValue("dist", cry_sqrtf(fDistSq));
		pTable->SetAt(i, *pEntry);
		i++;
	}
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetPlayerEntitiesInRadius(IFunctionHandler *pH)
{  
  if(pH->GetParamCount()<3)
  {
    m_pScriptSystem->RaiseError("CScriptObjectGame::GetPlayerEntitiesInRadius wrong number of arguments"); 
    return pH->EndFunction();
  }

  ASSERT(m_pGame);
  ASSERT(m_pEntitySystem);
  _SmartScriptObject pVec(m_pScriptSystem, true);
  Vec3 Center;
  pH->GetParam(1, *pVec);
  pVec->GetValue("x", Center.x);
  pVec->GetValue("y", Center.y);
  pVec->GetValue("z", Center.z);
  float fRadius;
  pH->GetParam(2, fRadius);
  fRadius*=fRadius;	// square radius for faster check

  if(!m_pGame->IsClient())
  {
    return pH->EndFunctionNull();
  }

  // Get output table from script.
  _SmartScriptObject pTable(m_pScriptSystem,true);
  pH->GetParam(3, pTable);

  int iEntityMask=-1; 
  if(pH->GetParamCount()>3)
  {
    // 0 = return alive and trackable only, 1= return all
    pH->GetParam(4, iEntityMask);
  }

  EntitiesSet *psetPlayers=NULL;
  if (m_pGame->IsServer())
  {
    CXServer *pServer=m_pGame->GetServer();
    ASSERT(pServer);
    ASSERT(pServer->m_pISystem);
    psetPlayers=&(pServer->m_pISystem->GetPlayerEntities());
  }
  else
  {
    CXClient *pClient=m_pGame->GetClient();
    ASSERT(pClient);
    ASSERT(pClient->m_pISystem)
      psetPlayers=&(pClient->m_pISystem->GetPlayerEntities());
  }

  IEntityContainer *pCnt;
  CPlayer *pPlayer;
  int nCount=1;
  unsigned int playerIndex = 0;

  if (psetPlayers->empty())
  {
    return pH->EndFunctionNull();
  }

  bool bEmpty=true;
  for (EntitiesSetItor It=psetPlayers->begin();It!=psetPlayers->end();)
  {
    EntityId Id=(*It);   
    IEntity *pEntity=m_pEntitySystem->GetEntity(Id);

    // remove entity from list if not valid
    if((!pEntity) || ((pCnt=pEntity->GetContainer())==NULL) || (!pCnt->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer)))
    {       
      EntitiesSetItor next = It;
      next++;
      psetPlayers->erase(It);
      It = next;
      continue;			
    }

    // skip not needed entities
    bool bEntityState=1;
    if(iEntityMask==0 || iEntityMask==-1)
    {
      bEntityState= !pEntity->IsTrackable() || !pPlayer->IsAlive();
    }
    if(iEntityMask==1)
    {
      bEntityState= !pEntity->IsTrackable();    
    }

    if(bEntityState)
    {
      ++It;
      continue;			
    }

    float fDist2=GetSquaredDistance(pEntity->GetPos(), Center);
    if (fDist2<=fRadius)
    {
      IScriptObject *pEntitySO = 0;      
      if (playerIndex >= m_pPlayersPool.size())
      {
        // Makes new pool object.
        pEntitySO = m_pScriptSystem->CreateObject();
        m_pPlayersPool.push_back( pEntitySO );
      }
      else
      {
        // Takes object from pool.
        pEntitySO = m_pPlayersPool[playerIndex];
      }

      bEmpty=false;      
      pEntitySO->SetValue("nId", pEntity->GetId()); // removed- not being used anywhere
      pEntitySO->SetValue("pEntity", pEntity->GetScriptObject());
      pEntitySO->SetValue("fDistance2", fDist2);
      pTable->SetAt(nCount++, pEntitySO);      
      playerIndex++;
    }
    ++It;
  }

  if(!bEmpty)
  {
    return pH->EndFunction();
  }

  return pH->EndFunction();
}
 
#define NUM_RADAR_TEXTURES 8  // [NGP] +1 for minimap texture
//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::DrawRadar(IFunctionHandler *pH)
{
  CHECK_PARAMETERS(15);  // [NGP] 5+8 textures+1 entities+1 objective

  ASSERT(m_pEntitySystem);  
  float x, y, w, h, fRange;
  char *pRadarObjective;
  int nCookie=0;

  _SmartScriptObject pEntities(m_pScriptSystem, true);
  pH->GetParam(1, x);
  pH->GetParam(2, y);
  pH->GetParam(3, w);
  pH->GetParam(4, h);
  pH->GetParam(5, fRange);

  // get radar textures id
  INT_PTR pRadarTextures[NUM_RADAR_TEXTURES];
  memset(pRadarTextures, 0, NUM_RADAR_TEXTURES*sizeof(INT_PTR));

	for (int k=0;k<NUM_RADAR_TEXTURES;k++)
	{
		if (!(pH->GetParamUDVal(k+6, pRadarTextures[k], nCookie) && (nCookie==USER_DATA_TEXTURE)))
		{
			// [NGP] slot 7 (minimap) is optional — nil means "no minimap"
			if (k == 7)
			{
				pRadarTextures[k] = 0;
				continue;
			}
			return pH->EndFunction();
		}
	} //k

  pH->GetParam(6+NUM_RADAR_TEXTURES, *pEntities); 
  pH->GetParam(6+NUM_RADAR_TEXTURES+1, pRadarObjective); 
  
  m_pGame->DrawRadar(x, y, w, h, fRange, pRadarTextures, &pEntities, pRadarObjective);
  return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::DrawHalfCircleGauge(IFunctionHandler *pH)
{
	if (pH->GetParamCount()<10)
		CHECK_PARAMETERS(10);
	if (!m_pRenderer)
		return pH->EndFunctionNull();	// no renderer
	int nCookie=0;
	float x, y, w, h;	// size of gauge
	float u, v, uw, vh;	// tex-coords
	float r=1.0f, g=1.0f, b=1.0f, a=1.0f;
	INT_PTR nTid;	// texture
	float fValue;	// 0<=value<=100
	pH->GetParam(1, x);
	pH->GetParam(2, y);
	pH->GetParam(3, w);
	pH->GetParam(4, h);
	pH->GetParam(5, u);
	pH->GetParam(6, v);
	pH->GetParam(7, uw);
	pH->GetParam(8, vh);
	if (!(pH->GetParamUDVal(9, nTid, nCookie) && (nCookie==USER_DATA_TEXTURE)))
	{
		return pH->EndFunctionNull();	// invalid texture handle
	}
	pH->GetParam(10, fValue);
	if (pH->GetParamCount()>=14)
	{
		pH->GetParam(11, r);
		pH->GetParam(12, g);
		pH->GetParam(13, b);
		pH->GetParam(14, a);
	}
	if (fValue<0.0f)
		fValue=0.0f;
	if (fValue>100.0f)
		fValue=100.0f;
	struct _vtx_
	{
		float x,y,z;
		unsigned int c;
		float u,v;
	};
	unsigned int dwColor=((unsigned int)(a*255.0f)<<24) | ((unsigned int)(b*255.0f)<<16) | ((unsigned int)(g*255.0f)<<8) | (unsigned int)(r*255.0f);
	const _vtx_ vtxpos[6]={
		{x+1     , y  , 0.0f, dwColor, u        , v   },
		{x+1     , y+h, 0.0f, dwColor, u        , v+vh},
		{x+w*0.5f, y  , 0.0f, dwColor, u+uw*0.5f, v   },
		{x+w*0.5f, y+h, 0.0f, dwColor, u+uw*0.5f, v+vh},
		{x+w-1   , y  , 0.0f, dwColor, u+uw     , v   },
		{x+w-1   , y+h, 0.0f, dwColor, u+uw     , v+vh}
	};
  m_pRenderer->Set2DMode(true, 800, 600);
  m_pRenderer->SetState(GS_BLSRC_SRCALPHA | GS_BLDST_ONEMINUSSRCALPHA | GS_NODEPTHTEST);
  m_pRenderer->SetColorOp(eCO_MODULATE, eCO_MODULATE, DEF_TEXARG0, DEF_TEXARG0);
  m_pRenderer->SetTexture(nTid);
  m_pRenderer->SetTexClampMode(true);
  m_pRenderer->SetCullMode(R_CULL_DISABLE);


	float w2=w*0.5f;
	float uw2=uw*0.5f;
	if (fValue>75.0f)
	{
		const int nVerts=7;
		_vtx_ vtx[nVerts];
		vtx[0]=vtxpos[5]; vtx[1]=vtxpos[4]; vtx[2]=vtxpos[3]; vtx[3]=vtxpos[2]; vtx[4]=vtxpos[3]; vtx[5]=vtxpos[0]; vtx[6]=vtxpos[1];
		_vtx_ &pt=vtx[0];
		float fMult=(100.0f-fValue);
		pt.y=pt.y-(( h/25.0f)*fMult);
		pt.v=pt.v-((vh/25.0f)*fMult);
		CVertexBuffer vb(&vtx, VERTEX_FORMAT_P3F_COL4UB_TEX2F, nVerts);
		m_pRenderer->DrawTriStrip(&vb, nVerts);
	}else
	if (fValue>50.0f)
	{
		const int nVerts=7;
		_vtx_ vtx[nVerts];
		vtx[0]=vtxpos[4]; vtx[1]=vtxpos[4]; vtx[2]=vtxpos[3]; vtx[3]=vtxpos[2]; vtx[4]=vtxpos[3]; vtx[5]=vtxpos[0]; vtx[6]=vtxpos[1];
		_vtx_ &pt=vtx[0];
		float fMult=(75.0f-fValue);
		pt.x=pt.x-(( w2/25.0f)*fMult);
		pt.u=pt.u-((uw2/25.0f)*fMult);
		vtx[1]=vtx[0];
		CVertexBuffer vb(&vtx, VERTEX_FORMAT_P3F_COL4UB_TEX2F, nVerts);
		m_pRenderer->DrawTriStrip(&vb, nVerts);
	}else
	if (fValue>25.0f)
	{
		const int nVerts=5;
		_vtx_ vtx[nVerts];
		vtx[0]=vtxpos[2]; vtx[1]=vtxpos[2]; vtx[2]=vtxpos[3]; vtx[3]=vtxpos[0]; vtx[4]=vtxpos[1];
		_vtx_ &pt=vtx[0];
		float fMult=(50.0f-fValue);
		pt.x=pt.x-(( w2/25.0f)*fMult);
		pt.u=pt.u-((uw2/25.0f)*fMult);
		vtx[1]=vtx[0];
		CVertexBuffer vb(&vtx, VERTEX_FORMAT_P3F_COL4UB_TEX2F, nVerts);
		m_pRenderer->DrawTriStrip(&vb, nVerts);
	}else
	{
		const int nVerts=3;
		_vtx_ vtx[nVerts];
		vtx[0]=vtxpos[3]; vtx[1]=vtxpos[0]; vtx[2]=vtxpos[1];
		_vtx_ &pt=vtx[1];
		float fMult=(25.0f-fValue);
		pt.y=pt.y+(( h/25.0f)*fMult);
		pt.v=pt.v+((vh/25.0f)*fMult);
		CVertexBuffer vb(&vtx, VERTEX_FORMAT_P3F_COL4UB_TEX2F, nVerts);
		m_pRenderer->DrawTriStrip(&vb, nVerts);
	}

  m_pRenderer->SetState(GS_DEPTHWRITE);
	m_pRenderer->SetTexClampMode(false);
	m_pRenderer->Set2DMode(false, 0, 0);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ShowIngameDialog(IFunctionHandler *pH)
{
	if (pH->GetParamCount()<5)
		return (pH->EndFunctionNull());
	int nId=-1;
	int nFillId;
	int nSize;	
	const char *pszFontName;
	const char *pszEffectName;
	// read params
	pH->GetParam(1,nFillId);
	pH->GetParam(2,pszFontName);
	pH->GetParam(3,pszEffectName);
	pH->GetParam(4,nSize);

	string sStr;
	wstring swStr;
	const char *sStringKey = 0;
	if (pH->GetParam(5,sStringKey))
	{
		m_pGame->m_StringTableMgr.Localize( sStringKey,swStr );
	}

	float fTimeout=0.0f;
	if (pH->GetParamCount()>=6)
		pH->GetParam(6,fTimeout);

	if (m_pGame && (!sStr.empty() || !swStr.empty()))
	{
		CIngameDialogMgr *pMgr=m_pGame->GetIngameDialogManager();
		if (pMgr)
		{
			nId=pMgr->AddDialog(m_pSystem, nFillId, pszFontName, pszEffectName, nSize, sStr,swStr, fTimeout);
		}
	}

	return (pH->EndFunction(nId));
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::HideIngameDialog(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nId;
	// read params
	pH->GetParam(1,nId);
	if (m_pGame)
	{
		CIngameDialogMgr *pMgr=m_pGame->GetIngameDialogManager();
		if (pMgr)
		{
			pMgr->RemoveDialog(nId);
		}
	}
	return pH->EndFunction();
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::EnableUIOverlay(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);

	int iEnable = 0;
	int iExclusiveInput = 0;

	if (pH->GetParamType(1) == svtNumber)
	{
		pH->GetParam(1, iEnable);
	}
	if (pH->GetParamType(2) == svtNumber)
	{
		pH->GetParam(2, iExclusiveInput);
	}

	m_pGame->EnableUIOverlay(iEnable != 0, iExclusiveInput != 0);

	return pH->EndFunction();
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::IsUIOverlay(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	if (m_pGame->IsUIOverlay())
	{
		return pH->EndFunction(1);
	}

	return pH->EndFunctionNull();
}
 
//////////////////////////////////////////////////////////////////////
/*!return the team name of a certain entity
	@param the entity id
	@return the team name or nil if the entity is not in a team
*/
int CScriptObjectGame::GetEntityTeam(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int id=0;
	if (pH->GetParam(1, id))
	{
		IXSystem *pSys=m_pGame->GetXSystem();

		int nTID =pSys->GetEntityTeam(id);
		if (nTID==-1)
		{
			return pH->EndFunctionNull();
		}

		char sTeamName[256];
		pSys->GetTeamName(nTID,sTeamName);
		return pH->EndFunction(sTeamName);
	}else
		return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
/*!return the material id by the material name
	@param sMaterialName the material name
	@return the material id or nil if the material doesn't exist or is not loaded in the current map
*/
int CScriptObjectGame::GetMaterialIDByName(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *sMaterialName;
	int nMaterialID;
	if(pH->GetParam(1,sMaterialName))
	{
		nMaterialID=m_pGame->m_XSurfaceMgr.GetSurfaceIDByMaterialName(sMaterialName);
		return pH->EndFunction(nMaterialID);
	}
	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ReloadMaterialPhysics(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *sMaterialName;
	if(pH->GetParam(1,sMaterialName))
		m_pGame->m_XSurfaceMgr.ReloadMaterialPhysics(sMaterialName);
	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
/*!return the material table passing is id
	@param the id of the material
	@return the material table or nil if the specified id is not related to any loaded material
*/
int CScriptObjectGame::GetMaterialBySurfaceID(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);	
	int surfaceID;
	if(pH->GetParam(1,surfaceID))
	{
		IScriptObject *pSO=m_pGame->m_XSurfaceMgr.GetMaterialBySurfaceID(surfaceID);
		if(pSO)
		{
			return pH->EndFunction(pSO);
		}
		else
		{
			TRACE("[GetMaterialBySurfaceID] Warning MATERIAL IS NULL");
			return pH->EndFunctionNull();
		}
	}
	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::StartDemoPlay(IFunctionHandler *pH)
{
	const char *sFileName = "timedemo";
	
	if(pH->GetParamCount()==1)
	{
		pH->GetParam(1,sFileName);
	}

	if (sFileName)
		m_pGame->StartDemoPlay(sFileName);

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::StopDemoPlay(IFunctionHandler *pH)
{
	m_pGame->StopDemoPlay();
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::StartRecord(IFunctionHandler *pH)
{
	const char *sFileName = "timedemo";
	
	if(pH->GetParamCount()==1)
	{
		pH->GetParam(1,sFileName);
	}
	
	if (sFileName)
		m_pGame->StartRecording(sFileName);

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::StopRecord(IFunctionHandler *pH)
{
	m_pGame->StopRecording();
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*! get the score of a cetain team
	@param sTeamName the team name
	@return the current team score or nil if the specified team doesn't exist
*/
int CScriptObjectGame::GetTeamScore(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *sTeamName;
	
	if(pH->GetParam(1,sTeamName))
	{
		IXSystem *pSys=m_pGame->GetXSystem();
	
		int nTID=pSys->GetTeamId(sTeamName);

		if(nTID!=-1)
			return pH->EndFunction(pSys->GetTeamScore(nTID));
	}
	else
	{
		assert(0);				// don't pass nil as team name
	}

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*! get the score of a cetain team
	@param sTeamName the team name
	@return the current team score or nil if the specified team doesn't exist
*/
int CScriptObjectGame::GetTeamFlags(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *sTeamName;
	if(pH->GetParam(1,sTeamName))
	{
		IXSystem *pSys=m_pGame->GetXSystem();

		int nTID=pSys->GetTeamId(sTeamName);
		if(nTID!=-1)
		{
			return pH->EndFunction(pSys->GetTeamFlags(nTID));
		}
	}
	
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
/*! set/remove the scoreboard to a certain client connected to this srever
	@param reqid id of the player entity associated if this parameter is 0 brodcast the command to all clients
	@param isshown if !=nil activate the scoreboard if nil decativate it
	@return the current team score or nil if the specified team doesn't exist
*/
int CScriptObjectGame::ForceScoreBoard(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);
	int reqid;
	bool isshown = false;
	pH->GetParam(1, reqid);
	pH->GetParam(2, isshown);
	CXServer *server = m_pGame->m_pServer;

	CXServer::XSlotMap &slots = server->GetSlotsMap();

	for(CXServer::XSlotMap::iterator i = slots.begin(); i != slots.end(); ++i)
	{
		CXServerSlot *slot = i->second;
		EntityId id = slot->GetPlayerId();
		if(id!=INVALID_WID)
		{
			IEntity *ent = server->m_pISystem->GetEntity(id);
			if(ent && ent->GetContainer())
			{
				CPlayer *pPlayer=0;
				CSpectator *pSpec=0;
				ent->GetContainer()->QueryContainerInterface(CIT_IPLAYER,(void**) &pPlayer);
				ent->GetContainer()->QueryContainerInterface(CIT_ISPECTATOR,(void**) &pSpec);

				if ((pPlayer || pSpec) && (!reqid || reqid==id))
				{
					slot->m_bForceScoreBoard = isshown;
				}
			}
		}
	}

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetTagPoint(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	const char *sTPName;
	ITagPoint *pTP=NULL;
	Vec3 vec(0,0,0);

	if(pH->GetParam(1,sTPName))
	{
		pTP=m_pGame->GetTagPoint(sTPName);
		if(!pTP) return pH->EndFunctionNull();

		pTP->GetPos(vec);
	}
	m_pGetTagPoint.Set(vec);
	return pH->EndFunction(m_pGetTagPoint);
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::SetThirdPerson(IFunctionHandler * pH)
{
	CHECK_PARAMETERS(1);

	bool bThirdPerson;
	pH->GetParam(1,bThirdPerson);

//[kirill] this check is done in m_pGame->SetViewMode
//	if (m_pGame->IsDevModeEnable())		
	m_pGame->SetViewMode(bThirdPerson);

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::SetViewAngles(IFunctionHandler * pH)
{
	CHECK_PARAMETERS(1);
	CScriptObjectVector oAng(m_pScriptSystem,true);
	if(pH->GetParam(1,oAng))
	{
		m_pGame->SetViewAngles(oAng.Get());
	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::DumpEntities(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	m_pSystem->GetILog()->Log("------------------------------------------------------------------------------------------");
	IEntityClassRegistry *pECR=m_pGame->GetClassRegistry();
	IEntityItPtr pEntities=m_pSystem->GetIEntitySystem()->GetEntityIterator();
	pEntities->MoveFirst();
	IEntity *pEnt=NULL;
	while((pEnt=pEntities->Next())!=NULL)
	{
		EntityClass *pClass=pECR->GetByClass(pEnt->GetEntityClassName());
		//if(m_pGame->GetWeaponSystem()->IsWeaponClass(pClass->cTypeID)) continue;
		if(m_pGame->GetWeaponSystemEx()->IsProjectileClass(pClass->ClassId)) continue;
		Vec3 pos = pEnt->GetPos();
		m_pSystem->GetILog()->Log("ENTITY class=%s/%d ent=%s/%d pos=(%.1f,%.1f,%.1f)", pClass->strClassName.c_str(), (int)pClass->ClassId, pEnt->GetName(), pEnt->GetId(), pos.x, pos.y, pos.z);
	}
	m_pSystem->GetILog()->Log("------------------------------------------------------------------------------------------");
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////
struct SFoundSaveGame
{
	string szFileName, szLevel, szMission;
	int iHour, iMinute, iSecond, iYear, iMonth, iDay;
};

//////////////////////////////////////////////////////////////////////
bool SortSaveGame(const SFoundSaveGame &a, const SFoundSaveGame &b)
{
	// Sort by time.
	if (a.iYear > b.iYear)
	{
		return 0;
	}
	else if (a.iYear < b.iYear)
	{
		return 1;
	}
	else if (a.iMonth > b.iMonth)
	{
		return 0;
	}
	else if (a.iMonth < b.iMonth)
	{
		return 1;
	}
	else if (a.iDay > b.iDay)
	{
		return 0;
	}
	else if (a.iDay < b.iDay)
	{
		return 1;
	}
	else if (a.iHour > b.iHour)
	{
		return 0;
	}
	else if (a.iHour < b.iHour)
	{
		return 1;
	}
	else if (a.iMinute > b.iMinute)
	{
		return 0;
	}
	else if (a.iMinute < b.iMinute)
	{
		return 1;
	}
	else if (a.iSecond > b.iSecond)
	{
		return 0;
	}
	else if (a.iSecond < b.iSecond)
	{
		return 1;
	}

	return 0;
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetSaveGameList(IFunctionHandler *pH)
{
	intptr_t hEnumFile = -1L;
	__finddata64_t sFindData;
	_SmartScriptObject cList(m_pSystem->GetIScriptSystem(), false);
	std::vector<SFoundSaveGame> vSaveList;

	CHECK_PARAMETERS(1);

	char *szProfileName;

	pH->GetParam(1, szProfileName);

	// [NGP] Reject invalid profile names (path-traversal hardening). Return empty
	// list rather than glob outside the profiles/ tree.
	if (!NGP_IsValidProfileName(szProfileName))
		return pH->EndFunction(cList);

	string szSaveGameDir = "Mods/FarCryNGPlus/profiles/"; // [NGP] mod-scoped saves
	szSaveGameDir+= szProfileName;
	szSaveGameDir += "/savegames/";

	//m_pSystem->GetILog()->Log("SEARCHING FOR SAVEGAMES (PROFILE: %s)!", szProfileName);

	string pattern = szSaveGameDir + "*.sav";

	if ((hEnumFile = _findfirst64(pattern.c_str(), &sFindData)) == -1L) 
	{
		_findclose(hEnumFile);
		hEnumFile = -1L;
		return pH->EndFunction(cList);
	}

	do
	{
	  if(sFindData.attrib&_A_SUBDIR) continue;

		string szSaveFilename = szSaveGameDir + sFindData.name;

		// [NGP] The header from the cache while the file is unchanged, else
		// from the first bytes of the file; no longer the whole file inflated
		// on every call (0.7 s for 151 saves, section 115). Logged when read.
		SNGPSaveHeader hdr;
		bool bRead = false;
		NGP_GetSaveHeader(m_pSystem, szSaveFilename.c_str(), sFindData.size, sFindData.time_write, hdr, bRead);

		if (hdr.iStatus == NGP_SAVEHDR_OK)
		{
			if (bRead)
				m_pSystem->GetILog()->Log("\tfound savegame: %s", sFindData.name);

			SFoundSaveGame Save;

			Save.iYear = hdr.iYear;
			Save.iMonth = hdr.iMonth;
			Save.iDay = hdr.iDay;
			Save.iHour = hdr.iHour;
			Save.iMinute = hdr.iMinute;
			Save.iSecond = hdr.iSecond;
			Save.szFileName = sFindData.name;
			Save.szLevel = hdr.sLevel;
			Save.szMission = hdr.sMission;

			vSaveList.push_back(Save);
		}
		else if (bRead)
		{
			if (hdr.iStatus == NGP_SAVEHDR_WRONG)
				m_pSystem->GetILog()->Log("\tfound savegame: %s $4wrong version", sFindData.name);
			else if (hdr.iStatus == NGP_SAVEHDR_EMPTY)
				m_pSystem->GetILog()->Log("\tfound savegame: %s $4zero length", sFindData.name);
			else
				m_pSystem->GetILog()->Log("\tfound savegame: %s $4failed to read", sFindData.name);
		}
	} while (_findnext64(hEnumFile, &sFindData) != -1);

	_findclose(hEnumFile);
	hEnumFile = 0;

	std::sort(vSaveList.begin(), vSaveList.end(), SortSaveGame);

	for (std::vector<SFoundSaveGame>::iterator it = vSaveList.begin(); it != vSaveList.end(); ++it)
	{
		_SmartScriptObject pCheckpoint(m_pSystem->GetIScriptSystem(), false);

		pCheckpoint->SetValue("Hour", it->iHour);
		pCheckpoint->SetValue("Minute", it->iMinute);
		pCheckpoint->SetValue("Second", it->iSecond);
		pCheckpoint->SetValue("Day", it->iDay);
		pCheckpoint->SetValue("Month", it->iMonth);
		pCheckpoint->SetValue("Year", it->iYear);

		pCheckpoint->SetValue("Filename", it->szFileName.c_str());
		pCheckpoint->SetValue("Level", it->szLevel.c_str());
		pCheckpoint->SetValue("Mission", it->szMission.c_str());

		cList->SetAt(cList->Count()+1, pCheckpoint);
	}

	//m_pSystem->GetILog()->Log("END OF SAVEGAMES (PROFILE: %s)!", szProfileName);

	return pH->EndFunction(cList);
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ToggleMenu(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	m_pGame->SendMessage("Switch");
	return pH->EndFunction();
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::ShowMenu(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	m_pGame->GotoMenu();

	return pH->EndFunctionNull();
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::HideMenu(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	m_pGame->GotoGame();

	return pH->EndFunctionNull();
}

////////////////////////////////////////////////////////////////////// 
int CScriptObjectGame::IsInMenu(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	if (m_pGame->IsInMenu())
		return pH->EndFunction(1);

	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::SendMessage(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *pszMsg;
	pH->GetParam(1, pszMsg);

	if(pszMsg)
		m_pGame->SendMessage(pszMsg);
	 else
		m_pScriptSystem->RaiseError("SendMessage() parameter is nil"); 

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetEntityClassIDByClassName(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	const char *sClassName;

	if(!pH->GetParam(1,sClassName))
		return pH->EndFunctionNull();

	IEntityClassRegistry *pECR=m_pGame->GetClassRegistry();
	EntityClass *pEC=pECR->GetByClass(sClassName);
	
	if(!pEC)
		return pH->EndFunctionNull();

	return pH->EndFunction((int)pEC->ClassId);
}


//////////////////////////////////////////////////////////////////////
/*!sets the camera field of view
	@param fFOV the field of view angle
*/
int CScriptObjectGame::SetCameraFov(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	float fFOV;
	pH->GetParam(1,fFOV);
	IEntity *pEntity;;
	CXClient *pClient=m_pGame->GetClient();
	pEntity=pClient->m_pISystem->GetLocalPlayer();
	if(pEntity)
	{
		if(pEntity->GetCamera())
		{

			IEntityCamera *pCamera=pEntity->GetCamera();
			if (pCamera && (fabs(fFOV-pCamera->GetFov())>0.001f))
			{

				pCamera->SetFov(fFOV,m_pRenderer->GetWidth(),m_pRenderer->GetHeight());
				pCamera->GetCamera().Init(m_pRenderer->GetWidth(),m_pRenderer->GetHeight(),fFOV);
				pCamera->GetCamera().Update();
			}
		}
	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetCameraFov(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	IEntity *pEntity;
	CXClient *pClient=m_pGame->GetClient();
	pEntity=pClient->m_pISystem->GetLocalPlayer();
	
	if(pEntity)
	{
		if(pEntity->GetCamera())
		{

			IEntityCamera *pCamera=pEntity->GetCamera();
			return pH->EndFunction(pCamera->GetFov());
		}
	}
	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPHorPlusFov(fov4x3): the camera FOV (radians) the player
// camera uses on this screen for a 4:3 FOV, the same as at player creation
// (NGP_HorPlusFov, XPlayer.cpp). ZoomView restores it after a zoom.
int CScriptObjectGame::NGPHorPlusFov(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	float fFov = 0.0f;

	if (!pH->GetParam(1, fFov) || !m_pRenderer)
	{
		return pH->EndFunctionNull();
	}

	return pH->EndFunction(NGP_HorPlusFov(fFov, m_pRenderer->GetWidth(), m_pRenderer->GetHeight()));
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPFindModule(part): the first module loaded in the game whose
// file name contains `part` (any case), as a path relative to the game
// folder when it lies in it, else the full path; nil when none does. The
// install guard looks for a Widescreen Fix ASI with it (InstallGuard.lua,
// LOCALIZATION_SPEC.md 1.9).
int CScriptObjectGame::NGPFindModule(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *szPart = NULL;
	if (!pH->GetParam(1, szPart) || !szPart || !szPart[0])
		return pH->EndFunctionNull();

	char szWant[MAX_PATH];
	strncpy(szWant, szPart, MAX_PATH - 1);
	szWant[MAX_PATH - 1] = 0;
	_strlwr(szWant);

	HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
	if (hSnap == INVALID_HANDLE_VALUE)
		return pH->EndFunctionNull();
	char szFound[MAX_PATH];
	szFound[0] = 0;
	MODULEENTRY32 me;
	me.dwSize = sizeof(me);
	for (BOOL bOk = Module32First(hSnap, &me); bOk; bOk = Module32Next(hSnap, &me))
	{
		char szName[MAX_PATH];
		strncpy(szName, me.szModule, MAX_PATH - 1);
		szName[MAX_PATH - 1] = 0;
		_strlwr(szName);
		if (strstr(szName, szWant))
		{
			strncpy(szFound, me.szExePath, MAX_PATH - 1);
			szFound[MAX_PATH - 1] = 0;
			break;
		}
	}
	CloseHandle(hSnap);
	if (!szFound[0])
		return pH->EndFunctionNull();

	char szDir[MAX_PATH];
	DWORD nDir = GetCurrentDirectoryA(MAX_PATH, szDir);
	if (nDir > 0 && nDir < MAX_PATH && strnicmp(szFound, szDir, nDir) == 0
		&& (szFound[nDir] == '\\' || szFound[nDir] == '/'))
		return pH->EndFunction(szFound + nDir + 1);
	return pH->EndFunction(szFound);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPEntityShadowMaps(entId, on): sets (on ~= 0) or clears the
// render flag ERF_CASTSHADOWMAPS of the entity, and nothing else. The sun
// then draws the entity into its own small shadow map and the shadow falls
// on the terrain and on receivers (Cry3DEngine ObjManDrawEntity.cpp). The
// Lua `entity:RenderShadow` sets four flags at once, among them
// ERF_CASTSHADOWVOLUME: the stencil path of a static model builds its edge
// connectivity on first use and frees the model's source triangles
// (CStatObj::RenderShadowVolumes), which a pickup must not pay for.
// Returns 1; nil without an entity. Used by PickupShadow.lua
// (PICKUP_SPEC "Shadow", CRYGAME_DLL_SPEC section 121).
int CScriptObjectGame::NGPEntityShadowMaps(IFunctionHandler *pH)
{
	int entId = 0, nOn = 0;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, nOn))
		return pH->EndFunctionNull();
	if (!m_pSystem)
		return pH->EndFunctionNull();
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entId);
	if (!pEnt)
		return pH->EndFunctionNull();
	pEnt->SetRndFlags(ERF_CASTSHADOWMAPS, nOn != 0);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::ApplyStormToEnvironment(IFunctionHandler * pH)
{
	CScriptObjectVector pVecOrigin(m_pScriptSystem,false);
	CScriptObjectVector pVecWindDirection(m_pScriptSystem,false);

	Vec3 vOrigin,vWind;
	float fRainAmount;

	pH->GetParam(1,pVecWindDirection);
	vWind=pVecWindDirection.Get();
	pH->GetParam(2,fRainAmount);

	// all these effects are client-side only
	IEntity *pEntity=NULL;
	CXClient *pClient=m_pGame->GetClient();

	if (pClient)
		pEntity=pClient->m_pISystem->GetLocalPlayer();

	if (pEntity)
	{
		if (pEntity->GetCamera())
		{
			IEntityCamera *pCamera=pEntity->GetCamera();
			Vec3 vPos=pEntity->GetCamera()->GetPos();
			if (m_p3DEngine->GetVisAreaFromPos(vPos)==NULL)
			{
				// enable rain only when the client is outdoor
				m_p3DEngine->SetRainAmount(fRainAmount);
				m_p3DEngine->SetWindForce(vWind);	
			}
		}
	}

	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::CreateExplosion(IFunctionHandler *pH)
{
	_SmartScriptObject pObj(m_pScriptSystem,true);
	_SmartScriptObject pTempObj(m_pScriptSystem,true);
	CScriptObjectVector oVec(m_pScriptSystem,true);

	Vec3 pos;
	float damage, rmin, rmax, radius, impulsive_pressure;
	float fDeafnessRadius=0.0f;
	float fDeafnessTime=0.0f;
	float fShakeFactor=1.0f;

	float	ImpactForceMul=45, ImpactForceMulFinal=62, ImpactForceMulFinalTorso=0;
	int nID=0;		// [NGP] was uninitialised (CRYGAME_DLL_SPEC 69)
	IEntity *shooter=0, *weapon=0;
	float rmin_occ = 0.1f;
	int nOccRes=0,nGrow=0;
	float fTerrainDefSize=0;
	INT_PTR nTerrainDecalId=0;
	int nCookie;
	int shooterSSID=0;
	pH->GetParam(1,*pObj);

	pObj->GetValue( "pos",*oVec );
	pos=oVec.Get();
	pObj->GetValue( "damage",damage );
	pObj->GetValue( "rmin",rmin );
	pObj->GetValue( "rmax",rmax );
	pObj->GetValue( "radius",radius );
	// give the explosion some control over the amount of shake which is being produced
	pObj->GetValue( "shake_factor", fShakeFactor);
	pObj->GetValue( "DeafnessRadius",fDeafnessRadius );
	pObj->GetValue( "DeafnessTime",fDeafnessTime );
	pObj->GetValue( "impulsive_pressure",impulsive_pressure );
	pObj->GetValue( "iImpactForceMul",ImpactForceMul);
	pObj->GetValue( "iImpactForceMulFinal",ImpactForceMulFinal);
	pObj->GetValue( "iImpactForceMulFinalTorso",ImpactForceMulFinalTorso);

	pObj->GetValue("rmin_occlusion", rmin_occ);
	pObj->GetValue("occlusion_res", nOccRes);
	pObj->GetValue("occlusion_inflate", nGrow);

	// [NGP] The shooter (CRYGAME_DLL_SPEC 69): the entity table in `shooter`,
	// else the entity id in `shooterid`, which is all hand grenades and
	// projectiles keep (BaseHandGrenade / BaseProjectile:Launch, saved with
	// them), else none. The SDK read the id of `shooter` only, into an
	// uninitialised nID, so a blast without that key named whatever entity the
	// stack held, and GameRules, the AI and the perks took it for the attacker.
	if (pObj->GetValue( "shooter",*pTempObj ) && pTempObj->GetValue("id",nID))		// it gets the EntityId from the Entity
		shooter=m_pEntitySystem->GetEntity(nID);
	else if (pObj->GetValue( "shooterid",nID ))
		shooter=m_pEntitySystem->GetEntity(nID);

	if(pObj->GetValue( "weapon",*pTempObj ))		// it gets the EntityId from the Entity
	{
		// [NGP] A weapon class table (the mutant's COVERRL, a grenade's
		// launcher) has no entity id: the shooter stands for it, as the SDK's
		// nID left by the shooter made it. Only a weapon entity that is gone
		// drops the blast.
		int nWeaponID=0;
		if (pTempObj->GetValue("id",nWeaponID))
		{
			weapon=m_pEntitySystem->GetEntity(nWeaponID);
			if (!weapon)
				return pH->EndFunction();
		}
		else
			weapon=shooter;
	}

	if(!pObj->GetValue("shooterSSID", shooterSSID))
		shooterSSID=-1;																	// no known shooter client id (e.g. vehicle explosion)

	pObj->GetUDValue("decal_id",nTerrainDecalId,nCookie);
	if(nTerrainDecalId && nCookie==USER_DATA_TEXTURE)
		pObj->GetValue("terrain_deform_size",fTerrainDefSize);

	m_pGame->CreateExplosion(pos,damage,rmin,rmax,radius,impulsive_pressure,fShakeFactor,fDeafnessRadius,fDeafnessTime,ImpactForceMul,
		ImpactForceMulFinal,ImpactForceMulFinalTorso,rmin_occ,nOccRes,nGrow, shooter,shooterSSID,weapon, fTerrainDefSize,nTerrainDecalId);
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::DrawLabel(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(3);
	CScriptObjectVector oVec(m_pScriptSystem,true);
	const char *szParam=NULL;
	float size;
	
	pH->GetParam(1,*oVec);
	pH->GetParam(2,size);

	string sStr;
	wstring swStr;

	const char *sStringKey = 0;
	if (pH->GetParam(3,sStringKey))
	{
		m_pGame->m_StringTableMgr.Localize( sStringKey,swStr );
	}

	if (!sStr.empty())
		szParam=sStr.c_str();

	if (szParam)
	{
		float clr[4];
		clr[0] = clr[1] = clr[2] =clr[3] = 1.f;
		if (m_pRenderer)
			m_pRenderer->DrawLabelEx(oVec.Get(),size,clr,true,true,szParam);
	}

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetInstantHit(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	_SmartScriptObject pObj(m_pScriptSystem,true);
	_SmartScriptObject pShooter(m_pScriptSystem,true);
	CScriptObjectVector oVec(m_pScriptSystem,true);

	IEntity *shooter;
	int nID;
	Vec3 pos, angles, dir;
	float fDistance;
	int res;

	pH->GetParam(1,*pObj);
	pObj->GetValue( "shooter",*pShooter );
	pShooter->GetValue("id",nID);
	shooter=m_pEntitySystem->GetEntity(nID);
	if(shooter==NULL)
	{
		TRACE("CScriptObjectSystem::GetInstantHit() shooter in nil");
		return pH->EndFunctionNull();
	}
	pObj->GetValue( "pos", *oVec );
	pos=oVec.Get();
	pObj->GetValue( "dir", *oVec );
	dir=oVec.Get();
	pObj->GetValue( "distance", fDistance );
	dir*=fDistance;
			
	IPhysicalEntity *skip=shooter->GetPhysics();
	ray_hit hit;
	res=m_pPhysicalWorld->RayWorldIntersection((const vectorf)pos,(const vectorf)dir, ent_all,	rwi_stop_at_pierceable,&hit,1, skip);
	
	if (res)
	{
		_SmartScriptObject pOut(m_pScriptSystem);
		CScriptObjectVector tVec(m_pScriptSystem);
		CScriptObjectVector tPos(m_pScriptSystem);
		CScriptObjectVector tRet(m_pScriptSystem);
		int nObjType;
		if (hit.pCollider)
		{
			IEntity *centycontact = (IEntity *)hit.pCollider->GetForeignData();
			if (centycontact)
			{
				nObjType=0;	// entity
				IScriptObject *pObj=centycontact->GetScriptObject();
				if(pObj)
					pOut->SetValue("target", pObj);
			}
			else
			{
				nObjType=1;	// stat obj
				pOut->SetToNull("target");
			}
		}else
		{
			nObjType=2; // terrain
			pOut->SetToNull("target");
		}
		pOut->SetValue("shooter", pShooter);
		pOut->SetValue("objtype", nObjType);
		tPos=(Vec3)hit.pt;
		pOut->SetValue("pos", *tPos);
		tVec=(Vec3)hit.n;
		pOut->SetValue("normal", *tVec);
		tRet=GetNormalized(dir);
		pOut->SetValue( "dir", *tRet );
		pOut->SetValue("target_material",m_pGame->m_XSurfaceMgr.GetMaterialBySurfaceID(hit.surface_idx));
		
		return pH->EndFunction(*pOut);
	}else
		return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetMeleeHit(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	_SmartScriptObject pObj(m_pScriptSystem,true);
	_SmartScriptObject pShooter(m_pScriptSystem,true);
	_SmartScriptObject pMeleeTarget(m_pScriptSystem,true);
	CScriptObjectVector oVec(m_pScriptSystem,true);

	IEntity *shooter;
	IEntity *target = NULL;
	int nID;
	Vec3 pos, angles, dir;
	float fDistance;

	pH->GetParam(1,*pObj);
	pObj->GetValue( "shooter",*pShooter);
	pShooter->GetValue("id",nID);
	shooter=m_pEntitySystem->GetEntity(nID);
	if(shooter==NULL)
	{
		TRACE("CScriptObjectSystem::GetMeleeHit() shooter in nil");
		return pH->EndFunctionNull();
	}
	pObj->GetValue( "pos", *oVec );
	pos=oVec.Get();
	pObj->GetValue( "dir", *oVec );
	dir=oVec.Get();
	dir.Normalize();
	pObj->GetValue( "distance", fDistance );
	dir*=fDistance;
	
	if (pObj->GetValue("melee_target", *pMeleeTarget))
	{
		pMeleeTarget->GetValue("id",nID);
		target=m_pEntitySystem->GetEntity(nID);
	}

	IPhysicalEntity *skip=shooter->GetPhysics();

	Vec3 boxCenter = pos + 0.5f * dir;
	Vec3 offset(0.5f * fDistance, 0.5f * fDistance, 0.5f * fDistance);
	IPhysicalEntity **pList;

	// get all entities in the hit box
	int num = m_pPhysicalWorld->GetEntitiesInBox(boxCenter-offset, boxCenter+offset, pList, ent_all);

	// move position to ensure that we calc piercability correct
	float radius = 1.f;

	pos = pos - GetNormalized(dir) * radius;
	dir += radius * GetNormalized(dir);

	int res = 0;
	ray_hit closestHit;

	// check each entity in the box			
	for (int i = 0; i < num; ++i)
	{
		IEntity* pEntity = ((IEntity*)pList[i]->GetForeignData(OT_ENTITY));
		// skip the shooter
		if (pEntity)
		{
			if (pEntity == shooter)
				continue;
		}

		if (target == NULL || target == pEntity || pEntity==NULL )
		{
			ray_hit hit;
			// cast a 'fat' line segment
			if (m_pPhysicalWorld->CollideEntityWithBeam(pList[i], pos, dir, 0.3f, &hit))
			{
				if (hit.dist <= fDistance+radius)
				{
					if (res == 0 || hit.dist < closestHit.dist)
					{
						closestHit = hit;
					}
					res = 1;
				}
			}
		}
	}

	if (res)
	{
		_SmartScriptObject pOut(m_pScriptSystem);
		CScriptObjectVector tVec(m_pScriptSystem);
		CScriptObjectVector tPos(m_pScriptSystem);
		CScriptObjectVector tRet(m_pScriptSystem);
		int nObjType;
		if (closestHit.pCollider)
		{
			IEntity *centycontact = (IEntity *)closestHit.pCollider->GetForeignData(OT_ENTITY);
			if (centycontact)
			{
				nObjType=0;	// entity
				IScriptObject *pObj=centycontact->GetScriptObject();
				if(pObj)
					pOut->SetValue("target", pObj);

				if (target != NULL && target != centycontact)
					pOut->SetToNull("target");
			}
			else
			{
				nObjType=1;	// stat obj
				pOut->SetToNull("target");
			}
		}else
		{
			nObjType=2; // terrain
			pOut->SetToNull("target");
		}

		pOut->SetValue("shooter", pShooter);
		pOut->SetValue("objtype", nObjType);
		tPos=(Vec3)closestHit.pt;
		pOut->SetValue("pos", *tPos);
		tVec=(Vec3)closestHit.n;
		pOut->SetValue("normal", *tVec);
		tRet=GetNormalized(dir);
		pOut->SetValue( "dir", *tRet );
		pOut->SetValue("target_material",m_pGame->m_XSurfaceMgr.GetMaterialBySurfaceID(closestHit.surface_idx));

		return pH->EndFunction(*pOut);
	}else
		return pH->EndFunctionNull();
}


//////////////////////////////////////////////////////////////////////
bool CScriptObjectGame::_GetProfileFileNames( IFunctionHandler *pH, string &outSystem, string &outGame, const char *insCallerName )
{ 
	outSystem="system.cfg";
	outGame="game.cfg";

	if(pH->GetParamCount()>0)		// use given profile name or don't use profiles 
	{
		CHECK_PARAMETERS(1);

		const char *sProfileName;
		pH->GetParam(1,sProfileName);

		if(!sProfileName || sProfileName=="")
		{
			m_pScriptSystem->RaiseError("%s profilename is nil or empty",insCallerName);
			return false;
		}

		// [NGP] Reject invalid profile names (path-traversal hardening)
		if (!NGP_IsValidProfileName(sProfileName))
		{
			m_pScriptSystem->RaiseError("%s profilename has invalid characters",insCallerName);
			return false;
		}

		string sName;

		// [NGP] mod-scoped profile cfg files (system.cfg, game.cfg)
		outSystem=string("Mods/FarCryNGPlus/profiles/")+sProfileName+"/"+sProfileName+"_"+outSystem;
		outGame=string("Mods/FarCryNGPlus/profiles/")+sProfileName+"/"+sProfileName+"_"+outGame;
	}
	return true;
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::RemoveConfiguration(IFunctionHandler *pH)
{
	string sSystemCfg("system.cfg"), sGameCfg("game.cfg");

	if(m_pGame->m_bDedicatedServer)
		return pH->EndFunction();

	if (m_pGame->m_bEditor)
		return pH->EndFunction();

	char *szProfileName = 0;
	pH->GetParam(1, szProfileName);

	// profile is already specified in the string
	m_pGame->RemoveConfiguration(sSystemCfg,sGameCfg,szProfileName);

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::LoadConfiguration(IFunctionHandler *pH)
{
	string sSystemCfg, sGameCfg;

	if(!_GetProfileFileNames(pH,sSystemCfg,sGameCfg,__FUNCTION__))
		return pH->EndFunction();

	// [NGP] A profile made by vanilla Far Cry, or before NGPlus kept the
	// cfgs in its own profile folder, has them only in Profiles/Player/:
	// load those. The next SaveConfiguration writes the NGPlus copy.
	if (pH->GetParamCount() > 0)
	{
		FILE *pFile = fxopen(sSystemCfg.c_str(), "rb");
		if (pFile)
			fclose(pFile);
		else
		{
			const char *sProfileName = 0;
			pH->GetParam(1, sProfileName);
			if (sProfileName)
			{
				sSystemCfg = string("Profiles/Player/") + sProfileName + "_system.cfg";
				sGameCfg = string("Profiles/Player/") + sProfileName + "_game.cfg";
			}
		}
	}
 
	//m_pScriptSystem->ExecuteFile(sSystemCfg.c_str(),true,true);
	//m_pScriptSystem->ExecuteFile(sGameCfg.c_str(),true,true);

	m_pGame->LoadConfiguration(sSystemCfg,sGameCfg);

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::LoadConfigurationEx(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);

	if (pH->GetParamCount() == 2)
	{
		char *szSystemConfig = 0;
		char *szGameConfig = 0;

		pH->GetParam(1, szSystemConfig);
		pH->GetParam(2, szGameConfig);

		if (szSystemConfig && szGameConfig)
		{
			m_pGame->LoadConfiguration(szSystemConfig, szGameConfig);
		}
		else if (szSystemConfig)
		{
			m_pGame->LoadConfiguration(szSystemConfig, "");
		}
		else if (szGameConfig)
		{
			m_pGame->LoadConfiguration("", szGameConfig);
		}
	}

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::SaveConfiguration(IFunctionHandler *pH)
{
	string sSystemCfg, sGameCfg;

	if(!_GetProfileFileNames(pH,sSystemCfg,sGameCfg,__FUNCTION__))
		return pH->EndFunction();

	if(m_pGame->m_bDedicatedServer)
		return pH->EndFunction();

	if (m_pGame->m_bEditor)
		return pH->EndFunction();

	char *szProfileName = 0;

	if (pH->GetParamCount() > 0)
	{
			pH->GetParam(1, szProfileName);
	}

	// [NGP] Create the profile folder (and its savegames/) BEFORE writing
	// the cfgs into it: for a brand-new profile the folder does not exist
	// yet, and writing first left the new profile without any cfg -- so it
	// never showed up in the Profiles list. ICryPak::MakeDir is recursive
	// (platform _mkdir creates one level only). The name guard keeps
	// MakeDir inside the profiles/ tree.
	if (NGP_IsValidProfileName(szProfileName))
	{
		string path = "Mods/FarCryNGPlus/profiles/";
		path += szProfileName;
		path += "/savegames/";
		ICryPak *pPak = m_pSystem ? m_pSystem->GetIPak() : NULL;
		if (pPak)
		{
			if (!pPak->MakeDir(path.c_str()) && m_pSystem->GetILog())
				m_pSystem->GetILog()->LogError("[NGP] Failed to create save dir: %s", path.c_str());
		}
	}

	// profile is already specified in the string
	m_pGame->SaveConfiguration(sSystemCfg.c_str(),sGameCfg.c_str(),NULL);

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::DrawHealthBar(IFunctionHandler *pH)
{
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::LoadScript(IFunctionHandler *pH)
{
	if(pH->GetParamCount()>0)
	{
		const char *sPath;
		if(pH->GetParam(1,sPath))
		{
			bool bForceReload=false;

			if(pH->GetParamCount()>1) pH->GetParam(2,bForceReload);
			
			return pH->EndFunction(m_pGame->ExecuteScript(sPath,bForceReload));
		}
	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::CreateRenderer(IFunctionHandler *pH)
{
	CScriptObjectRenderer *p=new CScriptObjectRenderer();
	m_vRenderersObjs.push_back(p);
	return pH->EndFunction(p->Create(m_pScriptSystem,m_pRenderer));
}

//////////////////////////////////////////////////////////////////////
//! Generates a sound event on radar
int CScriptObjectGame::SoundEvent(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(4);
	float fThreat,fRadius; //fInterest,
	int nID;
	CScriptObjectVector oVec(m_pScriptSystem,true);	

	pH->GetParam(1,*oVec);
	pH->GetParam(2,fRadius);
	pH->GetParam(3,fThreat);
	pH->GetParam(4,nID);
	Vec3d pos = oVec.Get();

	CXClient *pCli=m_pGame->GetClient();
	if(pCli)
	{
		pCli->SoundEvent((EntityId)nID,pos,fRadius,fThreat);
	}
	
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::CheckMap(IFunctionHandler *pH)
{
	char *szMapName = 0;
	char *szGameType = 0;

	if (pH->GetParamCount() > 0)
	{
		pH->GetParam(1, szMapName);
	}
	else
	{
		return pH->EndFunctionNull();
	}

	if (!szMapName)
	{
		return pH->EndFunctionNull();
	}

	if (strstr(szMapName, "/") || strstr(szMapName, "\\"))
	{
		return pH->EndFunctionNull();
	}

	string szMapPath = m_pGame->GetLevelsFolder() + "/" + szMapName;
	string szPak = szMapPath + "/*.pak";
 
	if (!m_pGame->OpenPacks(szPak.c_str()))
	{ 
		m_pGame->ClosePacks(szPak.c_str());
		return pH->EndFunctionNull();
	}

	if (pH->GetParamCount() == 1)
	{
		m_pGame->ClosePacks(szPak.c_str());

		return pH->EndFunction(1);
	}

	if (pH->GetParamCount() > 1)
	{
		pH->GetParam(2, szGameType);
	}

	string szXMLPath = szMapPath + "/LevelData.xml";

	XDOM::IXMLDOMDocumentPtr pLevelDataXML = m_pGame->GetSystem()->CreateXMLDocument();

	if(!pLevelDataXML->load(szXMLPath.c_str()))
	{
		m_pGame->ClosePacks(szPak.c_str());
		pLevelDataXML = 0;

		return pH->EndFunctionNull();
	}
	else if (!szGameType)
	{
		m_pGame->ClosePacks(szPak.c_str());
 
		return pH->EndFunction(1);
	}

	XDOM::IXMLDOMNodeListPtr pNodes;
	if(pLevelDataXML != NULL) 
	{
		XDOM::IXMLDOMNodeListPtr	pMissionTagList;
		XDOM::IXMLDOMNodePtr			pMissionTag;

		pMissionTagList = pLevelDataXML->getElementsByTagName("Missions");

		if (pMissionTagList)
		{				
			pMissionTagList->reset();
			pMissionTag = pMissionTagList->nextNode();

			XDOM::IXMLDOMNodeListPtr pMissionList;

			pMissionList = pMissionTag->getElementsByTagName("Mission");

			if (pMissionList)
			{
				pMissionList->reset();  

				XDOM::IXMLDOMNodePtr pMission;

				while (pMission = pMissionList->nextNode())
				{						 
					XDOM::IXMLDOMNodePtr pName = pMission->getAttribute("Name");

#if defined(LINUX)
					RemoveCRLF(szGameType);
#endif
					if(stricmp(szGameType, pName->getText()) == 0)
					{
						m_pGame->ClosePacks(szPak.c_str());

						return pH->EndFunction(1);
					}
				} 

				pH->EndFunctionNull();
			} 
		}
	}

	m_pGame->ClosePacks(szPak.c_str());

	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetMapDefaultMission(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);

	char *szMapName = 0;

	if (!pH->GetParam(1, szMapName))
	{
		return pH->EndFunctionNull();
	}

	if (!strlen(szMapName))
	{
		return pH->EndFunctionNull();
	}

	if (strstr(szMapName, "/") || strstr(szMapName, "\\"))
	{
		return pH->EndFunctionNull();
	}

	string szMapPath = m_pGame->GetLevelsFolder() + "/" + szMapName;
	string szPak = szMapPath + "/*.pak";

	if (!m_pGame->OpenPacks(szPak.c_str()))
	{ 
		m_pGame->ClosePacks(szPak.c_str());
		return pH->EndFunctionNull();
	}

	string szXMLPath = szMapPath + "/LevelData.xml";

	XDOM::IXMLDOMDocumentPtr pLevelDataXML = m_pGame->GetSystem()->CreateXMLDocument();

	if(!pLevelDataXML->load(szXMLPath.c_str()))
	{
		m_pGame->ClosePacks(szPak.c_str());
		pLevelDataXML = 0;

		return pH->EndFunctionNull();
	}

	XDOM::IXMLDOMNodeListPtr pNodes;
	if(pLevelDataXML != NULL)
	{
		XDOM::IXMLDOMNodeListPtr	pMissionTagList;
		XDOM::IXMLDOMNodePtr			pMissionTag;

		pMissionTagList = pLevelDataXML->getElementsByTagName("Missions");

		if (pMissionTagList)
		{				
			pMissionTagList->reset();
			pMissionTag = pMissionTagList->nextNode();

			XDOM::IXMLDOMNodeListPtr pMissionList;

			pMissionList = pMissionTag->getElementsByTagName("Mission");

			if (pMissionList)
			{
				pMissionList->reset();

				XDOM::IXMLDOMNodePtr pMission;

				while (pMission = pMissionList->nextNode())
				{						 
					XDOM::IXMLDOMNodePtr pName = pMission->getAttribute("Name");

					if (pName->getText())
					{
						m_pGame->ClosePacks(szPak.c_str());

						return pH->EndFunction(pName->getText());
					}
				}
			}
		}
	}

	m_pGame->ClosePacks(szPak.c_str());

	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::CleanUpLevel(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);

	m_pEntitySystem->EnableClient(false);
	m_pEntitySystem->EnableServer(false);
	m_pGame->MarkClientForDestruct();
	m_pGame->ShutdownServer();

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::SavePlayerPos(IFunctionHandler *pH)
{
	const char *sName = NULL;
	const char *sDesc = NULL;
	pH->GetParam(1,sName);
	pH->GetParam(2,sDesc);

	if (sName)
		m_pGame->DevMode_SavePlayerPos( 0,sName,sDesc );

	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::LoadPlayerPos(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *sName;
	if (pH->GetParam(1,sName))
	{
		m_pGame->DevMode_LoadPlayerPos( 0,sName );
	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::PlaySubtitle(IFunctionHandler * pH)
{
	CHECK_PARAMETERS(1);
	int nCookie=0;
	ISound *pSound=NULL;
	
	if(pH->GetParamUDVal(1,(USER_DATA &)pSound,nCookie) && pSound && (nCookie==USER_DATA_SOUND))	//AMD Port
	{
		m_pGame->PlaySubtitle(pSound);
	}
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetModsList(IFunctionHandler * pH)
{	
	CGameMods *pMods=m_pGame->GetModsList();

	if(!pMods)
		return pH->EndFunctionNull();				// game was not Inited

	_SmartScriptObject pObj(m_pScriptSystem);

	// [marco] add default FC mod.
	int n=1;
	_SmartScriptObject pModDesc(m_pScriptSystem);	
	pModDesc->SetValue("Title","- FarCry -");
	pModDesc->SetValue("Name","FarCry");	
	pModDesc->SetValue("Version","1.4.0.0");
	pModDesc->SetValue("Author","Crytek");	
	pModDesc->SetValue("Website","$2www.crytek.com");	
	pModDesc->SetValue("Description","This is the normal FarCry game. \nLoad this in case you got another mod loaded,\nand you want to switch back to normal FarCry.");	
	pModDesc->SetValue("Folder","");	
	if ((!pMods->GetCurrentMod()) || (stricmp(pMods->GetCurrentMod(),"FarCry")==0))
	{
		pModDesc->SetValue("CurrentMod",true);
	}
	pObj->SetAt(n, pModDesc);

	if (pMods->m_mods.empty())
		return pH->EndFunction(pObj);

	n++;
	for (lstModsIt it=pMods->m_mods.begin();it!=pMods->m_mods.end();it++,n++)
	{	
		SGameModDescription *pMod=(*it);
		char szTemp[256];
		pMod->version.ToString(szTemp);
		_SmartScriptObject pModDesc1(m_pScriptSystem);
		pModDesc1->SetValue("Title",pMod->sTitle.c_str());
		pModDesc1->SetValue("Name",pMod->sName.c_str());
		pModDesc1->SetValue("Author",pMod->sAuthor.c_str());	
		pModDesc1->SetValue("Version",szTemp);
		pModDesc1->SetValue("Folder",pMod->sFolder.c_str());
		pModDesc1->SetValue("Website",pMod->sWebsite.c_str());
		pModDesc1->SetValue("Description",pMod->sDescription.c_str());
		if (stricmp(pMods->GetCurrentMod(),pMod->sName.c_str())==0)
		{
			pModDesc1->SetValue("CurrentMod",true);
		}
		pObj->SetAt(n, pModDesc1);
	}

	return pH->EndFunction(pObj);
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::LoadMOD(IFunctionHandler * pH)
{
	const char *sName = NULL;
	bool bNeedsRestart;
	if (!pH->GetParam(1,sName))
		return (pH->EndFunctionNull());
	if (!pH->GetParam(2,bNeedsRestart))
		bNeedsRestart=false;

	if (sName)
	{
		if (m_pGame->GetModsInterface()->SetCurrentMod(sName,bNeedsRestart))
		{
			m_pGame->GetSystem()->GetILog()->Log("MOD %s loaded successfully",sName);
		}
		else
			m_pGame->GetSystem()->GetILog()->Log("MOD %s cannot be loaded",sName);
	}

	return (pH->EndFunction());
}


//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetCurrentModName(IFunctionHandler * pH)
{
	CGameMods *pMods=m_pGame->GetModsList();

	if(!pMods)
		return pH->EndFunctionNull();				// game was not Inited

	assert(pMods->GetCurrentMod());

	return pH->EndFunction(pMods->GetCurrentMod());
}

//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::EnableQuicksave(IFunctionHandler * pH)
{
	CHECK_PARAMETERS(1);
	bool bEnable;

	pH->GetParam(1,bEnable);
	m_pGame->AllowQuicksave(bEnable);

	return pH->EndFunction();
}

// AMSA ForEveR
//////////////////////////////////////////////////////////////////////////
int CScriptObjectGame::GetServerIP(IFunctionHandler * pH)
{	
	if (!m_pGame->IsMultiplayer() || !m_pGame->GetModuleState(EGameServer))
		pH->EndFunction(GetISystem()->GetINetwork()->GetUBIGameServerIP(true));
	
	if	(m_pGame->IsServer() && m_pGame->m_pServer->m_pIServer->GetServerType()==eMPST_UBI)
	{
		const char *szIp=GetISystem()->GetINetwork()->GetUBIGameServerIP(false);
		if (!szIp)
		{
			float fDiff=m_pSystem->GetITimer()->GetCurrTime()-m_fLastServerRefresh;
			//m_pSystem->GetILog()->Log("refresh diff=%0.2f",fDiff);
			if (fDiff>7)
			{							
				m_pScriptSystem->BeginCall("NewUbisoftClient","RefreshNETServerList");
				m_pScriptSystem->EndCall();
				m_fLastServerRefresh=m_pSystem->GetITimer()->GetCurrTime();
			}
			return pH->EndFunction("Refreshing server list...");
		}
		return pH->EndFunction(szIp);
	}

	return pH->EndFunction(GetISystem()->GetINetwork()->GetUBIGameServerIP(true));
}

//////////////////////////////////////////////////////////////////////
// [NGP] Ballistics V2 — bullet snapshot management & hit processing.
// Lua spawns the Bullet entity (registered Lua entity class), then immediately
// calls NGPCacheBulletSnapshot to associate the bullet with the shooter's
// current weapon firemode params. On per-tick lookahead raycast hit, Lua calls
// NGPApplyBulletHit which resolves the snapshot and runs the vanilla hit
// pipeline (decals, materials, headshot, OnDamage). NGPReleaseBulletSnapshot
// frees the snapshot from the bullet entity's OnRemove. See BALLISTICS_V2_SPEC.md.
//////////////////////////////////////////////////////////////////////

// File-scope storage. Keyed by Bullet entity id (EntityId, treated as int for
// std::map portability). Snapshot is a value, copied in/out.
static std::map<int, FireParamsSnapshot> g_BulletSnapshots;

// [NGP] Adrenaline: AI firearm shots fly as bullets while on
// (Game:NGPSetEnemyBullets; CWeaponClass::Fire reads it). ADRENALINE_SPEC.md.
static bool g_bNGPEnemyBullets = false;

bool NGP_EnemyBulletsOnCPP()
{
	return g_bNGPEnemyBullets;
}

// [NGP] C++ entry point for clearing the bullet snapshot map. Called from
// GameLoading.cpp::LoadFromStream and Game.cpp::LoadLevelCS so the map is
// flushed even if the Lua-side hook (MaterialTags.lua first-tick) doesn't
// run before stale EntityIds get reused by the entity system. A level load
// also ends enemy bullets (the Adrenaline effect does not outlive it).
void NGP_ClearBulletSnapshotsCPP()
{
	g_BulletSnapshots.clear();
	g_bNGPEnemyBullets = false;
}

// Helper: resolve EntityId -> CPlayer*.
static CPlayer *NGP_GetPlayerByEntityId(IEntitySystem *pES, int entId)
{
	if (!pES) return NULL;
	IEntity *pEnt = pES->GetEntity((EntityId)entId);
	if (!pEnt) return NULL;
	IEntityContainer *pCnt = pEnt->GetContainer();
	if (!pCnt) return NULL;
	CPlayer *pPlayer = NULL;
	if (!pCnt->QueryContainerInterface(CIT_IPLAYER, (void**)&pPlayer))
		return NULL;
	return pPlayer;
}

//////////////////////////////////////////////////////////////////////
// [NGP] Character decals (CRYGAME_DLL_SPEC section 82).
// Game:NGPCharDecalLod(entId, scale) -> the scale kept: the body of a
// player or an AI that carries decals draws its LODs scale times farther
// (CPlayer::OnDraw), the largest scale given, 1 .. 64; nil off a player /
// AI or for a scale out of range.
int CScriptObjectGame::NGPCharDecalLod(IFunctionHandler *pH)
{
	int entId = 0;
	float fScale = 1.0f;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, fScale))
		return pH->EndFunctionNull();
	if (!(fScale >= 1.0f && fScale <= 64.0f))	// a NaN fails too
		return pH->EndFunctionNull();
	CPlayer *pPlayer = NGP_GetPlayerByEntityId(m_pEntitySystem, entId);
	if (!pPlayer)
		return pH->EndFunctionNull();
	if (fScale > pPlayer->m_fNGPDecalLodScale)
		pPlayer->m_fNGPDecalLodScale = fScale;
	return pH->EndFunction(pPlayer->m_fNGPDecalLodScale);
}

//////////////////////////////////////////////////////////////////////
// Cache fire-params snapshot for an already-spawned bullet entity.
// Usage: Game:NGPCacheBulletSnapshot(bulletId, shooterId [, shots])
// Returns 1 on success, 0 if shooter or weapon invalid.
// [NGP] `shots` (an enemy bullet, NGP_Bullet:SpawnEnemy): the rounds of the
// catch-up shot it carries (damage x shots, as the hitscan ray), and none of
// the fire side effects below: CWeaponClass::Fire spawned it and goes on to
// stamp the shot itself. See ADRENALINE_SPEC.md "Enemy bullets".
int CScriptObjectGame::NGPCacheBulletSnapshot(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 2)
		return pH->EndFunction(0);
	int bulletId = 0, shooterId = 0, shots = 0;
	pH->GetParam(1, bulletId);
	pH->GetParam(2, shooterId);
	if (pH->GetParamCount() >= 3)
		pH->GetParam(3, shots);

	CPlayer *pShooter = NGP_GetPlayerByEntityId(m_pEntitySystem, shooterId);
	if (!pShooter) return pH->EndFunction(0);

	CWeaponClass *pWeapon = pShooter->GetSelectedWeapon();
	if (!pWeapon) return pH->EndFunction(0);

	int firemode = pShooter->m_stats.firemode;
	WeaponParams *params = pWeapon->GetFireModeParams(firemode);
	if (!params) return pH->EndFunction(0);

	FireParamsSnapshot snap;
	snap.nDamage                   = params->nDamage;
	snap.fDamageDropPerMeters      = params->fDamageDropPerMeters;
	snap.iImpactForceMul           = params->iImpactForceMul;
	snap.iImpactForceMulFinal      = params->iImpactForceMulFinal;
	snap.iImpactForceMulFinalTorso = params->iImpactForceMulFinalTorso;
	snap.iDeathAnim                = params->iDeathAnim;
	snap.iFireModeType             = params->iFireModeType;
	snap.shooterId                 = shooterId;
	snap.weaponClassId             = pWeapon->GetID();
	snap.firemode                  = firemode;
	{
		// [NGP] Weapon tiers: the shooter's mods at spawn (see WEAPON_TIERS_SPEC.md).
		WeaponInfo &swi = pShooter->GetWeaponInfo();
		snap.fDamageMul = swi.fNGPDamageMul;
		snap.fRangeMul  = (swi.fNGPRangeMul > 0.0f) ? swi.fNGPRangeMul : 1.0f;
	}
	snap.fShots = (shots > 0) ? (float)shots : 1.0f;

	// [NGP] Defensive prune: walk the map and erase any entries whose Bullet
	// entity no longer exists. Engine-side teardown frees Bullet entities via
	// paths that bypass Lua Server.OnRemove (level transitions, save-discard,
	// certain state-machine fast paths in vanilla Bullet). Without this prune,
	// stale entries accumulated unboundedly -- in extended play sessions we
	// observed 14+ stale entries followed by a 0xC0000005 access violation in
	// an unknown module (likely a deref of a freed bullet entity reachable
	// from another iteration site). Per-cache prune is O(N), N stays small
	// (typical bullets in flight 1-20). NGPClearBulletSnapshots from
	// MaterialTags.lua at level transition remains as a coarse net.
	if (m_pEntitySystem)
	{
		std::map<int, FireParamsSnapshot>::iterator pit = g_BulletSnapshots.begin();
		while (pit != g_BulletSnapshots.end())
		{
			if (!m_pEntitySystem->GetEntity((EntityId)pit->first))
			{
				std::map<int, FireParamsSnapshot>::iterator dead = pit++;
				g_BulletSnapshots.erase(dead);
			}
			else
			{
				++pit;
			}
		}
	}

	// [NGP] Leak guard: if the slot already has a snapshot at this id AFTER
	// the prune above, OnRemove was missed for the previous bullet AND the
	// engine has reused the EntityId for the new bullet within the same tick.
	// Rare; we still overwrite (newer bullet wins).
	if (g_BulletSnapshots.find(bulletId) != g_BulletSnapshots.end())
	{
		m_pSystem->GetILog()->LogError("[NGP] BulletSnapshot leak: bulletId=%d already in map (size=%d)",
		                                bulletId, (int)g_BulletSnapshots.size());
	}
	g_BulletSnapshots[bulletId] = snap;

	// [NGP] Enemy bullet: CWeaponClass::Fire is still running for this shot
	// and does the stamp, the fire pose and (through its return value) the
	// mounted / vehicle fire events itself.
	if (shots > 0)
		return pH->EndFunction(1);

	// [NGP] Update the shooter's fireLastShot timestamp -- vanilla Fire() does
	// this at line 1206 (end of raycast loop), but our ballistics path exits
	// Fire() early via Server.OnFire returning nil, BEFORE that update. Without
	// this, the next-frame rate check (currTime - fireLastShot < fFireRate) is
	// always true and the weapon fires every frame (entire mag in <1s).
	WeaponInfo &wi = pShooter->GetWeaponInfo();
	wi.fireLastShot = m_pSystem->GetITimer()->GetCurrTime();

	// [NGP] Same reason: vanilla Fire() sets pPlayer->m_bWeaponJustFired = true
	// at line 1203, AFTER ScriptOnFire. Returning nil from Server:OnFire skips
	// that. The flag is read by XPlayer.cpp:3311 to trigger the per-shot fire
	// animation (weapon recoil pose, muzzle flash timing).
	pShooter->m_bWeaponJustFired = true;

	// [NGP] Mounted-weapon fire animation dispatch. XPlayer::UpdateWeapon
	// (XPlayer.cpp:2911+) sends ScriptEvent_Fire,1 to m_pMountedWeapon ONLY
	// when Fire() returned a non-zero bullet count. Our path makes Fire()
	// return false (= 0 bullets) so the dispatch is missed -- the tripod
	// minigun's "default" fire animation (barrel spin) never starts. Same for
	// vehicle weapons via m_pVehicle->WeaponState. Replicate both here.
	if (pShooter->m_pMountedWeapon)
	{
		pShooter->m_pMountedWeapon->SendScriptEvent(ScriptEvent_Fire, 1);
	}
	else if (pShooter->GetVehicle())
	{
		pShooter->GetVehicle()->WeaponState((EntityId)shooterId, true, wi.iFireMode);
	}

	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// Drop snapshot. Called from Bullet entity OnRemove.
// Usage: Game:NGPReleaseBulletSnapshot(bulletId)
int CScriptObjectGame::NGPReleaseBulletSnapshot(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 1)
		return pH->EndFunction(0);
	int bulletId = 0;
	pH->GetParam(1, bulletId);
	std::map<int, FireParamsSnapshot>::iterator it = g_BulletSnapshots.find(bulletId);
	if (it != g_BulletSnapshots.end())
	{
		g_BulletSnapshots.erase(it);
		return pH->EndFunction(1);
	}
	return pH->EndFunction(0);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Drop ALL snapshots. Called from Lua on level transition (the per-
// bullet OnRemove path is normally enough, but engine-side level teardown
// may free Bullet entities without firing Lua OnRemove). Returns count of
// snapshots dropped.
//
// Usage: local n = Game:NGPClearBulletSnapshots()
int CScriptObjectGame::NGPClearBulletSnapshots(IFunctionHandler *pH)
{
	int n = (int)g_BulletSnapshots.size();
	if (n > 0)
	{
		m_pSystem->GetILog()->Log("[NGP] Clearing %d bullet snapshot(s) at level transition", n);
		g_BulletSnapshots.clear();
	}
	return pH->EndFunction(n);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPLoadingSave() -> 1 while CXGame loads a save (the entities
// are spawned and their scripts put into their saved states), nil
// otherwise. A body's Dead state entered then is a saved body's, not a
// death (BODY_DISCOVERY_SPEC.md "Saves", CRYGAME_DLL_SPEC.md section 93).
int CScriptObjectGame::NGPLoadingSave(IFunctionHandler *pH)
{
	if (m_pGame && m_pGame->IsLoadingLevelFromFile())
		return pH->EndFunction(1);
	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPAISeesPoint(fx, fy, fz, tx, ty, tz, skipId, targetId) -> 1
// when an AI at f sees the point t by the AI's own rules (foliage and the
// level's occlusion planes hide it, NGPAISight.cpp), nil otherwise or on
// bad input. skipId: the looker (its physics skipped); targetId: the
// entity at t (its own parts do not hide it). BODY_DISCOVERY_SPEC.md
// "Foliage", CRYGAME_DLL_SPEC.md section 94.
int CScriptObjectGame::NGPAISeesPoint(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 6)
		return pH->EndFunctionNull();
	float f[6] = { 0, 0, 0, 0, 0, 0 };
	for (int i = 0; i < 6; i++)
	{
		if (!pH->GetParam(i + 1, f[i]) || !_finite(f[i]))
			return pH->EndFunctionNull();
	}
	int nSkip = 0, nTarget = 0;
	if (pH->GetParamCount() >= 7)
		pH->GetParam(7, nSkip);
	if (pH->GetParamCount() >= 8)
		pH->GetParam(8, nTarget);
	if (!m_pPhysicalWorld)
		return pH->EndFunctionNull();
	IPhysicalEntity *pSkip = NULL;
	IPhysicalEntity *pSkip2 = NULL;
	if (m_pEntitySystem)
	{
		IEntity *pE = nSkip ? m_pEntitySystem->GetEntity((EntityId)nSkip) : NULL;
		if (pE) pSkip = pE->GetPhysics();
		IEntity *pT = nTarget ? m_pEntitySystem->GetEntity((EntityId)nTarget) : NULL;
		if (pT) pSkip2 = pT->GetPhysics();
	}
	Vec3 from(f[0], f[1], f[2]);
	Vec3 to(f[3], f[4], f[5]);
	if (NGP_AISeesPoint(m_pGame ? m_pGame->GetLevelName() : "", m_pPhysicalWorld, from, to, pSkip, pSkip2))
		return pH->EndFunction(1);
	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
// Wraps RayWorldIntersection. Returns Lua hit table with the rich ray_hit
// fields the vanilla hitscan uses (pos / normal / dist / target_id /
// surface_idx / partid / objecttype). Returns nil on no hit.
//
// We pass origin and step as 6 separate floats (cleaner than vector tables
// from Lua side, no extra _SmartScriptObject allocation per call).
//
// Usage: local hit = Game:NGPRayCast(ox, oy, oz, sx, sy, sz, skipEntId, skipEntId2)
//        skipEntId2 is optional (pass 0 / nil to omit). Used to skip the shooter's
//        vehicle when firing a mounted MG -- the bullet spawns at the vehicle's
//        muzzle helper, often inside the hull / glass collider, and would
//        otherwise immediately self-hit.
//        if hit then ... hit.target_id, hit.surface_idx, hit.partid ... end
int CScriptObjectGame::NGPRayCast(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 7)
		return pH->EndFunctionNull();
	float ox=0, oy=0, oz=0, sx=0, sy=0, sz=0;
	int skipEntId = 0;
	int skipEntId2 = 0;
	pH->GetParam(1, ox);
	pH->GetParam(2, oy);
	pH->GetParam(3, oz);
	pH->GetParam(4, sx);
	pH->GetParam(5, sy);
	pH->GetParam(6, sz);
	pH->GetParam(7, skipEntId);
	if (pH->GetParamCount() >= 8)
		pH->GetParam(8, skipEntId2);

	// [NGP] Reject non-finite ray params before they reach the BVH traversal.
	// An uninitialised Lua-side step vector (e.g. bullet just spawned, no velocity
	// snapshot yet) would otherwise drive RayWorldIntersection into NaN math and
	// can recurse / assert inside CryPhysics.
	if (!_finite(ox) || !_finite(oy) || !_finite(oz) ||
	    !_finite(sx) || !_finite(sy) || !_finite(sz))
		return pH->EndFunctionNull();

	if (!m_pPhysicalWorld)
		return pH->EndFunctionNull();

	IPhysicalEntity *skip = NULL;
	IPhysicalEntity *skip2 = NULL;
	if (skipEntId != 0 && m_pEntitySystem)
	{
		IEntity *pSkip = m_pEntitySystem->GetEntity((EntityId)skipEntId);
		if (pSkip) skip = pSkip->GetPhysics();
	}
	if (skipEntId2 != 0 && m_pEntitySystem)
	{
		IEntity *pSkip2 = m_pEntitySystem->GetEntity((EntityId)skipEntId2);
		if (pSkip2) skip2 = pSkip2->GetPhysics();
	}

	Vec3 origin(ox, oy, oz);
	Vec3 step(sx, sy, sz);

	// [NGP] Match vanilla CWeaponClass::Fire() raycast pattern (WeaponClass.cpp:1050):
	// MULTIPLE hit slots + rwi_separate_important_hits. With a single slot the engine
	// could leave slot 0 empty when the closest hit is a "non-important" surface (e.g.
	// terrain) but no important hit was found — caller observed bullets passing
	// through NPC limbs because the limb's articulated-body collider didn't land in
	// the single slot. Iterate all 8 slots and pick the first valid hit.
	//
	// Known limitation: NPC hands and feet have articulated sub-colliders that don't
	// register thin-ray hits — bullets pass through them without damage. Vanilla
	// hitscan exhibits similar behavior (damage on lower-leg collider can read as
	// "foot hit" visually, but the foot bone itself is not ray-detectable). Major
	// limbs (shoulder / forearm / thigh / shin) work correctly.
	const int kMaxHits = 8;
	ray_hit hits[kMaxHits];
	memset(hits, 0, sizeof(hits));
	int res = m_pPhysicalWorld->RayWorldIntersection((const vectorf)origin,
	                                                  (const vectorf)step,
	                                                  ent_all,
	                                                  rwi_separate_important_hits,
	                                                  hits, kMaxHits, skip, skip2);
	if (res <= 0)
		return pH->EndFunctionNull();

	// [NGP] CLOSEST valid slot — not the first by index. With rwi_separate_important_hits
	// the engine returns "important" hits first by sorting flag, NOT by distance.
	// Empirically observed: slot 0 may contain a no-entity static collider at dist 2.49m
	// while slot 1 contains the NPC entity at dist 2.23m (closer). Picking slot 0
	// misses the NPC entirely. Iterate all slots, track the closest one that isn't
	// the shooter, and return that.
	ray_hit *pBest = NULL;
	float bestDist = 1e9f;
	for (int i = 0; i < kMaxHits; i++)
	{
		ray_hit &h = hits[i];
		if (h.dist <= 0 || !h.pCollider) continue;

		// Belt-and-braces self-skip. The skip params above filter by physics
		// pointer (pEntity->GetPhysics()), but a single entity can have MULTIPLE
		// physics bodies (player living capsule + character mesh; vehicle hull +
		// child colliders). Hitting an auxiliary collider bypasses the pointer
		// skip, causing self-damage / windshield hits when the bullet spawns
		// near or inside the entity.
		if (skipEntId != 0 || skipEntId2 != 0)
		{
			IEntity *pHitEnt = (IEntity *)h.pCollider->GetForeignData();
			if (pHitEnt)
			{
				int hitId = (int)pHitEnt->GetId();
				if (hitId == skipEntId || hitId == skipEntId2)
					continue;
			}
		}

		if (h.dist < bestDist)
		{
			bestDist = h.dist;
			pBest = &h;
		}
	}
	if (!pBest)
		return pH->EndFunctionNull();
	ray_hit &hit = *pBest;

	// Build Lua hit table. Use vector wrappers for vec3 fields so Lua side
	// gets {x,y,z} sub-tables consistent with the rest of the engine.
	_SmartScriptObject pTable(m_pScriptSystem);
	CScriptObjectVector vPos(m_pScriptSystem);
	CScriptObjectVector vNorm(m_pScriptSystem);
	vPos  = (Vec3d)hit.pt;
	vNorm = (Vec3d)hit.n;

	pTable->BeginSetGetChain();
	pTable->SetValueChain("pos",         vPos);
	pTable->SetValueChain("normal",      vNorm);
	pTable->SetValueChain("dist",        hit.dist);
	pTable->SetValueChain("surface_idx", hit.surface_idx);
	pTable->SetValueChain("partid",      hit.partid);

	// [NGP] The terrain is CryPhysics' heightfield entity, one per world: physical
	// id -1 (GetPhysicalEntityById(-1) returns it), and RayWorldIntersection puts
	// its hit in slot 0 with bTerrain = 1 (CryPhysics physicalworld.cpp). It has
	// no foreign data, so the checks below took it for a static object and Lua
	// could not tell the ground (Penetrator pierce, foliage pass-through in
	// Bullet.lua). Either sign makes it OT_TERRAIN. CRYGAME_DLL_SPEC section 52.
	IPhysicalEntity *pTerrain = m_pPhysicalWorld->GetPhysicalEntityById(-1);
	bool bTerrain = (pTerrain != NULL && hit.pCollider == pTerrain)
	             || (pBest == &hits[0] && hits[0].bTerrain != 0);

	int objtype = OT_TERRAIN;
	int targetId = 0;
	if (hit.pCollider && !bTerrain)
	{
		int physType = hit.pCollider->GetiForeignData();
		if (physType == OT_STAT_OBJ)
		{
			objtype = OT_STAT_OBJ;
		}
		else
		{
			IEntity *pEntHit = (IEntity *)hit.pCollider->GetForeignData();
			if (pEntHit && !pEntHit->IsGarbage())
			{
				objtype = OT_ENTITY;
				targetId = (int)pEntHit->GetId();
			}
			else
			{
				objtype = OT_STAT_OBJ;
			}
		}
	}
	pTable->SetValueChain("objtype",   objtype);
	pTable->SetValueChain("target_id", targetId);
	pTable->EndSetGetChain();

	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] CRYGAME_DLL_SPEC section 116: the gun in a living character's hands
// that the segment meets (NGPHeldWeaponRay.cpp). The player's bullets ask it
// each step (WEAPON_KNOCKOUT_SPEC.md): no ray of the physical world meets a
// held gun, the model is bound to its bone for drawing only.
//
// Usage: local h = Game:NGPRayHeldWeapon(ox, oy, oz, sx, sy, sz, skipId [, pad [, mesh]])
//        pad: m the model's box grows by when the box decides (mesh 0);
//        mesh: 1 (default) the model's triangles decide, 0 its box.
//        h.target_id (the holder), h.pos, h.normal (facing the shot),
//        h.dist (m from the origin), h.mesh (1 a triangle, 0 the box: no
//        mesh read); nil: no gun on the segment, or bad numbers.
int CScriptObjectGame::NGPRayHeldWeapon(IFunctionHandler *pH)
{
	int nArgs = pH->GetParamCount();
	if (nArgs < 6 || !m_pPhysicalWorld || !m_pEntitySystem)
		return pH->EndFunctionNull();
	float f[6] = { 0, 0, 0, 0, 0, 0 };
	for (int i = 0; i < 6; i++)
	{
		pH->GetParam(i + 1, f[i]);
		if (!_finite(f[i]))
			return pH->EndFunctionNull();
	}
	int nSkip = 0;
	float fPad = 0.0f;
	int bMesh = 1;
	if (nArgs >= 7)
		pH->GetParam(7, nSkip);
	if (nArgs >= 8)
		pH->GetParam(8, fPad);
	if (nArgs >= 9)
		pH->GetParam(9, bMesh);
	if (!_finite(fPad) || fPad < 0.0f)
		fPad = 0.0f;
	if (fPad > 0.5f)
		fPad = 0.5f;
	SNGPHeldWeaponHit hit;
	if (!NGP_RayHeldWeapon(m_pEntitySystem, m_pPhysicalWorld, Vec3(f[0], f[1], f[2]), Vec3(f[3], f[4], f[5]),
			nSkip, fPad, bMesh ? 1 : 0, hit))
		return pH->EndFunctionNull();
	_SmartScriptObject pTable(m_pScriptSystem);
	CScriptObjectVector vPos(m_pScriptSystem);
	CScriptObjectVector vNorm(m_pScriptSystem);
	vPos = (Vec3d)hit.vPos;
	vNorm = (Vec3d)hit.vNormal;
	pTable->SetValue("target_id", hit.nEntityId);
	pTable->SetValue("pos", vPos);
	pTable->SetValue("normal", vNorm);
	pTable->SetValue("dist", hit.fDist);
	pTable->SetValue("mesh", hit.nMesh);
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// Resolve snapshot for a bullet, build SWeaponHit, run ProcessBulletHit
// on the shooter's original weapon class. The hit table from Lua mirrors
// the table NGPRayCast returns, plus a `dist` field that Lua MUST overwrite
// with the bullet's TOTAL traveled distance (for damage drop) before calling
// us — the raycast's per-segment dist is not the right value.
//
// Usage: Game:NGPApplyBulletHit(bulletId, hitTable)
// Returns 1 on success, 0 on snapshot lost / weapon class lost / shooter gone.
int CScriptObjectGame::NGPApplyBulletHit(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 2)
		return pH->EndFunction(0);
	int bulletId = 0;
	_SmartScriptObject hitTable(m_pScriptSystem);
	pH->GetParam(1, bulletId);
	if (!pH->GetParam(2, hitTable))
		return pH->EndFunction(0);

	std::map<int, FireParamsSnapshot>::iterator it = g_BulletSnapshots.find(bulletId);
	if (it == g_BulletSnapshots.end())
		return pH->EndFunction(0);
	const FireParamsSnapshot &snap = it->second;

	// Shooter entity must still exist for hit.shooter pointer.
	IEntity *pShooterEnt = m_pEntitySystem ? m_pEntitySystem->GetEntity((EntityId)snap.shooterId) : NULL;
	if (!pShooterEnt)
		return pH->EndFunction(0);

	// Resolve original CWeaponClass via stored class id (long-lived global).
	CWeaponSystemEx *pWS = m_pGame ? m_pGame->GetWeaponSystemEx() : NULL;
	if (!pWS)
		return pH->EndFunction(0);
	CWeaponClass *pWeapon = pWS->GetWeaponClassByID(snap.weaponClassId);
	if (!pWeapon)
		return pH->EndFunction(0);

	// Read hit fields out of the Lua table.
	CScriptObjectVector vPos(m_pScriptSystem);
	CScriptObjectVector vNorm(m_pScriptSystem);
	CScriptObjectVector vDir(m_pScriptSystem);
	hitTable->BeginSetGetChain();
	hitTable->GetValueChain("pos",    *vPos);
	hitTable->GetValueChain("normal", *vNorm);
	hitTable->GetValueChain("dir",    *vDir);
	float dist = 0.0f;
	int surface_idx = 0;
	int partid      = 0;
	int objecttype  = OT_TERRAIN;
	int target_id   = 0;
	hitTable->GetValueChain("dist",        dist);
	hitTable->GetValueChain("surface_idx", surface_idx);
	hitTable->GetValueChain("partid",      partid);
	hitTable->GetValueChain("objtype",     objecttype);
	hitTable->GetValueChain("target_id",   target_id);
	hitTable->EndSetGetChain();

	// [NGP] Guard against non-finite dist. A bogus Lua-side accumulator would
	// produce damage = nDamage - Inf * drop = -Inf (silently clamped to 0 by
	// the check below, but the SWeaponHit float is still poisoned downstream).
	if (!_finite(dist))
		return pH->EndFunction(0);

	// Resolve target entity from id. Re-check IsGarbage() because the bullet
	// may have been in flight long enough for the target to be freed; EntityId
	// reuse can otherwise point us at an unrelated entity, or one mid-delete.
	IEntity *pTarget = NULL;
	if (target_id != 0 && m_pEntitySystem)
	{
		pTarget = m_pEntitySystem->GetEntity((EntityId)target_id);
		if (pTarget && pTarget->IsGarbage())
			pTarget = NULL;
	}

	// Build SWeaponHit. Damage drop applied here: same formula vanilla uses
	// (Fire() loop: float fDmgDrop = hits[nCount].dist * fDamageDropPerMeters;
	//  hit.damage = (nDamage - fDmgDrop) * iNumShots).
	// One bullet per call -> iNumShots = snap.fShots (1 but for enemy bullets).
	//
	// [NGP] Clamp to 0. distance accumulates across foliage / penetration /
	// ricochet so on long compound flights damage can drop below zero. OnDamage
	// downstream subtracts hp -= damage; a negative damage *heals* the target.
	// Keep the hit (decal / sound / material effect still fire) but with no HP
	// effect. Vanilla hitscan never reaches negative because hits resolve at
	// muzzle distance, but our visible projectile genuinely travels far.
	// [NGP] Weapon tiers: shooter damage / range mods captured at spawn.
	float fDmgDrop = dist * snap.fDamageDropPerMeters / snap.fRangeMul;
	float damage   = (float)(snap.nDamage) * snap.fDamageMul - fDmgDrop;
	if (damage < 0.0f) damage = 0.0f;
	// [NGP] An enemy bullet carries the rounds of its catch-up shot, as the
	// hitscan ray it replaces (Fire: damage x iNumShots). 1 for the player's.
	damage *= snap.fShots;

	SWeaponHit hit;
	hit.pos                      = vPos.Get();
	hit.normal                   = vNorm.Get();
	hit.dir                      = vDir.Get();
	hit.damage                   = damage;
	hit.target                   = pTarget;
	hit.targetStat               = NULL;
	hit.ipart                    = partid;
	hit.objecttype               = objecttype;
	hit.shooter                  = pShooterEnt;
	hit.weapon                   = pWeapon->GetScriptObject();
	hit.projectile               = NULL;
	hit.surface_id               = surface_idx;
	hit.weapon_death_anim_id     = snap.iDeathAnim;
	hit.iImpactForceMul          = snap.iImpactForceMul;
	hit.iImpactForceMulFinal     = snap.iImpactForceMulFinal;
	hit.iImpactForceMulFinalTorso= snap.iImpactForceMulFinalTorso;
	hit.rmin                     = 0;
	hit.rmax                     = 0;
	hit.radius                   = 0;
	hit.impulsive_pressure       = 0;

	pWeapon->ProcessBulletHit(hit);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Orient an entity so its model-local +Y axis points along the given
// world direction. Used by Bullet entity at spawn to align rocket placeholder
// (which has +Y forward axis) with the velocity vector.
//
// Math: build quaternion that rotates (0,1,0) into normalized(dx,dy,dz) using
// axis-angle directly. This avoids the gimbal-lock problem of an Euler-based
// approach (atan2 with horiz==0 is undefined, breaking vertical shots).
//
//   axis  = Y x dir  = (dz, 0, -dx)        [perpendicular to both]
//   angle = acos(Y . dir) = acos(dy)        [angle between Y and dir]
//   q     = (cos(angle/2), axis_normalized * sin(angle/2))
//
// Edge cases:
//   - dir parallel to +Y  (dy ~ +1)  -> identity quaternion (no rotation needed)
//   - dir antiparallel to +Y (dy ~ -1) -> 180 deg rotation around any
//     perpendicular axis (we pick +Z arbitrarily)
//
// Usage: Game:NGPSetEntityRotFromDir(bullet.id, vx, vy, vz)
int CScriptObjectGame::NGPSetEntityRotFromDir(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 4) return pH->EndFunction(0);
	int entId = 0;
	float dx = 0, dy = 0, dz = 0;
	pH->GetParam(1, entId);
	pH->GetParam(2, dx);
	pH->GetParam(3, dy);
	pH->GetParam(4, dz);

	float dlen = sqrtf(dx*dx + dy*dy + dz*dz);
	if (dlen < 1e-6f) return pH->EndFunction(0);
	dx /= dlen; dy /= dlen; dz /= dlen;

	// axis = Y x dir = (dz, 0, -dx)
	float ax = dz;
	float ay = 0.0f;
	float az = -dx;
	float alen2 = ax*ax + az*az;

	quaternionf q;
	if (alen2 < 1e-12f)
	{
		// dir is parallel/antiparallel to Y axis.
		if (dy > 0.0f)
		{
			// Same direction -> identity.
			q.w = 1.0f; q.v.x = 0.0f; q.v.y = 0.0f; q.v.z = 0.0f;
		}
		else
		{
			// Opposite direction -> 180 deg rotation around +Z.
			q.w = 0.0f; q.v.x = 0.0f; q.v.y = 0.0f; q.v.z = 1.0f;
		}
	}
	else
	{
		float alen = sqrtf(alen2);
		ax /= alen; az /= alen;
		float angle = acosf(dy);
		float half  = angle * 0.5f;
		float s     = sinf(half);
		q.w   = cosf(half);
		q.v.x = ax * s;
		q.v.y = ay * s;
		q.v.z = az * s;
	}

	if (!m_pSystem) return pH->EndFunction(0);
	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entId);
	if (!pEnt) return pH->EndFunction(0);
	IPhysicalEntity *pPhys = pEnt->GetPhysics();
	if (!pPhys) return pH->EndFunction(0);

	pe_params_particle pp;
	pp.q0 = q;
	pPhys->SetParams(&pp);

	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Returns the shooter's camera forward unit vector. Matches vanilla
// CWeaponClass::Fire dir math (WeaponClass.cpp:992-995):
//     dir = transpose(rotZYX(-camAngles_rad)) * (0, -1, 0)
// Used by the sniper predictor to simulate the bullet trajectory each frame
// without an actual fire event. Returns nil on missing shooter / camera.
//
// Usage: local d = Game:NGPGetCameraForward(shooterId)
//        if d then ... d.x, d.y, d.z (unit-length) ... end
int CScriptObjectGame::NGPGetCameraForward(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 1)
		return pH->EndFunctionNull();
	int shooterId = 0;
	pH->GetParam(1, shooterId);

	if (!m_pEntitySystem)
		return pH->EndFunctionNull();
	IEntity *pEnt = m_pEntitySystem->GetEntity((EntityId)shooterId);
	if (!pEnt)
		return pH->EndFunctionNull();
	IEntityCamera *pEC = pEnt->GetCamera();
	if (!pEC)
		return pH->EndFunctionNull();

	CCamera &cam = pEC->GetCamera();
	Vec3 camAngles = cam.GetAngles();
	Vec3 dir(0, -1, 0);
	Matrix44 tm = Matrix44::CreateRotationZYX(-camAngles * gf_DEGTORAD);
	dir = GetTransposed44(tm) * dir;

	CScriptObjectVector vOut(m_pScriptSystem);
	vOut = (Vec3d)dir;
	return pH->EndFunction(*vOut);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Weapon tiers: the class (base) fire params of a weapon class by
// name. Loads the class first when no shooter has used it yet (classes load
// lazily on MakeWeaponAvailable). Class params are never modified at runtime
// by the tier system, so these are the vanilla WeaponsParams.lua values.
// See WEAPON_TIERS_SPEC.md.
// Usage: local p = Game:NGPGetWeaponBaseParams("M249", 0)  -- firemode 0-based
int CScriptObjectGame::NGPGetWeaponBaseParams(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 2)
		return pH->EndFunctionNull();
	const char *sName = NULL;
	int nIndex = 0;
	if (!pH->GetParam(1, sName) || !sName)
		return pH->EndFunctionNull();
	pH->GetParam(2, nIndex);

	CWeaponSystemEx *pWS = m_pGame->GetWeaponSystemEx();
	if (!pWS)
		return pH->EndFunctionNull();
	CWeaponClass *pWC = pWS->GetWeaponClassByName(sName);
	if (!pWC)
		return pH->EndFunctionNull();
	if (!pWC->IsLoaded() && !pWC->Load())
		return pH->EndFunctionNull();
	if (nIndex < 0 || nIndex >= (int)pWC->GetFireModeCount())
		return pH->EndFunctionNull();
	WeaponParams *pParams = pWC->GetFireModeParams(nIndex);
	if (!pParams)
		return pH->EndFunctionNull();

	// [NGP] a new table, not bCreateEmpty (see NGPGetWeaponMods)
	_SmartScriptObject pObj(m_pScriptSystem);
	NGPWriteFireParamsTable(*pObj, pParams);
	return pH->EndFunction(*pObj);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Project a world-space position to HUD virtual coordinates (800x600).
// Wraps IRenderer::ProjectToScreen which returns coords in 0..100 percent of
// renderer dimensions; we scale by (800/100, 600/100) so the result is
// directly usable with System:DrawImageColor / Game:WriteHudString.
//
// Returns:
//   { x = <virt>, y = <virt>, on_screen = <bool> }
// or nil if the renderer isn't available.
//
// on_screen is true iff (x in [0, 800] AND y in [0, 600] AND z in [0, 1]).
// z < 0 or > 1 means the point is behind the camera or beyond the far plane.
//
// Usage: local s = Game:NGPWorldToScreen(wx, wy, wz)
//        if s and s.on_screen then DrawImageColor(tex, s.x, s.y, ...) end
int CScriptObjectGame::NGPWorldToScreen(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 3)
		return pH->EndFunctionNull();
	float wx = 0, wy = 0, wz = 0;
	pH->GetParam(1, wx);
	pH->GetParam(2, wy);
	pH->GetParam(3, wz);

	if (!m_pSystem)
		return pH->EndFunctionNull();
	IRenderer *pRend = m_pSystem->GetIRenderer();
	if (!pRend)
		return pH->EndFunctionNull();

	float px = 0, py = 0, pz = 0;
	pRend->ProjectToScreen(wx, wy, wz, &px, &py, &pz);

	float vx = px * 8.0f;   // 800 / 100
	float vy = py * 6.0f;   // 600 / 100

	bool on_screen = (vx >= 0.0f && vx <= 800.0f &&
	                  vy >= 0.0f && vy <= 600.0f &&
	                  pz >= 0.0f && pz <= 1.0f);

	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->BeginSetGetChain();
	pTable->SetValueChain("x",         vx);
	pTable->SetValueChain("y",         vy);
	pTable->SetValueChain("z",         pz);
	pTable->SetValueChain("on_screen", on_screen);
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Returns the EXACT firePos + fireAngles vanilla bullet uses, mirroring
// CPlayer::GetFirePosAngles (XPlayer.cpp:2611):
//     fireAngles = m_vEyeAngles + m_vShake;
//     firePos    = m_vEyePos;
// Computes forward unit vector from those angles using the same Matrix math
// as Fire() (CreateRotationZYX(-angles) * (0,-1,0)). Without this the sniper
// predictor reads camera.GetAngles() which omits m_vShake -- the resulting
// dot drifts off the actual bullet trajectory (visible as "dot moves
// independently of where the bullet lands").
//
// Returns a Lua table:
//   { pos = {x,y,z}, dir = {x,y,z} }
// or nil on missing shooter.
// [NGP] Game:NGPCrashTest([kind]): with -DEVMODE, reads address 0x10 -- an
// access violation for the crash report (NGPCrashReport.cpp) and the
// engine's handler, as the autotest suite "crashreport" checks. Kind
// "small_stack": the read happens on a new thread with a 64 KB stack, like
// the display driver's thread of 2026-10-18 (suite "crashreport_small");
// "stack_overflow": that thread overflows its stack (suite
// "crashreport_overflow"); both return 1 when the thread started. Without
// -DEVMODE it does nothing.
int CScriptObjectGame::NGPCrashTest(IFunctionHandler *pH)
{
	if (!m_pGame || !m_pGame->IsDevModeEnable())
		return pH->EndFunction(0);
	const char *pszKind = NULL;
	if (pH->GetParamCount() >= 1 && pH->GetParam(1, pszKind) && pszKind
		&& (!strcmp(pszKind, "small_stack") || !strcmp(pszKind, "stack_overflow")))
		return pH->EndFunction(NGP_CrashOnSmallStack(!strcmp(pszKind, "stack_overflow")) ? 1 : 0);
	volatile int *p = (volatile int *)0x10;
	return pH->EndFunction(*p);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPDeviceTest(cmd), -DEVMODE only (autotests "device_nest",
// "device_double", CRYGAME_DLL_SPEC.md section 34):
//   "stats"  -> { resets, fails, nested, nest_calls, nest_guard, pending, owed,
//                 first_win_w, first_win_h, pool_check, standins,
//                 standins_passed, lost }:
//               the device watch's Resets, failed Resets in all, failed
//               device checks inside a Reset3DEnvironment, calls the nested
//               reset guard brackets (0: off), 1 when it answers them D3D_OK,
//               1 while a staged scenario has not finished, resets asked
//               for after a nested check was answered D3D_OK, the back buffer
//               of the first windowed Reset that worked (0 before one); the
//               pool check after a failed Reset (1 stand-in on, 0 off by
//               NGP_RESET_STANDIN=0, -1 not armed), stand-in surfaces handed
//               out, failed pool checks passed on; the renderer's
//               m_bDeviceLost (-1: not known); Resets after which d3d9 had
//               rewritten device slots (rehooked_at_reset); CreateBuffer's
//               dynamic vertex buffers made out of the default pool
//               (dynvb_moved), those in system memory (dynvb_sysmem), those
//               alive now (dynvb_alive), 1 when they go to managed memory
//               (dynvb_managed); renderer textures found without a Direct3D
//               texture (textures_lost) and made again (textures_remade);
//               screen mode switches that waited for the window or the
//               device (mode_waits); the render list guard (list_guard: 1 on,
//               0 counting only, -1 not armed), device checks inside a render
//               list that reported DEVICENOTRESET (list_checks), Resets begun inside one
//               (list_resets) and with CryAnimation on the stack
//               (skin_resets), where the last Reset came from
//               (last_reset_from); the render item check before
//               EF_ObjectChange (item_check: 1 on, 0 off, -1 not tried) and
//               the items it skipped (items_bad)
//   "nested" -> the next device check reports DEVICENOTRESET (the renderer
//               resets) and one check the watch makes inside that reset's
//               object restore reports DEVICENOTRESET too
//   "double" -> the next device check reports DEVICENOTRESET, and inside
//               that reset the first check after the restore cleared
//               m_bDeviceLost reports DEVICENOTRESET too (a double loss)
//   "double_next" -> that second check in the next reset that comes (the
//               first loss a real one)
//   "reset"  -> the next device check reports DEVICENOTRESET
//   "fail_video_texture" -> the next managed X8R8G8B8 texture with one
//               level (a video or thumbnail texture) fails to be made, as
//               after a Reset that failed
//   "in_list" -> the next device check inside a render list reports
//               DEVICENOTRESET (with the render list guard on: answered
//               D3D_OK, and the next check outside the lists reports it)
//   "in_skin" -> the same for the next check with CryAnimation on the stack
//               (a buffer made in CryModelSubmesh::Deform)
//   "cancel" -> drops what is staged
//   the staging commands return 1 when staged, 0 when the watch cannot run
//   them
// nil without -DEVMODE or for another cmd.
int CScriptObjectGame::NGPDeviceTest(IFunctionHandler *pH)
{
	const char *pszCmd = NULL;
	if (!m_pGame || !m_pGame->IsDevModeEnable() || pH->GetParamCount() < 1 || !pH->GetParam(1, pszCmd) || !pszCmd)
		return pH->EndFunctionNull();
	static const struct { const char *pszName; int nScenario; } s_aScenario[] =
	{
		{ "nested", NGP_DEVTEST_NESTED }, { "double", NGP_DEVTEST_DOUBLE },
		{ "double_next", NGP_DEVTEST_DOUBLE_NEXT }, { "reset", NGP_DEVTEST_RESET },
		{ "fail_video_texture", NGP_DEVTEST_FAIL_VIDEO_TEXTURE },
		{ "in_list", NGP_DEVTEST_IN_LIST }, { "in_skin", NGP_DEVTEST_IN_SKIN },
		{ "cancel", NGP_DEVTEST_CANCEL }
	};
	for (int i = 0; i < (int)(sizeof(s_aScenario) / sizeof(s_aScenario[0])); i++)
		if (!strcmp(pszCmd, s_aScenario[i].pszName))
			return pH->EndFunction(NGP_DeviceWatchTest(s_aScenario[i].nScenario) ? 1 : 0);
	if (strcmp(pszCmd, "stats"))
		return pH->EndFunctionNull();
	NGP_DeviceWatchStats stats;
	NGP_DeviceWatchGetStats(&stats);
	_SmartScriptObject pInfo(m_pScriptSystem);
	pInfo->SetValue("resets", stats.nResets);
	pInfo->SetValue("fails", stats.nResetFails);
	pInfo->SetValue("nested", stats.nNestedChecks);
	pInfo->SetValue("nest_calls", stats.nNestCalls);
	pInfo->SetValue("nest_guard", stats.nNestGuard);
	pInfo->SetValue("pending", stats.nTestPending);
	pInfo->SetValue("owed", stats.nOwedResets);
	pInfo->SetValue("first_win_w", stats.nFirstWinW);
	pInfo->SetValue("first_win_h", stats.nFirstWinH);
	pInfo->SetValue("pool_check", stats.nPoolCheck);
	pInfo->SetValue("standins", stats.nStandIns);
	pInfo->SetValue("standins_passed", stats.nStandInsPassed);
	pInfo->SetValue("lost", stats.nDeviceLost);
	pInfo->SetValue("rehooked_at_reset", stats.nRehookedAtReset);
	pInfo->SetValue("dynvb_moved", stats.nDynVBMoved);
	pInfo->SetValue("dynvb_sysmem", stats.nDynVBSysMem);
	pInfo->SetValue("dynvb_alive", stats.nDynVBAlive);
	pInfo->SetValue("dynvb_managed", stats.nDynVBManaged);
	int nTexLost = 0, nTexRemade = 0;
	NGP_RendererTextureCounts(&nTexLost, &nTexRemade);
	pInfo->SetValue("textures_lost", nTexLost);
	pInfo->SetValue("textures_remade", nTexRemade);
	pInfo->SetValue("mode_waits", NGP_WindowModeWaits());
	pInfo->SetValue("list_guard", stats.nListGuard);
	pInfo->SetValue("list_checks", stats.nListChecks);
	pInfo->SetValue("list_resets", stats.nListResets);
	pInfo->SetValue("skin_resets", stats.nSkinResets);
	pInfo->SetValue("last_reset_from", stats.pszLastResetFrom ? stats.pszLastResetFrom : "");
	pInfo->SetValue("item_check", NGP_RenderItemCheckState());
	pInfo->SetValue("items_bad", NGP_RenderItemBad());
	return pH->EndFunction(*pInfo);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPHoldFire(seconds): with -DEVMODE, the local player's fire
// key held for `seconds` (CXClient::NGPHoldFire), so an autotest fires the
// weapon in hand through the real path; 0 releases it. Returns 1 when set,
// 0 without -DEVMODE or a client.
int CScriptObjectGame::NGPHoldFire(IFunctionHandler *pH)
{
	if (!m_pGame || !m_pGame->IsDevModeEnable() || !m_pGame->GetClient())
		return pH->EndFunction(0);
	float fSeconds = 0;
	if (pH->GetParamCount() >= 1)
		pH->GetParam(1, fSeconds);
	m_pGame->GetClient()->NGPHoldFire(fSeconds);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPHoldAction(name, seconds): with -DEVMODE, the key of the
// action `name` (as Game:GetActions() names it, e.g. "MOVE_FORWARD") held
// for `seconds` of game time (CXClient::NGPHoldAction), the player's own
// command path; 0 releases it. Returns 1 when set, 0 without -DEVMODE, a
// client or such an action.
int CScriptObjectGame::NGPHoldAction(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);
	const char *pszName = NULL;
	float fSeconds = 0;
	if (!pH->GetParam(1, pszName) || !pszName)
		return pH->EndFunction(0);
	pH->GetParam(2, fSeconds);
	if (!m_pGame || !m_pGame->IsDevModeEnable() || !m_pGame->GetClient())
		return pH->EndFunction(0);
	ActionsEnumMap &Actions = m_pGame->GetActionsEnumMap();
	ActionsEnumMapItor It = Actions.find(pszName);
	if (It == Actions.end())
		return pH->EndFunction(0);
	m_pGame->GetClient()->NGPHoldAction(It->second.nId, fSeconds);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPTriggerFireMode(): with -DEVMODE, one press of the fire
// mode key (FIREMODE) for the local player: CXClient::TriggerFireMode, the
// key's own input handler, adds ACTION_FIREMODE to the client command, and
// the next player update runs the real switch (CPlayer::SwitchFiremode, the
// weapon's FireModeChange scripts, SyncVarCache). Returns 1 when queued, 0
// without -DEVMODE or a client.
int CScriptObjectGame::NGPTriggerFireMode(IFunctionHandler *pH)
{
	if (!m_pGame || !m_pGame->IsDevModeEnable() || !m_pGame->GetClient())
		return pH->EndFunction(0);
	m_pGame->GetClient()->TriggerFireMode(1.0f, etPressing);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPTriggerAction(name): with -DEVMODE, one press of the key of
// the action `name` (as Game:GetActions() names it, e.g. "ADRENALINE"):
// CXClient::OnAction with the action's id, the dispatch the action map runs
// when the key goes down (aamOnPress actions fire on etPressing). Only the
// key-to-action lookup of the action map is left out: a test checks the
// binding with Input:GetBinding. Returns 1 when dispatched, 0 without
// -DEVMODE, a client or such an action.
int CScriptObjectGame::NGPTriggerAction(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	const char *pszName = NULL;
	if (!pH->GetParam(1, pszName) || !pszName)
		return pH->EndFunction(0);
	if (!m_pGame || !m_pGame->IsDevModeEnable() || !m_pGame->GetClient())
		return pH->EndFunction(0);
	ActionsEnumMap &Actions = m_pGame->GetActionsEnumMap();
	ActionsEnumMapItor It = Actions.find(pszName);
	if (It == Actions.end())
		return pH->EndFunction(0);
	m_pGame->GetClient()->OnAction(It->second.nId, 1.0f, etPressing);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPRealTime(): seconds of real time since CryGame.dll was
// loaded, from the performance counter. System:GetCurrAsyncTime() reads the
// engine timer, which CXSystemBase::EndLoading resets on every level load,
// so a time stamp taken with it in one level lies in the future in the
// next. Lua stamps that may outlive a level load (PDA notices, HUD
// notifications) use this clock: it never goes back and counts the loads.
static LARGE_INTEGER NGP_PerfCounter()
{
	LARGE_INTEGER n;
	QueryPerformanceCounter(&n);
	return n;
}

static LARGE_INTEGER NGP_PerfFrequency()
{
	LARGE_INTEGER n;
	QueryPerformanceFrequency(&n);
	return n;
}

static const LARGE_INTEGER g_nNGPRealTimeStart = NGP_PerfCounter();
static const LARGE_INTEGER g_nNGPRealTimeFreq = NGP_PerfFrequency();

int CScriptObjectGame::NGPRealTime(IFunctionHandler *pH)
{
	LARGE_INTEGER nNow = NGP_PerfCounter();
	double dSeconds = (double)(nNow.QuadPart - g_nNGPRealTimeStart.QuadPart) / (double)g_nNGPRealTimeFreq.QuadPart;
	return pH->EndFunction((float)dSeconds);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPSaveHeaderStats() -> { prefix, whole, cached }: how many save
// headers Game:GetSaveGameList read from the start of a file, read whole
// (the vanilla way) and took from its cache since CryGame.dll was loaded
// (section 115). The menu_clicks suite logs them around its calls.
int CScriptObjectGame::NGPSaveHeaderStats(IFunctionHandler *pH)
{
	int nPrefix = 0, nWhole = 0, nCached = 0;
	NGP_GetSaveHeaderStats(nPrefix, nWhole, nCached);
	_SmartScriptObject cStats(m_pSystem->GetIScriptSystem(), false);
	cStats->SetValue("prefix", nPrefix);
	cStats->SetValue("whole", nWhole);
	cStats->SetValue("cached", nCached);
	return pH->EndFunction(cStats);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPWriteHudStringF(x, y, text, r, g, b, a, xsize, ysize):
// Game:WriteHudString with the position kept as floats. WriteHudString
// reads x and y as ints, so text moves in whole virtual pixels (2.4 screen
// pixels across at 1920x1080) while images drawn at the same fractional
// offset glide; the HUD sway (HUDSway.lua) writes its panels' text through
// this one. The same HUD font and @-token localisation; no centring or
// wrap arguments (the sway wrapper keeps WriteHudString for those).
int CScriptObjectGame::NGPWriteHudStringF(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 9)
	{
		m_pScriptSystem->RaiseError("CScriptObjectGame::NGPWriteHudStringF wrong number of arguments");
		return pH->EndFunction();
	}
	CUIHud *pHud = m_pGame->GetHud();
	IFFont *pFont = pHud ? pHud->Getfont() : NULL;
	if (!pFont)
		return pH->EndFunction();

	float px = 0.0f, py = 0.0f;
	float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f, xsize = 1.0f, ysize = 1.0f;
	pH->GetParam(1, px);
	pH->GetParam(2, py);
	wstring swString;
	const char *sStringKey = 0;
	if (pH->GetParam(3, sStringKey))
	{
		m_pGame->m_StringTableMgr.Localize(sStringKey, swString);
		NGP_HudText(swString);	// section 79
	}
	pH->GetParam(4, r);
	pH->GetParam(5, g);
	pH->GetParam(6, b);
	pH->GetParam(7, a);
	pH->GetParam(8, xsize);
	pH->GetParam(9, ysize);

	// as CUIHud::WriteString draws
	pFont->Reset();
	vector2f hsize(xsize, ysize);
	pFont->SetSize(hsize);
	color4f hcolor(r, g, b, a);
	pFont->SetColor(hcolor);
	pFont->DrawStringW(px, py, swString.c_str());
	return pH->EndFunction();
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPHudStripDefaultKey(on): 1 = WriteHudString,
// GetHudStringSize and NGPWriteHudStringF cut the default-key brackets
// ("(Default G)", NGPDefaultKeyStrip.h) out of the localized text until
// called with 0. The bottom-left messages turn it on around a control hint
// whose key they show on a cap (HUD_MESSAGES_SPEC.md "Key caps"; CRYGAME_DLL_SPEC
// section 79). Returns the previous state (1 / 0).
int CScriptObjectGame::NGPHudStripDefaultKey(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nOn = 0;
	pH->GetParam(1, nOn);
	int nPrev = m_bNGPStripDefaultKey ? 1 : 0;
	m_bNGPStripDefaultKey = (nOn != 0);
	return pH->EndFunction(nPrev);
}

//////////////////////////////////////////////////////////////////////
// [NGP] The HUD text functions' localized text while NGPHudStripDefaultKey
// is on: the brackets holding the language's default word
// (NGP_Msg_DefaultWord) or "default" cut out.
void CScriptObjectGame::NGP_HudText(wstring &swText)
{
	if (!m_bNGPStripDefaultKey || swText.empty())
		return;
	wstring swWords;
	// LookupString appends the key itself when it does not know it
	if (!m_pGame->m_StringTableMgr.LookupString("@NGP_Msg_DefaultWord", swWords))
		swWords.erase();
	NGP_StripDefaultKey(swText, swWords.c_str());
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPSetTimeScale(scale): game time per real time, clamped to
// 0.05..1 (1 = normal speed). CXGame::NGP_TimeScaleTick applies it every
// frame through fixed_time_step (Game.cpp). Returns the previous scale.
#define NGP_TIMESCALE_MIN 0.05f

int CScriptObjectGame::NGPSetTimeScale(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	float fScale = 1.0f;
	pH->GetParam(1, fScale);
	if (fScale < NGP_TIMESCALE_MIN)
		fScale = NGP_TIMESCALE_MIN;
	if (fScale > 1.0f)
		fScale = 1.0f;
	float fPrev = m_pGame->m_fNGPTimeScale;
	m_pGame->m_fNGPTimeScale = fScale;
	return pH->EndFunction(fPrev);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Kill camera (NGPKillCam.cpp, CRYGAME_DLL_SPEC.md section 76).
//
// Game:NGPSetViewCamera(x, y, z, ax, ay, az, fov_mul, freeze): the view
// from the next client update on is at (x, y, z) looking along game angles
// (ax, ay, az) in degrees, with the player camera's FOV times fov_mul
// (default 1, clamped to 0.05..2); freeze 1 holds the player's input.
// Lua sets it again every client update: 30 updates without a call end
// it. Returns 1, 2 when the last client update found a TrackView camera
// holding the view (a cutscene began), nil for a missing or non-finite
// value.
int CScriptObjectGame::NGPSetViewCamera(IFunctionHandler *pH)
{
	int nParams = pH->GetParamCount();
	if (nParams < 6)
		return pH->EndFunctionNull();
	float v[7] = { 0, 0, 0, 0, 0, 0, 1.0f };
	for (int i = 0; i < 6; i++)
		pH->GetParam(i + 1, v[i]);
	if (nParams >= 7)
		pH->GetParam(7, v[6]);
	int nFreeze = 0;
	if (nParams >= 8)
		pH->GetParam(8, nFreeze);
	for (int i = 0; i < 7; i++)
	{
		if (!_finite(v[i]))
			return pH->EndFunctionNull();
	}
	NGP_ViewCamSet(Vec3(v[0], v[1], v[2]), Vec3(v[3], v[4], v[5]), v[6], nFreeze != 0);
	return pH->EndFunction(NGP_ViewCamCutscene() ? 2 : 1);
}

// Game:NGPClearViewCamera(): the player's own view and input again.
int CScriptObjectGame::NGPClearViewCamera(IFunctionHandler *pH)
{
	NGP_ViewCamClear();
	return pH->EndFunction();
}

// Game:NGPViewCamera() -> { pos = {x,y,z}, angles = {x,y,z}, fov_mul,
// freeze = 1 / 0 } while an override is on, else nil.
int CScriptObjectGame::NGPViewCamera(IFunctionHandler *pH)
{
	Vec3 vPos(0, 0, 0), vAngles(0, 0, 0);
	float fFovMul = 1.0f;
	bool bFreeze = false;
	if (!NGP_ViewCamGet(vPos, vAngles, fFovMul, bFreeze))
		return pH->EndFunctionNull();
	_SmartScriptObject pTable(m_pScriptSystem);
	CScriptObjectVector oPos(m_pScriptSystem);
	CScriptObjectVector oAngles(m_pScriptSystem);
	oPos = (Vec3d)vPos;
	oAngles = (Vec3d)vAngles;
	pTable->BeginSetGetChain();
	pTable->SetValueChain("pos", oPos);
	pTable->SetValueChain("angles", oAngles);
	pTable->SetValueChain("fov_mul", fFovMul);
	pTable->SetValueChain("freeze", bFreeze ? 1 : 0);
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

// Game:NGPSetPlayerThirdPerson(on): the local player's body drawn in third
// person (1) or back in first person (0, only when this binding put it in
// third). Returns 1, nil without a local player.
int CScriptObjectGame::NGPSetPlayerThirdPerson(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nOn = 0;
	pH->GetParam(1, nOn);
	if (!NGP_SetPlayerThirdPerson(m_pGame, nOn != 0))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Third person (NGPThirdPerson.cpp, CRYGAME_DLL_SPEC.md section
// 124).
//
// Game:NGPThirdPerson(on, side, up, back, margin, ease, probe, aim_range,
// close_in, close_out, side_ease): the mode on (1) or off (0) and the shoulder camera's
// numbers (m, m/s).
// Missing numbers keep their defaults. Returns 1.
int CScriptObjectGame::NGPThirdPerson(IFunctionHandler *pH)
{
	int nArgs = pH->GetParamCount();
	if (nArgs < 1)
		return pH->EndFunctionNull();
	int nOn = 0;
	pH->GetParam(1, nOn);
	SNGPThirdPersonParams p;
	p.fSide = 0.55f; p.fUp = 0.15f; p.fBack = 2.2f; p.fMargin = 0.3f;
	p.fEase = 3.0f; p.fProbe = 0.2f; p.fAimRange = 1000.0f;
	p.fCloseIn = 0.45f; p.fCloseOut = 0.6f; p.fSideEase = 4.0f;
	if (nArgs >= 2) pH->GetParam(2, p.fSide);
	if (nArgs >= 3) pH->GetParam(3, p.fUp);
	if (nArgs >= 4) pH->GetParam(4, p.fBack);
	if (nArgs >= 5) pH->GetParam(5, p.fMargin);
	if (nArgs >= 6) pH->GetParam(6, p.fEase);
	if (nArgs >= 7) pH->GetParam(7, p.fProbe);
	if (nArgs >= 8) pH->GetParam(8, p.fAimRange);
	if (nArgs >= 9) pH->GetParam(9, p.fCloseIn);
	if (nArgs >= 10) pH->GetParam(10, p.fCloseOut);
	if (nArgs >= 11) pH->GetParam(11, p.fSideEase);
	NGP_ThirdPersonSet(nOn != 0, p);
	return pH->EndFunction(1);
}

// Game:NGPThirdPersonView(third): the local player in third (1) or first
// (0) person without CXGame::SetViewMode's gates, on foot. Returns 1, 0 in
// a vehicle or dead, nil without a local player.
int CScriptObjectGame::NGPThirdPersonView(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nThird = 0;
	pH->GetParam(1, nThird);
	int r = NGP_ThirdPersonView(m_pGame, nThird != 0);
	if (r < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(r);
}

// Game:NGPThirdPersonInfo() -> { on, active, back, want_back, side,
// cam = {x,y,z}, frames, close }: the mode, whether the camera is this module's
// now, the last camera placed (autotests).
int CScriptObjectGame::NGPThirdPersonInfo(IFunctionHandler *pH)
{
	SNGPThirdPersonInfo info;
	NGP_ThirdPersonGetInfo(m_pGame, info);
	_SmartScriptObject pTable(m_pScriptSystem);
	CScriptObjectVector oCam(m_pScriptSystem);
	oCam = (Vec3d)info.vCam;
	pTable->BeginSetGetChain();
	pTable->SetValueChain("on", info.bOn ? 1 : 0);
	pTable->SetValueChain("active", info.bActive ? 1 : 0);
	pTable->SetValueChain("back", info.fBack);
	pTable->SetValueChain("want_back", info.fWantBack);
	pTable->SetValueChain("side", info.fSide);
	pTable->SetValueChain("cam", oCam);
	pTable->SetValueChain("frames", info.nFrames);
	pTable->SetValueChain("close", info.bClose ? 1 : 0);
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Cover (NGPCover.cpp, CRYGAME_DLL_SPEC.md section 127).

// The local player's CPlayer, NULL without one.
static CPlayer *NGP_CoverLocalPlayer(CXGame *pGame)
{
	IEntity *pEnt = pGame ? pGame->GetMyPlayer() : NULL;
	if (!pEnt || !pEnt->GetContainer())
		return NULL;
	CPlayer *pPlayer = NULL;
	if (!pEnt->GetContainer()->QueryContainerInterface(CIT_IPLAYER, (void**)&pPlayer))
		return NULL;
	return pPlayer;
}

// Game:NGPCover(on, range, dist, approach, probe_low, probe_high, edge,
// speed, speed_low, anim_speed, anim_speed_low, give_up): the mode on (1) or
// off (0) and its numbers (m, m/s, s). Missing numbers keep their defaults.
// Returns 1.
int CScriptObjectGame::NGPCover(IFunctionHandler *pH)
{
	int nArgs = pH->GetParamCount();
	if (nArgs < 1)
		return pH->EndFunctionNull();
	int nOn = 0;
	pH->GetParam(1, nOn);
	SNGPCoverParams p;
	p.fRange = 1.5f; p.fDist = 0.55f; p.fApproach = 2.5f; p.fProbeLow = 0.6f;
	p.fProbeHigh = 1.5f; p.fEdge = 0.35f; p.fSpeed = 1.2f; p.fSpeedLow = 0.8f;
	p.fAnimSpeed = 1.2f; p.fAnimSpeedLow = 0.8f; p.fGiveUp = 1.0f;
	float *f[11] = { &p.fRange, &p.fDist, &p.fApproach, &p.fProbeLow, &p.fProbeHigh, &p.fEdge,
		&p.fSpeed, &p.fSpeedLow, &p.fAnimSpeed, &p.fAnimSpeedLow, &p.fGiveUp };
	for (int i = 0; i < 11; i++)
		if (nArgs >= i + 2)
			pH->GetParam(i + 2, *f[i]);
	NGP_CoverSet(nOn != 0, p);
	return pH->EndFunction(1);
}

// Game:NGPCoverToggle(): what the cover key does (autotests). Returns 1, nil
// without a local player.
int CScriptObjectGame::NGPCoverToggle(IFunctionHandler *pH)
{
	CPlayer *pPlayer = NGP_CoverLocalPlayer(m_pGame);
	if (!pPlayer)
		return pH->EndFunctionNull();
	NGP_CoverToggle(m_pGame, pPlayer);
	return pH->EndFunction(1);
}

// Game:NGPCoverInfo() -> { on, active, low, reached, edge, facing,
// normal = {x,y,z}, wall_dist, along, clip, last_out } (autotests); nil without a
// local player.
int CScriptObjectGame::NGPCoverInfo(IFunctionHandler *pH)
{
	CPlayer *pPlayer = NGP_CoverLocalPlayer(m_pGame);
	if (!pPlayer)
		return pH->EndFunctionNull();
	SNGPCoverInfo info;
	NGP_CoverGetInfo(pPlayer, info);
	_SmartScriptObject pTable(m_pScriptSystem);
	CScriptObjectVector oN(m_pScriptSystem);
	oN = (Vec3d)info.vNormal;
	pTable->BeginSetGetChain();
	pTable->SetValueChain("on", info.bOn ? 1 : 0);
	pTable->SetValueChain("active", info.bActive ? 1 : 0);
	pTable->SetValueChain("low", info.bLow ? 1 : 0);
	pTable->SetValueChain("reached", info.bReached ? 1 : 0);
	pTable->SetValueChain("edge", info.bAtEdge ? 1 : 0);
	pTable->SetValueChain("facing", info.nFacing);
	pTable->SetValueChain("normal", oN);
	pTable->SetValueChain("wall_dist", info.fWallDist);
	pTable->SetValueChain("along", info.fAlong);
	pTable->SetValueChain("clip", info.szClip);
	pTable->SetValueChain("last_out", info.szLastOut);
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

// Game:NGPGetPlayerEye() -> { pos = {x,y,z}, angles = {x,y,z} }: where the
// local player's eye is and looks (CPlayer::m_vEyePos / m_vEyeAngles; on a
// dead player the head of the body, the vanilla death view), nil without a
// local player.
int CScriptObjectGame::NGPGetPlayerEye(IFunctionHandler *pH)
{
	Vec3 vPos(0, 0, 0), vAngles(0, 0, 0);
	if (!NGP_KillCamPlayerEye(m_pGame, vPos, vAngles))
		return pH->EndFunctionNull();
	_SmartScriptObject pTable(m_pScriptSystem);
	CScriptObjectVector oPos(m_pScriptSystem);
	CScriptObjectVector oAngles(m_pScriptSystem);
	oPos = (Vec3d)vPos;
	oAngles = (Vec3d)vAngles;
	pTable->BeginSetGetChain();
	pTable->SetValueChain("pos", oPos);
	pTable->SetValueChain("angles", oAngles);
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Photo mode (NGPPhotoMode.cpp, CRYGAME_DLL_SPEC.md section 83).
//
// Game:NGPPhotoMode(on): 1 stops the world (phase 1, then 2), 0 lets it go
// on (phase 3, then 0). Returns 1, or why it did not start ("editor",
// "multiplayer", "already on", "no game", "menu", "no player").
int CScriptObjectGame::NGPPhotoMode(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nOn = 0;
	pH->GetParam(1, nOn);
	if (nOn == 0)
	{
		NGP_PhotoStop(m_pGame, "Lua");
		return pH->EndFunction(1);
	}
	const char *szWhy = NGP_PhotoStart(m_pGame);
	if (szWhy)
		return pH->EndFunction(szWhy);
	return pH->EndFunction(1);
}

// Game:NGPPhotoState() -> { phase = 0..3, run = share of real speed time
// runs at (0 stopped), first = 1 / nil (the body in first person),
// console = 1 / nil, pos, angles, fov (the start view, radians; not in
// phase 0) }.
int CScriptObjectGame::NGPPhotoState(IFunctionHandler *pH)
{
	Vec3 vPos(0, 0, 0), vAngles(0, 0, 0);
	float fFov = 0.0f;
	bool bView = NGP_PhotoStartView(vPos, vAngles, fFov);
	IConsole *pConsole = m_pSystem->GetIConsole();
	_SmartScriptObject pTable(m_pScriptSystem);
	CScriptObjectVector oPos(m_pScriptSystem);
	CScriptObjectVector oAngles(m_pScriptSystem);
	oPos = (Vec3d)vPos;
	oAngles = (Vec3d)vAngles;
	pTable->BeginSetGetChain();
	pTable->SetValueChain("phase", NGP_PhotoPhase());
	pTable->SetValueChain("run", NGP_PhotoRunScale());
	if (!NGP_PhotoThird())
		pTable->SetValueChain("first", 1);
	if (pConsole && pConsole->IsOpened())
		pTable->SetValueChain("console", 1);
	if (bView)
	{
		pTable->SetValueChain("pos", oPos);
		pTable->SetValueChain("angles", oAngles);
		pTable->SetValueChain("fov", fFov);
	}
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

// Game:NGPPhotoPhase() -> 0 off, 1 warm-up, 2 frozen, 3 settle. A number
// and no table: the HUD and damage hooks ask it every frame.
int CScriptObjectGame::NGPPhotoPhase(IFunctionHandler *pH)
{
	return pH->EndFunction(NGP_PhotoPhase());
}

// Game:NGPPhotoCamera(x, y, z, ax, ay, az, fov_mul): the view of the next
// frames of photo mode at (x, y, z) looking along game angles in degrees,
// the start view's FOV times fov_mul (clamped to 0.05..2). Without
// arguments: the player's own view again. Returns 1, nil for a missing or
// non-finite value.
int CScriptObjectGame::NGPPhotoCamera(IFunctionHandler *pH)
{
	int nParams = pH->GetParamCount();
	if (nParams == 0)
	{
		NGP_PhotoClearCamera();
		return pH->EndFunction(1);
	}
	if (nParams < 7)
		return pH->EndFunctionNull();
	float v[7];
	for (int i = 0; i < 7; i++)
	{
		v[i] = 0.0f;
		pH->GetParam(i + 1, v[i]);
		if (!_finite(v[i]))
			return pH->EndFunctionNull();
	}
	NGP_PhotoSetCamera(Vec3(v[0], v[1], v[2]), Vec3(v[3], v[4], v[5]), v[6]);
	return pH->EndFunction(1);
}

// Game:NGPPhotoRun(share [, play]): time runs at that share of real speed
// (0.01..1), 0 stops it again; play 1: the player has his controls
// meanwhile (slow play from the eyes). Returns 1, 0 outside phase 2.
int CScriptObjectGame::NGPPhotoRun(IFunctionHandler *pH)
{
	int nParams = pH->GetParamCount();
	if (nParams < 1)
		return pH->EndFunction(0);
	float fScale = 0.0f;
	pH->GetParam(1, fScale);
	int nPlay = 0;
	if (nParams >= 2)
		pH->GetParam(2, nPlay);
	return pH->EndFunction(NGP_PhotoSetRun(m_pGame, fScale, nPlay != 0));
}

// Game:NGPPhotoView(third): the body in third person (1: the camera left
// the eyes) or back in first (0). Returns 1, 0 when it cannot.
int CScriptObjectGame::NGPPhotoView(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nThird = 0;
	pH->GetParam(1, nThird);
	return pH->EndFunction(NGP_PhotoSetThird(m_pGame, nThird != 0));
}

// Game:NGPPhotoBody(show): the body in third person shown (1) or hidden
// (0). Returns 1, 0 when it cannot (first person, outside photo mode).
int CScriptObjectGame::NGPPhotoBody(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nShow = 1;
	pH->GetParam(1, nShow);
	return pH->EndFunction(NGP_PhotoSetBody(m_pGame, nShow != 0));
}

// Game:NGPMouseDelta() -> { x, y, z }: the mouse's movement this frame as
// CryInput measured it (x, y with the sensitivity, as the turn actions get
// them; the vertical not inverted). z is the wheel: 120 when it turned up
// this frame, -120 down, else 0. Not GetDeltaZ: CXMouse scales it by the
// sensitivity too (0.225 at the game's 22.5, so a notch read 27), while
// the wheel's button states come from the raw delta's sign. CryInput
// updates them every frame, also in a pause.
#define NGP_WHEEL_NOTCH 120.0f

int CScriptObjectGame::NGPMouseDelta(IFunctionHandler *pH)
{
	float x = 0.0f, y = 0.0f, z = 0.0f;
	IMouse *pMouse = m_pInput ? m_pInput->GetIMouse() : NULL;
	if (pMouse)
	{
		x = pMouse->GetDeltaX();
		y = pMouse->GetDeltaY();
		if (pMouse->MouseDown(XKEY_MWHEEL_UP))
			z = NGP_WHEEL_NOTCH;
		else if (pMouse->MouseDown(XKEY_MWHEEL_DOWN))
			z = -NGP_WHEEL_NOTCH;
	}
	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->BeginSetGetChain();
	pTable->SetValueChain("x", x);
	pTable->SetValueChain("y", y);
	pTable->SetValueChain("z", z);
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPSetAIAim(t): the AI aim model's numbers (CRYGAME_DLL_SPEC
// section 104, NGPAIAim.h): every key of t replaces one (on, base, walk_dist,
// walk_time, walk_down, gap, react, lead_max, lead_time, move_mul, run_mul,
// supp_near, supp_hit, supp_decay, supp_mul, still_gain, still_time,
// still_speed, foliage_mul, foliage_every, memory_radius). NGP_AIAim sends
// the difficulty's set. Returns 1, nil without a table.
int CScriptObjectGame::NGPSetAIAim(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	_SmartScriptObject pTable(m_pScriptSystem, true);
	if (!pH->GetParam(1, pTable))
		return pH->EndFunctionNull();
	NGP_AIAimParamsFromTable(pTable);
	return pH->EndFunction(1);
}

// [NGP] Game:NGPSetEnemyBullets(on): 1 = an AI's instant (firearm) shot
// flies as Ballistics V2 bullets (CWeaponClass::Fire calls
// NGP_Bullet:SpawnEnemy per pellet), 0 = hitscan. Set by the Adrenaline
// perk for the time its effect runs; a level load turns it off
// (NGP_ClearBulletSnapshotsCPP). Returns the previous state (1 / 0).
int CScriptObjectGame::NGPSetEnemyBullets(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nOn = 0;
	pH->GetParam(1, nOn);
	int nPrev = g_bNGPEnemyBullets ? 1 : 0;
	g_bNGPEnemyBullets = (nOn != 0);
	return pH->EndFunction(nPrev);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Sound speed in slow motion (NGPSoundSpeed.cpp, CRYGAME_DLL_SPEC.md
// section 49).
//
// Game:NGPSetSoundSpeed(share): the share of its frequency every sound but
// the music and kept ones plays at while slow motion runs (clamped to
// 0.05..1; 1 = normal). CXGame::NGP_TimeScaleTick applies it in the frames
// slow motion runs. Returns the previous share.
int CScriptObjectGame::NGPSetSoundSpeed(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	float fShare = 1.0f;
	pH->GetParam(1, fShare);
	if (fShare < 0.05f)
		fShare = 0.05f;
	if (fShare > 1.0f)
		fShare = 1.0f;
	float fPrev = m_pGame->m_fNGPSoundSpeed;
	m_pGame->m_fNGPSoundSpeed = fShare;
	return pH->EndFunction(fPrev);
}

// [NGP] Game:NGPSetPlayerSpeed(share): the share of real speed the local
// player moves at while slow motion runs (clamped to 0..1; 0, or a share at
// or below the time scale, = with the world). In those frames CPlayer's
// movement multiplies its input speed by share / time scale (CXGame::
// NGP_PlayerSpeedMul): walking, running, crouching, prone, swimming and
// ladders; jumps, weapons and the rest of the player stay slowed. The
// Adrenaline perk sets it in its Start and back to 0 in Stop / Reset.
// Returns the previous share.
int CScriptObjectGame::NGPSetPlayerSpeed(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	float fShare = 0.0f;
	pH->GetParam(1, fShare);
	if (fShare < 0.0f)
		fShare = 0.0f;
	if (fShare > 1.0f)
		fShare = 1.0f;
	float fPrev = m_pGame->m_fNGPPlayerSpeed;
	m_pGame->m_fNGPPlayerSpeed = fShare;
	return pH->EndFunction(fPrev);
}

// [NGP] Game:NGPPlayerSpeedMul(): the multiplier of the player's movement in
// this frame (1 outside slow motion), for the autotests.
int CScriptObjectGame::NGPPlayerSpeedMul(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	return pH->EndFunction(m_pGame->NGP_PlayerSpeedMul());
}

// [NGP] The local player's CPlayer, or NULL.
static CPlayer *NGPLocalCPlayer(CXGame *pGame)
{
	IEntity *pEnt = pGame ? pGame->GetMyPlayer() : NULL;
	if (!pEnt)
		return NULL;
	IEntityContainer *pCnt = pEnt->GetContainer();
	CPlayer *pPlayer = NULL;
	if (!pCnt || !pCnt->QueryContainerInterface(CIT_IPLAYER, (void **)&pPlayer))
		return NULL;
	return pPlayer;
}

// [NGP] Game:NGPSetPlayerAim(spread, settle): the local player's aim while
// the Adrenaline effect runs (ADRENALINE_SPEC.md "Aim"). `spread` (clamped
// 0.01..1): the share of its spread the player's shots have, through
// CPlayer::CalculateAccuracyFactor (the hitscan cone, the crosshair, the
// part of the ballistic cone Lua reads from it). `settle` (0, or clamped
// 1..100): how many times as fast as in normal play its accuracy recovers on
// the screen (CPlayer::UpdateWeapon; CXGame::NGP_AimSettleMul divides it by
// the time scale in a slowed frame); 0 = off, the vanilla recovery on game
// time. 1, 0 = normal. The perk sets adrenaline.aim_spread_mul /
// aim_settle_mul in its Start and 1, 0 in Stop / Reset. Returns the
// previous spread.
int CScriptObjectGame::NGPSetPlayerAim(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);
	float fSpread = 1.0f;
	float fSettle = 0.0f;
	pH->GetParam(1, fSpread);
	pH->GetParam(2, fSettle);
	if (fSpread < 0.01f)
		fSpread = 0.01f;
	if (fSpread > 1.0f)
		fSpread = 1.0f;
	if (fSettle <= 0.0f)
		fSettle = 0.0f;
	else if (fSettle < 1.0f)
		fSettle = 1.0f;
	if (fSettle > 100.0f)
		fSettle = 100.0f;
	float fPrev = m_pGame->m_fNGPAimSpread;
	m_pGame->m_fNGPAimSpread = fSpread;
	m_pGame->m_fNGPAimSettle = fSettle;
	return pH->EndFunction(fPrev);
}

// [NGP] Game:NGPPlayerAim(): { spread, settle = this frame's multiplier of
// the game-time accuracy recovery, inaccuracy = the local player's vanilla
// accuracy accumulator (CPlayer::m_fAccuracy, 0.1..1; absent without a
// player) }, for the autotests.
int CScriptObjectGame::NGPPlayerAim(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(0);
	_SmartScriptObject pObj(m_pScriptSystem);
	pObj->SetValue("spread", m_pGame->NGP_AimSpreadMul());
	pObj->SetValue("settle", m_pGame->NGP_AimSettleMul());
	CPlayer *pPlayer = NGPLocalCPlayer(m_pGame);
	if (pPlayer)
		pObj->SetValue("inaccuracy", pPlayer->m_fAccuracy);
	return pH->EndFunction(*pObj);
}

// [NGP] Game:NGPSetPlayerInaccuracy(x): with -DEVMODE, the local player's
// vanilla accuracy accumulator (CPlayer::m_fAccuracy, clamped 0.1..1; the
// next UpdateWeapon recovers it from there), for the autotests. Returns 1,
// 0 without -DEVMODE or a player.
int CScriptObjectGame::NGPSetPlayerInaccuracy(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	float fValue = 1.0f;
	pH->GetParam(1, fValue);
	CPlayer *pPlayer = NGPLocalCPlayer(m_pGame);
	if (!m_pGame->IsDevModeEnable() || !pPlayer)
		return pH->EndFunction(0);
	if (fValue < 0.1f)
		fValue = 0.1f;
	if (fValue > 1.0f)
		fValue = 1.0f;
	pPlayer->m_fAccuracy = fValue;
	return pH->EndFunction(1);
}

// [NGP] (CRYGAME_DLL_SPEC section 89) Game:NGPPlaySoundFrom(sound, ms): Sound:PlaySound(sound) from `ms`
// milliseconds into it (ISound::SetCurrentSamplePos: on a playing channel at
// once, else the start offset of the next Play). CSound::Play starts nothing
// for a non-looping 3D sound out of hearing: 1 when the sound plays after
// the call, nil when it does not (talk lines heard late, TalkSound.lua).
int CScriptObjectGame::NGPPlaySoundFrom(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(2);
	int nCookie = 0;
	ISound *pSound = NULL;
	if (!pH->GetParamUDVal(1, (USER_DATA &)pSound, nCookie) || !pSound || nCookie != USER_DATA_SOUND)
		return pH->EndFunctionNull();
	float fMs = 0;
	pH->GetParam(2, fMs);
	if (fMs < 0)
		fMs = 0;
	pSound->SetCurrentSamplePos((unsigned int)fMs, true);
	pSound->Play(1.0f);
	if (!pSound->IsPlaying())
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

// Game:NGPPlaySoundKept(sound): Sound:PlaySound(sound) with the channel it
// starts kept at its own frequency in slow motion (the Adrenaline
// heartbeat). The sound must be loaded (SOUND_LOAD_SYNCHRONOUSLY): a sound
// still loading starts later, outside this call, and is slowed. Returns
// the channel's handle, or nil when no channel started.
int CScriptObjectGame::NGPPlaySoundKept(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nCookie = 0;
	ISound *pSound = NULL;
	if (!pH->GetParamUDVal(1, (USER_DATA &)pSound, nCookie) || !pSound || nCookie != USER_DATA_SOUND)
		return pH->EndFunctionNull();
	NGP_SoundSpeedKeepNext(true);
	pSound->Play(1.0f);
	NGP_SoundSpeedKeepNext(false);
	int nHandle = NGP_SoundSpeedLast(NGP_SND_KEPT);
	if (nHandle < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(nHandle);
}

// Game:NGPSoundInfo(): { on = 1 when the hooks are in, factor = the share
// applied now, speed = Game:NGPSetSoundSpeed's, last / kept / music = the
// handle of the last channel started of any kind / kept / the music
// system's (-1: none) }.
int CScriptObjectGame::NGPSoundInfo(IFunctionHandler *pH)
{
	_SmartScriptObject pInfo(m_pScriptSystem);
	pInfo->SetValue("on", NGP_SoundSpeedInstalled() ? 1 : 0);
	pInfo->SetValue("factor", NGP_SoundSpeedFactor());
	pInfo->SetValue("speed", m_pGame->m_fNGPSoundSpeed);
	pInfo->SetValue("last", NGP_SoundSpeedLast(-1));
	pInfo->SetValue("kept", NGP_SoundSpeedLast(NGP_SND_KEPT));
	pInfo->SetValue("music", NGP_SoundSpeedLast(NGP_SND_MUSIC));
	return pH->EndFunction(*pInfo);
}

// Game:NGPSoundChannel(handle): { own = the channel's own frequency, now =
// FMOD's frequency of it now (CS_GetFrequency), kind = 0 slowed / 1 kept /
// 2 music }, or nil when the handle is not a tracked channel that still
// plays its sound.
int CScriptObjectGame::NGPSoundChannel(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nHandle = -1;
	if (!pH->GetParam(1, nHandle))
		return pH->EndFunctionNull();
	int nOwn = 0, nNow = 0, nKind = 0;
	if (!NGP_SoundSpeedChannel(nHandle, &nOwn, &nNow, &nKind))
		return pH->EndFunctionNull();
	_SmartScriptObject pInfo(m_pScriptSystem);
	pInfo->SetValue("own", nOwn);
	pInfo->SetValue("now", nNow);
	pInfo->SetValue("kind", nKind);
	return pH->EndFunction(*pInfo);
}

// [NGP] Section 123. Game:NGPSetSoundOcclusion(cfg): the muffled sound's
// settings (SoundOcclusion.lua from Config.sound_occlusion and the Options
// choice); a key left out keeps its value. Keys: on (0/1), open_cost,
// window_cost, closed_cost, clear_max, light_max, window_sill, probe_lift,
// light_cutoff, light_gain, light_stages, strong_cutoff, strong_gain,
// strong_stages, fade, loop_interval, budget_mb, evict_age, loud_min. Returns 1.
int CScriptObjectGame::NGPSetSoundOcclusion(IFunctionHandler *pH)
{
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, *pCfg))
		return pH->EndFunctionNull();
	SNGPOccSettings s;
	NGP_SoundOcclusionGet(s);
	int nOn = s.bOn ? 1 : 0;
	pCfg->GetValue("on", nOn);
	s.bOn = (nOn != 0);
	pCfg->GetValue("open_cost", s.costs.fOpen);
	pCfg->GetValue("window_cost", s.costs.fWindow);
	pCfg->GetValue("closed_cost", s.costs.fClosed);
	pCfg->GetValue("clear_max", s.costs.fClearMax);
	pCfg->GetValue("light_max", s.costs.fLightMax);
	pCfg->GetValue("window_sill", s.fWindowSill);
	pCfg->GetValue("probe_lift", s.fProbeLift);
	pCfg->GetValue("light_cutoff", s.aFilters[NGP_OCC_LIGHT].fCutoff);
	pCfg->GetValue("light_gain", s.aFilters[NGP_OCC_LIGHT].fGain);
	pCfg->GetValue("light_stages", s.aFilters[NGP_OCC_LIGHT].nStages);
	pCfg->GetValue("strong_cutoff", s.aFilters[NGP_OCC_STRONG].fCutoff);
	pCfg->GetValue("strong_gain", s.aFilters[NGP_OCC_STRONG].fGain);
	pCfg->GetValue("strong_stages", s.aFilters[NGP_OCC_STRONG].nStages);
	pCfg->GetValue("fade", s.fFade);
	pCfg->GetValue("loop_interval", s.fLoopInterval);
	float fBudgetMb = (float)s.nBudgetBytes / (1024.0f * 1024.0f);
	if (pCfg->GetValue("budget_mb", fBudgetMb))
		s.nBudgetBytes = (int)(fBudgetMb * 1024.0f * 1024.0f);
	pCfg->GetValue("evict_age", s.fEvictAge);
	pCfg->GetValue("loud_min", s.fLoudMin);
	NGP_SoundOcclusionSet(s);
	return pH->EndFunction(1);
}

// Game:NGPSoundOcclusionInfo(): { installed, on, layout (2 the engine's
// portal data, 1 the public API, 0 not known yet), twins, twin_bytes,
// loops, shadows (loops' second channels), played, muffled (3D starts
// priced / not clear), twin_failed, last_level, last_cost, last_handle }.
int CScriptObjectGame::NGPSoundOcclusionInfo(IFunctionHandler *pH)
{
	SNGPOccInfo info;
	NGP_SoundOcclusionInfo(info);
	SNGPOccSettings s;
	NGP_SoundOcclusionGet(s);
	_SmartScriptObject pInfo(m_pScriptSystem);
	pInfo->SetValue("installed", info.bInstalled ? 1 : 0);
	pInfo->SetValue("on", s.bOn ? 1 : 0);
	pInfo->SetValue("layout", info.nLayout);
	pInfo->SetValue("twins", info.nTwins);
	pInfo->SetValue("twin_bytes", info.nTwinBytes);
	pInfo->SetValue("loops", info.nLoops);
	pInfo->SetValue("shadows", info.nShadows);
	pInfo->SetValue("played", info.nPlayed);
	pInfo->SetValue("muffled", info.nMuffled);
	pInfo->SetValue("twin_failed", info.nTwinFailed);
	pInfo->SetValue("last_level", info.nLastLevel);
	pInfo->SetValue("last_cost", info.fLastCost);
	pInfo->SetValue("last_handle", info.nLastHandle);
	pInfo->SetValue("loop_priced", info.nLoopPriced);
	pInfo->SetValue("loop_last_level", info.nLoopLastLevel);
	pInfo->SetValue("eased", info.nEased);
	return pH->EndFunction(*pInfo);
}

// Game:NGPSoundOcclusionQuery(x, y, z): { level (0 clear, 1 light, 2
// strong), cost (1e9: no way), listener, source (the vis areas' names, ""
// outdoors) } of a sound there heard from the listener now; nil when off.
int CScriptObjectGame::NGPSoundOcclusionQuery(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(3);
	float afPos[3];
	if (!pH->GetParam(1, afPos[0]) || !pH->GetParam(2, afPos[1]) || !pH->GetParam(3, afPos[2]))
		return pH->EndFunctionNull();
	char szL[32], szS[32];
	float fCost = 0.0f;
	int nLevel = NGP_SoundOcclusionQuery(afPos, &fCost, szL, szS);
	if (nLevel < 0)
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("level", nLevel);
	pRes->SetValue("cost", fCost);
	pRes->SetValue("listener", szL);
	pRes->SetValue("source", szS);
	return pH->EndFunction(*pRes);
}

// Game:NGPSoundOcclusionChannel(handle): the level a channel plays at (a
// loop's current target) or nil when the module does not know it.
int CScriptObjectGame::NGPSoundOcclusionChannel(IFunctionHandler *pH)
{
	CHECK_PARAMETERS(1);
	int nHandle = -1;
	if (!pH->GetParam(1, nHandle))
		return pH->EndFunctionNull();
	int nLevel = NGP_SoundOcclusionChannelLevel(nHandle);
	if (nLevel < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(nLevel);
}

// Game:NGPSetRoomReverb(t): the room reverb's settings (NGPRoomReverb.h,
// RoomReverb.lua); keys not given keep their value. Returns 1.
int CScriptObjectGame::NGPSetRoomReverb(IFunctionHandler *pH)
{
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, *pCfg))
		return pH->EndFunctionNull();
	SNGPRevSettings s;
	NGP_RoomReverbGet(s);
	int nOn = s.bOn ? 1 : 0;
	pCfg->GetValue("on", nOn);
	s.bOn = (nOn != 0);
	pCfg->GetValue("wet", s.fWet);
	pCfg->GetValue("send_rolloff", s.fSendRolloff);
	pCfg->GetValue("send_2d", s.f2DSend);
	const char *pszPrefixes = NULL;
	if (pCfg->GetValue("prefixes_2d", pszPrefixes) && pszPrefixes)
	{
		strncpy(s.szPrefixes2D, pszPrefixes, NGP_REV_PREFIXES_LEN - 1);
		s.szPrefixes2D[NGP_REV_PREFIXES_LEN - 1] = 0;
	}
	pCfg->GetValue("absorption", s.fAbsorption);
	pCfg->GetValue("decay_min", s.fDecayMin);
	pCfg->GetValue("decay_max", s.fDecayMax);
	pCfg->GetValue("predelay_max", s.fPreDelayMax);
	pCfg->GetValue("damp", s.fDamp);
	pCfg->GetValue("width", s.fWidth);
	pCfg->GetValue("ray_length", s.fRayLength);
	pCfg->GetValue("rays_per_frame", s.nRaysPerFrame);
	pCfg->GetValue("enclosed_min", s.fEnclosedMin);
	pCfg->GetValue("enclosed_full", s.fEnclosedFull);
	pCfg->GetValue("roof_min", s.fRoofMin);	// [NGP] section 126: the open sky test
	pCfg->GetValue("roof_full", s.fRoofFull);
	pCfg->GetValue("smooth", s.fSmooth);
	int nPresets = s.bPresets ? 1 : 0;
	pCfg->GetValue("presets", nPresets);
	s.bPresets = (nPresets != 0);
	float fBudgetMb = (float)s.nBudgetBytes / (1024.0f * 1024.0f);
	if (pCfg->GetValue("budget_mb", fBudgetMb))
		s.nBudgetBytes = (int)(fBudgetMb * 1024.0f * 1024.0f);
	pCfg->GetValue("max_seconds", s.fMaxSeconds);
	int nUw = s.bUnderwater ? 1 : 0;
	pCfg->GetValue("underwater", nUw);
	s.bUnderwater = (nUw != 0);
	pCfg->GetValue("underwater_cutoff", s.fUwCutoff);
	pCfg->GetValue("underwater_gain", s.fUwGain);
	pCfg->GetValue("underwater_fade", s.fUwFade);
	NGP_RoomReverbSet(s);
	return pH->EndFunction(1);
}

// Game:NGPRoomReverbInfo(): { installed, on, mixer, rate, voices, started,
// sent, skipped_2d, skipped_packed, cached, cache_bytes, blocks, send_peak,
// wet_peak (int16 units, the last second), enclosed, roof, size, decay, predelay,
// level (the room's numbers now), preset_env, preset_used, callback_max_us,
// underwater, underwater_mix }.
int CScriptObjectGame::NGPRoomReverbInfo(IFunctionHandler *pH)
{
	SNGPRevInfo info;
	NGP_RoomReverbInfo(info);
	SNGPRevSettings s;
	NGP_RoomReverbGet(s);
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("installed", info.bInstalled ? 1 : 0);
	pRes->SetValue("on", s.bOn ? 1 : 0);
	pRes->SetValue("mixer", info.nMixer);
	pRes->SetValue("rate", info.nRate);
	pRes->SetValue("voices", info.nVoices);
	pRes->SetValue("started", info.nStarted);
	pRes->SetValue("sent", info.nSent);
	pRes->SetValue("skipped_2d", info.nSkipped2D);
	pRes->SetValue("skipped_packed", info.nSkippedPacked);
	pRes->SetValue("cached", info.nCached);
	pRes->SetValue("cache_bytes", info.nCacheBytes);
	pRes->SetValue("blocks", info.nBlocks);
	pRes->SetValue("rays", info.nRays);	// [NGP] section 126: physics rays cast since start
	pRes->SetValue("send_peak", info.fSendPeak);
	pRes->SetValue("wet_peak", info.fWetPeak);
	pRes->SetValue("enclosed", info.fEnclosed);
	pRes->SetValue("roof", info.fRoof);	// [NGP] section 126: share of the high rays that hit
	pRes->SetValue("size", info.fSize);
	pRes->SetValue("decay", info.fDecay);
	pRes->SetValue("predelay", info.fPreDelay);
	pRes->SetValue("level", info.fLevel);
	pRes->SetValue("preset_env", info.nPresetEnv);
	pRes->SetValue("preset_used", info.bPresetUsed ? 1 : 0);
	pRes->SetValue("callback_max_us", info.fCallbackMaxUs);
	pRes->SetValue("vb_rendered", info.nVbRendered);
	pRes->SetValue("vb_paused", info.nVbPaused);
	pRes->SetValue("vb_silent", info.nVbSilent);
	pRes->SetValue("vb_no3d", info.nVbNo3D);
	pRes->SetValue("vb_quiet", info.nVbQuiet);
	pRes->SetValue("last_vol", info.nDbgVol);
	pRes->SetValue("last_freq", info.nDbgFreq);
	pRes->SetValue("last_pos", info.nDbgPos);
	pRes->SetValue("last_loop_a", info.nDbgLoopA);
	pRes->SetValue("last_loop_b", info.nDbgLoopB);
	pRes->SetValue("last_frames", info.nDbgFrames);
	pRes->SetValue("last_dist", info.fDbgDist);
	pRes->SetValue("last_gain", info.fDbgGain);
	pRes->SetValue("underwater", info.bUnderwater ? 1 : 0);	// [NGP] section 126: the camera under water
	pRes->SetValue("underwater_mix", info.fUwMix);
	return pH->EndFunction(*pRes);
}

// Game:NGPLoadMusic(path): with -DEVMODE, the music system's data replaced
// by the music library `path` (as a level load does, XSystemBase.cpp); the
// stream starts playing at once. Game:NGPLoadMusic() unloads it. Returns 1.
// Test level 1 has no music: the adrenaline autotest plays its own.
int CScriptObjectGame::NGPLoadMusic(IFunctionHandler *pH)
{
	if (!m_pGame->IsDevModeEnable())
		return pH->EndFunctionNull();
	IMusicSystem *pMusic = m_pSystem->GetIMusicSystem();
	if (!pMusic)
		return pH->EndFunctionNull();
	const char *pszPath = NULL;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, pszPath) || !pszPath)
	{
		pMusic->Unload();
		return pH->EndFunction(1);
	}
	pMusic->Pause(true);
	bool bOk = pMusic->LoadFromXML(pszPath, false);
	pMusic->Pause(false);
	if (!bOk)
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

// [NGP] Game:NGPWeaponMaterialSlots(): the number of weapon material slots
// that carry a preset or the preview after the last pass of
// NGPWeaponMaterials.cpp (autotest "weapon_materials").
int CScriptObjectGame::NGPWeaponMaterialSlots(IFunctionHandler *pH)
{
	return pH->EndFunction(NGP_WeaponMaterialsAppliedSlots());
}

//////////////////////////////////////////////////////////////////////
// [NGP] section 96 Game:NGPWeaponModelPath(path): the model file to load for a
// weapon model path, its copy under Objects/Weapons/HD/ when ngp_wmodel_hd is
// on and the file exists (NGPWeaponModels.cpp); the path itself otherwise.
// BasePickup's LoadGeometry asks it (PATCH 78), so pickups show the model
// the weapon classes load.
int CScriptObjectGame::NGPWeaponModelPath(IFunctionHandler *pH)
{
	const char *pszPath = NULL;
	if (pH->GetParamCount() < 1 || pH->GetParamType(1) != svtString || !pH->GetParam(1, pszPath) || !pszPath)
		return pH->EndFunctionNull();
	return pH->EndFunction(NGP_WeaponModelPath(m_pSystem, pszPath));
}

//////////////////////////////////////////////////////////////////////
// [NGP] section 96 Game:NGPWeaponModelHD(class): 1 when the loaded weapon class's
// first-person model is an HD model (loaded while ngp_wmodel_hd was on), nil
// when it is the game's or the class has made no models yet (its OnInit has
// them: the magazine's key). NGP_ADS picks the sight clip made for that model,
// NGP_Mags its magazine.
int CScriptObjectGame::NGPWeaponModelHD(IFunctionHandler *pH)
{
	const char *pszClass = NULL;
	if (!m_pGame || pH->GetParamCount() < 1 || pH->GetParamType(1) != svtString || !pH->GetParam(1, pszClass) || !pszClass)
		return pH->EndFunctionNull();
	CWeaponSystemEx *pWeapons = m_pGame->GetWeaponSystemEx();
	CWeaponClass *pWC = pWeapons ? pWeapons->GetWeaponClassByName(pszClass) : NULL;
	if (!pWC || !NGP_WeaponModelIsHD(pWC->GetNGPCharacterFile()))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] section 96 Game:NGPWeaponModelSet(class): the set the loaded weapon
// class's first-person model comes from: "hd" (Far Cry HD Edition's,
// Objects/Weapons/HD/), "ngphd" (NGPlus's own, Objects/Weapons/NGPHD/), nil
// for the game's model or a class that has made no models yet. NGP_ADS takes
// the pose made for that model, NGP_Mags its magazine.
int CScriptObjectGame::NGPWeaponModelSet(IFunctionHandler *pH)
{
	const char *pszClass = NULL;
	if (!m_pGame || pH->GetParamCount() < 1 || pH->GetParamType(1) != svtString || !pH->GetParam(1, pszClass) || !pszClass)
		return pH->EndFunctionNull();
	CWeaponSystemEx *pWeapons = m_pGame->GetWeaponSystemEx();
	CWeaponClass *pWC = pWeapons ? pWeapons->GetWeaponClassByName(pszClass) : NULL;
	int nSet = pWC ? NGP_WeaponModelSet(pWC->GetNGPCharacterFile()) : 0;
	if (nSet == NGP_WMODEL_HD_EDITION)
		return pH->EndFunction("hd");
	if (nSet == NGP_WMODEL_NGPLUS)
		return pH->EndFunction("ngphd");
	return pH->EndFunctionNull();
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPWeaponMaterialProbe(what [, template]): with -DEVMODE, the
// slots WeaponMaterials.xml lists for one weapon model as they are now
// (NGPWeaponMaterials.cpp, autotest "weapon_materials"). `what` is a weapon
// class name (its first-person model) or a world model file (a name with
// a '/': the object the runtime holds, which pickups and entities drawing
// that file share). Returns { slots, ours (carrying the item the runtime
// put there), cgf (carrying the model's own CGF material), templ (whose
// shader has template `template` registered), hd (carrying an item built
// with the HD weapon textures, ngp_wmtl_hd), shader (the first slot's) },
// or nil: no -DEVMODE, the class not loaded, a model the runtime does not hold.
int CScriptObjectGame::NGPWeaponMaterialProbe(IFunctionHandler *pH)
{
	if (!m_pGame || !m_pGame->IsDevModeEnable() || pH->GetParamCount() < 1)
		return pH->EndFunctionNull();
	const char *pszTemplate = NULL;
	if (pH->GetParamCount() >= 2 && pH->GetParamType(2) == svtString)
		pH->GetParam(2, pszTemplate);
	SNGPWeaponMaterialProbe probe;
	bool bFound = false;
	const char *pszWhat = NULL;
	if (pH->GetParamType(1) == svtString && pH->GetParam(1, pszWhat) && pszWhat)
	{
		if (strchr(pszWhat, '/') || strchr(pszWhat, '\\'))
			bFound = NGP_WeaponMaterialsProbeObject(m_pSystem, pszWhat, pszTemplate, probe);
		else
			bFound = NGP_WeaponMaterialsProbeClass(m_pSystem, m_pGame->GetWeaponSystemEx(), pszWhat, pszTemplate, probe);
	}
	if (!bFound)
		return pH->EndFunctionNull();
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("slots", probe.nSlots);
	pRes->SetValue("ours", probe.nOurs);
	pRes->SetValue("cgf", probe.nCgf);
	pRes->SetValue("templ", probe.nTempl);
	pRes->SetValue("hd", probe.nHd);
	pRes->SetValue("shader", probe.szShader);
	return pH->EndFunction(*pRes);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPResetSurfaces(): with -DEVMODE, does to the game's surface
// manager in the running level what a level load did to it before section
// 66 (CXGame::Reset: the scripts unloaded, then the vanilla
// CXSurfaceMgr::Reset): the material scripts are unloaded and every
// physical material is forgotten but mat_default and mat_water. An object
// loaded before keeps its surface ids, and they read mat_default until
// something asks for their material by name again: a level load does it for
// the objects it physicalizes, NGPWeaponMaterials for the world models it
// holds across loads. Autotest "weapon_materials": the condition of a held
// model in a level where no other object has its material. Returns the
// number of material scripts, 0 without -DEVMODE.
int CScriptObjectGame::NGPResetSurfaces(IFunctionHandler *pH)
{
	if (!m_pGame || !m_pGame->IsDevModeEnable())
		return pH->EndFunction(0);
	CXSurfaceMgr &surfaces = m_pGame->m_XSurfaceMgr;
	int nCount = surfaces.GetMaterialCount();
	for (int i = 0; i < nCount; i++)
	{
		// The path CXSurfaceMgr::LoadMaterials gave the script (no subfolders).
		string sScript = string("scripts/materials/") + surfaces.GetMaterialNameByIndex(i) + ".lua";
		m_pScriptSystem->UnloadScript(sScript.c_str());
	}
	surfaces.Reset(false);
	m_pSystem->GetILog()->Log("\001[NGP] surface manager reset (%d material scripts)", nCount);
	return pH->EndFunction(nCount);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPEnginePatched(): 1 when the Cry3DEngine IsBoxOccluded
// zero-step loop fix is in place (NGPEnginePatch.cpp), else 0.
int CScriptObjectGame::NGPEnginePatched(IFunctionHandler *pH)
{
	return pH->EndFunction(NGP_PatchBoxOcclusionLoop(NULL, 0) ? 1 : 0);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPPhysicsPatched(): 1 when the CryPhysics
// GetUnprojectionCandidates fan bound is in place (NGPEnginePatch.cpp,
// CRYGAME_DLL_SPEC section 103), else 0.
int CScriptObjectGame::NGPPhysicsPatched(IFunctionHandler *pH)
{
	return pH->EndFunction(NGP_PatchPhysicsFanLimit(NULL, 0) ? 1 : 0);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPAITargetGuard(): { found = 1 when CryAISystem v1.4 matched
// (else 0), cleared = AI target pointers cleared since the start }
// (NGPAITargetGuard.cpp, CRYGAME_DLL_SPEC section 125).
int CScriptObjectGame::NGPAITargetGuard(IFunctionHandler *pH)
{
	_SmartScriptObject pOut(m_pScriptSystem);
	pOut->SetValue("found", NGP_AITargetGuardFound() ? 1 : 0);
	pOut->SetValue("cleared", NGP_AITargetGuardCleared());
	return pH->EndFunction(*pOut);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPAITargetGuardTest(id): -DEVMODE only. At the next frame,
// before the guard's check, the attention target of entity id's puppet
// becomes an object whose methods pop one argument (the 2026-11-22 crash:
// with ngp_ai_target_guard 0 the AI update then fails in CPuppet::Update).
// 1 when id has a puppet, else nil.
int CScriptObjectGame::NGPAITargetGuardTest(IFunctionHandler *pH)
{
	int nId = 0;
	if (!m_pGame->IsDevModeEnable() || pH->GetParamCount() < 1 || !pH->GetParam(1, nId))
		return pH->EndFunctionNull();
	IEntity *pEntity = m_pSystem->GetIEntitySystem()->GetEntity(nId);
	if (!NGP_AITargetGuardPlantStale(pEntity))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPKeyboardLayout(): the game thread's keyboard layout and its
// switches (NGPKeyboardLayout.cpp): { hkl = "04190419" (hex), lang = its
// language id (1049), changes = layout changes seen since the start,
// requests = switches the layout hotkeys asked for, keynames = 1 when
// CryInput's key-name table can be built again (else 0), codepage = the
// layout's ANSI code page (0: none), acp = the system's ANSI code page,
// fonts = 1 when the game's fonts draw the layout's code page, so the
// character keys are named by the layout's letters (§55, else 0: US names) }.
int CScriptObjectGame::NGPKeyboardLayout(IFunctionHandler *pH)
{
	NGPKeyboardLayoutInfo info;
	NGP_KeyboardLayoutGetInfo(&info);
	char szHKL[16];
	sprintf(szHKL, "%08X", info.nHKL);
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("hkl", szHKL);
	pRes->SetValue("lang", (int)(info.nHKL & 0xFFFF));
	pRes->SetValue("changes", info.nChanges);
	pRes->SetValue("requests", info.nRequests);
	pRes->SetValue("keynames", info.bKeyNames ? 1 : 0);
	unsigned int nNGPCP = NGP_LayoutCodePage(info.nHKL);	// [NGP] §55
	pRes->SetValue("codepage", (int)nNGPCP);
	pRes->SetValue("acp", (int)GetACP());
	pRes->SetValue("fonts", NGP_FontsDrawCodePage(nNGPCP) ? 1 : 0);
	return pH->EndFunction(*pRes);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPHeapCheck(): walks CrySystem's small-block free lists now
// (NGPHeapCheck.cpp; CXGame::Update does the same every frame). 1 = sound,
// 0 = a list is broken (logged, like the per-frame check), nil = the check
// is off (CrySystem.dll without the known allocator code).
// Game:NGPHeapCheck(1) instead runs the walk on synthetic broken lists
// (NGP_HeapCheckSelfTest): 1 when each break is caught, 0 otherwise.
// Game:NGPHeapCheck(2) walks every list to its end (NGP_HeapCheckFull).
int CScriptObjectGame::NGPHeapCheck(IFunctionHandler *pH)
{
	int nMode = 0;
	if (pH->GetParamCount() >= 1)
		pH->GetParam(1, nMode);
	if (nMode == 1)
		return pH->EndFunction(NGP_HeapCheckSelfTest() ? 1 : 0);
	if (!NGP_HeapCheckArm(NULL, 0))
		return pH->EndFunctionNull();
	char szReport[256];
	int nNodes = 0;
	if ((nMode == 2 ? NGP_HeapCheckFull(szReport, sizeof(szReport), &nNodes)
		: NGP_HeapCheckRun(szReport, sizeof(szReport))) >= 0)
	{
		m_pSystem->GetILog()->LogError("[NGP] HEAPCHK broken free list in CrySystem.dll: %s", szReport);
		return pH->EndFunction(0);
	}
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPHeapGuard(): the heap guard's state and counters
// (NGPHeapGuard.cpp, CRYGAME_DLL_SPEC.md section 51): { pool, crymalloc, proxy
// (1 when that part is hooked), guard (ngp_heap_guard), diag (-DEVMODE
// diagnostics), calls, offmain_alloc, offmain_free, offmain_crymalloc,
// offmain_cryfree, overlaps, sites (diagnostics only),
// double_frees, double_free_skips, proxies_deferred, proxies_freed_main,
// proxies_off_main, proxies_overflow, proxies_pending, lock_contended,
// lock_blocked, lock_steals, lock_max_wait_us }. calls is rounded past 2^24.
int CScriptObjectGame::NGPHeapGuard(IFunctionHandler *pH)
{
	NGPHeapGuardStats st;
	NGP_HeapGuardGetStats(&st);
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("pool", st.bPool);
	pRes->SetValue("crymalloc", st.bCryMalloc);
	pRes->SetValue("proxy", st.bProxy);
	pRes->SetValue("guard", st.nGuard);
	pRes->SetValue("diag", st.bDiag);
	pRes->SetValue("calls", (float)st.fCalls);
	pRes->SetValue("offmain_alloc", st.nOffMainAlloc);
	pRes->SetValue("offmain_free", st.nOffMainFree);
	pRes->SetValue("offmain_crymalloc", st.nOffMainCryAlloc);
	pRes->SetValue("offmain_cryfree", st.nOffMainCryFree);
	pRes->SetValue("overlaps", st.nOverlaps);
	pRes->SetValue("sites", st.nSites);
	pRes->SetValue("double_frees", st.nDoubleFrees);
	pRes->SetValue("double_free_skips", st.nDoubleFreeSkips);
	pRes->SetValue("proxies_deferred", st.nProxyDeferred);
	pRes->SetValue("proxies_freed_main", st.nProxyFreedMain);
	pRes->SetValue("proxies_off_main", st.nProxyOffMain);
	pRes->SetValue("proxies_overflow", st.nProxyOverflow);
	pRes->SetValue("proxies_pending", st.nProxyPending);
	pRes->SetValue("lock_contended", st.nLockContended);
	pRes->SetValue("lock_blocked", st.nLockBlocked);
	pRes->SetValue("lock_steals", st.nLockSteals);
	pRes->SetValue("lock_max_wait_us", st.nLockMaxWaitUs);
	return pH->EndFunction(*pRes);
}

// [NGP] Heap guard test: drops the last reference of a stream proxy on a
// thread of its own (NGP_HeapGuardRunOnThread).
static void NGP_HeapGuardReleaseProxy(void *p)
{
	((IReadStream *)p)->Release();
}

// [NGP] A stream proxy of a finished read whose last reference goes away on
// another thread: with the guard it waits for the main thread (deferred 1),
// without it it dies on that thread (off_main 1).
static bool NGP_HeapGuardProxyTest(ISystem *pSystem, IScriptObject *pRes)
{
	IStreamEngine *pStreams = pSystem->GetStreamEngine();
	if (!pStreams)
		return false;
	IReadStreamPtr pStream = pStreams->StartRead("NGPHeapGuard", "scripts/main.lua", NULL, NULL);
	if (!pStream)
		return false;
	pStream->Wait();
	// The engine's own references: the executed queue (finalized by Update)
	// and the read lock the worker drops right after the read.
	for (int i = 0; i < 200 && pStream->NumRefs() > 1; i++)
	{
		pStreams->Update(IStreamEngine::FLAGS_DISABLE_CALLBACK_TIME_QUOTA);
		Sleep(5);
	}
	int nRefs = pStream->NumRefs();
	int nError = pStream->IsError() ? 1 : 0;
	NGPHeapGuardStats a, b;
	NGP_HeapGuardGetStats(&a);
	IReadStream *pRaw = pStream;
	pRaw->AddRef();
	pStream = NULL;		// ours is the last reference now
	unsigned int nTid = NGP_HeapGuardRunOnThread(NGP_HeapGuardReleaseProxy, pRaw);
	NGP_HeapGuardGetStats(&b);
	pRes->SetValue("refs", nRefs);
	pRes->SetValue("error", nError);
	pRes->SetValue("thread", (int)nTid);
	pRes->SetValue("deferred", b.nProxyDeferred - a.nProxyDeferred);
	pRes->SetValue("off_main", b.nProxyOffMain - a.nProxyOffMain);
	pRes->SetValue("pending", b.nProxyPending);
	return true;
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPHeapGuardTest(kind, ...), -DEVMODE only (autotest
// "heapguard"; nil without -DEVMODE or for an unknown kind):
//   "pool", threads (3), ms (300) -> { ops, bad, overlaps }: threads
//       allocate, tag, check and free blocks of CrySystem's STLport pool
//       at once (NGP_HeapGuardHammer). Without the guard this damages the
//       game's heap: a red run crashes sooner or later.
//   "crymalloc", threads (3), ms (300) -> { ops, bad, overlaps }: the same
//       through CryMalloc / CryFree, the allocator of every module's new.
//   "proxy" -> { refs, error, thread, deferred, off_main, pending }
//       (NGP_HeapGuardProxyTest above).
//   "doublefree", bytes (80) -> { skipped }: a block freed twice; without
//       the guard its free list links to itself.
int CScriptObjectGame::NGPHeapGuardTest(IFunctionHandler *pH)
{
	const char *pszKind = NULL;
	if (!m_pGame || !m_pGame->IsDevModeEnable() || pH->GetParamCount() < 1
		|| !pH->GetParam(1, pszKind) || !pszKind)
		return pH->EndFunctionNull();
	int nArg2 = 0, nArg3 = 0;
	bool bArg2 = pH->GetParamCount() >= 2 && pH->GetParam(2, nArg2);
	bool bArg3 = pH->GetParamCount() >= 3 && pH->GetParam(3, nArg3);
	_SmartScriptObject pRes(m_pScriptSystem);
	if (strcmp(pszKind, "pool") == 0 || strcmp(pszKind, "crymalloc") == 0)
	{
		NGPHeapGuardHammer h;
		int nWhat = pszKind[0] == 'c' ? NGP_HG_HAMMER_CRYMALLOC : NGP_HG_HAMMER_POOL;
		if (!NGP_HeapGuardHammer(nWhat, bArg2 ? nArg2 : 3, bArg3 ? nArg3 : 300, &h))
			return pH->EndFunctionNull();
		pRes->SetValue("ops", h.nOps);
		pRes->SetValue("bad", h.nBad);
		pRes->SetValue("overlaps", h.nOverlaps);
	}
	else if (strcmp(pszKind, "proxy") == 0)
	{
		if (!NGP_HeapGuardProxyTest(m_pSystem, pRes))
			return pH->EndFunctionNull();
	}
	else if (strcmp(pszKind, "doublefree") == 0)
		pRes->SetValue("skipped", NGP_HeapGuardDoubleFreeTest(bArg2 ? nArg2 : 80));
	else
		return pH->EndFunctionNull();
	return pH->EndFunction(*pRes);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPGetPhysInfo(entId): the physics of an entity's body, for
// tuning pickup buoyancy (PICKUP_SPEC.md "Water"). A table { mass (kg),
// submerged (fraction of the hull volume under water, last step), parts },
// or nil. CryPhysics CRigidEntity::ApplyBuoyancy: lift = water_density *
// submerged volume * g, so a body floating at rest has mass = water_density
// * submerged * hull volume -- the autotest derives the hull volume from it.
// (The parts' geometry volume is not readable here: pe_params_part comes
// back empty from the retail physics.)
int CScriptObjectGame::NGPGetPhysInfo(IFunctionHandler *pH)
{
	int entId = 0;

	if ((pH->GetParamCount() < 1) || !pH->GetParam(1, entId) || !m_pSystem)
	{
		return pH->EndFunctionNull();
	}

	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entId);
	IPhysicalEntity *pPhys = (pEnt ? pEnt->GetPhysics() : 0);

	if (!pPhys)
	{
		return pH->EndFunctionNull();
	}

	pe_status_dynamics sd;

	if (!pPhys->GetStatus(&sd))
	{
		return pH->EndFunctionNull();
	}

	pe_status_nparts snp;
	int nParts = pPhys->GetStatus(&snp);

	_SmartScriptObject pTable(m_pScriptSystem);

	pTable->SetValue("mass", sd.mass);
	pTable->SetValue("submerged", sd.submergedFraction);
	pTable->SetValue("parts", nParts);

	// [NGP] the first part's collision flags: what it is (flags) and what it
	// collides with (flags_collider), the severed pieces' check
	// (DISMEMBER_SPEC "Severed pieces"). CPhysicalEntity::GetParams fills a
	// part but answers 0 for it (no return in its pe_params_part branch):
	// filled when flagsAND is no longer the constructor's -1
	if (nParts > 0)
	{
		pe_params_part pp;
		pp.ipart = 0;
		pPhys->GetParams(&pp);
		if (pp.flagsAND != (unsigned int)-1)
		{
			pTable->SetValue("flags", (int)pp.flagsOR);
			pTable->SetValue("flags_collider", (int)pp.flagsColliderOR);
		}
	}

	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPLivingInfo(entId): what holds a living character up, for the
// log of AIs in the air (DEBUG_SPEC.md "Floating AIs", CRYGAME_DLL_SPEC
// section 87). nil for an entity without living physics, else a table:
//   flying (1 / 0), fly_time (s): no ground contact, and for how long;
//   ground: "terrain" / "static" (a brush, vegetation) / "entity" / "none",
//   what the physics last stood it on, ground_id (that entity), ground_h (z
//   of that contact);
//   gravity, swimming (1: moves in 3D), active: pe_player_dynamics as the
//   physics has them;
// and for a player or an AI (CPlayer):
//   ladder (m_stats.onLadder), ladder_move (an NGPLadderMove target),
//   mounted (the id of m_pMountedWeapon), vehicle (the id of the vehicle it
//   sits in), water (m_stats.fKWater), swim (IsSwimming), bound (bound to a
//   parent entity).
// CPlayer::UpdatePhysics sets gravity 0, and with it swimming, while the
// character is on a ladder or at a mounted weapon.
int CScriptObjectGame::NGPLivingInfo(IFunctionHandler *pH)
{
	int entId = 0;

	if ((pH->GetParamCount() < 1) || !pH->GetParam(1, entId) || !m_pSystem || !m_pPhysicalWorld)
	{
		return pH->EndFunctionNull();
	}

	IEntity *pEnt = m_pSystem->GetIEntitySystem()->GetEntity((EntityId)entId);
	IPhysicalEntity *pPhys = (pEnt ? pEnt->GetPhysics() : 0);

	if (!pPhys || pPhys->GetType() != PE_LIVING)
	{
		return pH->EndFunctionNull();
	}

	pe_status_living sl;

	if (!pPhys->GetStatus(&sl))
	{
		return pH->EndFunctionNull();
	}

	pe_player_dynamics pd;
	pPhys->GetParams(&pd);

	// the terrain is the world's heightfield entity, physical id -1 (section 52)
	const char *pszGround = "none";
	int nGroundId = 0;
	if (sl.pGroundCollider)
	{
		if (sl.pGroundCollider == m_pPhysicalWorld->GetPhysicalEntityById(-1))
		{
			pszGround = "terrain";
		}
		else
		{
			// [NGP] the ground collider can outlive its entity (one removed this
			// frame: its physics goes later), and then its foreign data points at
			// a freed IEntity: reading it crashed (regression 2026-11-26,
			// dismember_living). CEntity makes its physics with its own id, so
			// the entity is looked up by that id and must still own the collider.
			int nPhysId = m_pPhysicalWorld->GetPhysicalEntityId(sl.pGroundCollider);
			IEntity *pOn = (nPhysId > 0 && m_pEntitySystem) ? m_pEntitySystem->GetEntity((EntityId)nPhysId) : 0;
			if (pOn && pOn->GetPhysics() == sl.pGroundCollider && !pOn->IsGarbage())
			{
				pszGround = "entity";
				nGroundId = (int)pOn->GetId();
			}
			else
			{
				pszGround = "static";
			}
		}
	}

	_SmartScriptObject pTable(m_pScriptSystem);

	pTable->SetValue("flying", sl.bFlying ? 1 : 0);
	pTable->SetValue("fly_time", sl.timeFlying);
	pTable->SetValue("ground", pszGround);
	pTable->SetValue("ground_id", nGroundId);
	pTable->SetValue("ground_h", sl.groundHeight);
	pTable->SetValue("gravity", pd.gravity);
	pTable->SetValue("swimming", pd.bSwimming ? 1 : 0);
	pTable->SetValue("active", pd.bActive ? 1 : 0);

	CPlayer *pPlayer = NGP_GetPlayerByEntityId(m_pEntitySystem, entId);
	if (pPlayer)
	{
		pTable->SetValue("ladder", pPlayer->m_stats.onLadder ? 1 : 0);
		pTable->SetValue("ladder_move", pPlayer->m_bNGPLadderMove ? 1 : 0);
		pTable->SetValue("mounted", pPlayer->m_pMountedWeapon ? (int)pPlayer->m_pMountedWeapon->GetId() : 0);
		CVehicle *pVehicle = pPlayer->GetVehicle();
		pTable->SetValue("vehicle", (pVehicle && pVehicle->GetEntity()) ? (int)pVehicle->GetEntity()->GetId() : 0);
		pTable->SetValue("water", pPlayer->m_stats.fKWater);
		pTable->SetValue("swim", pPlayer->IsSwimming() ? 1 : 0);
		pTable->SetValue("bound", pEnt->IsBound() ? 1 : 0);
	}

	return pH->EndFunction(*pTable);
}

int CScriptObjectGame::NGPGetFireGeometry(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 1)
		return pH->EndFunctionNull();
	int shooterId = 0;
	pH->GetParam(1, shooterId);

	CPlayer *pShooter = NGP_GetPlayerByEntityId(m_pEntitySystem, shooterId);
	if (!pShooter) return pH->EndFunctionNull();

	Vec3 firePos    = pShooter->m_vEyePos;
	Vec3 fireAngles = pShooter->m_vEyeAngles + pShooter->m_vShake;

	// [NGP] Game:NGPGetFireGeometry: a local driver whose vehicle has a gun aims
	// down the screen centre's ray, the camera ray CVehicle::UpdateWeaponPosAngl
	// turns the gun to (first person the smoothed seat camera, third person the
	// entity camera). The eye angles are not it in third person: the chase
	// camera sits above and behind and pitches down, so Ballistics V2's bullets
	// (BasicWeapon PATCH 15c) flew above the crosshair (the user's report,
	// 2026-11-22). Same seat test as CPlayer::GetFirePosAngles' vehicle branch.
	CVehicle *pVehicle = pShooter->GetVehicle();
	if (pVehicle && pShooter->IsMyPlayer() && pShooter->m_stats.inVehicleState == CPlayer::PVS_DRIVER)
	{
		const string &sWeapon = pVehicle->GetWeaponName(pShooter->m_stats.inVehicleState);
		if (!sWeapon.empty() && sWeapon != pVehicle->m_sNoWeaponName)
		{
			if (pShooter->m_bFirstPerson)
			{
				firePos    = pShooter->m_vCurCamposVhcl;
				fireAngles = pShooter->m_vCurAngleVhcl;
			}
			else
			{
				IEntityCamera *pCamera = pShooter->GetEntity()->GetCamera();
				if (pCamera)
				{
					firePos    = pCamera->GetPos();
					fireAngles = pCamera->GetAngles();
				}
			}
		}
	}

	Vec3 dir(0, -1, 0);
	Matrix44 tm = Matrix44::CreateRotationZYX(-fireAngles * gf_DEGTORAD);
	dir = GetTransposed44(tm) * dir;

	CScriptObjectVector vPos(m_pScriptSystem);
	CScriptObjectVector vDir(m_pScriptSystem);
	vPos = (Vec3d)firePos;
	vDir = (Vec3d)dir;

	_SmartScriptObject pTable(m_pScriptSystem);
	pTable->BeginSetGetChain();
	pTable->SetValueChain("pos", vPos);
	pTable->SetValueChain("dir", vDir);
	pTable->EndSetGetChain();
	return pH->EndFunction(*pTable);
}

//////////////////////////////////////////////////////////////////////
// [NGP] section 100: character decals across dismemberment (NGPCharDecals.cpp)
//////////////////////////////////////////////////////////////////////

int CScriptObjectGame::NGPCharDecal(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 5)
		return pH->EndFunctionNull();
	int entId = 0;
	CScriptObjectVector vPos(m_pScriptSystem, true), vDir(m_pScriptSystem, true);
	SNGPCharDecal d;
	INT_PTR nTid = 0;
	int nCookie = 0;
	if (!pH->GetParam(1, entId) || !pH->GetParam(2, *vPos) || !pH->GetParam(3, *vDir) || !pH->GetParam(4, d.fSize)
		|| !pH->GetParamUDVal(5, nTid, nCookie))
		return pH->EndFunctionNull();
	Vec3 p = vPos.Get(), v = vDir.Get();
	d.fPos[0] = p.x; d.fPos[1] = p.y; d.fPos[2] = p.z;
	d.fDir[0] = v.x; d.fDir[1] = v.y; d.fDir[2] = v.z;
	d.nTid = (int)nTid;
	int r = NGP_CharDecalLay(m_pSystem, entId, d);
	if (r < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(r);
}

int CScriptObjectGame::NGPCharDecalReplay(IFunctionHandler *pH)
{
	int entId = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, entId))
		return pH->EndFunctionNull();
	return pH->EndFunction(NGP_CharDecalReplay(m_pSystem, entId));
}

int CScriptObjectGame::NGPCharDecalCopy(IFunctionHandler *pH)
{
	int fromId = 0, toId = 0;
	const char *pszBones = NULL;
	if (pH->GetParamCount() < 3 || !pH->GetParam(1, fromId) || !pH->GetParam(2, toId) || !pH->GetParam(3, pszBones))
		return pH->EndFunctionNull();
	return pH->EndFunction(NGP_CharDecalCopy(m_pSystem, fromId, toId, pszBones));
}

int CScriptObjectGame::NGPCharDecalForget(IFunctionHandler *pH)
{
	int entId = 0, nClear = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, entId))
		return pH->EndFunctionNull();
	if (pH->GetParamCount() >= 2 && !pH->GetParam(2, nClear))
		nClear = 0;
	NGP_CharDecalForget(m_pSystem, entId, nClear != 0);
	return pH->EndFunction(1);
}

//////////////////////////////////////////////////////////////////////
// [NGP] section 113: CryAnimation's character decals grown fast and kept
// (NGPEnginePatch.cpp NGP_PatchCharDecals, NGPCharDecals.cpp).
// Game:NGPCharDecalBurst(seconds, speed): for `seconds` of real time the
// decals CryAnimation builds grow at `speed` m/s (the engine's 0.04 ..
// 0.06) and lie only on the faces turned to them. 1 when the growth was
// set, 0 when the retail code was not found (the faces are set either way),
// nil for arguments that are not two positive numbers.
int CScriptObjectGame::NGPCharDecalBurst(IFunctionHandler *pH)
{
	float fSeconds = 0.0f, fSpeed = 0.0f;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, fSeconds) || !pH->GetParam(2, fSpeed)
		|| !(fSeconds > 0.0f) || !(fSpeed > 0.0f))
		return pH->EndFunctionNull();
	return pH->EndFunction(NGP_CharDecalBurst(m_pSystem, fSeconds, fSpeed) ? 1 : 0);
}

// Game:NGPCharDecalLimit(vertices): the decal vertices a character keeps
// before CryAnimation erases decals at random (the engine's 1536; rounded
// up to a multiple of 256, at most 8192; 0 puts the engine's back). The
// limit in effect, or nil when the retail code was not found.
int CScriptObjectGame::NGPCharDecalLimit(IFunctionHandler *pH)
{
	int nVertices = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, nVertices))
		return pH->EndFunctionNull();
	int n = NGP_SetCharDecalVertexLimit(nVertices);
	if (n <= 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(n);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Game:NGPIsEditor(): 1 when the game runs inside the Sandbox editor
// (its game mode, or Ctrl+P), nil in the game (section 101). NGPlus writes
// no profile file there and the editor's switches reset it
// (NGP_OnEditorReset, EditorMode.lua).
int CScriptObjectGame::NGPIsEditor(IFunctionHandler *pH)
{
	if (m_pGame->m_bEditor)
		return pH->EndFunction(1);
	return pH->EndFunctionNull();
}

int CScriptObjectGame::NGPCharDecalCount(IFunctionHandler *pH)
{
	int entId = 0;
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, entId))
		return pH->EndFunctionNull();
	int n = NGP_CharDecalCount(m_pSystem, entId);
	if (n < 0)
		return pH->EndFunctionNull();
	return pH->EndFunction(n);
}

int CScriptObjectGame::NGPCharBoneFrame(IFunctionHandler *pH)
{
	int entId = 0;
	const char *pszBone = NULL;
	if (pH->GetParamCount() < 2 || !pH->GetParam(1, entId) || !pH->GetParam(2, pszBone))
		return pH->EndFunctionNull();
	float p[3], q[4];
	if (!NGP_CharBoneFrame(m_pSystem, entId, pszBone, p, q))
		return pH->EndFunctionNull();
	_SmartScriptObject t(m_pScriptSystem);
	t->SetValue("x", p[0]);
	t->SetValue("y", p[1]);
	t->SetValue("z", p[2]);
	t->SetValue("qx", q[0]);
	t->SetValue("qy", q[1]);
	t->SetValue("qz", q[2]);
	t->SetValue("qw", q[3]);
	return pH->EndFunction(*t);
}

int CScriptObjectGame::NGPCharPlaceByBone(IFunctionHandler *pH)
{
	if (pH->GetParamCount() < 10)
		return pH->EndFunctionNull();
	int entId = 0, nSlot = -1;
	const char *pszBone = NULL;
	float p[3], q[4];
	if (!pH->GetParam(1, entId) || !pH->GetParam(2, pszBone) || !pH->GetParam(3, nSlot))
		return pH->EndFunctionNull();
	for (int i = 0; i < 3; ++i)
		if (!pH->GetParam(4 + i, p[i]))
			return pH->EndFunctionNull();
	for (int i = 0; i < 4; ++i)
		if (!pH->GetParam(7 + i, q[i]))
			return pH->EndFunctionNull();
	if (!NGP_CharPlaceByBone(m_pSystem, entId, pszBone, nSlot, p, q))
		return pH->EndFunctionNull();
	return pH->EndFunction(1);
}
