// Sorin's counter draw (#146 idea 5, "a parry from the sheath"): pure rules, no engine, so
// tools/tests/sorin_counter_core_test.cpp can check them offline. Engine side: sorin_moves.cpp; switch: sorin_counter.h.
//
// Down + B, on the ground or in the air: he holds the sheathed sword upright before him for `window` seconds, on screen exactly that long. A hit in that moment
// does him no harm and is answered at once by two slashes that count as a perfect draw and cost no MP
// (kCounterBeats: the power and reach of one let go on the glint, times `power`). A stance that catches nothing leaves him open for `whiff_wait`.
// From the catch until his answer is over, and a moment longer (`after`), nothing hurts him.
//
// Every number here is a proposal for Dennis (Sorin's balance is his, #141).

#pragma once

#include <algorithm>
#include <cstdint>

namespace harmony::sorin::counter {

struct Tuning {
  float window = 0.50f;      // the stance catches hits this long (Alex, 2026-12-27; it was 0.30 s; a perfect draw's is 0.193 s)
  float after = 0.60f;       // after a catch nothing hurts him for this long: his answer (animation 138, 0.45 s) and 0.15 s more
  float power = 1.0f;        // the answer = a perfect draw times this (1 = exactly a perfect draw)
  float stance_mp = 0.0f;    // MP to take the stance (design doc: none)
  float wait = 0.60f;        // after a counter, this long before the next stance
  float whiff_wait = 1.00f;  // after a stance that caught nothing (or that he left early)
  bool focus = true;         // the answer fills a focus pip, like any perfect draw
  bool mp_back = true;       // the answer gives the sword's perfect-draw MP back, like any perfect draw
};
inline constexpr Tuning kTune{};

// What the stance did this step.
enum class Event : uint8_t { kNone, kWhiff };

struct Counter {
  float guard = 0.0f;   // stance time left
  float shield = 0.0f;  // after a catch: hits are still caught
  float wait = 0.0f;    // before the next stance
  bool strike = false;  // a catch waits for its answer (the next step)
  int caught = 0;       // hits caught in this stance and its shield

  bool Guarding() const { return guard > 0.0f; }
  bool Ready() const { return guard <= 0.0f && shield <= 0.0f && wait <= 0.0f && !strike; }

  // Down + B. False = not yet (the caller plays the "no" sound).
  bool Start(float window) {
    if (!Ready() || !(window > 0.0f)) return false;
    guard = std::min(window, 5.0f);
    caught = 0;
    return true;
  }

  // A hit is about to land on him (damage >= 0). True = he takes none of it.
  bool OnHit() {
    if (shield > 0.0f) {
      ++caught;
      return true;
    }
    if (guard <= 0.0f) return false;
    guard = 0.0f;
    shield = kTune.after;
    wait = kTune.wait;
    strike = true;
    caught = 1;
    return true;
  }

  // Once per step, before his draw is read: true = answer the catch with a perfect draw now.
  bool TakeStrike() {
    const bool s = strike;
    strike = false;
    return s;
  }

  // Another move, a hurt state or a scene took over: the stance ends as if it caught nothing.
  void Cancel() {
    if (guard <= 0.0f) return;
    guard = 0.0f;
    wait = std::max(wait, kTune.whiff_wait);
  }

  Event Step(float dt) {
    if (!(dt > 0.0f)) return Event::kNone;
    shield = std::max(0.0f, shield - dt);
    if (guard > 0.0f) {
      guard -= dt;
      if (guard > 0.0f) return Event::kNone;
      guard = 0.0f;
      wait = std::max(wait, kTune.whiff_wait);
      return Event::kWhiff;
    }
    wait = std::max(0.0f, wait - dt);
    return Event::kNone;
  }
};

}  // namespace harmony::sorin::counter
