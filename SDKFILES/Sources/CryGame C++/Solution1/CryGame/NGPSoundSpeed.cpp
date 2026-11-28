//////////////////////////////////////////////////////////////////////
// [NGP] Sound speed -- see NGPSoundSpeed.h and CRYGAME_DLL_SPEC.md
// section 49.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "NGPSoundSpeed.h"
#include "NGPSoundOcclusion.h"
#include "NGPRoomReverb.h"

// crysound.dll (FMOD 3.61 with the CS_ prefix, F_API = __stdcall). The
// sample, stream and DSP unit types are opaque here.
typedef int (__stdcall *NGPFnPlaySoundEx)(int nChannel, void *pSample, void *pDsp, signed char bPaused);
typedef int (__stdcall *NGPFnStreamPlayEx)(int nChannel, void *pStream, void *pDsp, signed char bPaused);
typedef int (__stdcall *NGPFnStreamPlay)(int nChannel, void *pStream);
typedef signed char (__stdcall *NGPFnSetFrequency)(int nChannel, int nFreq);
typedef int (__stdcall *NGPFnGetFrequency)(int nChannel);
typedef void *(__stdcall *NGPFnGetCurrentSample)(int nChannel);
typedef int (__stdcall *NGPFnGetMaxChannels)();

// An FMOD 3 channel handle is the channel index in the low 12 bits and a
// reuse count above; one slot per index.
#define NGP_SND_SLOTS     4096
#define NGP_SND_FREQ_MIN  100       // FMOD's range (CS_SetFrequency)
#define NGP_SND_FREQ_MAX  705600
#define NGP_SND_FACTOR_MIN 0.05f

struct NGPSndSlot
{
	bool bUsed;
	int nHandle;        // the handle the channel was started with
	int nOwn;           // its own frequency: the last one CrySound set, else FMOD's at the start
	void *pSample;      // what it plays (a stream's sample for a stream)
	int nKind;          // NGP_SND_SLOWED / KEPT / MUSIC
};

static NGPSndSlot s_aSlots[NGP_SND_SLOTS];
static CRITICAL_SECTION s_csSlots;
static bool s_bCSReady = false;
static bool s_bInstalled = false;
static float s_fFactor = 1.0f;
static bool s_bKeepNext = false;
static int s_aLast[3] = { -1, -1, -1 };
static int s_nLastAny = -1;

// crysound.dll's own functions
static NGPFnPlaySoundEx s_pfnPlaySoundEx = NULL;
static NGPFnStreamPlayEx s_pfnStreamPlayEx = NULL;
static NGPFnStreamPlay s_pfnStreamPlay = NULL;
static NGPFnSetFrequency s_pfnSetFrequency = NULL;
static NGPFnGetFrequency s_pfnGetFrequency = NULL;
static NGPFnGetCurrentSample s_pfnGetCurrentSample = NULL;

// The import slots of CrySoundSystem.dll pointed at the hooks.
struct NGPSndImport
{
	const char *pszName;    // crysound.dll's export
	void *pHook;
	void **ppReal;          // where crysound.dll's function is kept
	void **pSlot;           // the import slot (NULL: not found)
};

static HMODULE s_hSoundSystem = NULL;

// The frequency a channel of `nKind` with its own frequency `nOwn` plays at.
static int NGP_SndFreq(int nOwn, int nKind)
{
	if (nKind != NGP_SND_SLOWED || s_fFactor >= 0.999f)
		return nOwn;
	int nFreq = (int)((float)nOwn * s_fFactor + 0.5f);
	if (nFreq < NGP_SND_FREQ_MIN)
		nFreq = NGP_SND_FREQ_MIN;
	if (nFreq > NGP_SND_FREQ_MAX)
		nFreq = NGP_SND_FREQ_MAX;
	return nFreq;
}

// A channel has just started (paused: CrySound unpauses it after setting it
// up): its slot, the frequency FMOD gave it as its own, and slowed now
// when it is to be.
static void NGP_SndStarted(int nHandle, int nKind)
{
	if (nHandle < 0)
		return;
	EnterCriticalSection(&s_csSlots);
	NGPSndSlot &s = s_aSlots[nHandle & (NGP_SND_SLOTS - 1)];
	s.bUsed = true;
	s.nHandle = nHandle;
	s.nKind = nKind;
	s.pSample = s_pfnGetCurrentSample(nHandle);
	s.nOwn = s_pfnGetFrequency(nHandle);
	s_aLast[nKind] = nHandle;
	s_nLastAny = nHandle;
	if (s.nOwn > 0 && NGP_SndFreq(s.nOwn, nKind) != s.nOwn)
		s_pfnSetFrequency(nHandle, NGP_SndFreq(s.nOwn, nKind));
	LeaveCriticalSection(&s_csSlots);
}

static int __stdcall NGP_HookPlaySoundEx(int nChannel, void *pSample, void *pDsp, signed char bPaused)
{
	// [NGP] section 123: a sound heard through walls plays its muffled twin
	int nLevel = 0;
	void *pPlay = NGP_SoundOcclusionPick(pSample, &nLevel);
	int nHandle = s_pfnPlaySoundEx(nChannel, pPlay, pDsp, bPaused);
	NGP_SoundOcclusionStarted(nHandle, pSample, pPlay, nLevel);
	// [NGP] section 126: the room reverb follows the voice for its send
	NGP_RoomReverbStarted(nHandle, pSample, pPlay, NGP_SoundOcclusionPlaying());
	NGP_SndStarted(nHandle, s_bKeepNext ? NGP_SND_KEPT : NGP_SND_SLOWED);
	return nHandle;
}

static int __stdcall NGP_HookStreamPlayEx(int nChannel, void *pStream, void *pDsp, signed char bPaused)
{
	int nHandle = s_pfnStreamPlayEx(nChannel, pStream, pDsp, bPaused);
	NGP_SndStarted(nHandle, s_bKeepNext ? NGP_SND_KEPT : NGP_SND_SLOWED);
	return nHandle;
}

// CMusicSystem::StartPlaying is the only caller (CSound plays streams with
// CS_Stream_PlayEx).
static int __stdcall NGP_HookStreamPlay(int nChannel, void *pStream)
{
	int nHandle = s_pfnStreamPlay(nChannel, pStream);
	NGP_SndStarted(nHandle, NGP_SND_MUSIC);
	return nHandle;
}

// CrySound sets a channel's frequency: that is its own frequency from now
// on, and it plays at the factor's share of it.
static signed char __stdcall NGP_HookSetFrequency(int nChannel, int nFreq)
{
	if (nChannel < 0)
		return s_pfnSetFrequency(nChannel, nFreq);
	EnterCriticalSection(&s_csSlots);
	NGPSndSlot &s = s_aSlots[nChannel & (NGP_SND_SLOTS - 1)];
	if (!s.bUsed || s.nHandle != nChannel)
	{
		// CSound keeps the handle of a sound that ended (or lost its channel)
		// until the sound system's update stops it: a pitch change meanwhile
		// names a handle FMOD no longer knows, and the slot belongs to the
		// sound now on that index. Only a live handle takes the slot (a
		// channel started before the hooks were in).
		void *pSample = s_pfnGetCurrentSample(nChannel);
		if (!pSample)
		{
			LeaveCriticalSection(&s_csSlots);
			return s_pfnSetFrequency(nChannel, nFreq);
		}
		s.bUsed = true;
		s.nHandle = nChannel;
		s.nKind = NGP_SND_SLOWED;
		s.pSample = pSample;
	}
	s.nOwn = nFreq;
	int nSet = NGP_SndFreq(nFreq, s.nKind);
	LeaveCriticalSection(&s_csSlots);
	return s_pfnSetFrequency(nChannel, nSet);
}

// The import slot of CrySoundSystem.dll's import of `pReal` from crysound.dll.
void **NGP_SoundFindImport(HMODULE hMod, void *pReal)
{
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)pBase;
	if (pDos->e_magic != IMAGE_DOS_SIGNATURE)
		return NULL;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + pDos->e_lfanew);
	if (pNt->Signature != IMAGE_NT_SIGNATURE)
		return NULL;
	IMAGE_DATA_DIRECTORY &dir = pNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	if (!dir.VirtualAddress)
		return NULL;
	IMAGE_IMPORT_DESCRIPTOR *pImp = (IMAGE_IMPORT_DESCRIPTOR *)(pBase + dir.VirtualAddress);
	for (; pImp->Name; pImp++)
	{
		if (_stricmp((const char *)(pBase + pImp->Name), "crysound.dll") != 0)
			continue;
		void **pThunk = (void **)(pBase + pImp->FirstThunk);
		for (; *pThunk; pThunk++)
		{
			if (*pThunk == pReal)
				return pThunk;
		}
	}
	return NULL;
}

bool NGP_SoundWriteSlot(void **pSlot, void *pValue)
{
	DWORD nOld = 0;
	if (!VirtualProtect(pSlot, sizeof(void *), PAGE_READWRITE, &nOld))
		return false;
	*pSlot = pValue;
	VirtualProtect(pSlot, sizeof(void *), nOld, &nOld);
	return true;
}

static NGPSndImport s_aImports[] =
{
	{ "_CS_PlaySoundEx@16",   (void *)NGP_HookPlaySoundEx,   (void **)&s_pfnPlaySoundEx,   NULL },
	{ "_CS_Stream_PlayEx@16", (void *)NGP_HookStreamPlayEx,  (void **)&s_pfnStreamPlayEx,  NULL },
	{ "_CS_Stream_Play@8",    (void *)NGP_HookStreamPlay,    (void **)&s_pfnStreamPlay,    NULL },
	{ "_CS_SetFrequency@8",   (void *)NGP_HookSetFrequency,  (void **)&s_pfnSetFrequency,  NULL },
};
#define NGP_SND_IMPORTS (sizeof(s_aImports) / sizeof(s_aImports[0]))

bool NGP_SoundSpeedInit(NGP_WindowModeLogFn pfnLog)
{
	char szLine[256];
	if (s_bInstalled)
		return true;
	HMODULE hSnd = GetModuleHandleA("CrySoundSystem.dll");
	HMODULE hCS = GetModuleHandleA("crysound.dll");
	if (!hSnd || !hCS)
	{
		if (pfnLog)
			pfnLog("[NGP] SOUNDSPEED off: CrySoundSystem.dll or crysound.dll not loaded");
		return false;
	}
	s_pfnGetFrequency = (NGPFnGetFrequency)GetProcAddress(hCS, "_CS_GetFrequency@4");
	s_pfnGetCurrentSample = (NGPFnGetCurrentSample)GetProcAddress(hCS, "_CS_GetCurrentSample@4");
	NGPFnGetMaxChannels pfnMax = (NGPFnGetMaxChannels)GetProcAddress(hCS, "_CS_GetMaxChannels@0");
	int nMissing = 0;
	unsigned i;
	for (i = 0; i < NGP_SND_IMPORTS; i++)
	{
		NGPSndImport &imp = s_aImports[i];
		*imp.ppReal = (void *)GetProcAddress(hCS, imp.pszName);
		imp.pSlot = *imp.ppReal ? NGP_SoundFindImport(hSnd, *imp.ppReal) : NULL;
		if (!imp.pSlot)
			nMissing++;
	}
	int nMax = pfnMax ? pfnMax() : -1;
	if (nMissing || !s_pfnGetFrequency || !s_pfnGetCurrentSample || nMax <= 0 || nMax > NGP_SND_SLOTS)
	{
		if (pfnLog)
		{
			_snprintf(szLine, sizeof(szLine), "[NGP] SOUNDSPEED off: %d of %d imports not found, max channels %d",
				nMissing, (int)NGP_SND_IMPORTS, nMax);
			szLine[sizeof(szLine) - 1] = 0;
			pfnLog(szLine);
		}
		return false;
	}
	// Initialized once and never deleted: a hook already past its import
	// slot when Shutdown restores it may still enter it, and the process
	// ends soon after anyway.
	if (!s_bCSReady)
	{
		InitializeCriticalSection(&s_csSlots);
		s_bCSReady = true;
	}
	memset(s_aSlots, 0, sizeof(s_aSlots));
	int nWritten = 0;
	for (i = 0; i < NGP_SND_IMPORTS; i++)
	{
		if (NGP_SoundWriteSlot(s_aImports[i].pSlot, s_aImports[i].pHook))
			nWritten++;
	}
	s_hSoundSystem = hSnd;
	s_bInstalled = (nWritten == (int)NGP_SND_IMPORTS);
	if (pfnLog)
	{
		_snprintf(szLine, sizeof(szLine), "[NGP] SOUNDSPEED %s: %d of %d imports of CrySoundSystem.dll hooked, max channels %d",
			s_bInstalled ? "on" : "FAILED", nWritten, (int)NGP_SND_IMPORTS, nMax);
		szLine[sizeof(szLine) - 1] = 0;
		pfnLog(szLine);
	}
	if (!s_bInstalled)
	{
		// whatever went in comes out: the hooks are all or nothing
		for (i = 0; i < NGP_SND_IMPORTS; i++)
			NGP_SoundWriteSlot(s_aImports[i].pSlot, *s_aImports[i].ppReal);
	}
	return s_bInstalled;
}

void NGP_SoundSpeedShutdown()
{
	if (!s_bInstalled)
		return;
	NGP_SoundSpeedSetFactor(1.0f);
	if (GetModuleHandleA("CrySoundSystem.dll") == s_hSoundSystem)
	{
		for (unsigned i = 0; i < NGP_SND_IMPORTS; i++)
			NGP_SoundWriteSlot(s_aImports[i].pSlot, *s_aImports[i].ppReal);
	}
	s_bInstalled = false;
}

void NGP_SoundSpeedSetFactor(float fFactor)
{
	if (fFactor < NGP_SND_FACTOR_MIN)
		fFactor = NGP_SND_FACTOR_MIN;
	if (fFactor > 1.0f)
		fFactor = 1.0f;
	if (!s_bInstalled)
	{
		s_fFactor = fFactor;
		return;
	}
	float fDiff = fFactor - s_fFactor;
	if (fDiff > -0.0005f && fDiff < 0.0005f)
		return;
	EnterCriticalSection(&s_csSlots);
	s_fFactor = fFactor;
	for (int i = 0; i < NGP_SND_SLOTS; i++)
	{
		NGPSndSlot &s = s_aSlots[i];
		if (!s.bUsed)
			continue;
		// a reused index or a handle FMOD no longer knows plays something else
		void *pNow = s_pfnGetCurrentSample(s.nHandle);
		if (!pNow || pNow != s.pSample)
		{
			s.bUsed = false;
			continue;
		}
		if (s.nOwn > 0)
			s_pfnSetFrequency(s.nHandle, NGP_SndFreq(s.nOwn, s.nKind));
	}
	LeaveCriticalSection(&s_csSlots);
}

void NGP_SoundSpeedKeepNext(bool bOn)
{
	// NGP_SoundSpeedLast(NGP_SND_KEPT) then tells whether this play kept one
	if (bOn)
		s_aLast[NGP_SND_KEPT] = -1;
	s_bKeepNext = bOn;
}

bool NGP_SoundSpeedInstalled()
{
	return s_bInstalled;
}

float NGP_SoundSpeedFactor()
{
	return s_fFactor;
}

int NGP_SoundSpeedLast(int nKind)
{
	if (nKind < 0)
		return s_nLastAny;
	if (nKind > NGP_SND_MUSIC)
		return -1;
	return s_aLast[nKind];
}

bool NGP_SoundSpeedChannel(int nHandle, int *pOwn, int *pNow, int *pKind)
{
	if (!s_bInstalled || nHandle < 0)
		return false;
	bool bOk = false;
	EnterCriticalSection(&s_csSlots);
	NGPSndSlot &s = s_aSlots[nHandle & (NGP_SND_SLOTS - 1)];
	if (s.bUsed && s.nHandle == nHandle && s.pSample && s_pfnGetCurrentSample(nHandle) == s.pSample)
	{
		*pOwn = s.nOwn;
		*pNow = s_pfnGetFrequency(nHandle);
		*pKind = s.nKind;
		bOk = true;
	}
	LeaveCriticalSection(&s_csSlots);
	return bOk;
}
