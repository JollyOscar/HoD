#pragma once

#include <cstdint>

struct PPCContext;

namespace harmony::skill_levels {

// The item category of the skill that gets the experience of a hit (sub_8245D008: r4 kind, r5 id), 0 = none.
uint32_t CategoryOfHit(uint32_t character, uint32_t kind, uint32_t id);

// Whether this character's skill goes past level 9 (item category, id in it).
bool Covers(uint32_t character, uint32_t category, uint32_t id);

// The level of a use-levelled skill that has reached the game's level 9: 9..15, as far as this player has unlocked them.
int Level(uint32_t character, uint32_t id);

// A hit is about to give a covered skill experience (sub_8245D008). True = it is past what the game itself counts,
// `add` was used to work out how much a hit gives, and the experience has been added here.
// `add(id)` runs the game's own add for the slot `id` of the same character.
bool AddXp(uint32_t character, uint32_t category, uint32_t id, void (*add)(void* arg, uint32_t id), void* arg);

// While it exists, the shots made are of the skill a player asked for (sub_8244CA98: r5 kind, r4 id).
class Casting {
 public:
  Casting(uint32_t request_kind, uint32_t id);
  ~Casting();
  Casting(const Casting&) = delete;
  Casting& operator=(const Casting&) = delete;
};

// Before the game works out the power of a shot (sub_82533878: r3 kind, r4 id, r5 owner handle, r6 level from 0).
void BeforePower(PPCContext& ctx, uint8_t* base);

// A player was hit (sub_8244BF10: r3 player, f1 damage). Each soul of Soul Steal comes back as a hit of -1: more from level 10 on.
void BeforeHit(PPCContext& ctx, uint8_t* base);

// Once a frame: takes the +1 / +2 skills of older versions out of a save that still has them (retired_skills_core.h).
void OnMainLoopTick(uint8_t* base);

// Test bots: a skill at `level`, `less` experience short of it; 0 = locked past 9, 1 = Hard+, 2 = Legend unlocked, -1 = as saved.
bool TestSetLevel(uint32_t character, uint32_t category, uint32_t id, int level, uint32_t less);
void TestUnlock(int tier);

}  // namespace harmony::skill_levels
