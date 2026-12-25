// Valcrest Techniques, first test (#146 idea 1a): Sorin's distant cut as an item in his B slots that levels up.
// Rules and numbers: sorin_technique_core.h. Code: sorin_gear.cpp (the item check lives there already).
//
// Off unless user_data/mod_sorin_tech.toml has `enabled = true` (read once at start). The file's other keys are for
// tests: growth = "use" | "copies", test_xp_per_use = N (instead of the placeholder), test_power_step_pct = N.
// Local only: only his own PC works out his damage (#79), and the experience is in his own save. Host-synced: no.
#pragma once

#include <cstdint>
#include <filesystem>

#include "sorin_technique_core.h"

namespace harmony::sorin_technique {

// Startup: reads user_data/mod_sorin_tech.toml.
void Init(const std::filesystem::path& user_data_root);

// The test is switched on (the data build may still lack the item: then nobody can hold one).
bool On();

// Game thread, this machine's Sorin just used `move`. When the test is on: gives him his first copy of the item,
// adds experience while it sits in a B slot, and returns what the move's power is multiplied by (1 = as today).
float OnUse(Move move);

}  // namespace harmony::sorin_technique
