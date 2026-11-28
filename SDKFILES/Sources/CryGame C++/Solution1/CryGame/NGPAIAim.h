//////////////////////////////////////////////////////////////////////
// [NGP] The AI aim model (CRYGAME_DLL_SPEC.md "The AI aim model",
// Mods/FarCryNGPlus/specs/AI_AIM_SPEC.md): an AI's shot at the visible
// player is aimed from his true position with the offset NGPAIAimRules.h
// builds (the first burst's walk-in, the lag on a moving target, the
// shooter's own movement, suppression, foliage, a still target), and the
// weapon cone of every AI shot at the player takes the movement and
// suppression multipliers. Lua sends the numbers of the difficulty
// (Game:NGPSetAIAim, NGP_AIAim); until then the model is off.
//////////////////////////////////////////////////////////////////////
#ifndef NGP_AI_AIM_H
#define NGP_AI_AIM_H

#include "NGPAIAimRules.h"

class CXGame;
class CPlayer;
struct IEntity;
struct IScriptObject;
struct SOBJECTSTATE;

//! The numbers in force (NGP_AimDefaults until Lua sends its own).
const NGPAimParams &NGP_AIAimParams();

//! Game:NGPSetAIAim's table: every key it has replaces that number
//! (on, base, walk_dist, walk_time, walk_down, gap, react, lead_max,
//! lead_time, move_mul, run_mul, supp_near, supp_hit, supp_decay, supp_mul,
//! still_gain, still_time, still_speed, foliage_mul, foliage_every,
//! memory_radius).
void NGP_AIAimParamsFromTable(IScriptObject *pTable);

//! CXPuppetProxy::Update, every frame of an AI on foot that may fire, before
//! its fire direction becomes angles: the clocks, and vFireDir (the
//! direction CryAISystem chose) replaced for a shot at the visible local
//! player or, with memory_radius, at his memory. A mounted gun or a vehicle
//! seat keeps vanilla (they shoot along the entity's angles).
void NGP_AIAimFire(CXGame *pGame, CPlayer *pShooter, IEntity *pEntity, SOBJECTSTATE *state, Vec3 &vFireDir);

//! CXPuppetProxy::Update's signal loop: OnBulletRain sent by the local
//! player (a bullet of his landed within the material's impact radius of
//! this AI, BasicWeapon.Server:OnHit) suppresses it.
void NGP_AIAimSignal(CXGame *pGame, CPlayer *pShooter, const char *szText, IEntity *pSender);

#endif
