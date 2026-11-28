//////////////////////////////////////////////////////////////////////
// [NGP] Runtime fixes for bugs in the retail engine DLLs. See
// NGPEnginePatch.h and CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "NGPEnginePatch.h"

// CObjManager::IsBoxOccluded in Cry3DEngine.dll v1.4, where the grid loop
// starts (dx in [esp+0Ch], dy in [esp+10h], vTopMin.x in [esp+20h]):
//   fstp [esp+10h] / jmp +2 / fstp st(0)            -- dy done
//   fld [esp+20h] / mov ecx,[esp+20h]               -- SITE: x = vTopMin.x
//   fcomp [esp+14h] / mov [esp+68h],ecx / fnstsw ax / test ah,41h / jp
static const unsigned char s_NGPOcclLoop[] = {
	0xD9, 0x5C, 0x24, 0x10, 0xEB, 0x02, 0xDD, 0xD8,
	0xD9, 0x44, 0x24, 0x20, 0x8B, 0x4C, 0x24, 0x20,
	0xD8, 0x5C, 0x24, 0x14, 0x89, 0x4C, 0x24, 0x68,
	0xDF, 0xE0, 0xF6, 0xC4, 0x41, 0x0F, 0x8A };
#define NGP_OCCL_SITE   8       // offset of the patched 8 bytes in the signature
#define NGP_OCCL_ELSE   0xBC    // site -> the single-point test (the `else` branch)
// The `else` branch: fld [esp+28h] / mov edx,[esp+6Ch] / fadd [esp+1Ch]
static const unsigned char s_NGPOcclElse[] = {
	0xD9, 0x44, 0x24, 0x28, 0x8B, 0x54, 0x24, 0x6C, 0xD8, 0x44, 0x24, 0x1C };

// Writes `n` bytes over code at `pDst`.
static bool NGP_WriteCode(unsigned char *pDst, const unsigned char *pSrc, int n)
{
	DWORD nOld = 0;
	if (!VirtualProtect(pDst, n, PAGE_EXECUTE_READWRITE, &nOld))
		return false;
	memcpy(pDst, pSrc, n);
	VirtualProtect(pDst, n, nOld, &nOld);
	FlushInstructionCache(GetCurrentProcess(), pDst, n);
	return true;
}

// The first match of `sig` in the code sections of `hMod`, or NULL; *pCount
// gets the number of matches.
static unsigned char *NGP_FindCode(HMODULE hMod, const unsigned char *sig, int nSig, int *pCount)
{
	unsigned char *pFound = NULL;
	*pCount = 0;
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)pBase;
	if (pDos->e_magic != IMAGE_DOS_SIGNATURE)
		return NULL;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + pDos->e_lfanew);
	if (pNt->Signature != IMAGE_NT_SIGNATURE)
		return NULL;
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_CNT_CODE))
			continue;
		unsigned char *p = pBase + pSec->VirtualAddress;
		unsigned char *pEnd = p + pSec->Misc.VirtualSize - nSig;
		for (; p <= pEnd; p++)
		{
			if (memcmp(p, sig, nSig) != 0)
				continue;
			if (!pFound)
				pFound = p;
			(*pCount)++;
		}
	}
	return pFound;
}

static void NGP_PutRel32(unsigned char *pAt, unsigned char *pFrom, unsigned char *pTo)
{
	*(int *)pAt = (int)(pTo - pFrom);
}

bool NGP_PatchBoxOcclusionLoop(char *pszInfo, int nInfoSize)
{
	static int s_nState = 0;    // 0 not tried, 1 patched, -1 failed
	static char s_szInfo[160] = "";
	if (s_nState == 0)
	{
		s_nState = -1;
		HMODULE h3D = GetModuleHandleA("Cry3DEngine.dll");
		int nCount = 0;
		unsigned char *pSig = h3D ? NGP_FindCode(h3D, s_NGPOcclLoop, sizeof(s_NGPOcclLoop), &nCount) : NULL;
		unsigned char *pSite = pSig ? pSig + NGP_OCCL_SITE : NULL;
		unsigned char *pElse = pSite ? pSite + NGP_OCCL_ELSE : NULL;
		unsigned char *pCave = NULL;
		if (!h3D)
			strcpy(s_szInfo, "off: Cry3DEngine.dll not loaded");
		else if (nCount != 1)
			_snprintf(s_szInfo, sizeof(s_szInfo) - 1, "off: IsBoxOccluded loop code found %d times, want 1", nCount);
		else if (memcmp(pElse, s_NGPOcclElse, sizeof(s_NGPOcclElse)) != 0)
			strcpy(s_szInfo, "off: IsBoxOccluded single-point branch not where expected");
		else if (!(pCave = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)))
			strcpy(s_szInfo, "off: no memory for the code cave");
		else
		{
			// A step under 1 cm (0.01f = 0x3C23D70A; unsigned compare, so
			// +0 is below and negative or NaN steps are not) takes the
			// single-point branch; otherwise the 8 bytes the jump replaced.
			static const unsigned char cave[] = {
				0x8B, 0x44, 0x24, 0x0C,                 // mov eax,[esp+0Ch]   dx
				0x3D, 0x0A, 0xD7, 0x23, 0x3C,           // cmp eax,0.01f
				0x72, 0x18,                             // jb  to_else
				0x8B, 0x44, 0x24, 0x10,                 // mov eax,[esp+10h]   dy
				0x3D, 0x0A, 0xD7, 0x23, 0x3C,           // cmp eax,0.01f
				0x72, 0x0D,                             // jb  to_else
				0xD9, 0x44, 0x24, 0x20,                 // fld [esp+20h]       (replaced)
				0x8B, 0x4C, 0x24, 0x20,                 // mov ecx,[esp+20h]   (replaced)
				0xE9, 0, 0, 0, 0,                       // jmp site+8
				0xE9, 0, 0, 0, 0 };                     // to_else: jmp else
			memcpy(pCave, cave, sizeof(cave));
			NGP_PutRel32(pCave + 31, pCave + 35, pSite + 8);
			NGP_PutRel32(pCave + 36, pCave + 40, pElse);
			FlushInstructionCache(GetCurrentProcess(), pCave, sizeof(cave));
			unsigned char jump[8] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90 };
			NGP_PutRel32(jump + 1, pSite + 5, pCave);
			if (NGP_WriteCode(pSite, jump, sizeof(jump)))
			{
				s_nState = 1;
				_snprintf(s_szInfo, sizeof(s_szInfo) - 1,
					"patched: Cry3DEngine IsBoxOccluded zero-step loop at %08X", (unsigned int)pSite);
			}
			else
				strcpy(s_szInfo, "off: VirtualProtect failed on the IsBoxOccluded loop");
		}
	}
	if (pszInfo && nInfoSize > 0)
	{
		strncpy(pszInfo, s_szInfo, nInfoSize - 1);
		pszInfo[nInfoSize - 1] = 0;
	}
	return s_nState == 1;
}

//////////////////////////////////////////////////////////////////////
// CryPhysics.dll CTriMesh::GetUnprojectionCandidates (v1.4: 0x350263F0), the
// bound of the vertex-fan loop (v1.4: SITE 0x35026B00). `this` is saved at
// [esp+10h] (prologue: sub esp,44h / push ebx / push ebp / push esi / push
// edi / mov ebx,ecx / mov [esp+10h],ebx), pGTest is in esi, the walk's
// triangle count in [esp+5Ch]; m_nMaxVertexValency is at this+34h:
//   test edi,edi / mov [esp+58h],ecx / jl out / cmp edi,[esp+2Ch] / je out
//   mov ecx,[esi+110h] / sub ecx,1        -- SITE: szprimbuf1 - 1 (9 bytes)
//   cmp [esp+5Ch],ecx / jl loop
// The 9 bytes become `mov ecx,[esp+10h] / mov ecx,[ecx+34h] / dec ecx / nop`:
// the same bound as the pool case, whatever the stack held.
static const unsigned char s_NGPFanLoop[] = {
	0x85, 0xFF, 0x89, 0x4C, 0x24, 0x58, 0x7C, 0x19,
	0x3B, 0x7C, 0x24, 0x2C, 0x74, 0x13,
	0x8B, 0x8E, 0x10, 0x01, 0x00, 0x00, 0x83, 0xE9, 0x01,
	0x39, 0x4C, 0x24, 0x5C, 0x0F, 0x8C };
#define NGP_FAN_SITE    14      // offset of the patched 9 bytes in the signature
#define NGP_FAN_SITE_N  9
#define NGP_FAN_ENTRY   0x710   // function start -> site (v1.4: 0x350263F0 -> 0x35026B00)
static const unsigned char s_NGPFanProlog[] = {
	0x83, 0xEC, 0x44, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xD9, 0x89, 0x5C, 0x24, 0x10 };
static const unsigned char s_NGPFanPatched[NGP_FAN_SITE_N] = {
	0x8B, 0x4C, 0x24, 0x10,     // mov ecx,[esp+10h]   this
	0x8B, 0x49, 0x34,           // mov ecx,[ecx+34h]   m_nMaxVertexValency
	0x49,                       // dec ecx
	0x90 };                     // nop

bool NGP_PatchPhysicsFanLimit(char *pszInfo, int nInfoSize)
{
	static int s_nState = 0;    // 0 not tried, 1 patched, -1 failed
	static char s_szInfo[160] = "";
	if (s_nState == 0)
	{
		s_nState = -1;
		HMODULE hPhys = GetModuleHandleA("CryPhysics.dll");
		int nCount = 0;
		unsigned char *pSig = hPhys ? NGP_FindCode(hPhys, s_NGPFanLoop, sizeof(s_NGPFanLoop), &nCount) : NULL;
		unsigned char *pSite = pSig ? pSig + NGP_FAN_SITE : NULL;
		if (!hPhys)
			strcpy(s_szInfo, "off: CryPhysics.dll not loaded");
		else if (nCount != 1)
			_snprintf(s_szInfo, sizeof(s_szInfo) - 1, "off: GetUnprojectionCandidates fan loop found %d times, want 1", nCount);
		else if (*(int *)(pSite + NGP_FAN_SITE_N + 4 + 2) >= 0 || *(int *)(pSite + NGP_FAN_SITE_N + 4 + 2) < -0x1000)
			strcpy(s_szInfo, "off: GetUnprojectionCandidates fan loop does not jump back");
		else if (memcmp(pSite - NGP_FAN_ENTRY, s_NGPFanProlog, sizeof(s_NGPFanProlog)) != 0)
			strcpy(s_szInfo, "off: GetUnprojectionCandidates prologue not where expected");
		else if (NGP_WriteCode(pSite, s_NGPFanPatched, NGP_FAN_SITE_N))
		{
			s_nState = 1;
			_snprintf(s_szInfo, sizeof(s_szInfo) - 1,
				"patched: CryPhysics GetUnprojectionCandidates fan bound at %08X", (unsigned int)pSite);
		}
		else
			strcpy(s_szInfo, "off: VirtualProtect failed on the GetUnprojectionCandidates fan loop");
	}
	if (pszInfo && nInfoSize > 0)
	{
		strncpy(pszInfo, s_szInfo, nInfoSize - 1);
		pszInfo[nInfoSize - 1] = 0;
	}
	return s_nState == 1;
}

//////////////////////////////////////////////////////////////////////
// CryInput.dll CXKeyboard::SetupKeyNames (v1.4: 0x33509C40, called once,
// from CXKeyboard::Init). It fills the static XAsciiKey m_AsciiTable[256],
// 16 bytes a scan code (lower case, Shift, Ctrl+Alt, Caps Lock at +0, +4,
// +8, +12), with ToAsciiEx under GetKeyboardLayout(0); XKEY2ASCII reads
// it for GetKeyName. It uses no member (`this` is never read) and takes
// no argument. Its first 0x6D bytes:
//   push ebp / mov ebp,esp / sub esp,114h / push ebx
//   mov edx,TABLE+4 / push esi / mov ecx,edx / push edi / xor eax,eax
//   lea edi,[ecx-4] / stosd / mov edi,ecx / stosd / lea edi,[ecx+4] / stosd
//   lea edi,[ecx+8] / add ecx,10h / cmp ecx,TABLE+1004h / stosd / jl -1Ch
//   mov esi,[IAT GetKeyboardLayout] / xor ebx,ebx / mov [ebp-10h],ebx
//   mov [ebp-8],edx / push ebx / call esi / push eax / push 1
//   push [ebp-10h] / call [IAT MapVirtualKeyExA] / push 40h / pop ecx
//   mov [ebp-0Ch],eax / xor eax,eax / lea edi,[ebp-114h] / push ebx
//   rep stosd / mov [ebp-2],bx / mov [ebp-4],bx / call esi
//   mov edi,[IAT ToAsciiEx]
// The five 4-byte operands are relocated (any value matches there) and are
// checked instead: the table's two ends 0x1000 apart in a writable section
// of CryInput, the three import slots in its import address table.
static const unsigned char s_NGPKeyNames[] = {
	0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x14, 0x01, 0x00, 0x00, 0x53, 0xBA, 0x00, 0x00, 0x00, 0x00, 0x56,
	0x8B, 0xCA, 0x57, 0x33, 0xC0, 0x8D, 0x79, 0xFC, 0xAB, 0x8B, 0xF9, 0xAB, 0x8D, 0x79, 0x04, 0xAB,
	0x8D, 0x79, 0x08, 0x83, 0xC1, 0x10, 0x81, 0xF9, 0x00, 0x00, 0x00, 0x00, 0xAB, 0x7C, 0xE4, 0x8B,
	0x35, 0x00, 0x00, 0x00, 0x00, 0x33, 0xDB, 0x89, 0x5D, 0xF0, 0x89, 0x55, 0xF8, 0x53, 0xFF, 0xD6,
	0x50, 0x6A, 0x01, 0xFF, 0x75, 0xF0, 0xFF, 0x15, 0x00, 0x00, 0x00, 0x00, 0x6A, 0x40, 0x59, 0x89,
	0x45, 0xF4, 0x33, 0xC0, 0x8D, 0xBD, 0xEC, 0xFE, 0xFF, 0xFF, 0x53, 0xF3, 0xAB, 0x66, 0x89, 0x5D,
	0xFE, 0x66, 0x89, 0x5D, 0xFC, 0xFF, 0xD6, 0x8B, 0x3D, 0x00, 0x00, 0x00, 0x00 };
#define NGP_KEYNAMES_TABLE4    0x0B    // mov edx, TABLE+4
#define NGP_KEYNAMES_TABLEEND  0x28    // cmp ecx, TABLE+1004h
#define NGP_KEYNAMES_IAT_HKL   0x31    // mov esi, [GetKeyboardLayout]
#define NGP_KEYNAMES_IAT_MVK   0x48    // call [MapVirtualKeyExA]
#define NGP_KEYNAMES_IAT_TOA   0x69    // mov edi, [ToAsciiEx]
static const int s_aNGPKeyNamesOperands[] = {
	NGP_KEYNAMES_TABLE4, NGP_KEYNAMES_TABLEEND, NGP_KEYNAMES_IAT_HKL, NGP_KEYNAMES_IAT_MVK, NGP_KEYNAMES_IAT_TOA };

// As NGP_FindCode; the 4 bytes at each of the nOps offsets aOps (rising)
// match any value.
static unsigned char *NGP_FindCodeOperands(HMODULE hMod, const unsigned char *sig, int nSig,
	const int *aOps, int nOps, int *pCount)
{
	unsigned char *pFound = NULL;
	*pCount = 0;
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_DOS_HEADER *pDos = (IMAGE_DOS_HEADER *)pBase;
	if (pDos->e_magic != IMAGE_DOS_SIGNATURE)
		return NULL;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + pDos->e_lfanew);
	if (pNt->Signature != IMAGE_NT_SIGNATURE)
		return NULL;
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_CNT_CODE))
			continue;
		unsigned char *p = pBase + pSec->VirtualAddress;
		unsigned char *pEnd = p + pSec->Misc.VirtualSize - nSig;
		for (; p <= pEnd; p++)
		{
			bool bMatch = true;
			int iOp = 0;
			for (int i = 0; i < nSig && bMatch; i++)
			{
				if (iOp < nOps && i >= aOps[iOp] && i < aOps[iOp] + 4)
				{
					if (i == aOps[iOp] + 3)
						iOp++;
					continue;
				}
				bMatch = p[i] == sig[i];
			}
			if (!bMatch)
				continue;
			if (!pFound)
				pFound = p;
			(*pCount)++;
		}
	}
	return pFound;
}

// [nAddr, nAddr + nSize) inside one section of hMod that has all of nFlags.
static bool NGP_InSection(HMODULE hMod, DWORD nAddr, DWORD nSize, DWORD nFlags)
{
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + ((IMAGE_DOS_HEADER *)pBase)->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		DWORD nStart = (DWORD)(UINT_PTR)pBase + pSec->VirtualAddress;
		if (nAddr >= nStart && nAddr + nSize <= nStart + pSec->Misc.VirtualSize)
			return (pSec->Characteristics & nFlags) == nFlags;
	}
	return false;
}

// nAddr is a 4-byte slot of hMod's import address table.
static bool NGP_InImportTable(HMODULE hMod, DWORD nAddr)
{
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + ((IMAGE_DOS_HEADER *)pBase)->e_lfanew);
	IMAGE_DATA_DIRECTORY &dir = pNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
	DWORD nStart = (DWORD)(UINT_PTR)pBase + dir.VirtualAddress;
	return dir.VirtualAddress && nAddr >= nStart && nAddr + 4 <= nStart + dir.Size && ((nAddr - nStart) & 3) == 0;
}

// thiscall without arguments: `this` in ecx, the callee pops nothing --
// what __fastcall with two pointer arguments does (ecx, edx; edx unused).
typedef void (__fastcall *NGP_PFNSetupKeyNames)(void *pThis, void *pUnused);
static NGP_PFNSetupKeyNames s_pfnNGPSetupKeyNames = NULL;
static unsigned char *s_pNGPAsciiTable = NULL;
static int s_nNGPKeyNamesState = 0;     // 0 not looked up, 1 found, -1 not found
static char s_szNGPKeyNamesWhy[128] = "";

static void NGP_FindSetupKeyNames()
{
	if (s_nNGPKeyNamesState != 0)
		return;
	s_nNGPKeyNamesState = -1;
	HMODULE hInput = GetModuleHandleA("CryInput.dll");
	int nCount = 0;
	unsigned char *p = hInput ? NGP_FindCodeOperands(hInput, s_NGPKeyNames, sizeof(s_NGPKeyNames),
		s_aNGPKeyNamesOperands, sizeof(s_aNGPKeyNamesOperands) / sizeof(s_aNGPKeyNamesOperands[0]), &nCount) : NULL;
	DWORD nTable = p ? *(DWORD *)(p + NGP_KEYNAMES_TABLE4) - 4 : 0;
	if (!hInput)
		strcpy(s_szNGPKeyNamesWhy, "off: CryInput.dll not loaded");
	else if (nCount != 1)
		_snprintf(s_szNGPKeyNamesWhy, sizeof(s_szNGPKeyNamesWhy) - 1, "off: SetupKeyNames code found %d times, want 1", nCount);
	else if (*(DWORD *)(p + NGP_KEYNAMES_TABLEEND) != nTable + 0x1004
		|| !NGP_InSection(hInput, nTable, 0x1000, IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE))
		strcpy(s_szNGPKeyNamesWhy, "off: SetupKeyNames table not in CryInput's data");
	else if (!NGP_InImportTable(hInput, *(DWORD *)(p + NGP_KEYNAMES_IAT_HKL))
		|| !NGP_InImportTable(hInput, *(DWORD *)(p + NGP_KEYNAMES_IAT_MVK))
		|| !NGP_InImportTable(hInput, *(DWORD *)(p + NGP_KEYNAMES_IAT_TOA)))
		strcpy(s_szNGPKeyNamesWhy, "off: SetupKeyNames calls not through CryInput's imports");
	else
	{
		s_pfnNGPSetupKeyNames = (NGP_PFNSetupKeyNames)p;
		s_pNGPAsciiTable = (unsigned char *)(UINT_PTR)nTable;
		s_nNGPKeyNamesState = 1;
		_snprintf(s_szNGPKeyNamesWhy, sizeof(s_szNGPKeyNamesWhy) - 1,
			"SetupKeyNames at %08X, table %08X", (unsigned int)(UINT_PTR)p, (unsigned int)nTable);
	}
	s_szNGPKeyNamesWhy[sizeof(s_szNGPKeyNamesWhy) - 1] = 0;
}

bool NGP_InputKeyNamesFound()
{
	NGP_FindSetupKeyNames();
	return s_nNGPKeyNamesState == 1;
}

bool NGP_RefreshInputKeyNames(void *pKeyboard, char *pszInfo, int nInfoSize)
{
	NGP_FindSetupKeyNames();
	char szInfo[200];
	if (s_nNGPKeyNamesState == 1)
	{
		s_pfnNGPSetupKeyNames(pKeyboard, NULL);
		// the W key's lower-case character, for the log (DIK_W = 0x11)
		_snprintf(szInfo, sizeof(szInfo) - 1, "built again (%s; W = %02X)",
			s_szNGPKeyNamesWhy, (unsigned int)s_pNGPAsciiTable[0x11 * 16]);
	}
	else
		_snprintf(szInfo, sizeof(szInfo) - 1, "%s", s_szNGPKeyNamesWhy);
	szInfo[sizeof(szInfo) - 1] = 0;
	if (pszInfo && nInfoSize > 0)
	{
		strncpy(pszInfo, szInfo, nInfoSize - 1);
		pszInfo[nInfoSize - 1] = 0;
	}
	return s_nNGPKeyNamesState == 1;
}

//////////////////////////////////////////////////////////////////////
// CryAnimation.dll character decals (see NGPEnginePatch.h). v1.4, base
// 0x31500000:
//   CryCharDecal::buildFrom, 0x3153D71F:
//     call [rand] / cdq / mov ecx,0FFh / idiv ecx / mov edi,[ebp+8]
//     push 6 / pop ecx / mov [ebp-4],edx / fild [ebp-4]
//     fmul [SCALE]                          -- 0.02 / 256
//     fadd [BASE]                           -- 0.04
//     fdivr [esi+1Ch]                       -- fSize / (BASE + SCALE x (rand() % 255))
//     mov [edi+30h],-1.0 / fstp [edi+2Ch]   -- m_fFadeOutTime, m_fFadeInTime
//   CryCharDecalManager::ReserveVertexBufferVertices, 0x3153C975:
//     cmp [ebp-10h],LIMIT / ja -48h / mov edi,[ebp+8] / push edi / call
// The first one's three operands are relocated: any value matches there,
// and each is checked instead (the import slot in the import table; the two
// floats in a data section of the module, holding the engine's values, each
// read by this one instruction in all of the module's code). The limit is
// an immediate: any value matches, and it must be the engine's 1536.
static const unsigned char s_NGPDecalGrow[] = {
	0xFF, 0x15, 0x00, 0x00, 0x00, 0x00, 0x99, 0xB9, 0xFF, 0x00, 0x00, 0x00, 0xF7, 0xF9,
	0x8B, 0x7D, 0x08, 0x6A, 0x06, 0x59, 0x89, 0x55, 0xFC, 0xDB, 0x45, 0xFC,
	0xD8, 0x0D, 0x00, 0x00, 0x00, 0x00, 0xD8, 0x05, 0x00, 0x00, 0x00, 0x00,
	0xD8, 0x7E, 0x1C, 0xC7, 0x47, 0x30, 0x00, 0x00, 0x80, 0xBF, 0xD9, 0x5F, 0x2C };
#define NGP_DECALGROW_IAT    2      // call [rand]
#define NGP_DECALGROW_SCALE  28     // fmul [SCALE]
#define NGP_DECALGROW_BASE   34     // fadd [BASE]
static const int s_aNGPDecalGrowOperands[] = { NGP_DECALGROW_IAT, NGP_DECALGROW_SCALE, NGP_DECALGROW_BASE };
static const unsigned char s_NGPDecalLimit[] = {
	0x81, 0x7D, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x77, 0xB8, 0x8B, 0x7D, 0x08, 0x57, 0xE8 };
#define NGP_DECALLIMIT_IMM   3      // cmp [ebp-10h],LIMIT
static const int s_aNGPDecalLimitOperands[] = { NGP_DECALLIMIT_IMM };
#define NGP_DECAL_BASE       0.04f
#define NGP_DECAL_SCALE      (0.02f / 256.0f)
#define NGP_DECAL_LIMIT      1536
#define NGP_DECAL_LIMIT_MAX  8192
#define NGP_DECAL_SPEED_MAX  100.0f // m/s: a fade-in of 0 would be 0 / 0 in CryCharDecal::getIntensity
#define NGP_DECAL_STEP       256    // CryCharDecalManager's nVertexAllocStep

static int s_nNGPDecalState = 0;        // 0 not looked up, 1 found, -1 not found
static char s_szNGPDecalInfo[160] = "";
static float *s_pNGPDecalBase = NULL;   // CryAnimation's 0.04
static float *s_pNGPDecalScale = NULL;  // CryAnimation's 0.02 / 256
static int *s_pNGPDecalLimit = NULL;    // the immediate of the limit's compare
static float s_fNGPDecalBase0 = NGP_DECAL_BASE;     // as found
static float s_fNGPDecalScale0 = NGP_DECAL_SCALE;

// How often the 4 bytes of nValue stand in the code sections of hMod.
static int NGP_CountCodeDword(HMODULE hMod, DWORD nValue)
{
	int nCount = 0;
	unsigned char *pBase = (unsigned char *)hMod;
	IMAGE_NT_HEADERS *pNt = (IMAGE_NT_HEADERS *)(pBase + ((IMAGE_DOS_HEADER *)pBase)->e_lfanew);
	IMAGE_SECTION_HEADER *pSec = IMAGE_FIRST_SECTION(pNt);
	for (int s = 0; s < pNt->FileHeader.NumberOfSections; s++, pSec++)
	{
		if (!(pSec->Characteristics & IMAGE_SCN_CNT_CODE) || pSec->Misc.VirtualSize < 4)
			continue;
		unsigned char *p = pBase + pSec->VirtualAddress;
		unsigned char *pEnd = p + pSec->Misc.VirtualSize - 4;
		for (; p <= pEnd; p++)
		{
			if (memcmp(p, &nValue, 4) == 0)
				nCount++;
		}
	}
	return nCount;
}

static bool NGP_FloatNear(float a, float b)
{
	float d = a - b;
	if (d < 0.0f)
		d = -d;
	return d <= b * 1e-4f;
}

bool NGP_PatchCharDecals(char *pszInfo, int nInfoSize)
{
	if (s_nNGPDecalState == 0)
	{
		s_nNGPDecalState = -1;
		HMODULE hAnim = GetModuleHandleA("CryAnimation.dll");
		int nGrow = 0, nLimit = 0;
		unsigned char *pGrow = hAnim ? NGP_FindCodeOperands(hAnim, s_NGPDecalGrow, sizeof(s_NGPDecalGrow),
			s_aNGPDecalGrowOperands, 3, &nGrow) : NULL;
		unsigned char *pLimit = hAnim ? NGP_FindCodeOperands(hAnim, s_NGPDecalLimit, sizeof(s_NGPDecalLimit),
			s_aNGPDecalLimitOperands, 1, &nLimit) : NULL;
		DWORD nScale = pGrow ? *(DWORD *)(pGrow + NGP_DECALGROW_SCALE) : 0;
		DWORD nBase = pGrow ? *(DWORD *)(pGrow + NGP_DECALGROW_BASE) : 0;
		if (!hAnim)
			strcpy(s_szNGPDecalInfo, "off: CryAnimation.dll not loaded");
		else if (nGrow != 1)
			_snprintf(s_szNGPDecalInfo, sizeof(s_szNGPDecalInfo) - 1, "off: CryCharDecal::buildFrom fade-in found %d times, want 1", nGrow);
		else if (nLimit != 1)
			_snprintf(s_szNGPDecalInfo, sizeof(s_szNGPDecalInfo) - 1, "off: CryCharDecalManager vertex limit found %d times, want 1", nLimit);
		else if (!NGP_InImportTable(hAnim, *(DWORD *)(pGrow + NGP_DECALGROW_IAT)))
			strcpy(s_szNGPDecalInfo, "off: the decal fade-in's call is not an import");
		else if (nScale == nBase || !NGP_InSection(hAnim, nScale, 4, IMAGE_SCN_CNT_INITIALIZED_DATA)
			|| !NGP_InSection(hAnim, nBase, 4, IMAGE_SCN_CNT_INITIALIZED_DATA))
			strcpy(s_szNGPDecalInfo, "off: the decal fade-in's constants are not in CryAnimation's data");
		else if (!NGP_FloatNear(*(float *)(UINT_PTR)nBase, NGP_DECAL_BASE) || !NGP_FloatNear(*(float *)(UINT_PTR)nScale, NGP_DECAL_SCALE))
			_snprintf(s_szNGPDecalInfo, sizeof(s_szNGPDecalInfo) - 1, "off: the decal fade-in's constants are %g and %g, want 0.04 and 7.8125e-05",
				*(float *)(UINT_PTR)nBase, *(float *)(UINT_PTR)nScale);
		else if (NGP_CountCodeDword(hAnim, nBase) != 1 || NGP_CountCodeDword(hAnim, nScale) != 1)
			strcpy(s_szNGPDecalInfo, "off: the decal fade-in's constants are read by other code too");
		else if (*(int *)(pLimit + NGP_DECALLIMIT_IMM) != NGP_DECAL_LIMIT)
			_snprintf(s_szNGPDecalInfo, sizeof(s_szNGPDecalInfo) - 1, "off: the decal vertex limit is %d, want %d",
				*(int *)(pLimit + NGP_DECALLIMIT_IMM), NGP_DECAL_LIMIT);
		else
		{
			s_nNGPDecalState = 1;
			s_pNGPDecalBase = (float *)(UINT_PTR)nBase;
			s_pNGPDecalScale = (float *)(UINT_PTR)nScale;
			s_pNGPDecalLimit = (int *)(pLimit + NGP_DECALLIMIT_IMM);
			s_fNGPDecalBase0 = *s_pNGPDecalBase;
			s_fNGPDecalScale0 = *s_pNGPDecalScale;
			_snprintf(s_szNGPDecalInfo, sizeof(s_szNGPDecalInfo) - 1,
				"found: CryAnimation decal fade-in at %08X (speed at %08X), vertex limit at %08X",
				(unsigned int)(UINT_PTR)pGrow, (unsigned int)nBase, (unsigned int)(UINT_PTR)pLimit);
		}
		s_szNGPDecalInfo[sizeof(s_szNGPDecalInfo) - 1] = 0;
	}
	if (pszInfo && nInfoSize > 0)
	{
		strncpy(pszInfo, s_szNGPDecalInfo, nInfoSize - 1);
		pszInfo[nInfoSize - 1] = 0;
	}
	return s_nNGPDecalState == 1;
}

bool NGP_SetCharDecalGrowSpeed(float fSpeed)
{
	if (!NGP_PatchCharDecals(NULL, 0))
		return false;
	float fBase = s_fNGPDecalBase0, fScale = s_fNGPDecalScale0;
	if (fSpeed > 0.0f)
	{
		if (fSpeed > NGP_DECAL_SPEED_MAX)
			fSpeed = NGP_DECAL_SPEED_MAX;
		fBase = fSpeed;
		fScale = fSpeed * 0.5f / 256.0f;    // the engine's spread: speed .. 1.5 x speed
	}
	if (*s_pNGPDecalBase == fBase && *s_pNGPDecalScale == fScale)
		return true;
	return NGP_WriteCode((unsigned char *)s_pNGPDecalBase, (const unsigned char *)&fBase, 4)
		&& NGP_WriteCode((unsigned char *)s_pNGPDecalScale, (const unsigned char *)&fScale, 4);
}

int NGP_SetCharDecalVertexLimit(int nVertices)
{
	if (!NGP_PatchCharDecals(NULL, 0))
		return 0;
	int n = NGP_DECAL_LIMIT;
	if (nVertices > 0)
	{
		if (nVertices > NGP_DECAL_LIMIT_MAX)
			nVertices = NGP_DECAL_LIMIT_MAX;
		n = (nVertices + NGP_DECAL_STEP - 1) / NGP_DECAL_STEP * NGP_DECAL_STEP;
		if (n < NGP_DECAL_LIMIT)
			n = NGP_DECAL_LIMIT;
	}
	if (*s_pNGPDecalLimit != n && !NGP_WriteCode((unsigned char *)s_pNGPDecalLimit, (const unsigned char *)&n, 4))
		return 0;
	return n;
}
