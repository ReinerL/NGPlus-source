//////////////////////////////////////////////////////////////////////
// [NGP] The geometry of a shot at the gun in a character's hands
// (Game:NGPRayHeldWeapon, NGPHeldWeaponRay.cpp; CRYGAME_DLL_SPEC.md
// section 116, Mods/FarCryNGPlus/specs/WEAPON_KNOCKOUT_SPEC.md).
//
// Plain float math, no engine type: a desktop driver
// (Mods/FarCryNGPlus/tools/tests/ngp_held_weapon_rules_test.cpp) builds it
// with the 2003 toolkit and checks every rule.
//
// A segment is o + t * d, t in 0..1 (d is the whole step, not a unit
// vector). The gun's frame is its bone's: origin and three axes in the
// world, made orthonormal here (an animation blend leaves them a little
// skewed); the gun's model is drawn in that frame (CryAnimation binds an
// object at the bone's global matrix: CryCharInstance::GetTPVWeaponHelper).
//////////////////////////////////////////////////////////////////////
#ifndef NGP_HELD_WEAPON_RULES_H
#define NGP_HELD_WEAPON_RULES_H

#include <math.h>

inline float NGP_HWDot(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline void NGP_HWCross(const float a[3], const float b[3], float out[3])
{
	float x = a[1] * b[2] - a[2] * b[1];
	float y = a[2] * b[0] - a[0] * b[2];
	float z = a[0] * b[1] - a[1] * b[0];
	out[0] = x;
	out[1] = y;
	out[2] = z;
}

// Unit length; 0 when the vector is too short to have a direction.
inline int NGP_HWNormalize(float v[3])
{
	float l = sqrtf(NGP_HWDot(v, v));
	if (l < 1e-6f)
		return 0;
	v[0] /= l;
	v[1] /= l;
	v[2] /= l;
	return 1;
}

// The axes made orthonormal (Gram-Schmidt from x, then y), keeping their
// handedness: z = x cross y, turned when the given z pointed the other way.
// 0 when x or y has no direction left.
inline int NGP_HWOrtho(float ax[3], float ay[3], float az[3])
{
	float c[3];
	NGP_HWCross(ax, ay, c);
	float hand = NGP_HWDot(c, az);
	if (!NGP_HWNormalize(ax))
		return 0;
	float k = NGP_HWDot(ax, ay);
	ay[0] -= k * ax[0];
	ay[1] -= k * ax[1];
	ay[2] -= k * ax[2];
	if (!NGP_HWNormalize(ay))
		return 0;
	NGP_HWCross(ax, ay, az);
	if (hand < 0.0f)
	{
		az[0] = -az[0];
		az[1] = -az[1];
		az[2] = -az[2];
	}
	return 1;
}

// A world point p into the frame (origin org, orthonormal axes ax, ay, az).
inline void NGP_HWPointToLocal(const float p[3], const float org[3], const float ax[3], const float ay[3],
	const float az[3], float out[3])
{
	float r[3] = { p[0] - org[0], p[1] - org[1], p[2] - org[2] };
	out[0] = NGP_HWDot(r, ax);
	out[1] = NGP_HWDot(r, ay);
	out[2] = NGP_HWDot(r, az);
}

// A world direction v into the frame.
inline void NGP_HWDirToLocal(const float v[3], const float ax[3], const float ay[3], const float az[3], float out[3])
{
	float x = NGP_HWDot(v, ax);
	float y = NGP_HWDot(v, ay);
	float z = NGP_HWDot(v, az);
	out[0] = x;
	out[1] = y;
	out[2] = z;
}

// A local direction v back into the world.
inline void NGP_HWDirToWorld(const float v[3], const float ax[3], const float ay[3], const float az[3], float out[3])
{
	float x = v[0] * ax[0] + v[1] * ay[0] + v[2] * az[0];
	float y = v[0] * ax[1] + v[1] * ay[1] + v[2] * az[1];
	float z = v[0] * ax[2] + v[1] * ay[2] + v[2] * az[2];
	out[0] = x;
	out[1] = y;
	out[2] = z;
}

// The segment against the box lo..hi grown by pad on every side (slabs):
// 1 and the t it enters at (0 when it starts inside), with the normal of
// the face it enters by (axis 0..2, side -1 / +1; axis -1 when it starts
// inside); 0 when it misses within t 0..1.
inline int NGP_HWRayBox(const float o[3], const float d[3], const float lo[3], const float hi[3], float pad,
	float &tHit, int &axis, int &side)
{
	float tmin = 0.0f;
	float tmax = 1.0f;
	axis = -1;
	side = 0;
	for (int a = 0; a < 3; a++)
	{
		float l = lo[a] - pad;
		float h = hi[a] + pad;
		if (fabsf(d[a]) < 1e-9f)
		{
			if (o[a] < l || o[a] > h)
				return 0;
			continue;
		}
		float t1 = (l - o[a]) / d[a];
		float t2 = (h - o[a]) / d[a];
		int s = -1;	// entering by the low face
		if (t1 > t2)
		{
			float tt = t1;
			t1 = t2;
			t2 = tt;
			s = 1;
		}
		if (t1 > tmin)
		{
			tmin = t1;
			axis = a;
			side = s;
		}
		if (t2 < tmax)
			tmax = t2;
		if (tmin > tmax)
			return 0;
	}
	tHit = tmin;
	return 1;
}

// The segment against the triangle a, b, c (both faces; Moller-Trumbore):
// 1 and its t in 0..1, 0 when it misses or runs along the plane.
inline int NGP_HWRayTri(const float o[3], const float d[3], const float a[3], const float b[3], const float c[3],
	float &t)
{
	float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	float e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	float p[3];
	NGP_HWCross(d, e2, p);
	float det = NGP_HWDot(e1, p);
	if (fabsf(det) < 1e-12f)
		return 0;
	float inv = 1.0f / det;
	float s[3] = { o[0] - a[0], o[1] - a[1], o[2] - a[2] };
	float u = NGP_HWDot(s, p) * inv;
	if (u < 0.0f || u > 1.0f)
		return 0;
	float q[3];
	NGP_HWCross(s, e1, q);
	float v = NGP_HWDot(d, q) * inv;
	if (v < 0.0f || u + v > 1.0f)
		return 0;
	float tt = NGP_HWDot(e2, q) * inv;
	if (tt < 0.0f || tt > 1.0f)
		return 0;
	t = tt;
	return 1;
}

// The unit normal of the triangle a, b, c facing against the direction d
// (the side the shot came from); 0 for a degenerate triangle.
inline int NGP_HWTriNormal(const float a[3], const float b[3], const float c[3], const float d[3], float n[3])
{
	float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	float e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	NGP_HWCross(e1, e2, n);
	if (!NGP_HWNormalize(n))
		return 0;
	if (NGP_HWDot(n, d) > 0.0f)
	{
		n[0] = -n[0];
		n[1] = -n[1];
		n[2] = -n[2];
	}
	return 1;
}

#endif
