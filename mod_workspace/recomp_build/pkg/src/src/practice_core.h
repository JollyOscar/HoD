// The practice room: what can be set on its page, what its buttons do, the damage readout and how a boss is kept alive. No engine.
// Offline test tools/tests/practice_core_test.cpp.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

#include "curses_page_core.h"

namespace harmony::practice {

inline constexpr int kChapters = 11;

struct Options {
  int chapter = 1;          // whose boss
  bool endless_hp = true;   // it never loses HP for good; off: it does, and changes form, but its last form never falls
  bool stands_still = false;
  bool safe = true;         // nothing hurts the player
  bool full_mp = true;
  bool operator==(const Options&) const = default;
};

enum Row : int { kBoss, kEndlessHp, kStandsStill, kSafe, kFullMp, kRows };

inline bool* Switch(Options& o, int row) {
  switch (row) {
    case kEndlessHp: return &o.endless_hp;
    case kStandsStill: return &o.stands_still;
    case kSafe: return &o.safe;
    case kFullMp: return &o.full_mp;
    default: return nullptr;
  }
}

constexpr bool Offers(uint32_t chapters, int chapter) { return chapter >= 1 && chapter <= kChapters && (chapters >> chapter & 1u) != 0u; }
// The next chapter from `chapter` that is offered (bit n = chapter n), going round. The chapter itself when there is no other.
constexpr int NextChapter(uint32_t offered, int chapter, int step) {
  for (int i = 1; i <= kChapters; ++i) {
    const int next = ((chapter - 1 + step * i) % kChapters + kChapters) % kChapters + 1;
    if (Offers(offered, next)) return next;
  }
  return chapter;
}
constexpr int ChapterFor(uint32_t offered, int wanted) { return Offers(offered, wanted) ? wanted : NextChapter(offered, wanted, 1); }

struct Result {
  curses_page::Sound sound = curses_page::Sound::kNone;
  Options options;
};
// One step of chapter select with the hand on the practice row, the same rules as the curses page (X opens, B closes).
inline Result Step(curses_page::Page& page, const curses_page::Buttons& b, Options options, uint32_t offered) {
  using curses_page::Sound;
  if (!page.open) {
    if (!b.open) return {Sound::kNone, options};
    page = {true, 0};
    return {Sound::kConfirm, options};
  }
  if (b.back) {
    page.open = false;
    return {Sound::kBack, options};
  }
  if (b.up != b.down) {
    page.row = (page.row + (b.down ? 1 : kRows - 1)) % kRows;
    return {Sound::kMove, options};
  }
  bool* on = Switch(options, page.row);
  if (on && b.ok) {
    *on = !*on;
    return {Sound::kConfirm, options};
  }
  if (!on && (b.ok || b.left != b.right)) {
    options.chapter = NextChapter(offered, options.chapter, b.left && !b.ok ? -1 : 1);
    return {b.ok ? Sound::kConfirm : Sound::kMove, options};
  }
  return {Sound::kNone, options};
}

struct RowText {
  const char *name, *text;
};
inline constexpr RowText kRowTexts[kRows] = {
    {"Boss", "The boss to practice on. Left and right pick another."},
    {"Endless HP", "It stays at full HP. Off: it loses HP and changes form, but its last form can't be beaten."},
    {"Stands Still", "It stops after your hit and moves again when you leave it alone for 5 seconds."},
    {"No Damage", "Nothing it does hurts you."},
    {"Endless MP", "Your MP never runs out."},
};
inline constexpr const char* kHint = "Practice on a boss. Nothing from it is saved.";
inline constexpr const char* kButton = "Options";

// ---- The boss ----
// Its HP has to be so high that no single hit empties it. Everything a boss does at a share of its HP stays as it is.
inline constexpr float kManyHp = 200000.0f;
constexpr bool Refills(const Options& o, bool last_form) { return o.endless_hp || last_form; }

inline constexpr double kHoldSeconds = 5.0;
inline constexpr float kHoldClock = 0.02f;  // the bot tests hold bosses with this too
constexpr float EnemyClock(const Options& o, double since_hit) {
  return o.stands_still && since_hit >= 0.0 && since_hit < kHoldSeconds ? kHoldClock : 1.0f;
}

// ---- The readout ----
// Hits that follow each other within kGap seconds are one string of hits.
struct Readout {
  static constexpr double kGap = 2.5, kShortest = 1.0;
  float last = 0.0f, best = 0.0f, sum = 0.0f;
  double total = 0.0;
  int hits = 0;
  double first_at = 0.0, last_at = -1.0;
  float best_per_second = 0.0f;

  void Add(double now, float damage) {
    if (!(damage > 0.0f)) return;
    if (last_at < 0.0 || now - last_at > kGap) {
      hits = 0;
      sum = 0.0f;
      first_at = now;
    }
    ++hits;
    sum += damage;
    total += damage;
    last = damage;
    best = std::max(best, damage);
    last_at = now;
    if (now - first_at >= kShortest) best_per_second = std::max(best_per_second, PerSecond());
  }
  double SinceHit(double now) const { return last_at < 0.0 ? -1.0 : now - last_at; }
  float PerSecond() const { return static_cast<float>(sum / std::max(kShortest, last_at - first_at)); }  // of the last string
};

inline std::string Number(double value) {  // 12,345
  std::string digits = std::to_string(static_cast<long long>(std::max(0.0, value) + 0.5));
  for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<size_t>(i), ",");
  return digits;
}

}  // namespace harmony::practice
