//////////////////////////////////////////////////////////////////////
// [NGP] Cover (stage 1): in third person on foot the cover key (default
// Caps Lock) puts Jack at the wall the camera looks at, GTA V style: his
// shoulder and back to it, facing along it toward the edge he goes to. He
// moves only along the wall and stops at its ends; behind low cover he
// crouches. The gun does not fire in cover yet (stage 2 peek, stage 3
// blind fire). The key again, the wall lost, first person, a vehicle, a
// ladder, water or death end it.
// See Mods/FarCryNGPlus/specs/COVER_SPEC.md and CRYGAME_DLL_SPEC.md
// section 127.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_COVER_H
#define NGP_COVER_H

class CXGame;
class CPlayer;
class CXEntityProcessingCmd;

struct SNGPCoverParams
{
	float fRange;		// m from the body's edge the key looks for a wall
	float fDist;		// m from the wall to the player's centre in cover
	float fApproach;	// m/s the body walks to the wall
	float fProbeLow;	// m above the feet the wall ray goes (low cover too)
	float fProbeHigh;	// m above the feet: a wall there is high cover
	float fEdge;		// m ahead along the wall the edge ray tests
	float fSpeed;		// m/s along the wall standing
	float fSpeedLow;	// m/s along the wall crouched
	float fAnimSpeed;	// m/s the standing move clips are made for
	float fAnimSpeedLow;// m/s the crouched move clips are made for
	float fGiveUp;		// s walking to the wall without getting there: out
};

// From Game:NGPCover: on or off and the numbers.
void NGP_CoverSet(bool bOn, const SNGPCoverParams &p);

// From the cover key (CXClient::TriggerCover): in or out of cover.
void NGP_CoverToggle(CXGame *pGame, CPlayer *pPlayer);

// True while pPlayer is the local player in cover.
bool NGP_CoverActive(const CPlayer *pPlayer);

// From the start of CPlayer::Update: out of cover where it cannot go on.
void NGP_CoverGuard(CXGame *pGame, CPlayer *pPlayer);

// From CPlayer::ProcessMovements before the stance: jump, prone, sprint,
// fire and zoom keys taken away in cover.
void NGP_CoverProcessCmd(CPlayer *pPlayer, CXEntityProcessingCmd &cmd);

// True when the cover is low: the stance code crouches.
bool NGP_CoverCrouch(const CPlayer *pPlayer);

// From CPlayer::ProcessMovements before pe_action_move: the wanted move
// kept along the wall, to the wall while getting there, none past an end.
void NGP_CoverFilterMove(CXGame *pGame, CPlayer *pPlayer, Vec3 &vSpeed);

// The body's yaw in cover (CPlayer::UpdateDrawAngles). False outside it.
bool NGP_CoverBodyYaw(const CPlayer *pPlayer, float &fYaw);

// The layer-0 clip in cover and its speed (CPlayer::StartAnimation).
// NULL outside it.
const char *NGP_CoverClip(const CPlayer *pPlayer, float fSpeed2d, float &fAnimSpeed);

// The camera's side in cover: +1 to the right of vRight, -1 left, 0 outside.
float NGP_CoverCameraSide(const CPlayer *pPlayer, const Vec3 &vRight);

// For Game:NGPCoverInfo (autotests).
struct SNGPCoverInfo
{
	bool bOn;
	bool bActive;
	bool bLow;
	bool bReached;		// at the wall
	bool bAtEdge;		// the last move stopped at an end
	int nFacing;		// +1 / -1 along the wall's tangent
	Vec3 vNormal;		// the wall's normal (toward the player)
	float fWallDist;	// m from the player's centre to the wall
	float fAlong;		// m/s along the wall the last filtered move asked
	const char *szClip;
	const char *szLastOut;	// why the cover ended last
};
void NGP_CoverGetInfo(const CPlayer *pPlayer, SNGPCoverInfo &info);

// A new level or a load: out of cover.
void NGP_CoverReset();

#endif
