//////////////////////////////////////////////////////////////////////
// [NGP] The plane math of a dragged body's blood trail laid as one ribbon
// (NGPBloodPool.cpp, BODY_BLOOD_SPEC.md "The ribbon", CRYGAME_DLL_SPEC
// section 129). A ribbon section is a strip of quads on the ground
// (BloodRibbon.lua: per cross-section its left and right corner in world
// x, y and its share of the way along the section; or in a plane frame,
// SNGPRibbonFrame below, for a severed piece's smear on any surface); the
// surface triangles under it are cut to each quad's column (its four edges, straight up and
// down) and each vertex gets its place in the quad: its share along it and
// across it, by inverting the quad's bilinear map. Two quads that share an
// edge give a point on it the same place, so the sections of a ribbon meet
// without a seam.
//
// No engine types: tools/tests/ngp_blood_ribbon_math_test.cpp builds it on
// its own.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_BLOOD_RIBBON_MATH_H
#define NGP_BLOOD_RIBBON_MATH_H

#include <math.h>

#define NGP_RIBBON_MAX_CROSS 17		// cross-sections of a section at most (16 quads)
#define NGP_RIBBON_POLY 16			// points of a polygon being cut at most

// A point of a polygon being cut: world x, y, z.
struct SNGPRibbonPt
{
	float x, y, z;
};

// The cross product of (ax, ay) and (bx, by).
inline float NGP_RibbonCross(float ax, float ay, float bx, float by)
{
	return ax * by - ay * bx;
}

// Quad q (corners 0: left start, 1: left end, 2: right end, 3: right start,
// x and y each) from cross-sections i and i + 1 of strip s (5 floats each:
// left x, y, right x, y, share along).
inline void NGP_RibbonQuad(const float *s, int i, float q[4][2])
{
	const float *a = s + i * 5, *b = s + (i + 1) * 5;
	q[0][0] = a[0];
	q[0][1] = a[1];
	q[1][0] = b[0];
	q[1][1] = b[1];
	q[2][0] = b[2];
	q[2][1] = b[3];
	q[3][0] = a[2];
	q[3][1] = a[3];
}

// Twice the quad's signed area (its winding); near 0: a quad squashed flat.
inline float NGP_RibbonQuadArea(const float q[4][2])
{
	float f = 0;
	for (int i = 0; i < 4; i++)
	{
		int j = (i + 1) & 3;
		f += q[i][0] * q[j][1] - q[j][0] * q[i][1];
	}
	return f;
}

// Cuts the polygon pIn (n points, at most NGP_RIBBON_POLY) to the column
// over quad q (Sutherland-Hodgman by its four edges in x, y; an edge
// shorter than 0.1 mm, a corner the strip's fold guard collapsed, is left
// out) into pOut (room for NGP_RIBBON_POLY); the points left (0: none). A
// quad squashed flat takes nothing.
inline int NGP_RibbonClipQuad(const float q[4][2], const SNGPRibbonPt *pIn, int n, SNGPRibbonPt *pOut)
{
	float fArea = NGP_RibbonQuadArea(q);
	if (fabsf(fArea) < 1e-8f || n < 3)
		return 0;
	float fSign = fArea > 0 ? 1.0f : -1.0f;
	SNGPRibbonPt aA[NGP_RIBBON_POLY], aB[NGP_RIBBON_POLY];
	int m = n < NGP_RIBBON_POLY ? n : NGP_RIBBON_POLY;
	for (int i = 0; i < m; i++)
		aA[i] = pIn[i];
	SNGPRibbonPt *pSrc = aA, *pDst = aB;
	for (int e = 0; e < 4 && m >= 3; e++)
	{
		float ax = q[e][0], ay = q[e][1];
		float ex = q[(e + 1) & 3][0] - ax, ey = q[(e + 1) & 3][1] - ay;
		if (ex * ex + ey * ey < 1e-8f)
			continue;
		int k = 0;
		for (int i = 0; i < m && k < NGP_RIBBON_POLY - 1; i++)
		{
			const SNGPRibbonPt &p = pSrc[i];
			const SNGPRibbonPt &r = pSrc[i + 1 < m ? i + 1 : 0];
			float dp = fSign * NGP_RibbonCross(ex, ey, p.x - ax, p.y - ay);
			float dr = fSign * NGP_RibbonCross(ex, ey, r.x - ax, r.y - ay);
			if (dp >= 0)
				pDst[k++] = p;
			if ((dp >= 0) != (dr >= 0))
			{
				float t = dp / (dp - dr);
				pDst[k].x = p.x + (r.x - p.x) * t;
				pDst[k].y = p.y + (r.y - p.y) * t;
				pDst[k].z = p.z + (r.z - p.z) * t;
				k++;
			}
		}
		SNGPRibbonPt *pT = pSrc;
		pSrc = pDst;
		pDst = pT;
		m = k;
	}
	if (m < 3)
		return 0;
	for (int i = 0; i < m; i++)
		pOut[i] = pSrc[i];
	return m;
}

// Point (px, py)'s place in quad q: fAlong 0 on the edge 0-3 (the section's
// start side) .. 1 on 1-2, fAcross 0 on the left edge 0-1 .. 1 on the right
// 3-2, by inverting the bilinear map (both clamped to 0..1). On an edge the
// map is linear, so two quads sharing an edge agree there.
inline void NGP_RibbonPlace(const float q[4][2], float px, float py, float &fAlong, float &fAcross)
{
	float ex = q[1][0] - q[0][0], ey = q[1][1] - q[0][1];		// along the left edge
	float fx = q[3][0] - q[0][0], fy = q[3][1] - q[0][1];		// across the start
	float gx = q[0][0] - q[1][0] + q[2][0] - q[3][0];
	float gy = q[0][1] - q[1][1] + q[2][1] - q[3][1];
	float hx = px - q[0][0], hy = py - q[0][1];
	float k2 = NGP_RibbonCross(gx, gy, fx, fy);
	float k1 = NGP_RibbonCross(ex, ey, fx, fy) + NGP_RibbonCross(hx, hy, gx, gy);
	float k0 = NGP_RibbonCross(hx, hy, ex, ey);
	float c = 0;
	if (fabsf(k2) < 1e-7f * (fabsf(k1) + 1e-7f))
	{
		c = fabsf(k1) > 1e-12f ? -k0 / k1 : 0.0f;
	}
	else
	{
		float w = k1 * k1 - 4 * k0 * k2;
		w = w > 0 ? sqrtf(w) : 0.0f;
		float c1 = (-k1 - w) / (2 * k2), c2 = (-k1 + w) / (2 * k2);
		// the root within the quad (a little slack for a point on its edge)
		c = (c1 >= -0.01f && c1 <= 1.01f) ? c1 : c2;
	}
	float dx = ex + gx * c, dy = ey + gy * c;
	float a = 0;
	if (fabsf(dx) > fabsf(dy))
		a = (hx - fx * c) / dx;
	else if (fabsf(dy) > 1e-12f)
		a = (hy - fy * c) / dy;
	fAlong = a < 0 ? 0.0f : (a > 1 ? 1.0f : a);
	fAcross = c < 0 ? 0.0f : (c > 1 ? 1.0f : c);
}

// [NGP] A ribbon section in the plane of any surface (a severed piece's
// smear on a wall or the floor, BODY_BLOOD_SPEC.md "Piece smears"): the
// strip's x, y are in a frame (origin o, unit axes u and v in the plane, w =
// u x v the plane's normal, the columns' way) instead of the world's x, y
// with columns straight up. A point goes into the frame, is cut and placed
// there as on the ground, and comes back to the world lifted along w.
struct SNGPRibbonFrame
{
	float o[3], u[3], v[3], w[3];
};

// A finite number (not NaN, not huge).
inline bool NGP_RibbonFinite(float f)
{
	return f == f && f < 1e30f && f > -1e30f;
}

// Frame f from p (9 floats: o, u, v; w = u x v). False when a number is not
// finite, u or v is not of length 1 (within 1 %) or they are not at right
// angles (their dot product over 0.01): f is then not to be used.
inline bool NGP_RibbonFrameSet(SNGPRibbonFrame &f, const float *p)
{
	for (int i = 0; i < 9; i++)
	{
		if (!NGP_RibbonFinite(p[i]))
			return false;
	}
	for (int k = 0; k < 3; k++)
	{
		f.o[k] = p[k];
		f.u[k] = p[3 + k];
		f.v[k] = p[6 + k];
	}
	float fUU = f.u[0] * f.u[0] + f.u[1] * f.u[1] + f.u[2] * f.u[2];
	float fVV = f.v[0] * f.v[0] + f.v[1] * f.v[1] + f.v[2] * f.v[2];
	float fUV = f.u[0] * f.v[0] + f.u[1] * f.v[1] + f.u[2] * f.v[2];
	if (fabsf(fUU - 1) > 0.02f || fabsf(fVV - 1) > 0.02f || fabsf(fUV) > 0.01f)
		return false;
	f.w[0] = f.u[1] * f.v[2] - f.u[2] * f.v[1];
	f.w[1] = f.u[2] * f.v[0] - f.u[0] * f.v[2];
	f.w[2] = f.u[0] * f.v[1] - f.u[1] * f.v[0];
	return true;
}

// World point (px, py, pz) in frame f: q.x along u, q.y along v, q.z along w.
inline void NGP_RibbonToFrame(const SNGPRibbonFrame &f, float px, float py, float pz, SNGPRibbonPt &q)
{
	float rx = px - f.o[0], ry = py - f.o[1], rz = pz - f.o[2];
	q.x = rx * f.u[0] + ry * f.u[1] + rz * f.u[2];
	q.y = rx * f.v[0] + ry * f.v[1] + rz * f.v[2];
	q.z = rx * f.w[0] + ry * f.w[1] + rz * f.w[2];
}

// Frame f's point (x, y, z) in the world.
inline void NGP_RibbonFromFrame(const SNGPRibbonFrame &f, float x, float y, float z, float *pOut)
{
	for (int k = 0; k < 3; k++)
		pOut[k] = f.o[k] + f.u[k] * x + f.v[k] * y + f.w[k] * z;
}

#endif // NGP_BLOOD_RIBBON_MATH_H
