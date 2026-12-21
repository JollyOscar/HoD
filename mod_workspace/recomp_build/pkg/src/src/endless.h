// Endless mode (v3.1): Boss Rush that never ends. The host's Boss Rush route (Start Ch -> End Ch)
// loops; every boss beaten is a wave, and each wave makes the enemies that follow stronger on top
// of the tier (see endless_core.h for the numbers). The run ends when a stage fails (party wipe,
// time-out, quitting the stage) or the host stops it; then a scoreboard card sums up the whole run
// per player (damage, boss damage, kills, deaths, damage taken, heals) from the MVP card's and the
// stage results' numbers, which every client already shares on the extras sideband.
//
// Host-synced: the wave rides in the Boss Rush state packet (extras sideband type 4), so every
// client scales its own copy of each enemy the same way. Run state and the HUD live in
// mod_extras.cpp (the Boss Rush code); this module holds the scaling the hooks read and the
// scoreboard.
#pragma once

#include <cstdint>
#include <string>

struct ImGuiIO;

namespace harmony::endless {

// ---- Scaling (read by the game-thread hooks; lock-free) ----
// wave 0 = off. Set every frame by mod_extras from the (host's or mirrored) Boss Rush state and
// the stage this machine has loaded (chapter, tier 0 Normal .. 3 Legend) and the run's start tier
// (its Difficulty pick): the multipliers below are the wave curve over the start tier, with the
// loaded stage tier's own boost taken out (endless_core.h ForStage).
void SetScaling(int wave, int chapter, int tier, int start_tier);
int Wave();
// True while the run (or party-size boss scaling) scales enemy HP, and also afterwards while enemies
// scaled by it still exist:
// the update loop keeps calling OnEnemyUpdate so a run ended mid-stage puts their HP back to x1.
bool HpTracking();
float EnemyHpMult();
float EnemyAtkMult();    // mod_tiers.cpp TakeDamage hook (sub_8244BF10)
float EnemySpeedMult();  // enemy_speed.cpp update loop, times the tier's speed
// enemy_speed.cpp update loop, for every enemy object before it updates: keeps its HP and max HP
// (+152/+156) at the wave's multiplier times `extra` (party-size boss scaling: party_scale.h; 1 for
// regular enemies).
void OnEnemyUpdate(uint8_t* base, uint32_t obj, float extra = 1.0f);

// ---- Run scoreboard ----
struct RunSummary {
  int waves_cleared = 0;  // bosses beaten
  int wave = 0;           // the wave the run ended on
  int loop = 0;
  int tier_mode = 0;      // loot tier the run ended on, 0 Normal .. 3 Legend
  int start_tier = 0;     // the Difficulty the run started on
  uint32_t total_ms = 0;
  int last_chapter = 0;
  bool new_best = false;
  std::string reason;     // "stage failed", "stopped by the host", ...
};
void OnRunStarted();
// A stage started (stage_flow lifecycle event 1): the previous stage's numbers go into the run.
void OnStageStarted();
// The run ended: numbers keep coming in for a few seconds, then the card opens.
void OnRunEnded(const RunSummary& summary);
bool RunActive();
// Game thread, every frame (mod_extras OnMainLoopTick): samples the MVP card / stage results.
void Tick();

// The card (HUD toggle, saved in the extras TOML by mod_extras).
bool CardEnabled();
void SetCardEnabled(bool on);
void ShowLastCard();  // F6 button: the last run's card again
bool HaveLastCard();
void Draw(ImGuiIO& io);

std::string DescribeForTest();

}  // namespace harmony::endless
