#pragma once

#include <cstdint>

#include "sorin_skills_core.h"

struct PPCContext;

// Sorin's skills level up with use, like the other hunters' subweapons, and show on the game's own skill page:
// see sorin_skills.cpp.
namespace harmony::sorin_skills {

// This machine's own Sorin: the level (1..9) his save holds.
int Level(Skill s);

// Inside the step of the page his skills are on, with one of them selected: A does nothing there.
bool HidesPress(uint32_t button);

// A hit of this skill landed (any thread): one hit is one use, as for every skill of the game.
void CountHit(Skill s);
// Game thread, after his step: hands the counted hits to the game's own XP function. `handle` = the player's.
void AddXp(PPCContext& ctx, uint8_t* base, uint32_t handle);

}  // namespace harmony::sorin_skills
