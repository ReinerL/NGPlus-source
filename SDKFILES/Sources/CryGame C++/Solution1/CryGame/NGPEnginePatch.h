//////////////////////////////////////////////////////////////////////
// [NGP] Runtime fixes for bugs in the retail engine DLLs we cannot
// rebuild (only CryGame.dll is built from source). Each fix finds its
// code by signature and patches it in memory; without the exact code it
// does nothing. See Mods/FarCryNGPlus/specs/CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_ENGINE_PATCH_H
#define NGP_ENGINE_PATCH_H

// Cry3DEngine.dll CObjManager::IsBoxOccluded (terrain occlusion test of an
// object's box top): it clamps the box to the terrain and samples it on a
// grid, stepping dx / dy that it halves down to the wanted precision. A box
// wholly beyond one terrain edge clamps to zero width on that axis, the
// step is 0, and `for (x = min; x <= max; x += dx)` never ends -- the game
// hangs (an NGPlus tracer bullet past the map edge, 2026-10-12). The patch
// sends a step under 1 cm to the function's own single-point test.
// True when the patch is in place (now or already); pszInfo gets a line
// for the log.
bool NGP_PatchBoxOcclusionLoop(char *pszInfo, int nInfoSize);

// CryPhysics.dll CTriMesh::GetUnprojectionCandidates, the vertex case: it
// walks the triangles around a vertex (`do { ... } while (itri >= 0 &&
// itri != itri0 && ntris < pGTest->szprimbuf1 - 1)`) and fills pGTest's
// buffers, which PrepareForIntersectionTest sized by the mesh's largest
// vertex valency. It sets szprimbuf1 only when the buffer comes from the
// static pool g_IdxTriBuf[256]; when the pool cannot hold it (the same
// collision test already took the room) the buffer is `new`ed and
// szprimbuf1 is left as it was in the caller's stack (`geometry_under_test
// gtest[2]` in CGeometry::Intersect, never cleared). The loop then stops
// only when the walk closes or ends, and a walk that does neither (a mesh
// whose topology is not a closed fan around the vertex) writes past the
// buffers until the heap ends: 0xC0000005 at CryPhysics.dll+0x26A19, 4092
// iterations in (2026-11-11). The patch bounds the loop by the mesh's
// m_nMaxVertexValency (what the pool case stores in szprimbuf1) instead.
// True when the patch is in place (now or already); pszInfo gets a line
// for the log.
bool NGP_PatchPhysicsFanLimit(char *pszInfo, int nInfoSize);

// CryInput.dll CXKeyboard::SetupKeyNames fills the key-name table (the
// characters of every scan code, behind GetKeyName: typing in the UI and
// the console, the key names of the bindings) for the thread's keyboard
// layout. CryInput runs it once, at its init. This runs it again, on the
// calling thread (the game window's): after a layout switch
// (NGPKeyboardLayout.cpp). pKeyboard is IInput::GetIKeyboard(); the code
// does not use it. True when the function was found and has run; pszInfo
// gets a line for the log.
bool NGP_RefreshInputKeyNames(void *pKeyboard, char *pszInfo, int nInfoSize);

// True when NGP_RefreshInputKeyNames can run (the function was found).
bool NGP_InputKeyNamesFound();

// CryAnimation.dll character decals (the holes, blood and soot laid on a
// body; CRYGAME_DLL_SPEC section 113). Two numbers of the retail code that
// no cvar reaches:
//  - CryCharDecal::buildFrom gives a new decal a fade-in of
//    fSize / (0.04 + 0.02 * (rand() % 255) / 256) seconds, and
//    CryCharDecalManager draws it at 0.3 + 0.7 x its intensity of its size
//    and opacity. A bullet hole takes a second or two; a 0.4 m splat takes
//    ten, pale at first, its pattern sliding outward meanwhile.
//  - CryCharDecalManager::ReserveVertexBufferVertices erases decals picked
//    at random while a character's decals hold over 1536 vertices; one
//    splat over a big mutant's chest takes 400 of them.
// The two floats are read by that code alone and the limit is an immediate,
// so values are written, no code. NGP_PatchCharDecals finds them and
// changes nothing: true when found; pszInfo gets a line for the log.
bool NGP_PatchCharDecals(char *pszInfo, int nInfoSize);
// The speed decals built from now on grow at, m/s: a fade-in of the decal's
// size over fSpeed .. 1.5 fSpeed, as the engine's 0.04 .. 0.06, which
// fSpeed <= 0 puts back; at most 100 (the engine divides by the fade-in).
// False when the code was not found.
bool NGP_SetCharDecalGrowSpeed(float fSpeed);
// The decal vertices a character keeps before decals are erased: nVertices
// rounded up to a multiple of 256 (the engine's allocation step) within
// 1536 .. 8192 (the engine rewrites the decals' vertex buffer every
// frame); <= 0 puts the engine's 1536 back. Returns the limit in effect,
// 0 when the code was not found.
int NGP_SetCharDecalVertexLimit(int nVertices);

#endif // NGP_ENGINE_PATCH_H
