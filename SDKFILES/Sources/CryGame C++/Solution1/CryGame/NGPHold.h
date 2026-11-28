//////////////////////////////////////////////////////////////////////
// [NGP] A held AI: another character's bone holds it (a big mutant's hand
// holds a merc by the neck, Scripts/NGPlus/BigGrab.lua).
//
// cnt:NGPHold starts or renews a hold on an AI: CPlayer::m_bNGPHeld turns
// its gravity off (CPlayer::UpdatePhysics), its own movement, turning, fire
// and grenades off (CXPuppetProxy::Update, CPlayer::SetFiring), its head
// look-at off, puts its weapon away when asked, and takes the collision
// flags off its living cylinder (its hits are on the character's own
// articulated body, so bullets still find it; the holder is not shoved).
// NGP_HoldApplyAll places every held AI in CXClient::Update, after the
// entity system has animated every character this frame and before
// ClientStuff:OnUpdate and the render: the AI's bone sits on the holder's
// bone of this very frame, no frame behind. Dead or alive: a held body that
// died stays where the hand is until Lua lets it go; one whose physics is
// no longer living (a ragdoll) is let go here. A hold not renewed for
// NGP_HOLD_WATCHDOG seconds ends by itself.
// See Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 90 and
// specs/BIG_GRAB_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_HOLD_H
#define NGP_HOLD_H

class CXGame;
class CPlayer;

// At most this many AIs are held at once.
#define NGP_HOLD_MAX 8
// Seconds a hold lives without a new cnt:NGPHold.
#define NGP_HOLD_WATCHDOG 5.0f
// Bone names are kept up to this length, the end included.
#define NGP_HOLD_BONE_LEN 64

// Starts (or renews) the hold of pHeld: its bone szOwnBone goes to the
// holder's bone szHolderBone plus vOffset (metres, in the holder's entity
// frame), its yaw is the holder's plus fYaw (degrees). The first call moves
// it there over fBlend seconds from where it stands and, with bHolster,
// puts its weapon away. The player (BIG_GRAB_SPEC "The player") keeps his
// look and his weapon, walks not (CPlayer::ProcessMovements), and his
// camera moves with him. False for a non-living physics, an unknown holder
// or bone, and one another mover owns (a ladder, a vehicle, a mounted gun,
// a binding).
bool NGP_HoldStart(CXGame *pGame, CPlayer *pHeld, int nHolderId, const char *szHolderBone,
	const char *szOwnBone, const Vec3 &vOffset, float fYaw, float fBlend, bool bHolster);

// Locks the held player's view (BIG_GRAB_SPEC "The player"): his camera at
// the holder's bone of the hold plus vCam, looking at the holder's bone
// szLookBone plus vLook (metres, in the holder's entity frame), reached from
// his own view over fBlend seconds. His angles follow it, so the mouse does
// not turn him, and his shots start from it (CPlayer::GetFirePosAngles).
// Renewed with the hold, it ends with it. False when pHeld is not a held
// player, for an unknown bone and a bad value.
bool NGP_HoldView(CXGame *pGame, CPlayer *pHeld, const char *szLookBone, const Vec3 &vCam,
	const Vec3 &vLook, float fBlend);

// Places every held AI (CXClient::Update, before ClientStuff:OnUpdate).
void NGP_HoldApplyAll(CXGame *pGame);

// Lets every held AI go (level load, save load); one log line when any was held.
void NGP_HoldResetAll(CXGame *pGame, const char *szWhy);

#endif // NGP_HOLD_H
