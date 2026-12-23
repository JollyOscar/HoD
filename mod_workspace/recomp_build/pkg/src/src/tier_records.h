// harmonyrecomp - own High Score and Best Time per chapter for Hard+ and Legend, in user_data/mod_records.toml.
// The game's save only has Normal and Hard; both stay the game's and never get a value of ours. Local only.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "tier_records_core.h"

namespace harmony::tier_records {

void Init(const std::filesystem::path& user_data_root);
// The record chapter select shows for a chapter on a step of menu_tiers (0 Normal .. 3 Legend)
Record Best(uint8_t* base, int chapter, int step);

// Test driver: a chapter's four records in words; put a Hard record into this bot's own save.
std::string TestDescribe(int chapter);
void TestSetHard(int chapter, int32_t score, int32_t time);

}  // namespace harmony::tier_records
