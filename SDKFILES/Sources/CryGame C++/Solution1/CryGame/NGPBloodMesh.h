//////////////////////////////////////////////////////////////////////
// [NGP] The blood mesh shared by the pools and splats on the ground
// (NGPBloodPool.cpp) and the blood on vehicles (NGPVehicleBlood.cpp):
// a square of blood cut from a surface's own triangles, and the light the
// shaders' gloss pass reads. See BLOOD_POOLS_SPEC.md and CRYGAME_DLL_SPEC.md
// sections 75 and 77. Internal to those two files; include it after
// StdAfx.h and VertexFormats.h, as they do (it uses Vec3, Matrix44, ushort
// and the vertex format's struct).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_BLOOD_MESH_H
#define NGP_BLOOD_MESH_H

#include <vector>
#include "NGPBloodRibbonMath.h"

#define NGP_BLOOD_POOL_MAX_VERTS 6000	// a mesh's vertices at most (ushort indices)
#define NGP_BLOOD_POOL_MAX_TRIS_READ 4096	// an object's triangles in the box at most

class CLeafBuffer;
struct IRenderer;
struct SRendParams;

// The mesh being built: the frame and square, the depth over and under its
// plane a surface is taken within, the water level at the centre; the
// vertices and triangles made, their box, and what was left out (the debug
// log). All in one space: the world for the ground, a vehicle part's own for
// a vehicle.
struct SNGPBloodPoolBuild
{
	Vec3 vC, vN, vT, vB;
	float fHalf;			// m: half the square's side
	float fT0, fT1;			// m along vT: the square's ends (-fHalf, fHalf; a flowing pool reaches farther downhill)
	float fWallDepth;		// m: walls under the plane down to this are taken (a flowing pool's drips over an edge; 0: none)
	float fWallFace;		// a triangle facing the plane's normal at most this much either way is such a wall
	float fUpCur, fDownCur;	// m: the depth the triangle being added is clipped to (a floor's or a wall's)
	int nWallTris;
	bool bSplit;			// a flowing pool's polygons cut where the tangent crosses the centre (the shader's stretch bends there)
	float fUp, fDown;		// m over and under the plane
	// m per m: a floor's depth grows this much with its farthest point's
	// distance from the centre along the plane (the ground curves under a
	// long pool; 0: as deep everywhere)
	float fDepthGrow;
	float fMinFace;			// a surface triangle facing the plane's normal less than this is left out
	// m: a pool's floor's vertices over it along the plane's normal (one
	// direction: the triangles keep their shared edges; fMinFace >= 0.5),
	// a splat's, a vehicle's and a wall's along their triangle's normal
	float fLift;
	bool bWater;
	float fWater;
	std::vector<struct_VERTEX_FORMAT_P3F_COL4UB_TEX2F> verts;
	std::vector<ushort> inds;
	std::vector<ushort> wallInds;	// a flowing pool's walls under its plane (their own chunk and shader, after inds)
	float bmin[3], bmax[3];
	int nFacing, nOutside, nTerrainTris, nObjects, nObjectTris, nSkipped;
	bool bFull;
	// [NGP] a ribbon section (NGPBloodRibbonMath.h, BODY_BLOOD_SPEC.md "The
	// ribbon"; nStrip 0: the square): its strip's nStrip cross-sections (5
	// floats each, world: left x, y, right x, y, share along), its start on
	// the texture and its length on it
	int nStrip;
	const float *pStrip;
	float fStripV0, fStripDV;
	// [NGP] the strip in a plane frame (a severed piece's smear on any
	// surface, BODY_BLOOD_SPEC.md "Piece smears"): its x, y along the frame's
	// u, v, the columns and the lift along its w; false: the world's x, y,
	// straight up
	bool bFrame;
	SNGPRibbonFrame frame;
};

// A finite vector; one of length 1 (within 1 %); a vector into 3 floats.
bool NGP_BloodPoolFinite(const Vec3 &v);
bool NGP_BloodPoolUnit(const Vec3 &v);
void NGP_BloodPoolCopy(float *pf, const Vec3 &v);

// The tangent frame on the plane of normal vN: the space's X axis laid on
// the plane (Y when the plane is near vertical to X), turned by fAngle
// degrees about vN. bFixed: the frame was not finite and is the axes laid
// on the plane, unturned.
void NGP_BloodPoolFrame(const Vec3 &vN, float fAngle, Vec3 &vT, Vec3 &vB, bool &bFixed);

// Starts a build: the frame, the square's half side, the depth, the facing,
// the lift; the depth not growing, no water, empty, the counts 0.
void NGP_BloodPoolBuildInit(SNGPBloodPoolBuild &b, const Vec3 &vC, const Vec3 &vN, const Vec3 &vT, const Vec3 &vB,
	float fWidth, float fUp, float fDown, float fMinFace, float fLift);

// The build's box in its own space (lo / hi: 3 floats each).
void NGP_BloodPoolBuildBox(const SNGPBloodPoolBuild &b, float *lo, float *hi);

// One surface triangle: left out when it faces the plane's normal less
// than fMinFace, else clipped to the square, the depth and the water level
// and added as a fan.
void NGP_BloodPoolAddTri(SNGPBloodPoolBuild &b, const Vec3 &a, const Vec3 &c, const Vec3 &e);

// The triangles of a leaf buffer (its own space, placed by pMat) that reach
// the box lo..hi, as corners (9 floats each) into pOut: their count, -1
// when reading the buffer faulted.
int NGP_BloodPoolReadTris(CLeafBuffer *pLB, const Matrix44 *pMat, const float *lo, const float *hi, float *pOut,
	int nMax);

// The light for the gloss pass from the entity's draw (rp): the light
// around (afData[12..14]), the lamp the blood mirrors (the brightest of the
// lights on the entity at vC, over the surface of normal vN; direction
// afData[16..18] in the world, 1 at [19] when there is one, colour [20..22]).
// fLamp: its brightness (0: none); fAmbient: the brightest channel around.
void NGP_BloodPoolLamp(const SRendParams &rp, IRenderer *pR, const Vec3 &vC, const Vec3 &vN, float *afData,
	float &fLamp, float &fAmbient);

#endif // NGP_BLOOD_MESH_H
