//////////////////////////////////////////////////////////////////////
// [NGP] Kill camera: the view camera placed by Lua (Scripts/NGPlus/
// KillCam.lua), the local player's body drawn in third person outside
// devmode, and the player's input held while the camera is away.
//
// CXClient::Update builds the view camera every client update from the
// player's IEntityCamera (or a TrackView camera entity) and hands it to
// ISystem::SetViewCamera, which the renderer, the culling and the sound
// listener use. NGP_ViewCamApply puts the position, angles and FOV Lua set
// into that camera right before it goes out. Lua sets them again every
// client update (ClientStuff:OnUpdate runs after the camera in the same
// update, so the view lags the Lua camera by one update); an override not
// set again for NGP_VIEWCAM_STALE_UPDATES updates ends by itself, so a Lua
// error never leaves the view stuck. A TrackView camera wins over it.
// See Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 76 and
// specs/KILL_CAM_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_KILL_CAM_H
#define NGP_KILL_CAM_H

class CXGame;
class CCamera;

// Client updates an override lives without a new NGP_ViewCamSet.
#define NGP_VIEWCAM_STALE_UPDATES 30

// From Game:NGPSetViewCamera: the view from the next client update on is
// at vPos looking along game angles vAngles (degrees, as CCamera::SetAngle:
// x pitch, z yaw; the camera cannot roll), with the player camera's FOV
// times fFovMul (clamped to 0.05..2). bFreeze holds the player's input
// (the action maps are not updated) while the override is on.
void NGP_ViewCamSet(const Vec3 &vPos, const Vec3 &vAngles, float fFovMul, bool bFreeze);

// From Game:NGPClearViewCamera: the player's own view again, input back.
void NGP_ViewCamClear();

// The override Lua set; false when there is none.
bool NGP_ViewCamGet(Vec3 &vPos, Vec3 &vAngles, float &fFovMul, bool &bFreeze);

// True while an override holds the player's input (CXClient::Update skips
// the action map update).
bool NGP_ViewCamInputFrozen();

// True when the last client update found a TrackView camera holding the
// view while the override was on (a cutscene began): Game:NGPSetViewCamera
// answers 2 and Lua ends its shot.
bool NGP_ViewCamCutscene();

// From CXClient::Update, after it built the view camera and before
// SetViewCamera. bCutscene: a TrackView camera holds the view, which the
// override leaves alone. Ages the override and ends it when Lua stopped
// setting it. Returns true when cam was changed.
bool NGP_ViewCamApply(CXGame *pGame, CCamera &cam, bool bCutscene);

// From Game:NGPSetPlayerThirdPerson: draws the local player's body in
// third person (bThird) or back in first person. Does what
// CXGame::SetViewMode does without its devmode / vehicle / aiming gates;
// only a switch made here is undone (a player already in third person, in
// a vehicle or in devmode, is left alone). Returns 1, or 0 without a
// local player.
int NGP_SetPlayerThirdPerson(CXGame *pGame, bool bThird);

// Where the local player's eye is and looks (CPlayer::m_vEyePos /
// m_vEyeAngles: on a dead player CPlayer::UpdateDead keeps them on the
// head bone, the vanilla death view). False without a local player.
bool NGP_KillCamPlayerEye(CXGame *pGame, Vec3 &vPos, Vec3 &vAngles);

// Level load, save load and a stale override: the override off, the input
// back, and the local player back in first person when this module put it
// in third (only the same entity). Logs one line when there was anything
// to undo.
void NGP_ViewCamReset(CXGame *pGame, const char *szWhy);

#endif // NGP_KILL_CAM_H
