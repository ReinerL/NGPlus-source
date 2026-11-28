//////////////////////////////////////////////////////////////////////
// [NGP] The AI's sight test for a point (Game:NGPAISeesPoint): body
// discovery sees a body by the rules the AI sees the player by. See
// Mods/FarCryNGPlus/specs/BODY_DISCOVERY_SPEC.md "Foliage" and
// CRYGAME_DLL_SPEC.md section 94.
//////////////////////////////////////////////////////////////////////
#ifndef NGP_AI_SIGHT_H
#define NGP_AI_SIGHT_H

struct IPhysicalWorld;
struct IPhysicalEntity;

// The level's horizontal occlusion plane szName begins (CXSystemBase::
// LoadXMLNode, beside the AI system's CreatePath) for level szLevel
// (CXGame::m_currentLevel, set before the level's entities load;
// g_LevelName is set only after them). Another level clears the copy;
// the same plane defined again (the level loaded anew) starts empty.
void NGP_OcclusionPlaneBegin(const char *szLevel, const char *szName);
// A point of plane szName (beside AddPointToPath).
void NGP_OcclusionPlaneAddPoint(const char *szName, const Vec3 &pos);

// 1 when the segment from a to b crosses an occlusion plane of level
// szLevel (CAISystem::RayOcclusionPlaneIntersection, ported).
int NGP_OcclusionPlaneHit(const char *szLevel, const Vec3 &a, const Vec3 &b);

// 1 when an AI at `from` sees `to`: the ray of the AI's target update
// (terrain, static and sleeping rigid, stopped by pierceable surfaces up to
// 13: foliage), a second ray from a back-face hit, then the occlusion
// planes of level szLevel. pSkip: the looker's physics; pSkip2: the
// target's own.
int NGP_AISeesPoint(const char *szLevel, IPhysicalWorld *pWorld, const Vec3 &from, const Vec3 &to,
	IPhysicalEntity *pSkip, IPhysicalEntity *pSkip2);

#endif
