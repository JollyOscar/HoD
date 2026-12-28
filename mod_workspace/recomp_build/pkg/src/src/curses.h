// Curses in a running stage (rules and numbers: curses_core.h). Host-synced: the set travels with the host's other rules
// (ModSettings::curses, mod_tiers). It is chosen before a stage (curses_page.h) and never saved.
#pragma once

#include <cstdint>
#include <string>

#include "curses_core.h"

struct PPCContext;

namespace harmony::curses {

// Game thread. The curses that count right now: none outside a stage, in Survival and in the solo stages the game marks as special.
Set Active(uint8_t* base);
// The same while the stage is still loading.
Set ActiveWhileLoading(uint8_t* base);
// Whether this change of a player's HP is refused (No Healing). Only for this PC's own player: the others' HP comes from their game.
bool Refuses(PPCContext& ctx, uint8_t* base, uint32_t game_player, double hp_change);
// Cruel Foes: the finished damage of a hit on a player, after DEF and only for hits that land (sub_8245F478, damage_meter.cpp).
double OnDamage(uint8_t* base, double damage);

std::string DescribeForTest(uint8_t* base);

}  // namespace harmony::curses
