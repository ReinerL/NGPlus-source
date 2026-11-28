//////////////////////////////////////////////////////////////////////
// [NGP] First-person body: the local player's hips and legs drawn in first
// person (Scripts/NGPlus/FpBody.lua), and the player's whole shadow.
//
// Vanilla animates the player's character every frame in first person but
// never draws it (CPlayer::SetViewMode clears its draw flag, CPlayer::OnDraw
// draws only the first-person weapon at recursion level 0) and turns its
// shadow off (CPlayer::UpdateFirstPersonView). This module gives the
// character a submesh made by tools/make_fp_body.py (the hips and legs of
// the model, cut at the waist) and draws the character in the main pass
// with that submesh alone, its whole model hidden and its bound objects (the
// third-person weapon) left out, sheared back along the view as the player
// looks down (every point moved back by its height above the feet), so the
// eye stays in front of the waist while the feet stay where the shadow's are. Every other pass (the
// shadow maps, the water reflections, third person) draws the whole model
// as before. The shadow is the vanilla shadow-map flag left on in first
// person: the shadow maps draw the whole body (recursion level > 0).
// See Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md section 84 and
// specs/FIRST_PERSON_BODY_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_FP_BODY_H
#define NGP_FP_BODY_H

class CXGame;
class CPlayer;
struct SRendParams;

// Player models a part can be given for, and the length of their names.
#define NGP_FPBODY_MAX_PARTS 8
#define NGP_FPBODY_NAME 128

// From Game:NGPFpBody: the legs on / off, the shadow on / off, the shear
// (metres back per metre of height above the feet): standing fShear at full
// pitch (on a ladder fLadderShear), from fPitchStart to fPitchFull degrees
// down; crouched fCrouchShear at every pitch; it changes at fShearRate a
// second.
void NGP_FpBodySet(bool bOn, bool bShadow, float fShear, float fCrouchShear, float fLadderShear,
	float fPitchStart, float fPitchFull, float fShearRate);

// From Game:NGPFpBodyPart: the part file for player model pszModel (a path
// as the model's file name, any case and slashes); replaces the model's
// earlier entry. false when the table is full or a name is too long.
bool NGP_FpBodyPart(const char *pszModel, const char *pszPart);

// CPlayer::Update, the local player in first person, after
// UpdateFirstPersonView: the shadow flag, and the part added to the
// character when it has none (a new level, a loaded game).
void NGP_FpBodyUpdate(CXGame *pGame, CPlayer *pPlayer);

// CPlayer::OnDraw at recursion level 0, before the first-person weapon:
// draws the legs; false when it drew nothing.
bool NGP_FpBodyDraw(CXGame *pGame, CPlayer *pPlayer, const SRendParams &rp);

// A level or a saved game loads: the character is looked up again at the
// next update (a new character may sit at the old one's address, which
// alone would keep an earlier "no part" for it).
void NGP_FpBodyReset();

// Game:NGPFpBodyInfo: the state for Lua and the autotests.
struct SNGPFpBodyInfo
{
	bool bOn;
	bool bShadow;
	int nSlot;			// the part's submesh slot on the character, -1 none
	int nDraws;			// main-pass draws of the legs since the start
	int nVolumes;		// lamps' stencil shadow volumes of the body drawn in first person since the start
	float fShear;		// the last draw's shear (metres back per metre of height)
	const char *szModel;	// the character's model file ("" none)
	const char *szPart;	// its part ("" none)
	const char *szWhy;	// why the last update or draw drew nothing ("" it drew)
};
void NGP_FpBodyGetInfo(SNGPFpBodyInfo &info);

// CPlayer::OnDraw drew the body's stencil shadow volume of a lamp in first
// person (counted for Game:NGPFpBodyInfo).
void NGP_FpBodyVolumeDrawn();

#endif // NGP_FP_BODY_H
