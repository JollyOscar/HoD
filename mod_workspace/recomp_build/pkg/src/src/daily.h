// Daily challenge: today's day and this player's best results (user_data/mod_daily.toml, local). What a day is: daily_core.h.
// Its row on chapter select and the run: menu_modes.cpp. The rules during it: mod_tiers::SetDailyRules.
#pragma once

#include <filesystem>

#include "daily_core.h"

namespace harmony::daily {

void Init(const std::filesystem::path& user_data_root);
int Today();
tier_records::Record BestOf(int day, int step, bool coop);
void Save(int day, int step, bool coop, tier_records::Record now);  // a cleared run

// Test driver: from now on it is the next day whose challenge is this chapter, `skip` such days later. Returns the day.
int TestDay(int chapter, int skip);
void TestLock(bool locked);  // as if this PC didn't have the chapter
bool TestLocked();

}  // namespace harmony::daily
