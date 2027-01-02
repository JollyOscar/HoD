// The controller as the mod's pages read it (ui_pad.cpp): which reading a page gets when it is painted.
// Plain logic, no Windows or SDK. Offline test: tools/tests/ui_pad_core_test.cpp
#pragma once

#include <cstdint>
#include <cstdlib>

namespace harmony::ui_pad {

struct Pad {
  uint16_t buttons = 0;
  int16_t lx = 0;
  int16_t ly = 0;
  bool operator==(const Pad&) const = default;
};

// Several controllers count as one: every pressed button, and the stick that is pushed furthest.
inline void Merge(Pad* into, const Pad& add) {
  into->buttons |= add.buttons;
  if (std::abs(int(add.lx)) > std::abs(int(into->lx))) into->lx = add.lx;
  if (std::abs(int(add.ly)) > std::abs(int(into->ly))) into->ly = add.ly;
}

class Reader {
 public:
  // may_wait = false: `read` could wait for a lock this very thread is in the way of, so the page gets the last reading again. A held
  // button stays held that way, instead of counting as let go and pressed once more. Returns false if there is no controller.
  template <typename Read>
  bool Get(bool may_wait, Read&& read, Pad* out) {
    if (may_wait) {
      last_ = Pad{};
      any_ = read(&last_);
    }
    *out = last_;
    return any_;
  }

 private:
  Pad last_;
  bool any_ = false;
};

}  // namespace harmony::ui_pad
