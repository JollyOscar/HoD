#pragma once

#include <cstdint>

struct PPCContext;

namespace harmony::custom_skills {

// Called before the game works out the power of a shot or skill (sub_82533878: r3 kind, r4 id, r5 owner
// handle, r6 level): puts the +1 / +2 skill the owner really used in r4 (and its
// kind in r3), and for this machine's player its own level in r6 (counted from 0).
void BeforeSkillPower(PPCContext& ctx, uint8_t* base);
// Called right after it: ends what BeforeSkillPower set up for that one call.
void AfterSkillPower();

// Mastery XP is about to be added (sub_8245D008: skill type, id of the vanilla skill) -> the id that gets it:
// the +1 / +2 skill the hit really came from.
uint32_t MasteryId(uint32_t kind, uint32_t id);

// Test bots: swap the skill on the B button in the middle of a stage (same vanilla skill only, no sprites load).
void TestWear(uint32_t gid);

}  // namespace harmony::custom_skills
