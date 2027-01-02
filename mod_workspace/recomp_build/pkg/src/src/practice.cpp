// The practice room: see practice.h.

#include "practice.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

#include <imgui.h>

#include <rex/logging.h>

#include "boss_hud.h"
#include "mod_extras.h"
#include "ui_layout.h"

namespace harmony::practice {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kSaveData = 0x82933588u + 4120u, kSaveDataSize = 0x3B00u;  // savedata.dat as the game holds it
constexpr double kWarpAfter = 1.5;  // seconds into the stage, when its boss is there

std::atomic<int> g_picked{0};
std::atomic<bool> g_active{false};

std::mutex g_mutex;
Options g_options;
Readout g_readout;
int g_chapter = 0;  // of the stage

// Game thread
std::vector<uint8_t> g_save, g_test_save;
Clock::time_point g_running_since{};
bool g_warped = false;

double Now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

void Restore(uint8_t* base) {
  if (g_save.size() == kSaveDataSize) std::memcpy(base + kSaveData, g_save.data(), kSaveDataSize);
}

}  // namespace

Options Get() {
  std::lock_guard lock(g_mutex);
  return g_options;
}

void Set(const Options& options) {
  std::lock_guard lock(g_mutex);
  g_options = options;
}

void SetPicked(int chapter) { g_picked.store(chapter); }
bool Picked() { return g_picked.load(std::memory_order_relaxed) != 0; }
bool Active() { return g_active.load(std::memory_order_relaxed); }

void OnSceneStep(uint8_t* base, int chapter, bool running, bool over) {
  if (over) {
    if (Active()) Restore(base);
    return;
  }
  if (!running) {
    g_running_since = {};
    g_warped = false;
    if (!Active() && Picked()) {
      g_save.assign(base + kSaveData, base + kSaveData + kSaveDataSize);
      g_active.store(true);
      std::lock_guard lock(g_mutex);
      g_readout = {};
      g_chapter = g_picked.load();
      REXLOG_INFO("[mod] Practice: Chapter {}, endless HP {}, stands still {}, no damage {}, endless MP {}", g_chapter,
                  g_options.endless_hp, g_options.stands_still, g_options.safe, g_options.full_mp);
    }
    return;
  }
  if (!Active() || g_warped) return;
  if (g_running_since == Clock::time_point{}) g_running_since = Clock::now();
  if (std::chrono::duration<double>(Clock::now() - g_running_since).count() < kWarpAfter) return;
  g_warped = true;
  extras::WarpToBoss(chapter);
}

void OnSceneStepped(uint8_t* base, bool over) {
  if (over && Active()) Restore(base);
}

void OnResults(uint8_t* base) {
  if (Active()) Restore(base);
}

void OnMenus(uint8_t* base) {
  if (!Active()) return;
  Restore(base);
  g_save.clear();
  g_active.store(false);
  REXLOG_INFO("[mod] Practice over: {}", TestDescribe());
}

bool KeepsHp(bool last_form) {
  if (!Active()) return false;
  std::lock_guard lock(g_mutex);
  return Refills(g_options, last_form);
}

float EnemyClock() {
  if (!Active()) return 1.0f;
  std::lock_guard lock(g_mutex);
  return practice::EnemyClock(g_options, g_readout.SinceHit(Now()));
}

void OnBossDamage(float damage) {
  if (!Active()) return;
  std::lock_guard lock(g_mutex);
  g_readout.Add(Now(), damage);
}

void Draw(ImGuiIO&) {
  if (!Active()) return;
  Readout now;
  int chapter = 0;
  {
    std::lock_guard lock(g_mutex);
    now = g_readout;
    chapter = g_chapter;
  }
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
  ImGui::SetNextWindowBgAlpha(0.70f);
  if (ui_layout::Begin("##hrmod_practice", ImVec2(10.0f, 78.0f), ImVec2(0.0f, 0.0f), kFlags)) {
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "PRACTICE: %s", boss_hud::BossName(chapter));
    ImGui::Text("Last hit %s   Best hit %s", Number(now.last).c_str(), Number(now.best).c_str());
    ImGui::Text("%d hits in a row: %s", now.hits, Number(now.sum).c_str());
    ImGui::Text("Per second %s   Best %s", Number(now.PerSecond()).c_str(), Number(now.best_per_second).c_str());
  }
  ImGui::End();
}

std::string TestSave(uint8_t* base, bool mark) {
  if (mark) {
    g_test_save.assign(base + kSaveData, base + kSaveData + kSaveDataSize);
    return "marked";
  }
  if (g_test_save.size() != kSaveDataSize) return "no mark";
  int count = 0;
  std::string where;
  for (uint32_t i = 0; i < kSaveDataSize; ++i) {
    if (base[kSaveData + i] == g_test_save[i]) continue;
    if (++count <= 20) where += " +" + std::to_string(i);
  }
  return "different=" + std::to_string(count) + where;
}

std::string TestDescribe() {
  std::lock_guard lock(g_mutex);
  return "hits=" + std::to_string(g_readout.hits) + " damage=" + std::to_string(static_cast<int64_t>(g_readout.total)) +
         " best=" + std::to_string(static_cast<int>(g_readout.best)) + " per_second=" + std::to_string(static_cast<int>(g_readout.best_per_second));
}

}  // namespace harmony::practice
