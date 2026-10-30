//////////////////////////////////////////////////////////////////////
// [NGP] Photo mode: the world stopped, a free camera Lua flies, shots of
// the frame (Scripts/NGPlus/PhotoMode.lua).
//
// The freeze is three engine mechanisms at once:
// - the engine's pause (CXGame::IsInPause answers true): CSystem::Update
//   skips physics, AI, entities, the movie system and the sound system's
//   update; CXGame::Update skips the client update and the HUD;
// - the game clock held: fixed_time_step NGP_PHOTO_FREEZE_STEP, so
//   ITimer::GetCurrTime stands still (the renderer's shader clock, every
//   _time reader) while the frame time is a tiny non-zero step
//   (CXGame::NGP_TimeScaleTick);
// - e_particles_debug 2: the retail Cry3DEngine zeroes the particles' step
//   (CPartManager::Render) and spawns none.
// The sounds and the script timers are paused as CXGame::MenuOn pauses
// them; the music is not paused here. r_MotionBlur is off while photo mode
// is on: the renderer's motion blur blends by the frame time, which the
// held clock makes ~0, and the screen kept the old frame.
//
// Phases: 1 warm-up (the clock and the particles held, no pause yet), 2 frozen (the
// pause; Lua's tick before the render and its draw after it every frame,
// the view camera set from the photo camera), 3 settle (still paused, the
// clock given back in its first frame so the time held back is paid where
// nothing simulates, the particles held until their 20-frame step average
// is clean, the view the one photo mode started from), 0 off.
//
// The run: in phase 2 Lua may let time go on slowly (Game:NGPPhotoRun,
// the run key held): no pause, the game clock at that share of real speed
// (NGP_TimeScaleTick, as slow motion), particles and script timers going;
// the player's input stays held (CXClient::Update), the HUD skipped (build
// PATCH 57a), the sounds paused.
//
// See Mods/FarCryNGPlus/specs/PHOTO_MODE_SPEC.md and
// specs/CRYGAME_DLL_SPEC.md section 83.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_PHOTO_MODE_H
#define NGP_PHOTO_MODE_H

class CXGame;

enum
{
	NGP_PHOTO_OFF = 0,
	NGP_PHOTO_WARMUP = 1,
	NGP_PHOTO_FROZEN = 2,
	NGP_PHOTO_SETTLE = 3
};

// fixed_time_step while the clock is held: CTimer::Update adds
// (int64)(step * ticks per second) ticks, 0 at the 10 MHz performance
// counter of Windows 10 and later.
#define NGP_PHOTO_FREEZE_STEP 1e-8f

int  NGP_PhotoPhase();
// The engine's pause (phase 2 unless time runs, phase 3).
bool NGP_PhotoPauses();
// The game clock held (phase 1, phase 2 unless time runs).
bool NGP_PhotoHoldsClock();
// The share of real speed time runs at in phase 2, else 0.
float NGP_PhotoRunScale();
// Game:NGPPhotoRun: 0 stops time again, else lets it run at that share of
// real speed (0.01..1); bPlay: the player plays meanwhile (slow play from
// the eyes: the action maps run, CXClient::Update). Returns 1, 0 outside
// phase 2.
int  NGP_PhotoSetRun(CXGame *pGame, float fScale, bool bPlay);
// Slow play: time runs in phase 2 and the player has his controls.
bool NGP_PhotoPlaying();

// Game:NGPPhotoMode(1): NULL when phase 1 began, else why not.
const char *NGP_PhotoStart(CXGame *pGame);
// Game:NGPPhotoMode(0), Esc and the photo key in phase 2: phase 3.
void NGP_PhotoStop(CXGame *pGame, const char *szWhy);

// CXGame::Update, before the pause is decided: the phases' frame counts.
void NGP_PhotoFrame(CXGame *pGame);
// CXGame::Update, after the client update, before the render: the photo
// key in phase 0 (NGP_PhotoMode_OnKey); in phase 2 the exit keys and Lua's
// NGP_PhotoMode_Tick; the view camera in phases 1..3.
void NGP_PhotoBeforeRender(CXGame *pGame);
// CXGame::Update, after the 3D render: Lua's NGP_PhotoMode_Draw in phase 2.
void NGP_PhotoAfterRender(CXGame *pGame);

// Game:NGPPhotoCamera: the camera of the next frames of phase 2: game
// angles in degrees (x pitch, z yaw), the start view's FOV times fFovMul.
// Until Lua sets one the view stays the player's own: a first-person start
// is a shot from the eyes, its weapon in hand.
void NGP_PhotoSetCamera(const Vec3 &vPos, const Vec3 &vAngles, float fFovMul);
// Game:NGPPhotoCamera() without arguments: the player's own view again.
void NGP_PhotoClearCamera();
// The view photo mode started from; false in phase 0.
bool NGP_PhotoStartView(Vec3 &vPos, Vec3 &vAngles, float &fFov);
// Game:NGPPhotoView: the body in third person (the camera left the eyes)
// or back in first. Only a body in first person at the start is switched;
// each switch runs the player once in its new mode (refresh frames).
// Returns 1, 0 outside phases 1..2 or without the player.
int  NGP_PhotoSetThird(CXGame *pGame, bool bThird);
// Whether the body is in third person (switched here or so at the start).
bool NGP_PhotoThird();
// Game:NGPPhotoBody: the body in third person shown or hidden. Returns 1,
// 0 outside photo mode, in first person or without the player.
int  NGP_PhotoSetBody(CXGame *pGame, bool bShow);
// Whether the body is hidden. CPlayer::OnDraw then draws the local
// player in no pass: its own CS_FLAG_DRAW_MODEL test skips the recursive
// ones (shadow maps, water reflections), which kept the hidden body's
// shadow.
bool NGP_PhotoBodyHidden();

// Level and save loads: off at once, everything given back.
void NGP_PhotoReset(CXGame *pGame, const char *szWhy);
// ~CXGame: only e_particles_debug and r_MotionBlur back (the players,
// sounds and timers may be gone already).
void NGP_PhotoShutdown(CXGame *pGame);

#endif // NGP_PHOTO_MODE_H
