// harmonyrecomp - Stage results card + run stats log (display and local logging only).
//
// Each client measures only its own player during a stage: character, deaths (Skeleton form),
// damage taken (HP lost through ModifyHP), healing items used (the equipped consumable's count
// going down), clear time and how long the boss fight took (from the game's boss BGM slot until
// the boss chest leaves its idle state). When the stage ends the numbers go to the party over the
// extras sideband (UDP 47662, packet type 7), every client shows the whole party on a results
// card (F6 > Expansion toggle), and one line per stage is appended to
// <user_data>/hrmod/run_stats.tsv. Nothing here changes gameplay.

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

struct PPCContext;

namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace harmony::run_stats {

// Loads <user_data>/run_stats.toml (card toggle); the log goes to <user_data>/hrmod/run_stats.tsv.
void Init(const std::filesystem::path& user_data_root);
void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context);
// Writes the pending stage line (if any) and drops the card.
void Shutdown();

// stage_flow.cpp: gameplay started (stage state 11).
void OnStageStarted(int chapter, bool is_hard, bool is_solo, bool is_survival);
// stage_flow.cpp: the stage ended. result: 1 = boss clear, 2 = failed (wipe / time out),
// 3 = aborted by a mod restart / return to lobby.
void OnStageEnded(int result);
// mod_tiers.cpp: the boss chest left its idle state (the boss went down).
void OnBossDown();
// jukebox.cpp (UpdateBGM), every frame: the game's boss BGM slot is active.
void OnBgmTick(bool boss_music);
// jukebox.cpp (UpdateBGM), every frame in menus and stages: resends and finalizes results.
void Tick();
// mod_tiers.cpp (sub_82446AD8 hook), every frame for the local player.
void OnLocalPlayerTick(uint32_t game_player);

// mod_tiers.cpp ModifyHP hook (sub_8244E268): measure this call? (local player, in a stage)
bool WantsHpChange(uint32_t game_player);
// The player's current HP (its character object's GetHP, vtable +660), or -1 if unreadable.
// Saves and restores ctx.
float ReadPlayerHp(PPCContext& ctx, uint8_t* base, uint32_t game_player);
void OnHpChanged(float before, float after);

// mod_extras.cpp: a run stats packet (extras sideband type 7) arrived.
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);

// F6 > Expansion: show the results card when a stage ends (default on). The TSV log is always on.
bool ShowCard();
void SetShowCard(bool show);
void DrawMenuSection();

}  // namespace harmony::run_stats
