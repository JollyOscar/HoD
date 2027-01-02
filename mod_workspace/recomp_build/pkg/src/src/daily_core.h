// Daily challenge: the date (UTC) picks a chapter and two curses, so everybody on the same version gets the same one without a server.
// The difficulty stays the player's choice; each has a best time of its own. Pure rules: offline test tools/tests/daily_core_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "curses_core.h"
#include "tier_records_core.h"

namespace harmony::daily {

constexpr int kChapters = 11;

constexpr int DayOfUnix(int64_t seconds) { return static_cast<int>(seconds / 86400); }  // days since 1970, UTC

struct Challenge {
  int chapter = 1;
  curses::Set curses = 0;
};

constexpr uint32_t Mix(uint32_t v) {
  v = (v ^ (v >> 16)) * 0x7FEB352Du;
  v = (v ^ (v >> 15)) * 0x846CA68Bu;
  return v ^ (v >> 16);
}

// Every eleven days each chapter comes once, in a new order. `round` = which eleven days.
constexpr std::array<int, kChapters> OrderOf(uint32_t round) {
  std::array<int, kChapters> order{};
  for (int i = 0; i < kChapters; ++i) order[static_cast<size_t>(i)] = i + 1;
  uint32_t seed = Mix(round * 2654435761u + 0xDA117u);
  for (size_t i = order.size() - 1; i > 0; --i) {
    seed = Mix(seed + 0x9E3779B9u);
    std::swap(order[i], order[seed % (i + 1u)]);
  }
  return order;
}

// Changing this changes the challenge of a day: both sides of a room must be the same version then (online tag).
constexpr Challenge Of(int day) {
  const uint32_t d = static_cast<uint32_t>(std::max(day, 0)), round = d / kChapters;
  auto order = OrderOf(round);
  // Not the same chapter two days in a row. The swap leaves the last one alone, so the next round can ask for it.
  if (round > 0 && order[0] == OrderOf(round - 1u)[kChapters - 1]) std::swap(order[0], order[1]);
  // Two of the first three curses: one of them has the day off.
  constexpr std::array kPool = {curses::Curse::kSwiftFoes, curses::Curse::kCruelFoes, curses::Curse::kNoHealing};
  const size_t off = Mix(d + 0xC0125Eu) % kPool.size();
  curses::Set set = 0;
  for (size_t i = 0; i < kPool.size(); ++i) set = static_cast<curses::Set>(set | (i == off ? 0u : curses::Bit(kPool[i])));
  return {order[d % kChapters], set};
}

// The words of its row on chapter select. The game's own names have two short lines.
inline std::string Title(int chapter) { return "Daily: Ch. " + std::to_string(chapter); }
inline std::string Lines(curses::Set set) {
  std::string out = curses::Names(set);
  if (const size_t at = out.find(", "); at != std::string::npos) out.replace(at, 2, ",\n");
  return out;
}
inline constexpr const char* kLocked = "Not unlocked\non this PC";

// This player's best results: one per day, difficulty (steps of menu_tiers) and solo / co-op.
struct Best {
  int day = 0, step = 0;
  bool coop = false;
  tier_records::Record record;
};
constexpr int kDaysKept = 60;

inline tier_records::Record Find(const std::vector<Best>& all, int day, int step, bool coop) {
  for (const Best& b : all) {
    if (b.day == day && b.step == step && b.coop == coop) return b.record;
  }
  return {};
}

// Score and time count separately, as in the game. Returns whether anything got better; days long past are dropped.
inline bool Add(std::vector<Best>& all, int day, int step, bool coop, tier_records::Record now) {
  auto it = std::find_if(all.begin(), all.end(), [&](const Best& b) { return b.day == day && b.step == step && b.coop == coop; });
  if (it == all.end()) it = all.insert(all.end(), Best{day, step, coop, {}});
  const tier_records::Record before = it->record;
  it->record = {std::max(before.score, now.score), std::min(before.time, now.time)};
  const bool better = !(it->record == before);
  std::erase_if(all, [&](const Best& b) { return b.day + kDaysKept <= day; });
  return better;
}

inline std::string FileText(const std::vector<Best>& all) {
  std::string out = "# Your best results in the daily challenge. day = days since 1970 (UTC), step = 0 Normal, 1 Hard, 2 Hard+, 3 Legend,\n"
                    "# time in 1/100 s.\n";
  for (const Best& b : all) {
    out += "\n[[best]]\nday = " + std::to_string(b.day) + "\nstep = " + std::to_string(b.step) + "\ncoop = " + (b.coop ? "true" : "false") +
           "\nscore = " + std::to_string(b.record.score) + "\ntime = " + std::to_string(b.record.time) + "\n";
  }
  return out;
}

}  // namespace harmony::daily
