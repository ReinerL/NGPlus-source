//////////////////////////////////////////////////////////////////////
// [NGP] The shape of a flat tyre (TYRES_SPEC.md "The look",
// CRYGAME_DLL_SPEC.md section 119).
//
// Engine-free: NGPFlatTyre.cpp and the desktop test
// Mods/FarCryNGPlus/tools/tests/ngp_flat_tyre_math_test.cpp build it. The
// same numbers as squash() / normals() of
// Mods/FarCryNGPlus/tools/make_flat_wheels.py (the test compares them).
//
// Points are packed x, y, z floats in the wheel's own space (the car's model
// space: the wheel's mesh as the engine draws it); the axle is along x. The
// shape is fixed to the ground: a vertex takes it by where it is after the
// wheel has turned (pfDown, the car's down turned into the wheel's space), so
// the rubber and the rim run through the flat patch.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_FLAT_TYRE_MATH_H
#define NGP_FLAT_TYRE_MATH_H

#include <math.h>

struct SNGPFlatTyreParams
{
	float fTreadMin;		// share of the largest radius from which a vertex is tread
	float fRimRubber;		// rubber left under the rim of a flat tyre, share of the radius
	float fTopCollapse;		// the top of the tread falls towards the rim by this share of the radius
	float fSpread;			// the patch on the ground gets longer by this share
	float fBulge;			// the sides bulge outwards by this share of the radius
};

struct SNGPFlatTyreShape
{
	float afHub[3];			// the middle of the rest mesh's box
	float fR0;				// the largest radius about the axle
	float fRim;				// the largest radius inside the tread rings
};

// The wheel's numbers from its n rest points.
inline void NGP_FlatTyreMeasure(const float *pRest, int n, float fTreadMin, SNGPFlatTyreShape &s)
{
	float lo[3], hi[3];
	int i, k;
	for (k = 0; k < 3; k++)
		lo[k] = hi[k] = n > 0 ? pRest[k] : 0.0f;
	for (i = 1; i < n; i++)
	{
		for (k = 0; k < 3; k++)
		{
			float f = pRest[i * 3 + k];
			if (f < lo[k])
				lo[k] = f;
			if (f > hi[k])
				hi[k] = f;
		}
	}
	for (k = 0; k < 3; k++)
		s.afHub[k] = (lo[k] + hi[k]) * 0.5f;
	float fR0 = 0;
	for (i = 0; i < n; i++)
	{
		float dy = pRest[i * 3 + 1] - s.afHub[1], dz = pRest[i * 3 + 2] - s.afHub[2];
		float r = sqrtf(dy * dy + dz * dz);
		if (r > fR0)
			fR0 = r;
	}
	float fRim = 0;
	for (i = 0; i < n; i++)
	{
		float dy = pRest[i * 3 + 1] - s.afHub[1], dz = pRest[i * 3 + 2] - s.afHub[2];
		float r = sqrtf(dy * dy + dz * dz);
		if (r < fTreadMin * fR0 && r > fRim)
			fRim = r;
	}
	s.fR0 = fR0;
	s.fRim = fRim;
}

// The n rest points moved to the shape of deflation fShare (0 whole .. 1
// flat) for the down pfDown (its part along the axle is dropped) into pOut.
inline void NGP_FlatTyreSquash(const float *pRest, int n, const SNGPFlatTyreShape &s, const SNGPFlatTyreParams &p,
	const float *pfDown, float fShare, float *pOut)
{
	int i;
	float dy = pfDown[1], dz = pfDown[2];
	float fLen = sqrtf(dy * dy + dz * dz);
	if (!(fShare > 0.0f) || fLen < 1e-6f)
	{
		for (i = 0; i < n * 3; i++)
			pOut[i] = pRest[i];
		return;
	}
	dy /= fLen;
	dz /= fLen;
	float ty = -dz, tz = dy;	// along the car, in the wheel's plane
	float r0 = s.fR0;
	float fDelta = fShare * (r0 - (s.fRim + p.fRimRubber * r0));
	float h = r0 - fDelta;
	float fTop = r0 - fShare * p.fTopCollapse * r0;
	float fBulge = fShare * p.fBulge * r0;
	for (i = 0; i < n; i++)
	{
		float x = pRest[i * 3];
		float ry = pRest[i * 3 + 1] - s.afHub[1];
		float rz = pRest[i * 3 + 2] - s.afHub[2];
		float rho = sqrtf(ry * ry + rz * rz);
		if (rho >= p.fTreadMin * r0 && rho > 0.0f)
		{
			float c = (ry * dy + rz * dz) / rho;	// 1 straight down
			float sn = (ry * ty + rz * tz) / rho;
			float u = (1.0f - c) * 0.5f;			// 0 at the ground, 1 at the top
			float r1 = r0 - (r0 - fTop) * u;
			float ad = r1 * c, at = r1 * sn;
			float fNear = c > 0.0f ? c * c : 0.0f;
			if (ad > h)
				ad = h;
			at *= 1.0f + p.fSpread * fShare * fNear;
			x += (x >= s.afHub[0] ? 1.0f : -1.0f) * fBulge * fNear;
			ry = ad * dy + at * ty;
			rz = ad * dz + at * tz;
		}
		pOut[i * 3] = x;
		pOut[i * 3 + 1] = s.afHub[1] + ry + fDelta * dy;
		pOut[i * 3 + 2] = s.afHub[2] + rz + fDelta * dz;
	}
}

// Normals of the n points from the nInds / 3 triangles (area weighted per
// vertex), each with the sign of its rest normal; a vertex no triangle uses,
// or whose triangles have no area, keeps its rest normal.
inline void NGP_FlatTyreNormals(const float *pPos, int n, const unsigned short *pInds, int nInds, const float *pRestN,
	float *pOutN)
{
	int i, k;
	for (i = 0; i < n * 3; i++)
		pOutN[i] = 0.0f;
	for (i = 0; i + 2 < nInds; i += 3)
	{
		int a = pInds[i], b = pInds[i + 1], c = pInds[i + 2];
		if (a >= n || b >= n || c >= n)
			continue;
		const float *pa = pPos + a * 3, *pb = pPos + b * 3, *pc = pPos + c * 3;
		float e1[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
		float e2[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
		float nx = e1[1] * e2[2] - e1[2] * e2[1];
		float ny = e1[2] * e2[0] - e1[0] * e2[2];
		float nz = e1[0] * e2[1] - e1[1] * e2[0];
		int v[3] = { a, b, c };
		for (k = 0; k < 3; k++)
		{
			pOutN[v[k] * 3] += nx;
			pOutN[v[k] * 3 + 1] += ny;
			pOutN[v[k] * 3 + 2] += nz;
		}
	}
	for (i = 0; i < n; i++)
	{
		float *pn = pOutN + i * 3;
		const float *pr = pRestN + i * 3;
		float fLen = sqrtf(pn[0] * pn[0] + pn[1] * pn[1] + pn[2] * pn[2]);
		if (!(fLen > 1e-12f))
		{
			pn[0] = pr[0];
			pn[1] = pr[1];
			pn[2] = pr[2];
			continue;
		}
		pn[0] /= fLen;
		pn[1] /= fLen;
		pn[2] /= fLen;
		if (pn[0] * pr[0] + pn[1] * pr[1] + pn[2] * pr[2] < 0.0f)
		{
			pn[0] = -pn[0];
			pn[1] = -pn[1];
			pn[2] = -pn[2];
		}
	}
}

#endif // NGP_FLAT_TYRE_MATH_H
