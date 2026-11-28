//////////////////////////////////////////////////////////////////////
// [NGP] The AI aim model's rules (CRYGAME_DLL_SPEC.md "The AI aim model",
// Mods/FarCryNGPlus/specs/AI_AIM_SPEC.md): plain arithmetic on floats, no
// engine types, so a desktop driver tests them
// (Mods/FarCryNGPlus/tools/tests/ngp_ai_aim_rules_test.cpp). NGPAIAim.cpp
// feeds them the engine's state every frame and turns the offset into the
// direction of an AI's shot at the visible player.
//
// The offset is in the plane across the line of fire at the player: x to
// the right, y up, in metres. It adds up:
//   * the walk-in of the first burst: walk_dist m to the side and down at
//     the first sight (or the first after gap s unseen), closed over
//     walk_time s of fire;
//   * the lag on a moving target: the aim trails his velocity across the
//     line by react s, less the lead learned over lead_time s of sight
//     (up to lead_max);
//   * a round error of base x the AI's inaccuracy, times the shooter's own
//     movement, suppression, foliage between and the gain on a still
//     target.
// The weapon cone (the player class's CalculateAccuracyFactor) takes the movement and
// suppression multipliers too (fSpreadMul).
//////////////////////////////////////////////////////////////////////
#ifndef NGP_AI_AIM_RULES_H
#define NGP_AI_AIM_RULES_H

#include <math.h>

struct NGPAimParams
{
	int   nOn;			//!< 0: the vanilla aim (CryAISystem's direction, the plain cone)
	float fBase;		//!< m of round error per unit of the AI's inaccuracy
	float fWalkDist;	//!< m: the first burst starts this far from the player
	float fWalkTime;	//!< s of fire that close it
	float fWalkDown;	//!< 0..1: the share of the walk-in pointed down (half to all of it)
	float fGap;			//!< s unseen before a sighting walks in again
	float fReact;		//!< s the aim trails a moving target
	float fLeadMax;		//!< 0..1: the share of that lag it learns to lead away
	float fLeadTime;	//!< s of sight to learn it
	float fMoveMul;		//!< the shooter walks: error and cone x this
	float fRunMul;		//!< the shooter runs
	float fSuppNear;	//!< suppression from a bullet of the player's landing near it
	float fSuppHit;		//!< suppression from a hit on it
	float fSuppDecay;	//!< suppression lost per s
	float fSuppMul;		//!< error and cone x (1 + this x suppression)
	float fStillGain;	//!< 0..1: the round error lost on a still target
	float fStillTime;	//!< s still to lose all of it
	float fStillSpeed;	//!< m/s: slower than this the target is still
	float fFoliageMul;	//!< foliage between: the round error x this
	float fFoliageEvery;	//!< s between two foliage rays of one AI
	float fMemoryRadius;	//!< m of round error round the player's memory (0: vanilla)
};

struct NGPAimState
{
	int   nAcquired;	//!< it has seen the player
	float fSeen;		//!< s of sight since the last sighting that walked in
	float fUnseen;		//!< s since it last saw him
	float fFire;		//!< s of fire since that sighting
	float fStill;		//!< s the seen target has been still
	float fSupp;		//!< suppression 0..1
	float fWalkX;		//!< the walk-in's direction (unit, across the line)
	float fWalkY;
	float fHealth;		//!< its health last frame (< 0: not read yet)
	float fLift;		//!< m from the player's feet to the aim point at the last sighting
	int   nFoliage;		//!< the last foliage ray found foliage between
	float fFoliageT;	//!< s to the next foliage ray
	float fSpreadMul;	//!< the cone multiplier of this frame
	float fErrMul;		//!< the round error multiplier of this frame
	float fOffX;		//!< the offset of this frame (m)
	float fOffY;
};

inline float NGP_AimClamp01(float x)
{
	if (x < 0.0f) return 0.0f;
	if (x > 1.0f) return 1.0f;
	return x;
}

//! Medium's numbers with the model off: Lua (NGP_AIAim, Game:NGPSetAIAim)
//! turns it on with the difficulty's own.
inline void NGP_AimDefaults(NGPAimParams &p)
{
	p.nOn = 0;
	p.fBase = 1.0f;
	p.fWalkDist = 2.2f;
	p.fWalkTime = 1.2f;
	p.fWalkDown = 0.5f;
	p.fGap = 2.0f;
	p.fReact = 0.25f;
	p.fLeadMax = 0.6f;
	p.fLeadTime = 3.0f;
	p.fMoveMul = 1.5f;
	p.fRunMul = 2.2f;
	p.fSuppNear = 0.3f;
	p.fSuppHit = 0.6f;
	p.fSuppDecay = 0.5f;
	p.fSuppMul = 1.5f;
	p.fStillGain = 0.5f;
	p.fStillTime = 4.0f;
	p.fStillSpeed = 0.5f;
	p.fFoliageMul = 2.0f;
	p.fFoliageEvery = 0.25f;
	p.fMemoryRadius = 0.0f;
}

inline void NGP_AimReset(NGPAimState &s)
{
	s.nAcquired = 0;
	s.fSeen = 0.0f;
	s.fUnseen = 0.0f;
	s.fFire = 0.0f;
	s.fStill = 0.0f;
	s.fSupp = 0.0f;
	s.fWalkX = 1.0f;
	s.fWalkY = 0.0f;
	s.fHealth = -1.0f;
	s.fLift = 0.0f;
	s.nFoliage = 0;
	s.fFoliageT = 0.0f;
	s.fSpreadMul = 1.0f;
	s.fErrMul = 1.0f;
	s.fOffX = 0.0f;
	s.fOffY = 0.0f;
}

//! One frame of the clocks. bSeen: the visible player is its attention
//! target; bFiring: it fires this frame; fSpeed: the player's speed (m/s);
//! fSide, fDown: 0..1 random numbers for a new walk-in's direction (fSide
//! below 0.5: to the left).
inline void NGP_AimClock(NGPAimState &s, const NGPAimParams &p, float dt, int bSeen, int bFiring,
	float fSpeed, float fSide, float fDown)
{
	if (dt < 0.0f) dt = 0.0f;
	if (dt > 0.5f) dt = 0.5f;
	s.fSupp -= p.fSuppDecay * dt;
	if (s.fSupp < 0.0f) s.fSupp = 0.0f;
	if (bSeen)
	{
		if (!s.nAcquired || s.fUnseen >= p.fGap)
		{
			float fDownK = p.fWalkDown * (0.5f + 0.5f * NGP_AimClamp01(fDown));
			float fSideK = sqrtf(1.0f - fDownK * fDownK);
			s.nAcquired = 1;
			s.fSeen = 0.0f;
			s.fFire = 0.0f;
			s.fStill = 0.0f;
			s.fWalkX = (fSide < 0.5f) ? -fSideK : fSideK;
			s.fWalkY = -fDownK;
		}
		s.fUnseen = 0.0f;
		s.fSeen += dt;
		if (bFiring)
			s.fFire += dt;
		if (fSpeed < p.fStillSpeed)
			s.fStill += dt;
		else
			s.fStill = 0.0f;
	}
	else if (s.nAcquired)
	{
		s.fUnseen += dt;
		s.fStill = 0.0f;
	}
}

inline void NGP_AimSuppress(NGPAimState &s, float fAdd)
{
	s.fSupp = NGP_AimClamp01(s.fSupp + fAdd);
}

//! Its health this frame: a drop since the last frame is a hit.
inline void NGP_AimHealth(NGPAimState &s, const NGPAimParams &p, float fHealth)
{
	if (s.fHealth >= 0.0f && fHealth < s.fHealth)
		NGP_AimSuppress(s, p.fSuppHit);
	s.fHealth = fHealth;
}

//! The walk-in now (m).
inline float NGP_AimWalk(const NGPAimState &s, const NGPAimParams &p)
{
	if (p.fWalkTime <= 0.0f)
		return 0.0f;
	float k = 1.0f - s.fFire / p.fWalkTime;
	if (k < 0.0f) k = 0.0f;
	return p.fWalkDist * k;
}

//! The share of the lag it leads away now.
inline float NGP_AimLead(const NGPAimState &s, const NGPAimParams &p)
{
	float k = (p.fLeadTime > 0.0f) ? s.fSeen / p.fLeadTime : 1.0f;
	return p.fLeadMax * NGP_AimClamp01(k);
}

inline float NGP_AimOwnMul(const NGPAimParams &p, int bMoving, int bRunning)
{
	if (bRunning) return p.fRunMul;
	if (bMoving) return p.fMoveMul;
	return 1.0f;
}

inline float NGP_AimSuppMul(const NGPAimState &s, const NGPAimParams &p)
{
	return 1.0f + p.fSuppMul * s.fSupp;
}

inline float NGP_AimStillMul(const NGPAimState &s, const NGPAimParams &p)
{
	float k = (p.fStillTime > 0.0f) ? s.fStill / p.fStillTime : 1.0f;
	return 1.0f - p.fStillGain * NGP_AimClamp01(k);
}

//! The offset of the aim point at the seen player (fOffX, fOffY) and this
//! frame's multipliers. fInacc: the AI's inaccuracy (CryAISystem's
//! m_fAccuracy: 1 - accuracy x game_Accuracy); fVelX, fVelY: the player's
//! velocity across the line (m/s); bNoWalk: no walk-in (a sniper: its glint
//! warns); fR1, fR2: 0..1 random numbers for the round error.
inline void NGP_AimOffset(NGPAimState &s, const NGPAimParams &p, float fInacc, int bMoving, int bRunning,
	float fVelX, float fVelY, int bNoWalk, float fR1, float fR2)
{
	float fOwn = NGP_AimOwnMul(p, bMoving, bRunning);
	float fSupp = NGP_AimSuppMul(s, p);
	float fFol = s.nFoliage ? p.fFoliageMul : 1.0f;
	s.fSpreadMul = fOwn * fSupp;
	s.fErrMul = fOwn * fSupp * fFol * NGP_AimStillMul(s, p);
	float fWalk = bNoWalk ? 0.0f : NGP_AimWalk(s, p);
	float fLag = p.fReact * (1.0f - NGP_AimLead(s, p));
	float r = p.fBase * NGP_AimClamp01(fInacc) * s.fErrMul * sqrtf(NGP_AimClamp01(fR1));
	float a = 6.2831853f * fR2;
	s.fOffX = s.fWalkX * fWalk - fVelX * fLag + r * cosf(a);
	s.fOffY = s.fWalkY * fWalk - fVelY * fLag + r * sinf(a);
}

//! A shot at the player's memory or his group's beacon (both at ground level):
//! a round error of fMemoryRadius m; the caller lifts the point by fLift.
inline void NGP_AimMemory(NGPAimState &s, const NGPAimParams &p, int bMoving, int bRunning, float fR1, float fR2)
{
	s.fSpreadMul = NGP_AimOwnMul(p, bMoving, bRunning) * NGP_AimSuppMul(s, p);
	s.fErrMul = 1.0f;
	float r = p.fMemoryRadius * sqrtf(NGP_AimClamp01(fR1));
	float a = 6.2831853f * fR2;
	s.fOffX = r * cosf(a);
	s.fOffY = r * sinf(a);
}

//! 1 when this frame's foliage ray is due (one every fFoliageEvery s).
inline int NGP_AimFoliageDue(NGPAimState &s, const NGPAimParams &p, float dt)
{
	s.fFoliageT -= dt;
	if (s.fFoliageT > 0.0f)
		return 0;
	s.fFoliageT = p.fFoliageEvery;
	return 1;
}

#endif
