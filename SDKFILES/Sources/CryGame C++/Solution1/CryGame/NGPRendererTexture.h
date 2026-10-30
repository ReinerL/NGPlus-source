//////////////////////////////////////////////////////////////////////
// [NGP] Renderer textures without a Direct3D texture (CRYGAME_DLL_SPEC.md,
// section 34 "Textures made while the device could not make them").
//
// IRenderer::DownLoadToVideoMemory registers a texture id before it makes
// the Direct3D texture, and when that fails (after a Reset that failed even
// a managed texture cannot be made) the id stays with no Direct3D texture.
// IRenderer::UpdateTextureInVideoMemory reads through it unchecked: the
// menu's Bink video panel crashed so on 2026-10-18 19:22 at
// XRenderD3D9.dll+0x6A13C. Callers that update such a texture every frame
// ask here first and make it again.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_RENDERER_TEXTURE_H
#define NGP_RENDERER_TEXTURE_H

struct IRenderer;

// True when texture nTexId of the renderer has no Direct3D texture (the
// retail STexPic: m_Bind at +0x0C, m_RefTex.m_VidTex at +0x18). False when
// it has one, when the layout does not fit, or with NGP_TEXTURE_CHECK=0 in
// the environment (the old behaviour, for red runs).
bool NGP_RendererTextureLost(IRenderer *pRenderer, int nTexId);

// Logs that pszWho made texture nTexId again (bOk: it has a Direct3D
// texture now) and counts it.
void NGP_RendererTextureRemade(const char *pszWho, int nTexId, bool bOk);

// Lost textures found, textures made again (Game:NGPDeviceTest "stats").
void NGP_RendererTextureCounts(int *pnLost, int *pnRemade);

#endif // NGP_RENDERER_TEXTURE_H
