//////////////////////////////////////////////////////////////////////
// [NGP] Sound occlusion: a 3D sound heard through walls is muffled.
// CRYGAME_DLL_SPEC.md section 123, SOUND_OCCLUSION_SPEC.md.
//
// When a 3D sample starts (ISound::Play of the retail CSound, hooked in its
// vtable for the sound's position; CS_PlaySoundEx through NGPSoundSpeed's
// import hook), the way from the listener to the sound through the level's
// vis areas and portals is priced (NGPSoundOcclusionRules.h): open doors and
// doorways, windows, closed doors (a door deactivates its portal). A way that
// is not clear plays a low-passed, quieter twin of the sample, made once from
// its PCM and kept in a cache. A looping sound is priced again while it plays:
// a twin of the new level starts on a second channel in step with it and the
// two cross-fade (the CSound keeps its own channel; CS_SetVolume is hooked to
// scale it). Not in the editor, a dedicated server or multiplayer; streams
// (music), 2D and listener-relative sounds are never touched.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SOUND_OCCLUSION_H
#define NGP_SOUND_OCCLUSION_H

#include "NGPWindowMode.h"
#include "NGPSoundOcclusionRules.h"

struct ISystem;

// Everything Lua's Config sets (Game:NGPSetSoundOcclusion).
struct SNGPOccSettings
{
	bool bOn;
	SNGPOccCosts costs;
	float fWindowSill;          // m a portal's bottom over the floor that makes it a window
	float fProbeLift;           // m a sound in no area is looked for again this much higher (on the floor)
	SNGPOccFilter aFilters[NGP_OCC_LEVELS];  // [NGP_OCC_LIGHT], [NGP_OCC_STRONG] used
	float fFade;                // s a looping sound's cross-fade
	float fLoopInterval;        // s between two pricings of a looping sound
	int nBudgetBytes;           // the twins' memory
	float fEvictAge;            // s unused before a twin may be freed for another
	float fLoudMin;             // m a sound whose 3D min distance is at least this (a loud one) is muffled one level less; 0 off
};

// From CXGame::Init after NGP_SoundSpeedInit (which must be in: its
// CS_PlaySoundEx hook asks this module). Logs one line through pfnLog.
bool NGP_SoundOcclusionInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog);
// From ~CXGame before NGP_SoundSpeedShutdown: loops' second channels
// stopped, twins freed, the import slots and the vtable slot given back.
void NGP_SoundOcclusionShutdown();
// From the level / save load: the loops are forgotten (their channels go).
void NGP_SoundOcclusionReset();
// Every frame (CXGame::Update): the loops priced again and faded. bActive
// false (multiplayer, the editor): nothing is muffled any more.
void NGP_SoundOcclusionTick(float fDt, bool bActive);
#define NGP_OCC_TICK_MAX_DT 0.25f   // s a hitch steps the fades no further than this

void NGP_SoundOcclusionSet(const SNGPOccSettings &s);
void NGP_SoundOcclusionGet(SNGPOccSettings &s);

// From NGPSoundSpeed's CS_PlaySoundEx hook: the sample to play instead of
// pSample (its twin when the sound starting is muffled) and its level.
void *NGP_SoundOcclusionPick(void *pSample, int *pLevel);
// Right after: the channel the sound got (a loop is followed from now on).
void NGP_SoundOcclusionStarted(int nHandle, void *pOrig, void *pPlayed, int nLevel);

// The level and cost of a sound at vPos (world) heard from the listener now
// (Game:NGPSoundOcclusionQuery; autotests). pszListener / pszSource: the vis
// areas' names ("" outdoors), at least 32 bytes each.
int NGP_SoundOcclusionQuery(const float *pPos, float *pCost, char *pszListener, char *pszSource);

struct SNGPOccInfo
{
	bool bInstalled;
	int nLayout;        // 2 the engine's portal data read, 1 the public API only, 0 none yet
	int nTwins, nTwinBytes;
	int nLoops, nShadows;
	int nPlayed, nMuffled, nTwinFailed;
	int nLastLevel;
	float fLastCost;
	int nLastHandle;
	int nLoopPriced;    // loop pricings since start
	int nEased;         // starts and loop pricings a loud sound took one level less
	int nLoopLastLevel; // the last of them
};
void NGP_SoundOcclusionInfo(SNGPOccInfo &info);
// The level of a channel the module knows (a loop's current target, else
// the level it was started at): -1 unknown.
int NGP_SoundOcclusionChannelLevel(int nHandle);

// The ISound whose ISound::Play is running now (the vtable hook), NULL
// outside one: the room reverb reads its name (section 126).
struct ISound;
ISound *NGP_SoundOcclusionPlaying();

#endif // NGP_SOUND_OCCLUSION_H
