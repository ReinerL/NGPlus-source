//////////////////////////////////////////////////////////////////////
// [NGP] The AI's sight test for a point. See NGPAISight.h.
//
// The ray and the occlusion-plane test copy CryAISystem's target update
// (SDKFILES/Sources/FarCry-Source/CryAISystem/CAISystem.cpp, the puppet's
// sight ray without a live target, RayOcclusionPlaneIntersection,
// PointInsidePolygon). The retail CryAISystem.dll is assumed to match.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <string.h>
#include <float.h>
#include <vector>
#include <string>
#include <physinterface.h>
#include "NGPAISight.h"

struct NGPOcclusionPlane
{
	std::string sName;
	std::vector<Vec3> vPoints;
};

static std::vector<NGPOcclusionPlane> s_vNGPPlanes;
static std::string s_sNGPPlanesLevel;

void NGP_OcclusionPlaneBegin(const char *szLevel, const char *szName)
{
	if (!szLevel)
		szLevel = "";
	if (!szName)
		return;
	if (stricmp(s_sNGPPlanesLevel.c_str(), szLevel) != 0)
	{
		s_vNGPPlanes.clear();
		s_sNGPPlanesLevel = szLevel;
	}
	for (size_t i = 0; i < s_vNGPPlanes.size(); i++)
	{
		if (s_vNGPPlanes[i].sName == szName)
		{
			s_vNGPPlanes[i].vPoints.clear();
			return;
		}
	}
	NGPOcclusionPlane plane;
	plane.sName = szName;
	s_vNGPPlanes.push_back(plane);
}

void NGP_OcclusionPlaneAddPoint(const char *szName, const Vec3 &pos)
{
	if (!szName)
		return;
	for (size_t i = 0; i < s_vNGPPlanes.size(); i++)
	{
		if (s_vNGPPlanes[i].sName == szName)
		{
			s_vNGPPlanes[i].vPoints.push_back(pos);
			return;
		}
	}
}

// CAISystem::PointInsidePolygon: the winding number of pos (x, y).
static bool NGP_PointInsidePolygon(const std::vector<Vec3> &poly, const Vec3 &pos)
{
	int nWind = 0;
	size_t n = poly.size();
	for (size_t i = 0; i < n; i++)
	{
		const Vec3 &a = poly[i];
		const Vec3 &b = poly[(i + 1 == n) ? 0 : i + 1];
		float fCross = (b.x - a.x) * (pos.y - a.y) - (pos.x - a.x) * (b.y - a.y);
		if (a.y <= pos.y)
		{
			if (b.y > pos.y && fCross > 0)
				nWind++;
		}
		else
		{
			if (b.y <= pos.y && fCross < 0)
				nWind--;
		}
	}
	return nWind != 0;
}

int NGP_OcclusionPlaneHit(const char *szLevel, const Vec3 &a, const Vec3 &b)
{
	if (s_vNGPPlanes.empty() || !szLevel)
		return 0;
	if (stricmp(s_sNGPPlanesLevel.c_str(), szLevel) != 0)
		return 0;
	for (size_t i = 0; i < s_vNGPPlanes.size(); i++)
	{
		const std::vector<Vec3> &poly = s_vNGPPlanes[i].vPoints;
		if (poly.empty())
			continue;
		float h = poly[0].z;
		if (a.z < h && b.z < h)
			continue;
		if (a.z > h && b.z > h)
			continue;
		float d = a.z - b.z;
		if (d == 0.0f)
			continue;
		float t = (a.z - h) / d;
		Vec3 p = a + (b - a) * t;
		if (NGP_PointInsidePolygon(poly, p))
			return 1;
	}
	return 0;
}

int NGP_AISeesPoint(const char *szLevel, IPhysicalWorld *pWorld, const Vec3 &from, const Vec3 &to,
	IPhysicalEntity *pSkip, IPhysicalEntity *pSkip2)
{
	if (!pWorld)
		return 0;
	Vec3 dir = to - from;
	if (!_finite(dir.x) || !_finite(dir.y) || !_finite(dir.z))
		return 0;
	int nTypes = ent_terrain | ent_static | ent_sleeping_rigid;
	ray_hit hit;
	int rwi = pWorld->RayWorldIntersection(vectorf(from), vectorf(dir), nTypes, 13, &hit, 1, pSkip, pSkip2);
	if (rwi)
	{
		// a back face (the ray started inside a solid): the AI shoots
		// a second ray from the hit on (CAISystem target update)
		Vec3 n = hit.n;
		if (n.Dot(dir) > 0)
		{
			Vec3 p = hit.pt;
			rwi = pWorld->RayWorldIntersection(vectorf(p), vectorf(to - p), nTypes, 13, &hit, 1, pSkip, pSkip2);
		}
		if (rwi)
			return 0;
	}
	if (NGP_OcclusionPlaneHit(szLevel, from, to))
		return 0;
	return 1;
}
