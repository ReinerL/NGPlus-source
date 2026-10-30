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

#endif // NGP_ENGINE_PATCH_H
