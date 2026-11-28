//////////////////////////////////////////////////////////////////////
// [NGP] Sound speed: every sound plays at a share of its frequency while
// the Adrenaline perk's slow motion runs, but the music and the sounds
// played as kept (the Adrenaline heartbeat). CRYGAME_DLL_SPEC.md section 49.
//
// Every FMOD channel of the game is started and pitched by
// CrySoundSystem.dll through its imports from crysound.dll (FMOD 3.61
// renamed; no other module imports it): CS_PlaySoundEx (samples),
// CS_Stream_PlayEx (streamed sounds), CS_Stream_Play (the dynamic music
// system, its only caller) and CS_SetFrequency (CSound::Play, SetPitch,
// SetFrequency). Init points those four import slots of CrySoundSystem.dll
// at CryGame's functions, which call crysound.dll's own: a channel starts
// slowed from its first sample, a pitch change (a vehicle engine every
// frame) stays slowed, and each channel's own frequency is remembered so the
// end of the effect gives it back. Nothing in the retail DLLs' code changes.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SOUND_SPEED_H
#define NGP_SOUND_SPEED_H

#include <windows.h>
#include "NGPWindowMode.h"

// What a channel is: slowed, kept (played inside NGP_SoundSpeedKeepNext),
// or the music system's stream.
enum
{
	NGP_SND_SLOWED = 0,
	NGP_SND_KEPT = 1,
	NGP_SND_MUSIC = 2
};

// From CXGame::Init (game, not the editor or a dedicated server): puts the
// hooks in. Logs one line through pfnLog. True when all four are in.
bool NGP_SoundSpeedInit(NGP_WindowModeLogFn pfnLog);

// From ~CXGame: every channel back to its own frequency and the import
// slots back to crysound.dll, before CryGame.dll goes away.
void NGP_SoundSpeedShutdown();

// The share of its frequency every slowed channel plays at (1 = normal,
// clamped to 0.05..1). From CXGame::NGP_TimeScaleTick each frame; a change
// sets every playing channel at once.
void NGP_SoundSpeedSetFactor(float fFactor);

// While on, a channel that starts is kept: it plays at its own frequency
// whatever the factor (Game:NGPPlaySoundKept around ISound::Play). Turning
// it on forgets the last kept channel.
void NGP_SoundSpeedKeepNext(bool bOn);

// For Game:NGPSoundInfo (autotests).
bool NGP_SoundSpeedInstalled();
float NGP_SoundSpeedFactor();
// The handle of the last channel started of `nKind` (-1 for any kind), or -1.
int NGP_SoundSpeedLast(int nKind);
// The channel's own frequency, its frequency in FMOD now and its kind;
// false when the handle is not a tracked channel playing its sound.
bool NGP_SoundSpeedChannel(int nHandle, int *pOwn, int *pNow, int *pKind);

// The import slot of CrySoundSystem.dll's import of pReal from crysound.dll
// (NULL: none), and a slot written past its page protection. Shared with
// NGPSoundOcclusion.cpp (section 123).
void **NGP_SoundFindImport(HMODULE hMod, void *pReal);
bool NGP_SoundWriteSlot(void **pSlot, void *pValue);

#endif // NGP_SOUND_SPEED_H
