//////////////////////////////////////////////////////////////////////
// [NGP] AI target guard. See NGPAITargetGuard.h and CRYGAME_DLL_SPEC.md
// section 125.
//
// Retail CryAISystem.dll v1.4, image base 0x31000000 (read off the code):
//   CAISystem::CreateAIObject 0x310179C6: CPuppet `new` 0x2E4, CAIVehicle
//     0x2F4, CAIObject 0x124; `add ebx,2C8h` at 0x31017BEF: the object
//     multimap m_Objects at CAISystem+0x2C8.
//   CAISystem::CreateDummyObject 0x31017E4F: `lea ecx,[edi+210h]` at
//     0x31017EAB: push_back to the dummy list m_lstDummies at +0x210.
//   Every AI object is made by those two (CryAISystem source: no other `new`
//   of CAIObject or a class derived from it).
//   CPipeUser::SetAttentionTarget 0x31041510: m_pAttentionTarget +0x1BC,
//     m_pPrevAttentionTarget +0x1C0, m_bHaveLiveTarget +0x1D0,
//     m_State.bReevaluate +0xC4, m_bCanReceiveSignals +0xFE; SetLastOpResult
//     just before it:
//     m_pLastOpResult +0x1C4.
//   CPuppet::Navigate 0x31043F2F: `cmp byte [ebx+1DCh],0` / `mov eax,
//     [ebx+1E0h]`: m_bLooseAttention +0x1DC, m_pLooseAttentionTarget +0x1E0.
//   vtables: CPuppet 0x3105B940, CAIVehicle 0x310566D8 (derives from CPuppet:
//     the same fields).
//   STLport containers: a map / list object's first dword points at its
//   header / sentinel node. Tree node: color, parent +4, left +8, right +0xC,
//   value (unsigned short type +0x10, CAIObject* +0x14); the header's parent
//   is the root, absent children are 0. List node: next +0, prev +4,
//   data +8.
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "NGPAITargetGuard.h"
#include <IAgent.h>
#include <IEntitySystem.h>

#define NGP_ATG_BASE        0x31000000
#define NGP_ATG_OBJECTS     0x2C8
#define NGP_ATG_DUMMIES     0x210
#define NGP_ATG_VT_PUPPET   0x3105B940
#define NGP_ATG_VT_VEHICLE  0x310566D8
#define NGP_ATG_TARGET      0x1BC
#define NGP_ATG_PREV        0x1C0
#define NGP_ATG_LASTOP      0x1C4
#define NGP_ATG_LIVE        0x1D0
#define NGP_ATG_REEVALUATE  0xC4
#define NGP_ATG_SIGNALS     0xFE    // m_bCanReceiveSignals (SetAttentionTarget: cmp byte [esi+0FEh],0)
#define NGP_ATG_LOOSE_ON    0x1DC
#define NGP_ATG_LOOSE       0x1E0
#define NGP_ATG_MAX_OBJECTS 65536   // more than a level holds: a walk past it is a bad read
#define NGP_ATG_MAX_LOG     40      // log lines per run of the game

struct SNGPATGSig { unsigned int nVA; int nLen; unsigned char aBytes[24]; };

static const SNGPATGSig s_aNGPATGSigs[] = {
	// CreateAIObject: add ebx,2C8h (m_Objects)
	{ 0x31017BEF, 6, { 0x81, 0xC3, 0xC8, 0x02, 0x00, 0x00 } },
	// CreateDummyObject: lea ecx,[edi+210h] (m_lstDummies)
	{ 0x31017EAB, 6, { 0x8D, 0x8F, 0x10, 0x02, 0x00, 0x00 } },
	// SetAttentionTarget: push esi / push edi / mov edi,[esp+0Ch] / test edi,edi /
	// mov esi,ecx / mov ecx,[esi+1BCh]
	{ 0x31041510, 16, { 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x85, 0xFF, 0x8B, 0xF1, 0x8B, 0x8E, 0xBC, 0x01, 0x00, 0x00 } },
	// SetAttentionTarget: mov [esi+1BCh],edi
	{ 0x3104156C, 6, { 0x89, 0xBE, 0xBC, 0x01, 0x00, 0x00 } },
	// Navigate: cmp byte [ebx+1DCh],0 / mov [ebp-4],1 / je / mov eax,[ebx+1E0h] / test eax,eax
	{ 0x31043F95, 24, { 0x80, 0xBB, 0xDC, 0x01, 0x00, 0x00, 0x00, 0xC7, 0x45, 0xFC, 0x01, 0x00, 0x00, 0x00,
		0x74, 0x11, 0x8B, 0x83, 0xE0, 0x01, 0x00, 0x00, 0x85, 0xC0 } },
	// CPuppet::Update: push [esi+1BCh] / mov eax,[esi] / mov ecx,esi / call [eax+98h] (Navigate)
	{ 0x31048FC5, 16, { 0xFF, 0xB6, 0xBC, 0x01, 0x00, 0x00, 0x8B, 0x06, 0x8B, 0xCE, 0xFF, 0x90, 0x98, 0x00, 0x00, 0x00 } },
	// the vtables' slot 0 (the same scalar deleting destructor thunk)
	{ NGP_ATG_VT_PUPPET, 4, { 0x0F, 0x29, 0x00, 0x31 } },
	{ NGP_ATG_VT_VEHICLE, 4, { 0x0F, 0x29, 0x00, 0x31 } },
};

static bool s_bNGPATGFound = false;
static bool s_bNGPATGRetry = false;   // CryAISystem.dll was not loaded at the init: checked at the first tick
static ICVar *s_pNGPATGVar = NULL;
static int s_nNGPATGCleared = 0;
static int s_nNGPATGLogged = 0;
static int s_nNGPATGPlantId = 0;   // the entity whose AI the test plants a stale target into

// The live AI objects and the puppets of one check (grown, never freed).
static void **s_ppNGPATGLive = NULL;
static int s_nNGPATGLiveCap = 0;
static unsigned char **s_ppNGPATGPuppets = NULL;
static int s_nNGPATGPuppetCap = 0;

//////////////////////////////////////////////////////////////////////
// The test's stale target: methods that pop one argument (thiscall, one int),
// as the object Navigate met. Slot 3 (GetPos) returns a position, slot 6
// (GetType) a type no AI object has; m_bEnabled is read at +0xFC.
static float s_afNGPATGPos[3] = { 0, 0, 0 };

class CNGPATGStale
{
public:
	virtual int NGPSlot0(int) { return 0; }
	virtual int NGPSlot1(int) { return 0; }
	virtual int NGPSlot2(int) { return 0; }
	virtual int NGPSlot3(int) { return (int)(INT_PTR)s_afNGPATGPos; }
	virtual int NGPSlot4(int) { return 0; }
	virtual int NGPSlot5(int) { return (int)(INT_PTR)s_afNGPATGPos; }
	virtual int NGPSlot6(int) { return 0x2A; }
	virtual int NGPSlot7(int) { return 0; }
	virtual int NGPSlot8(int) { return 0; }
	virtual int NGPSlot9(int) { return 0; }
	virtual int NGPSlot10(int) { return 0; }
	virtual int NGPSlot11(int) { return 0; }
	virtual int NGPSlot12(int) { return 0; }
	virtual int NGPSlot13(int) { return 0; }
	virtual int NGPSlot14(int) { return 0; }
	virtual int NGPSlot15(int) { return 0; }
	unsigned char m_aPad[0x200];
};
static CNGPATGStale s_NGPATGStale;

//////////////////////////////////////////////////////////////////////

static bool NGP_ATGReadable(const void *p, int n)
{
	return p && !IsBadReadPtr(p, n);
}

// The retail code checked; pszInfo gets a line for the log.
static void NGP_ATGCheck(char *pszInfo, int nInfoSize)
{
	s_bNGPATGFound = false;
	s_bNGPATGRetry = false;
	HMODULE hAI = GetModuleHandleA("CryAISystem.dll");
	if (!hAI)
	{
		s_bNGPATGRetry = true;
		_snprintf(pszInfo, nInfoSize, "waits: CryAISystem.dll not loaded yet, checked at the first frame");
		pszInfo[nInfoSize - 1] = 0;
		return;
	}
	if ((unsigned int)(INT_PTR)hAI != NGP_ATG_BASE)
	{
		_snprintf(pszInfo, nInfoSize, "off: CryAISystem.dll at %p, not at its image base 0x%08X", (void *)hAI, NGP_ATG_BASE);
		pszInfo[nInfoSize - 1] = 0;
		return;
	}
	for (int i = 0; i < (int)(sizeof(s_aNGPATGSigs) / sizeof(s_aNGPATGSigs[0])); i++)
	{
		const SNGPATGSig &s = s_aNGPATGSigs[i];
		const void *p = (const void *)(INT_PTR)s.nVA;
		if (!NGP_ATGReadable(p, s.nLen) || memcmp(p, s.aBytes, s.nLen) != 0)
		{
			_snprintf(pszInfo, nInfoSize, "off: CryAISystem.dll code at 0x%08X is not v1.4's", s.nVA);
			pszInfo[nInfoSize - 1] = 0;
			return;
		}
	}
	s_bNGPATGFound = true;
	_snprintf(pszInfo, nInfoSize, "on: CryAISystem.dll v1.4 matched");
	pszInfo[nInfoSize - 1] = 0;
}

void NGP_AITargetGuardInit(ISystem *pSystem, char *pszInfo, int nInfoSize)
{
	IConsole *pConsole = pSystem ? pSystem->GetIConsole() : NULL;
	if (pConsole && !s_pNGPATGVar)
		s_pNGPATGVar = pConsole->CreateVariable("ngp_ai_target_guard", "1", 0,
			"1: before the AI update, an AI's target that is no live AI object is cleared and logged.\n"
			"0: off, as the retail engine (test runs).");
	NGP_ATGCheck(pszInfo, nInfoSize);
}

bool NGP_AITargetGuardFound()
{
	return s_bNGPATGFound;
}

int NGP_AITargetGuardCleared()
{
	return s_nNGPATGCleared;
}

// The puppet behind an entity of the matched code, else NULL.
static unsigned char *NGP_ATGPuppetOf(IEntity *pEntity)
{
	IAIObject *pAI = pEntity ? pEntity->GetAI() : NULL;
	if (!s_bNGPATGFound || !NGP_ATGReadable(pAI, NGP_ATG_LOOSE + 4))
		return NULL;
	unsigned int nVT = *(unsigned int *)pAI;
	if (nVT != NGP_ATG_VT_PUPPET && nVT != NGP_ATG_VT_VEHICLE)
		return NULL;
	return (unsigned char *)pAI;
}

bool NGP_AITargetGuardPlantStale(IEntity *pEntity)
{
	if (!NGP_ATGPuppetOf(pEntity))
		return false;
	s_nNGPATGPlantId = pEntity->GetId();   // planted by the next tick, before its check
	return true;
}

//////////////////////////////////////////////////////////////////////

static bool NGP_ATGAddLive(void *p, int &n)
{
	if (n >= NGP_ATG_MAX_OBJECTS)
		return false;
	if (n >= s_nNGPATGLiveCap)
	{
		int nCap = s_nNGPATGLiveCap ? s_nNGPATGLiveCap * 2 : 1024;
		void **pp = (void **)realloc(s_ppNGPATGLive, nCap * sizeof(void *));
		if (!pp)
			return false;
		s_ppNGPATGLive = pp;
		s_nNGPATGLiveCap = nCap;
	}
	s_ppNGPATGLive[n++] = p;
	return true;
}

static bool NGP_ATGAddPuppet(unsigned char *p, int &n)
{
	if (n >= s_nNGPATGPuppetCap)
	{
		int nCap = s_nNGPATGPuppetCap ? s_nNGPATGPuppetCap * 2 : 256;
		unsigned char **pp = (unsigned char **)realloc(s_ppNGPATGPuppets, nCap * sizeof(unsigned char *));
		if (!pp)
			return false;
		s_ppNGPATGPuppets = pp;
		s_nNGPATGPuppetCap = nCap;
	}
	s_ppNGPATGPuppets[n++] = p;
	return true;
}

static int NGP_ATGCompare(const void *a, const void *b)
{
	unsigned int x = (unsigned int)(INT_PTR)*(void * const *)a;
	unsigned int y = (unsigned int)(INT_PTR)*(void * const *)b;
	return x < y ? -1 : (x > y ? 1 : 0);
}

static bool NGP_ATGIsLive(void *p, int nLive)
{
	return bsearch(&p, s_ppNGPATGLive, nLive, sizeof(void *), NGP_ATGCompare) != NULL;
}

// The live objects (m_Objects values and m_lstDummies) and the puppets among
// them; false when a node could not be read (then nothing is cleared).
static bool NGP_ATGCollect(unsigned char *pAISys, int &nLive, int &nPuppets)
{
	nLive = 0;
	nPuppets = 0;
	unsigned char *pHeader = *(unsigned char **)(pAISys + NGP_ATG_OBJECTS);
	if (!NGP_ATGReadable(pHeader, 0x18))
		return false;
	// depth-first over the tree; a red-black tree of N nodes is at most
	// 2 log2(N + 1) deep, the stack holds the pending right children
	unsigned char *aStack[128];
	int nTop = 0;
	unsigned char *pNode = *(unsigned char **)(pHeader + 4);
	int nVisited = 0;
	while (pNode || nTop > 0)
	{
		if (!pNode)
			pNode = aStack[--nTop];
		if (!NGP_ATGReadable(pNode, 0x18) || ++nVisited > NGP_ATG_MAX_OBJECTS)
			return false;
		void *pObj = *(void **)(pNode + 0x14);
		if (!NGP_ATGAddLive(pObj, nLive))
			return false;
		if (NGP_ATGReadable(pObj, 4))
		{
			unsigned int nVT = *(unsigned int *)pObj;
			if ((nVT == NGP_ATG_VT_PUPPET || nVT == NGP_ATG_VT_VEHICLE) && NGP_ATGReadable(pObj, NGP_ATG_LOOSE + 4)
				&& !NGP_ATGAddPuppet((unsigned char *)pObj, nPuppets))
				return false;
		}
		unsigned char *pRight = *(unsigned char **)(pNode + 0xC);
		if (pRight)
		{
			if (nTop >= (int)(sizeof(aStack) / sizeof(aStack[0])))
				return false;
			aStack[nTop++] = pRight;
		}
		pNode = *(unsigned char **)(pNode + 8);
	}
	unsigned char *pSentinel = *(unsigned char **)(pAISys + NGP_ATG_DUMMIES);
	if (!NGP_ATGReadable(pSentinel, 0xC))
		return false;
	unsigned char *pItem = *(unsigned char **)pSentinel;
	while (pItem != pSentinel)
	{
		if (!NGP_ATGReadable(pItem, 0xC) || ++nVisited > NGP_ATG_MAX_OBJECTS)
			return false;
		if (!NGP_ATGAddLive(*(void **)(pItem + 8), nLive))
			return false;
		pItem = *(unsigned char **)pItem;
	}
	qsort(s_ppNGPATGLive, nLive, sizeof(void *), NGP_ATGCompare);
	return true;
}

// "name" of the puppet's entity, else "?".
static const char *NGP_ATGName(unsigned char *pPuppet)
{
	IEntity *pEntity = (IEntity *)((IAIObject *)pPuppet)->GetAssociation();
	const char *psz = pEntity ? pEntity->GetName() : NULL;
	return psz ? psz : "?";
}

// What lies at a dangling pointer now: its first dword and, when that points
// into a module, the module and offset.
static void NGP_ATGDescribe(void *p, char *psz, int nSize)
{
	if (!NGP_ATGReadable(p, 4))
	{
		_snprintf(psz, nSize, "unreadable");
		psz[nSize - 1] = 0;
		return;
	}
	void *pVT = *(void **)p;
	MEMORY_BASIC_INFORMATION mbi;
	char szModule[MAX_PATH] = "";
	if (VirtualQuery(pVT, &mbi, sizeof(mbi)) && mbi.Type == MEM_IMAGE
		&& GetModuleFileNameA((HMODULE)mbi.AllocationBase, szModule, sizeof(szModule)))
	{
		const char *pszBase = strrchr(szModule, '\\');
		_snprintf(psz, nSize, "first dword %p = %s+0x%X", pVT, pszBase ? pszBase + 1 : szModule,
			(unsigned int)((unsigned char *)pVT - (unsigned char *)mbi.AllocationBase));
	}
	else
		_snprintf(psz, nSize, "first dword %p (no module)", pVT);
	psz[nSize - 1] = 0;
}

static void NGP_ATGReport(NGPAITargetGuardLogFn pLog, unsigned char *pPuppet, const char *pszField, void *p)
{
	s_nNGPATGCleared++;
	if (!pLog || s_nNGPATGLogged >= NGP_ATG_MAX_LOG)
		return;
	s_nNGPATGLogged++;
	char szWhat[160];
	NGP_ATGDescribe(p, szWhat, sizeof(szWhat));
	char szLine[512];
	_snprintf(szLine, sizeof(szLine), "[NGP] AITargetGuard: %s's %s %p is no live AI object (%s): cleared (%d so far)",
		NGP_ATGName(pPuppet), pszField, p, szWhat, s_nNGPATGCleared);
	szLine[sizeof(szLine) - 1] = 0;
	pLog(szLine);
}

void NGP_AITargetGuardTick(ISystem *pSystem, NGPAITargetGuardLogFn pLog)
{
	if (s_bNGPATGRetry)
	{
		char szInfo[256];
		NGP_ATGCheck(szInfo, sizeof(szInfo));
		if (pLog && !s_bNGPATGRetry)
		{
			char szLine[300];
			_snprintf(szLine, sizeof(szLine), "[NGP] AITargetGuard %s", szInfo);
			szLine[sizeof(szLine) - 1] = 0;
			pLog(szLine);
		}
	}
	IAISystem *pAISystem = pSystem ? pSystem->GetAISystem() : NULL;
	if (!s_bNGPATGFound || !pAISystem)
		return;
	unsigned char *pAISys = (unsigned char *)pAISystem;   // CAISystem : IAISystem, one base
	// The test's stale target, before the check: ISystem::Update runs the AI
	// right after this tick, so with the guard on the check below clears it
	// first, with the guard off the AI update meets it (the red run).
	if (s_nNGPATGPlantId)
	{
		IEntitySystem *pEntities = pSystem->GetIEntitySystem();
		unsigned char *p = NGP_ATGPuppetOf(pEntities ? pEntities->GetEntity(s_nNGPATGPlantId) : NULL);
		if (p)
			*(void **)(p + NGP_ATG_TARGET) = &s_NGPATGStale;
		s_nNGPATGPlantId = 0;
	}
	if (s_pNGPATGVar && s_pNGPATGVar->GetIVal() && NGP_ATGReadable(pAISys, NGP_ATG_OBJECTS + 4))
	{
		int nLive = 0, nPuppets = 0;
		if (NGP_ATGCollect(pAISys, nLive, nPuppets))
		{
			for (int i = 0; i < nPuppets; i++)
			{
				unsigned char *p = s_ppNGPATGPuppets[i];
				void *pTarget = *(void **)(p + NGP_ATG_TARGET);
				if (pTarget && !NGP_ATGIsLive(pTarget, nLive))
				{
					NGP_ATGReport(pLog, p, "attention target", pTarget);
					// as SetAttentionTarget(0), without its GetType on the old target
					*(void **)(p + NGP_ATG_TARGET) = NULL;
					*(p + NGP_ATG_LIVE) = 0;
					if (*(p + NGP_ATG_SIGNALS))
						*(p + NGP_ATG_REEVALUATE) = 1;
				}
				void *pPrev = *(void **)(p + NGP_ATG_PREV);
				if (pPrev && !NGP_ATGIsLive(pPrev, nLive))
				{
					NGP_ATGReport(pLog, p, "previous target", pPrev);
					*(void **)(p + NGP_ATG_PREV) = NULL;
				}
				void *pLastOp = *(void **)(p + NGP_ATG_LASTOP);
				if (pLastOp && !NGP_ATGIsLive(pLastOp, nLive))
				{
					NGP_ATGReport(pLog, p, "last operation result", pLastOp);
					*(void **)(p + NGP_ATG_LASTOP) = NULL;
				}
				void *pLoose = *(void **)(p + NGP_ATG_LOOSE);
				if (pLoose && !NGP_ATGIsLive(pLoose, nLive))
				{
					NGP_ATGReport(pLog, p, "loose attention target", pLoose);
					*(void **)(p + NGP_ATG_LOOSE) = NULL;
					*(p + NGP_ATG_LOOSE_ON) = 0;
				}
			}
		}
		else if (pLog && s_nNGPATGLogged < NGP_ATG_MAX_LOG)
		{
			s_nNGPATGLogged++;
			pLog("[NGP] AITargetGuard: the AI system's objects could not be read; nothing checked this frame");
		}
	}
}
