// [NGP] Disarmed mercs' clips (CRYGAME_DLL_SPEC.md section 117,
// WEAPON_KNOCKOUT_SPEC.md "Clips"): the rules of the per-AI switch that
// cnt:NGPUnarmed sets, apart from CPlayer for the desktop test
// (Mods/FarCryNGPlus/tools/tests/ngp_unarmed_rules_test.cpp).
//
// Every vanilla merc locomotion clip holds a rifle, and an AI without a
// weapon gets the machete's aim and shoot clips (_umaim / _umshoot) on
// layer 1. A merc whose gun was shot out of his hands plays the model's
// <clip>_ngpun on layer 0 instead -- arms free of a gun, made by
// Mods/FarCryNGPlus/tools/make_rearm_anims.py -- where the model has one,
// the vanilla clip where it has not (prone, limping, swimming), and no aim
// or shoot clip on layer 1. His grenade throw keeps its clip.

#ifndef NGP_UNARMED_RULES_H
#define NGP_UNARMED_RULES_H

#include <string.h>

#define NGP_UNARMED_SUFFIX "_ngpun"

// The layer-0 clip to ask for: aniName itself, or aniName with
// NGP_UNARMED_SUFFIX written into buf (nBuf bytes) when bUnarmed; aniName
// when it is empty or the name would not fit.
inline const char *NGPUnarmedClip(char *buf, int nBuf, const char *aniName, bool bUnarmed)
{
	if (!bUnarmed || !aniName || !aniName[0] || !buf)
		return aniName;
	int n = (int)strlen(aniName);
	int k = (int)strlen(NGP_UNARMED_SUFFIX);
	if (n + k + 1 > nBuf)
		return aniName;
	memcpy(buf, aniName, n);
	memcpy(buf + n, NGP_UNARMED_SUFFIX, k + 1);
	return buf;
}

// Layer 1 plays the aim and shoot clips: aiming, able to fire, not unarmed.
inline bool NGPAimLayer(bool bAimLook, bool bCanFire, bool bUnarmed)
{
	return bAimLook && bCanFire && !bUnarmed;
}

#endif
