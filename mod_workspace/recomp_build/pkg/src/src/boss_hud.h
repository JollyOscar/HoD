// Boss HP bar (v3 extras, local only: no packets, nothing host-synced).
//
// Every client simulates the boss, so each one reads its own copy: the enemy object's current HP
// is a big-endian f32 at +152 and its max HP at +156 (max already includes the co-op HP scaling,
// e.g. Ch1 Gergoth 1200 x 1.4 = 1680 with 2 players). Found with the boss_hp_probe bot scenario
// (2026-12-19); host and guest read identical values.

#pragma once

#include <cstdint>
#include <string>

struct ImGuiIO;

namespace harmony::boss_hud {

// Game thread, from the actor update loop (enemy_speed.cpp), for every enemy object.
// `name` is its EnemyParam codename. Cheap; does nothing outside a stage.
void OnEnemyUpdate(uint8_t* base, uint32_t obj, const std::string& name);

// True when `name` (EnemyParam codename) is one of chapter `chapter`'s boss forms (1..11).
bool IsBossForm(int chapter, const std::string& name);

// The chapter's boss, "" outside 1..11.
const char* BossName(int chapter);

// True while enemy updates are wanted (in a stage with the bar enabled or the test driver on).
bool Wanted();

// Game thread: the local player's position (same world space as enemies).
void OnLocalPlayerPos(float x, float y);

// Settings (persisted by mod_extras in its extras TOML). Atomic: the game thread reads them.
bool Enabled();
void SetEnabled(bool on);
bool ShowNumbers();
void SetShowNumbers(bool on);

// ImGui thread: height (px) the bar takes at the bottom centre this frame (0 when hidden), so
// notices can sit above it.
float ReservedBottom();

// ImGui thread: draws the bar (bottom centre) when a boss is engaged.
void Draw(ImGuiIO& io);

// Test bed: the tracked boss has taken damage (or a later form is up).
bool TestBossHurt();
// Test bed: on the next update, sets the tracked boss's current HP (only while the driver is on).
void TestSetBossHp(float hp);
// Test bed: same, as a fraction of the boss form's max HP (0.52 = just above Gergoth's 50% HP lock).
void TestSetBossHpFrac(float frac);
void TestDummy(bool on);  // the boss gets its full HP back on every update: a target that never dies
// Test bed: the tracked boss's HP / max HP (1 when no boss is tracked).
float TestBossHpFrac();
// Test bed: the tracked boss's form (0 = first, -1 = none alive).
int TestBossForm();
// Test bed: the boss's last form is at 0 HP.
bool TestBossDown();
// Test bed: the bar's boss's live position.
bool TestBossPos(float* x, float* y);

// Test bed: one line describing the tracked boss, the bar's visibility and the biggest enemies.
std::string DescribeForTest();

}  // namespace harmony::boss_hud
