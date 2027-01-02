// harmonyrecomp - Stage Flow Control (Mid-Stage Restart, Return to Lobby, Post-Boss Quick Farm)

#include "stage_flow.h"
#include "prestige.h"
#include "prestige_rows.h"
#include "sorin_moves.h"
#include "sorin_skills.h"
#include "ui_layout.h"
#include "testbot.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

#include <imgui.h>
#include <toml++/toml.hpp>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/windowed_app_context.h>

#include "lobby_skip_core.h"
#include "lobby_countdown.h"
#include "menu_modes.h"
#include "menu_pages.h"
#include "menu_tiers.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "practice.h"
#include "rafe_menu.h"
#include "run_stats.h"
#include "safe_file.h"

extern "C" REX_FUNC(__imp__sub_82441970);  // StartOnlineSession(): host, session in its lobby state
extern "C" REX_FUNC(__imp__sub_82441FB0);  // SessionNotInPlay()
extern "C" REX_FUNC(__imp__sub_82402560);  // ClearMemberFlags(LN)
extern "C" REX_FUNC(__imp__sub_825926B0);  // ChapterNumToStageIdx(chapter_1_to_11) -> stage_idx

namespace harmony::stage_flow {
namespace detail {

using Clock = std::chrono::steady_clock;

// TU2 2.04 verified guest addresses & offsets:
//   - SaveManager singleton: 0x82933588 (returned by sub_82223348)
//       +4028 (u32 BE): stage_result (0 = clean abort, 1 = fail/timeout, 2 = boss clear)
//       +4035 (u8):     stage_idx (1..11)
//       +4036 (u8):     is_hard (0 = Normal, 1 = Hard)
//       +4038 (u8):     is_offline_solo (0 = Online Co-op, 1 = Offline Solo)
//       Survival is not in here (+4040 is only set in solo): menu_tiers::SpecialStage
//   - StageMgr singleton ptr: 0x8291D9C8 (0x82920000 - 9784)
//       +16 (u32 BE):   chapter (1..11)
//       +76 (s32 BE):   stage_end_reason (0 = running, 1 = boss cleared, <0 = fail/abort)
//   - InputMgr singleton ptr: 0x8291D964 (0x82920000 - 9884)
//       +0  (u32 BE):   edge-triggered button press bitmask
//       +(button_id + 22)*4 (u32 BE): button bitmask for button_id (13=A, 14=B, 15=X, 16=Y)
constexpr uint32_t kSaveManagerAddr = 0x82933588u;
constexpr uint32_t kSaveMgrResultOff = 4028u;
constexpr uint32_t kSaveMgrStageIdxOff = 4035u;
constexpr uint32_t kSaveMgrIsHardOff = 4036u;
constexpr uint32_t kSaveMgrIsSoloOff = 4038u;

constexpr uint32_t kStageMgrPtrAddr = 0x8291D9C8u;
constexpr uint32_t kInputMgrPtrAddr = 0x8291D964u;

constexpr uint32_t kBtnA = 13u;
constexpr uint32_t kBtnY = 16u;

// Dedicated virtual UDP port for Stage Flow coordination (separate from Jukebox 47660 / Lobby 47658).
constexpr uint16_t kStageFlowPort = 47661u;
constexpr uint32_t kPktMagic = 0x48525346u;  // 'HRSF'
constexpr uint8_t kPktVersion = 1u;

enum PktType : uint8_t {
  kPktReturnToLobby = 1,
  kPktMidStageRestart = 2,
  kPktQuickFarmReplay = 3,
  kPktCancel = 4,
  kPktGuestLobbyReadyAck = 5,
  // Guest -> host, only while a lobby skip is armed: this guest's Results has saved, the stage may start
  // (lobby_skip_core.h).
  kPktGuestResultsSaved = 6,
  kPktLobbyStart = 7,  // host -> guests: the lobby countdown is over
};

#pragma pack(push, 1)
struct StageFlowPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t stage_idx;
  uint8_t is_hard;
  uint32_t seq_id;
  uint32_t flags;  // bit 0: save_pickups_on_return, bit 1: Boss Rush (chapter/difficulty override),
                   // bit 2: skip the lobby (lobby_skip::kFlagSkipLobby)
  uint64_t session_id;
};
#pragma pack(pop)
static_assert(sizeof(StageFlowPacket) == 24, "StageFlowPacket wire layout mismatch");

enum class FlowMode : uint8_t {
  kIdle = 0,
  kReturnToLobby = 1,
  kMidStageRestart = 2,
  kQuickFarmReplay = 3,
  kLobbyCountdown = 4,  // from the lobby into its own chapter (lobby_countdown.h)
};

// Thread-local flag used strictly inside our hooked menu Update calls so sub_82445228(13)
// synthesizes a clean 1-frame A press without touching any other caller or thread.
thread_local bool g_fake_press_a = false;

struct ScopedFakePressA {
  explicit ScopedFakePressA(bool enable) : prev_(g_fake_press_a) {
    if (enable) g_fake_press_a = true;
  }
  ~ScopedFakePressA() { g_fake_press_a = prev_; }

 private:
  bool prev_;
};

// Screen liveness timeout: if a screen's Update hook hasn't ticked in 450 ms, it is no longer active.
constexpr double kScreenFreshSec = 0.45;
constexpr double kConfirmWindowSec = 3.5;

const char* ChapterShortName(int ch) {
  static constexpr const char* kNames[] = {
      "Unknown",
      "Ch. 1 - Despair in the Dark",
      "Ch. 2 - Lord of the Flies",
      "Ch. 3 - Menace",
      "Ch. 4 - Esquisse of Violence",
      "Ch. 5 - Lord of Shadow",
      "Ch. 6 - Here Begins My Dark Curse",
      "Ch. 7 - Beauty, Desire, Situation Dire",
      "Ch. 8 - The One Who Is Many",
      "Ch. 9 - Lord of the Flies II",
      "Ch. 10 - Origins",
      "Ch. 11 - The Legend of Fuma",
  };
  if (ch >= 1 && ch <= 11) return kNames[ch];
  return "Current Chapter";
}

std::string FormatChapterDifficulty(int ch, bool is_hard) {
  std::string out = (ch >= 1 && ch <= 11) ? ("Chapter " + std::to_string(ch)) : "Current Stage";
  if (is_hard) {
    out += " (";
    out += harmony::mod_tiers::TierTag(harmony::mod_tiers::EffectiveTier());
    out += ")";
  } else {
    out += " (Normal)";
  }
  return out;
}

bool IsValidGuestPtr(uint32_t addr) {
  return addr >= 0x40000000u && addr < 0xF0000000u;
}

uint32_t ReadGuestU32(const uint8_t* base, uint32_t addr) {
  return rex::memory::load_and_swap<uint32_t>(base + addr);
}

int32_t ReadGuestS32(const uint8_t* base, uint32_t addr) {
  return static_cast<int32_t>(rex::memory::load_and_swap<uint32_t>(base + addr));
}

uint8_t ReadGuestU8(const uint8_t* base, uint32_t addr) {
  return base[addr];
}

// A preparation screen is on its way out and the page manager (its pointer is at `pages`) loads a stage next.
bool LeavesForStage(const uint8_t* base, uint32_t leaving, uint32_t pages) {
  constexpr uint32_t kNextPage = 136u, kPageLoading = 34u;
  const uint32_t manager = ReadGuestU32(base, pages);
  return ReadGuestU8(base, leaving) != 0u && IsValidGuestPtr(manager) &&
         ReadGuestU32(base, manager + kNextPage) == kPageLoading;
}

void WriteGuestU32(uint8_t* base, uint32_t addr, uint32_t val) {
  rex::memory::store_and_swap<uint32_t>(base + addr, val);
}

void WriteGuestU8(uint8_t* base, uint32_t addr, uint8_t val) {
  base[addr] = val;
}

int ReadCurrentChapter(const uint8_t* base) {
  const uint32_t stage_mgr = ReadGuestU32(base, kStageMgrPtrAddr);
  if (IsValidGuestPtr(stage_mgr)) {
    const uint32_t ch = ReadGuestU32(base, stage_mgr + 16u);
    if (ch >= 1u && ch <= 11u) return static_cast<int>(ch);
  }
  const uint8_t save_ch = ReadGuestU8(base, kSaveManagerAddr + kSaveMgrStageIdxOff);
  if (save_ch >= 1u && save_ch <= 11u) return static_cast<int>(save_ch);
  const int active = harmony::mod_tiers::ActiveChapter();
  if (active >= 1 && active <= 11) return active;
  return 0;
}

struct State {
  std::mutex mutex;
  std::filesystem::path config_path;
  bool initialized = false;
  bool net_listening = false;

  // Persisted user preferences
  bool save_pickups_on_return = true;
  bool show_post_boss_prompt = true;
  bool allow_controller_y_quick_farm = true;

  // Live game-screen telemetry (updated from PPC hooks)
  Clock::time_point last_stage_tick{};
  int stage_state = 0;
  int stage_end_reason = 0;
  int stage_chapter = 0;
  bool stage_is_hard = false;
  bool stage_is_solo = true;
  bool stage_is_survival = false;
  bool was_in_stage_gameplay = false;
  bool last_end_by_mod = false;  // see LastStageEndedByMod()

  Clock::time_point last_results_tick{};
  Clock::time_point entered_results_at{};
  bool results_active_prev = false;
  uint32_t results_state = 0;
  uint32_t results_stage_result = 0;  // 0=abort, 1=fail, 2=boss clear
  bool results_dismissed = false;
  bool results_y_logged = false;

  Clock::time_point last_host_lobby_tick{};
  Clock::time_point entered_host_lobby_at{};
  bool host_lobby_active_prev = false;
  int host_lobby_frames = 0;
  bool host_lobby_ready_sent = false;
  bool host_lobby_launched = false;
  Clock::time_point last_host_launch_try{};

  Clock::time_point last_guest_lobby_tick{};
  Clock::time_point entered_guest_lobby_at{};
  bool guest_lobby_active_prev = false;
  int guest_lobby_frames = 0;
  uint32_t guest_auto_readied_seq = 0;
  Clock::time_point last_guest_ack_sent{};

  Clock::time_point last_solo_prep_tick{};
  Clock::time_point last_main_menu_tick{};  // Page 39 (read by the dev test driver only)
  Clock::time_point entered_solo_prep_at{};
  bool solo_prep_active_prev = false;
  int solo_prep_frames = 0;
  bool solo_prep_started = false;

  // Active transition state machine
  FlowMode mode = FlowMode::kIdle;
  bool is_remote_guest_cmd = false;
  uint32_t seq_id = 0;
  uint32_t last_recv_seq_id = 0;
  uint32_t last_recv_host_vip = 0;
  int target_chapter = 0;
  bool target_is_hard = false;
  bool override_chapter_in_lobby = false;  // v3 Boss Rush: rewrite chapter/diff in Lobby/Solo Prep
  // Guest side of a Boss Rush advance: the host's chapter/difficulty, kept until the stage starts
  // (ResetTransitionLocked runs before the stage files load, so it can't live in the fields above).
  int rush_guest_ch = 0;
  bool rush_guest_hard = false;
  Clock::time_point rush_guest_at{};
  // Guest auto-ready attempts for the current seq_id (rate-limited, capped).
  int guest_ready_tries = 0;
  Clock::time_point guest_ready_last_try{};
  // Host: how often the host's own Ready was re-pressed after flipping back off.
  int host_reready_count = 0;
  // Boss Rush / Endless lobby skip (lobby_skip_core.h). Host/solo: from the F6 setting at the advance; guest: from
  // the host's packet. The lobby pass above stays armed underneath it, so a skip that can't happen falls back to it.
  bool skip_lobby = false;
  bool skip_fallback_logged = false;
  Clock::time_point skip_waiting_since{};          // Results saved (state 7) and held for the skip
  bool skip_session_idle = false;                  // the last stage's session was seen ended while waiting
  std::unordered_set<uint32_t> saved_guest_vips;   // host: guests whose Results has saved
  Clock::time_point last_guest_saved_sent{};       // guest: rate limit of its "saved" ack
  bool pending_stage_abort = false;     // Waiting for sub_8247C050 to inject reason=0
  bool abort_fired = false;             // the mod injected that abort for the stage now ending
  bool auto_exit_results = false;       // Advance/skip Page 38 Results automatically
  bool save_before_lobby = true;        // True = native SaveTask; False = skip Results (only when stage_result==0)
  bool relaunch_after_lobby = false;    // Auto-ready & auto-launch once back in Lobby / Solo Prep
  bool passed_results_or_lobby = false; // True once transition has left CSceneGame into Results or Lobby
  Clock::time_point transition_started_at{};
  Clock::time_point last_host_bcast{};

  // Co-op Guest Ready barrier tracking on Host
  std::unordered_set<uint32_t> acked_guest_vips;
  bool all_guests_acked = false;
  Clock::time_point all_guests_acked_at{};

  // UI 2-click safety confirmation timers (UI thread)
  Clock::time_point confirm_restart_until{};
  Clock::time_point confirm_return_until{};
};

State& S() {
  static State s;
  return s;
}

bool IsFresh(Clock::time_point tp, Clock::time_point now) {
  if (tp == Clock::time_point{}) return false;
  return std::chrono::duration<double>(now - tp).count() < kScreenFreshSec;
}

void SavePrefsLocked(const State& s) {
  if (s.config_path.empty()) return;
  try {
    std::ostringstream out;
    out << "# HarmonyRecomp Expansion Mod - Stage Flow & Quick Farm preferences\n";
    out << "save_pickups_on_return = " << (s.save_pickups_on_return ? "true" : "false") << "\n";
    out << "show_post_boss_prompt = " << (s.show_post_boss_prompt ? "true" : "false") << "\n";
    out << "allow_controller_y_quick_farm = "
        << (s.allow_controller_y_quick_farm ? "true" : "false") << "\n";
    harmony::safe_file::Write(s.config_path, out.str());
  } catch (...) {
  }
}

void LoadPrefsLocked(State& s) {
  if (s.config_path.empty()) return;
  std::error_code ec;
  if (!std::filesystem::exists(s.config_path, ec)) return;
  try {
    auto tbl = toml::parse_file(s.config_path.string());
    if (auto v = tbl["save_pickups_on_return"].value<bool>()) s.save_pickups_on_return = *v;
    if (auto v = tbl["show_post_boss_prompt"].value<bool>()) s.show_post_boss_prompt = *v;
    if (auto v = tbl["allow_controller_y_quick_farm"].value<bool>()) {
      s.allow_controller_y_quick_farm = *v;
    }
  } catch (const toml::parse_error& err) {
    REXLOG_WARN("[stage_flow] Ignoring invalid {}: {}", s.config_path.filename().string(),
                err.description());
  }
}

void ResetTransitionLocked(State& s) {
  s.mode = FlowMode::kIdle;
  s.is_remote_guest_cmd = false;
  s.override_chapter_in_lobby = false;
  s.pending_stage_abort = false;
  s.auto_exit_results = false;
  s.save_before_lobby = true;
  s.relaunch_after_lobby = false;
  s.passed_results_or_lobby = false;
  s.host_lobby_ready_sent = false;
  s.host_lobby_launched = false;
  s.solo_prep_started = false;
  s.acked_guest_vips.clear();
  s.all_guests_acked = false;
  s.all_guests_acked_at = {};
  s.skip_lobby = false;
  s.skip_fallback_logged = false;
  s.skip_waiting_since = {};
  s.skip_session_idle = false;
  s.saved_guest_vips.clear();
}

// ---- Boss Rush / Endless lobby skip (lobby_skip_core.h, docs/research/lobby_skip.md) ----

// Which players have a start step. A role without one goes through the lobby pass (logged once per advance).
constexpr bool kStartStepBuilt[3] = {true /* solo */, true /* host */, true /* guest */};
constexpr bool BuiltFor(harmony::lobby_skip::Role role) { return kStartStepBuilt[static_cast<int>(role)]; }

const char* RoleName(harmony::lobby_skip::Role role) {
  using harmony::lobby_skip::Role;
  return role == Role::kSolo ? "solo" : role == Role::kHost ? "host" : "guest";
}

uint32_t LobbyNet(const uint8_t* base) { return ReadGuestU32(base, kSaveManagerAddr + 19228u); }

// The online session runs a stage (the game's session state 4..6: registering, starting, playing). Page 13 takes a
// guest to the loading page on exactly this.
bool SessionInPlay(PPCContext& ctx, uint8_t* base) {
  const PPCContext saved = ctx;
  __imp__sub_82441FB0(ctx, base);  // 1 = no session, or not in play
  const bool in_play = (ctx.r3.u32 & 0xFFu) == 0u;
  ctx = saved;
  return in_play;
}

// The chapter and difficulty the next stage loads, in every place the lobby keeps them. LN+200 / +208 are what the
// game builds its stage-start packet from.
bool WriteNextStage(PPCContext& ctx, uint8_t* base, int chapter, bool is_hard, bool online) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = static_cast<uint64_t>(chapter);
  __imp__sub_825926B0(ctx, base);
  const int32_t index = ctx.r3.s32;
  ctx = saved;
  const uint32_t lobby_net = LobbyNet(base);
  if (index < 0 || (online && !IsValidGuestPtr(lobby_net))) return false;
  WriteGuestU8(base, kSaveManagerAddr + kSaveMgrStageIdxOff, static_cast<uint8_t>(index));
  WriteGuestU8(base, kSaveManagerAddr + 18196u, static_cast<uint8_t>(chapter));
  WriteGuestU8(base, kSaveManagerAddr + kSaveMgrIsHardOff, is_hard ? 1u : 0u);
  if (online) {
    WriteGuestU32(base, lobby_net + 200u, static_cast<uint32_t>(index));
    WriteGuestU8(base, lobby_net + 208u, is_hard ? 1u : 0u);
    WriteGuestU8(base, lobby_net + 2353u, is_hard ? 2u : 1u);
    WriteGuestU8(base, lobby_net + 2356u, static_cast<uint8_t>(chapter));
  }
  return true;
}

// Host: the next stage's session start, by the game's own function (what page 12's Start calls first). The seed and the
// stage-start packet are not made here: the host's stage scene (sub_82479998, state 1) makes both by itself when it
// arrives without a seed (LN+235 = 0), and the guests' scenes wait there for the packet.
// True once the session is in play. False = not yet (still ending the last stage), try again.
bool StartSession(PPCContext& ctx, uint8_t* base) {
  if (SessionInPlay(ctx, base)) return true;
  const PPCContext saved = ctx;
  __imp__sub_82441970(ctx, base);  // does nothing unless the session is back in its lobby state
  ctx = saved;
  return SessionInPlay(ctx, base);
}

// A Results screen that has just asked for this role's preparation screen goes to the loading page (34) instead. This
// is all the preparation screens do on their way there: 40 only sets the page, 12 and 13 also clear a per-member flag.
void GoToLoadingPage(PPCContext& ctx, uint8_t* base, harmony::lobby_skip::Role role, uint32_t parent) {
  WriteGuestU32(base, parent + 136u, harmony::lobby_skip::kPageLoading);
  WriteGuestU32(base, parent + 140u, 0u);
  if (role == harmony::lobby_skip::Role::kSolo) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = LobbyNet(base);
  __imp__sub_82402560(ctx, base);
  ctx = saved;
}

// Host: guests of the hosted session that are past their Results. Peers of the room that aren't reachable don't count.
int GuestsPastResults() {
  if (!harmony::netplay::online::Connected()) return 0;
  const uint32_t self_vip = harmony::netplay::online::VirtualIp();
  const auto peers = harmony::netplay::online::Peers();
  std::lock_guard lock(S().mutex);
  int count = 0;
  for (const auto& p : peers) {
    if (p.vip != 0u && p.vip != self_vip && p.reachable && S().saved_guest_vips.count(p.vip) != 0u) ++count;
  }
  return count;
}

// Guest: "my Results has saved", for the host's lobby skip.
StageFlowPacket MakeGuestSavedPacketLocked(const State& s) {
  StageFlowPacket pkt{};
  pkt.magic = kPktMagic;
  pkt.version = kPktVersion;
  pkt.type = static_cast<uint8_t>(kPktGuestResultsSaved);
  pkt.seq_id = s.seq_id;
  pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
  return pkt;
}

// Broadcast a StageFlowPacket to all online room peers (must NOT hold S().mutex).
void BroadcastPacket(const StageFlowPacket& pkt) {
  if (!harmony::netplay::online::Connected()) return;
  const auto peers = harmony::netplay::online::Peers();
  const uint32_t self_vip = harmony::netplay::online::VirtualIp();
  for (const auto& peer : peers) {
    if (peer.vip == 0u || peer.vip == self_vip) continue;
    harmony::netplay::online::Send(peer.vip, kStageFlowPort, kStageFlowPort, &pkt, sizeof(pkt));
  }
}

void SendPacketTo(uint32_t dst_vip, const StageFlowPacket& pkt) {
  if (!harmony::netplay::online::Connected() || dst_vip == 0u) return;
  harmony::netplay::online::Send(dst_vip, kStageFlowPort, kStageFlowPort, &pkt, sizeof(pkt));
}

StageFlowPacket MakeHostPacketLocked(const State& s, PktType type) {
  StageFlowPacket pkt{};
  pkt.magic = kPktMagic;
  pkt.version = kPktVersion;
  pkt.type = static_cast<uint8_t>(type);
  pkt.stage_idx = static_cast<uint8_t>(std::clamp(s.target_chapter, 0, 255));
  pkt.is_hard = s.target_is_hard ? 1u : 0u;
  pkt.seq_id = s.seq_id;
  pkt.flags = (s.save_before_lobby ? 1u : 0u) | (s.override_chapter_in_lobby ? 2u : 0u) |
              (s.skip_lobby && s.override_chapter_in_lobby ? harmony::lobby_skip::kFlagSkipLobby : 0u);
  pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
  return pkt;
}

// ---- Floating Unintrusive HUD Dialog (Post-Boss Quick Farm & Active Transition Banner) ----

class StageFlowHudDialog;

std::mutex g_ui_mutex;
rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::WindowedAppContext* g_app_ctx = nullptr;
StageFlowHudDialog* g_hud_dialog = nullptr;  // UI thread only

struct HudSnapshot {
  bool show_results_card = false;
  bool show_transition_banner = false;
  bool is_host_or_solo = true;
  bool is_solo = true;
  bool allow_y_button = true;
  int chapter = 0;
  bool is_hard = false;
  FlowMode mode = FlowMode::kIdle;
  bool in_results = false;
  uint32_t results_state = 0;
  bool in_lobby = false;
  int acked_guests = 0;
  int expected_guests = 0;
  bool save_before_lobby = true;
};

HudSnapshot CaptureHudSnapshot() {
  HudSnapshot snap{};
  const auto now = Clock::now();
  std::lock_guard lock(S().mutex);
  const bool in_results = IsFresh(S().last_results_tick, now);
  const bool in_host_lobby = IsFresh(S().last_host_lobby_tick, now);
  const bool in_guest_lobby = IsFresh(S().last_guest_lobby_tick, now);
  const bool in_solo_prep = IsFresh(S().last_solo_prep_tick, now);

  snap.is_solo = S().stage_is_solo;
  snap.is_host_or_solo = S().stage_is_solo || harmony::netplay::sessions::IsHosting();
  snap.allow_y_button = S().allow_controller_y_quick_farm;
  snap.chapter = (S().target_chapter > 0 && S().mode != FlowMode::kIdle) ? S().target_chapter
                                                                         : S().stage_chapter;
  snap.is_hard = (S().mode != FlowMode::kIdle) ? S().target_is_hard : S().stage_is_hard;
  snap.mode = S().mode;
  snap.in_results = in_results;
  snap.results_state = S().results_state;
  snap.in_lobby = in_host_lobby || in_guest_lobby || in_solo_prep;
  snap.acked_guests = static_cast<int>(S().acked_guest_vips.size());
  snap.save_before_lobby = S().save_before_lobby;

  if (S().mode == FlowMode::kLobbyCountdown) {
    // its own banner
  } else if (S().mode != FlowMode::kIdle) {
    snap.show_transition_banner = true;
  } else if (in_results && S().results_state == 0u && S().results_stage_result == 2u &&
             !S().stage_is_survival && S().show_post_boss_prompt && !S().results_dismissed) {
    snap.show_results_card = true;
  }
  return snap;
}

class StageFlowHudDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit StageFlowHudDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

  // Never steal mouse, keyboard, or controller focus from the game!
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override {
    HudSnapshot snap = CaptureHudSnapshot();
    if (!snap.show_results_card && !snap.show_transition_banner) {
      Close();
      return;
    }

    if (snap.show_transition_banner && !snap.is_solo && snap.is_host_or_solo && snap.in_lobby) {
      const auto peers = harmony::netplay::online::Peers();
      const uint32_t self_vip = harmony::netplay::online::VirtualIp();
      int count = 0;
      for (const auto& p : peers) {
        if (p.vip != 0u && p.vip != self_vip && p.reachable) ++count;
      }
      const int hosted_members = harmony::netplay::sessions::HostedMemberCount();
      snap.expected_guests =
          (hosted_members > 0) ? std::min(count, std::max(0, hosted_members - 1)) : count;
    }

    // Anchored top-center: clear of FPS (top-left), Tier HUD (top-right),
    // Notices (bottom-center), Patch Notes (bottom-right), and Results table (center).
    ImGui::SetNextWindowBgAlpha(0.84f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);

    const ImVec4 border_col = snap.show_transition_banner
                                  ? ImVec4(0.40f, 0.85f, 1.00f, 0.90f)
                                  : ImVec4(0.95f, 0.80f, 0.34f, 0.92f);
    ImGui::PushStyleColor(ImGuiCol_Border, border_col);

    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;

    if (harmony::ui_layout::Begin("##harmony_stage_flow_hud",
                                  ImVec2(io.DisplaySize.x * 0.5f, 14.0f), ImVec2(0.5f, 0.0f), kFlags)) {
      const std::string ch_label = FormatChapterDifficulty(snap.chapter, snap.is_hard);

      if (snap.show_transition_banner) {
        const char* title = "Stage Transition";
        if (snap.mode == FlowMode::kQuickFarmReplay) {
          title = "Quick Farm Replay";
        } else if (snap.mode == FlowMode::kMidStageRestart) {
          title = "Restarting Stage";
        } else if (snap.mode == FlowMode::kReturnToLobby) {
          title = snap.is_solo ? "Returning to Chapter Select" : "Returning Party to Lobby";
        }

        ImGui::TextColored(ImVec4(0.45f, 0.92f, 1.0f, 1.0f), "%s: %s", title, ch_label.c_str());

        if (snap.in_results && (snap.results_state == 2u || snap.results_state == 3u)) {
          ImGui::TextColored(ImVec4(0.55f, 0.96f, 0.62f, 1.0f),
                             "Auto-saving loot, mastery & clear progress to disk...");
        } else if (snap.in_results && snap.save_before_lobby) {
          ImGui::TextColored(ImVec4(0.85f, 0.92f, 0.98f, 1.0f),
                             "Starting native Auto-Save before leaving Results...");
        } else if (snap.in_lobby && snap.mode != FlowMode::kReturnToLobby) {
          if (!snap.is_solo && snap.is_host_or_solo && snap.expected_guests > 0) {
            ImGui::TextColored(ImVec4(0.96f, 0.88f, 0.45f, 1.0f),
                               "In Lobby: Waiting for teammates (%d/%d ready)...",
                               std::min(snap.acked_guests, snap.expected_guests),
                               snap.expected_guests);
          } else {
            ImGui::TextColored(ImVec4(0.55f, 0.96f, 0.62f, 1.0f),
                               "In Lobby: Auto-launching %s...", ch_label.c_str());
          }
        } else {
          ImGui::TextDisabled("Syncing stage exit cleanly (room stays connected)...");
        }

        if (snap.is_host_or_solo) {
          ImGui::TextDisabled("Open F6 > Gameplay to cancel");
        }
      } else if (snap.show_results_card) {
        ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.38f, 1.0f),
                           "BOSS CLEARED - %s", ch_label.c_str());
        if (snap.is_host_or_solo) {
          if (snap.allow_y_button) {
            ImGui::TextColored(ImVec4(0.52f, 0.96f, 0.60f, 1.0f),
                               "Quick Farm Replay: Press [F5] or [Y]   |   Normal Lobby: Press [A]");
          } else {
            ImGui::TextColored(ImVec4(0.52f, 0.96f, 0.60f, 1.0f),
                               "Quick Farm Replay: Press [F5]   |   Normal Lobby: Press [A]");
          }
          ImGui::TextDisabled(
              "Auto-saves all boss chest loot, souls, gold & mastery before replaying  |  F6 > Gameplay");
        } else {
          ImGui::TextColored(ImVec4(0.68f, 0.92f, 1.0f, 1.0f),
                             "Waiting on Host (normal Lobby return or Quick Farm Replay)");
          ImGui::TextDisabled("Press [A] to auto-save now; if Host replays, you will auto-ready in Lobby.");
        }
      }
    }
    ImGui::End();

    ImGui::PopStyleColor(1);
    ImGui::PopStyleVar(3);
  }

  void OnClose() override {
    if (g_hud_dialog == this) {
      g_hud_dialog = nullptr;
    }
  }
};

void ShowHudOnUiThread() {
  rex::ui::ImGuiDrawer* drawer = nullptr;
  {
    std::lock_guard lock(g_ui_mutex);
    drawer = g_drawer;
  }
  if (!drawer || g_hud_dialog) return;
  g_hud_dialog = new StageFlowHudDialog(drawer);
}

void EnsureHudVisible() {
  rex::ui::WindowedAppContext* ctx = nullptr;
  {
    std::lock_guard lock(g_ui_mutex);
    if (!g_drawer || !g_app_ctx) return;
    ctx = g_app_ctx;
  }
  ctx->CallInUIThreadDeferred(&ShowHudOnUiThread);
}

// ---- Network Receive Handler (Online Virtual UDP Port 47661) --------------------

void OnNetPacket(uint32_t src_vip, uint16_t /*src_port*/, const uint8_t* data, size_t size) {
  if (!data || size < sizeof(StageFlowPacket)) return;
  StageFlowPacket pkt{};
  std::memcpy(&pkt, data, sizeof(pkt));
  if (pkt.magic != kPktMagic || pkt.version != kPktVersion) return;

  const uint64_t my_session = harmony::netplay::sessions::CurrentSessionId();
  if (my_session != 0u && pkt.session_id != 0u && pkt.session_id != my_session) {
    return;  // Ignore packets from a different XSession
  }

  const bool hosting = harmony::netplay::sessions::IsHosting();
  std::string toast;
  bool should_show_hud = false;

  {
    std::lock_guard lock(S().mutex);
    const auto now = Clock::now();

    if (pkt.type == kPktGuestLobbyReadyAck) {
      if (!hosting) return;
      if (S().mode == FlowMode::kIdle || !S().relaunch_after_lobby) return;
      if (pkt.seq_id != S().seq_id) return;
      S().acked_guest_vips.insert(src_vip);
      if (S().skip_lobby) S().saved_guest_vips.insert(src_vip);  // a guest in its lobby is past its Results
      return;
    }
    if (pkt.type == kPktGuestResultsSaved) {
      if (!hosting || S().mode == FlowMode::kIdle || !S().skip_lobby || pkt.seq_id != S().seq_id) return;
      if (harmony::testbot::DropSkipAcks()) return;
      if (S().saved_guest_vips.insert(src_vip).second) {
        REXLOG_INFO("[stage_flow] lobby skip: a guest's Results has saved ({} so far)", S().saved_guest_vips.size());
      }
      return;
    }

    // Host commands are only acted upon by Guests. Without a session of our own this is another
    // room's host: a search connects to every public room.
    if (hosting || my_session == 0u) return;

    if (pkt.type == kPktCancel) {
      if (S().mode != FlowMode::kIdle &&
          (pkt.seq_id == S().last_recv_seq_id || pkt.seq_id > S().last_recv_seq_id)) {
        S().last_recv_seq_id = pkt.seq_id;
        ResetTransitionLocked(S());
        toast = "Host cancelled automatic stage replay.";
      }
    } else if (pkt.type == kPktReturnToLobby || pkt.type == kPktMidStageRestart ||
               pkt.type == kPktQuickFarmReplay || pkt.type == kPktLobbyStart) {
      // Deduplicate re-broadcasts for the exact same (host, seq_id).
      if (pkt.seq_id == S().last_recv_seq_id && src_vip == S().last_recv_host_vip) {
        // The host gave up its lobby skip: don't keep our Results waiting for it.
        if ((pkt.flags & harmony::lobby_skip::kFlagSkipLobby) == 0u) S().skip_lobby = false;
        return;
      }
      S().last_recv_seq_id = pkt.seq_id;
      S().last_recv_host_vip = src_vip;
      S().is_remote_guest_cmd = true;
      S().seq_id = pkt.seq_id;
      S().target_chapter = (pkt.stage_idx >= 1u && pkt.stage_idx <= 11u)
                               ? static_cast<int>(pkt.stage_idx)
                               : S().stage_chapter;
      S().target_is_hard = pkt.is_hard != 0u;
      S().transition_started_at = now;
      S().pending_stage_abort = false;  // Host drives Native Packet Type 7
      S().auto_exit_results = true;
      S().passed_results_or_lobby = false;
      S().guest_auto_readied_seq = 0u;
      S().guest_ready_tries = 0;
      const bool is_rush = (pkt.flags & 2u) != 0u && pkt.type == kPktQuickFarmReplay;
      S().override_chapter_in_lobby = is_rush;
      S().skip_lobby = is_rush && (pkt.flags & harmony::lobby_skip::kFlagSkipLobby) != 0u;
      S().skip_fallback_logged = false;
      S().skip_waiting_since = {};
      S().skip_session_idle = false;
      if (is_rush) {
        S().rush_guest_ch = S().target_chapter;
        S().rush_guest_hard = S().target_is_hard;
        S().rush_guest_at = now;
        REXLOG_INFO("[stage_flow] Boss Rush: host is moving the party to Chapter {} on {}",
                    S().target_chapter, S().target_is_hard ? "Hard" : "Normal");
      }

      const std::string ch_label = FormatChapterDifficulty(S().target_chapter, S().target_is_hard);

      if (pkt.type == kPktLobbyStart) {
        S().mode = FlowMode::kLobbyCountdown;
        S().auto_exit_results = false;
        S().relaunch_after_lobby = true;
        S().passed_results_or_lobby = true;
        S().entered_guest_lobby_at = now;  // may have stood in the lobby for long: its time to get ready begins now
        S().guest_lobby_frames = 0;
      } else if (pkt.type == kPktReturnToLobby) {
        S().mode = FlowMode::kReturnToLobby;
        S().save_before_lobby = (pkt.flags & 1u) != 0u;
        S().relaunch_after_lobby = false;
        toast = "Host is returning the party to the Lobby...";
      } else if (pkt.type == kPktMidStageRestart) {
        S().mode = FlowMode::kMidStageRestart;
        S().save_before_lobby = false;
        S().relaunch_after_lobby = true;
        toast = "Host is restarting " + ch_label + "...";
      } else {
        S().mode = FlowMode::kQuickFarmReplay;
        S().save_before_lobby = true;  // ALWAYS run native Auto-Save on Boss Clear!
        S().relaunch_after_lobby = true;
        toast = is_rush ? "Boss Rush: saving loot and moving on to " + ch_label + "..."
                        : "Host started Quick Farm! Auto-saving loot & replaying " + ch_label + "...";
      }
      should_show_hud = S().mode != FlowMode::kLobbyCountdown;  // that one has its own banner
    }
  }

  if (should_show_hud) EnsureHudVisible();
  if (!toast.empty()) harmony::notice::Post(std::move(toast), 5.0);
}

// Re-broadcast active Host command periodically (250 ms) while transition is active to defeat UDP loss.
void MaybeRebroadcastHostCmd() {
  StageFlowPacket pkt{};
  bool send = false;
  {
    std::lock_guard lock(S().mutex);
    if (S().mode == FlowMode::kIdle || S().is_remote_guest_cmd || S().stage_is_solo) return;
    if (!harmony::netplay::sessions::IsHosting()) return;
    const auto now = Clock::now();
    if (std::chrono::duration<double>(now - S().last_host_bcast).count() < 0.25) return;
    S().last_host_bcast = now;

    PktType pt = kPktReturnToLobby;
    if (S().mode == FlowMode::kMidStageRestart) {
      pt = kPktMidStageRestart;
    } else if (S().mode == FlowMode::kQuickFarmReplay) {
      pt = kPktQuickFarmReplay;
    } else if (S().mode == FlowMode::kLobbyCountdown) {
      pt = kPktLobbyStart;
    }
    pkt = MakeHostPacketLocked(S(), pt);
    send = true;
  }
  if (send) BroadcastPacket(pkt);
}

}  // namespace detail

using namespace detail;

// ---- Public Lifecycle & Settings API -------------------------------------------

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(S().mutex);
  if (!user_data_root.empty()) {
    S().config_path = user_data_root / "stage_flow.toml";
    LoadPrefsLocked(S());
  }
  S().initialized = true;
  REXLOG_INFO("[stage_flow] Initialized (save_on_return={}, post_boss_prompt={}, y_quick_farm={})",
              S().save_pickups_on_return, S().show_post_boss_prompt,
              S().allow_controller_y_quick_farm);
}

void StartNetSync() {
  bool should_listen = false;
  {
    std::lock_guard lock(S().mutex);
    if (!S().net_listening) {
      S().net_listening = true;
      should_listen = true;
    }
  }
  if (should_listen) {
    harmony::netplay::online::Listen(kStageFlowPort, &OnNetPacket);
    harmony::lobby_countdown::StartNetSync();
    REXLOG_INFO("[stage_flow] Listening on virtual UDP port {}", kStageFlowPort);
  }
}

void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context) {
  std::lock_guard lock(g_ui_mutex);
  g_drawer = drawer;
  g_app_ctx = app_context;
}

void Shutdown() {
  bool was_listening = false;
  {
    std::lock_guard lock(S().mutex);
    was_listening = S().net_listening;
    S().net_listening = false;
    ResetTransitionLocked(S());
  }
  if (was_listening) {
    harmony::netplay::online::Unlisten(kStageFlowPort);
  }
  {
    std::lock_guard lock(g_ui_mutex);
    g_drawer = nullptr;
    g_app_ctx = nullptr;
  }
  delete g_hud_dialog;
  g_hud_dialog = nullptr;
}

bool SavePickupsOnReturn() {
  std::lock_guard lock(S().mutex);
  return S().save_pickups_on_return;
}

void SetSavePickupsOnReturn(bool enabled) {
  std::lock_guard lock(S().mutex);
  S().save_pickups_on_return = enabled;
  SavePrefsLocked(S());
}

bool ShowPostBossPrompt() {
  std::lock_guard lock(S().mutex);
  return S().show_post_boss_prompt;
}

void SetShowPostBossPrompt(bool enabled) {
  std::lock_guard lock(S().mutex);
  S().show_post_boss_prompt = enabled;
  SavePrefsLocked(S());
}

bool AllowControllerYQuickFarm() {
  std::lock_guard lock(S().mutex);
  return S().allow_controller_y_quick_farm;
}

void SetAllowControllerYQuickFarm(bool enabled) {
  std::lock_guard lock(S().mutex);
  S().allow_controller_y_quick_farm = enabled;
  SavePrefsLocked(S());
}

// ---- User-Facing Action Triggers -----------------------------------------------

bool RequestMidStageRestart() {
  StageFlowPacket pkt{};
  bool send_net = false;
  std::string toast;
  {
    std::lock_guard lock(S().mutex);
    const auto now = Clock::now();
    if (!IsFresh(S().last_stage_tick, now) || S().stage_state != 11 || S().stage_end_reason != 0) {
      harmony::notice::Post("Restart Current Stage is only available during active gameplay.", 3.5);
      return false;
    }
    if (S().stage_is_survival) {
      harmony::notice::Post("Mid-stage Restart is disabled in Survival Mode.", 3.5);
      return false;
    }
    if (!S().stage_is_solo && !harmony::netplay::sessions::IsHosting()) {
      harmony::notice::Post("Only the Host can restart the stage in Co-op.", 3.5);
      return false;
    }

    ResetTransitionLocked(S());
    S().mode = FlowMode::kMidStageRestart;
    S().is_remote_guest_cmd = false;
    S().seq_id++;
    S().target_chapter = S().stage_chapter;
    S().target_is_hard = S().stage_is_hard;
    S().pending_stage_abort = true;
    S().auto_exit_results = true;
    S().save_before_lobby = false;  // Fast clean reset (no boss clear loot)
    S().relaunch_after_lobby = true;
    S().transition_started_at = now;
    S().last_host_bcast = now;

    if (!S().stage_is_solo) {
      pkt = MakeHostPacketLocked(S(), kPktMidStageRestart);
      send_net = true;
    }
    toast = "Restarting " + FormatChapterDifficulty(S().target_chapter, S().target_is_hard) + "...";
    REXLOG_INFO("[stage_flow] Mid-stage Restart requested: ch={} hard={} solo={} seq={}",
                S().target_chapter, S().target_is_hard, S().stage_is_solo, S().seq_id);
  }
  if (send_net) BroadcastPacket(pkt);
  EnsureHudVisible();
  harmony::notice::Post(std::move(toast), 4.0);
  return true;
}

bool RequestReturnToLobby() {
  StageFlowPacket pkt{};
  bool send_net = false;
  std::string toast;
  {
    std::lock_guard lock(S().mutex);
    const auto now = Clock::now();
    if (!IsFresh(S().last_stage_tick, now) || S().stage_state != 11 || S().stage_end_reason != 0) {
      harmony::notice::Post("Return to Lobby is only available during active gameplay.", 3.5);
      return false;
    }
    if (S().stage_is_survival) {
      harmony::notice::Post("Mid-stage Return to Lobby is disabled in Survival Mode.", 3.5);
      return false;
    }
    if (!S().stage_is_solo && !harmony::netplay::sessions::IsHosting()) {
      harmony::notice::Post("Only the Host can return everyone to the Lobby.", 3.5);
      return false;
    }

    ResetTransitionLocked(S());
    S().mode = FlowMode::kReturnToLobby;
    S().is_remote_guest_cmd = false;
    S().seq_id++;
    S().target_chapter = S().stage_chapter;
    S().target_is_hard = S().stage_is_hard;
    S().pending_stage_abort = true;
    S().auto_exit_results = true;
    S().save_before_lobby = S().save_pickups_on_return;
    S().relaunch_after_lobby = false;
    S().transition_started_at = now;
    S().last_host_bcast = now;

    if (!S().stage_is_solo) {
      pkt = MakeHostPacketLocked(S(), kPktReturnToLobby);
      send_net = true;
      toast = S().save_before_lobby
                  ? "Returning everyone to Lobby (auto-saving pickups)..."
                  : "Returning everyone to Lobby...";
    } else {
      toast = S().save_before_lobby
                  ? "Returning to Chapter Select (auto-saving pickups)..."
                  : "Returning to Chapter Select...";
    }
    REXLOG_INFO("[stage_flow] Mid-stage Return to Lobby requested: ch={} solo={} save={} seq={}",
                S().target_chapter, S().stage_is_solo, S().save_before_lobby, S().seq_id);
  }
  if (send_net) BroadcastPacket(pkt);
  EnsureHudVisible();
  harmony::notice::Post(std::move(toast), 4.0);
  return true;
}

bool RequestPostBossQuickFarm() {
  StageFlowPacket pkt{};
  bool send_net = false;
  std::string toast;
  {
    std::lock_guard lock(S().mutex);
    const auto now = Clock::now();
    if (!IsFresh(S().last_results_tick, now) || S().results_stage_result != 2u ||
        S().stage_is_survival) {
      return false;
    }
    if (S().results_state != 0u) {
      // Results screen already advanced past state 0 (e.g., already saving).
      // Still allow arming relaunch_after_lobby if we're in states 2..3 (auto-saving)!
      if (S().results_state != 2u && S().results_state != 3u) return false;
    }
    if (!S().stage_is_solo && !harmony::netplay::sessions::IsHosting()) {
      harmony::notice::Post("Only the Host can start Post-Boss Quick Farm in Co-op.", 3.5);
      return false;
    }
    if (S().mode == FlowMode::kQuickFarmReplay) return true;  // Already armed!

    ResetTransitionLocked(S());
    S().mode = FlowMode::kQuickFarmReplay;
    S().is_remote_guest_cmd = false;
    S().seq_id++;
    S().target_chapter = S().stage_chapter;
    S().target_is_hard = S().stage_is_hard;
    S().pending_stage_abort = false;
    S().auto_exit_results = true;
    S().save_before_lobby = true;  // MANDATORY: full native Auto-Save for all boss loot!
    S().relaunch_after_lobby = true;
    S().transition_started_at = now;
    S().last_host_bcast = now;

    if (!S().stage_is_solo) {
      pkt = MakeHostPacketLocked(S(), kPktQuickFarmReplay);
      send_net = true;
    }
    toast = "Quick Farm: Auto-saving loot & replaying " +
            FormatChapterDifficulty(S().target_chapter, S().target_is_hard) + "...";
    REXLOG_INFO("[stage_flow] Post-Boss Quick Farm triggered: ch={} hard={} solo={} seq={}",
                S().target_chapter, S().target_is_hard, S().stage_is_solo, S().seq_id);
  }
  if (send_net) BroadcastPacket(pkt);
  EnsureHudVisible();
  harmony::notice::Post(std::move(toast), 4.5);
  return true;
}

bool LobbySkipBuilt() { return BuiltFor(harmony::lobby_skip::Role::kSolo) ||
                                BuiltFor(harmony::lobby_skip::Role::kHost) ||
                                BuiltFor(harmony::lobby_skip::Role::kGuest); }

bool RequestAdvanceToChapter(int next_chapter, bool is_hard, bool skip_lobby) {
  if (next_chapter < 1 || next_chapter > 11) return false;
  StageFlowPacket pkt{};
  bool send_net = false;
  {
    std::lock_guard lock(S().mutex);
    const auto now = Clock::now();
    const bool in_results = IsFresh(S().last_results_tick, now);
    const bool in_host_lobby = IsFresh(S().last_host_lobby_tick, now);
    const bool in_solo_prep = IsFresh(S().last_solo_prep_tick, now);
    const bool in_stage = IsFresh(S().last_stage_tick, now) && S().stage_state == 11;
    if (!in_results && !in_host_lobby && !in_solo_prep && !in_stage) return false;
    if (!S().stage_is_solo && !in_solo_prep && !harmony::netplay::sessions::IsHosting()) {
      return false;
    }
    ResetTransitionLocked(S());
    S().mode = FlowMode::kQuickFarmReplay;
    S().is_remote_guest_cmd = false;
    S().seq_id++;
    S().target_chapter = next_chapter;
    S().target_is_hard = is_hard;
    S().override_chapter_in_lobby = true;
    // Only an advance that still has a Results screen ahead of it can skip the lobby after it.
    S().skip_lobby = skip_lobby && (in_results || in_stage);
    S().pending_stage_abort = in_stage;
    S().auto_exit_results = true;
    S().save_before_lobby = true;
    S().relaunch_after_lobby = true;
    S().passed_results_or_lobby = (in_results || in_host_lobby || in_solo_prep);
    S().transition_started_at = now;
    S().last_host_bcast = now;
    // Reset lobby/prep frame counters & entry timestamps so starting Boss Rush after idling
    // in Lobby or Solo Prep never trips the 15s/6s auto-launch watchdog timeout!
    S().entered_host_lobby_at = now;
    S().host_lobby_frames = 0;
    S().host_lobby_ready_sent = false;
    S().host_lobby_launched = false;
    S().last_host_launch_try = {};
    S().entered_solo_prep_at = now;
    S().solo_prep_frames = 0;
    S().solo_prep_started = false;
    if (!S().stage_is_solo && !in_solo_prep) {
      pkt = MakeHostPacketLocked(S(), kPktQuickFarmReplay);
      send_net = true;
    }
    REXLOG_INFO("[stage_flow] Boss Rush advancing to Ch.{} (hard={}, solo={}, from_stage={}, skip_lobby={})",
                next_chapter, is_hard, S().stage_is_solo, in_stage, S().skip_lobby);
  }
  if (send_net) BroadcastPacket(pkt);
  EnsureHudVisible();
  return true;
}

bool RequestLobbyStart() {
  StageFlowPacket pkt{};
  {
    std::lock_guard lock(S().mutex);
    const auto now = Clock::now();
    if (!harmony::netplay::sessions::IsHosting() || IsFresh(S().last_stage_tick, now)) return false;
    ResetTransitionLocked(S());
    S().mode = FlowMode::kLobbyCountdown;
    S().seq_id++;
    S().relaunch_after_lobby = true;
    S().passed_results_or_lobby = true;
    S().stage_is_solo = false;
    S().transition_started_at = now;
    S().last_host_bcast = now;
    S().entered_host_lobby_at = now;  // as in RequestAdvanceToChapter: the time to get ready begins now
    S().host_lobby_frames = 0;
    S().last_host_launch_try = {};
    S().host_reready_count = 0;
    pkt = MakeHostPacketLocked(S(), kPktLobbyStart);
  }
  BroadcastPacket(pkt);
  return true;
}

bool LobbyStarting() {
  std::lock_guard lock(S().mutex);
  return S().mode == FlowMode::kLobbyCountdown;
}

void DropLobbyStart() {
  std::lock_guard lock(S().mutex);
  if (S().mode == FlowMode::kLobbyCountdown) ResetTransitionLocked(S());
}

void RepeatHostCommand() { MaybeRebroadcastHostCmd(); }

bool IsInStage() {
  std::lock_guard lock(S().mutex);
  const auto now = Clock::now();
  return IsFresh(S().last_stage_tick, now) && S().stage_state == 11;
}

bool IsInMenusOrLobby() {
  std::lock_guard lock(S().mutex);
  const auto now = Clock::now();
  if (IsFresh(S().last_stage_tick, now)) return false;
  return !IsFresh(S().last_results_tick, now);
}

bool IsInLobby() {
  std::lock_guard lock(S().mutex);
  const auto now = Clock::now();
  if (IsFresh(S().last_stage_tick, now)) return false;
  return IsFresh(S().last_host_lobby_tick, now) || IsFresh(S().last_guest_lobby_tick, now) ||
         IsFresh(S().last_solo_prep_tick, now);
}

bool IsOnResultsScreen() {
  std::lock_guard lock(S().mutex);
  return IsFresh(S().last_results_tick, Clock::now());
}

bool LastStageEndedByMod() {
  std::lock_guard lock(S().mutex);
  return S().last_end_by_mod;
}

bool IsOnMainMenu() {
  std::lock_guard lock(S().mutex);
  return IsFresh(S().last_main_menu_tick, Clock::now());
}

int LobbyKind() {
  std::lock_guard lock(S().mutex);
  const auto now = Clock::now();
  if (IsFresh(S().last_stage_tick, now)) return 0;
  if (IsFresh(S().last_host_lobby_tick, now)) return 1;
  if (IsFresh(S().last_guest_lobby_tick, now)) return 2;
  if (IsFresh(S().last_solo_prep_tick, now)) return 3;
  return 0;
}

int CurrentStageState() {
  std::lock_guard lock(S().mutex);
  return IsFresh(S().last_stage_tick, Clock::now()) ? S().stage_state : 0;
}

int CurrentStageChapter() {
  std::lock_guard lock(S().mutex);
  return S().stage_chapter;
}

bool CurrentStageIsHard() {
  std::lock_guard lock(S().mutex);
  return S().stage_is_hard;
}

bool GuestRushTarget(int* chapter, bool* is_hard) {
  std::lock_guard lock(S().mutex);
  if (S().rush_guest_ch < 1 || S().rush_guest_ch > 11) return false;
  if (std::chrono::duration<double>(Clock::now() - S().rush_guest_at).count() > 90.0) {
    S().rush_guest_ch = 0;
    return false;
  }
  if (chapter) *chapter = S().rush_guest_ch;
  if (is_hard) *is_hard = S().rush_guest_hard;
  return true;
}

bool CurrentStageIsSolo() {
  std::lock_guard lock(S().mutex);
  return S().stage_is_solo;
}

void CancelPendingTransition() {
  StageFlowPacket pkt{};
  bool send_net = false;
  bool had_active = false;
  {
    std::lock_guard lock(S().mutex);
    if (S().mode != FlowMode::kIdle) {
      had_active = true;
      if (!S().stage_is_solo && !S().is_remote_guest_cmd &&
          harmony::netplay::sessions::IsHosting()) {
        S().seq_id++;
        pkt = MakeHostPacketLocked(S(), kPktCancel);
        send_net = true;
      }
      ResetTransitionLocked(S());
    }
  }
  if (send_net) BroadcastPacket(pkt);
  if (had_active) {
    REXLOG_INFO("[stage_flow] Transition cancelled by user");
    harmony::notice::Post("Stage auto-transition cancelled.", 3.0);
  }
}

void QuickFarmHotkey() {
  if (!RequestPostBossQuickFarm()) {
    // Silent outside Post-Boss Results so brushing F5 mid-stage is completely harmless!
    bool in_results_guest = false;
    {
      std::lock_guard lock(S().mutex);
      const auto now = Clock::now();
      in_results_guest = IsFresh(S().last_results_tick, now) && S().results_stage_result == 2u &&
                         !S().stage_is_solo && !harmony::netplay::sessions::IsHosting();
    }
    if (in_results_guest) {
      harmony::notice::Post("Only the Host can trigger Post-Boss Quick Farm (F5).", 3.0);
    }
  }
}

// ---- F6 > Gameplay UI Section -------------------------------------------------

void DrawMenuSection() {
  const auto now = Clock::now();
  bool in_stage = false;
  bool in_results = false;
  bool in_host_lobby = false;
  bool in_guest_lobby = false;
  bool in_solo_prep = false;
  int stage_state = 0;
  int stage_end_reason = 0;
  int chapter = 0;
  bool is_hard = false;
  bool is_solo = true;
  bool is_survival = false;
  uint32_t results_state = 0;
  uint32_t results_stage_result = 0;
  FlowMode mode = FlowMode::kIdle;
  int acked_guests = 0;
  bool confirm_restart_armed = false;
  bool confirm_return_armed = false;
  double confirm_restart_left = 0.0;
  double confirm_return_left = 0.0;
  bool save_on_return = true;
  bool allow_y = true;

  {
    std::lock_guard lock(S().mutex);
    in_stage = IsFresh(S().last_stage_tick, now);
    in_results = IsFresh(S().last_results_tick, now);
    in_host_lobby = IsFresh(S().last_host_lobby_tick, now);
    in_guest_lobby = IsFresh(S().last_guest_lobby_tick, now);
    in_solo_prep = IsFresh(S().last_solo_prep_tick, now);
    stage_state = S().stage_state;
    stage_end_reason = S().stage_end_reason;
    chapter = S().stage_chapter;
    is_hard = S().stage_is_hard;
    is_solo = S().stage_is_solo;
    is_survival = S().stage_is_survival;
    results_state = S().results_state;
    results_stage_result = S().results_stage_result;
    mode = S().mode;
    acked_guests = static_cast<int>(S().acked_guest_vips.size());
    save_on_return = S().save_pickups_on_return;
    allow_y = S().allow_controller_y_quick_farm;

    if (S().confirm_restart_until > now) {
      confirm_restart_armed = true;
      confirm_restart_left = std::chrono::duration<double>(S().confirm_restart_until - now).count();
    }
    if (S().confirm_return_until > now) {
      confirm_return_armed = true;
      confirm_return_left = std::chrono::duration<double>(S().confirm_return_until - now).count();
    }
  }

  const bool hosting = harmony::netplay::sessions::IsHosting();
  const bool is_guest = !is_solo && !hosting;
  const bool can_mid_stage =
      in_stage && stage_state == 11 && stage_end_reason == 0 && !is_survival && !is_guest &&
      mode == FlowMode::kIdle;
  const bool can_quick_farm =
      in_results && (results_state == 0u || results_state == 2u || results_state == 3u) &&
      results_stage_result == 2u && !is_survival && !is_guest && mode == FlowMode::kIdle;

  if (!ImGui::CollapsingHeader("Stage Control & Quick Farm")) {
    return;
  }

  ImGui::Indent(6.0f);

  // Live location / status readout
  const std::string ch_label = FormatChapterDifficulty(chapter, is_hard);
  if (mode != FlowMode::kIdle) {
    const char* action_txt = (mode == FlowMode::kQuickFarmReplay)
                                 ? "Quick Farm: Auto-saving & replaying..."
                                 : (mode == FlowMode::kMidStageRestart)
                                       ? "Restarting stage cleanly..."
                                       : "Returning party to Lobby...";
    ImGui::TextColored(ImVec4(0.45f, 0.92f, 1.0f, 1.0f), "Status: %s", action_txt);
    if (!is_solo && hosting && in_host_lobby && mode != FlowMode::kReturnToLobby) {
      ImGui::TextDisabled("  Teammates ready in Lobby: %d ACKed", acked_guests);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Cancel##sf_cancel")) {
      CancelPendingTransition();
    }
  } else if (in_stage && stage_state == 11) {
    ImGui::TextColored(ImVec4(0.55f, 0.96f, 0.62f, 1.0f), "Active: %s%s", ch_label.c_str(),
                       is_solo ? " (Solo)" : (hosting ? " (Hosting Co-op)" : " (Co-op Guest)"));
  } else if (in_results) {
    if (results_stage_result == 2u) {
      ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.38f, 1.0f),
                         "Post-Boss Results: %s - Ready for Quick Farm!", ch_label.c_str());
    } else {
      ImGui::TextDisabled("Results Screen (%s)", ch_label.c_str());
    }
  } else if (in_host_lobby) {
    ImGui::TextDisabled("In Co-op Lobby (Hosting)");
  } else if (in_guest_lobby) {
    ImGui::TextDisabled("In Co-op Lobby (Guest)");
  } else if (in_solo_prep) {
    ImGui::TextDisabled("In Solo Chapter Select");
  } else {
    ImGui::TextDisabled("Enter a chapter to use Restart, Return to Lobby, or Post-Boss Quick Farm.");
  }

  if (is_guest && (in_stage || in_results)) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImVec4(0.65f, 0.90f, 1.0f, 1.0f),
                       "Co-op Guest: Only the Host can Restart, Return Party to Lobby, or start Quick Farm. "
                       "You will automatically sync & auto-ready without losing the room.");
    ImGui::PopTextWrapPos();
  }

  ImGui::Spacing();

  // ---- Action Row 1: Mid-Stage Restart & Return Everyone to Lobby ----
  if (!can_mid_stage) ImGui::BeginDisabled();

  if (confirm_restart_armed) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.25f, 0.18f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.32f, 0.22f, 1.0f));
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Confirm Restart? (%.0fs)##sf_rst",
                  std::ceil(confirm_restart_left));
    if (ImGui::Button(buf)) {
      {
        std::lock_guard lock(S().mutex);
        S().confirm_restart_until = {};
      }
      RequestMidStageRestart();
    }
    ImGui::PopStyleColor(2);
  } else {
    if (ImGui::Button("Restart Current Stage##sf_rst")) {
      std::lock_guard lock(S().mutex);
      S().confirm_restart_until = now + std::chrono::milliseconds(3500);
      S().confirm_return_until = {};
    }
  }
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip(
        "Cleanly restarts the exact same chapter & difficulty for Solo or the entire Co-op party.\n"
        "Keeps the online room open and auto-readies everyone so no one has to reconnect.");
  }

  ImGui::SameLine();

  if (confirm_return_armed) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.45f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.54f, 0.16f, 1.0f));
    char buf[112];
    std::snprintf(buf, sizeof(buf), "Confirm Return? (%.0fs)##sf_ret",
                  std::ceil(confirm_return_left));
    if (ImGui::Button(buf)) {
      {
        std::lock_guard lock(S().mutex);
        S().confirm_return_until = {};
      }
      RequestReturnToLobby();
    }
    ImGui::PopStyleColor(2);
  } else {
    const char* ret_label =
        is_solo ? "Return to Chapter Select##sf_ret" : "Return Everyone to Lobby##sf_ret";
    if (ImGui::Button(ret_label)) {
      std::lock_guard lock(S().mutex);
      S().confirm_return_until = now + std::chrono::milliseconds(3500);
      S().confirm_restart_until = {};
    }
  }
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip(
        "Cleanly brings everyone back to the Co-op Lobby (or Solo Chapter Select) mid-stage.\n"
        "Preserves the online room code so teammates stay connected to swap gear/characters.");
  }

  if (!can_mid_stage) ImGui::EndDisabled();

  // ---- Action Row 2: Post-Boss Quick Farm Replay ----
  if (!can_quick_farm) ImGui::BeginDisabled();
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.56f, 0.28f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.68f, 0.36f, 1.0f));
  std::string qf_btn = "Quick Farm: Replay " +
                       ((chapter >= 1 && chapter <= 11) ? ("Chapter " + std::to_string(chapter))
                                                        : "Stage") +
                       " (F5)##sf_qf";
  if (ImGui::Button(qf_btn.c_str())) {
    RequestPostBossQuickFarm();
  }
  ImGui::PopStyleColor(2);
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip(
        "Available on the Post-Boss Results screen after opening the boss chest.\n"
        "Runs HoD's full native Auto-Save FIRST so 100%% of boss loot, souls, gold & mastery\n"
        "are saved to disk, then automatically relaunches everyone into the same chapter!");
  }
  if (!can_quick_farm) ImGui::EndDisabled();

  ImGui::Spacing();

  // ---- Preferences ----
  if (ImGui::Checkbox("Auto-save pickups on Return to Lobby##sf_save_ret", &save_on_return)) {
    SetSavePickupsOnReturn(save_on_return);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "When ON (recommended), returning to Lobby mid-stage runs HoD's native Auto-Save (~0.5s)\n"
        "so any souls, spells, gold, or brown/green/blue chest items you picked up are kept.\n"
        "When OFF, skips the Results screen immediately.");
  }

  if (ImGui::Checkbox("Allow [Y] button Quick Farm on Results screen##sf_ybtn", &allow_y)) {
    SetAllowControllerYQuickFarm(allow_y);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "Lets Host / Solo players press controller [Y] directly on the Post-Boss Results screen\n"
        "to auto-save & replay the chapter without touching the keyboard (F5 always works too).");
  }

  ImGui::Unindent(6.0f);
  ImGui::Spacing();
}

}  // namespace harmony::stage_flow

// ---- Guest PPC Hooks (TU2 2.04) ------------------------------------------------

extern "C" REX_FUNC(__imp__sub_82479998);  // CSceneGame::Update
extern "C" REX_FUNC(__imp__sub_8247C050);  // CSceneGame::CheckStageEnd (Host / Solo, state 11)
extern "C" REX_FUNC(__imp__sub_8247D3A0);  // CSceneGame::OnPacket7StageEnd (Guest)
extern "C" REX_FUNC(__imp__sub_8241E600);  // Page 38: Results & Auto-Save Update
extern "C" REX_FUNC(__imp__sub_824077B8);  // Page 12: Co-op Host Lobby Update
extern "C" REX_FUNC(__imp__sub_82405AD0);  // Page 13: Co-op Guest Lobby Update
extern "C" REX_FUNC(__imp__sub_8243CE40);  // Page 40: Solo Chapter Prep Update
extern "C" REX_FUNC(__imp__sub_8243DEE8);  // Page 39: Main Menu Update
extern "C" REX_FUNC(__imp__sub_82445228);  // MenuInputPressed(button_id, pad_idx)

// Hook 1: sub_82445228(button_id, pad_idx) -> Menu edge-triggered button check.
// Only synthesizes A (button 13) when g_fake_press_a is armed on the current thread inside one
// of our Page 38 / 12 / 13 / 40 hooks; zero overhead on all normal calls.
REX_HOOK_RAW(sub_82445228) {
  if (harmony::stage_flow::detail::g_fake_press_a &&
      ctx.r3.u32 == harmony::stage_flow::detail::kBtnA) {
    ctx.r3.u64 = 1u;
    return;
  }
  if (harmony::prestige_rows::HidesButtons()) {  // the Prestige page is open over the lobby
    ctx.r3.u64 = 0u;
    return;
  }
  if (harmony::lobby_countdown::OnButton(ctx)) return;  // the lobby countdown brings the player back
  if (harmony::sorin_moves::OnButtonPressed(ctx, base)) return;  // Sorin's skill buttons
  if (harmony::menu_modes::HidesPress(ctx.r3.u32)) {  // A on a daily challenge that can't be played here
    ctx.r3.u64 = 0u;
    return;
  }
  if (harmony::sorin_skills::HidesPress(ctx.r3.u32)) {  // A on one of his skills in the equipment menu: there is nothing to pick
    ctx.r3.u64 = 0u;
    return;
  }
  if (harmony::rafe_menu::HidesPress(ctx, base)) {  // the same for Rafe's cards
    ctx.r3.u64 = 0u;
    return;
  }
  __imp__sub_82445228(ctx, base);
}

// Hook 2: sub_82479998(CSceneGame*) -> Active gameplay & teardown state machine.
REX_HOOK_RAW(sub_82479998) {
  const uint32_t scene_game = ctx.r3.u32;
  if (harmony::stage_flow::detail::IsValidGuestPtr(scene_game)) {
    using namespace harmony::stage_flow;
    using namespace harmony::stage_flow::detail;
    const auto now = Clock::now();
    const int st = static_cast<int>(ReadGuestU32(base, scene_game + 32u));
    const bool is_hard = ReadGuestU8(base, kSaveManagerAddr + kSaveMgrIsHardOff) != 0u;
    const bool is_solo = ReadGuestU8(base, kSaveManagerAddr + kSaveMgrIsSoloOff) != 0u;
    const bool is_survival = harmony::menu_tiers::SpecialStage(base);
    const int ch = ReadCurrentChapter(base);
    int end_reason = 0;
    const uint32_t stage_mgr = ReadGuestU32(base, kStageMgrPtrAddr);
    if (IsValidGuestPtr(stage_mgr)) {
      end_reason = ReadGuestS32(base, stage_mgr + 76u);
    }

    bool should_clear_chests = false;
    std::string rush_mismatch_toast;
    int lifecycle_ev = 0;  // 1=entered gameplay, 2=boss clear, 3=teardown/fail
    bool ended_by_mod = false;  // the stage ended through a mod restart / return to lobby
    {
      std::lock_guard lock(S().mutex);
      S().last_stage_tick = now;
      S().stage_state = st;
      S().stage_end_reason = end_reason;
      if (ch >= 1 && ch <= 11) S().stage_chapter = ch;
      S().stage_is_hard = is_hard;
      S().stage_is_solo = is_solo;
      S().stage_is_survival = is_survival;
      S().results_active_prev = false;
      S().host_lobby_active_prev = false;
      S().guest_lobby_active_prev = false;
      S().solo_prep_active_prev = false;

      // Entering a newly loaded stage (states 0..10): only clear a transition once we actually
      // passed through Results/Lobby, so a high-ping Guest still in state 10 never drops a fresh
      // mid-stage Restart/Return command!
      if (st < 11) {
        if (S().was_in_stage_gameplay || S().passed_results_or_lobby) {
          should_clear_chests = true;
        }
        if (S().mode != FlowMode::kIdle && !S().pending_stage_abort &&
            S().passed_results_or_lobby) {
          REXLOG_INFO("[stage_flow] New stage loading (state={}); clearing completed transition",
                      st);
          ResetTransitionLocked(S());
        }
        S().was_in_stage_gameplay = false;
        S().abort_fired = false;
      } else if (st == 11) {
        if (!S().was_in_stage_gameplay) {
          lifecycle_ev = 1;
          should_clear_chests = true;  // fresh stage: forget the previous stage's chest syncs
          REXLOG_INFO("[stage_flow] Stage started: Chapter {} on {} ({})", ch,
                      is_hard ? "Hard" : "Normal", is_solo ? "solo" : "co-op");
          if (harmony::testbot::Active() && !is_solo && IsValidGuestPtr(LobbyNet(base))) {
            REXLOG_INFO("[test] stage start: chapter {} hard {} seed {:08X}", ch, is_hard ? 1 : 0,
                        ReadGuestU32(base, LobbyNet(base) + 240u));
          }
          if (S().rush_guest_ch != 0) {
            if (S().rush_guest_ch == ch && S().rush_guest_hard != is_hard) {
              REXLOG_WARN("[stage_flow] Boss Rush mismatch: host asked for {}, this stage loaded {}",
                          S().rush_guest_hard ? "Hard" : "Normal", is_hard ? "Hard" : "Normal");
              rush_mismatch_toast = std::string("Boss Rush: the host picked ") +
                                    (S().rush_guest_hard ? "Hard" : "Normal") +
                                    " but this stage loaded as " + (is_hard ? "Hard" : "Normal") +
                                    ". Your difficulty differs from the host's.";
            }
            S().rush_guest_ch = 0;
          }
          if (S().mode != FlowMode::kIdle && !S().pending_stage_abort &&
              S().passed_results_or_lobby) {
            ResetTransitionLocked(S());
          }
        }
        S().was_in_stage_gameplay = true;
      } else if (st >= 12) {
        // Stage clear / teardown has started. Chest sync state is kept: the boss chest opens
        // right as the stage-clear sequence starts, and its deferred opens and dupe rolls still
        // have to land (it is cleared when the next stage starts instead).
        if (S().was_in_stage_gameplay) {
          lifecycle_ev = (end_reason == 1) ? 2 : 3;
          // abort_fired: a mid-stage Boss Rush / Endless advance (kQuickFarmReplay) already cleared
          // pending_stage_abort when it injected the abort, but the stage still ended by the mod.
          ended_by_mod = S().pending_stage_abort || S().abort_fired ||
                         (S().mode != FlowMode::kIdle && S().mode != FlowMode::kQuickFarmReplay);
          S().last_end_by_mod = ended_by_mod;
          S().was_in_stage_gameplay = false;
          REXLOG_INFO("[stage_flow] Stage ended: {} (reason {})",
                      end_reason == 1 ? "boss clear" : "failed or aborted", end_reason);
        }
        S().pending_stage_abort = false;
        S().abort_fired = false;
        // If Boss Clear happened naturally while an abort wasn't active, ensure we don't accidentally
        // treat it as a Return/Restart!
        if (end_reason == 1 && S().mode != FlowMode::kIdle && S().mode != FlowMode::kQuickFarmReplay) {
          ResetTransitionLocked(S());
        }
      }
    }

    if (st < 11 || lifecycle_ev == 1) harmony::menu_pages::OnStageLoading();
    harmony::practice::OnSceneStep(base, ch, st == 11, st >= 12);
    if (should_clear_chests) {
      harmony::mod_tiers::ClearTransientChestState();
    }
    if (!rush_mismatch_toast.empty()) harmony::notice::Post(std::move(rush_mismatch_toast), 9.0);
    if (lifecycle_ev == 1) {
      harmony::run_stats::OnStageStarted(ch, is_hard, is_solo, is_survival);
    } else if (lifecycle_ev != 0) {
      harmony::run_stats::OnStageEnded(end_reason == 1 ? 1 : (ended_by_mod ? 3 : 2));
    }
    if (lifecycle_ev != 0) {
      harmony::extras::OnStageLifecycleEvent(lifecycle_ev, ch, is_hard, end_reason);
    }
    MaybeRebroadcastHostCmd();
    __imp__sub_82479998(ctx, base);
    harmony::practice::OnSceneStepped(base, st >= 12);
    return;
  }
  __imp__sub_82479998(ctx, base);
}

// Hook 3: sub_8247C050(CSceneGame*) -> Host/Solo per-frame stage-end check (state == 11).
// Calls original FIRST so natural boss clears / wipes ALWAYS win; only injects reason=0 clean
// exit (which natively broadcasts Packet Type 7 to Guests!) when original returns 0.
REX_HOOK_RAW(sub_8247C050) {
  using namespace harmony::stage_flow;
  using namespace harmony::stage_flow::detail;
  const uint32_t scene_game = ctx.r3.u32;
  const bool scene_ok = IsValidGuestPtr(scene_game);
  const uint8_t saved_ending_flag = scene_ok ? ReadGuestU8(base, scene_game + 140u) : 0u;
  const uint32_t saved_reason = scene_ok ? ReadGuestU32(base, scene_game + 148u) : 0u;
  __imp__sub_8247C050(ctx, base);
  if (!scene_ok) return;

  const bool orig_ended = (ctx.r3.u32 & 0xFFu) != 0u;
  if (orig_ended && ReadGuestS32(base, scene_game + 148u) == 1 &&
      harmony::mod_tiers::ShouldHoldBossClear()) {
    // Boss clear (the boss chest was opened): hold the end of the stage for the chest-sync
    // window so teammates can still open the chest and every dupe roll lands. The check runs
    // every frame and ends the stage as soon as the hold is released.
    WriteGuestU8(base, scene_game + 140u, saved_ending_flag);
    WriteGuestU32(base, scene_game + 148u, saved_reason);
    ctx.r3.u64 = 0u;
    return;
  }
  if (orig_ended) {
    std::lock_guard lock(S().mutex);
    if (S().pending_stage_abort) {
      REXLOG_INFO("[stage_flow] Stage ended naturally before abort could fire; cancelling abort");
      ResetTransitionLocked(S());
    }
    return;
  }

  bool trigger_abort = false;
  {
    std::lock_guard lock(S().mutex);
    // kQuickFarmReplay is a Boss Rush / chapter advance asked for in the middle of a stage.
    if (S().pending_stage_abort &&
        (S().mode == FlowMode::kMidStageRestart || S().mode == FlowMode::kReturnToLobby ||
         S().mode == FlowMode::kQuickFarmReplay)) {
      S().pending_stage_abort = false;
      trigger_abort = true;
    }
  }

  if (trigger_abort) {
    const uint32_t st = ReadGuestU32(base, scene_game + 32u);
    const uint8_t already_ending = ReadGuestU8(base, scene_game + 140u);
    int32_t mgr_reason = 0;
    const uint32_t stage_mgr = ReadGuestU32(base, kStageMgrPtrAddr);
    if (IsValidGuestPtr(stage_mgr)) {
      mgr_reason = ReadGuestS32(base, stage_mgr + 76u);
    }
    if (st == 11u && already_ending == 0u && mgr_reason == 0) {
      WriteGuestU32(base, scene_game + 148u, 0u);  // reason = 0 (clean exit, keep room)
      WriteGuestU8(base, scene_game + 140u, 1u);   // ending_flag = 1
      ctx.r3.u64 = 1u;
      {
        std::lock_guard lock(S().mutex);
        S().abort_fired = true;
      }
      REXLOG_INFO("[stage_flow] Injected clean mid-stage exit (reason=0) into CSceneGame");
    }
  }
}

// Hook 4: sub_8247D3A0(CSceneGame*, packet_buf) -> Guest Native Packet Type 7 (stage end from Host).
REX_HOOK_RAW(sub_8247D3A0) {
  const uint32_t pkt_ptr = ctx.r4.u32;
  if (harmony::stage_flow::detail::IsValidGuestPtr(pkt_ptr)) {
    const int32_t reason = harmony::stage_flow::detail::ReadGuestS32(base, pkt_ptr);
    if (reason == 0) {
      REXLOG_INFO("[stage_flow] Guest received Native Packet 7 clean stage exit (reason=0)");
    }
  }
  __imp__sub_8247D3A0(ctx, base);
}

// Hook 5: sub_8241E600(Page38*, dt) -> Results & Auto-Save Screen Update.
REX_HOOK_RAW(sub_8241E600) {
  using namespace harmony::stage_flow;
  using namespace harmony::stage_flow::detail;
  const uint32_t page38 = ctx.r3.u32;
  if (!IsValidGuestPtr(page38)) {
    __imp__sub_8241E600(ctx, base);
    return;
  }

  harmony::practice::OnResults(base);
  const auto now = Clock::now();
  uint32_t state = ReadGuestU32(base, page38 + 352u);
  const uint32_t stage_result = ReadGuestU32(base, kSaveManagerAddr + kSaveMgrResultOff);
  const bool is_solo = ReadGuestU8(base, kSaveManagerAddr + kSaveMgrIsSoloOff) != 0u;
  const bool is_survival = harmony::menu_tiers::SpecialStage(base);
  const bool is_hard = ReadGuestU8(base, kSaveManagerAddr + kSaveMgrIsHardOff) != 0u;
  const int ch = ReadCurrentChapter(base);

  bool fast_skip_results = false;
  bool synth_press_a_for_save = false;
  bool should_show_hud = false;
  bool check_controller_y = false;
  bool skip_ch6_credits = false;
  bool notify_results_entered = false;

  {
    std::lock_guard lock(S().mutex);
    const bool fresh_entry = !S().results_active_prev || !IsFresh(S().last_results_tick, now);
    if (fresh_entry) {
      S().entered_results_at = now;
      S().results_dismissed = false;
      S().results_active_prev = true;
      S().host_lobby_active_prev = false;
      S().guest_lobby_active_prev = false;
      S().solo_prep_active_prev = false;
      notify_results_entered = true;
      if (stage_result == 2u && !is_survival && S().show_post_boss_prompt &&
          S().mode == FlowMode::kIdle) {
        should_show_hud = true;
      }
    }

    S().last_results_tick = now;
    S().results_state = state;
    S().results_stage_result = stage_result;
    S().stage_is_solo = is_solo;
    S().stage_is_survival = is_survival;
    S().stage_is_hard = is_hard;
    if (ch >= 1 && ch <= 11) S().stage_chapter = ch;

    const double elapsed = std::chrono::duration<double>(now - S().entered_results_at).count();

    if (S().mode != FlowMode::kIdle) {
      S().passed_results_or_lobby = true;
    }

    if (S().mode != FlowMode::kIdle && S().auto_exit_results && state == 0u) {
      // SAFETY INVARIANT: NEVER skip native SaveTask if stage_result != 0 (Boss Clear = 2)!
      if (stage_result == 0u && !S().save_before_lobby) {
        fast_skip_results = true;
      } else if (elapsed >= 0.25) {
        // Trigger Konami's own A-press path (loc_8241E724 -> SaveTask state 2 -> 3 -> 7)
        // so 100% of boss loot, gold, souls, mastery, and clear flags save to disk!
        synth_press_a_for_save = true;
      }
      should_show_hud = true;
    } else if (S().mode == FlowMode::kIdle && state == 0u && stage_result == 2u && !is_survival &&
               S().allow_controller_y_quick_farm && elapsed >= 0.45 &&
               (is_solo || harmony::netplay::sessions::IsHosting())) {
      check_controller_y = true;
    }

    if (state == 7u && S().relaunch_after_lobby && is_solo) {
      skip_ch6_credits = true;
    }
  }

  if (notify_results_entered) {
    if (harmony::testbot::Active()) REXLOG_INFO("[test] results: result={} survival={}", stage_result, is_survival);
    harmony::extras::OnStageLifecycleEvent(4, ch, is_hard, static_cast<int>(stage_result));
  }
  if (should_show_hud) EnsureHudVisible();
  MaybeRebroadcastHostCmd();

  // Optional 1-button Xbox [Y] Quick Farm directly on the Post-Boss Results screen.
  if (check_controller_y) {
    const uint32_t input_mgr = ReadGuestU32(base, kInputMgrPtrAddr);
    if (IsValidGuestPtr(input_mgr)) {
      const uint32_t edge_mask = ReadGuestU32(base, input_mgr + 0u);
      const uint32_t y_mask = ReadGuestU32(base, input_mgr + (kBtnY + 22u) * 4u);
      if (y_mask != 0u && (edge_mask & y_mask) != 0u) {
        REXLOG_INFO("[stage_flow] Controller [Y] pressed on Post-Boss Results (mask=0x{:08X})",
                    y_mask);
        if (RequestPostBossQuickFarm()) {
          synth_press_a_for_save = true;
        }
      }
    }
  }

  if (fast_skip_results) {
    WriteGuestU32(base, page38 + 352u, 7u);
    state = 7u;
  }

  // Boss Rush / Endless lobby skip, first half: Results has saved (state 7) and its next update leaves for the
  // preparation screen. A host waits here for its guests and starts the session; a guest waits for the host's session.
  // The wait is a frame without the game's update, which does nothing else in this state.
  using harmony::lobby_skip::Role;
  const Role role = is_solo ? Role::kSolo : harmony::netplay::sessions::IsHosting() ? Role::kHost : Role::kGuest;
  const uint32_t pages = ReadGuestU32(base, page38 + 336u);
  const bool about_to_leave = state == 7u && IsValidGuestPtr(pages) && ReadGuestU8(base, pages + 153u) == 0u;
  bool skip_now = false;  // go to the loading page in this update
  if (about_to_leave) {
    bool armed = false, gave_up = false, log_fallback = false, send_saved = false;
    int target_ch = 0;
    bool target_hard = false;
    double waited = 0.0;
    // "In play" only counts after the last stage's session was seen ended, so its rest is never taken for the next
    // stage's start. A guest acks after that too, and no host starts before the ack.
    const bool in_play = role != Role::kSolo && SessionInPlay(ctx, base);
    bool idle_seen = false;
    StageFlowPacket saved_pkt{};
    uint32_t host_vip = 0u;
    {
      std::lock_guard lock(S().mutex);
      armed = S().skip_lobby && S().mode == FlowMode::kQuickFarmReplay && S().override_chapter_in_lobby &&
              S().relaunch_after_lobby && !is_survival && (role == Role::kGuest) == S().is_remote_guest_cmd;
      target_ch = S().target_chapter;
      target_hard = S().target_is_hard;
      if (armed && !BuiltFor(role)) {
        armed = false;
        log_fallback = !S().skip_fallback_logged;
        S().skip_fallback_logged = true;
      }
      if (armed) {
        if (S().skip_waiting_since == Clock::time_point{}) S().skip_waiting_since = now;
        waited = std::chrono::duration<double>(now - S().skip_waiting_since).count();
        if (!in_play) S().skip_session_idle = true;
        idle_seen = S().skip_session_idle;
        gave_up = harmony::lobby_skip::GiveUp(role, waited);
        if (gave_up) {
          S().skip_lobby = false;  // the lobby pass underneath takes over; a host's next packet tells its guests
          armed = false;
        } else if (role == Role::kGuest && idle_seen &&
                   std::chrono::duration<double>(now - S().last_guest_saved_sent).count() >= 0.25) {
          S().last_guest_saved_sent = now;
          saved_pkt = MakeGuestSavedPacketLocked(S());
          host_vip = S().last_recv_host_vip;
          send_saved = true;
        }
      }
    }
    if (send_saved) SendPacketTo(host_vip, saved_pkt);
    if (armed) {
      const uint32_t lobby_net = LobbyNet(base);
      if (role == Role::kSolo) {
        skip_now = true;
      } else if (role == Role::kGuest) {
        skip_now = idle_seen && in_play;
      } else if (idle_seen && IsValidGuestPtr(lobby_net) && ReadGuestU8(base, lobby_net + 235u) == 0u &&
                 harmony::lobby_skip::HostMayStart(harmony::netplay::sessions::HostedMemberCount(),
                                                   ReadGuestU8(base, lobby_net + 4u) != 0u, GuestsPastResults())) {
        skip_now = StartSession(ctx, base);
      }
      if (skip_now) skip_now = WriteNextStage(ctx, base, target_ch, target_hard, role != Role::kSolo);
      if (!skip_now) return;
      REXLOG_INFO("[stage_flow] lobby skip: {} goes from Results straight to Chapter {} on {} (waited {:.1f} s)",
                  RoleName(role), target_ch, target_hard ? "Hard" : "Normal", waited);
      if (harmony::testbot::Active()) REXLOG_INFO("[test] lobby skip: {} skipped to chapter {}", RoleName(role), target_ch);
    }
    if (log_fallback) {
      REXLOG_INFO("[stage_flow] lobby skip: no start step for the {}; going through the lobby", RoleName(role));
      if (harmony::testbot::Active()) REXLOG_INFO("[test] lobby skip: {} fallback", RoleName(role));
    }
    if (gave_up) {
      REXLOG_WARN("[stage_flow] lobby skip: the {} gave up after {:.0f} s; going through the lobby", RoleName(role), waited);
      if (harmony::testbot::Active()) REXLOG_INFO("[test] lobby skip: {} gave up", RoleName(role));
    }
  }

  {
    ScopedFakePressA fake_a(synth_press_a_for_save);
    __imp__sub_8241E600(ctx, base);
  }

  // After state 7 exits: if Quick Farming Ch. 6 in Solo, skip Credits (Page 62) -> Solo Prep (Page 40).
  if (skip_ch6_credits) {
    const uint32_t parent_page = ReadGuestU32(base, page38 + 336u);
    if (IsValidGuestPtr(parent_page) && ReadGuestU8(base, parent_page + 153u) == 1u &&
        ReadGuestU32(base, parent_page + 136u) == 62u) {
      WriteGuestU32(base, parent_page + 136u, 40u);
      REXLOG_INFO("[stage_flow] Solo Ch.6 Quick Farm: redirected Credits (62) -> Solo Prep (40)");
    }
  }
  // Lobby skip, second half: the game has just asked for the preparation screen (or, solo, the credits above did).
  if (skip_now && ReadGuestU8(base, pages + 153u) == 1u &&
      harmony::lobby_skip::ShouldSkip(true, true, role, ReadGuestU32(base, pages + 136u))) {
    GoToLoadingPage(ctx, base, role, pages);
  }
}

// Hook 6: sub_824077B8(HostLobby*) -> Page 12 Co-op Host Lobby Update.
REX_HOOK_RAW(sub_824077B8) {
  using namespace harmony::stage_flow;
  using namespace harmony::stage_flow::detail;
  const uint32_t lobby = ctx.r3.u32;
  if (!IsValidGuestPtr(lobby)) {
    __imp__sub_824077B8(ctx, base);
    return;
  }
  harmony::extras::OnSellMenuTick(ctx, base, 12);
  if (ReadGuestU8(base, lobby + 110u) == 0u) harmony::menu_tiers::OnPrepTick(ctx, base, lobby, 12);

  const auto now = Clock::now();
  const uint8_t exiting = ReadGuestU8(base, lobby + 110u);
  const uint8_t can_ready = ReadGuestU8(base, lobby + 112u);
  const uint8_t host_ready = ReadGuestU8(base, lobby + 113u);
  const uint32_t modal_state = ReadGuestU32(base, lobby + 100u);

  bool synth_ready_a = false;
  bool synth_launch_a = false;
  bool should_show_hud = false;
  bool send_final_return_pkt = false;
  StageFlowPacket final_return_pkt{};
  std::string watchdog_toast;
  int apply_rush_ch = 0;
  bool apply_rush_hard = false;

  // Query reachable online peers & hosted session member count outside S().mutex!
  int reachable_peers = 0;
  std::vector<uint32_t> reachable_vips;
  if (harmony::netplay::online::Connected()) {
    const uint32_t self_vip = harmony::netplay::online::VirtualIp();
    for (const auto& p : harmony::netplay::online::Peers()) {
      if (p.vip != 0u && p.vip != self_vip && p.reachable) {
        reachable_vips.push_back(p.vip);
      }
    }
    reachable_peers = static_cast<int>(reachable_vips.size());
  }
  const int hosted_members = harmony::netplay::sessions::HostedMemberCount();
  const int expected_guests =
      (hosted_members > 0) ? std::min(reachable_peers, std::max(0, hosted_members - 1))
                           : reachable_peers;
  const uint32_t lobby_net = ReadGuestU32(base, kSaveManagerAddr + 19228u);
  const bool allow_solo_online =
      IsValidGuestPtr(lobby_net) ? (ReadGuestU8(base, lobby_net + 4u) != 0u) : true;

  {
    std::lock_guard lock(S().mutex);
    const bool fresh_entry =
        !S().host_lobby_active_prev || !IsFresh(S().last_host_lobby_tick, now);
    if (fresh_entry) {
      if (harmony::testbot::Active()) REXLOG_INFO("[test] prep screen 12 entered");
      S().entered_host_lobby_at = now;
      S().host_lobby_active_prev = true;
      S().host_lobby_frames = 0;
      S().host_lobby_ready_sent = false;
      S().host_lobby_launched = false;
      S().last_host_launch_try = {};
      S().host_reready_count = 0;
      S().results_active_prev = false;
      S().guest_lobby_active_prev = false;
      S().solo_prep_active_prev = false;

      // Return-to-Lobby completed cleanly on Host!
      if (S().mode == FlowMode::kReturnToLobby && !S().relaunch_after_lobby) {
        final_return_pkt = MakeHostPacketLocked(S(), kPktReturnToLobby);
        send_final_return_pkt = true;
        REXLOG_INFO("[stage_flow] Returned to Co-op Host Lobby cleanly (room intact)");
        ResetTransitionLocked(S());
      }
    }
    S().last_host_lobby_tick = now;
    S().stage_is_solo = false;
    S().host_lobby_frames++;

    if (S().mode != FlowMode::kIdle && S().relaunch_after_lobby && !S().is_remote_guest_cmd) {
      S().passed_results_or_lobby = true;
      should_show_hud = true;
      if (S().override_chapter_in_lobby && S().target_chapter >= 1 && S().target_chapter <= 11 &&
          S().host_lobby_frames >= 2 && !S().host_lobby_launched) {
        apply_rush_ch = S().target_chapter;
        apply_rush_hard = S().target_is_hard;
      }
      const double in_lobby_sec =
          std::chrono::duration<double>(now - S().entered_host_lobby_at).count();

      if (exiting != 0u) {
        // Host Lobby accepted launch and is fading into Page 34!
        S().host_lobby_launched = true;
      } else if (hosted_members <= 1 && !allow_solo_online && S().host_lobby_frames >= 12) {
        REXLOG_INFO(
            "[stage_flow] Public Co-op room has only 1 player; pausing auto-replay cleanly in Lobby");
        watchdog_toast = S().mode == FlowMode::kLobbyCountdown ? "The stage didn't start: a public room needs 2 players."
                                                               : "Auto-replay paused in Lobby (Public rooms need 2+ players).";
        ResetTransitionLocked(S());
      } else if (in_lobby_sec >= (harmony::testbot::Active() ? 45.0 : 15.0)) {
        // Test bed: several bot rooms share one PC's CPU, so the lobby can take longer.
        REXLOG_WARN("[stage_flow] Host Lobby auto-relaunch timed out after {:.0f}s; pausing in Lobby",
                    in_lobby_sec);
        watchdog_toast = S().mode == FlowMode::kLobbyCountdown ? "The stage didn't start: not everybody got ready."
                                                               : "Auto-replay paused in Lobby - press Start when all players are ready.";
        ResetTransitionLocked(S());
      } else if (S().host_lobby_frames >= 12 && modal_state == 0u && !S().host_lobby_launched) {
        if (host_ready == 0u) {
          if (can_ready != 0u && S().host_lobby_ready_sent && S().host_reready_count < 2) {
            // Our Ready flipped back off (a launch press landed on the Ready toggle): ready again.
            S().host_lobby_ready_sent = false;
            S().host_reready_count++;
            REXLOG_INFO("[stage_flow] Host Ready flipped off in Lobby; readying again ({}/2)",
                        S().host_reready_count);
          }
          if (can_ready != 0u && !S().host_lobby_ready_sent) {
            synth_ready_a = true;
          }
        } else {
          // Host is Ready! Count how many reachable peers have ACKed ReadyInLobby.
          int acked_reachable = 0;
          for (uint32_t vip : reachable_vips) {
            if (S().acked_guest_vips.find(vip) != S().acked_guest_vips.end()) {
              ++acked_reachable;
            }
          }
          if (expected_guests > 0 && acked_reachable >= expected_guests && !S().all_guests_acked) {
            S().all_guests_acked = true;
            S().all_guests_acked_at = now;
            REXLOG_INFO("[stage_flow] All {} expected Co-op teammate(s) ready in Lobby",
                        expected_guests);
          }

          bool ready_to_launch = false;
          if (expected_guests == 0) {
            // LAN or solo Private online lobby: short 0.9s settling delay.
            ready_to_launch = (in_lobby_sec >= 0.9);
          } else if (S().all_guests_acked) {
            // Give XSession's native Ready flag 300 ms to settle after UDP ACK so first press succeeds!
            const double since_ack =
                std::chrono::duration<double>(now - S().all_guests_acked_at).count();
            ready_to_launch = (since_ack >= 0.30);
          } else if (in_lobby_sec >= 8.0) {
            // Fallback in case a room peer isn't actually in our XSession (logged once below).
            ready_to_launch = true;
          }

          if (ready_to_launch) {
            const double since_try =
                (S().last_host_launch_try == Clock::time_point{})
                    ? 999.0
                    : std::chrono::duration<double>(now - S().last_host_launch_try).count();
            if (since_try >= 0.65) {
              S().last_host_launch_try = now;
              synth_launch_a = true;
            }
          }
        }
      }
    }
  }

  if (send_final_return_pkt) BroadcastPacket(final_return_pkt);
  if (should_show_hud) EnsureHudVisible();
  if (!watchdog_toast.empty()) harmony::notice::Post(std::move(watchdog_toast), 5.0);
  MaybeRebroadcastHostCmd();

  if (apply_rush_ch >= 1 && apply_rush_ch <= 11) {
    const PPCContext saved_ctx = ctx;
    ctx.r3.u64 = static_cast<uint64_t>(apply_rush_ch);
    __imp__sub_825926B0(ctx, base);
    const int32_t sidx = ctx.r3.s32;
    ctx = saved_ctx;
    if (sidx >= 0) {
      WriteGuestU8(base, kSaveManagerAddr + kSaveMgrStageIdxOff, static_cast<uint8_t>(sidx));
      WriteGuestU8(base, kSaveManagerAddr + 18196u, static_cast<uint8_t>(apply_rush_ch));
      WriteGuestU8(base, kSaveManagerAddr + kSaveMgrIsHardOff, apply_rush_hard ? 1u : 0u);
      if (IsValidGuestPtr(lobby_net)) {
        WriteGuestU32(base, lobby_net + 200u, static_cast<uint32_t>(sidx));
        WriteGuestU8(base, lobby_net + 2356u, static_cast<uint8_t>(apply_rush_ch));
        WriteGuestU8(base, lobby_net + 2353u, apply_rush_hard ? 2u : 1u);
      }
    }
  }

  if (synth_ready_a) {
    WriteGuestU32(base, lobby + 92u, 1u);  // Cursor = 1 ("Ready")
  }

  {
    const harmony::lobby_countdown::LobbyStep countdown(ctx, base, lobby, 12);
    ScopedFakePressA fake_a(synth_ready_a || synth_launch_a);
    const harmony::prestige_rows::Step prestige(ctx, base, lobby, harmony::prestige_rows::kHostLobby);
    if (!prestige.skip) __imp__sub_824077B8(ctx, base);
  }
  harmony::prestige::OnHostLobby(ctx, base, lobby);
  if (exiting == 0u && LeavesForStage(base, lobby + 110u, lobby + 132u)) {
    harmony::menu_modes::OnStart(ctx, base, 12, !synth_launch_a);
  }

  // Only mark Host Ready consumed once Page 12 actually flipped lobby+113 to 1.
  if (synth_ready_a && ReadGuestU8(base, lobby + 113u) != 0u) {
    std::lock_guard lock(S().mutex);
    S().host_lobby_ready_sent = true;
  }
}

// Hook 7: sub_82405AD0(GuestLobby*) -> Page 13 Co-op Guest Lobby Update.
REX_HOOK_RAW(sub_82405AD0) {
  using namespace harmony::stage_flow;
  using namespace harmony::stage_flow::detail;
  const uint32_t lobby = ctx.r3.u32;
  if (!IsValidGuestPtr(lobby)) {
    __imp__sub_82405AD0(ctx, base);
    return;
  }
  harmony::extras::OnSellMenuTick(ctx, base, 13);

  const auto now = Clock::now();
  const uint32_t modal_state = ReadGuestU32(base, lobby + 100u);
  const uint8_t is_ready = ReadGuestU8(base, lobby + 109u);

  bool synth_ready_a = false;
  bool send_ack = false;
  uint32_t ack_host_vip = 0u;
  StageFlowPacket ack_pkt{};
  bool should_show_hud = false;
  int apply_rush_ch = 0;
  bool apply_rush_hard = false;
  bool log_ready_giveup = false;

  {
    std::lock_guard lock(S().mutex);
    const bool fresh_entry =
        !S().guest_lobby_active_prev || !IsFresh(S().last_guest_lobby_tick, now);
    if (fresh_entry) {
      if (harmony::testbot::Active()) REXLOG_INFO("[test] prep screen 13 entered");
      S().entered_guest_lobby_at = now;
      S().guest_lobby_active_prev = true;
      S().guest_lobby_frames = 0;
      S().results_active_prev = false;
      S().host_lobby_active_prev = false;
      S().solo_prep_active_prev = false;

      if (S().mode == FlowMode::kReturnToLobby && !S().relaunch_after_lobby) {
        REXLOG_INFO("[stage_flow] Guest returned to Co-op Lobby cleanly (room intact)");
        ResetTransitionLocked(S());
      }
    }
    S().last_guest_lobby_tick = now;
    S().stage_is_solo = false;
    S().guest_lobby_frames++;

    if (S().mode != FlowMode::kIdle && S().relaunch_after_lobby && S().is_remote_guest_cmd) {
      S().passed_results_or_lobby = true;
      should_show_hud = true;
      const double in_lobby_sec =
          std::chrono::duration<double>(now - S().entered_guest_lobby_at).count();
      if (S().override_chapter_in_lobby && S().target_chapter >= 1 && S().target_chapter <= 11 &&
          S().guest_lobby_frames >= 2) {
        // Boss Rush: the host rewrote chapter/difficulty in its own memory only; match it here.
        apply_rush_ch = S().target_chapter;
        apply_rush_hard = S().target_is_hard;
      }
      if (in_lobby_sec >= 15.0) {
        ResetTransitionLocked(S());
      } else if (S().guest_lobby_frames >= 10 && modal_state == 0u) {
        if (is_ready == 0u && S().guest_auto_readied_seq != S().seq_id) {
          // Auto-ready ONCE per seq_id (if guest manually presses B to un-ready, we respect it!).
          // One press per 0.5 s and at most 4, so a press the lobby ignores never turns into A
          // being held down every frame.
          const double since_try =
              (S().guest_ready_last_try == Clock::time_point{})
                  ? 999.0
                  : std::chrono::duration<double>(now - S().guest_ready_last_try).count();
          if (S().guest_ready_tries < 4 && since_try >= 0.5) {
            synth_ready_a = true;
            S().guest_ready_tries++;
            S().guest_ready_last_try = now;
          } else if (S().guest_ready_tries >= 4) {
            S().guest_auto_readied_seq = S().seq_id;  // stop trying; the player can ready manually
            log_ready_giveup = true;
          }
        } else if (is_ready != 0u) {
          const double since_ack =
              (S().last_guest_ack_sent == Clock::time_point{})
                  ? 999.0
                  : std::chrono::duration<double>(now - S().last_guest_ack_sent).count();
          if (since_ack >= 0.22) {
            S().last_guest_ack_sent = now;
            ack_host_vip = S().last_recv_host_vip;
            ack_pkt.magic = kPktMagic;
            ack_pkt.version = kPktVersion;
            ack_pkt.type = static_cast<uint8_t>(kPktGuestLobbyReadyAck);
            ack_pkt.seq_id = S().seq_id;
            ack_pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
            send_ack = true;
          }
        }
      }
    }
  }

  if (should_show_hud) EnsureHudVisible();
  if (log_ready_giveup) {
    REXLOG_WARN("[stage_flow] Guest auto-ready did not register after 4 presses; press A to ready");
    harmony::notice::Post("Auto-ready didn't take. Press A to ready up.", 5.0);
  }
  if (apply_rush_ch >= 1 && apply_rush_ch <= 11) {
    const uint32_t lobby_net = ReadGuestU32(base, kSaveManagerAddr + 19228u);
    const PPCContext saved_ctx = ctx;
    ctx.r3.u64 = static_cast<uint64_t>(apply_rush_ch);
    __imp__sub_825926B0(ctx, base);
    const int32_t sidx = ctx.r3.s32;
    ctx = saved_ctx;
    if (sidx >= 0) {
      WriteGuestU8(base, kSaveManagerAddr + kSaveMgrStageIdxOff, static_cast<uint8_t>(sidx));
      WriteGuestU8(base, kSaveManagerAddr + 18196u, static_cast<uint8_t>(apply_rush_ch));
      WriteGuestU8(base, kSaveManagerAddr + kSaveMgrIsHardOff, apply_rush_hard ? 1u : 0u);
      if (IsValidGuestPtr(lobby_net)) {
        WriteGuestU32(base, lobby_net + 200u, static_cast<uint32_t>(sidx));
        WriteGuestU8(base, lobby_net + 2356u, static_cast<uint8_t>(apply_rush_ch));
        WriteGuestU8(base, lobby_net + 2353u, apply_rush_hard ? 2u : 1u);
      }
    }
  }
  if (send_ack) {
    if (ack_host_vip != 0u) {
      SendPacketTo(ack_host_vip, ack_pkt);
    } else {
      BroadcastPacket(ack_pkt);
    }
  }

  if (synth_ready_a) {
    WriteGuestU32(base, lobby + 92u, 1u);  // Cursor = 1 ("Ready")
  }

  {
    const harmony::lobby_countdown::LobbyStep countdown(ctx, base, lobby, 13);
    ScopedFakePressA fake_a(synth_ready_a);
    const harmony::prestige_rows::Step prestige(ctx, base, lobby, harmony::prestige_rows::kGuestLobby);
    if (!prestige.skip) __imp__sub_82405AD0(ctx, base);
  }

  // Only mark Guest Ready consumed once Page 13 actually flipped lobby+109 to 1.
  if (synth_ready_a && ReadGuestU8(base, lobby + 109u) != 0u) {
    std::lock_guard lock(S().mutex);
    S().guest_auto_readied_seq = S().seq_id;
  }
}

// Hook 8: sub_8243CE40(SoloPrep*) -> Page 40 Solo Chapter Prep Menu Update.
REX_HOOK_RAW(sub_8243CE40) {
  using namespace harmony::stage_flow;
  using namespace harmony::stage_flow::detail;
  const uint32_t prep = ctx.r3.u32;
  if (!IsValidGuestPtr(prep)) {
    __imp__sub_8243CE40(ctx, base);
    return;
  }
  harmony::practice::OnMenus(base);
  harmony::extras::OnSellMenuTick(ctx, base, 40);
  if (ReadGuestU8(base, prep + 86u) == 0u) harmony::menu_tiers::OnPrepTick(ctx, base, prep, 40);

  const auto now = Clock::now();
  const uint8_t exiting = ReadGuestU8(base, prep + 86u);
  bool synth_start_a = false;
  bool should_show_hud = false;
  int apply_solo_rush_ch = 0;
  bool apply_solo_rush_hard = false;

  {
    std::lock_guard lock(S().mutex);
    const bool fresh_entry =
        !S().solo_prep_active_prev || !IsFresh(S().last_solo_prep_tick, now);
    if (fresh_entry) {
      if (harmony::testbot::Active()) REXLOG_INFO("[test] prep screen 40 entered");
      S().entered_solo_prep_at = now;
      S().solo_prep_active_prev = true;
      S().solo_prep_frames = 0;
      S().solo_prep_started = false;
      S().results_active_prev = false;
      S().host_lobby_active_prev = false;
      S().guest_lobby_active_prev = false;

      if (S().mode == FlowMode::kReturnToLobby && !S().relaunch_after_lobby) {
        REXLOG_INFO("[stage_flow] Returned to Solo Chapter Select cleanly");
        ResetTransitionLocked(S());
      }
    }
    S().last_solo_prep_tick = now;
    S().stage_is_solo = true;
    S().solo_prep_frames++;

    if (S().mode != FlowMode::kIdle && S().relaunch_after_lobby) {
      S().passed_results_or_lobby = true;
      should_show_hud = true;
      if (S().override_chapter_in_lobby && S().target_chapter >= 1 && S().target_chapter <= 11 &&
          S().solo_prep_frames >= 2 && !S().solo_prep_started) {
        apply_solo_rush_ch = S().target_chapter;
        apply_solo_rush_hard = S().target_is_hard;
      }
      const double elapsed =
          std::chrono::duration<double>(now - S().entered_solo_prep_at).count();
      if (exiting != 0u) {
        S().solo_prep_started = true;
      } else if (elapsed >= 6.0) {
        ResetTransitionLocked(S());
      } else if (S().solo_prep_frames >= 8 && !S().solo_prep_started) {
        synth_start_a = true;
      }
    }
  }

  if (should_show_hud) EnsureHudVisible();

  if (apply_solo_rush_ch >= 1 && apply_solo_rush_ch <= 11) {
    const PPCContext saved_ctx = ctx;
    ctx.r3.u64 = static_cast<uint64_t>(apply_solo_rush_ch);
    __imp__sub_825926B0(ctx, base);
    const int32_t sidx = ctx.r3.s32;
    ctx = saved_ctx;
    if (sidx >= 0) {
      WriteGuestU8(base, kSaveManagerAddr + kSaveMgrStageIdxOff, static_cast<uint8_t>(sidx));
      WriteGuestU8(base, kSaveManagerAddr + 18196u, static_cast<uint8_t>(apply_solo_rush_ch));
      WriteGuestU8(base, kSaveManagerAddr + kSaveMgrIsHardOff, apply_solo_rush_hard ? 1u : 0u);
    }
  }

  if (synth_start_a) {
    WriteGuestU32(base, prep + 80u, 4u);  // Cursor = 4 ("Start Game")
  }

  {
    ScopedFakePressA fake_a(synth_start_a);
    __imp__sub_8243CE40(ctx, base);
  }
  if (exiting == 0u && LeavesForStage(base, prep + 86u, prep + 88u)) {
    harmony::menu_modes::OnStart(ctx, base, 40, !synth_start_a);
  }

  // Only mark Solo Start consumed once Page 40 actually entered its exiting transition.
  if (synth_start_a && ReadGuestU8(base, prep + 86u) != 0u) {
    std::lock_guard lock(S().mutex);
    S().solo_prep_started = true;
  }
}

// Hook 9: sub_8243DEE8(MainMenu*) -> Page 39 Main Menu Update (safety reset!).
REX_HOOK_RAW(sub_8243DEE8) {
  {
    using namespace harmony::stage_flow::detail;
    std::lock_guard lock(S().mutex);
    S().last_main_menu_tick = Clock::now();
    if (S().mode != FlowMode::kIdle) {
      REXLOG_INFO("[stage_flow] Entered Main Menu; clearing pending stage flow transition");
      ResetTransitionLocked(S());
    }
  }
  harmony::practice::OnMenus(base);
  harmony::menu_modes::OnMainMenu();
  const harmony::prestige_rows::Step prestige(ctx, base, ctx.r3.u32, harmony::prestige_rows::kMainMenu);
  if (prestige.skip || harmony::menu_pages::OnMainMenu(ctx, base)) return;
  __imp__sub_8243DEE8(ctx, base);
}
