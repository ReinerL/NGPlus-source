//////////////////////////////////////////////////////////////////////
// [NGP] Third person: the whole game played in third person on foot,
// the camera over Jack's shoulder, the shots converging on the crosshair.
//
// Vanilla has a third-person view (CPlayer::m_bFirstPerson false, a chase
// camera 7 m straight behind, CEntityCamera::SetThirdPersonMode), but
// CXGame::SetViewMode refuses it on foot outside -DEVMODE, and the shot
// leaves the eye along the eye angles, parallel to the camera's axis, so
// nothing lands on the screen's centre. This module:
// - lifts that gate while the mode is on (Lua: Game:NGPThirdPerson);
// - places the camera over the shoulder after CPlayer::UpdateCamera, with
//   rays against the world so it never goes into a wall;
// - turns the local player's on-foot shot (CPlayer::GetFirePosAngles) from
//   the eye at the point the camera's centre ray hits.
// See Mods/FarCryNGPlus/specs/THIRD_PERSON_SPEC.md and
// CRYGAME_DLL_SPEC.md section 124.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_THIRD_PERSON_H
#define NGP_THIRD_PERSON_H

class CXGame;
class CPlayer;

struct SNGPThirdPersonParams
{
	float fSide;	// m to the right of the eye (the shoulder)
	float fUp;		// m above the eye
	float fBack;	// m behind the shoulder point along the view
	float fMargin;	// m kept from a wall the rays hit
	float fEase;	// m a second the camera goes back out after a wall
	float fProbe;	// m half size of the camera the side rays test
	float fAimRange;// m of the crosshair ray
	float fCloseIn;	// m from the eye: closer, the view goes to the eyes
	float fCloseOut;// m from the eye: farther, back over the shoulder
	float fSideEase;// m/s the camera crosses to the other shoulder (fSide's sign)
};

// From Game:NGPThirdPerson: the mode on (the on-foot gate lifted, the
// shoulder camera, the converging shot) or off, and its numbers.
void NGP_ThirdPersonSet(bool bOn, const SNGPThirdPersonParams &p);

// True while the mode is on.
bool NGP_ThirdPersonOn();

// True when the mode is on and pPlayer is the local player on foot in
// third person, alive: the camera and the shot are this module's.
bool NGP_ThirdPersonActive(CXGame *pGame, CPlayer *pPlayer);

// From CPlayer::Update right after UpdateCamera: the shoulder camera.
void NGP_ThirdPersonCamera(CXGame *pGame, CPlayer *pPlayer);

// From the start of CPlayer::Update, before its early returns (a dead
// player, a cutscene's hidden player): ends the close view whenever the
// camera is not this module's, so a body the close view hid is drawn again
// (the death camera must see it).
void NGP_ThirdPersonGuard(CXGame *pGame, CPlayer *pPlayer);

// From CPlayer::GetFirePosAngles: the angles from vFrom (the eye) at the
// point the camera's centre ray hits. False when not active (the vanilla
// eye angles stay).
bool NGP_ThirdPersonAimAngles(CXGame *pGame, CPlayer *pPlayer, const Vec3 &vFrom, Vec3 &vAngles);

// From Game:NGPThirdPersonView: the local player in third (true) or first
// person without CXGame::SetViewMode's gates (aiming, devmode), on foot
// only. Does not touch the kill camera's own switch. Returns 1, 0 in a
// vehicle or dead, -1 without a local player.
int NGP_ThirdPersonView(CXGame *pGame, bool bThird);

// For Game:NGPThirdPersonInfo: the last camera placed.
struct SNGPThirdPersonInfo
{
	bool bOn;
	bool bActive;
	float fBack;		// m behind the shoulder now (eased)
	float fWantBack;	// m the rays allowed this frame
	float fSide;		// m to the right the side ray allowed
	Vec3 vCam;
	int nFrames;		// cameras placed since the mode went on
	bool bClose;		// the close view: the camera at the eyes, the body hidden
};
void NGP_ThirdPersonGetInfo(CXGame *pGame, SNGPThirdPersonInfo &info);

// A new level or a load: the eased distance starts anew.
void NGP_ThirdPersonReset();

#endif
