// A colour swatch for the game's 5-bit colours (0-31 per channel).
//
// Dear ImGui keeps a picker's hue and saturation only while it is handed back the very colour it
// gave out. Rounded to 5 bits that is another colour, so the hue was worked out anew on every step
// of a drag and its slider wandered. The swatch in use keeps the exact pick instead.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "imgui.h"

namespace harmony::extras {

// Edits rgb5 in place. exact (optional) gets the unrounded pick. True while the player changes it.
inline bool Pick5Bit(const char* label, uint8_t rgb5[3], ImGuiColorEditFlags flags, float* exact = nullptr) {
  static ImGuiID held_id = 0;  // UI thread only
  static float held[3] = {};
  const auto to5 = [](float v) { return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v * 31.0f)), 0, 31)); };
  const ImGuiID id = ImGui::GetID(label);
  float f[3] = {rgb5[0] / 31.0f, rgb5[1] / 31.0f, rgb5[2] / 31.0f};
  // Still the colour picked here: a skin, a theme or another slot chosen since then wins.
  if (id == held_id && to5(held[0]) == rgb5[0] && to5(held[1]) == rgb5[1] && to5(held[2]) == rgb5[2]) std::copy_n(held, 3, f);
  const bool changed = ImGui::ColorEdit3(label, f, flags);
  if (changed) {
    held_id = id;
    std::copy_n(f, 3, held);
    for (int k = 0; k < 3; ++k) rgb5[k] = to5(f[k]);
  }
  if (exact) std::copy_n(f, 3, exact);
  return changed;
}

}  // namespace harmony::extras
