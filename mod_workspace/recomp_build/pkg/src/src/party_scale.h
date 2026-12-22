// Party-size boss scaling (v3.2.1, host-synced setting `party_boss_scaling`): bosses get a little
// extra HP per player in the stage, on top of the game's own co-op scaling. Math and numbers in
// party_scale_core.h. Each client scales its own copy of the boss (endless.cpp HP tracking, the
// same path as Endless waves), from the game's own player slots, so every machine agrees.
#pragma once

#include <cstdint>
#include <string>

namespace harmony::party_scale {

// Game thread, once per actor update loop (enemy_speed.cpp): counts the players in the stage and
// updates the boss multiplier from the host's (or local) setting.
void OnUpdateLoop(uint8_t* base);
// Boss HP multiplier for this frame (1.0 when off, solo or outside a stage).
float BossMult();
// Players counted in the stage on the last update loop (0 outside a stage).
int PlayersInStage();
// True for every form of the loaded chapter's boss (boss_hud's list).
bool IsBoss(const std::string& name);

// Which of the game's player slots (0..5) holds this player object, -1 = none. Game thread.
int SlotOf(const uint8_t* base, uint32_t player);

// The outfit colour (0..7) a player in the stage is really drawn in. Online the game never lets two
// players of one character share an outfit: the second gets another one than their save asks for.
struct Worn {
  int char_id = 0, outfit = -1;  // -1 = nobody in this slot
  bool local = false;
  bool operator==(const Worn&) const = default;
};
Worn WornBy(const uint8_t* base, int slot);  // slot 0..5. Game thread.

// Bot tests: shows the player in this slot in another outfit (0..7) on this PC only, -1 = back.
void TestWear(uint8_t* base, int slot, int outfit);

std::string DescribeForTest();

}  // namespace harmony::party_scale
