//////////////////////////////////////////////////////////////////////
// [NGP] Fire heat haze (Mods/FarCryNGPlus/specs/HEAT_HAZE_SPEC.md).
//
// build_ngplus.py adds a haze slot as a child to every fire effect of the
// particle libraries (Effects/Fire.prt, Effects/Explosions.prt): a spawn of
// the fire spawns its haze. The slots ship disabled, with the quad model
// Objects/NGPlus/ngp_heathaze.cgf; Game:NGPSetupHeatHaze enables them and
// gives them the numbers of NGP_Config.heat_haze. A disabled child spawns
// nothing on either path (CParticleEffect::Spawn and PrepareSpawn check
// m_bEnabled); a count of 0 would not do: CPartManager spawns max(1, count).
// The model's material "ngpheathaze(NGPHeatHaze)" makes the renderer load
// the mod shader NGPHeatHaze as its template; a material from a model
// carries no shader values, so the renderer reads the template's Public
// values (SParamComp_User::mfGet), and this call writes Config's numbers
// into them. Particle effects and shaders live for the whole session: one
// call per level start is enough, and a call after a Config change applies
// it at once.
//
// Game:NGPCompareShots compares two autotest screenshots in a rectangle.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "ScriptObjectGame.h"
#include <I3DEngine.h>
#include <IShader.h>
#include <IStatObj.h>
#include <list2.h>
#include <LeafBuffer.h>
#include "NGPScreenCapture.h"

namespace
{
	// The template of the first material of the haze model, or NULL.
	IShader *NGPHazeTemplate(IStatObj *pObj, const char **pszMaterial)
	{
		*pszMaterial = NULL;
		CLeafBuffer *pLB = pObj ? pObj->GetLeafBuffer() : NULL;
		if (!pLB || !pLB->m_pMats)
			return NULL;
		list2<CMatInfo> &mats = *pLB->m_pMats;
		// One quad, one material (tools/make_heat_haze.py); more means a layout mismatch.
		if (mats.Count() < 1 || mats.Count() > 4)
			return NULL;
		CMatInfo &mi = mats[0];
		*pszMaterial = mi.sMaterialName;
		IShader *pContainer = mi.shaderItem.m_pShader;
		return pContainer ? pContainer->GetTemplate(-1) : NULL;
	}

	void NGPLowerCopy(char *pDst, const char *pSrc, int nSize)
	{
		int i = 0;
		for (; pSrc[i] && i < nSize - 1; i++)
			pDst[i] = (char)tolower((unsigned char)pSrc[i]);
		pDst[i] = 0;
	}

	float NGPGetFloat(IScriptObject *pObj, const char *sKey, float fDefault)
	{
		float f = fDefault;
		pObj->GetValue(sKey, f);
		return f;
	}

	// One haze slot: on or off, the model and Config's numbers. The rest is fixed: a
	// quad without rotation carried up by its gravity, alpha by age only, its
	// centre not moved to the model's box centre (the vertex program stands it
	// on the particle). It follows its flames sideways: a fire flies along its
	// emitter's direction (CPartManager::Spawn gives every emitter's particles
	// the emitter's m_dir, a child emitter takes its parent's), and a wreck's
	// emitter turns that direction with the hull (CEntity::
	// UpdateParticleEmitters), so a wreck on its side shoots its flames
	// sideways. The slot starts with the flames' speed along that direction;
	// PART_FLAG_HORIZONTAL zeroes the vertical part of the start speed
	// (CSpriteManager::SpawnParticle; the flag also keeps the haze out of the
	// reflections: the screen copy it reads is the main view's), the air
	// resistance stops it under the flames. No PART_FLAG_NO_DRAW_UNDERWATER: its
	// test asks the water level of the emitter's spawner entity, and a child
	// emitter's is a stale pointer shared by every emitter of the effect (the
	// last spawner, maybe one removed since): the haze of some burning wrecks
	// was skipped (2026-10-20). The vanilla flames have no such flag either;
	// the scripts put a fire out in water.
	void NGPSetupHazeEffect(IParticleEffect *pEffect, IScriptObject *pE, const char *sGeom, bool bEnabled)
	{
		if (stricmp(pEffect->GetGeometry(0) ? pEffect->GetGeometry(0) : "", sGeom) != 0)
			pEffect->SetGeometry(0, sGeom);
		pEffect->LoadResources(false);	// no-op when loaded; a level load unloads it
		pEffect->SetEnabled(bEnabled);

		ParticleParams &pp = pEffect->GetParticleParams(0);
		int nCount = 1;
		pE->GetValue("count", nCount);
		pp.nCount = nCount;
		pp.fSize = NGPGetFloat(pE, "size", 1.0f);
		pp.fSize.variation = NGPGetFloat(pE, "size_var", 0.0f);
		pp.fSizeSpeed = NGPGetFloat(pE, "size_speed", 0.0f);
		pp.fLifeTime = NGPGetFloat(pE, "life", 1.0f);
		pp.fLifeTime.variation = 0;
		pp.fFadeInTime = NGPGetFloat(pE, "fade_in", 0.2f);
		pp.vGravity = Vec3(0, 0, NGPGetFloat(pE, "gravity", 0.0f));
		pp.vPositionOffset = Vec3(0, 0, NGPGetFloat(pE, "lift", 0.0f));
		float fSpread = NGPGetFloat(pE, "spread", 0.0f);
		pp.vRandomPositionOffset = Vec3(fSpread, fSpread, fSpread * 0.5f);
		pp.fSpawnPeriod = NGPGetFloat(pE, "spawn_mul", 1.0f);	// x the fire's period (emitters of entities)
		pp.fSpawnDelay = NGPGetFloat(pE, "delay", 0.0f);
		pp.fSpawnDelay.variation = 0;
		pp.fEmitterLifeTime = NGPGetFloat(pE, "emit_life", 0.0f);
		pp.fEmitterLifeTime.variation = 0;

		pp.vDirection = Vec3(0, 0, 1);	// replaced by the emitter's direction at every spawn
		pp.fFocus = NGPGetFloat(pE, "focus", 0.0f);
		pp.fSpeed = NGPGetFloat(pE, "speed", 0.0f);
		pp.fSpeed.variation = 0;
		pp.fSpeedFadeOut = 0;
		pp.fSpeedAccel = 0;
		pp.fAirResistance = NGPGetFloat(pE, "drag", 0.0f);
		pp.vRotation = Vec3(0, 0, 0);
		pp.vRotation.variation = 0;
		pp.vInitAngles = Vec3(0, 0, 0);
		pp.vInitAngles.variation = 0;
		pp.fSizeFadeIn = 0;	// these replace the size outright (particle.cpp)
		pp.fSizeFadeOut = 0;
		pp.nParticleFlags = PART_FLAG_HORIZONTAL | PART_FLAG_SIZE_LINEAR | PART_FLAG_NO_OFFSET;
		pp.eBlendType = ParticleBlendType_AlphaBased;
		pp.bRealPhysics = false;
		pp.fTailLenght = 0;
		pp.nTailSteps = 0;
		pp.fStretch = 0;
		pp.fPosRandomOffset = 0;
		pp.fTurbulenceSize = 0;
		pp.fTurbulenceSpeed = 0;
		pp.fChildSpawnPeriod = 0;
		pp.fChildSpawnTime = 0;
		pp.fObjectScale = 0;	// 0: the size alone scales the model (partpolygon.cpp)
		pp.nDrawLast = 0;
		pEffect->GetParticleParams(1).nCount = 0;	// no child process
	}
}

//////////////////////////////////////////////////////////////////////
// [NGP] Usage: local st = Game:NGPSetupHeatHaze(cfg)
//   cfg: geometry (the quad model), material (its container name),
//        shader (the template), enabled (0: every slot disabled),
//        shader_params = { <public name in lower case> = value, ... },
//        effects = { { name, count, size, size_var, size_speed, life,
//          fade_in, gravity, lift, spread, spawn_mul, delay, emit_life,
//          speed, focus, drag }, ... }
//   st:  ready = 1 when every slot was found, has the model and the shader
//        is the template, effects / missing / loaded = slot counts,
//        material / shader = names in the loaded model (lower case),
//        params = { name = value } read back from the template, params_set,
//        error = why not ready
int CScriptObjectGame::NGPSetupHeatHaze(IFunctionHandler *pH)
{
	_SmartScriptObject pCfg(m_pScriptSystem, true);
	if (pH->GetParamCount() < 1 || !pH->GetParam(1, *pCfg) || !m_p3DEngine)
		return pH->EndFunctionNull();

	_SmartScriptObject pRes(m_pScriptSystem);
	const char *sGeom = NULL;
	const char *sMtl = NULL;
	const char *sShader = NULL;
	pCfg->GetValue("geometry", sGeom);
	pCfg->GetValue("material", sMtl);
	pCfg->GetValue("shader", sShader);
	int nEnabled = 1;
	pCfg->GetValue("enabled", nEnabled);
	_SmartScriptObject pEffects(m_pScriptSystem, true);
	if (!sGeom || !sMtl || !sShader || !pCfg->GetValue("effects", *pEffects))
	{
		pRes->SetValue("error", "cfg lacks geometry, material, shader or effects");
		return pH->EndFunction(*pRes);
	}

	int nFound = 0, nMissing = 0, nLoaded = 0;
	IStatObj *pModel = NULL;
	// Count() counts every key (tinsert also sets "n"): walk 1, 2, ... to
	// the first index that is not there.
	for (int i = 1; ; i++)
	{
		_SmartScriptObject pE(m_pScriptSystem, true);
		if (!pEffects->GetAt(i, *pE))
			break;
		const char *sName = NULL;
		if (!pE->GetValue("name", sName) || !sName)
		{
			nMissing++;
			continue;
		}
		IParticleEffect *pEffect = m_p3DEngine->FindParticleEffect(sName);
		if (!pEffect)
		{
			nMissing++;
			continue;
		}
		nFound++;
		NGPSetupHazeEffect(pEffect, *pE, sGeom, nEnabled != 0);
		IStatObj *pObj = pEffect->GetParticleParams(0).pStatObj;
		if (pObj)
		{
			nLoaded++;
			if (!pModel)
				pModel = pObj;
		}
	}
	pRes->SetValue("effects", nFound);
	pRes->SetValue("missing", nMissing);
	pRes->SetValue("loaded", nLoaded);
	if (!pModel)
	{
		pRes->SetValue("error", nFound ? "the haze model did not load" : "no haze slot found (old Effects/*.prt?)");
		return pH->EndFunction(*pRes);
	}

	const char *sModelMtl = NULL;
	IShader *pTempl = NGPHazeTemplate(pModel, &sModelMtl);
	char szName[64];
	if (sModelMtl)
	{
		NGPLowerCopy(szName, sModelMtl, sizeof(szName));
		pRes->SetValue("material", szName);
	}
	if (!pTempl)
	{
		pRes->SetValue("error", "the haze model has no material shader");
		return pH->EndFunction(*pRes);
	}
	NGPLowerCopy(szName, pTempl->GetName(), sizeof(szName));
	pRes->SetValue("shader", szName);
	// The renderer's fallback for a template it cannot find, or a model of
	// another material, would draw another shader.
	if (stricmp(pTempl->GetName(), sShader) != 0 || !sModelMtl || stricmp(sModelMtl, sMtl) != 0)
	{
		pRes->SetValue("error", "the haze model has another material or shader");
		return pH->EndFunction(*pRes);
	}

	_SmartScriptObject pWant(m_pScriptSystem, true);
	bool bWant = pCfg->GetValue("shader_params", *pWant);
	_SmartScriptObject pGot(m_pScriptSystem);
	int nSet = 0;
	TArray<SShaderParam> &pub = pTempl->GetPublicParams();
	for (int i = 0; i < pub.Num(); i++)
	{
		SShaderParam &sp = pub[i];
		if (sp.m_Type != eType_FLOAT)
			continue;
		NGPLowerCopy(szName, sp.m_Name, sizeof(szName));
		float fVal = 0;
		if (bWant && pWant->GetValue(szName, fVal))
		{
			sp.m_Value.m_Float = fVal;
			nSet++;
		}
		pGot->SetValue(szName, sp.m_Value.m_Float);
	}
	pRes->SetValue("params", *pGot);
	pRes->SetValue("params_set", nSet);
	if (nMissing == 0 && nLoaded == nFound)
		pRes->SetValue("ready", 1);
	else
		pRes->SetValue("error", nMissing ? "some haze slots are missing" : "the haze model did not load for every slot");
	return pH->EndFunction(*pRes);
}

//////////////////////////////////////////////////////////////////////
// [NGP] Autotest: how much two screenshots (TGA files of Game:NGPScreenShot)
// differ inside a rectangle given in shares of the picture (0..1, from the
// top left). nil when a file cannot be read or the sizes differ.
// Usage: local d = Game:NGPCompareShots(a, b, x0, y0, x1, y1)
//   d: mean = mean absolute difference of the colour channels (0..255),
//      changed = share of the pixels with a channel off by more than 12,
//      greener = share of the pixels where green leads red and blue by more
//      than 40 in b and by 30 more than in a (the haze's debug tint; grass
//      leads by about 17, flames and smoke never lead, a blast's flash keeps
//      the lead: their flicker does not count), w, h = picture size
int CScriptObjectGame::NGPCompareShots(IFunctionHandler *pH)
{
	const char *sA = NULL;
	const char *sB = NULL;
	if (pH->GetParamCount() < 6 || !pH->GetParam(1, sA) || !pH->GetParam(2, sB) || !sA || !sB)
		return pH->EndFunctionNull();
	float r[4] = { 0, 0, 1, 1 };
	for (int k = 0; k < 4; k++)
		pH->GetParam(3 + k, r[k]);
	int wa = 0, ha = 0, wb = 0, hb = 0;
	unsigned char *pA = NGP_ReadTGA32(sA, &wa, &ha);
	unsigned char *pB = NGP_ReadTGA32(sB, &wb, &hb);
	if (!pA || !pB || wa != wb || ha != hb)
	{
		if (pA) NGP_FreeTGA32(pA);
		if (pB) NGP_FreeTGA32(pB);
		return pH->EndFunctionNull();
	}
	int x0 = (int)(r[0] * wa), y0 = (int)(r[1] * ha), x1 = (int)(r[2] * wa), y1 = (int)(r[3] * ha);
	x0 = max(0, min(wa, x0)); x1 = max(0, min(wa, x1));
	y0 = max(0, min(ha, y0)); y1 = max(0, min(ha, y1));
	double fSum = 0;
	int nChanged = 0, nGreener = 0, nPixels = 0;
	for (int y = y0; y < y1; y++)
	{
		const unsigned char *a = pA + (y * wa + x0) * 4;
		const unsigned char *b = pB + (y * wa + x0) * 4;
		for (int x = x0; x < x1; x++, a += 4, b += 4)
		{
			int dMax = 0;
			for (int c = 0; c < 3; c++)
			{
				int d = abs((int)a[c] - (int)b[c]);
				fSum += d;
				if (d > dMax)
					dMax = d;
			}
			if (dMax > 12)
				nChanged++;
			// BGRA: [0] blue, [1] green, [2] red
			int nLeadA = (int)a[1] - max((int)a[0], (int)a[2]);
			int nLeadB = (int)b[1] - max((int)b[0], (int)b[2]);
			if (nLeadB > 40 && nLeadB - nLeadA > 30)
				nGreener++;
			nPixels++;
		}
	}
	NGP_FreeTGA32(pA);
	NGP_FreeTGA32(pB);
	_SmartScriptObject pRes(m_pScriptSystem);
	pRes->SetValue("mean", nPixels ? (float)(fSum / (3.0 * nPixels)) : 0.0f);
	pRes->SetValue("changed", nPixels ? (float)nChanged / nPixels : 0.0f);
	pRes->SetValue("greener", nPixels ? (float)nGreener / nPixels : 0.0f);
	pRes->SetValue("w", wa);
	pRes->SetValue("h", ha);
	return pH->EndFunction(*pRes);
}
