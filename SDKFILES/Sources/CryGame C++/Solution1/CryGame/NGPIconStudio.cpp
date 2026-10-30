//////////////////////////////////////////////////////////////////////
// [NGP] Pickup icon studio. See NGPIconStudio.h and
// Mods/FarCryNGPlus/specs/PICKUP_ICONS_SPEC.md.
//
// Mirrors CUIStatic::Draw (the multiplayer player-model preview), which
// draws a model from inside the UI pass: own viewport and camera, depth
// cleared, dynamic lights, EF_StartEf / EF_EndEf3D. It calls only engine
// methods that CryGame already calls elsewhere, so the SDK headers' vtable
// slot of each one is proven against the retail engine.
//
// A .cga model (the mounted and vehicle guns, which the game loads with
// LoadCharacter) is drawn as a character instance, the way CUIStatic draws
// its model: ICryCharManager::MakeCharacter, ResetAnimations (the rest pose
// the game shows: LoadCharacter + ResetAnimation), Update, Draw; its box is
// ICryCharInstance::GetBBox (called on MakeCharacter results in Flock.cpp
// and BugsFlock.cpp).
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <I3DEngine.h>
#include <IStatObj.h>
#include <ICryPak.h>
#include <ICryAnimation.h>
#include "NGPIconStudio.h"

struct SNGPStudioLight
{
	float fPos[3];		// model radii from the model centre, camera axes
	float fColor[3];
	float fRadius;		// model radii; 0 = off
	float fSpec;		// specular colour = colour * fSpec
};

static float g_fNGPStudioFovDeg = 15.0f;
static float g_fNGPStudioAmbient[3] = { 0.3f, 0.3f, 0.3f };
static SNGPStudioLight g_NGPStudioLights[NGP_STUDIO_LIGHTS];	// static storage: all off

// Path -> loaded model; NULL for a path whose file does not exist.
typedef std::map<string, IStatObj *> NGPStudioCache;
static NGPStudioCache g_NGPStudioCache;
// Path -> character instance of a .cga model; NULL when it did not load.
typedef std::map<string, ICryCharInstance *> NGPStudioCharCache;
static NGPStudioCharCache g_NGPStudioCharCache;

void NGP_IconStudioSetup(float fFovDeg, float fAmbR, float fAmbG, float fAmbB)
{
	if (fFovDeg > 1.0f && fFovDeg < 120.0f)
		g_fNGPStudioFovDeg = fFovDeg;
	g_fNGPStudioAmbient[0] = fAmbR;
	g_fNGPStudioAmbient[1] = fAmbG;
	g_fNGPStudioAmbient[2] = fAmbB;
}

bool NGP_IconStudioSetLight(int i, float x, float y, float z, float r, float g, float b, float fRadius, float fSpec)
{
	if (i < 0 || i >= NGP_STUDIO_LIGHTS)
		return false;
	SNGPStudioLight &l = g_NGPStudioLights[i];
	l.fPos[0] = x;
	l.fPos[1] = y;
	l.fPos[2] = z;
	l.fColor[0] = r;
	l.fColor[1] = g;
	l.fColor[2] = b;
	l.fRadius = fRadius;
	l.fSpec = fSpec;
	return true;
}

static IStatObj *NGP_StudioModel(ISystem *pSystem, const char *pszModel)
{
	NGPStudioCache::iterator it = g_NGPStudioCache.find(pszModel);
	if (it != g_NGPStudioCache.end())
		return it->second;
	// MakeObject returns the engine's default object for a missing file, so
	// the file is checked first.
	IStatObj *pObj = NULL;
	ICryPak *pPak = pSystem->GetIPak();
	FILE *f = pPak ? pPak->FOpen(pszModel, "rb") : NULL;
	if (f)
	{
		pPak->FClose(f);
		pObj = pSystem->GetI3DEngine()->MakeObject(pszModel);
	}
	g_NGPStudioCache[pszModel] = pObj;
	return pObj;
}

// True for a path that ends in ".cga" (any case).
static bool NGP_StudioIsCga(const char *pszModel)
{
	size_t n = strlen(pszModel);
	return n > 4 && stricmp(pszModel + n - 4, ".cga") == 0;
}

// Character instance of a .cga model in its rest pose, cached by path.
static ICryCharInstance *NGP_StudioChar(ISystem *pSystem, const char *pszModel)
{
	NGPStudioCharCache::iterator it = g_NGPStudioCharCache.find(pszModel);
	if (it != g_NGPStudioCharCache.end())
		return it->second;
	ICryCharInstance *pChar = NULL;
	ICryPak *pPak = pSystem->GetIPak();
	FILE *f = pPak ? pPak->FOpen(pszModel, "rb") : NULL;
	ICryCharManager *pAnim = pSystem->GetIAnimationSystem();
	if (f)
	{
		pPak->FClose(f);
		if (pAnim)
			pChar = pAnim->MakeCharacter(pszModel);
		if (pChar)
		{
			pChar->ResetAnimations();
			pChar->Update();
		}
	}
	g_NGPStudioCharCache[pszModel] = pChar;
	return pChar;
}

// Smallest camera distance from the box centre at which every box corner is
// inside the frustum: a corner at depth (dist + z) along the view needs
// |x| <= (dist + z) * tanH and |y| <= (dist + z) * tanV.
static float NGP_StudioFitDistance(const Vec3 &vMin, const Vec3 &vMax, const Vec3 &vCenter,
	const Vec3 &vRight, const Vec3 &vUp, const Vec3 &vFwd, float fTanH, float fTanV)
{
	float fDist = 0.0f;
	for (int i = 0; i < 8; i++)
	{
		Vec3 vCorner((i & 1) ? vMax.x : vMin.x, (i & 2) ? vMax.y : vMin.y, (i & 4) ? vMax.z : vMin.z);
		Vec3 d = vCorner - vCenter;
		float fz = d | vFwd;
		float fNeed = fabsf(d | vRight) / fTanH - fz;
		if (fNeed > fDist)
			fDist = fNeed;
		fNeed = fabsf(d | vUp) / fTanV - fz;
		if (fNeed > fDist)
			fDist = fNeed;
	}
	return fDist;
}

bool NGP_IconStudioDraw(ISystem *pSystem, const char *pszModel, int x, int y, int w, int h,
	int nBg, float fYaw, float fElev, float fZoom)
{
	IRenderer *pRenderer = pSystem ? pSystem->GetIRenderer() : NULL;
	if (!pRenderer || !pszModel || !pszModel[0] || x < 0 || y < 0 || w <= 0 || h <= 0
		|| x + w > pRenderer->GetWidth() || y + h > pRenderer->GetHeight())
		return false;
	IStatObj *pObj = NULL;
	ICryCharInstance *pChar = NULL;
	Vec3 vMin, vMax;
	if (NGP_StudioIsCga(pszModel))
	{
		pChar = NGP_StudioChar(pSystem, pszModel);
		if (!pChar)
			return false;
		pChar->Update();
		pChar->GetBBox(vMin, vMax);
	}
	else
	{
		pObj = NGP_StudioModel(pSystem, pszModel);
		if (!pObj)
			return false;
		vMin = pObj->GetBoxMin();
		vMax = pObj->GetBoxMax();
	}
	if (fZoom <= 0.0f)
		fZoom = 1.0f;

	Vec3 vCenter = (vMin + vMax) * 0.5f;
	float fRadius = GetLength(vMax - vMin) * 0.5f;
	if (fRadius < 0.01f)
		fRadius = 0.01f;

	// View direction of the game angles (pitch, roll, yaw); a positive pitch
	// looks down (Cry_Camera.h ConvertToRadAngles), so the elevation is the pitch.
	Vec3 vFwd = GetNormalized(ConvertToRadAngles(Ang3(fElev, 0.0f, fYaw)));
	Vec3 vRight = GetNormalized(vFwd.Cross(Vec3(0.0f, 0.0f, 1.0f)));
	Vec3 vUp = vRight.Cross(vFwd);

	// The retail renderer's vertical FOV is the camera FOV times h / w.
	float fFovV = DEG2RAD(g_fNGPStudioFovDeg);
	float fTanV = tanf(fFovV * 0.5f);
	float fTanH = fTanV * (float)w / (float)h;
	float fDist = NGP_StudioFitDistance(vMin, vMax, vCenter, vRight, vUp, vFwd, fTanH, fTanV) / fZoom;
	float fZMin = fDist - fRadius * 1.5f;
	if (fZMin < 0.02f)
		fZMin = 0.02f;

	int iVX, iVY, iVW, iVH;
	pRenderer->GetViewport(&iVX, &iVY, &iVW, &iVH);
	pRenderer->SetViewport(x, y, w, h);
	float fBg = nBg ? 1.0f : 0.0f;
	pRenderer->ClearColorBuffer(Vec3(fBg, fBg, fBg));
	pRenderer->ClearDepthBuffer();
	pRenderer->SetState(GS_NODEPTHTEST);

	CCamera cam;
	cam.Init(w, h, fFovV * (float)w / (float)h, fDist + fRadius * 2.0f + 1.0f, 0.0f, fZMin);
	cam.SetPos(vCenter - vFwd * fDist);
	cam.SetAngle(Vec3(fElev, 0.0f, fYaw));
	cam.Update();
	pRenderer->SetCamera(cam);

	SRendParams rp;
	rp.vAmbientColor = Vec3(g_fNGPStudioAmbient[0], g_fNGPStudioAmbient[1], g_fNGPStudioAmbient[2]);
	rp.nDLightMask = 0;

	CDLight aLights[NGP_STUDIO_LIGHTS];		// must live until EF_EndEf3D
	pRenderer->EF_StartEf();
	pRenderer->EF_ClearLightsList();
	for (int i = 0; i < NGP_STUDIO_LIGHTS; i++)
	{
		const SNGPStudioLight &l = g_NGPStudioLights[i];
		if (l.fRadius <= 0.0f)
			continue;
		CDLight &dl = aLights[i];
		memset(&dl, 0, sizeof(CDLight));
		dl.m_Color = CFColor(l.fColor[0], l.fColor[1], l.fColor[2]);
		dl.m_SpecColor = CFColor(l.fColor[0] * l.fSpec, l.fColor[1] * l.fSpec, l.fColor[2] * l.fSpec);
		dl.m_Flags = DLF_POINT;
		dl.m_fRadius = l.fRadius * fRadius;
		dl.m_fStartRadius = 0.0f;
		dl.m_fEndRadius = dl.m_fRadius;
		dl.m_Origin = vCenter + (vRight * l.fPos[0] + vFwd * l.fPos[1] + vUp * l.fPos[2]) * fRadius;
		pRenderer->EF_ADDDlight(&dl);
		pRenderer->EF_UpdateDLight(&dl);
		rp.nDLightMask |= 1 << dl.m_Id;
	}
	if (pChar)
		pChar->Draw(rp, Vec3(zero));
	else
		pObj->Render(rp, Vec3(zero), 0);
	pRenderer->EF_EndEf3D(SHDF_SORT);

	pRenderer->SetViewport(iVX, iVY, iVW, iVH);
	return true;
}

void NGP_IconStudioRelease(ISystem *pSystem)
{
	I3DEngine *p3D = pSystem ? pSystem->GetI3DEngine() : NULL;
	for (NGPStudioCache::iterator it = g_NGPStudioCache.begin(); it != g_NGPStudioCache.end(); ++it)
	{
		if (it->second && p3D)
			p3D->ReleaseObject(it->second);
	}
	g_NGPStudioCache.clear();
	ICryCharManager *pAnim = pSystem ? pSystem->GetIAnimationSystem() : NULL;
	for (NGPStudioCharCache::iterator ic = g_NGPStudioCharCache.begin(); ic != g_NGPStudioCharCache.end(); ++ic)
	{
		if (ic->second && pAnim)
			pAnim->RemoveCharacter(ic->second);
	}
	g_NGPStudioCharCache.clear();
}
