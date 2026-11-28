//////////////////////////////////////////////////////////////////////
// [NGP] The sky kept out of the renderer's object overflow
// (CRYGAME_DLL_SPEC.md section 130, VIEW_DISTANCE_SPEC.md "The sky lost").
//
// The retail renderer keeps at most MAX_REND_OBJECTS (4096) render objects a
// frame. CRenderer::EF_GetObject hands every object asked for past that the
// frame's temp object #1 -- the first one of the frame, the sky box's
// (C3DEngine::RenderSkyBox) -- and gives it m_VisId 1. Far vegetation fills
// the pool (a scenery or 3D vegetation multiple on a wooded view), and every
// object then asked for writes its matrix into the sky's (GetIdentityCCObject
// an identity): the sky box is drawn at the world origin and the frame shows
// the fog colour where the sky should be. Two byte patches in the overflow
// branch: the extra objects get an object of their own (a permanent object the
// renderer made at arming), and the frame's objects stop at 4095 so that slot
// 4095 of m_VisObjects is that object and the extra objects' m_VisId 4095 leads
// to it (m_VisId 0 met NULL in EF_Preprocess's water reflection: crash of
// 2026-11-25). The sky keeps its matrix. NGP_SKY_GUARD=0 in the environment leaves the
// renderer alone.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SKY_GUARD_H
#define NGP_SKY_GUARD_H

struct IRenderer;

// Once a frame (CXGame::Update): arms once.
void NGP_SkyGuardTick(IRenderer *pRenderer, void (*pfnLog)(const char *, ...));

// ~CXGame, while the renderer exists: the renderer's bytes back.
void NGP_SkyGuardShutdown();

// 1 armed, 0 off, -1 not tried.
int NGP_SkyGuardState();

#endif // NGP_SKY_GUARD_H
