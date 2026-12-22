// Dual crushes keep up with Hard+, Legend and Endless (see crush_scale_core.h for the rule).
//
// Host-synced by what it reads: the loaded stage's tier and the Endless wave are the same on every
// client, and each client works out crush hits on its own copy of an enemy.
#pragma once

#include <cstdint>

namespace harmony::crush_scale {

// Every frame (mod_extras, next to endless::SetScaling): the loaded stage and the Endless run.
// tier / start_tier: 0 Normal .. 3 Legend; wave 0 = no run.
void SetStage(int chapter, int tier, int wave, int start_tier);

// damage_meter.cpp's sub_8245F3C8 hook: the game's hit handler for `enemy` is about to work out the
// damage of the attack behind `attack_handle`.
void OnAttack(uint8_t* base, uint32_t enemy, uint32_t attack_handle);

}  // namespace harmony::crush_scale
