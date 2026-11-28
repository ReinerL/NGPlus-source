//////////////////////////////////////////////////////////////////////
// [NGP] Body shadows (Mods/FarCryNGPlus/specs/BODY_SHADOWS_SPEC.md,
// CRYGAME_DLL_SPEC.md section 122): the engine's stencil shadows of the
// rigid bodies and pickups near the player, indoors, and of the local
// player's flashlight. NGPBodyShadows.cpp holds the Lua bindings; these are
// what the rest of CryGame asks of it.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_BODY_SHADOWS_H
#define NGP_BODY_SHADOWS_H

struct IEntity;
class CDLight;

// The render flags a save writes for an entity (GameLoading.cpp): the flags
// less the shadow flags NGPlus set (ERF_CASTSHADOWVOLUME, ERF_SELFSHADOW), so
// a load never brings back a shadow the budget no longer gives
// (BodyShadows.lua starts clean).
unsigned int NGP_BodyShadowSavedFlags(IEntity *pEnt, unsigned int nFlags);

// True while BodyShadows.lua asks the flashlight to cast stencil shadows
// (Game:NGPFlashlightShadow; CPlayer::ProceedFLight reads it).
bool NGP_BodyShadowFlashlight();

// While the flashlight casts stencil shadows: the light's origin in Jack's
// chest pocket from the eye vEye and the view's direction vDir, and its cone
// (degrees); false otherwise (the vanilla light: 1 m behind the eye).
bool NGP_BodyShadowFlashlightPlace(const Vec3 &vEye, const Vec3 &vDir, Vec3 &vOrigin, float &fAngle);

// True when pLight is pEnt's own flashlight casting stencil shadows: the
// player's body casts no shadow from the light in his own pocket (CPlayer::OnDraw).
bool NGP_BodyShadowOwnFlashlight(const CDLight *pLight, IEntity *pEnt);

#endif // NGP_BODY_SHADOWS_H
