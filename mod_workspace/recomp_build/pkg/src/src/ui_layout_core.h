// Overlay placement math for ui_layout.cpp, kept free of ImGui so it can be tested offline
// (mod_workspace/tools/tests/ui_layout_core_test.cpp, plain g++).
#pragma once

#include <algorithm>

namespace harmony::ui_layout::core {

// The window's anchor point (where its pivot sits) moved so the whole window stays on screen.
// A window wider or taller than the screen keeps its left / top edge at 0. size <= 0 (not known
// yet) leaves that axis alone.
inline float ClampAxis(float anchor, float size, float pivot, float display) {
  if (!(size > 0.0f) || !(display > 0.0f)) return anchor;
  const float left = anchor - size * pivot;
  const float clamped = std::clamp(left, 0.0f, std::max(0.0f, display - size));
  return clamped + size * pivot;
}

}  // namespace harmony::ui_layout::core
