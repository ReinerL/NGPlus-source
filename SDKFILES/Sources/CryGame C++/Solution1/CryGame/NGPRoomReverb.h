//////////////////////////////////////////////////////////////////////
// [NGP] Room reverb: the game's sounds ring in the room the player is in.
// CRYGAME_DLL_SPEC.md section 126, ROOM_REVERB_SPEC.md.
//
// crysound.dll (FMOD 3.61) mixes in software and runs DSP units over the
// mix; its own reverb is EAX hardware only, and a sample routed into a DSP
// unit of ours never reaches the unit's callback. So CryGame keeps an aux
// send of its own: every sample voice CrySoundSystem starts
// (CS_PlaySoundEx, hooked in NGPSoundSpeed.cpp) is followed, its PCM copied
// once into a mono cache, and a DSP unit after the SFX unit renders each
// voice into the send per mixer block from its play position read right
// there (CS_GetCurrentPosition is exact at that point; probe 2), scaled by
// its volume and a distance law, runs the send through a stereo reverb and
// adds the result to the 16-bit mix. Music (a stream) is never in the send;
// 2D voices only when their sound's name starts with one of the settings'
// prefixes (the player's own fire sounds).
//
// The room: rays from the listener (the camera) around and up measure how
// closed and how big the space is; that gives the reverb's decay time,
// pre-delay and level. The high rays look for a roof: under an open sky
// there is no reverb, whatever the walls around. A level's EAX preset area of an indoor kind (set
// through CS_Reverb_SetProperties, hooked) gives its decay instead.
// Outdoors the reverb fades out. Not in the editor, a dedicated server or
// multiplayer.
//
// Under water: while the camera is below the water's surface the whole mix
// (the reverb included) goes through a low-pass and loses some volume,
// faded in and out (ROOM_REVERB_SPEC.md "Under water"). Independent of the
// reverb's own on / off.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_ROOM_REVERB_H
#define NGP_ROOM_REVERB_H

#include "NGPWindowMode.h"

struct ISystem;
struct ISound;

#define NGP_REV_PREFIXES_LEN 256

// Everything Lua's Config sets (Game:NGPSetRoomReverb).
struct SNGPRevSettings
{
	bool bOn;
	float fWet;             // the reverb's level in a closed room (0 none)
	float fSendRolloff;     // a 3D voice's send = volume x (min / distance) ^ this
	float f2DSend;          // a 2D voice's send share (prefixes below)
	char szPrefixes2D[NGP_REV_PREFIXES_LEN];   // ';'-separated, lower case: 2D sounds sent
	float fAbsorption;      // Sabine's absorption of the walls: decay = 0.054 x size / this
	float fDecayMin, fDecayMax;     // s
	float fPreDelayMax;     // s
	float fDamp;            // 0..1 high-frequency damping of the tail (rays)
	float fWidth;           // 0..1 stereo width of the tail
	float fRayLength;       // m a ray looks this far
	int nRaysPerFrame;
	float fEnclosedMin;     // share of rays that hit: below it no reverb
	float fEnclosedFull;    // from it the full level
	float fRoofMin;         // [NGP] share of the high rays (65 degrees, straight up) that hit: below it no reverb
	float fRoofFull;        // from it the full level (an open sky above is outdoors)
	float fSmooth;          // s the room's numbers follow the rays this slowly
	bool bPresets;          // the level's indoor EAX presets give the decay
	int nBudgetBytes;       // the PCM cache
	float fMaxSeconds;      // longer samples are not cached (no send)
	bool bUnderwater;       // the mix muffled while the camera is under water
	float fUwCutoff;        // Hz the low-pass (two one-pole stages) under water
	float fUwGain;          // 0..1 the mix's volume under water
	float fUwFade;          // s the change on going under or coming up
};

// From CXGame::Init after NGP_SoundOcclusionInit (whose ISound::Play hook
// names the sound starting). Logs one line through pfnLog.
bool NGP_RoomReverbInit(ISystem *pSystem, NGP_WindowModeLogFn pfnLog);
// From ~CXGame before NGP_SoundOcclusionShutdown: the DSP unit freed, the
// import slot given back, the cache freed.
void NGP_RoomReverbShutdown();
// From the level / save load: voices forgotten, the tail cleared.
void NGP_RoomReverbReset();
// Every frame (CXGame::Update): rays cast, the room's numbers updated.
// bActive false (multiplayer, the editor, no level running: the main menu
// before a level has no physics grid for rays): the reverb fades out.
// bPlaying false (a menu or a cursor page over the game): no under-water
// filter, so the menu's own sounds stay clear.
void NGP_RoomReverbTick(float fDt, bool bActive, bool bPlaying);

void NGP_RoomReverbSet(const SNGPRevSettings &s);
void NGP_RoomReverbGet(SNGPRevSettings &s);

// From NGPSoundSpeed's CS_PlaySoundEx hook after the start: the channel,
// the sample asked for and the one it plays (a muffled twin when muffled);
// pSound is the ISound being played (NULL when the start did not come
// through ISound::Play).
void NGP_RoomReverbStarted(int nHandle, void *pOrig, void *pPlayed, ISound *pSound);
// From NGPSoundOcclusion's CS_Sample_Free hook and its twin frees: the
// sample's cached PCM and voices go, before crysound frees it.
void NGP_RoomReverbSampleFree(void *pSample);
// From NGPSoundOcclusion's CS_3D_SetAttributes hook: where CrySound put a
// channel (FMOD's axes). The callback cannot ask crysound for it.
void NGP_RoomReverbVoicePos(int nChannel, const float *pPos);
// From NGPSoundOcclusion's CS_Sample_SetMinMaxDistance hook: a sample's
// 3D min distance (the send's distance law starts there).
void NGP_RoomReverbMinMax(void *pSample, float fMin);

struct SNGPRevInfo
{
	bool bInstalled;
	int nMixer, nRate;
	int nVoices;            // followed now
	int nStarted, nSent;    // voices started / taken into the send since start
	int nSkipped2D, nSkippedPacked;
	int nCached, nCacheBytes;
	int nBlocks;            // mixer blocks processed
	int nRays;              // [NGP] physics rays cast since start (autotests: none before a level)
	float fSendPeak;        // the send's peak of the last second (int16 units)
	float fWetPeak;         // the reverb output's peak of the last second
	float fEnclosed;        // share of rays that hit (smoothed)
	float fRoof;            // share of the high rays that hit (smoothed)
	float fSize;            // m the rays' mean distance (smoothed)
	float fDecay, fPreDelay, fLevel;   // the reverb's target now
	int nPresetEnv;         // the EAX environment last set (-1 none)
	bool bPresetUsed;
	float fCallbackMaxUs;   // the DSP callback's longest run of the last second
	// voice blocks since start: rendered, paused, volume or frequency 0, a 3D
	// voice whose position is not known yet, too quiet; the last voice
	int nVbRendered, nVbPaused, nVbSilent, nVbNo3D, nVbQuiet;
	int nDbgVol, nDbgFreq, nDbgPos, nDbgLoopA, nDbgLoopB, nDbgFrames;
	float fDbgDist, fDbgGain;
	bool bUnderwater;       // the camera is under water now (the filter's target)
	float fUwMix;           // 0..1 how far the mix is muffled now
};
void NGP_RoomReverbInfo(SNGPRevInfo &info);

#endif // NGP_ROOM_REVERB_H
