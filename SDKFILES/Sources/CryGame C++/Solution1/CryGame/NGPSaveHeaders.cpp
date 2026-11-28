//////////////////////////////////////////////////////////////////////
// [NGP] The headers of savegames for Game:GetSaveGameList. See
// NGPSaveHeaders.h and CRYGAME_DLL_SPEC.md section 115.
//
// A savegame is CrySystem's compressed file (CompressedFile.cpp in the SDK):
// one gzip member (gzdopen "wb9") holding the stream's bit length (4 bytes),
// then the stream: SAVEMAGIC, the version, the level, the mission, the hour,
// minute, second, day, month (a byte each) and the year (2 bytes), then the
// level's state. The header needs the first ~100 bytes of the stream; the
// whole file inflates to about a megabyte.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include "Game.h"
#include "NGPInflate.h"
#include "NGPSaveHeaders.h"

#define NGP_SAVEHDR_PREFIX   4096		// bytes of the file's content inflated for the header
#define NGP_SAVEHDR_FIRST    16384		// bytes of the file read first (the prefix needs ~2 KB)
#define NGP_SAVEHDR_MAX_BITS 0x80000000u	// 256 MB in bits: a bit length past this is no savegame

struct SNGPSaveCacheEntry
{
	__int64 nSize;
	__time64_t tWrite;
	SNGPSaveHeader hdr;
};

typedef std::map<string, SNGPSaveCacheEntry> TNGPSaveCache;

static TNGPSaveCache s_mapNGPSaveHeaders;	// full path -> what its file held at nSize / tWrite
static int s_nNGPSavePrefix = 0;
static int s_nNGPSaveWhole = 0;
static int s_nNGPSaveCached = 0;

// The fields after the magic and the version, as the vanilla list read them.
static bool NGP_ReadSaveFields(CStream &stm, SNGPSaveHeader &hdr)
{
	unsigned char bHour = 0, bMinute = 0, bSecond = 0, bDay = 0, bMonth = 0;
	unsigned short wYear = 0;
	bool bOk = stm.Read(hdr.sLevel);
	bOk = stm.Read(hdr.sMission) && bOk;
	bOk = stm.Read(bHour) && bOk;
	bOk = stm.Read(bMinute) && bOk;
	bOk = stm.Read(bSecond) && bOk;
	bOk = stm.Read(bDay) && bOk;
	bOk = stm.Read(bMonth) && bOk;
	bOk = stm.Read(wYear) && bOk;
	hdr.iHour = (int)bHour;
	hdr.iMinute = (int)bMinute;
	hdr.iSecond = (int)bSecond;
	hdr.iDay = (int)bDay;
	hdr.iMonth = (int)bMonth;
	hdr.iYear = (int)wYear;
	return bOk;
}

// The header from the first bytes of the file. false: they did not give it
// (no gzip file, broken, a field past the prefix): the caller reads the
// whole file the vanilla way, which decides.
static bool NGP_ReadSaveHeaderPrefix(const char *szPath, SNGPSaveHeader &hdr)
{
	FILE *f = fopen(szPath, "rb");
	if (!f)
		return false;
	std::string sIn;
	sIn.resize(NGP_SAVEHDR_FIRST);
	size_t nIn = fread(&sIn[0], 1, sIn.size(), f);
	sIn.resize(nIn);
	std::string sOut;
	int r = NGP_GzipPrefix((const unsigned char *)sIn.data(), (unsigned)sIn.size(), NGP_SAVEHDR_PREFIX, sOut);
	if (r == 0 && nIn == NGP_SAVEHDR_FIRST)
	{
		// the start did not hold the prefix: the rest of the file
		char aBuf[16384];
		size_t n;
		while ((n = fread(aBuf, 1, sizeof(aBuf), f)) > 0)
			sIn.append(aBuf, n);
		r = NGP_GzipPrefix((const unsigned char *)sIn.data(), (unsigned)sIn.size(), NGP_SAVEHDR_PREFIX, sOut);
	}
	fclose(f);
	if (r != 1 || sOut.size() < 8)
		return false;

	unsigned int nBits = 0;
	memcpy(&nBits, sOut.data(), sizeof(nBits));
	if (nBits == 0 || nBits > NGP_SAVEHDR_MAX_BITS)
		return false;
	std::vector<BYTE> aStream(sOut.begin() + sizeof(nBits), sOut.end());
	size_t nBytes = aStream.size();
	CStream stm(nBytes, &aStream[0]);
	size_t nUse = nBytes * 8;
	if ((size_t)nBits < nUse)
		nUse = (size_t)nBits;
	stm.SetSize(nUse);

	string szMagic;
	int iVersion = 0;
	if (!stm.Read(szMagic) || !stm.Read(iVersion))
		return false;
	if (szMagic != SAVEMAGIC)
	{
		hdr.iStatus = NGP_SAVEHDR_WRONG;
		return true;
	}
	if (!NGP_ReadSaveFields(stm, hdr))
		return false;
	hdr.iStatus = NGP_SAVEHDR_OK;
	return true;
}

// The vanilla read: the whole file inflated by CrySystem.
static void NGP_ReadSaveHeaderWhole(ISystem *pSystem, const char *szPath, SNGPSaveHeader &hdr)
{
	CDefaultStreamAllocator sa;
	CStream stm(300, &sa);

	int bitslen = pSystem->GetCompressedFileSize((char *)szPath);
	if (!bitslen)
	{
		hdr.iStatus = NGP_SAVEHDR_EMPTY;
		return;
	}
	stm.Resize(bitslen);
	int bitsread = pSystem->ReadCompressedFile((char *)szPath, stm.GetPtr(), stm.GetAllocatedSize());
	if (!bitsread)
	{
		hdr.iStatus = NGP_SAVEHDR_UNREADABLE;
		return;
	}
	stm.SetSize(bitsread);

	string szMagic;
	int iVersion;
	stm.Read(szMagic);
	stm.Read(iVersion);
	if (szMagic != SAVEMAGIC)
	{
		hdr.iStatus = NGP_SAVEHDR_WRONG;
		return;
	}
	NGP_ReadSaveFields(stm, hdr);
	hdr.iStatus = NGP_SAVEHDR_OK;
}

void NGP_GetSaveHeader(ISystem *pSystem, const char *szPath, __int64 nSize, __time64_t tWrite,
					   SNGPSaveHeader &hdr, bool &bRead)
{
	string sKey = szPath;
	TNGPSaveCache::iterator it = s_mapNGPSaveHeaders.find(sKey);
	if (it != s_mapNGPSaveHeaders.end() && it->second.nSize == nSize && it->second.tWrite == tWrite)
	{
		hdr = it->second.hdr;
		bRead = false;
		s_nNGPSaveCached++;
		return;
	}

	SNGPSaveHeader h;
	h.iStatus = NGP_SAVEHDR_UNREADABLE;
	h.iHour = h.iMinute = h.iSecond = h.iDay = h.iMonth = h.iYear = 0;
	if (NGP_ReadSaveHeaderPrefix(szPath, h))
		s_nNGPSavePrefix++;
	else
	{
		h.iStatus = NGP_SAVEHDR_UNREADABLE;
		h.sLevel = "";
		h.sMission = "";
		NGP_ReadSaveHeaderWhole(pSystem, szPath, h);
		s_nNGPSaveWhole++;
	}

	SNGPSaveCacheEntry e;
	e.nSize = nSize;
	e.tWrite = tWrite;
	e.hdr = h;
	s_mapNGPSaveHeaders[sKey] = e;
	hdr = h;
	bRead = true;
}

void NGP_GetSaveHeaderStats(int &nPrefix, int &nWhole, int &nCached)
{
	nPrefix = s_nNGPSavePrefix;
	nWhole = s_nNGPSaveWhole;
	nCached = s_nNGPSaveCached;
}
