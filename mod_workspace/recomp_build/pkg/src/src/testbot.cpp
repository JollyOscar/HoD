// harmonyrecomp - dev-only scripted test driver (see testbot.h).

#include "testbot.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "mod_extras.h"
#include "achievements.h"
#include "book_loadouts.h"
#include "menu_modes.h"
#include "menu_pages.h"
#include "database.h"
#include "database_row.h"
#include "mod_tiers.h"
#include "enemy_speed.h"
#include "fps_probe.h"
#include "boss_hud.h"
#include "card_aura.h"
#include "card_rewards.h"
#include "clean_spawn.h"
#include "crits.h"
#include "curses.h"
#include "party_scale.h"
#include "lobby_countdown.h"
#include "prestige.h"
#include "prestige_page.h"
#include "prestige_rows.h"
#include "player_cards.h"
#include "practice.h"
#include "daily.h"
#include "damage_meter.h"
#include "balance_probe.h"
#include "rival.h"
#include "run_stats.h"
#include "map_ping.h"
#include "teammates.h"
#include "voice_language.h"
#include "sorin_crush.h"
#include "rafe_cards.h"
#include "sorin_moves.h"
#include "jukebox.h"
#include "game_dialog_nav.h"
#include "pity.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "stage_flow.h"
#include "skill_levels.h"
#include "tier_records.h"
#include "ui_pad.h"

#define TEST_LOG(...) REXLOG_INFO("[test] {}", fmt::format(__VA_ARGS__))

namespace harmony::testbot {
namespace {

using Clock = std::chrono::steady_clock;

std::string Env(const char* name) {
  const char* v = std::getenv(name);
  return v ? std::string(v) : std::string();
}

// ---- Synthetic pad -------------------------------------------------------------

struct ButtonName {
  const char* name;
  uint16_t bit;  // XInput button bit; 0 = analog trigger
};
constexpr ButtonName kButtons[] = {
    {"Up", 0x0001},    {"Down", 0x0002}, {"Left", 0x0004}, {"Right", 0x0008},
    {"Start", 0x0010}, {"Back", 0x0020}, {"LS", 0x0040},   {"RS", 0x0080},
    {"LB", 0x0100},    {"RB", 0x0200},   {"A", 0x1000},    {"B", 0x2000},
    {"X", 0x4000},     {"Y", 0x8000},    {"LT", 0},        {"RT", 0},
};

std::atomic<uint32_t> g_buttons{0};
std::atomic<uint32_t> g_lt{0};
std::atomic<uint32_t> g_rt{0};
std::atomic<int32_t> g_lx{0};
int g_enemy_side = 1;  // the script thread only: which way the enemy of the last warp_enemy is
std::atomic<int32_t> g_ly{0};
std::atomic<uint32_t> g_packet{1};

bool g_enemy_left = false;  // on which side of him the last warp_enemy left the enemy

// "A", "A+B", "RT" -> button bits plus trigger flags. "Toward" = Left or Right, to that enemy. False on an unknown name.
bool ParseButtons(const std::string& spec, uint16_t* bits, bool* lt, bool* rt) {
  *bits = 0;
  *lt = *rt = false;
  size_t pos = 0;
  while (pos <= spec.size()) {
    size_t plus = spec.find('+', pos);
    if (plus == std::string::npos) plus = spec.size();
    std::string name = spec.substr(pos, plus - pos);
    if (name == "Toward") name = g_enemy_left ? "Left" : "Right";
    bool found = false;
    for (const auto& b : kButtons) {
      if (name == b.name) {
        found = true;
        if (name == "LT") {
          *lt = true;
        } else if (name == "RT") {
          *rt = true;
        } else {
          *bits |= b.bit;
        }
      }
    }
    if (!found) return false;
    pos = plus + 1;
  }
  return true;
}

void SetPressed(uint16_t bits, bool lt, bool rt, bool down) {
  if (down) {
    g_buttons.fetch_or(bits);
    if (lt) g_lt = 255;
    if (rt) g_rt = 255;
  } else {
    g_buttons.fetch_and(~static_cast<uint32_t>(bits));
    if (lt) g_lt = 0;
    if (rt) g_rt = 0;
  }
}

void ReleaseAll() {
  g_buttons = 0;
  g_lt = 0;
  g_rt = 0;
  g_lx = 0;
  g_ly = 0;
}

// ---- Script ----------------------------------------------------------------------

struct Step {
  std::string action;
  toml::table args;
};

struct Driver {
  std::mutex mutex;
  std::vector<Step> steps;
  std::string script_path;
  std::string bot_name;
  int bot_count = 1;
  std::filesystem::path sync_dir;
  std::thread thread;
  std::atomic<bool> stop{false};
  bool started = false;
};

Driver& D() {
  static Driver d;
  return d;
}

int64_t WallMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// Sleeps in small slices so Shutdown() is never held up. False when stopping.
bool SleepMs(int64_t ms) {
  const auto until = Clock::now() + std::chrono::milliseconds(std::max<int64_t>(ms, 0));
  while (!D().stop.load()) {
    const auto now = Clock::now();
    if (now >= until) return true;
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - now);
    std::this_thread::sleep_for(std::min(left, std::chrono::milliseconds(5)));
  }
  return false;
}

// The same in game time, for steps with game = true. Outside a stage game time stands still, so it gives up after
// ten times as long.
bool SleepGameMs(int64_t ms) {
  const double until = harmony::balance_probe::TestGameTime() + static_cast<double>(ms) / 1000.0 - 0.004;
  const auto limit = Clock::now() + std::chrono::milliseconds(ms * 10 + 500);
  while (harmony::balance_probe::TestGameTime() < until && Clock::now() < limit) {
    if (!SleepMs(2)) return false;
  }
  return !D().stop.load();
}

template <typename T>
T Arg(const toml::table& t, const char* key, T fallback) {
  if (auto v = t[key].value<T>()) return *v;
  return fallback;
}

double ArgNum(const toml::table& t, const char* key, double fallback) {
  if (auto v = t[key].value<double>()) return *v;
  if (auto v = t[key].value<int64_t>()) return static_cast<double>(*v);
  return fallback;
}

size_t ReachablePeers() {
  size_t n = 0;
  for (const auto& p : harmony::netplay::online::Peers()) {
    if (p.reachable) ++n;
  }
  return n;
}

// Named game states for wait_for / press_until. `n` is the argument of "peers" / "chapter".
std::optional<bool> StateReached(const std::string& state, int64_t n) {
  namespace sf = harmony::stage_flow;
  if (state == "main_menu") return sf::IsOnMainMenu();
  if (state == "lobby") return sf::IsInLobby();
  if (state == "host_lobby") return sf::LobbyKind() == 1;
  if (state == "guest_lobby") return sf::LobbyKind() == 2;
  if (state == "solo_prep") return sf::LobbyKind() == 3;
  if (state == "prestige_message") return harmony::prestige::FriendMessage().age >= 0.0;
  if (state == "prestige_row") return harmony::prestige_rows::HandOnRow();
  if (state == "database_row") return harmony::database_row::HandOnRow();
  if (state == "menu_row") return harmony::menu_modes::TestRow() == n;
  if (state == "in_stage") return sf::IsInStage();
  if (state == "sell_menu") return harmony::extras::TestSellMenuOpen();
  if (state == "results") return sf::IsOnResultsScreen();
  if (state == "hurt") {  // the player has lost HP in this stage
    for (const auto& row : harmony::run_stats::PartySnapshot()) {
      if (row.local) return row.damage_taken > 0u;
    }
    return false;
  }
  if (state == "book") return harmony::book_loadouts::BookOpen();
  if (state == "mod_page") return harmony::menu_pages::IsOpen();
  if (state == "online") return harmony::netplay::online::Connected();
  if (state == "hosting") return harmony::netplay::sessions::IsHosting();
  if (state == "peers") return ReachablePeers() >= static_cast<size_t>(std::max<int64_t>(n, 1));
  if (state == "chapter") return sf::IsInStage() && sf::CurrentStageChapter() == n;
  if (state == "player") return harmony::extras::TestLocalPlayerPos(nullptr, nullptr);
  return std::nullopt;
}

std::string DescribeState() {
  namespace sf = harmony::stage_flow;
  float x = 0.0f, y = 0.0f;
  const bool have_pos = harmony::extras::TestLocalPlayerPos(&x, &y);
  return fmt::format(
      "main_menu={} lobby_kind={} in_stage={} stage_state={} chapter={} hard={} results={} "
      "online={} hosting={} peers={}{}",
      sf::IsOnMainMenu(), sf::LobbyKind(), sf::IsInStage(), sf::CurrentStageState(),
      sf::CurrentStageChapter(), sf::CurrentStageIsHard(), sf::IsOnResultsScreen(),
      harmony::netplay::online::Connected(), harmony::netplay::sessions::IsHosting(),
      ReachablePeers(), have_pos ? fmt::format(" pos=({:.0f},{:.0f})", x, y) : std::string());
}

// Barrier: every bot writes <sync_dir>/<name>.<bot>, then waits for `count` such files.
bool Barrier(const std::string& name, int count, int64_t timeout_ms) {
  auto& d = D();
  if (d.sync_dir.empty()) {
    TEST_LOG("sync '{}': no HRMOD_TEST_SYNC_DIR, continuing alone", name);
    return true;
  }
  std::error_code ec;
  std::filesystem::create_directories(d.sync_dir, ec);
  {
    std::ofstream(d.sync_dir / (name + "." + d.bot_name)) << WallMs() << "\n";
  }
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
  const std::string prefix = name + ".";
  while (!d.stop.load()) {
    int have = 0;
    for (const auto& entry : std::filesystem::directory_iterator(d.sync_dir, ec)) {
      const std::string fn = entry.path().filename().string();
      if (fn.rfind(prefix, 0) == 0) ++have;
    }
    if (have >= count) return true;
    if (Clock::now() >= deadline) {
      TEST_LOG("sync '{}': only {}/{} bots arrived", name, have, count);
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return false;
}

size_t g_skip_steps = 0;  // script thread: leave out this many steps after the one that set it

// Runs one step. False = the script failed (stop here).
bool RunStep(size_t index, const Step& step) {
  const auto& a = step.args;
  const std::string& act = step.action;
  auto& d = D();

  if (act == "log") {
    TEST_LOG("{}", Arg<std::string>(a, "text", ""));
    return true;
  }
  if (act == "state") {
    TEST_LOG("state: {}", DescribeState());
    return true;
  }
  if (act == "mark") {
    TEST_LOG("mark {} t={}", Arg<std::string>(a, "name", ""), WallMs());
    return true;
  }
  if (act == "ui_pad_storm") {
    TEST_LOG("{}", harmony::ui_pad::TestStorm(static_cast<uint32_t>(ArgNum(a, "ms", 30000))));
    return true;
  }
  if (act == "wait") {
    const int64_t ms = static_cast<int64_t>(ArgNum(a, "ms", 0));
    return Arg<bool>(a, "game", false) ? SleepGameMs(ms) : SleepMs(ms);
  }
  if (act == "press" || act == "hold" || act == "release" || act == "press_until") {
    const std::string spec = Arg<std::string>(a, "button", "");
    uint16_t bits = 0;
    bool lt = false, rt = false;
    if (!ParseButtons(spec, &bits, &lt, &rt)) {
      TEST_LOG("FAIL step {}: unknown button '{}'", index + 1, spec);
      return false;
    }
    if (act == "hold" || act == "release") {
      SetPressed(bits, lt, rt, act == "hold");
      TEST_LOG("{} {} t={}", act, spec, WallMs());
      return true;
    }
    const int64_t ms = static_cast<int64_t>(ArgNum(a, "ms", 100));
    const int64_t gap = static_cast<int64_t>(ArgNum(a, "gap_ms", 150));
    if (act == "press") {
      const bool game = Arg<bool>(a, "game", false);
      const int count = std::max(1, static_cast<int>(ArgNum(a, "count", 1)));
      for (int i = 0; i < count; ++i) {
        TEST_LOG("press {} t={}", spec, WallMs());
        SetPressed(bits, lt, rt, true);
        if (!(game ? SleepGameMs(ms) : SleepMs(ms))) return false;
        SetPressed(bits, lt, rt, false);
        if (!(game ? SleepGameMs(gap) : SleepMs(gap))) return false;
      }
      return true;
    }
    // press_until: press every `every_ms` until `state` is reached.
    const std::string state = Arg<std::string>(a, "state", "");
    const int64_t n = static_cast<int64_t>(ArgNum(a, "n", 0));
    const int64_t every = static_cast<int64_t>(ArgNum(a, "every_ms", 800));
    const int64_t timeout = static_cast<int64_t>(ArgNum(a, "timeout_ms", 60000));
    if (!StateReached(state, n)) {
      TEST_LOG("FAIL step {}: unknown state '{}'", index + 1, state);
      return false;
    }
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout);
    int presses = 0;
    while (!*StateReached(state, n)) {
      if (Clock::now() >= deadline) {
        TEST_LOG("FAIL step {}: press_until {} {}: not reached after {} presses ({})", index + 1,
                 spec, state, presses, DescribeState());
        return false;
      }
      SetPressed(bits, lt, rt, true);
      if (!SleepMs(ms)) return false;
      SetPressed(bits, lt, rt, false);
      ++presses;
      const auto next = Clock::now() + std::chrono::milliseconds(std::max<int64_t>(every - ms, 0));
      while (Clock::now() < next && !*StateReached(state, n)) {
        if (!SleepMs(20)) return false;
      }
    }
    TEST_LOG("reached {} after {} press(es) of {}", state, presses, spec);
    return true;
  }
  if (act == "stick") {
    double x = std::clamp(ArgNum(a, "x", 0.0), -1.0, 1.0);
    const double y = std::clamp(ArgNum(a, "y", 0.0), -1.0, 1.0);
    if (Arg<bool>(a, "toward", false)) x *= g_enemy_side;  // 1 = to the enemy of the last warp_enemy, whichever side the room had space on
    g_lx = static_cast<int32_t>(std::lround(x * 32767.0));
    g_ly = static_cast<int32_t>(std::lround(y * 32767.0));
    const int64_t ms = static_cast<int64_t>(ArgNum(a, "ms", 0));
    TEST_LOG("stick ({:.2f}, {:.2f}) for {} ms", x, y, ms);
    if (ms > 0) {
      if (!SleepMs(ms)) return false;
      g_lx = 0;
      g_ly = 0;
    }
    return true;
  }
  if (act == "release_all") {
    ReleaseAll();
    return true;
  }
  if (act == "wait_for") {
    const std::string state = Arg<std::string>(a, "state", "");
    const int64_t n = static_cast<int64_t>(ArgNum(a, "n", 0));
    const int64_t timeout = static_cast<int64_t>(ArgNum(a, "timeout_ms", 60000));
    const bool required = Arg<bool>(a, "required", true);
    const bool negate = Arg<bool>(a, "not", false);  // wait until the state is false
    const std::string what = (negate ? "not " : "") + state;
    if (!StateReached(state, n)) {
      TEST_LOG("FAIL step {}: unknown state '{}'", index + 1, state);
      return false;
    }
    const auto start = Clock::now();
    const auto deadline = start + std::chrono::milliseconds(timeout);
    while (*StateReached(state, n) == negate) {
      if (Clock::now() >= deadline) {
        if (!required) {
          TEST_LOG("wait_for {} timed out (optional): {}", what, DescribeState());
          return true;
        }
        TEST_LOG("FAIL step {}: wait_for {} timed out after {} ms: {}", index + 1, what, timeout,
                 DescribeState());
        return false;
      }
      if (!SleepMs(20)) return false;
    }
    TEST_LOG("reached {} after {} ms", what,
             std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
    return true;
  }
  if (act == "sync") {
    const std::string name = Arg<std::string>(a, "name", "sync");
    const int count = static_cast<int>(ArgNum(a, "bots", d.bot_count));
    const int64_t timeout = static_cast<int64_t>(ArgNum(a, "timeout_ms", 120000));
    if (!Barrier(name, count, timeout)) {
      TEST_LOG("FAIL step {}: sync '{}' timed out", index + 1, name);
      return false;
    }
    TEST_LOG("sync {} passed t={}", name, WallMs());
    return true;
  }
  if (act == "warp_boss_chest") {
    // Waits for the boss chest to settle (it drops to the floor after it appears, state >= 5),
    // warps to its live position + (dx, dy), then checks the player got there.
    const int64_t timeout = static_cast<int64_t>(ArgNum(a, "timeout_ms", 20000));
    const int min_state = static_cast<int>(ArgNum(a, "state", 5));
    const float dx = static_cast<float>(ArgNum(a, "dx", 0.0));
    const float dy = static_cast<float>(ArgNum(a, "dy", -24.0));
    int cx = 0, cy = 0, st = -1;
    const int64_t until = WallMs() + timeout;
    while (!(harmony::mod_tiers::TestBossChest(&cx, &cy, &st) && st >= min_state)) {
      if (WallMs() > until || !SleepMs(100)) {
        TEST_LOG("FAIL step {}: boss chest never reached state {} (state {})", index + 1, min_state, st);
        return false;
      }
    }
    SleepMs(500);
    harmony::mod_tiers::TestBossChest(&cx, &cy, &st);
    const float tx = static_cast<float>(cx) + dx, ty = static_cast<float>(cy) + dy;
    harmony::extras::TestRequestWarp(tx, ty, "boss chest");
    TEST_LOG("warp_boss_chest: chest at ({}, {}) state {}, warp to ({:.0f}, {:.0f}) t={}", cx, cy, st,
             tx, ty, WallMs());
    SleepMs(2000);
    float px = 0.0f, py = 0.0f;
    const bool have = harmony::extras::TestLocalPlayerPos(&px, &py);
    const float tol = static_cast<float>(ArgNum(a, "tolerance", 64.0));
    const bool ok = have && std::fabs(px - tx) <= tol && std::fabs(py - ty) <= tol;
    TEST_LOG("expect_pos ({:.0f}, {:.0f}) want ({:.0f}, {:.0f}) +-{:.0f}: {}", px, py, tx, ty, tol,
             ok ? "ok" : "FAIL");
    return true;
  }
  if (act == "open_boss_chest") {
    // Warps onto the settled boss chest and presses RT, again from a slightly different spot until
    // the stage reaches the results screen: one RT press at y-24 sometimes does nothing and a
    // teammate's warp can push the player off the chest (bot logs 2026-12-21).
    const int tries = std::max(1, static_cast<int>(ArgNum(a, "tries", 6)));
    const float dx = static_cast<float>(ArgNum(a, "dx", 0.0));
    static constexpr float kDy[3] = {-24.0f, 0.0f, -48.0f};
    static constexpr float kDx[3] = {0.0f, 16.0f, -16.0f};
    for (int i = 0; i < tries; ++i) {
      if (harmony::stage_flow::IsOnResultsScreen() || !harmony::stage_flow::IsInStage()) break;
      int cx = 0, cy = 0, st = -1;
      if (!harmony::mod_tiers::TestBossChest(&cx, &cy, &st) || st < 5) {
        if (!SleepMs(1000)) return false;
        continue;
      }
      const float tx = static_cast<float>(cx) + dx + kDx[i % 3], ty = static_cast<float>(cy) + kDy[i % 3];
      harmony::extras::TestRequestWarp(tx, ty, "boss chest");
      if (!SleepMs(1500)) return false;
      float px = 0.0f, py = 0.0f;
      harmony::extras::TestLocalPlayerPos(&px, &py);
      TEST_LOG("open_boss_chest try {}: chest ({}, {}) state {}, player ({:.0f}, {:.0f}), press RT t={}", i + 1, cx,
               cy, st, px, py, WallMs());
      SetPressed(0, false, true, true);
      if (!SleepMs(150)) return false;
      SetPressed(0, false, true, false);
      for (int k = 0; k < 40 && !harmony::stage_flow::IsOnResultsScreen(); ++k) {
        if (!SleepMs(100)) return false;
      }
    }
    TEST_LOG("open_boss_chest: results={}", harmony::stage_flow::IsOnResultsScreen());
    return true;
  }
  if (act == "warp") {
    const float x = static_cast<float>(ArgNum(a, "x", 0.0));
    const float y = static_cast<float>(ArgNum(a, "y", 0.0));
    const std::string label = Arg<std::string>(a, "label", "test spot");
    harmony::extras::TestRequestWarp(x, y, label);
    TEST_LOG("warp to {} ({:.0f}, {:.0f}) t={}", label, x, y, WallMs());
    return true;
  }
  if (act == "warp_boss") {
    const int ch = static_cast<int>(ArgNum(a, "chapter", harmony::stage_flow::CurrentStageChapter()));
    const bool outside = Arg<bool>(a, "outside_door", false);
    const float sink = static_cast<float>(ArgNum(a, "sink_px", 0.0));
    if (!harmony::extras::TestBossWarp(ch, outside, sink)) {
      TEST_LOG("FAIL step {}: warp_boss chapter {} is invalid", index + 1, ch);
      return false;
    }
    TEST_LOG("warp_boss chapter {} t={}", ch, WallMs());
    return true;
  }
  if (act == "boss_rush") {
    const int start_ch = static_cast<int>(ArgNum(a, "start", 1));
    const int end_ch = static_cast<int>(ArgNum(a, "end", start_ch));
    const int tier = static_cast<int>(ArgNum(a, "tier", 1));
    const bool endless = Arg<bool>(a, "endless", false);
    const int wave = static_cast<int>(ArgNum(a, "wave", 1));
    const bool launched = harmony::extras::TestStartBossRush(start_ch, end_ch, tier, endless, wave);
    TEST_LOG("boss_rush start={} end={} tier={} endless={} wave={} launched={} t={}", start_ch, end_ch, tier,
             endless, wave, launched, WallMs());
    return true;
  }
  if (act == "rush_stop") {
    // F6 "Stop" / "End Endless Run": an Endless run ends with its scoreboard.
    TEST_LOG("rush_stop: {} t={}", harmony::extras::TestStopBossRush(), WallMs());
    return true;
  }
  if (act == "rush_state") {
    TEST_LOG("rush_state {}: {}", Arg<std::string>(a, "label", ""), harmony::extras::TestDescribeRush());
    return true;
  }
  if (act == "launch") {
    // Host / solo from the lobby or chapter select: stage_flow picks the chapter, readies the
    // guests and starts it (the same path Boss Rush uses).
    const int ch = static_cast<int>(ArgNum(a, "chapter", 1));
    const bool hard = Arg<bool>(a, "hard", false);
    const bool ok = harmony::stage_flow::RequestAdvanceToChapter(ch, hard);
    TEST_LOG("launch chapter {} hard={} accepted={} t={}", ch, hard, ok, WallMs());
    if (!ok && Arg<bool>(a, "required", true)) {
      TEST_LOG("FAIL step {}: launch refused ({})", index + 1, DescribeState());
      return false;
    }
    return true;
  }
  if (act == "sell_extras") {
    // Same path as the old F6 > Builds > Sell Extras "Yes, sell"; seed=true first gives 9 of a few
    // sellable and protected items. Waits for the game thread to finish the sale.
    const int keep = static_cast<int>(ArgNum(a, "keep", 2));
    const bool seed = Arg<bool>(a, "seed", true);
    const int64_t gold = static_cast<int64_t>(ArgNum(a, "gold", -1));
    const uint32_t seq = harmony::extras::TestSellExtras(keep, seed, gold);
    const int64_t timeout = static_cast<int64_t>(ArgNum(a, "timeout_ms", 10000));
    const auto t0 = Clock::now();
    while (harmony::extras::TestSellDoneSeq() == seq) {
      if (Clock::now() - t0 > std::chrono::milliseconds(timeout)) {
        TEST_LOG("FAIL step {}: sell_extras did not finish ({})", index + 1, DescribeState());
        return false;
      }
      if (!SleepMs(50)) return false;
    }
    TEST_LOG("sell_extras keep={} seed={} done t={}", keep, seed, WallMs());
    return true;
  }
  if (act == "give") {
    // Global item ids (weapon 51 + id, armour 551 + id); added on the next preparations screen.
    const auto gid = static_cast<uint32_t>(ArgNum(a, "gid", 0));
    const auto last = static_cast<uint32_t>(ArgNum(a, "last", gid));
    if (gid) harmony::extras::TestGiveItems(gid, last, static_cast<int>(ArgNum(a, "count", 1)));
    return true;
  }
  if (act == "expect_pos") {
    float x = 0.0f, y = 0.0f;
    if (!harmony::extras::TestLocalPlayerPos(&x, &y)) {
      TEST_LOG("FAIL step {}: expect_pos: no player position ({})", index + 1, DescribeState());
      return false;
    }
    const double tx = ArgNum(a, "x", x), ty = ArgNum(a, "y", y);
    const double tol = ArgNum(a, "tolerance", 96.0);
    const bool ok = std::fabs(x - tx) <= tol && std::fabs(y - ty) <= tol;
    TEST_LOG("expect_pos ({:.0f}, {:.0f}) want ({:.0f}, {:.0f}) +-{:.0f}: {}", x, y, tx, ty, tol,
             ok ? "ok" : "FAIL");
    return ok || !Arg<bool>(a, "required", true);
  }
  if (act == "tier") {
    const int tier = std::clamp(static_cast<int>(ArgNum(a, "tier", 0)), 0, 2);
    harmony::mod_tiers::SetSelectedTier(static_cast<harmony::mod_tiers::HardTier>(tier));
    TEST_LOG("tier {} t={}", tier, WallMs());
    return true;
  }
  if (act == "scan") {
    harmony::world::DebugScanNear(static_cast<float>(ArgNum(a, "x", 0.0)),
                                  static_cast<float>(ArgNum(a, "y", 0.0)),
                                  static_cast<float>(ArgNum(a, "r", 24.0)));
    TEST_LOG("scan armed");
    return SleepMs(200);
  }
  if (act == "sorin_crush") {
    // The screen shatter without a partner. look: 0 full, 1 light, 2 off.
    harmony::sorin_crush::SetScreenEffect(static_cast<int>(ArgNum(a, "look", 0.0)));
    harmony::sorin_crush::TestShow();
    if (!SleepMs(2350)) return false;
    TEST_LOG("sorin_crush during: {}", harmony::sorin_crush::DescribeForTest());
    if (!SleepMs(1800)) return false;
    TEST_LOG("sorin_crush after: {}", harmony::sorin_crush::DescribeForTest());
    return true;
  }
  if (act == "enemy_hold") {
    // on: waits (up to 6 s) until the tracked enemy stands still, then slows every enemy of this
    // bot to 2% so it stays there. off: normal speed again.
    if (!Arg<bool>(a, "on", true)) {
      harmony::world::TestEnemyHold(1.0f);
      return true;
    }
    const int64_t start = WallMs();
    int64_t since = start;
    float lx = 0, ly = 0;
    const bool now = Arg<bool>(a, "now", false);  // walkers never stand still
    while (!now && WallMs() - start < 6000 && WallMs() - since < 400) {
      float x = 0, y = 0;
      if (harmony::world::DebugTrackedEnemyPos(&x, &y) && (std::fabs(x - lx) > 1.0f || std::fabs(y - ly) > 1.0f)) {
        lx = x, ly = y, since = WallMs();
      }
      if (!SleepMs(50)) return false;
    }
    harmony::world::TestEnemyHold(0.02f);
    TEST_LOG("enemy_hold at ({:.0f}, {:.0f}) after {} ms", lx, ly, WallMs() - start);
    return true;
  }
  if (act == "wait_pose") {
    // Until the tracked enemy has at least `min` body boxes for a few looks in a row. The Ch1 boss has 7, but only 1 or 2
    // with open space under them while he turns around (1.4 s, also when he is held: enemy_hold stops his place, not
    // his animation). Goes on after the timeout.
    const int want = static_cast<int>(ArgNum(a, "min", 5));
    const int64_t start = WallMs(), timeout = static_cast<int64_t>(ArgNum(a, "timeout_ms", 8000));
    int n = -1, first = -1;
    for (int good = 0; good < 3 && WallMs() - start < timeout;) {
      float x = 0, y = 0;
      if (harmony::world::DebugTrackedEnemyPos(&x, &y)) n = harmony::balance_probe::TestBodyBoxes(x, y);
      if (first < 0) first = n;
      good = n >= want ? good + 1 : 0;
      if (!SleepMs(30)) return false;
    }
    harmony::balance_probe::TestBodyBoxesOff();
    TEST_LOG("wait_pose {} -> {} boxes after {} ms{}", first, n, WallMs() - start, n >= want ? "" : " (timed out)");
    return true;
  }
  if (act == "outfit") {
    // This bot's own copy of the save: the outfit colour (0..7) a character is played in.
    harmony::extras::TestOutfit(static_cast<int>(ArgNum(a, "char", 1.0)), static_cast<int>(ArgNum(a, "slot", 0.0)));
    return true;
  }
  if (act == "roster") {
    harmony::extras::TestRoster(static_cast<int>(ArgNum(a, "select", 0.0)));
    return SleepMs(500);
  }
  if (act == "palette_scan") {
    harmony::extras::TestPaletteScan(static_cast<int>(ArgNum(a, "char", 1.0)));
    return true;
  }
  if (act == "enemy_clock") {
    // op = "start" arms it, "stop" logs the dt ratios per enemy codename and for everything else.
    const std::string op = Arg<std::string>(a, "op", "start");
    if (op == "stop") {
      TEST_LOG("enemy_clock {}: {}", Arg<std::string>(a, "label", ""), harmony::world::EnemyClockStop());
    } else {
      harmony::world::EnemyClockStart();
      TEST_LOG("enemy_clock armed {} t={}", Arg<std::string>(a, "label", ""), WallMs());
    }
    return true;
  }
  if (act == "fps") {
    // Frame rate limit, as F6 > Settings > Graphics sets it (applies at once): rate = 30/60/90/120/144/..., 0 = unlocked.
    const int rate = static_cast<int>(ArgNum(a, "rate", 60));
    rex::cvar::SetFlagByName("vsync", rate > 0 ? "true" : "false");
    if (rate > 0) rex::cvar::SetFlagByName("vsync_rate", std::to_string(rate));
    TEST_LOG("fps limit {}", rate > 0 ? std::to_string(rate) : std::string("unlocked"));
    return SleepMs(static_cast<int64_t>(ArgNum(a, "settle_ms", 1500)));
  }
  if (act == "fps_probe") {
    // op = start: compares every object before and after its update for `seconds` (fps_probe.h), name = the
    // enemy codename that gets enemy_bytes; waits until it ends unless wait = false. op = stop ends it early.
    const std::string label = Arg<std::string>(a, "label", "probe");
    if (Arg<std::string>(a, "op", "start") == "stop") {
      TEST_LOG("fps_probe stop: {}", harmony::fps_probe::Stop());
      return true;
    }
    const double seconds = ArgNum(a, "seconds", 8.0);
    harmony::fps_probe::Options opt;
    opt.name = Arg<std::string>(a, "name", "");
    opt.bytes = static_cast<uint32_t>(ArgNum(a, "bytes", opt.bytes));
    opt.enemy_bytes = static_cast<uint32_t>(ArgNum(a, "enemy_bytes", opt.enemy_bytes));
    opt.fields = Arg<bool>(a, "fields", true);
    opt.motion = Arg<bool>(a, "motion", false);
    opt.hurt_ms = static_cast<uint32_t>(ArgNum(a, "hurt_ms", 0));
    for (auto [key, out] : {std::pair{"watch", &opt.watch}, std::pair{"watch_shot", &opt.watch_shot}}) {
      std::stringstream list(Arg<std::string>(a, key, ""));
      for (std::string off; std::getline(list, off, ',');) out->push_back(static_cast<uint32_t>(std::stoul(off, nullptr, 0)));
    }
    harmony::fps_probe::Start(label, seconds, opt);
    if (!Arg<bool>(a, "wait", true)) return true;
    const int64_t start = WallMs();
    while (harmony::fps_probe::Running() && WallMs() - start < static_cast<int64_t>(seconds * 1000.0) + 5000) {
      if (!SleepMs(100)) return false;
    }
    if (harmony::fps_probe::Running()) TEST_LOG("fps_probe stop: {}", harmony::fps_probe::Stop());  // the loop never ran
    return true;
  }
  if (act == "dump_enemies") {
    harmony::world::DebugDumpEnemies(Arg<std::string>(a, "name", ""),
                                      static_cast<uint32_t>(ArgNum(a, "len", 0x800)),
                                      Arg<bool>(a, "follow", false));
    TEST_LOG("dump_enemies armed {} t={}", Arg<std::string>(a, "label", ""), WallMs());
    return SleepMs(300);
  }
  if (act == "rafe") {
    // Rafe's cards: card = 0..6 with copies = N (not saved); logs what happened since the last call.
    if (a.contains("card")) harmony::rafe_cards::TestSetCopies(static_cast<int>(ArgNum(a, "card", -1)), static_cast<int>(ArgNum(a, "copies", 1)));
    TEST_LOG("rafe cards {}: {}", Arg<std::string>(a, "label", ""), harmony::rafe_cards::DescribeForTest());
    return true;
  }
  if (act == "sorin") {
    // Sorin's moves: act_as = true gives them to the local character, focus = N sets the meter;
    // logs what happened since the last call.
    if (a.contains("act_as")) harmony::sorin_moves::TestActAs(Arg<bool>(a, "act_as", false));
    if (a.contains("boxes")) harmony::sorin_moves::TestShowBoxes(Arg<bool>(a, "boxes", false));
    if (a.contains("look")) harmony::sorin_moves::TestSetLook(static_cast<int>(ArgNum(a, "look", -1)));
    if (a.contains("focus")) harmony::sorin_moves::TestSetFocus(static_cast<int>(ArgNum(a, "focus", 0)));
    if (a.contains("bright")) harmony::sorin_moves::TestSetBright(static_cast<int>(ArgNum(a, "bright", 0)));
    if (a.contains("counter_window")) harmony::sorin_moves::TestCounterWindow(static_cast<float>(ArgNum(a, "counter_window", 0)));
    if (a.contains("freeze")) harmony::sorin_moves::TestFreeze(static_cast<float>(ArgNum(a, "freeze", 0)));
    if (a.contains("charge")) {  // wait until the held quickdraw reaches N seconds of game time
      const float want = static_cast<float>(ArgNum(a, "charge", 0.5));
      for (int i = 0; i < 1000 && harmony::sorin_moves::TestCharge() < want; ++i) {
        if (!SleepMs(5)) return false;
      }
      TEST_LOG("sorin charge {:.2f} of {:.2f}", harmony::sorin_moves::TestCharge(), want);
      return true;
    }
    TEST_LOG("sorin {}: {}", Arg<std::string>(a, "label", ""), harmony::sorin_moves::DescribeForTest());
    return true;
  }
  if (act == "wear") {
    // Shows a player (slot 0 = host) in another outfit on this PC, to look at all of them; -1 = back.
    const int slot = static_cast<int>(ArgNum(a, "slot", 1)), outfit = static_cast<int>(ArgNum(a, "outfit", -1));
    harmony::party_scale::TestWear(REX_KERNEL_MEMORY()->virtual_membase(), slot, outfit);
    TEST_LOG("wear slot {} outfit {}", slot, outfit);
    return true;
  }
  if (act == "aura") {
    // Card aura as if every card were owned: id = 1..33 puts it on (0 = none), colour = "RRGGBB", rainbow,
    // show_team = this bot sees the others'. Then logs what was drawn in the last picture.
    if (a.contains("id")) {
      const std::string colour = Arg<std::string>(a, "colour", "");
      const int id = static_cast<int>(ArgNum(a, "id", 1));
      harmony::card_aura::TestSet(id, id != 0, Arg<bool>(a, "show_team", true),
                                  colour.empty() ? 0u : static_cast<uint32_t>(std::strtoul(colour.c_str(), nullptr, 16)),
                                  Arg<bool>(a, "rainbow", false));
      if (!SleepMs(300)) return false;
    }
    TEST_LOG("aura {}: {}", Arg<std::string>(a, "label", ""), harmony::card_aura::DescribeForTest());
    return true;
  }
  if (act == "player_card") {
    // The player card as if it were unlocked: id = 1..30 puts it on (0 = the plain one, -1 = the saved choice). Then logs what lies over the lobby.
    if (a.contains("id")) {
      harmony::player_cards::TestSet(static_cast<int>(ArgNum(a, "id", 0)));
      if (!SleepMs(1000)) return false;
    }
    TEST_LOG("player_card {}: {}", Arg<std::string>(a, "label", ""), harmony::player_cards::DescribeForTest());
    return true;
  }
  if (act == "countdown") {
    TEST_LOG("countdown {}: {}", Arg<std::string>(a, "label", ""), harmony::lobby_countdown::DescribeForTest());
    return true;
  }
  if (act == "prestige") {
    // level + seals = this bot's from now on; a = true holds A down on the page, false lets go; page (0 seals, 1 confirm, 2 Death, 3 the new level)
    // + at (seconds) shows that picture; look opens the page as F6 does; forget_warp = as if the bot had walked to the boss. Then logs where things are.
    if (a.contains("level")) harmony::prestige::TestSet(static_cast<int>(ArgNum(a, "level", 0)), static_cast<uint32_t>(ArgNum(a, "seals", 0)));
    if (Arg<bool>(a, "forget_warp", false)) harmony::prestige::TestForgetWarp();
    if (a.contains("a")) harmony::prestige_page::TestHoldA(Arg<bool>(a, "a", false));
    if (Arg<bool>(a, "look", false)) harmony::prestige_page::OpenToLook();
    if (a.contains("page")) harmony::prestige_page::TestJump(static_cast<int>(ArgNum(a, "page", 0)), ArgNum(a, "at", 0));
    if (!SleepMs(150)) return false;
    TEST_LOG("prestige {}: {} page {}", Arg<std::string>(a, "label", ""), harmony::prestige::TestDescribe(), harmony::prestige_page::TestDescribe());
    return true;
  }
  if (act == "voice") {
    // choice = -1 the game's language, 0 English, 1 Japanese: as F6 > HUD does it.
    harmony::voice_language::SetChoice(static_cast<harmony::voice_language::Voice>(ArgNum(a, "choice", -1)));
    TEST_LOG("voice choice {}", static_cast<int>(harmony::voice_language::Choice()));
    return true;
  }
  if (act == "achievements") {
    // unlock = the key of one to hand out (its pop-up shows), popup = the sample pop-up. Logs what this bot has.
    if (const std::string key = Arg<std::string>(a, "unlock", ""); !key.empty()) harmony::achievements::TestUnlock(key);
    if (Arg<bool>(a, "popup", false)) harmony::achievements::ShowTestPopup();
    TEST_LOG("achievements {}: {}", Arg<std::string>(a, "label", ""), harmony::achievements::TestDescribe());
    return true;
  }
  if (act == "stale_spawn") {
    // Every co-op spawn from now on finds the packet of our own dying player (plant) or whatever is there; fixed = false: without the fix.
    const bool plant = Arg<bool>(a, "plant", false);
    const bool fixed = Arg<bool>(a, "fixed", true);
    harmony::clean_spawn::TestPlant(plant, fixed);
    TEST_LOG("stale_spawn plant {} fixed {}", plant, fixed);
    return true;
  }
  if (act == "crit_luck") {
    // Critical hits as if the player had n LCK (-1 = their own).
    const int n = static_cast<int>(ArgNum(a, "n", -1));
    harmony::crits::TestSetLuck(n);
    TEST_LOG("crit_luck {}", n);
    return true;
  }
  if (act == "blue_cards") {
    // Blue card rewards as if n of them were owned (-1 = the real number); show = the message for that step.
    const int n = static_cast<int>(ArgNum(a, "n", -1));
    harmony::card_rewards::TestSetBlue(n);
    if (Arg<bool>(a, "show", false)) harmony::card_rewards::TestShow(n);
    TEST_LOG("blue_cards {}", n);
    return SleepMs(300);
  }
  if (act == "menu_page") {
    // The mod's pages over the main menu: tab = 0 Auras, 1 Color Palettes, 2 Player Cards; close = true; database = the page of the book to open. The bot's pad doesn't reach them.
    if (a.contains("tab")) harmony::menu_pages::TestTab(static_cast<int>(ArgNum(a, "tab", 0)));
    if (Arg<bool>(a, "close", false)) harmony::menu_pages::Close();
    if (a.contains("database")) harmony::database::TestOpen(Arg<std::string>(a, "database", ""));
    if (!SleepMs(500)) return false;
    TEST_LOG("menu_page {}: {}", Arg<std::string>(a, "label", ""), harmony::menu_pages::IsOpen() ? "open" : "closed");
    return true;
  }
  if (act == "curses") {
    // set = the curses of the coming stage (bits of curses_core.h), refused in a stage. Then logs what counts now.
    const std::string label = Arg<std::string>(a, "label", "");
    if (a.contains("set")) {
      const bool ok = harmony::mod_tiers::SetCurses(static_cast<uint8_t>(ArgNum(a, "set", 0)));
      TEST_LOG("curses set {}: {}", label, ok ? "ok" : "refused");
    }
    TEST_LOG("curses {}: {}", label, harmony::curses::DescribeForTest(REX_KERNEL_MEMORY()->virtual_membase()));
    return true;
  }
  if (act == "daily") {
    // chapter [skip] = it is the next day with that chapter from now on; locked = as if this PC didn't have today's chapter.
    if (a.contains("chapter")) {
      const int day = harmony::daily::TestDay(static_cast<int>(ArgNum(a, "chapter", 1)), static_cast<int>(ArgNum(a, "skip", 0)));
      TEST_LOG("daily: day {} chapter {} curses {}", day, harmony::daily::Of(day).chapter, harmony::daily::Of(day).curses);
    }
    if (a.contains("locked")) harmony::daily::TestLock(Arg<bool>(a, "locked", false));
    return true;
  }
  if (act == "practice") {
    TEST_LOG("practice {}: active={} {}", Arg<std::string>(a, "label", ""), harmony::practice::Active(), harmony::practice::TestDescribe());
    return true;
  }
  if (act == "save_data") {  // mark = remember the game's save data as it is now; else what is different since then
    TEST_LOG("save_data {}: {}", Arg<std::string>(a, "label", ""),
             harmony::practice::TestSave(REX_KERNEL_MEMORY()->virtual_membase(), Arg<bool>(a, "mark", false)));
    return true;
  }
  if (act == "eat") {
    // gid = global item id of a consumable; its effect is applied and HP before and after are logged.
    harmony::extras::TestEat(static_cast<uint32_t>(ArgNum(a, "gid", 2322)));
    return SleepMs(1500);
  }
  if (act == "rival") {
    // op: arm (char, 0 = the usual rules, -1 = the usual one but after `wait`; wait: seconds; before the stage loads) |
    // without (cast: bits of characters this game is to count as not having) | warp (dx: stand beside it, looking at it) | hp (to) | state |
    // wait_here (timeout_ms) | skip (steps: when none is there)
    const std::string op = Arg<std::string>(a, "op", "state"), label = Arg<std::string>(a, "label", "");
    if (op == "arm") {
      harmony::rival::TestArm(static_cast<int>(ArgNum(a, "char", 2)), static_cast<float>(ArgNum(a, "wait", 5.0)));
    } else if (op == "without") {
      harmony::rival::TestWithout(static_cast<uint16_t>(ArgNum(a, "cast", 0)));
    } else if (op == "skip") {
      const bool skip = !harmony::rival::TestHere();
      if (skip) g_skip_steps = static_cast<size_t>(ArgNum(a, "steps", 0));
      TEST_LOG("rival skip {}: {}", label, skip);
      return true;
    } else if (op == "wait_here") {
      for (int left = static_cast<int>(ArgNum(a, "timeout_ms", 30000)); left > 0 && !harmony::rival::TestHere(); left -= 200) {
        if (!SleepMs(200)) return false;
      }
    } else if (op == "hp") {
      harmony::rival::TestSetHp(static_cast<float>(ArgNum(a, "to", 1)));
    } else if (op == "warp") {
      float x = 0.0f, y = 0.0f;
      if (harmony::rival::TestPos(&x, &y)) {
        harmony::extras::TestRequestWarp(x + static_cast<float>(ArgNum(a, "dx", -30.0)), y, "rival");
        if (!SleepMs(300)) return false;
        g_lx = ArgNum(a, "dx", -30.0) < 0.0 ? 32767 : -32767;  // turn to it
        if (!SleepMs(80)) return false;
        g_lx = 0;
      }
    }
    TEST_LOG("rival {} {}: {}", op, label, harmony::rival::TestDescribe());
    return SleepMs(150);
  }
  if (act == "party_scale") {
    TEST_LOG("party_scale {}: {}", Arg<std::string>(a, "label", ""), harmony::party_scale::DescribeForTest());
    return true;
  }
  if (act == "boss_bar") {
    TEST_LOG("boss_bar {}: {}", Arg<std::string>(a, "label", ""), harmony::boss_hud::DescribeForTest());
    return true;
  }
  if (act == "ping") {
    // Same path as the G key / L3 + R3: ping the local player's position to the party.
    const bool sent = harmony::map_ping::SendPing();
    TEST_LOG("ping sent={}", sent ? 1 : 0);
    return SleepMs(200);
  }
  if (act == "teammates") {
    // Teammate locator arrows: who this bot hears from, where, and whether an arrow shows.
    TEST_LOG("teammates {}: {}", Arg<std::string>(a, "label", ""),
             harmony::teammates::DescribeForTest());
    return true;
  }
  if (act == "jukebox") {
    // Jukebox / mini player: op (see jukebox.h) and then the one-line state.
    const std::string op = Arg<std::string>(a, "op", "");
    if (!op.empty()) {
      TEST_LOG("jukebox op {} {}: {}", op, ArgNum(a, "arg", 0),
               harmony::jukebox::TestCommand(op, static_cast<float>(ArgNum(a, "arg", 0))));
    }
    TEST_LOG("jukebox {}: {}", Arg<std::string>(a, "label", ""), harmony::jukebox::DescribeForTest());
    return true;
  }
  if (act == "wish") {
    // Wishlist: tick an item like the Wish box in F6 > Collection > Loot does (saves mod_extras.toml).
    const int type = static_cast<int>(ArgNum(a, "type", 0));
    const int id = static_cast<int>(ArgNum(a, "id", 0));
    const bool on = Arg<bool>(a, "on", true);
    const size_t n = harmony::extras::SetWished(type, id, on);
    TEST_LOG("wish {}:{} on={} list={}", type, id, on, n);
    return true;
  }
  if (act == "pings") {
    TEST_LOG("pings {}: {}", Arg<std::string>(a, "label", ""), harmony::map_ping::DescribeForTest());
    return true;
  }
  if (act == "pity_set") {
    // Pity protection: this character's dry streak (cap - 1 forces the next eligible roll).
    harmony::pity::TestSetDryStreak(static_cast<int>(ArgNum(a, "dry", 0)));
    TEST_LOG("pity_set dry={} cap={}", harmony::pity::CurrentDryStreak(), harmony::pity::CurrentCap());
    return true;
  }
  if (act == "meter") {
    TEST_LOG("meter {}: {}", Arg<std::string>(a, "label", ""), harmony::damage_meter::DescribeForTest());
    return true;
  }
  if (act == "boss_hp_set") {
    // Cheat for tests: the bar's boss (current form) drops to `hp` (default 1) on its next update.
    // frac=F: F x the form's max HP instead (a cheat that skips an HP lock, like Gergoth's at 50%,
    // can leave the boss untouchable for minutes after its floor-break fall).
    const double frac = ArgNum(a, "frac", -1.0);
    if (frac >= 0.0) {
      harmony::boss_hud::TestSetBossHpFrac(static_cast<float>(frac));
      TEST_LOG("boss_hp_set frac {}", frac);
    } else {
      harmony::boss_hud::TestSetBossHp(static_cast<float>(ArgNum(a, "hp", 1.0)));
      TEST_LOG("boss_hp_set {}", ArgNum(a, "hp", 1.0));
    }
    return SleepMs(200);
  }
  if (act == "fight_boss") {
    // Warps next to the bar's boss (or the track_enemy target) from alternating sides and attacks
    // until the boss HP bar's boss has taken damage, so boss intros (Dracula talking, Legion's
    // shell) are fought through. Never fails the script: the result is logged.
    const int64_t timeout = static_cast<int64_t>(ArgNum(a, "timeout_ms", 60000));
    const int64_t start = WallMs();
    int side = 0;
    int tries = 0;
    uint16_t x_bit = 0;
    bool no_lt = false, no_rt = false;
    ParseButtons("X", &x_bit, &no_lt, &no_rt);
    // until = "hurt" (default) or "next_form" (keep fighting until a multi-form boss changes form).
    // until="form" with form=N: keep fighting until the bar's boss is form N (0-based) or later.
    // until="dead": until the boss's last form is at 0 HP.
    // until="below" with frac=F: until the bar's boss is at F x its max HP or less (past an HP lock).
    const std::string until = Arg<std::string>(a, "until", "hurt");
    const float below = static_cast<float>(ArgNum(a, "frac", 0.5));
    // until="landed" with min_y=Y: until the bar's boss is at y >= Y (Gergoth down on the bottom floor
    // after his floor-break fall; he can't be killed before that).
    const float min_y = static_cast<float>(ArgNum(a, "min_y", 1700.0));
    const bool next_form = until == "next_form" || until == "form";
    const int want_form = until == "form" ? static_cast<int>(ArgNum(a, "form", 1)) : 1;
    auto done = [&] {
      if (until == "dead") return harmony::boss_hud::TestBossDown();
      if (until == "below") return harmony::boss_hud::TestBossHpFrac() <= below;
      if (until == "landed") {
        float bx = 0.0f, by = 0.0f;
        return harmony::boss_hud::TestBossPos(&bx, &by) && by >= min_y;
      }
      return next_form ? harmony::boss_hud::TestBossForm() >= want_form : harmony::boss_hud::TestBossHurt();
    };
    // A boss that takes no damage for a while (Gergoth from his 50% HP lock until his floor-break
    // fall is over: up to a few minutes) isn't chased with a warp every 1.6 s: the bot waits 1.5 s
    // between tries until the bar's HP moves again.
    float last_frac = harmony::boss_hud::TestBossHpFrac();
    int still_tries = 0;
    bool idle_logged = false;
    while (!done() && WallMs() - start < timeout) {
      const float frac_now = harmony::boss_hud::TestBossHpFrac();
      if (frac_now != last_frac) {
        last_frac = frac_now;
        still_tries = 0;
        if (idle_logged) TEST_LOG("fight_boss: boss HP moving again after {} ms", WallMs() - start);
        idle_logged = false;
      } else if (++still_tries > 4) {
        if (!idle_logged) TEST_LOG("fight_boss: boss HP not moving, slowing down after {} ms", WallMs() - start);
        idle_logged = true;
        if (!SleepMs(1500)) return false;
        if (done()) break;
      }
      float x = 0.0f, y = 0.0f;
      // The bar's boss (follows multi-form bosses), else the track_enemy target.
      if (harmony::boss_hud::TestBossPos(&x, &y) || harmony::world::DebugTrackedEnemyPos(&x, &y)) {
        const float dx = side ? 40.0f : -40.0f;
        // Land above the boss's reference point and drop: a warp that ends inside the floor or a
        // wall gets pushed sideways by the game until the player is clear, away from the boss.
        // No single height works everywhere (Ch1 has a ledge above Gergoth, Ch8 lands below
        // Legion), so every 2 tries without damage the landing height cycles: above, level, below.
        static constexpr float kHeights[3] = {-48.0f, 0.0f, 40.0f};
        const float dy = kHeights[(tries / 2) % 3];
        harmony::extras::TestRequestWarp(x + dx, y + dy, "enemy");
      }
      if (!SleepMs(150)) return false;
      g_lx = side ? -32767 : 32767;
      if (!SleepMs(80)) return false;
      g_lx = 0;
      for (int k = 0; k < 5; ++k) {
        SetPressed(x_bit, false, false, true);
        if (!SleepMs(80)) return false;
        SetPressed(x_bit, false, false, false);
        if (!SleepMs(200)) return false;
      }
      side ^= 1;
      ++tries;
    }
    TEST_LOG("fight_boss {} {} after {} ms", until, done() ? "reached" : "NOT reached",
             WallMs() - start);
    return true;
  }
  if (act == "probe") {
    // Balance harness: op = "start" (label) records every attack the local player makes, "stop" logs them.
    if (Arg<std::string>(a, "op", "start") == "stop") {
      harmony::balance_probe::Stop();
    } else {
      harmony::balance_probe::Start(Arg<std::string>(a, "label", "probe"), Arg<bool>(a, "peers", false));
    }
    return true;
  }
  if (act == "set_char") {
    const int c = static_cast<int>(ArgNum(a, "char", 0));
    const bool ok = harmony::balance_probe::TestSetChar(c);
    TEST_LOG("set_char {} ok={}", c, ok);
    return ok;
  }
  if (act == "set_equip") {
    const int c = static_cast<int>(ArgNum(a, "char", 0)), slot = static_cast<int>(ArgNum(a, "slot", 0));
    const uint32_t gid = static_cast<uint32_t>(ArgNum(a, "gid", 0));
    const bool ok = harmony::balance_probe::TestSetEquip(c, slot, gid);
    TEST_LOG("set_equip char {} slot {} gid {} ok={}", c, slot, gid, ok);
    return ok;
  }
  if (act == "equip_now") {
    const int slot = static_cast<int>(ArgNum(a, "slot", 0));
    const bool ok = harmony::balance_probe::TestEquipNow(slot, static_cast<uint32_t>(ArgNum(a, "gid", 0)));
    return SleepMs(static_cast<int>(ArgNum(a, "ms", 700))) && ok;
  }
  if (act == "open_book") {
    harmony::balance_probe::TestOpenBook();
    return true;
  }
  if (act == "pick_loadout") {
    // The open list at a grimoire: the row n (from 0), as if A was pressed on it. The bot's pad doesn't reach the mod's pages.
    harmony::book_loadouts::TestPick(static_cast<int>(ArgNum(a, "n", 0)));
    return true;
  }
  if (act == "gear_now") {
    harmony::balance_probe::TestGearNow(Arg<std::string>(a, "label", ""));
    return SleepMs(500);
  }
  if (act == "mana_full") {
    harmony::mod_tiers::SetInfiniteMana(true);  // this bot's own settings, for a moment
    const bool ok = SleepGameMs(200);
    harmony::mod_tiers::SetInfiniteMana(false);
    return ok;
  }
  if (act == "abort") {  // what the SDK does on a fatal error such as a lost graphics device: checks logs/crash_*.txt
    TEST_LOG("abort");
    std::abort();
  }
  if (act == "god") {
    harmony::mod_tiers::TestGodMode(Arg<bool>(a, "on", true));
    TEST_LOG("god {}", Arg<bool>(a, "on", true));
    return true;
  }
  if (act == "status") {
    harmony::extras::TestSetStatus(static_cast<int>(ArgNum(a, "id", 0)), static_cast<float>(ArgNum(a, "secs", 3)));
    return true;
  }
  if (act == "dummy") {
    harmony::boss_hud::TestDummy(Arg<bool>(a, "on", true));
    return true;
  }
  if (act == "arena") {
    TEST_LOG("arena {}", Arg<std::string>(a, "label", "off"));
    harmony::balance_probe::TestArena(Arg<bool>(a, "on", true));
    return true;
  }
  if (act == "gear_stats") {
    return harmony::balance_probe::TestGearStats(static_cast<int>(ArgNum(a, "char", 0)), static_cast<int>(ArgNum(a, "slot", 0)),
                                                 static_cast<uint32_t>(ArgNum(a, "gid", 0)), Arg<bool>(a, "shown", false));
  }
  if (act == "clear_chapter") {
    const int ch = static_cast<int>(ArgNum(a, "chapter", 6));
    const bool ok = harmony::balance_probe::TestClearChapter(ch, Arg<bool>(a, "hard", false));
    TEST_LOG("clear_chapter {} ok={}", ch, ok);
    return ok;
  }
  if (act == "skill_level") {
    const uint32_t c = static_cast<uint32_t>(ArgNum(a, "char", 0)), cat = static_cast<uint32_t>(ArgNum(a, "category", 5));
    const uint32_t id = static_cast<uint32_t>(ArgNum(a, "id", 0)), less = static_cast<uint32_t>(ArgNum(a, "less", 0));
    const int level = static_cast<int>(ArgNum(a, "level", 9));
    const bool ok = harmony::skill_levels::TestSetLevel(c, cat, id, level, less);
    TEST_LOG("skill_level char {} category {} id {} level {} less {} ok={}", c, cat, id, level, less, ok);
    return ok;
  }
  if (act == "chest_gives") {
    const auto gid = static_cast<uint32_t>(ArgNum(a, "gid", 0));
    harmony::mod_tiers::TestChestGives(gid);
    TEST_LOG("chest_gives gid {}", gid);
    return true;
  }
  if (act == "owned") {
    const auto gid = static_cast<uint32_t>(ArgNum(a, "gid", 0));
    TEST_LOG("owned gid {}: {}", gid, harmony::extras::TestOwnedCount(gid));
    return true;
  }
  if (act == "equipped") {
    const int c = static_cast<int>(ArgNum(a, "char", 1)), slot = static_cast<int>(ArgNum(a, "slot", 0));
    TEST_LOG("equipped char {} slot {}: {}", c, slot, harmony::balance_probe::TestEquipped(c, slot));
    return true;
  }
  if (act == "unlock_levels") {
    const int tier = static_cast<int>(ArgNum(a, "tier", -1));
    harmony::skill_levels::TestUnlock(tier);
    TEST_LOG("unlock_levels {}", tier);
    return true;
  }
  if (act == "set_mastery") {
    const int c = static_cast<int>(ArgNum(a, "char", 0)), level = static_cast<int>(ArgNum(a, "level", 1));
    const uint32_t cat = static_cast<uint32_t>(ArgNum(a, "category", 5)), first = static_cast<uint32_t>(ArgNum(a, "first", 0));
    const uint32_t count = static_cast<uint32_t>(ArgNum(a, "count", 1));
    bool ok = true;
    for (uint32_t i = 0; i < count; ++i) ok = harmony::balance_probe::TestSetMastery(c, cat, first + i, level) && ok;
    TEST_LOG("set_mastery char {} category {} subs {}..{} level {} ok={}", c, cat, first, first + count - 1, level, ok);
    return ok;
  }
  if (act == "records") {
    const int chapter = static_cast<int>(ArgNum(a, "chapter", 1));
    if (a.contains("hard_score")) {
      harmony::tier_records::TestSetHard(chapter, static_cast<int32_t>(ArgNum(a, "hard_score", -1)),
                                         static_cast<int32_t>(ArgNum(a, "hard_time", 600000)));
    }
    TEST_LOG("records {}: {}", Arg<std::string>(a, "label", ""), harmony::tier_records::TestDescribe(chapter));
    return true;
  }
  if (act == "set_gold") {
    const uint32_t gold = static_cast<uint32_t>(ArgNum(a, "gold", 0));
    const bool ok = harmony::balance_probe::TestSetGold(gold);
    TEST_LOG("set_gold {} ok={}", gold, ok);
    return ok;
  }
  if (act == "track_enemy") {
    // hp: every enemy of that name is kept at this HP while it is tracked
    harmony::world::DebugTrackedEnemyHp(static_cast<float>(ArgNum(a, "hp", 0.0)));
    harmony::world::DebugTrackEnemy(Arg<std::string>(a, "name", ""));
    TEST_LOG("track_enemy {}", Arg<std::string>(a, "name", ""));
    return true;
  }
  if (act == "warp_enemy") {
    // Warps next to the tracked enemy's live position (track_enemy first). min_x = the room's left
    // wall: with less room than dx there, he goes to the enemy's other side. face = turn to it.
    float x = 0.0f, y = 0.0f;
    for (int i = 0; i < 40 && !harmony::world::DebugTrackedEnemyPos(&x, &y); ++i) {
      if (!SleepMs(50)) return false;
    }
    if (!harmony::world::DebugTrackedEnemyPos(&x, &y)) {
      TEST_LOG("warp_enemy: tracked enemy not seen");
      return true;
    }
    float tx = x + static_cast<float>(ArgNum(a, "dx", -40.0));
    if (tx < static_cast<float>(ArgNum(a, "min_x", -1e9))) tx = 2.0f * x - tx;
    g_enemy_left = tx > x;
    const float ty = y + static_cast<float>(ArgNum(a, "dy", 0.0));
    harmony::extras::TestRequestWarp(tx, ty, "enemy");
    TEST_LOG("warp_enemy enemy at ({:.0f}, {:.0f}) -> ({:.0f}, {:.0f})", x, y, tx, ty);
    g_enemy_side = tx < x ? 1 : -1;
    if (Arg<bool>(a, "face", false)) {
      if (!SleepMs(500)) return false;
      g_lx = tx < x ? 32767 : -32767;
      if (!SleepMs(180)) return false;  // seen even at 10 fps
      g_lx = 0;
    }
    return SleepMs(150);
  }
  if (act == "probe") {
    // Dumps the gimmick at (x, y): words +220..+340 of the object.
    const float x = static_cast<float>(ArgNum(a, "x", 0.0)), y = static_cast<float>(ArgNum(a, "y", 0.0));
    uint32_t obj = 0;
    for (int i = 0; i < 20 && !obj; ++i) {
      obj = harmony::world::FindObject(static_cast<uint32_t>(ArgNum(a, "vt", 0.0)),
                                       static_cast<uint32_t>(ArgNum(a, "off", 232.0)), x, y);
      if (!obj && !SleepMs(50)) return false;
    }
    std::string words;
    if (auto* mem = REX_KERNEL_MEMORY(); mem && obj) {
      for (uint32_t off = 200; off <= 420; off += 4) {
        const auto* p = mem->TranslateVirtual<const uint8_t*>(obj + off);
        words += fmt::format(" +{}={:#x}", off, p ? rex::memory::load_and_swap<uint32_t>(p) : 0u);
      }
    }
    TEST_LOG("probe ({:.0f}, {:.0f}) obj={:#x}{}", x, y, obj, words);
    return true;
  }
  if (act == "kill_boss") {
    harmony::mod_tiers::TestForceBossDown();
    TEST_LOG("kill_boss t={}", WallMs());
    return true;
  }
  if (act == "hp") {
    const float delta = static_cast<float>(ArgNum(a, "delta", -9999.0));
    // until="dead": repeat until run_stats counts a new death (Skeleton). A hit while the player
    // still has i-frames from the last one is ignored by the game: a guest's -9999 right after a
    // Gergoth hit left HP at 256/319 and the death was never counted (bot logs 2026-12-21).
    if (Arg<std::string>(a, "until", "") == "dead") {
      auto local_deaths = [] {
        for (const auto& p : harmony::run_stats::PartySnapshot()) {
          if (p.local) return p.deaths;
        }
        return 0;
      };
      const int before = local_deaths();
      const int tries = std::max(1, static_cast<int>(ArgNum(a, "tries", 10)));
      for (int i = 1; i <= tries; ++i) {
        harmony::extras::TestAdjustHp(delta);
        TEST_LOG("hp delta {:.0f} try {} t={}", delta, i, WallMs());
        if (!SleepMs(1500)) return false;
        if (local_deaths() > before) {
          TEST_LOG("hp: dead after {} tries (deaths {} -> {})", i, before, local_deaths());
          return true;
        }
      }
      TEST_LOG("hp: still alive after {} tries (deaths {})", tries, local_deaths());
      return true;
    }
    harmony::extras::TestAdjustHp(delta);
    TEST_LOG("hp delta {:.0f} t={}", delta, WallMs());
    return true;
  }
  if (act == "return_lobby") {
    const bool ok = harmony::stage_flow::RequestReturnToLobby();
    TEST_LOG("return_lobby accepted={} t={}", ok, WallMs());
    return true;
  }
  if (act == "restart_stage") {
    const bool ok = harmony::stage_flow::RequestMidStageRestart();
    TEST_LOG("restart_stage accepted={} t={}", ok, WallMs());
    return true;
  }
  if (act == "follow") {
    // Interactive mode: runs steps appended to a text file, one inline-table body per line
    // (e.g. `do = "press", button = "Down"`), until a line reads `end`. A failing step is
    // logged and skipped, so a wrong guess never ends the session.
    const std::string path = Arg<std::string>(a, "path", "");
    TEST_LOG("follow: reading steps from {}", path);
    size_t done = 0;
    while (!d.stop.load()) {
      std::vector<std::string> lines;
      {
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) {
          if (!line.empty() && line.back() == '\r') line.pop_back();
          lines.push_back(line);
        }
      }
      for (; done < lines.size() && !d.stop.load(); ++done) {
        const std::string& line = lines[done];
        if (line.empty() || line[0] == '#') continue;
        if (line == "end") {
          TEST_LOG("follow: end");
          return true;
        }
        try {
          auto doc = toml::parse("s = { " + line + " }");
          auto* tbl = doc["s"].as_table();
          if (!tbl) continue;
          Step s;
          s.action = (*tbl)["do"].value_or(std::string());
          s.args = *tbl;
          TEST_LOG("follow: {}", line);
          if (!RunStep(index, s)) TEST_LOG("follow: step failed: {}", line);
        } catch (const toml::parse_error& err) {
          TEST_LOG("follow: bad line '{}': {}", line, std::string(err.description()));
        }
      }
      if (!SleepMs(200)) return false;
    }
    return false;
  }
  TEST_LOG("FAIL step {}: unknown action '{}'", index + 1, act);
  return false;
}

void RunScript() {
  auto& d = D();
  TEST_LOG("bot '{}' running {} ({} steps, {} bot(s) in barriers)", d.bot_name, d.script_path,
           d.steps.size(), d.bot_count);
  bool ok = true;
  size_t i = 0;
  for (; i < d.steps.size() && !d.stop.load(); ++i) {
    const auto& step = d.steps[i];
    if (!RunStep(i, step)) {
      ok = false;
      break;
    }
    i += std::exchange(g_skip_steps, 0);
  }
  ReleaseAll();
  if (d.stop.load() && ok && i < d.steps.size()) {
    TEST_LOG("stopped at step {} (shutdown)", i + 1);
    return;
  }
  TEST_LOG("DONE {} ({} of {} steps) {}", ok ? "ok" : "failed", ok ? i : i + 1, d.steps.size(),
           DescribeState());
}

}  // namespace

bool Active() {
  static const bool active = !Env("HRMOD_TEST_SCRIPT").empty();
  return active;
}

bool ForceRelay() {
  static const bool on = Active() && Env("HRMOD_TEST_FORCE_RELAY") == "1";
  return on;
}

bool DropSkipAcks() {
  static const bool on = Active() && Env("HRMOD_TEST_DROP_SKIP_ACKS") == "1";
  return on;
}

void Start() {
  if (!Active()) return;
  auto& d = D();
  std::lock_guard lock(d.mutex);
  if (d.started) return;
  d.started = true;
  d.script_path = Env("HRMOD_TEST_SCRIPT");
  d.bot_name = Env("HRMOD_TEST_BOT");
  if (d.bot_name.empty()) d.bot_name = "bot";
  d.bot_count = std::max(1, std::atoi(Env("HRMOD_TEST_BOTS").c_str()));
  const std::string sync = Env("HRMOD_TEST_SYNC_DIR");
  if (!sync.empty()) d.sync_dir = std::filesystem::path(sync);
  TEST_LOG("test driver active (HRMOD_TEST_SCRIPT={}); real controllers are ignored; "
           "network sockets bind to loopback only", d.script_path);
  try {
    auto tbl = toml::parse_file(d.script_path);
    if (auto* arr = tbl["step"].as_array()) {
      for (auto& node : *arr) {
        auto* t = node.as_table();
        if (!t) continue;
        Step s;
        s.action = (*t)["do"].value_or(std::string());
        s.args = *t;
        d.steps.push_back(std::move(s));
      }
    }
  } catch (const toml::parse_error& err) {
    TEST_LOG("FAIL script {} is invalid: {} (line {})", d.script_path,
             std::string(err.description()), err.source().begin.line);
    TEST_LOG("DONE failed (0 of 0 steps)");
    return;
  }
  d.thread = std::thread(RunScript);
}

void Shutdown() {
  auto& d = D();
  d.stop = true;
  if (d.thread.joinable()) d.thread.join();
}

}  // namespace harmony::testbot

// ---- Pad hooks --------------------------------------------------------------------
//
// sub_82765818(user_index, X_INPUT_STATE*) = XInputGetState -> XamInputGetState(user, 1, state).
// Its only caller (sub_8260FC50) skips the update when dwPacketNumber did not change, so the
// packet number moves on every poll. sub_82765810(user_index, flags, X_INPUT_CAPABILITIES*) =
// XInputGetCapabilities (pad device enumeration, sub_8260BD10).

extern "C" REX_FUNC(__imp__sub_82765818);
extern "C" REX_FUNC(__imp__sub_82765810);

namespace {
constexpr uint32_t kErrorSuccess = 0;
constexpr uint32_t kErrorDeviceNotConnected = 1167;
}  // namespace

REX_HOOK_RAW(sub_82765818) {
  if (!harmony::testbot::Active()) {
    const uint32_t state_ptr = ctx.r4.u32;
    __imp__sub_82765818(ctx, base);
    // A message box's answer stays out of the game (game_dialog_nav.h).
    if (ctx.r3.u32 == kErrorSuccess && state_ptr) {
      if (auto* mem = REX_KERNEL_MEMORY()) {
        harmony::FilterPadForGameDialog(mem->TranslateVirtual<uint8_t*>(state_ptr));
      }
    }
    return;
  }
  using namespace harmony::testbot;
  const uint32_t user = ctx.r3.u32;
  const uint32_t state_ptr = ctx.r4.u32;
  auto* mem = REX_KERNEL_MEMORY();
  if (user != 0 || !state_ptr || !mem) {
    ctx.r3.u64 = kErrorDeviceNotConnected;
    return;
  }
  auto* p = mem->TranslateVirtual<uint8_t*>(state_ptr);
  if (!p) {
    ctx.r3.u64 = kErrorDeviceNotConnected;
    return;
  }
  rex::memory::store_and_swap<uint32_t>(p + 0, g_packet.fetch_add(1));
  rex::memory::store_and_swap<uint16_t>(p + 4, static_cast<uint16_t>(g_buttons.load()));
  p[6] = static_cast<uint8_t>(g_lt.load());
  p[7] = static_cast<uint8_t>(g_rt.load());
  rex::memory::store_and_swap<int16_t>(p + 8, static_cast<int16_t>(g_lx.load()));
  rex::memory::store_and_swap<int16_t>(p + 10, static_cast<int16_t>(g_ly.load()));
  rex::memory::store_and_swap<int16_t>(p + 12, 0);
  rex::memory::store_and_swap<int16_t>(p + 14, 0);
  ctx.r3.u64 = kErrorSuccess;
}

REX_HOOK_RAW(sub_82765810) {
  if (!harmony::testbot::Active()) {
    __imp__sub_82765810(ctx, base);
    return;
  }
  const uint32_t user = ctx.r3.u32;
  const uint32_t caps_ptr = ctx.r5.u32;
  auto* mem = REX_KERNEL_MEMORY();
  auto* p = (mem && caps_ptr) ? mem->TranslateVirtual<uint8_t*>(caps_ptr) : nullptr;
  if (user != 0 || !p) {
    ctx.r3.u64 = kErrorDeviceNotConnected;
    return;
  }
  // X_INPUT_CAPABILITIES: u8 type, u8 subtype, u16 flags, X_INPUT_GAMEPAD (12), vibration (4).
  std::memset(p, 0, 20);
  p[0] = 1;  // XINPUT_DEVTYPE_GAMEPAD
  p[1] = 1;  // XINPUT_DEVSUBTYPE_GAMEPAD
  rex::memory::store_and_swap<uint16_t>(p + 4, 0xF3FF);
  p[6] = 0xFF;
  p[7] = 0xFF;
  ctx.r3.u64 = kErrorSuccess;
}
