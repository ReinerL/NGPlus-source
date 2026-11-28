//////////////////////////////////////////////////////////////////////
// [NGP] Sky probe (diagnosis of the sky lost under far vegetation,
// VIEW_DISTANCE_SPEC.md "The sky lost at x3"). Only with NGP_SKY_PROBE=1 in
// the environment: the retail CRESky's mfPrepare and mfDraw (vtable slots of
// a CRESky the renderer makes, EF_CreateRE(eDATA_Sky)) count their calls per
// render frame and recursion level; once a frame CryGame logs a frame whose
// main level drew no sky after frames that did ("[NGP] SKYPROBE ...").
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SKY_PROBE_H
#define NGP_SKY_PROBE_H

struct IRenderer;

// Once a frame (CXGame::Update): arms once when NGP_SKY_PROBE=1, then judges
// the frames rendered since the last call.
void NGP_SkyProbeTick(IRenderer *pRenderer, void (*pfnLog)(const char *, ...));

// ~CXGame, while the renderer exists: the vtable slots back.
void NGP_SkyProbeShutdown();

#endif // NGP_SKY_PROBE_H
