//////////////////////////////////////////////////////////////////////
// [NGP] AI target guard (CRYGAME_DLL_SPEC section 125).
//
// Retail CryAISystem.dll v1.4 (image base 0x31000000): CPuppet::Update calls
// Navigate(m_pAttentionTarget), which calls GetPos / GetType through the
// target's vtable (the loose attention target's, when the puppet has one).
// A target freed while a puppet still points at it, its memory handed to an
// object of another class, runs that class's method instead; one that pops
// an argument leaves esp 4 bytes off and Navigate returns with esi / ebx
// wrong: 0xC0000005 at CryAISystem.dll+0x48FD5 reading 0x1BC (2026-11-22,
// River). The code that frees such a target is not known.
//
// Before the AI update, every puppet's and AI vehicle's attention target,
// previous target, last operation result and loose attention target are
// looked up among the live AI objects (CAISystem's object multimap and dummy
// list); one that is not there is cleared as CPuppet::OnObjectRemoved clears
// a removed object, with a log line naming the puppet, the field and the
// vtable now at the pointer (its module), which tells what took the memory.
// Read off the retail code by signature; without the exact code it does
// nothing. ngp_ai_target_guard 0 turns it off (red test runs; not saved).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_AI_TARGET_GUARD_H
#define NGP_AI_TARGET_GUARD_H

struct ISystem;
struct IEntity;

typedef void (*NGPAITargetGuardLogFn)(const char *pszLine);

// From CXGame::Init: the cvar and the signature check. pszInfo gets a line
// for the log.
void NGP_AITargetGuardInit(ISystem *pSystem, char *pszInfo, int nInfoSize);

// From CXGame::Update, right before ISystem::Update (which steps the physics,
// then updates the AI): the check, the dangling pointers cleared and logged.
void NGP_AITargetGuardTick(ISystem *pSystem, NGPAITargetGuardLogFn pLog);

// True when the retail code matched (the guard can run).
bool NGP_AITargetGuardFound();

// Pointers cleared since the start.
int NGP_AITargetGuardCleared();

// Test only (Game:NGPAITargetGuardTest, -DEVMODE): at the next tick, before
// its check, the attention target of pEntity's puppet becomes an object of
// CryGame whose methods pop one argument each -- what Navigate met on
// 2026-11-22. True when pEntity has a puppet of the matched code.
bool NGP_AITargetGuardPlantStale(IEntity *pEntity);

#endif // NGP_AI_TARGET_GUARD_H
