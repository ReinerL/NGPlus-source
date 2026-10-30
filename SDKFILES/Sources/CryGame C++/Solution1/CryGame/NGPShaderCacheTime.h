//////////////////////////////////////////////////////////////////////
// [NGP] Compiled shader caches kept in step with their sources across
// daylight saving time (CRYGAME_DLL_SPEC.md, section 72).
//
// The renderer keeps a compiled CG program in the game root's
// Shaders/Cache/CGPShaders|CGVShaders/<name>$<variant>.cgps|.cgvp and
// compiles it again (Bin32/fxc.exe, a pause of seconds) when the time
// CryPak gives for its source (Shaders/HWScripts/Declarations/<dir>/<name>
// .crycg: the mod's file, else the entry in FCData/Shaders.pak) differs
// from the time CryPak gives for the cache (D3DCGPShader.cpp /
// D3DCGVProgram.cpp mfActivate); the writer then sets the cache's real
// time to the source's CryPak time. CryPak reads a loose file's time with
// the VC 7.1 CRT's _fstat64 (CryPak.cpp GetModificationTime), which takes
// the file's UTC time to local time with today's bias and back with the
// bias of the file's date: an hour off whenever daylight saving differs
// between the two (checked with the toolkit's _fstat64, 2026-10-26). A pak
// entry's time takes no such shift (ZipDirStructures.cpp, its month one
// off). So in a season of the other daylight saving state than a cache's
// date, the source and the cache never read alike: the mod's programs
// (their caches an hour before their sources) and 883 of 959 vanilla
// programs (caches of 2004-10-16, the pak's dates + a month) were compiled
// again at every load of a shader that uses them -- a smoke grenade's soft
// cover object, loaded with each grenade, stood the game for 3.7 s.
//
// At boot, once the mod is added to CryPak and before a level loads, each
// ASCII cache whose CryPak time differs from its source's, and whose real
// time is the source's CryPak time or an hour off it (the renderer wrote it
// from this source in either season), gets the real time that reads as the
// source's: its real time + (source - cache), the shift the CRT puts on
// that date. The new reading is checked, and the old time put back when it
// does not match. A cache from an edited source (not exactly 0 or an hour
// off to the second) is left for the renderer to compile again.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SHADER_CACHE_TIME_H
#define NGP_SHADER_CACHE_TIME_H

#include "NGPWindowMode.h"

// The time CryPak gives for game path sPath (the mod's file first, a pak's
// entry, a loose file), in whole seconds since 1601: the renderer's
// FOpen + GetModificationTime. false when CryPak has no such file.
typedef bool (*NGP_ShaderPakTimeFn)(const char *sPath, __int64 &nSec);

// From CXGame::Init, after the mod is set (not on a dedicated server).
// sRoot: the game root the cache files are found and set in ("" for the
// working directory). Logs a summary line "[NGP] SHADERCACHE ..." and one
// line per cache of the mod's (NGP*) it sets. Returns how many it set.
int NGP_ShaderCacheTimesFix(const char *sRoot, NGP_ShaderPakTimeFn pfnPakTime, NGP_WindowModeLogFn pfnLog);

#endif // NGP_SHADER_CACHE_TIME_H
