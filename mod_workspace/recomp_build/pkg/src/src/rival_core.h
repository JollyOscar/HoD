// Rival (in work): what the extra character does with its pad. Pure rules, offline test tools/tests/rival_core_test.cpp.
#pragma once

#include <cstdint>

namespace harmony::rival {

// The game's action bits (sub_824495E8): the first four are the stick, 0x20 is attack.
inline constexpr uint32_t kLeft = 1u, kRight = 2u, kAttack = 0x20u;

struct Pad {
  uint32_t held = 0, pressed = 0;
};

// Walks up to the player and swings: one press, then a pause as long as a slow swing.
class Brain {
 public:
  static constexpr float kReach = 34.0f, kPause = 1.0f, kTap = 0.08f;

  // dx = where the player is, seen from the rival. dt in seconds.
  Pad Step(float dx, float dt) {
    since_ += dt;
    Pad pad;
    const uint32_t side = dx < 0.0f ? kLeft : kRight;
    if (since_ < kTap) {
      pad.held = kAttack;
      return pad;
    }
    const float away = dx < 0.0f ? -dx : dx;
    // `turned_`: a step towards the player comes before every swing, so it looks at them.
    if (away > kReach || (since_ >= kPause && turned_ < kTap)) {
      pad.held = side;
      turned_ = away > kReach ? 0.0f : turned_ + dt;
      return pad;
    }
    if (since_ >= kPause) {
      since_ = turned_ = 0.0f;
      pad.held = pad.pressed = kAttack;
    }
    return pad;
  }

 private:
  float since_ = kPause, turned_ = 0.0f;
};

}  // namespace harmony::rival
