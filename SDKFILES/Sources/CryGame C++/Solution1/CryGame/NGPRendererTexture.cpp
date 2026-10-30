//////////////////////////////////////////////////////////////////////
// [NGP] Renderer textures without a Direct3D texture. See
// NGPRendererTexture.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "NGPRendererTexture.h"

void NGP_WatchLog(const char *pszFmt, ...);  // NGPDeviceWatchUtil.cpp: "[NGP] D3DWATCH ..."

static int s_nCheck = -1;  // -1: not decided yet
static int s_nLost = 0;     // textures found lost (the same one again not counted)
static int s_nLastLost = 0; // the id last counted
static int s_nRemade = 0;

// Only the retail D3D9 renderer: its STexPic holds the Direct3D texture at
// +0x18. The OpenGL renderer shares the struct but leaves that field NULL
// for its 2D textures, so every texture there would read as lost.
static bool NGP_TextureCheckOn()
{
	if (s_nCheck < 0)
	{
		char sz[8];
		DWORD n = GetEnvironmentVariableA("NGP_TEXTURE_CHECK", sz, sizeof(sz));
		if (n && n < sizeof(sz) && sz[0] == '0')
		{
			s_nCheck = 0;
			NGP_WatchLog("renderer texture check off (NGP_TEXTURE_CHECK=0)");
		}
		else
			s_nCheck = GetModuleHandleA("XRenderD3D9.dll") ? 1 : 0;
	}
	return s_nCheck != 0;
}

// 1 the texture has a Direct3D texture, 0 none, -1 not known (no such
// texture, the layout does not fit, a fault reading it). The retail STexPic
// (XRenderD3D9.dll): m_Bind, the id, at +0x0C (the texture loop of
// InvalidateDeviceObjects), m_RefTex.m_VidTex at +0x18
// (UpdateTextureInVideoMemory: mov eax,[eax+18h] / mov ecx,[eax]). No C++
// objects here: the whole lookup runs under __try.
static int NGP_TextureState(IRenderer *pRenderer, int nTexId, int *pnW, int *pnH)
{
	__try
	{
		ITexPic *pTex = pRenderer->EF_GetTextureByID(nTexId);
		if (!pTex || pTex->GetTextureID() != nTexId)
			return -1;
		const char *p = (const char *)pTex;
		if (*(const int *)(p + 0x0C) != nTexId)
			return -1;
		// unloaded by texture streaming (r_TexturesStreaming): the renderer's
		// SetTexture loads it again, not lost
		if (pTex->GetFlags2() & FT2_WASUNLOADED)
			return 1;
		*pnW = pTex->GetWidth();
		*pnH = pTex->GetHeight();
		return *(void *const *)(p + 0x18) ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return -1;
	}
}

bool NGP_RendererTextureLost(IRenderer *pRenderer, int nTexId)
{
	if (!pRenderer || nTexId <= 0 || !NGP_TextureCheckOn())
		return false;
	int nW = 0, nH = 0;
	if (NGP_TextureState(pRenderer, nTexId, &nW, &nH) != 0)
		return false;
	if (nTexId != s_nLastLost)
	{
		s_nLastLost = nTexId;
		if (++s_nLost <= 10 || (s_nLost % 100) == 0)
			NGP_WatchLog("renderer texture %d (%dx%d) has no Direct3D texture: made while the device could not make one "
				"(%d found)", nTexId, nW, nH, s_nLost);
	}
	return true;
}

void NGP_RendererTextureRemade(const char *pszWho, int nTexId, bool bOk)
{
	if (bOk)
		s_nRemade++;
	NGP_WatchLog("%s: texture made again as %d: %s", pszWho, nTexId,
		bOk ? "it has a Direct3D texture now" : "still none, the frames wait");
}

void NGP_RendererTextureCounts(int *pnLost, int *pnRemade)
{
	*pnLost = s_nLost;
	*pnRemade = s_nRemade;
}
