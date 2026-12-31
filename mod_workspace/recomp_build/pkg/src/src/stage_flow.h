// harmonyrecomp - Stage Flow Control (Mid-Stage Restart, Return to Lobby, Post-Boss Quick Farm)
//
// Coordinates clean, room-preserving stage transitions for both Solo and Online/LAN Co-op:
//   1. Mid-Stage Restart Current Stage (Host / Solo): cleanly aborts CSceneGame (reason = 0,
//      Native Packet Type 7 in Co-op), preserves the online room via XSessionEnd, auto-readies
//      every player in the lobby, and relaunches the exact same chapter & difficulty.
//   2. Mid-Stage Return Everyone to Lobby (Host / Solo): cleanly brings the entire party back
//      to Co-op Lobby (or Solo Chapter Select) without closing the room or disconnecting peers,
//      optionally running native Auto-Save so mid-stage pickups (gold/souls/chests) are kept.
//   3. Post-Boss Quick Farm (Host / Solo): after clearing a boss, offers a 1-press Replay option
//      (F5, controller [Y], or F6 > Gameplay) that strictly runs HoD's full native Auto-Save
//      first so 100% of boss chest loot, gold, souls, mastery XP, and clear flags are saved to
//      disk before automatically relaunching everyone into the exact same chapter.

#pragma once

#include <cstdint>
#include <filesystem>

namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace harmony::stage_flow {

// Initialize persisted preferences (<user_data>/stage_flow.toml).
void Init(const std::filesystem::path& user_data_root);

// Bind virtual UDP port 47661 for Co-op stage control sync (call after netplay::Startup()).
void StartNetSync();

// Initialize / shut down the unintrusive floating Post-Boss Quick Farm & transition HUD.
void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context);
void Shutdown();

// User-facing actions (safe to call from UI thread or keybinds).
bool RequestMidStageRestart();
bool RequestReturnToLobby();
bool RequestPostBossQuickFarm();
// v3 Boss Rush: auto-saves (if on Results), advances chapter in Lobby/Solo Prep to next_chapter
// (1..11) + difficulty is_hard, auto-readies Co-op peers, and launches the next boss chapter.
// skip_lobby (host / solo, from Results or a stage): go from Results straight to the stage, the party too
// (lobby_skip_core.h). A player it doesn't work out for (a guest that never answers) goes through the lobby pass.
bool RequestAdvanceToChapter(int next_chapter, bool is_hard, bool skip_lobby = false);
// Lobby countdown (lobby_countdown.h), host: everybody back to the lobby and ready, then the lobby's own chapter starts.
bool RequestLobbyStart();
// That start is on its way, on the host and on a guest that was told.
bool LobbyStarting();
// Guest: the host isn't starting after all.
void DropLobbyStart();
// Host: tells the guests again, from a page where no lobby step does.
void RepeatHostCommand();
// The lobby skip can happen for at least one kind of player in this build (F6 shows its setting only then).
bool LobbySkipBuilt();
void CancelPendingTransition();

// Live screen & stage telemetry for v3 Extras (Loot Viewer, Loadouts, Boss Rush).
bool IsInStage();
bool IsInMenusOrLobby();
// Co-op lobby (host or guest) or solo stage-select prep screen.
bool IsInLobby();
bool IsOnResultsScreen();
// Page 39 main menu is updating (read by the dev test driver).
bool IsOnMainMenu();
// 1 = co-op host lobby, 2 = co-op guest lobby, 3 = solo chapter prep, 0 = none of them.
int LobbyKind();
int CurrentStageState();
int CurrentStageChapter();
bool CurrentStageIsHard();
bool CurrentStageIsSolo();
// Guest only: the chapter/difficulty the host's Boss Rush asked for, from the moment the command
// arrives until the next stage reaches gameplay (90 s max). False when there is none.
bool GuestRushTarget(int* chapter, bool* is_hard);
// The last stage that ended was ended by the mod itself (restart, return to lobby, Boss Rush
// skip), not failed by the party. Valid from the stage-end lifecycle event on.
bool LastStageEndedByMod();

// Hotkey handler for F5: triggers Post-Boss Quick Farm ONLY when on the Post-Boss Results screen.
void QuickFarmHotkey();

// Persisted preferences.
bool SavePickupsOnReturn();
void SetSavePickupsOnReturn(bool enabled);
bool ShowPostBossPrompt();
void SetShowPostBossPrompt(bool enabled);
bool AllowControllerYQuickFarm();
void SetAllowControllerYQuickFarm(bool enabled);

// Draw the "Stage Control & Quick Farm" section inside F6 > Gameplay.
void DrawMenuSection();

}  // namespace harmony::stage_flow
