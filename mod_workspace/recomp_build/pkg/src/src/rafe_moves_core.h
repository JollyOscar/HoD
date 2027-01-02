// How Rafe's card moves run, without the game: choosing the two cards, the changed whip, the rush. What a pair is worth:
// rafe_cards_core.h. Offline test: tools/tests/rafe_cards_core_test.cpp. Engine side: rafe_cards.cpp.
// BALANCE: every number here is a proposal for Dennis.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

#include "rafe_cards_core.h"
#include "sorin_moves_core.h"

namespace harmony::rafe {

using sorin::CentredRect;
using sorin::Rect;
using sorin::SkillPress;  // which direction goes with a press of B, also when the stick comes a moment late

struct Tuning {
  // The Magician
  float mode_time = 14.0f;       // how long the whip stays changed
  float frost_speed = 0.70f;     // the frozen whip swings this much slower
  float blast_size = 58.0f;      // Flame: the explosion round the tip
  float blast_time = 0.10f;      // it can hit this long
  float slam_time = 0.10f;       // Frost: the same for the stiff whip
  float slam_height = 36.0f;     // how thick its way in front of him is
  float slam_up = 78.0f;         // above his middle, and this far to both sides
  float slam_side = 42.0f;
  // The Chariot
  float rush_speed = 640.0f;     // units a second, Sorin's dash cut has 1120
  float rush_time = 0.34f;       // about 220 units
  float slide_speed = 560.0f;    // on ice: slower and longer, about 250
  float slide_time = 0.45f;
  int slide_body = 20;           // how high he can be hit in it: under most shots; he stands about 40 high
  float body_ahead = 26.0f, body_width = 44.0f, body_height = 42.0f;  // what runs into an enemy
  float carry_speed = 330.0f;    // held on, he leaves the rush at this speed ...
  float carry_ground = 0.50f;    // ... and comes down to his run in this time
  float carry_air = 1.50f;       // in the air he keeps it, at most this long
  // The burning trail
  float trail_gap = 24.0f;       // between two flames
  float trail_time = 1.4f;
  float trail_power = 0.12f;     // of his attack, each time
  float trail_again = 0.40f;     // seconds between two hits on one enemy, however many flames it stands in
  float trail_width = 30.0f, trail_height = 24.0f;
};
inline constexpr Tuning kTune{};

// ---- The cards in hand ----

using Copies = std::array<int, kCards>;  // how many of each he has

constexpr bool Has(const Copies& c, int card) { return card >= 0 && card < kCards && c[static_cast<size_t>(card)] > 0; }

// The next Suit he has in that direction (+1 RB, -1 Y); the one in hand when he has no other.
constexpr Suit Turn(Suit now, int step, const Copies& c) {
  for (int i = 1; i <= kSuits; ++i) {
    const int n = ((static_cast<int>(now) + step * i) % kSuits + kSuits) % kSuits;
    if (Has(c, CardOf(static_cast<Suit>(n)))) return static_cast<Suit>(n);
  }
  return now;
}

// B and its direction. kWait: it may still come.
constexpr Arcana ArcanaOf(SkillPress::What what) {
  switch (what) {
    case SkillPress::What::kDash: return kChariot;
    case SkillPress::What::kUp: return kTower;
    case SkillPress::What::kDown: return kMoon;
    case SkillPress::What::kPlain: return kMagician;
    default: return kNoArcana;
  }
}

enum class Play : uint8_t { kYes, kNoCard, kNotYet, kWaits, kNoMp };  // kNotYet: the move doesn't exist yet
struct Waits {
  std::array<float, kArcanas> left{};
  void Step(float dt) {
    for (float& w : left) w = std::max(0.0f, w - dt);
  }
};
constexpr Play MayPlay(Arcana a, Suit s, const Copies& c, const Waits& w, float mp) {
  if (!Is(a) || !Is(s) || !Has(c, CardOf(a)) || !Has(c, CardOf(s))) return Play::kNoCard;
  if (!Ready(a, s)) return Play::kNotYet;
  if (w.left[static_cast<size_t>(a)] > 0.0f) return Play::kWaits;
  return mp < MpOf(a, s) ? Play::kNoMp : Play::kYes;
}

// Damage for the game's hit code; its DEF and resistances still apply.
inline int Damage(float attack, float power, Arcana a, Suit s, const Copies& c) {
  if (!Is(a) || !Is(s)) return 1;
  if (!std::isfinite(attack) || attack <= 0.0f) attack = 1.0f;
  const float d = attack * power * CopyPower(c[static_cast<size_t>(CardOf(a))], c[static_cast<size_t>(CardOf(s))]);
  return static_cast<int>(std::clamp(d + 0.5f, 1.0f, 9999.0f));
}

// The game's kinds of damage, as the place of their bit: 3 fire, 4 ice, 5 lightning.
constexpr uint32_t ElementBit(Suit s) { return Is(s) ? 3u + static_cast<uint32_t>(s) : 0u; }

// ---- The Magician: the changed whip ----

struct Mode {
  Suit suit = kNoSuit;  // the one it was played with: changing Suits doesn't change the whip that is out
  float left = 0;
  void Start(Suit s) { suit = s, left = kTune.mode_time; }
  bool On() const { return left > 0.0f; }
  void Step(float dt) {
    if (On() && (left -= dt) <= 0.0f) *this = {};
  }
};
constexpr float LashSpeed(Suit mode) { return mode == kFrost ? kTune.frost_speed : 1.0f; }

// ---- Sub weapons: Up + X ----
// They are the game's own, those of the other whip users, and the game throws them for "Up + B", which is a card of his. So X with the
// stick straight up is shown to the game as B, and hidden as X until he lets go. Anything else with X is his whip.
constexpr float kThrowKept = 0.25f;  // the game doesn't read the pad in the pause of a hit: the press waits that long for it
struct Throw {
  bool on = false;  // X is his sub weapon and not his whip
  float ask = 0;    // the press the game has not read yet
  void See(bool pressed, bool held, bool up, int side, bool down, bool can) {
    if (pressed) {
      on = can && up && side == 0 && !down;
      ask = on ? kThrowKept : 0.0f;
    } else if (!held) {
      on = false;
    }
  }
  bool Take() { return std::exchange(ask, 0.0f) > 0.0f; }  // the game asks whether B was pressed: yes, once
  bool Holds() const { return on || ask > 0.0f; }
  void Step(float dt) { ask = std::max(0.0f, ask - dt); }
};

// One lash hits once with its card: at the moment the whip is longest, so the tip is where the player sees it.
// Measured in the game: boxes from 0.117 s on, at first only the wind-up (22 behind him, in pictures that stand still for a moment);
// fully out from 0.315 to 0.55 s, 83 in front of him. So a tip nearer than kLeastReach isn't the lash yet.
constexpr float kLeastReach = 60.0f, kTipStands = 0.06f;
struct Lash {
  bool out = false, done = false;
  float best = 0, x = 0, y = 0, still = 0;
  // Each step while he lashes, `live` = the whip's own boxes are out, `reach` = from him to the tip. True = now, at (x, y).
  bool Step(bool live, float tip_x, float tip_y, float reach, float dt) {
    if (!live) {
      const bool fire = out && !done && best >= kLeastReach;
      const float at_x = x, at_y = y;
      *this = {};
      x = at_x, y = at_y;
      return fire;
    }
    if (!out) *this = {true};
    if (reach > best + 0.5f || best <= 0.0f) {
      best = std::max(reach, 0.01f), x = tip_x, y = tip_y, still = 0;
      return false;
    }
    still += dt;
    if (done || best < kLeastReach || still < kTipStands) return false;
    done = true;
    return true;
  }
};

inline Rect BlastRect(float tip_x, float tip_y) { return CentredRect(tip_x, tip_y, kTune.blast_size, kTune.blast_size); }
// The stiff whip: its way in front of him up to the tip, and over his head. One attack: an enemy takes it once.
inline std::array<Rect, 2> SlamRects(float cx, float cy, float tip_x, float tip_y) {
  return {Rect{std::min(cx, tip_x), tip_y - kTune.slam_height * 0.5f, std::max(cx, tip_x), tip_y + kTune.slam_height * 0.5f},
          Rect{cx - kTune.slam_side, cy - kTune.slam_up, cx + kTune.slam_side, cy}};
}

// ---- The Chariot: the rush ----

struct Rush {
  Suit suit = kNoSuit;
  int dir = 1;
  float t = 0;
  bool on = false;      // rushing
  bool from_air = false;  // begun in the air: he hangs until it is over
  bool carries = false;   // over, but he keeps some of its speed
  float ground = 0, air = 0;  // how long he has carried it

  void Start(Suit s, int d, bool grounded) {
    *this = {};
    suit = s, dir = d < 0 ? -1 : 1, on = true, from_air = !grounded;
  }
  float Length() const { return suit == kFrost ? kTune.slide_time : kTune.rush_time; }
  float Speed() const { return suit == kFrost ? kTune.slide_speed : kTune.rush_speed; }
  bool Low(bool grounded) const { return on && suit == kFrost && grounded; }
  void Stop() { on = carries = false; }

  // One step. `side`: the direction held (-1, 0, 1); `still`: the pause of a hit; `broken`: hurt, a scene, a dive kick.
  // Returns the speed he has at least now, towards `dir`; 0 = his own.
  float Step(float dt, int side, bool grounded, bool still, bool broken) {
    if (!on && !carries) return 0.0f;
    if (broken || side == -dir) {  // the other way: he stops where he is
      Stop();
      return 0.0f;
    }
    if (still) return 0.0f;
    if (on) {
      const float speed = Speed();
      if ((t += dt) >= Length()) {
        on = false;
        carries = side == dir;
      }
      return speed;
    }
    if (side != dir) {
      Stop();
      return 0.0f;
    }
    (grounded ? ground : air) += dt;
    if (ground >= kTune.carry_ground || air >= kTune.carry_air) {
      Stop();
      return 0.0f;
    }
    return kTune.carry_speed * (1.0f - ground / kTune.carry_ground);
  }
};

inline Rect RushRect(float cx, float feet, const Rush& r) {
  const float height = r.suit == kFrost ? static_cast<float>(kTune.slide_body) + 6.0f : kTune.body_height;
  return CentredRect(cx + static_cast<float>(r.dir) * kTune.body_ahead * 0.5f, feet - height * 0.5f, kTune.body_width, height);
}

// Where the trail burns: a flame every trail_gap on the ground he rushed over, also when a slow frame took him past several.
struct Trail {
  bool began = false;
  float last = 0;
  // Calls fn(x) for each new flame.
  template <typename Fn>
  void Step(float x, bool burns, Fn&& fn) {
    if (!burns) {
      began = false;  // jumped over: nothing burns in the air
      return;
    }
    if (!began) {
      began = true, last = x;
      fn(x);
      return;
    }
    const float side = x < last ? -1.0f : 1.0f;
    for (int i = 0; i < 16 && std::fabs(x - last) >= kTune.trail_gap; ++i) fn(last += side * kTune.trail_gap);
  }
};
inline Rect TrailRect(float x, float feet) {
  return {x - kTune.trail_width * 0.5f, feet - kTune.trail_height, x + kTune.trail_width * 0.5f, feet};
}

}  // namespace harmony::rafe
