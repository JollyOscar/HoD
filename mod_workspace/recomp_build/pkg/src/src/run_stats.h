// harmonyrecomp - Stage results card + run stats log (display and local logging only).
//
// Each client measures only its own player during a stage: character, deaths (Skeleton form),
// damage taken (HP lost through ModifyHP), healing items used (the equipped consumable's count
// going down), clear time and how long the boss fight took (the damage meter's first boss hit
// until the boss goes down). When the stage ends the numbers go to the party over the
// extras sideband (UDP 47662, packet type 8; type 7 is the damage meter): once when the boss goes
// down, so the MVP card (damage_meter.cpp) can show them next to the damage dealt, and again with
// the final numbers when the stage ends. A stage that ends without an MVP card (wipe, time-out)
// gets this module's own results card instead; both follow the MVP card's F6 toggle. One line per
// stage, damage dealt included, is appended to <user_data>/hrmod/run_stats.tsv. Nothing here
// changes gameplay, so it is not host-synced.

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct PPCContext;

namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace harmony::run_stats {

// The log goes to <user_data>/hrmod/run_stats.tsv.
void Init(const std::filesystem::path& user_data_root);
void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context);
// Writes the pending stage line (if any) and drops the card.
void Shutdown();

// stage_flow.cpp: gameplay started (stage state 11).
void OnStageStarted(int chapter, bool is_hard, bool is_solo, bool is_survival);
// stage_flow.cpp: the stage ended. result: 1 = boss clear, 2 = failed (wipe / time out),
// 3 = aborted by a mod restart / return to lobby.
void OnStageEnded(int result);
// The boss went down: boss_hud.cpp (last form at 0 HP, same moment as the MVP card) or
// mod_tiers.cpp (the boss chest left its idle state), whichever comes first.
void OnBossDown();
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

// The running (or last) stage's party for the MVP card: the local row live, teammates as their
// last packet said. vip 0 = this client.
struct PartyRow {
  uint32_t vip = 0;
  bool local = false;
  std::string name;
  const char* character = "?";
  int deaths = 0;
  uint32_t damage_taken = 0;
  int heals = 0;
  uint32_t stage_ms = 0;  // stage start -> boss down (or the stage end)
  bool dealt_known = false;  // damage dealt / kills below are valid (teammate's packet or our meter)
  float boss_damage = 0.0f, total_damage = 0.0f;
  int kills = 0;
};
std::vector<PartyRow> PartySnapshot();

// "Alucard" for 2 and so on, as the log names them; "?" for anything else.
const char* CharacterName(int id);

// F6 > Expansion: what the cards show, where the log is, and a button for the last stage's card.
void DrawMenuSection();

}  // namespace harmony::run_stats
