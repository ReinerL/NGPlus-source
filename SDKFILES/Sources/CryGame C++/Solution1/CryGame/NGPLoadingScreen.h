//////////////////////////////////////////////////////////////////////
// [NGP] NGPlus loading screen: CryGame draws the level loading screen
// itself (map, brief, picture, character, tips, progress bar) instead of
// CrySystem's console, which stretches a 4:3 picture over the screen.
//
// The vanilla code drives the console's loading screen with three calls:
// SetLoadingImage at the start, ResetProgressBar(range) and ResetProgressBar(0)
// at the end, ShowConsole around it. CryGame routes its own calls of those
// through NGP_LoadingImage / NGP_LoadingProgress / NGP_LoadingShowConsole.
// When the NGPlus screen takes a load (single player, not the editor, the
// NGPlus Options toggle on, Lua's NGP_LoadingScreen_Info gave the data), the
// console keeps a range of 0 and stays hidden, so it draws nothing; every
// IConsole::TickProgressBar still calls IGame::UpdateDuringLoading (retail
// CrySystem 0x3651EC61), where NGP_LoadingTick draws CryGame's own frames.
// Frames the game draws before the load ends (the client connecting after
// the server loaded) get the screen on top (NGP_LoadingOverlay). Otherwise
// every call goes to the console unchanged.
// See Mods/FarCryNGPlus/specs/LOADING_SCREEN_SPEC.md and CRYGAME_DLL_SPEC.md 57.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_LOADING_SCREEN_H
#define NGP_LOADING_SCREEN_H

class CXGame;
struct IFunctionHandler;
struct IScriptObject;

// IConsole::SetLoadingImage of a level load (szLevel: the level's name).
void NGP_LoadingImage(CXGame *pGame, const char *szLevel, const char *szTexture);
// IConsole::ResetProgressBar: a range starts a stage, 0 ends the load.
void NGP_LoadingProgress(CXGame *pGame, int nRange);
// IConsole::ShowConsole during a load: the console stays hidden under the
// NGPlus screen.
void NGP_LoadingShowConsole(CXGame *pGame, bool bShow);
// CXGame::Load: the save the next load reads (empty when done).
void NGP_LoadingSetSave(const char *szSaveFile);
// CXGame::UpdateDuringLoading: one tick of a load.
void NGP_LoadingTick(CXGame *pGame);
// CXGame::Update, before RenderEnd: the screen over the frame while a load
// is not finished (or while a preview runs).
void NGP_LoadingOverlay(CXGame *pGame);
// CXGame::Update: true right after RenderBegin, false right after RenderEnd
// (no own frame inside the game's frame).
void NGP_LoadingGameFrame(bool bOpen);
bool NGP_LoadingActive();

// Game:NGPLoadingScreenStats() -> table (autotests).
int NGP_LoadingScriptStats(CXGame *pGame, IFunctionHandler *pH);
// Game:NGPLoadingScreenPreview(level [, save [, progress]]) shows the screen
// over normal frames until called without arguments (autotests, layout work).
int NGP_LoadingScriptPreview(CXGame *pGame, IFunctionHandler *pH);
// Game:NGPLoadingScreenShots(prefix, p1 [, p2 ...]): during the next load,
// a screenshot <prefix>_<i>.tga of the first own frame at progress >= p_i.
int NGP_LoadingScriptShots(CXGame *pGame, IFunctionHandler *pH);

#endif // NGP_LOADING_SCREEN_H
