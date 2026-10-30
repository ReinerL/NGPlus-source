//////////////////////////////////////////////////////////////////////
// [NGP] The render items of characters checked before the retail
// renderer's EF_ObjectChange (CRYGAME_DLL_SPEC.md, section 34).
//
// For a render item whose object carries a character instance,
// CD3D9Renderer::EF_ObjectChange takes the item's render element as a
// CREOcLeaf and walks its leaf buffer's materials to skin the character
// (XRenderD3D9.dll+0x2A323 reads m_pBuffer->m_pMats). On 2026-10-28, right
// after a Reset, an item there carried an element that was no live
// CREOcLeaf (its m_pBuffer read 0x3F100000, a float) and the game crashed.
// EF_PipeLine's call of EF_ObjectChange goes to a check: such an item is
// logged and skipped (EF_ObjectChange's false: the pipeline ignores it).
// NGP_RENDER_ITEM_CHECK=0 in the environment leaves the call alone.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_RENDER_ITEM_CHECK_H
#define NGP_RENDER_ITEM_CHECK_H

struct IRenderer;

// Once a frame (CXGame::Update, after the device watch's tick): arms once,
// when the device watch is armed (the retail D3D9 renderer).
void NGP_RenderItemCheckTick(IRenderer *pRenderer);

// ~CXGame, while the renderer exists: the call goes back to EF_ObjectChange.
void NGP_RenderItemCheckShutdown();

// 1: armed, 0: off (NGP_RENDER_ITEM_CHECK=0 or not found), -1: not tried.
int NGP_RenderItemCheckState();

// Render items skipped.
int NGP_RenderItemBad();

#endif // NGP_RENDER_ITEM_CHECK_H
