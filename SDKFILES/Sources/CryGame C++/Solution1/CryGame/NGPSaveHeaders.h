//////////////////////////////////////////////////////////////////////
// [NGP] The headers of savegames for Game:GetSaveGameList (CRYGAME_DLL_SPEC.md
// section 115).
//
// The vanilla list inflated every .sav whole (CrySystem ReadCompressedFile:
// about 5 ms a save) to read the five fields at its start, on every call:
// with 151 saves a call took 0.7 s, and the menus call it on every return to
// the main menu (the Continue entry), on the Load and Profiles pages and for
// the menu clip. Now a header comes from a cache while its file is
// unchanged (same size and write time in the directory listing the list
// makes anyway), else from the first bytes of the file (NGP_GzipPrefix,
// NGPInflate.h); a file whose start does not decode is read whole as before.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_SAVE_HEADERS_H
#define NGP_SAVE_HEADERS_H

#include <stdio.h>
#include <time.h>

struct ISystem;

enum ENGPSaveHeaderStatus
{
	NGP_SAVEHDR_OK = 0,			// a savegame: the fields below are set
	NGP_SAVEHDR_WRONG,			// not a savegame (wrong magic)
	NGP_SAVEHDR_UNREADABLE,		// CrySystem could not read it
	NGP_SAVEHDR_EMPTY			// zero length
};

struct SNGPSaveHeader
{
	int iStatus;				// ENGPSaveHeaderStatus
	string sLevel;
	string sMission;
	int iHour, iMinute, iSecond, iDay, iMonth, iYear;
};

// The header of savegame szPath, whose directory entry has nSize bytes and
// the write time tWrite: from the cache while both are unchanged, else read.
// bRead says it was read now (the caller logs only those).
void NGP_GetSaveHeader(ISystem *pSystem, const char *szPath, __int64 nSize, __time64_t tWrite,
					   SNGPSaveHeader &hdr, bool &bRead);

// Reads and counts for the menu frame recorder's probe (Game:NGPSaveHeaderStats):
// headers read from the start of a file, read whole, taken from the cache.
void NGP_GetSaveHeaderStats(int &nPrefix, int &nWhole, int &nCached);

#endif // NGP_SAVE_HEADERS_H
