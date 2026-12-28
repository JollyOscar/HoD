// Boss HP bar: see boss_hud.h.

#include "boss_hud.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include <rex/logging.h>

#include "ui_layout.h"
#include "damage_meter.h"
#include "practice.h"
#include "rival.h"
#include "run_stats.h"
#include "stage_flow.h"
#include "testbot.h"

namespace harmony::boss_hud {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kHpOff = 152u;     // f32 current HP
constexpr uint32_t kMaxHpOff = 156u;  // f32 max HP
constexpr uint32_t kPosOff = 88u;     // f32 x, y

// Each chapter's boss by EnemyParam codename (stage placement names, tools/stage_map.py).
// Multi-form bosses list their forms in order: the bar follows the first form still alive.
// Ch6 Dracula's later forms (x1dr01, DRA3) wait at full HP from the stage start (bot run
// 2026-12-19). Never pick a boss by "biggest HP": Ch10 has an unkillable 999999 HP object.
struct BossInfo {
  const char* forms[3];
  const char* name;
};
constexpr BossInfo kBosses[12] = {
    {{nullptr}, ""},
    {{"fafni"}, "Gergoth"},
    {{"puppet"}, "Puppet Master"},
    {{"last"}, "Menace"},
    {{"brau"}, "Brauner"},
    {{"death"}, "Death"},
    {{"x1dr00", "x1dr01", "DRA3"}, "Dracula"},
    {{"asyu"}, "Astarte"},
    {{"DLL_Region"}, "Legion"},
    {{"DLL_PsBeel"}, "Beelzebub"},
    {{"DLL_FcDracula"}, "R. The Count"},
    {{"DLL_Ryukotsu"}, "Ryukotsuki"},
};

int FormIndex(int chapter, const std::string& name) {
  if (chapter < 1 || chapter > 11) return -1;
  for (int i = 0; i < 3 && kBosses[chapter].forms[i]; ++i) {
    if (name == kBosses[chapter].forms[i]) return i;
  }
  return -1;
}

struct Seen {
  std::string name;
  float hp = 0.0f, max_hp = 0.0f, x = 0.0f, y = 0.0f;
  float first_x = 0.0f, first_y = 0.0f;  // where it was first seen (later Ch6 forms start parked)
  bool have_first = false;
  Clock::time_point at{};
};

// A later boss form waits parked near the map origin (Ch6: (0,0) and (0,-183)) until it takes over.
bool NearParkingSpot(float x, float y) {
  return std::fabs(x) < 40.0f && (std::fabs(y) < 40.0f || std::fabs(y + 183.0f) < 40.0f);
}

struct State {
  std::mutex mutex;
  std::atomic<bool> enabled{true};
  std::atomic<bool> show_numbers{true};
  int chapter = 0;
  std::unordered_map<uint32_t, Seen> enemies;  // this stage's enemies by object, pruned when stale
  bool have_player = false;
  float px = 0.0f, py = 0.0f;
  Clock::time_point player_at{};
  // Drawing state (ImGui thread).
  uint32_t shown_obj = 0;
  float ghost = 0.0f;  // trailing HP fraction
  Clock::time_point last_change{};
  float last_frac = 1.0f;
  Clock::time_point last_draw{};
  // Highest boss form reached this stage: once a later form was hurt or a copy of a form died, the
  // bar never goes back (Ch6 keeps an unused x1dr00 copy alive after the first form dies).
  int reached_form = 0;
  Clock::time_point last_update{};
  // Logging.
  uint32_t logged_obj = 0;
  int logged_decile = 11;
};

std::atomic<float> g_reserved_bottom{0.0f};
std::atomic<float> g_test_set_hp{-1.0f};  // test bed: pending HP for the tracked boss (game thread)
std::atomic<bool> g_test_dummy{false};
std::atomic<float> g_test_set_frac{-1.0f};  // test bed: same, as a fraction of the form's max HP

State& S() {
  static State s;
  return s;
}

float LoadF32(const uint8_t* p) {
  uint32_t bits;
  std::memcpy(&bits, p, 4);
  bits = __builtin_bswap32(bits);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

struct Boss {
  uint32_t obj = 0;
  Seen e;
  bool visible = false;
  int form = -1;
};

// Under the lock: the chapter's boss and whether the bar shows. The boss is the earliest form
// with a live object; among copies of that form (Ch6 has two x1dr00) the most damaged one.
// The bar shows while it is alive, fresh, and either already hurt or the local player is near it.
Boss PickLocked(State& s, Clock::time_point now) {
  Boss b;
  if (s.chapter < 1 || s.chapter > 11) return b;
  for (const auto& [obj, e] : s.enemies) {
    if (now - e.at > std::chrono::milliseconds(500) || e.hp <= 0.0f) continue;
    const int form = FormIndex(s.chapter, e.name);
    if (form < s.reached_form) continue;
    const float frac = e.hp / e.max_hp;
    const float best = b.obj ? b.e.hp / b.e.max_hp : 2.0f;
    // Ties go to the lower address so equal copies never swap from frame to frame.
    if (!b.obj || form < b.form ||
        (form == b.form && (frac < best - 1e-6f || (std::fabs(frac - best) <= 1e-6f && obj < b.obj)))) {
      b.obj = obj;
      b.e = e;
      b.form = form;
    }
  }
  if (!b.obj) return b;
  const bool hurt = b.e.hp < b.e.max_hp - 0.01f;
  const bool near = s.have_player && now - s.player_at < std::chrono::milliseconds(1000) &&
                    std::fabs(s.px - b.e.x) < 900.0f && std::fabs(s.py - b.e.y) < 600.0f;
  // Once a later form has taken over (Ch6 Dracula), the fight is on: the next form may still be
  // parked off screen for a moment, so don't hide the bar between forms.
  b.visible = hurt || near || s.reached_form > 0;
  return b;
}

void MaybeLogLocked(State& s, const Boss& b) {
  if (!b.obj) return;
  const float frac = b.e.max_hp > 0.0f ? b.e.hp / b.e.max_hp : 0.0f;
  const int decile = std::clamp(static_cast<int>(std::ceil(frac * 10.0f)), 0, 10);
  if (b.obj != s.logged_obj) {
    s.logged_obj = b.obj;
    s.logged_decile = decile;
    REXLOG_INFO("[mod] Boss HP bar: Chapter {} boss {} ({}) {:.0f}/{:.0f}", s.chapter,
                kBosses[s.chapter].name, b.e.name, b.e.hp, b.e.max_hp);
    return;
  }
  if (decile < s.logged_decile) {
    s.logged_decile = decile;
    if (harmony::testbot::Active()) {
      REXLOG_INFO("[test] boss hp {} {:.0f}/{:.0f}", b.e.name, b.e.hp, b.e.max_hp);
    }
  }
}

}  // namespace

bool Enabled() { return S().enabled.load(std::memory_order_relaxed); }
void SetEnabled(bool on) { S().enabled.store(on, std::memory_order_relaxed); }
bool ShowNumbers() { return S().show_numbers.load(std::memory_order_relaxed); }
void SetShowNumbers(bool on) { S().show_numbers.store(on, std::memory_order_relaxed); }

bool Wanted() {
  return harmony::stage_flow::IsInStage() &&
         (Enabled() || harmony::testbot::Active() || harmony::practice::Active() || harmony::damage_meter::Wanted() || harmony::rival::Wanted());
}

bool Fighting() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  const auto now = Clock::now();
  const Boss b = PickLocked(s, now);
  if (!b.obj) return false;
  // Closer than the bar needs it: some stages lead past the boss's room long before.
  const bool here = s.have_player && now - s.player_at < std::chrono::milliseconds(1000) && std::fabs(s.px - b.e.x) < 420.0f &&
                    std::fabs(s.py - b.e.y) < 260.0f;
  return here || b.e.hp < b.e.max_hp - 0.01f || s.reached_form > 0;
}

float FullHp() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  float most = 0.0f;
  for (const auto& [obj, e] : s.enemies) {
    if (FormIndex(s.chapter, e.name) == 0) most = std::max(most, e.max_hp);
  }
  return most;
}

const char* BossName(int chapter) { return kBosses[chapter >= 1 && chapter <= 11 ? chapter : 0].name; }

void OnLocalPlayerPos(float x, float y) {
  if (!std::isfinite(x) || !std::isfinite(y)) return;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  s.px = x;
  s.py = y;
  s.have_player = true;
  s.player_at = Clock::now();
}

void OnEnemyUpdate(uint8_t* base, uint32_t obj, const std::string& name) {
  const uint8_t* p = base + obj;
  const float hp = LoadF32(p + kHpOff), max_hp = LoadF32(p + kMaxHpOff);
  if (!std::isfinite(hp) || !std::isfinite(max_hp) || max_hp <= 0.0f || max_hp > 1e7f ||
      hp > max_hp * 1.01f) {
    return;
  }
  const auto now = Clock::now();
  const int chapter = harmony::stage_flow::CurrentStageChapter();
  auto& s = S();
  std::lock_guard lock(s.mutex);
  // A new chapter, or a gap in updates (stage reload, restart, return to lobby) starts over.
  if (chapter != s.chapter || now - s.last_update > std::chrono::seconds(2)) {
    s.chapter = chapter;
    s.enemies.clear();
    s.logged_obj = 0;
    s.reached_form = 0;
    harmony::damage_meter::OnStageReset(chapter);
  }
  s.last_update = now;
  if (s.enemies.size() > 512) {
    for (auto it = s.enemies.begin(); it != s.enemies.end();) {
      it = now - it->second.at > std::chrono::seconds(2) ? s.enemies.erase(it) : std::next(it);
    }
  }
  auto& e = s.enemies[obj];
  const bool known = e.at != Clock::time_point{} && e.name == name;
  const float prev_hp = e.hp;
  if (e.name != name) e.name = name;
  e.hp = std::max(hp, 0.0f);
  e.max_hp = max_hp;
  e.x = LoadF32(p + kPosOff);
  e.y = LoadF32(p + kPosOff + 4u);
  e.at = now;
  if (!e.have_first) {
    e.have_first = true;
    e.first_x = e.x;
    e.first_y = e.y;
  }
  const int form = FormIndex(chapter, name);
  if (known && e.hp < prev_hp) {
    harmony::damage_meter::OnEnemyHp(obj, prev_hp, e.hp, form >= 0, max_hp);
    // The boss's last form went down: the fight is over.
    if (form >= 0 && e.hp <= 0.0f && (form == 2 || !kBosses[chapter].forms[form + 1])) {
      harmony::damage_meter::OnBossDown(chapter, kBosses[chapter].name, max_hp);
      harmony::run_stats::OnBossDown();
    }
  }
  if (form >= 0) {
    const bool hurt = hp < max_hp - 0.01f;
    // A later form that left its parking spot has taken over, even if this machine never saw the
    // earlier form die (a guest whose copy of form 2 still shows HP after the host's killing hit).
    const bool moved_in = form > 0 && hp > 0.0f && !NearParkingSpot(e.x, e.y) &&
                          (std::fabs(e.x - e.first_x) > 16.0f || std::fabs(e.y - e.first_y) > 16.0f);
    const int reached = hp <= 0.0f ? form + 1 : ((hurt || moved_in) ? form : 0);
    if (reached > s.reached_form && reached < 3 && kBosses[chapter].forms[reached]) {
      s.reached_form = reached;
      REXLOG_INFO("[mod] Boss HP bar: Chapter {} boss form {} reached", chapter, reached + 1);
    }
  }
  if (form >= 0) {
    const Boss b = PickLocked(s, now);
    const float want_frac = g_test_set_frac.load(std::memory_order_relaxed);
    const float want = want_frac >= 0.0f ? max_hp * want_frac : g_test_set_hp.load(std::memory_order_relaxed);
    if (want >= 0.0f && b.obj == obj && harmony::testbot::Active()) {
      // Test bed only: one boss form at a set HP so a single hit ends it.
      const float v = std::min(want, max_hp);
      uint32_t bits;
      std::memcpy(&bits, &v, 4);
      bits = __builtin_bswap32(bits);
      std::memcpy(base + obj + kHpOff, &bits, 4);
      g_test_set_hp.store(-1.0f, std::memory_order_relaxed);
      g_test_set_frac.store(-1.0f, std::memory_order_relaxed);
      e.hp = v;
      REXLOG_INFO("[test] boss hp set {} {:.0f}/{:.0f}", name, v, max_hp);
    }
    if (g_test_dummy.load(std::memory_order_relaxed) && b.obj == obj && hp > 0.0f && hp < max_hp && harmony::testbot::Active()) {
      uint32_t bits;
      std::memcpy(&bits, &max_hp, 4);
      bits = __builtin_bswap32(bits);
      std::memcpy(base + obj + kHpOff, &bits, 4);
      e.hp = max_hp;
    }
    // Practice: this form can't be beaten. Not before it is there to be fought (a later form waits at full HP).
    // Asks e.hp, which a test's set HP is in already: read again on the next update, a hit in between could end the fight.
    if (e.hp > 0.0f && harmony::practice::KeepsHp(form == 2 || !kBosses[chapter].forms[form + 1])) {
      const float full = std::max(max_hp, harmony::practice::kManyHp);
      if (e.hp < full || max_hp < full) {
        uint32_t bits;
        std::memcpy(&bits, &full, 4);
        bits = __builtin_bswap32(bits);
        std::memcpy(base + obj + kHpOff, &bits, 4);
        std::memcpy(base + obj + kMaxHpOff, &bits, 4);
        e.hp = e.max_hp = full;
      }
    }
    MaybeLogLocked(s, PickLocked(s, now));
  }
}

float ReservedBottom() { return g_reserved_bottom.load(std::memory_order_relaxed); }

void Draw(ImGuiIO& io) {
  auto& s = S();
  g_reserved_bottom.store(0.0f, std::memory_order_relaxed);
  const auto now = Clock::now();
  Boss b;
  std::string boss_name;
  float ghost = 0.0f;
  {
    std::lock_guard lock(s.mutex);
    if (!Enabled() || !harmony::stage_flow::IsInStage() || harmony::practice::KeepsHp(false)) return;  // endless HP: nothing to show
    b = PickLocked(s, now);
    if (!b.visible) {
      s.shown_obj = 0;
      return;
    }
    boss_name = kBosses[s.chapter].name;
    const float frac = std::clamp(b.e.hp / b.e.max_hp, 0.0f, 1.0f);
    const float dt = s.last_draw == Clock::time_point{}
                         ? 0.0f
                         : std::min(0.1f, std::chrono::duration<float>(now - s.last_draw).count());
    s.last_draw = now;
    if (b.obj != s.shown_obj) {
      s.shown_obj = b.obj;
      s.ghost = frac;
      s.last_frac = frac;
    }
    if (frac < s.last_frac - 1e-5f) s.last_change = now;
    s.last_frac = frac;
    // The trailing segment holds for 0.5 s after a hit, then drains at 40% of the bar per second.
    if (s.ghost < frac) s.ghost = frac;
    if (now - s.last_change > std::chrono::milliseconds(500)) s.ghost = std::max(frac, s.ghost - 0.4f * dt);
    ghost = s.ghost;
  }
  DrawBar(io, "##hrmod_boss_hp", {boss_name, b.e.hp, b.e.max_hp, ghost});
}

void DrawBar(ImGuiIO& io, const char* id, const Bar& bar) {
  const float frac = std::clamp(bar.hp / bar.max_hp, 0.0f, 1.0f);

  // F6 > HUD > Unlock layout: the player's size for the bar.
  const float ui_scale = ui_layout::Scale(id);
  const float w = std::clamp(io.DisplaySize.x * 0.5f, 320.0f, 900.0f) * ui_scale;
  const float bar_h = std::max(10.0f, io.DisplaySize.y * 0.018f) * ui_scale;
  constexpr ImGuiWindowFlags kFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
  constexpr float kBottomGap = 10.0f;
  ImGui::SetNextWindowSize(ImVec2(w + 16.0f, 0.0f), ImGuiCond_Always);
  // A translucent dark panel behind the name and numbers keeps them readable on light stages.
  ImGui::SetNextWindowBgAlpha(0.55f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 4.0f));
  if (harmony::ui_layout::Begin(id,
                                ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - kBottomGap),
                                ImVec2(0.5f, 1.0f), kFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextColored(ImVec4(0.98f, 0.88f, 0.60f, 1.0f), "%s", bar.name.c_str());
    if (ShowNumbers()) {
      const std::string txt = fmt::format("{:.0f} / {:.0f}", std::ceil(bar.hp), bar.max_hp);
      ImGui::SameLine(w - ImGui::CalcTextSize(txt.c_str()).x + 8.0f);
      ImGui::TextColored(ImVec4(0.85f, 0.85f, 0.88f, 1.0f), "%s", txt.c_str());
    }
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + bar_h);
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(p0.x - 2, p0.y - 2), ImVec2(p1.x + 2, p1.y + 2), IM_COL32(10, 8, 12, 200), 3.0f);
    dl->AddRectFilled(p0, p1, IM_COL32(45, 20, 24, 230), 2.0f);
    if (bar.ghost > frac) {
      dl->AddRectFilled(ImVec2(p0.x + w * frac, p0.y), ImVec2(p0.x + w * bar.ghost, p1.y),
                        IM_COL32(240, 210, 140, 220));
    }
    if (frac > 0.0f) {
      dl->AddRectFilledMultiColor(p0, ImVec2(p0.x + w * frac, p1.y), IM_COL32(205, 30, 40, 255),
                                  IM_COL32(235, 60, 55, 255), IM_COL32(150, 15, 25, 255),
                                  IM_COL32(120, 10, 20, 255));
    }
    for (int i = 1; i < 4; ++i) {  // quarter ticks
      const float x = p0.x + w * 0.25f * static_cast<float>(i);
      dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y), IM_COL32(0, 0, 0, 110), 1.0f);
    }
    dl->AddRect(ImVec2(p0.x - 1, p0.y - 1), ImVec2(p1.x + 1, p1.y + 1), IM_COL32(200, 170, 110, 200), 2.0f);
    ImGui::Dummy(ImVec2(w, bar_h + 2.0f));
    // Notices (bottom centre) stack above the bar instead of covering it, unless the player moved it.
    g_reserved_bottom.store(ui_layout::IsMoved(id) ? 0.0f : ImGui::GetWindowHeight() + kBottomGap + 4.0f,
                            std::memory_order_relaxed);
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

bool TestBossHurt() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  const Boss b = PickLocked(s, Clock::now());
  return b.obj && (b.form > 0 || b.e.hp < b.e.max_hp - 0.01f);
}

void TestSetBossHp(float hp) { g_test_set_hp.store(hp, std::memory_order_relaxed); }
void TestDummy(bool on) { g_test_dummy.store(on, std::memory_order_relaxed); }
void TestSetBossHpFrac(float frac) { g_test_set_frac.store(frac, std::memory_order_relaxed); }

float TestBossHpFrac() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  const Boss b = PickLocked(s, Clock::now());
  if (!b.obj || !(b.e.max_hp > 0.0f)) return 1.0f;
  return b.e.hp / b.e.max_hp;
}

bool TestBossPos(float* x, float* y) {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  const Boss b = PickLocked(s, Clock::now());
  if (!b.obj) return false;
  *x = b.e.x;
  *y = b.e.y;
  return true;
}

bool TestBossDown() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (s.chapter < 1 || s.chapter > 11) return false;
  int last = 0;
  while (last < 2 && kBosses[s.chapter].forms[last + 1]) ++last;
  for (const auto& [obj, e] : s.enemies) {
    if (FormIndex(s.chapter, e.name) == last && e.hp <= 0.0f) return true;
  }
  return false;
}

int TestBossForm() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return PickLocked(s, Clock::now()).form;
}

std::string DescribeForTest() {
  auto& s = S();
  const auto now = Clock::now();
  std::lock_guard lock(s.mutex);
  const Boss b = PickLocked(s, now);
  std::vector<std::pair<float, std::string>> big;
  for (const auto& [obj, e] : s.enemies) {
    if (now - e.at > std::chrono::milliseconds(500)) continue;
    big.emplace_back(e.max_hp, fmt::format("{}@{:#x} {:.0f}/{:.0f} ({:.0f}, {:.0f})", e.name, obj, e.hp,
                                           e.max_hp, e.x, e.y));
  }
  std::sort(big.begin(), big.end(), [](const auto& a, const auto& c) { return a.first > c.first; });
  std::string top;
  for (size_t i = 0; i < big.size() && i < 4; ++i) top += (i ? "; " : "") + big[i].second;
  const int ch = std::clamp(s.chapter, 0, 11);
  const char* code = ch >= 1 ? kBosses[ch].forms[0] : "none";
  return fmt::format("chapter={} boss_code={} form={} tracked={} hp={:.0f} max={:.0f} visible={} player=({:.0f}, {:.0f}) "
                     "biggest=[{}]",
                     s.chapter, code, b.form, b.obj ? b.e.name : "none",
                     b.e.hp, b.e.max_hp, b.visible, s.px, s.py, top);
}

bool IsBossForm(int chapter, const std::string& name) { return FormIndex(chapter, name) >= 0; }

}  // namespace harmony::boss_hud
