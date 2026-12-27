// Enemies go up with Sorin's rising cut (sorin_rise_core.h) and come down again like him. The game has no launch of its own:
// its hit handler never reads the push an attack box carries. So the mod holds a caught enemy's clock and moves it itself,
// straight up and back to exactly where it stood: it can't end up in a wall or outside the room.
// Rules and numbers only, no engine: offline test tools/tests/sorin_lift_core_test.cpp. Engine side: sorin_lift.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <string_view>

#include "sorin_rise_core.h"

namespace harmony::sorin::lift {

struct Tuning {
  float up = 60.0f;        // speed it leaves the last cut with: his own (rise::kTune.carry)
  float pull = 590.0f;     // its fall; a jump of his has about 630, so they come down side by side
  float fastest = 420.0f;
  float clock = 0.02f;     // how much of its own time a caught enemy gets
  float ceiling = 20.0f;   // he is this much lower than the cut should have him: something is over them
  float drift = 40.0f;     // the game moves an enemy a little between two steps: this near still counts as its place
};
inline constexpr Tuning kTune{};

// Bosses are told by the game's own flag. These are fixed to their place, huge, or the mini bosses of Ch9 to Ch11.
inline constexpr std::string_view kStays[] = {
    "sf_une", "syoku", "matan0", "ent", "honeb", "wdrag", "minoHD", "grasha", "frank", "evil", "final",
    "DLL_PSanfauglir", "DLL_PSberrigan", "DLL_PSgaibon",
    "DLL_FcDraPet", "DLL_FcGuillotine", "DLL_FCbonep", "DLL_FCwhitedra", "DLL_FCbigbat", "DLL_FCmedusa", "DLL_FCmummy",
    "DLL_FCfranc", "DLL_FCdeath",
    "DLL_FuSimon", "DLL_FuKyokotsu", "DLL_FuRyukibi", "DLL_FuDokugan", "DLL_FuHbsr",
};
inline constexpr bool Stays(std::string_view codename) {
  for (const auto s : kStays) {
    if (s == codename) return true;
  }
  return false;
}

inline constexpr float kNoCap = 1e6f;
// How high he may take it at time `t` of his cut: as high as he should be, or as he is under a ceiling.
inline constexpr float CapAt(float t, float he_is) {
  return he_is < rise::HeightAt(t) - kTune.ceiling ? std::max(he_is, 0.0f) : kNoCap;
}

struct Lift {
  float h = 0, vy = 0;           // over where it stood; its speed upwards
  float t = 0, from = 0;         // time of his cut now, and when it caught this enemy
  float base = 0, cap = kNoCap;  // its height then
  bool rising = false;

  void Catch(float at, float ceiling) {
    if (rising && at >= from) {  // the next cut of the same move: only the ceiling can be news
      t = std::max(t, at);
      cap = std::min(cap, ceiling);
      return;
    }
    rising = true;
    t = from = at;
    base = h;
    cap = ceiling;
    vy = 0.0f;
  }
  // The game stood still for long (the pause menu): is this still the enemy it left hanging, now `aside` of its place and `up`
  // over it? Then it comes down from there. Never an exact comparison: the game has moved it since.
  bool Resume(float aside, float up) {
    if (!(std::abs(aside) < kTune.drift && up > -kTune.drift && up < h + kTune.drift)) return false;
    h = std::clamp(up, 0.0f, h);
    rising = false;
    vy = 0.0f;
    return true;
  }
  // One step of real time. `his` = the time of his cut on the PC that plays him (it waits in the pause of a hit), below 0 = not
  // known here; `over` = his cut was broken off. False = it stands where it was again.
  bool Step(float dt, float his, bool over) {
    if (rising) {
      t = his >= 0.0f ? std::max(t, his) : t + dt;
      h = std::max(h, base + std::min(rise::HeightAt(t), cap) - std::min(rise::HeightAt(from), cap));
      if (t < rise::kEndTick * rise::kTick && !over) return true;
      rising = false;
      vy = kTune.up;
      return true;
    }
    h += vy * dt;
    vy = std::max(vy - kTune.pull * dt, -kTune.fastest);
    if (h > 0.0f) return true;
    h = 0.0f;
    return false;
  }
};

}  // namespace harmony::sorin::lift
