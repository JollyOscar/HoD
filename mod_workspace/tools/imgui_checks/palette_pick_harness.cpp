// The colour swatches of the palette editor (src/pick_5bit.h) against the real Dear ImGui, headless:
// moving the circle in the picker must leave the hue slider where the player put it.
//   run: python mod_workspace/tools/imgui_checks/run_palette_pick_harness.py
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "imgui.h"
#include "imgui_internal.h"
#include "pick_5bit.h"

namespace {

constexpr ImGuiColorEditFlags kFlags =
    ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoOptions;

uint8_t g_rgb[3];
bool g_rounded = false;  // the swatch as it was: the rounded colour goes straight back in
ImVec2 g_swatch;

void Frame(ImVec2 mouse, bool down) {
  ImGuiIO& io = ImGui::GetIO();
  io.DeltaTime = 1.0f / 60.0f;
  io.AddMousePosEvent(mouse.x, mouse.y);
  io.AddMouseButtonEvent(0, down);
  ImGui::NewFrame();
  ImGui::SetNextWindowPos({20.0f, 20.0f});
  ImGui::SetNextWindowSize({300.0f, 100.0f});
  ImGui::Begin("palette", nullptr, ImGuiWindowFlags_NoSavedSettings);
  if (g_rounded) {
    float f[3] = {g_rgb[0] / 31.0f, g_rgb[1] / 31.0f, g_rgb[2] / 31.0f};
    if (ImGui::ColorEdit3("##pick", f, kFlags)) {
      for (int k = 0; k < 3; ++k) g_rgb[k] = static_cast<uint8_t>(std::lround(f[k] * 31.0f));
    }
  } else {
    harmony::extras::Pick5Bit("##pick", g_rgb, kFlags);
  }
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  g_swatch = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
  ImGui::End();
  ImGui::Render();
}

ImGuiWindow* Popup() {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  return g.OpenPopupStack.empty() ? nullptr : g.OpenPopupStack.back().Window;
}

// How far the hue wandered, in slider widths, while the circle went round. Negative: no picker.
float Drift(const char* what, bool rounded, uint8_t r, uint8_t g, uint8_t b, float slider) {
  g_rounded = rounded;
  g_rgb[0] = r, g_rgb[1] = g, g_rgb[2] = b;
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = {1280.0f, 720.0f};
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  for (int i = 0; i < 3; ++i) Frame({1.0f, 1.0f}, false);
  const ImVec2 at = g_swatch;
  Frame(at, false), Frame(at, true), Frame(at, false);
  for (int i = 0; i < 3; ++i) Frame(at, false);
  float drift = -1.0f;
  if (ImGuiWindow* w = Popup()) {
    // ColorPicker4's layout: the square, then the bar one inner spacing to its right
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 p = w->DC.CursorStartPos;
    const float bar = ImGui::GetFrameHeight(), square = bar * 12.0f - (bar + style.ItemInnerSpacing.x);
    if (slider >= 0.0f) {
      const ImVec2 s(p.x + square + style.ItemInnerSpacing.x + bar * 0.5f, p.y + slider * square);
      Frame(s, false), Frame(s, true), Frame(s, true), Frame(s, false), Frame(s, false);
    }
    const auto circle = [&](int i) {
      const float t = static_cast<float>(i) * 0.05f;
      return ImVec2(p.x + square * (0.6f + 0.3f * std::cos(t)), p.y + square * (0.5f + 0.3f * std::sin(t)));
    };
    Frame(circle(0), false), Frame(circle(0), true);
    const float set = slider >= 0.0f ? slider : ImGui::GetCurrentContext()->ColorEditSavedHue;
    drift = 0.0f;
    for (int i = 1; i < 130; ++i) {
      Frame(circle(i), true);
      drift = std::fmax(drift, std::fabs(ImGui::GetCurrentContext()->ColorEditSavedHue - set));
    }
    Frame(circle(130), false);
  }
  ImGui::DestroyContext();
  std::printf("  %-34s hue moved %.4f\n", what, static_cast<double>(drift));
  return drift;
}

}  // namespace

int main() {
  int bad = 0;
  const auto check = [&](bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    bad += !ok;
  };
  // The old way, so that this test shows the fault it is for
  check(Drift("rounded, slider moved", true, 31, 0, 0, 0.43f) > 0.01f, "the rounded colour makes the slider wander");
  check(Drift("rounded, red, slider untouched", true, 31, 0, 0, -1.0f) < 0.002f, "but not from pure red with the slider untouched");
  bool still = true;
  char name[48];
  for (int i = 1; i < 20; ++i) {
    std::snprintf(name, sizeof(name), "Pick5Bit, slider at %.2f", i * 0.05);
    const float d = Drift(name, false, 31, 0, 0, static_cast<float>(i) * 0.05f);
    still &= d >= 0.0f && d < 0.005f;
  }
  check(still, "Pick5Bit keeps the slider still wherever it is");

  // Another colour set from outside (a skin, another slot) shows at once
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = {1280.0f, 720.0f};
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  g_rounded = false;
  g_rgb[0] = 4, g_rgb[1] = 20, g_rgb[2] = 9;
  float seen[3] = {};
  io.DeltaTime = 1.0f / 60.0f;
  ImGui::NewFrame();
  ImGui::Begin("palette");
  harmony::extras::Pick5Bit("##pick", g_rgb, kFlags, seen);
  ImGui::End();
  ImGui::Render();
  ImGui::DestroyContext();
  check(std::lround(seen[0] * 31.0f) == 4 && std::lround(seen[1] * 31.0f) == 20 && std::lround(seen[2] * 31.0f) == 9,
        "a colour set from outside wins over the last pick");
  return bad ? 1 : 0;
}
