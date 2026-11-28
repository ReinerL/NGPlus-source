//////////////////////////////////////////////////////////////////////
// [NGP] The rules of the character view distance: the ratio byte an AI
// character gets for the distance the player chose. No engine includes, so
// tests/ngp_char_view_dist_rules_test.cpp builds this header alone.
// See Mods/FarCryNGPlus/specs/CHAR_VIEW_DIST_SPEC.md and
// CRYGAME_DLL_SPEC.md section 102.
//
// The engine draws an entity up to
//     GetRenderRadius() x e_obj_view_dist_ratio x ratio / 100   metres
// (CEntity::GetMaxViewDist, CryEntitySystem; e_obj_view_dist_ratio is 55 in
// the retail Cry3DEngine.dll). The entity's ratio is one byte,
// IEntityRender::ucViewDistRatio: 0..254 is that many percent, 255 is
// "unlimited" (GetViewDistRatio() answers 1000).
//////////////////////////////////////////////////////////////////////
#ifndef NGP_CHAR_VIEW_DIST_RULES_H
#define NGP_CHAR_VIEW_DIST_RULES_H

#include <math.h>

#define NGP_CVD_RATIO_MAX        254	// what IEntityRender::SetViewDistRatio keeps
#define NGP_CVD_RATIO_UNLIMITED  255	// IEntityRender::SetViewDistUnlimited
#define NGP_CVD_UNLIMITED_PERCENT 1000	// what GetViewDistRatio() answers for it
#define NGP_CVD_MIN_RADIUS       0.01f	// a smaller render radius is not a character's
#define NGP_CVD_FADE             1.2f	// the engine fades the last sixth of the distance (alpha = (1 - d / max) x 6)

// The 3D engine culls an entity when its distance times the zoom factor is past
// its maximum (CObjManager::RenderObject); the factor is
// 0.05 + 0.95 x fov / 90 degrees (C3DEngine::Render), so a wide view (a wide
// screen's horizontal-plus field of view, about 1.17 at 16:9) draws less far than
// the maximum says and a zoomed one (binoculars, a scope) farther. The factor a
// distance is asked for: never under 1, so a zoomed view keeps its longer range.
inline float NGP_CVDZoom(float fFovDegrees)
{
	float fZoom = 0.05f + 0.95f * (fFovDegrees / 90.0f);
	return fZoom > 1.0f ? fZoom : 1.0f;	// NaN is 1 too
}

// The percent a ratio byte stands for (IEntityRender::GetViewDistRatio).
inline int NGP_CVDPercent(int nByte)
{
	return nByte == NGP_CVD_RATIO_UNLIMITED ? NGP_CVD_UNLIMITED_PERCENT : nByte;
}

// The metres an entity with ratio byte nByte is drawn to, render radius
// fRadius, e_obj_view_dist_ratio fK.
inline float NGP_CVDDistance(int nByte, float fRadius, float fK)
{
	return fRadius * fK * (float)NGP_CVDPercent(nByte) * 0.01f;
}

// The ratio byte a character gets whose own (level) ratio is nOrig.
//   fMetres == 0: nOrig, the level's own value (the shipped setting);
//   fMetres < 0: unlimited, to the level's fog and far clip;
//   fMetres > 0: the smallest ratio that draws a character fully opaque out to
//     fMetres (the engine fades the last sixth of an entity's distance, so
//     the distance is 1.2 times fMetres), never less than nOrig (a level that
//     gives more keeps it). The byte stops at 254 %: where that still reaches
//     fMetres (faded at the end) it is 254, where it does not the character
//     gets unlimited.
// fZoom is NGP_CVDZoom of the view's field of view: the metres are walked on the
// ground, the engine's test is distance x zoom. Bad input (no radius or K, NaN)
// leaves nOrig.
inline int NGP_CVDWanted(int nOrig, float fMetres, float fRadius, float fK, float fZoom = 1.0f)
{
	if (nOrig == NGP_CVD_RATIO_UNLIMITED)
		return NGP_CVD_RATIO_UNLIMITED;
	if (!(fMetres > 0.0f))
		return fMetres < 0.0f ? NGP_CVD_RATIO_UNLIMITED : nOrig;
	if (!(fRadius > NGP_CVD_MIN_RADIUS) || !(fK > 0.0f))
		return nOrig;
	if (!(fZoom >= 1.0f))
		fZoom = 1.0f;
	float fNeed = fMetres * 100.0f * fZoom / (fRadius * fK);
	if (!(fNeed <= (float)NGP_CVD_RATIO_MAX))
		return NGP_CVD_RATIO_UNLIMITED;
	float fFaded = fNeed * NGP_CVD_FADE;
	if (fFaded > (float)NGP_CVD_RATIO_MAX)
		fFaded = (float)NGP_CVD_RATIO_MAX;
	int nWant = (int)ceilf(fFaded);
	return nWant > nOrig ? nWant : nOrig;
}

// The byte the vanilla save writes for an entity whose ratio byte is nByte
// (GameLoading.cpp: (int)(GetViewDistRatioNormilized() * 100) into a byte,
// which turns the 255 of "unlimited" into 232). A save writes the
// character's level ratio this way, not the one the option set.
inline unsigned char NGP_CVDSaved(int nByte)
{
	return (unsigned char)(int)(0.01f * (float)NGP_CVDPercent(nByte) * 100.0f);
}

#endif // NGP_CHAR_VIEW_DIST_RULES_H
