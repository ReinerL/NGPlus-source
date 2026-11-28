//////////////////////////////////////////////////////////////////////
// [NGP] Tree budget: the factor's step a frame (NGPTreeBudget.h, CRYGAME_DLL_SPEC.md
// section 130). Plain C++ with no engine headers: the desktop driver
// (tools/tests/ngp_tree_budget_rules_test.cpp) builds it as the DLL does.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_TREE_BUDGET_RULES_H
#define NGP_TREE_BUDGET_RULES_H

#define NGP_TB_FULL			4095	// the pool's last object under the sky guard: the count stops there
#define NGP_TB_DROP_FULL		0.6f	// the factor x this a frame with the pool full
#define NGP_TB_DROP_HIGH		0.85f	// ... a frame at or over the high mark
#define NGP_TB_RISE			0.4f	// the factor grows by this share of itself a second below the low mark
#define NGP_TB_CALM			0.5f	// seconds below the low mark before the factor grows
#define NGP_TB_MIN_FACTOR		0.02f	// the engine floor: the sprite switch clamps at e_vegetation_sprites_min_distance anyway

// The factor after a frame of nObj render objects (fDt seconds); *pfCalm
// counts the seconds below the low mark. Down at once at the high mark and
// faster with the pool full, up slowly after NGP_TB_CALM below the low mark,
// held between the marks. Stays in fMin..1: fMin is the player's floor (the
// Environment preset's own sprite ratio over the base: the budget takes back
// only what the NGPlus vegetation multiple added), never under
// NGP_TB_MIN_FACTOR nor over 1.
inline float NGP_TreeBudgetStep(float fFactor, int nObj, int nHigh, int nLow, float fDt, float *pfCalm, float fMin)
{
	if (!(fMin >= NGP_TB_MIN_FACTOR))
		fMin = NGP_TB_MIN_FACTOR;
	if (fMin > 1.0f)
		fMin = 1.0f;
	if (!(fFactor > 0.0f) || fFactor > 1.0f)
		fFactor = 1.0f;
	if (!(fDt >= 0.0f) || fDt > 0.25f)
		fDt = 0.25f;
	if (nObj >= NGP_TB_FULL)
	{
		fFactor *= NGP_TB_DROP_FULL;
		*pfCalm = 0.0f;
	}
	else if (nObj >= nHigh)
	{
		fFactor *= NGP_TB_DROP_HIGH;
		*pfCalm = 0.0f;
	}
	else if (nObj < nLow)
	{
		*pfCalm += fDt;
		if (*pfCalm >= NGP_TB_CALM && fFactor < 1.0f)
			fFactor *= 1.0f + NGP_TB_RISE * fDt;
	}
	else
		*pfCalm = 0.0f;
	if (fFactor < fMin)
		fFactor = fMin;
	if (fFactor > 1.0f)
		fFactor = 1.0f;
	return fFactor;
}

#endif // NGP_TREE_BUDGET_RULES_H
