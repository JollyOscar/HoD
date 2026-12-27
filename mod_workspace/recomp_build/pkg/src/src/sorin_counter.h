// Sorin's counter draw (#146 idea 5): Down + B raises the sheathed sword before him (animations 140 / 141); a hit in that moment does no harm and is
// answered by two free slashes. Rules and numbers: sorin_counter_core.h. Code: sorin_moves.cpp.
//
// On for everyone. user_data/mod_sorin_counter.toml with `enabled = false` (read once at start, by sorin_moves::Init)
// switches it off: crouch + B is his dash cut again. Other key, for tests only: test_window = seconds
// (instead of the proposal, 0.05..5), so a bot can stand in the stance and walk into a hit.
// Local only: his own PC catches the hits on him (the dash cut's "ignore this hit" path in mod_tiers.cpp) and
// friends see a perfect draw packet with the counter's own pose (138), and the stance from a packet of its own (Fx::kGuard). Display only. Host-synced: no.
#pragma once

#include <filesystem>

#include "sorin_counter_core.h"

namespace harmony::sorin_counter {

// Startup: reads user_data/mod_sorin_counter.toml.
void Init(const std::filesystem::path& user_data_root);

// Not switched off by the file. The move list (sorin_movelist.cpp) shows Down + B only while this is true.
bool On();

// How long the stance catches hits: the proposal, or the file's test_window.
float Window();

}  // namespace harmony::sorin_counter
