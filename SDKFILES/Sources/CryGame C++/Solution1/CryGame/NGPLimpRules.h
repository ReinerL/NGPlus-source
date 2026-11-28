// [NGP] Wounded mercs limp (CRYGAME_DLL_SPEC.md section 108,
// AI_BEHAVIOUR_SPEC.md "Wounded mercs"): the rules of the per-AI limp that
// cnt:NGPLimp switches, apart from CPlayer for the desktop test
// (Mods/FarCryNGPlus/tools/tests/ngp_limp_rules_test.cpp).
//
// Vanilla limps every player and AI by the global CVar p_limp (0 none, 1
// below 50 health, 2 always): the clip prefix "l" in every stance, 0.73 of
// the forward speed in every body position. The merc .cal files have only
// standing limp clips (lidle, lwalkfwd / back, lrotateleft / right, their
// upper-body _utaim / _utshoot / _upaim / _upshoot): no limping run, sprint,
// crouch or prone. So the NGP limp limps only standing (stand, stealth,
// relaxed), keeps the crouch and prone clips and speeds, and walks where a
// limping run or sprint would ask for a clip that does not exist. The
// vanilla p_limp is left as it was.

#ifndef NGP_LIMP_RULES_H
#define NGP_LIMP_RULES_H

// m_stats.bIsLimping after vanilla's p_limp: the NGP limp limps whatever
// p_limp says (p_limp 0 clears the flag every update).
inline bool NGPLimping(bool bLimping, bool bNGPLimp)
{
	return bLimping || bNGPLimp;
}

// The "l" clips. nStanding (CPlayer::m_nStanding): 0 standing combat,
// 1 crouching, 2 prone, 3 stealth, 4 standing relaxed.
inline bool NGPLimpAnim(bool bLimping, bool bNGPLimp, int nStanding)
{
	if (!bLimping)
		return false;
	if (!bNGPLimp)
		return true;
	return nStanding != 1 && nStanding != 2;
}

// The clip's movement mode. nMode (CPlayer::m_nMode): 0 idle, 1 walk,
// 2 run, 6 turning, 7 sprint. A run or a sprint of the NGP limp walks.
inline int NGPLimpMode(bool bLimpAnim, bool bNGPLimp, int nMode)
{
	if (bLimpAnim && bNGPLimp && (nMode == 2 || nMode == 7))
		return 1;
	return nMode;
}

// The puppet moves at the limp's 0.73 of its forward speed. nBodyState
// (SOBJECTSTATE::bodystate): BODYPOS_STAND 0, BODYPOS_CROUCH 1,
// BODYPOS_PRONE 2, BODYPOS_RELAX 3, BODYPOS_STEALTH 5.
inline bool NGPLimpSpeed(bool bLimping, bool bNGPLimp, int nBodyState)
{
	if (!bLimping)
		return false;
	if (!bNGPLimp)
		return true;
	return nBodyState != 1 && nBodyState != 2;
}

#endif
