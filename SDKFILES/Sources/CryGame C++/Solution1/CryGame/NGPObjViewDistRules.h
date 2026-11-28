//////////////////////////////////////////////////////////////////////
// [NGP] The rules of the object draw distance and the character detail
// (NGPObjViewDist.cpp, CRYGAME_DLL_SPEC.md section 120,
// VIEW_DISTANCE_SPEC.md): the value each cheat cvar gets for a choice. No
// engine headers: tools/tests/ngp_obj_view_dist_rules_test.cpp builds them
// alone.
//////////////////////////////////////////////////////////////////////
#ifndef NGP_OBJ_VIEW_DIST_RULES_H
#define NGP_OBJ_VIEW_DIST_RULES_H

#include <float.h>

#define NGP_OVD_RETAIL_K     55.0f		// e_obj_view_dist_ratio of the retail Cry3DEngine
#define NGP_OVD_RETAIL_LOD   0.125f		// ca_LodBias of the retail CryAnimation
#define NGP_OVD_LOD_HIGH_90  0.0625f	// ca_LodBias for LOD0 to 16 m at a 90 degree view
#define NGP_OVD_SCALE_MIN    1.0f		// clamp of the object multiple
#define NGP_OVD_SCALE_MAX    4.0f

// The object multiple, clamped; NaN and infinities count as 1.
inline float NGP_ObjViewDistClamp(float fScale)
{
	if (!_finite(fScale))
		return 1.0f;
	if (fScale < NGP_OVD_SCALE_MIN)
		return NGP_OVD_SCALE_MIN;
	if (fScale > NGP_OVD_SCALE_MAX)
		return NGP_OVD_SCALE_MAX;
	return fScale;
}

// e_obj_view_dist_ratio for a multiple: fBase (the retail 55 when unread)
// x the clamped multiple, fBase alone in a multiplayer game (a cheat
// variable: no farther view there).
inline float NGP_ObjViewDistTarget(float fBase, float fScale, bool bMultiplayer)
{
	if (!(fBase > 0.0f) || !_finite(fBase))
		fBase = NGP_OVD_RETAIL_K;
	if (bMultiplayer)
		return fBase;
	return fBase * NGP_ObjViewDistClamp(fScale);
}

// ca_LodBias for a detail level: fBase (the retail 0.125 when unread) at 0
// or in multiplayer; at 1, 0.0625 x 90 / fFovDeg, where fFovDeg is the
// player's horizontal field of view (at least 90: the mod never narrows the
// view below 4:3's), so LOD0 reaches 16 m on any screen shape.
inline float NGP_CharLodTarget(float fBase, int nLevel, float fFovDeg, bool bMultiplayer)
{
	if (!(fBase > 0.0f) || !_finite(fBase))
		fBase = NGP_OVD_RETAIL_LOD;
	if (bMultiplayer || nLevel <= 0)
		return fBase;
	if (!_finite(fFovDeg) || !(fFovDeg >= 90.0f))
		fFovDeg = 90.0f;
	return NGP_OVD_LOD_HIGH_90 * 90.0f / fFovDeg;
}

#endif
