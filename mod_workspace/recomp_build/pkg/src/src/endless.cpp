// Endless mode: wave scaling + run scoreboard. See endless.h.

#include "endless.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include <rex/logging.h>

#include "ui_layout.h"
#include "damage_meter.h"
#include "endless_core.h"
#include "party_scale.h"
#include "run_stats.h"
#include "stage_flow.h"
#include "testbot.h"

namespace harmony::endless {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kHpOff = 152u;     // f32 current HP (boss_hud.cpp, damage_meter.cpp)
constexpr uint32_t kMaxHpOff = 156u;  // f32 max HP
constexpr const char* kTierNames[4] = {"Normal", "Hard", "Hard+", "Legend"};

// Numbers keep arriving after a stage ends (teammates' final packets); the card waits this long.
constexpr auto kEndGrace = std::chrono::seconds(6);
// A new stage's first seconds can still show the previous stage (the meter resets on the first
// enemy update), so sampling starts this long after the stage starts.
constexpr auto kStageSettle = std::chrono::seconds(3);
constexpr auto kCardTime = std::chrono::seconds(10);  // Frank, 2026-12-21: 30 s felt like it never left

std::atomic<int> g_wave{0};
std::atomic<bool> g_any_scaled{false};  // s.hp holds enemies that may still carry a multiplier
std::atomic<float> g_hp{1.0f}, g_atk{1.0f}, g_speed{1.0f};
std::atomic<bool> g_card_enabled{true};

struct Row {
  uint32_t vip = 0;  // 0 = this client
  bool local = false;
  std::string name;
  float boss_damage = 0.0f, total_damage = 0.0f;
  int kills = 0, deaths = 0, heals = 0;
  uint32_t taken = 0;
};

struct State {
  std::mutex mutex;
  std::unordered_map<uint32_t, core::HpTrack> hp;  // enemy object -> scaling
  bool run_active = false;
  bool ending = false;
  Clock::time_point ending_until{};
  Clock::time_point stage_started{};
  Clock::time_point last_sample{};
  std::map<uint32_t, Row> stage;  // the running stage, per player (highest seen; numbers only grow)
  std::map<uint32_t, Row> run;    // finished stages of this run
  int stages_folded = 0;
  RunSummary summary;
  std::vector<Row> card_rows;
  bool have_card = false;
  bool card_open = false;
  Clock::time_point card_at{};
};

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

void StoreF32(uint8_t* p, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  bits = __builtin_bswap32(bits);
  std::memcpy(p, &bits, 4);
}

void FoldLocked(State& s) {
  for (const auto& [vip, r] : s.stage) {
    auto& t = s.run[vip];
    t.vip = r.vip;
    t.local = r.local;
    if (!r.name.empty()) t.name = r.name;
    t.boss_damage += r.boss_damage;
    t.total_damage += r.total_damage;
    t.kills += r.kills;
    t.deaths += r.deaths;
    t.heals += r.heals;
    t.taken += r.taken;
  }
  if (!s.stage.empty()) ++s.stages_folded;
  s.stage.clear();
}

std::vector<Row> SortedRows(const std::map<uint32_t, Row>& m) {
  std::vector<Row> rows;
  for (const auto& [vip, r] : m) rows.push_back(r);
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
    if (a.boss_damage != b.boss_damage) return a.boss_damage > b.boss_damage;
    if (a.total_damage != b.total_damage) return a.total_damage > b.total_damage;
    return a.name < b.name;  // same order on every machine
  });
  return rows;
}

std::string RowsText(const std::vector<Row>& rows) {
  std::string out;
  for (const auto& r : rows) {
    out += fmt::format("{}[{}{} boss={:.0f} total={:.0f} kills={} deaths={} taken={} heals={}]",
                       out.empty() ? "" : ";", r.name, r.local ? "*" : "", r.boss_damage,
                       r.total_damage, r.kills, r.deaths, r.taken, r.heals);
  }
  return out;
}

std::string FormatMs(uint32_t ms) {
  const uint32_t h = ms / 3600000u, m = (ms / 60000u) % 60u, sec = (ms / 1000u) % 60u;
  return h ? fmt::format("{}:{:02}:{:02}", h, m, sec) : fmt::format("{}:{:02}", m, sec);
}

// Reads the MVP card's and the stage results' numbers (their own locks; ours is not held).
std::vector<Row> Sample() {
  std::vector<Row> rows;
  for (const auto& p : harmony::run_stats::PartySnapshot()) {
    Row r;
    r.vip = p.local ? 0u : p.vip;
    r.local = p.local;
    r.name = p.name;
    r.deaths = p.deaths;
    r.taken = p.damage_taken;
    r.heals = p.heals;
    // A teammate's own totals (run_stats packet): used when the meter has nothing for them (it
    // was reset after a wipe, or they share no meter).
    if (p.dealt_known) {
      r.boss_damage = p.boss_damage;
      r.total_damage = p.total_damage;
      r.kills = p.kills;
    }
    // The meter's numbers come first when it has them: it holds the party's boss damage to the boss
    // HP really lost (hits into Gergoth's 50% lock don't count), so they can be a little lower than
    // a teammate's earlier run_stats packet. Same rows on every machine -> same numbers.
    harmony::damage_meter::DealtTotals d;
    if (harmony::damage_meter::LookupDealt(r.vip, &d)) {
      if (d.boss_damage > 0.0f || d.total_damage > 0.0f) {
        r.boss_damage = d.boss_damage;
        r.total_damage = d.total_damage;
      }
      r.kills = std::max(r.kills, d.kills);
    }
    rows.push_back(std::move(r));
  }
  return rows;
}

}  // namespace

// ---- Scaling ----

void SetScaling(int wave, int chapter, int tier, int start_tier) {
  wave = core::ClampWave(wave);
  tier = std::clamp(tier, 0, 3);
  start_tier = std::clamp(start_tier, 0, 3);
  static std::atomic<int> s_key{-1};
  const int key = ((wave * 16 + std::clamp(chapter, 0, 11)) * 4 + tier) * 4 + start_tier;
  g_wave.store(wave, std::memory_order_relaxed);
  if (s_key.exchange(key, std::memory_order_relaxed) == key) return;
  const core::StageScale sc = core::ForStage(wave, chapter, tier, start_tier);
  g_hp.store(sc.hp, std::memory_order_relaxed);
  g_atk.store(sc.atk, std::memory_order_relaxed);
  g_speed.store(sc.speed, std::memory_order_relaxed);
  if (wave > 0) {
    REXLOG_INFO("[mod] Endless: wave {} (curve over {}: HP x{:.2f}, damage x{:.2f}, speed x{:.2f}) on Chapter {} {} "
                "-> on top of the stage: HP x{:.3f}, damage x{:.3f}, speed x{:.3f}",
                wave, kTierNames[start_tier], core::HpMult(wave), core::AtkMult(wave), core::SpeedMult(wave),
                chapter, kTierNames[tier], sc.hp, sc.atk, sc.speed);
  } else {
    REXLOG_INFO("[mod] Endless: off");
  }
}

int Wave() { return g_wave.load(std::memory_order_relaxed); }
bool HpTracking() {
  return Wave() > 0 || g_any_scaled.load(std::memory_order_relaxed) ||
         harmony::party_scale::BossMult() != 1.0f;
}
float EnemyHpMult() { return g_hp.load(std::memory_order_relaxed); }
float EnemyAtkMult() { return g_atk.load(std::memory_order_relaxed); }
float EnemySpeedMult() { return g_speed.load(std::memory_order_relaxed); }

void OnEnemyUpdate(uint8_t* base, uint32_t obj, float extra) {
  const float target = EnemyHpMult() * extra;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  auto it = s.hp.find(obj);
  if (it == s.hp.end()) {
    // Endless off, not a scaled boss and never scaled: nothing to keep track of.
    if (target == 1.0f) return;
    // Never cleared while a run can scale: forgetting a scaled enemy would scale it again.
    // Entries of dead objects are harmless (a reused address shows a different max HP).
    if (s.hp.size() >= 65536) return;
    it = s.hp.emplace(obj, core::HpTrack{}).first;
    g_any_scaled.store(true, std::memory_order_relaxed);
  }
  uint8_t* p = base + obj;
  float hp = LoadF32(p + kHpOff), max_hp = LoadF32(p + kMaxHpOff);
  if (core::Rescale(it->second, hp, max_hp, target)) {
    StoreF32(p + kMaxHpOff, max_hp);
    StoreF32(p + kHpOff, hp);
    if (harmony::testbot::Active()) {
      static int logged = 0;
      if (logged < 30) {
        ++logged;
        REXLOG_INFO("[test] endless scaled enemy {:#x}: {:.0f}/{:.0f} (base max {:.0f}, x{:.2f}, party x{:.2f})",
                    obj, hp, max_hp, it->second.base_max, target, extra);
      }
    }
  }
  // Run over (target x1): once this enemy is back at its own HP, stop tracking it.
  if (target == 1.0f && (!it->second.valid || it->second.applied == 1.0f)) {
    s.hp.erase(it);
    g_any_scaled.store(!s.hp.empty(), std::memory_order_relaxed);
  }
}

// ---- Run scoreboard ----

void OnRunStarted() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  s.run_active = true;
  s.ending = false;
  if (Wave() <= 1 && harmony::party_scale::BossMult() == 1.0f) {
    s.hp.clear();  // nothing is scaled at wave 1 (unless party-size boss scaling is on)
    g_any_scaled.store(false, std::memory_order_relaxed);
  }
  s.stage.clear();
  s.run.clear();
  s.stages_folded = 0;
  s.card_open = false;
  s.stage_started = Clock::now();
  REXLOG_INFO("[mod] Endless run started");
}

void OnStageStarted() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  // s.hp is kept: the next stage's enemies already update (and get scaled) while it loads, before
  // this event, so clearing here scaled them twice (bot run 2026-12-20: wave 2 Gergoth 2222, not
  // 1932). A reused object address is recognised by its max HP instead (core::Rescale).
  s.stage_started = Clock::now();
  if (Wave() == 0 && harmony::party_scale::BossMult() == 1.0f) {
    // No run and no party boss scaling: this stage's enemies were never scaled; entries left by a
    // run that ended (dead or unloaded enemies) only cost a lookup per enemy update. With party
    // scaling on, the boss may already be scaled while the stage loads: forgetting it would scale it
    // twice.
    s.hp.clear();
    g_any_scaled.store(false, std::memory_order_relaxed);
  }
  if (!s.run_active || s.ending) return;
  FoldLocked(s);
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] endless run so far ({} stages): {}", s.stages_folded, RowsText(SortedRows(s.run)));
  }
}

void OnRunEnded(const RunSummary& summary) {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (!s.run_active || s.ending) return;
  s.ending = true;
  s.ending_until = Clock::now() + kEndGrace;
  s.summary = summary;
}

bool RunActive() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return s.run_active && !s.ending;
}

void Tick() {
  auto& s = S();
  const auto now = Clock::now();
  bool sample = false;
  {
    std::lock_guard lock(s.mutex);
    if (!s.run_active) return;
    if (now - s.last_sample < std::chrono::milliseconds(500)) return;
    s.last_sample = now;
    const bool in_stage = harmony::stage_flow::IsInStage() || harmony::stage_flow::IsOnResultsScreen();
    sample = s.ending || (in_stage && now - s.stage_started >= kStageSettle);
  }
  std::vector<Row> rows;
  if (sample) rows = Sample();
  std::lock_guard lock(s.mutex);
  if (!s.run_active) return;
  for (auto& r : rows) {
    // After the run ended our own numbers are final (what we did since is not part of the run);
    // the grace period only waits for teammates' last packets.
    if (s.ending && r.local) continue;
    auto& t = s.stage[r.vip];
    t.vip = r.vip;
    t.local = r.local;
    if (!r.name.empty()) t.name = r.name;
    // Latest numbers, not the highest: the meter's party scaling can lower a row a little once a
    // teammate's damage arrives. An empty sample (meter just reset) keeps what we had.
    if (r.boss_damage > 0.0f || r.total_damage > 0.0f) {
      t.boss_damage = r.boss_damage;
      t.total_damage = r.total_damage;
    }
    t.kills = std::max(t.kills, r.kills);
    t.deaths = std::max(t.deaths, r.deaths);
    t.heals = std::max(t.heals, r.heals);
    t.taken = std::max(t.taken, r.taken);
  }
  if (s.ending && now >= s.ending_until) {
    FoldLocked(s);
    s.run_active = false;
    s.ending = false;
    s.card_rows = SortedRows(s.run);
    s.have_card = true;
    s.card_open = true;
    s.card_at = now;
    const auto& m = s.summary;
    REXLOG_INFO("[mod] Endless run over ({}): wave {} ({} bosses beaten, loop {}, {} from {}), {}{} | rows={}",
                m.reason, m.wave, m.waves_cleared, m.loop, kTierNames[std::clamp(m.tier_mode, 0, 3)],
                kTierNames[std::clamp(m.start_tier, 0, 3)], FormatMs(m.total_ms), m.new_best ? ", new best" : "",
                RowsText(s.card_rows));
  }
}

bool CardEnabled() { return g_card_enabled.load(std::memory_order_relaxed); }
void SetCardEnabled(bool on) { g_card_enabled.store(on, std::memory_order_relaxed); }

void ShowLastCard() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (!s.have_card) return;
  s.card_open = true;
  s.card_at = Clock::now();
}

bool HaveLastCard() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return s.have_card;
}

void Draw(ImGuiIO& io) {
  auto& s = S();
  std::vector<Row> rows;
  RunSummary m;
  {
    std::lock_guard lock(s.mutex);
    if (!s.card_open) return;
    // Closes on its own, or when the next run / stage gets going.
    if (Clock::now() - s.card_at > kCardTime || (s.run_active && !s.ending)) {
      s.card_open = false;
      REXLOG_INFO("[mod] Endless scoreboard card closed after {} ms",
                  std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - s.card_at).count());
      return;
    }
    rows = s.card_rows;
    m = s.summary;
  }
  if (!CardEnabled()) return;
  float party_boss = 0.0f;
  for (const auto& r : rows) party_boss += r.boss_damage;

  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
  ImGui::SetNextWindowBgAlpha(0.90f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 12.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.80f, 0.35f, 0.95f, 0.9f));
  if (harmony::ui_layout::Begin("##hrmod_endless_card",
                                ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.22f),
                                ImVec2(0.5f, 0.0f), kFlags)) {
    ImGui::TextColored(ImVec4(0.85f, 0.55f, 1.0f, 1.0f), "ENDLESS RUN OVER");
    if (m.new_best) {
      ImGui::SameLine();
      ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "  NEW BEST!");
    }
    ImGui::Text("Wave %d reached   |   %d boss%s beaten   |   loop %d   |   started on %s, loot %s   |   %s",
                m.wave, m.waves_cleared, m.waves_cleared == 1 ? "" : "es", m.loop,
                kTierNames[std::clamp(m.start_tier, 0, 3)], kTierNames[std::clamp(m.tier_mode, 0, 3)],
                FormatMs(m.total_ms).c_str());
    ImGui::TextDisabled("Ended: %s. Last wave's enemies over %s: HP x%.2f, damage x%.2f, speed x%.2f",
                        m.reason.c_str(), kTierNames[std::clamp(m.start_tier, 0, 3)],
                        core::HpMult(m.wave), core::AtkMult(m.wave), core::SpeedMult(m.wave));
    ImGui::Separator();
    if (rows.empty()) {
      ImGui::TextDisabled("No numbers recorded (MVP card sharing off, or no stage finished).");
    } else if (ImGui::BeginTable("##endless_rows", 7, ImGuiTableFlags_SizingFixedFit)) {
      ImGui::TableSetupColumn("Player");
      ImGui::TableSetupColumn("Boss damage");
      ImGui::TableSetupColumn("Total");
      ImGui::TableSetupColumn("Kills");
      ImGui::TableSetupColumn("Deaths");
      ImGui::TableSetupColumn("Dmg taken");
      ImGui::TableSetupColumn("Heals");
      ImGui::TableHeadersRow();
      for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (i == 0 && r.boss_damage > 0.0f && rows.size() > 1) {
          ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.25f, 1.0f), "MVP");
          ImGui::SameLine();
        }
        ImGui::TextColored(r.local ? ImVec4(0.55f, 0.85f, 1.0f, 1.0f) : ImVec4(0.92f, 0.92f, 0.92f, 1.0f), "%s",
                           r.name.empty() ? "?" : r.name.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%.0f (%.0f%%)", r.boss_damage, party_boss > 0.0f ? r.boss_damage * 100.0f / party_boss : 0.0f);
        ImGui::TableNextColumn();
        ImGui::Text("%.0f", r.total_damage);
        ImGui::TableNextColumn();
        ImGui::Text("%d", r.kills);
        ImGui::TableNextColumn();
        if (r.deaths > 0) {
          ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.50f, 1.0f), "%d", r.deaths);
        } else {
          ImGui::TextUnformatted("0");
        }
        ImGui::TableNextColumn();
        ImGui::Text("%u", r.taken);
        ImGui::TableNextColumn();
        ImGui::Text("%d", r.heals);
      }
      ImGui::EndTable();
    }
  }
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);
}

std::string DescribeForTest() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return fmt::format("wave={} hp={:.2f} atk={:.2f} speed={:.2f} run_active={} ending={} stages={} tracked={} "
                     "stage=[{}] run=[{}]",
                     Wave(), EnemyHpMult(), EnemyAtkMult(), EnemySpeedMult(), s.run_active, s.ending,
                     s.stages_folded, s.hp.size(), RowsText(SortedRows(s.stage)), RowsText(SortedRows(s.run)));
}

}  // namespace harmony::endless
