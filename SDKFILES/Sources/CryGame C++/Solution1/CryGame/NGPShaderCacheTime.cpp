//////////////////////////////////////////////////////////////////////
// [NGP] Compiled shader caches kept in step with their sources -- see
// NGPShaderCacheTime.h.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <string.h>
#include <io.h>
#include "NGPShaderCacheTime.h"

#define NGP_SHADER_HOUR 3600

static const char *NGP_SHADER_SOURCES = "Shaders/HWScripts/Declarations/";
static const char *NGP_SHADER_CACHE = "Shaders/Cache/";
static const char *NGP_SHADER_DIRS[] = { "CGPShaders", "CGVShaders" };
static const char *NGP_SHADER_EXTS[] = { "cgps", "cgvp" };

// The real (UTC) write time of a file in whole seconds since 1601; false
// when it cannot be read.
static bool NGP_ShaderFileSeconds(const char *sPath, __int64 &nSec)
{
	HANDLE h = CreateFileA(sPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	FILETIME ft;
	BOOL bOk = GetFileTime(h, NULL, NULL, &ft);
	CloseHandle(h);
	if (!bOk)
		return false;
	nSec = (((__int64)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000;
	return true;
}

static bool NGP_ShaderSetFileSeconds(const char *sPath, __int64 nSec)
{
	HANDLE h = CreateFileA(sPath, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	__int64 t = nSec * 10000000;
	FILETIME ft;
	ft.dwLowDateTime = (DWORD)t;
	ft.dwHighDateTime = (DWORD)(t >> 32);
	BOOL bOk = SetFileTime(h, NULL, NULL, &ft);
	CloseHandle(h);
	return bOk != 0;
}

// One cache file sName of directory sDir: 1 when its time was set, -1 when
// setting it did not make it read as its source (its old time put back),
// else 0. The program's name is the part before the first '$'.
static int NGP_ShaderCacheTimeFixOne(const char *sRoot, const char *sDir, const char *sName,
	NGP_ShaderPakTimeFn pfnPakTime, NGP_WindowModeLogFn pfnLog)
{
	char sProgram[256];
	const char *pDollar = strchr(sName, '$');
	if (!pDollar || pDollar - sName >= (int)sizeof(sProgram))
		return 0;
	memcpy(sProgram, sName, pDollar - sName);
	sProgram[pDollar - sName] = 0;

	char sSource[512];
	char sCache[512];
	char sCacheFile[512];
	_snprintf(sSource, sizeof(sSource), "%s%s/%s.crycg", NGP_SHADER_SOURCES, sDir, sProgram);
	sSource[sizeof(sSource) - 1] = 0;
	_snprintf(sCache, sizeof(sCache), "%s%s/%s", NGP_SHADER_CACHE, sDir, sName);
	sCache[sizeof(sCache) - 1] = 0;
	_snprintf(sCacheFile, sizeof(sCacheFile), "%s%s", sRoot, sCache);
	sCacheFile[sizeof(sCacheFile) - 1] = 0;

	// the renderer's comparison: the source's and the cache's CryPak times
	__int64 nSource = 0;
	__int64 nCache = 0;
	if (!pfnPakTime(sSource, nSource) || !pfnPakTime(sCache, nCache) || nSource == nCache)
		return 0;
	// written by the renderer from this source, in this season or the other
	__int64 nReal = 0;
	if (!NGP_ShaderFileSeconds(sCacheFile, nReal))
		return 0;
	__int64 nOff = nReal - nSource;
	if (nOff != 0 && nOff != NGP_SHADER_HOUR && nOff != -NGP_SHADER_HOUR)
		return 0;
	// the real time that reads as the source: the CRT's shift on this date undone
	__int64 nSet = nReal + (nSource - nCache);
	__int64 nAfter = 0;
	if (!NGP_ShaderSetFileSeconds(sCacheFile, nSet))
		return -1;
	if (!pfnPakTime(sCache, nAfter) || nAfter != nSource)
	{
		NGP_ShaderSetFileSeconds(sCacheFile, nReal);
		return -1;
	}
	if (pfnLog && strncmp(sName, "NGP", 3) == 0)
	{
		char sLine[640];
		_snprintf(sLine, sizeof(sLine), "[NGP] SHADERCACHE %s/%s: reads as its source now (its time moved %d s)",
			sDir, sName, (int)(nSet - nReal));
		sLine[sizeof(sLine) - 1] = 0;
		pfnLog(sLine);
	}
	return 1;
}

int NGP_ShaderCacheTimesFix(const char *sRoot, NGP_ShaderPakTimeFn pfnPakTime, NGP_WindowModeLogFn pfnLog)
{
	if (!sRoot)
		sRoot = "";
	if (!pfnPakTime)
		return 0;
	int nSet = 0;
	int nFailed = 0;
	int nSeen = 0;
	for (int d = 0; d < (int)(sizeof(NGP_SHADER_DIRS) / sizeof(NGP_SHADER_DIRS[0])); d++)
	{
		char sPattern[512];
		_snprintf(sPattern, sizeof(sPattern), "%s%s%s/*.%s", sRoot, NGP_SHADER_CACHE, NGP_SHADER_DIRS[d], NGP_SHADER_EXTS[d]);
		sPattern[sizeof(sPattern) - 1] = 0;
		struct _finddata_t fd;
		intptr_t h = _findfirst(sPattern, &fd);
		if (h == -1)
			continue;
		do
		{
			if (fd.attrib & _A_SUBDIR)
				continue;
			nSeen++;
			int r = NGP_ShaderCacheTimeFixOne(sRoot, NGP_SHADER_DIRS[d], fd.name, pfnPakTime, pfnLog);
			if (r > 0)
				nSet++;
			else if (r < 0)
				nFailed++;
		}
		while (_findnext(h, &fd) == 0);
		_findclose(h);
	}
	if (pfnLog && (nSet || nFailed))
	{
		char sLine[256];
		_snprintf(sLine, sizeof(sLine), "[NGP] SHADERCACHE %d of %d compiled shaders set to read as their sources, %d could not be",
			nSet, nSeen, nFailed);
		sLine[sizeof(sLine) - 1] = 0;
		pfnLog(sLine);
	}
	return nSet;
}
