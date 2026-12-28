// Curses in a running stage (rules and numbers: curses_core.h). Host-synced: the set travels with the host's other rules
// (ModSettings::curses, mod_tiers). It is chosen before a stage and never saved; there is no menu for it yet.
#pragma once

#include <cstdint>
#include <string>

#include "curses_core.h"

struct PPCContext;

namespace harmony::curses {

// Game thread. The curses that count right now: none outside a stage, in Survival and in the solo stages the game marks as special.
Set Active(uint8_t* base);
// Whether this change of a player's HP is refused (No Healing). Only for this PC's own player: the others' HP comes from their game.
bool Refuses(PPCContext& ctx, uint8_t* base, uint32_t game_player, double hp_change);
double OnDamage(uint8_t* base, double damage);  // what a hit on a player does (Cruel Foes)

std::string DescribeForTest(uint8_t* base);

}  // namespace harmony::curses
