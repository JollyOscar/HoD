// Sorin's counter draw, a test (#146 idea 5): crouch + B holds the hilt; a hit in that moment does no harm and is
// answered by a free perfect draw. Rules and numbers: sorin_counter_core.h. Code: sorin_moves.cpp.
//
// Off unless user_data/mod_sorin_counter.toml has `enabled = true` (read once at start, by sorin_moves::Init). With
// it off nothing changes: crouch + B is his dash cut as before. Other key, for tests only: test_window = seconds
// (instead of the proposal, 0.05..5), so a bot can stand in the stance and walk into a hit.
// Local only: his own PC catches the hits on him (the dash cut's "ignore this hit" path in mod_tiers.cpp) and
// friends see a plain perfect draw packet. No data build flag: it adds no item, text or picture. Host-synced: no.
#pragma once

#include <filesystem>

#include "sorin_counter_core.h"

namespace harmony::sorin_counter {

// Startup: reads user_data/mod_sorin_counter.toml.
void Init(const std::filesystem::path& user_data_root);

// The test is switched on. For #150's move list: list "Down + B, Counter draw" only while this is true.
bool On();

// How long the stance catches hits: the proposal, or the file's test_window.
float Window();

}  // namespace harmony::sorin_counter
