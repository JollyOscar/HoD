// The words of Sorin's move list (F6 > Character > Sorin's Moves), built from the numbers his moves use, so the
// page can't say something the game doesn't do. No engine: offline test in
// mod_workspace/tools/tests/sorin_movelist_core_test.cpp.
//
// Every number comes from sorin_moves_core.h (kTune, the beats, the focus rules) or sorin_gear_core.h (the
// per-sword traits). Change a move there and the page follows; nothing here changes how he plays.
// Buttons are the game's defaults (X attack, Y, B); his moves follow the game's own button remapping.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#include "sorin_counter_core.h"
#include "sorin_gear_core.h"
#include "sorin_level9_core.h"
#include "sorin_moves_core.h"
#include "sorin_rise_core.h"
#include "sorin_skills_core.h"
#include "sorin_ultimate_core.h"

namespace harmony::sorin::movelist {

// A number as people write it: 1.1, 0.55, 14, never 14.000.
inline std::string Num(double v) {
  char b[32];
  std::snprintf(b, sizeof(b), "%.2f", v);
  std::string s(b);
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s == "-0" ? "0" : s;
}
inline std::string Times(double v) { return Num(v) + "x"; }
inline std::string Secs(double v) { return Num(v) + " s"; }
inline std::string Px(double v) { return Num(std::round(v)) + " px"; }
inline std::string Pct(double v) { return Num(std::round(v * 100.0)) + "%"; }
inline int Frames(double secs) { return static_cast<int>(std::lround(secs * 60.0)); }

template <size_t N>
constexpr int Cuts(const Beat (&)[N]) { return static_cast<int>(N); }

// MP a perfect draw gives back, lowest and highest over every sword he can hold.
inline int PerfectMpLow() {
  int low = kBorrowedTraits.perfect_mp;
  for (const DrawTraits& t : kDrawTraits) low = std::min(low, t.perfect_mp);
  return low;
}
inline int PerfectMpHigh() {
  int high = kBorrowedTraits.perfect_mp;
  for (const DrawTraits& t : kDrawTraits) high = std::max(high, t.perfect_mp);
  return high;
}

inline constexpr float kHeight = 50.0f;  // he stands about this tall (sorin_moves_core.h)

struct Move {
  std::string input, name, cost, what;
  sorin_skills::Skill skill = sorin_skills::kNone;  // levels up with use
};

// counter: his counter draw is on (sorin_counter::On).
inline std::vector<Move> Moves(bool counter = true) {
  const auto& t = kTune;
  std::vector<Move> m;
  m.push_back({"X", "Swing", "",
               "The game's own swing with the sword in his hand. Pressed while he runs, he keeps running and "
               "swings when you let go."});
  m.push_back({"Hold X, let go", "Quickdraw", "",
               "Hold to sheathe. After " + Secs(t.draw_charge) + " (your sword and the awakened form change this) "
               "a sound plays, the bar under him turns white and his sheath glints: the draw is ready. "
               "Let go for one cut of " + Times(t.draw_power) + " his attack, about " + Px(t.draw_reach) +
               " long. Works standing, crouching and in the air. On the ground, " +
               std::to_string(std::size(kCutChain)) + " draws in a row are one combination; a pause of " +
               Secs(kChainTime) + " starts it over. You can start to charge in the middle of any move, and the draw follows it. Getting hit drops the charge."});
  m.push_back({"Let go on the glint", "Perfect draw",
               "gives " + std::to_string(PerfectMpLow()) + "-" + std::to_string(PerfectMpHigh()) + " MP back",
               "Let go within about " + std::to_string(Frames(t.draw_window)) + " frames (" + Secs(t.draw_window) +
               ") of the glint: " + Times(t.draw_perfect_power) + " his attack (" + Times(t.draw_perfect_power / t.draw_power) +
               " a late draw) in " +
               std::to_string(Cuts(kPerfectBeats)) + " cuts, about " + Px(t.draw_perfect_reach) +
               " long, and +1 focus. Let go later and it is a normal draw. His whole strength rests on this one."});
  m.push_back({"Y", "Distant cut", Num(t.far_mp) + " MP",
               "A slash opens on the nearest enemy ahead, up to " + Px(t.far_range) +
               " away and up to " + Px(t.far_rise) + " above or below him. With no enemy there it opens " +
               Px(t.far_default) + " ahead. " + std::to_string(Cuts(kFarBeats)) + " cuts worth " +
               Times(t.far_power) + " his attack between them, the last one hardest. It leaves when you let go. From level " + std::to_string(level9::kLevel) + " on it has one light cut more.",
               sorin_skills::kDistant});
  m.push_back({"Hold Y, let go", "Great distant cut", Num(t.far_big_mp) + " MP",
               "Hold for " + Secs(t.far_charge) + " until the glint, then let go: a bigger one, " + Px(t.far_big_width) +
               " wide and " + Px(t.far_big_height) + " high, with " + std::to_string(Cuts(kFarBigBeats)) + " cuts worth " +
               Times(t.far_big_power) + " his attack between them. He can walk, jump and use his other moves while he charges; "
               "getting hit drops it. Without the MP for it, the normal one comes. From level " + std::to_string(level9::kLevel) + " on it has one light cut more.",
               sorin_skills::kDistant});
  m.push_back({"Left / right + B", "Dash cut", Num(t.dash_mp) + " MP",
               "He slides about " + Px(t.dash_speed * t.dash_time) + " forward and can't be hurt while he slides. " +
               Secs(t.dash_delay) + " after he stops, " + std::to_string(Cuts(kDashBeats)) +
               " cuts run along the whole path, worth " + Times(t.dash_power) +
               " his attack between them. In the air B alone does it too, unless the awakened form or Final Draw is ready. Keep X held through it and he starts sheathing as it ends. From level " + std::to_string(level9::kLevel) + " on there is one light cut more.",
               sorin_skills::kDash});
  const auto& r = harmony::sorin::rise::kTune;
  m.push_back({"Up + B", "Rising cut", Num(r.mp) + " MP",
               "He slides in and cuts straight up, also in the air, but only once before he lands again: " + std::to_string(std::size(harmony::sorin::rise::kCuts)) +
               " cuts worth " + Times(r.power) + " his attack if all of them land. It reaches only " + Px(r.front) +
               " ahead, but " + Px(harmony::sorin::rise::kTop) + " up. Nothing can hurt him for the first " + Secs(r.safe) +
               ". Enemies that are not bosses, huge or fixed to their place go up with him. After the last hit he can do anything he can do in a jump. From level " + std::to_string(level9::kLevel) + " on the middle cut hits twice.",
               sorin_skills::kRising});
  if (counter) {
    const auto& c = harmony::sorin::counter::kTune;
    m.push_back({"Down + B", "Counter draw", c.stance_mp > 0.0f ? Num(c.stance_mp) + " MP" : "",
                 "On the ground or in the air, he holds the sheathed sword upright before him for " + Secs(c.window) + ". A hit while he does so does him no harm and is "
                 "answered at once by two slashes to the side it came from, together worth a perfect draw. Nothing hurts him for " + Secs(c.after) + " from then on, until he is done. If nothing hits him, he has to wait " + Secs(c.whiff_wait) +
                 " before the next one. From level " + std::to_string(level9::kLevel) + " on there is a light third slash between the two.",
                 sorin_skills::kCounter});
  }
  m.push_back({"Up + Y or RB", "Orbiting blades", Num(t.blade_mp) + " MP",
               std::to_string(kBlades) + " blades circle him for " + Secs(t.blade_time) + "; each touch is " +
               Times(t.blade_power) + " his attack, again every " + Secs(t.blade_rehit) +
               ". The same button again fires them early at the nearest enemy ahead, at no cost; after " +
               Secs(t.blade_time) + " they fly by themselves. Each blade fired hits for " +
               Times(t.blade_shot_power) + ". From level " + std::to_string(level9::kLevel) + " on there are " + std::to_string(level9::kBlades) + " blades.",
               sorin_skills::kBlades});
  m.push_back({"B, no direction", "Awakened form",
               std::to_string(t.focus_awaken) + " focus, then " + Num(t.awake_mp_per_s) + " MP a second",
               "He takes on his awakened colours and a pale blue flame, his damage is " + Times(t.awake_power) +
               " and a draw is ready in " + Pct(t.awake_charge) + " of the time. Perfect draws give " +
               Pct(t.awake_perfect_mp) + " of their MP back and earn bright diamonds. B twice quickly ends it, and so "
               "does running out of MP. From level " + std::to_string(level9::kLevel) + " on he starts it with one bright diamond.",
               sorin_skills::kAwaken});
  const auto& u = harmony::sorin::ultimate::kTune;
  m.push_back({"B, awakened", "Final Draw",
               std::to_string(u.cost) + " bright diamonds",
               "His ultimate, on the ground or in the air. " + std::to_string(harmony::sorin::ultimate::kCutCount) +
               " cuts hang in the air around him, then all open at once: " + Times(u.power) +
               " his attack between them (the awakened form counts on top), on everything up to " + Px(u.half_w) +
               " to both sides and " + Px(u.up) + " above him. Nothing can hurt him for the " + Secs(u.time) +
               " it takes. It ends the awakened form."});
  m.push_back({"Dive kick, X held", "Draw off a dive kick", "",
               "Keep X held through the game's dive kick (Down + jump after a double jump). When it bounces off "
               "an enemy with a draw ready, the glint comes again: let go right then for a perfect draw (up to " +
               Secs(t.dive_early) + " early still counts). Let go during the kick and the draw comes at the "
               "bounce or the landing."});
  m.push_back({"Hold Up", "Taunt", "",
               "Standing still, after " + Secs(kTauntWait) + ": he sighs into his palm while his ghost dances. "
               "Looks only."});
  m.push_back({"Dual crush", "Dual crush", "",
               "With any partner, the same way as everyone's: sixteen cuts, then every player's screen breaks "
               "like glass."});
  return m;
}

// Under the table.
inline std::vector<std::string> InputNotes() {
  return {
      "The moves with a level get better the more they hit, up to level " + std::to_string(sorin_skills::kMaxLevel) +
          " (past 9 with Hard+ unlocked, past 12 with Legend). Level 1 deals " + Pct(sorin_skills::kPowerFirst) +
          " of the damage in the table, level " + std::to_string(sorin_skills::kMaxLevel) + " " + Pct(sorin_skills::kPowerTop) +
          ". The awakened form levels with every hit he lands in it and drains " +
          Pct(sorin_skills::kDrainPerLevel) + " less MP a level.",
      "B pressed up to " + Secs(kTune.skill_buffer) + " too early still counts, with the direction held then; Y up to " + Secs(kTune.input_buffer) + ". A direction may come up to " + Secs(kPlainWait) + " after B (" + Secs(kAirWait) + " in the air).",
      "These are the game's default buttons. If you changed them in the game's own button settings, his moves "
      "follow the new ones.",
      "He is about " + Px(kHeight) + " tall, for the lengths above. Damage is his attack with the sword in "
      "hand (strength, gear and all), then the enemy's defence as usual.",
  };
}

inline std::vector<std::string> FocusNotes() {
  const auto& t = kTune;
  return {
      "Up to " + std::to_string(t.focus_max) + " pips, the diamonds under his feet.",
      "Each perfect draw adds one. Each hit he takes removes one, and one fades after " + Secs(t.focus_hold) +
          " without a perfect draw.",
      "Each pip adds " + Pct(t.focus_power) + " to the damage of his draws and skills, and another " +
          Pct(t.focus_perfect) + " to perfect draws.",
      std::to_string(t.focus_awaken) + " pips pay for the awakened form (B without a direction).",
      "Awakened, the diamonds under him are the bright ones: each perfect draw adds one, each hit he takes removes "
      "one, and all are gone when the form ends. " + std::to_string(harmony::sorin::ultimate::kTune.cost) +
          " pay for his ultimate.",
  };
}

// The quickdraw traits of each sword, in percent of the starting sword (kDrawTraits order).
struct Sword {
  const char* names;
  DrawTraits traits;
};
inline constexpr const char* kSwordNames[] = {
    "Threadbare Edge, Ironwood Bokken",
    "Ashen Reed",
    "Widow's Hour",
    "Cold Courtesy",
    "Last Argument",
    "Valcrest Unbowed",
    "Cold Courtesy +1",
    "Last Argument +1",
    "Valcrest Unbowed +1",
    "Valcrest Unbowed +2",
    "Murasame, +1, +2",
    "Onimaru, +1, +2",
    "Dojigiri, +1, +2",
    "Kusanagi, +1, +2",
    "Starless Meridian, +1, +2",
    "Ironbound Sheath, Kabutowari, +1, +2",
    "Yamato",
};
// A new look in sorin_gear_core.h needs its row here (a missing one would be a null name on the page).
static_assert(std::size(kSwordNames) == kSwordLooks);
inline constexpr const char* kBorrowedName = "Soma's and Alucard's swords";

inline std::vector<Sword> Swords() {
  std::vector<Sword> s;
  for (uint32_t i = 0; i < kSwordLooks; ++i) s.push_back({kSwordNames[i], kDrawTraits[i]});
  s.push_back({kBorrowedName, kBorrowedTraits});
  return s;
}

inline constexpr const char* kSwordNote =
    "Each sword changes his draws only (normal and perfect): their damage, how long until the glint, how far "
    "the cut reaches and the MP a perfect draw gives back. 100% = the starting sword. His skills on Y and B "
    "use the sword's attack but not these.";

}  // namespace harmony::sorin::movelist
