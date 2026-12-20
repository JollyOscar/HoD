// Mastery level-up popup: see level_up.h.

#include "level_up.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <string>

#include <imgui.h>

#include <rex/logging.h>

#include "mod_extras.h"
#include "ui_layout.h"

namespace harmony::level_up {
namespace {

using Clock = std::chrono::steady_clock;

constexpr const char* kOverlayId = "##hrmod_level_up";
constexpr float kShowSec = 3.5f;   // fully visible
constexpr float kFadeSec = 0.6f;   // then fades out
constexpr size_t kMaxShown = 3;    // newest ones; older ones drop off

struct Entry {
  uint32_t gid = 0;
  int level = 0;
  std::string name;  // filled on the ImGui thread (the name lookup takes the extras mutex)
  Clock::time_point at{};
};

std::atomic<bool> g_enabled{true};
std::atomic<int> g_count{0};
std::mutex g_mutex;
std::deque<Entry> g_entries;

}  // namespace

void OnMasteryLevelUp(uint32_t gid, int level) {
  g_count.fetch_add(1, std::memory_order_relaxed);
  REXLOG_INFO("[mod] Mastery level up: item {} -> Lv {}", gid, level);
  if (!Enabled()) return;
  std::lock_guard lock(g_mutex);
  // Same item again while its popup is still up (a fast multi-hit at a low level): update it.
  for (auto& e : g_entries) {
    if (e.gid == gid) {
      e.level = std::max(e.level, level);
      e.at = Clock::now();
      return;
    }
  }
  g_entries.push_back(Entry{gid, level, {}, Clock::now()});
  while (g_entries.size() > kMaxShown) g_entries.pop_front();
}

bool Enabled() { return g_enabled.load(std::memory_order_relaxed); }
void SetEnabled(bool on) {
  g_enabled.store(on, std::memory_order_relaxed);
  if (!on) {
    std::lock_guard lock(g_mutex);
    g_entries.clear();
  }
}

int TestCount() { return g_count.load(std::memory_order_relaxed); }

void Draw(ImGuiIO& io) {
  const auto now = Clock::now();
  std::deque<Entry> shown;
  {
    std::lock_guard lock(g_mutex);
    while (!g_entries.empty() &&
           std::chrono::duration<float>(now - g_entries.front().at).count() > kShowSec + kFadeSec) {
      g_entries.pop_front();
    }
    if (g_entries.empty()) return;
    for (auto& e : g_entries) {
      if (e.name.empty()) e.name = harmony::extras::ItemName(e.gid);
    }
    shown = g_entries;
  }

  constexpr ImGuiWindowFlags kFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
      ImGuiWindowFlags_AlwaysAutoResize;
  // The window fades with its newest line, so a lone popup disappears smoothly.
  float window_alpha = 0.0f;
  for (const auto& e : shown) {
    const float age = std::chrono::duration<float>(now - e.at).count();
    window_alpha = std::max(window_alpha, std::clamp(1.0f - (age - kShowSec) / kFadeSec, 0.0f, 1.0f));
  }
  ImGui::SetNextWindowBgAlpha(0.6f * window_alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, window_alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 5.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 6.0f));
  // Default: upper middle of the screen, under the stage flow banner. Movable/resizable
  // through F6 > HUD > Unlock layout like every other overlay.
  if (harmony::ui_layout::Begin(kOverlayId, ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.14f),
                                ImVec2(0.5f, 0.0f), kFlags)) {
    for (const auto& e : shown) {
      const float age = std::chrono::duration<float>(now - e.at).count();
      const float a = std::clamp(1.0f - (age - kShowSec) / kFadeSec, 0.0f, 1.0f);
      ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.35f, a), "LEVEL UP!");
      ImGui::SameLine();
      ImGui::TextColored(ImVec4(0.95f, 0.95f, 0.97f, a), "%s", e.name.c_str());
      ImGui::SameLine();
      ImGui::TextColored(ImVec4(0.55f, 1.0f, 0.6f, a), "Lv %d", e.level);
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(4);
}

}  // namespace harmony::level_up
