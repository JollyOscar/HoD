// harmonyrecomp - Stage results card + run stats log (see run_stats.h).

#include "generated/default/harmonyrecomp_init.h"

#include "run_stats.h"
#include "ui_layout.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/windowed_app_context.h>

#include "achievements.h"
#include "damage_meter.h"
#include "extras_packet.h"
#include "guest_mem.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "practice.h"
#include "prestige.h"
#include "stage_flow.h"
#include "testbot.h"

namespace harmony::run_stats {
namespace {

using Clock = std::chrono::steady_clock;

// ---- Guest layout (TU2 2.04) ------------------------------------------------------
constexpr uint32_t kSaveManagerAddr = 0x82933588u;
constexpr uint32_t kSaveCharIdOff = 4033u;       // u8, 1..11: the local player's character
constexpr uint32_t kPlayerOpdCurOff = 44u;       // game_player: current OPD
constexpr uint32_t kPlayerOpdSkeletonOff = 52u;  // game_player: Skeleton OPD (equal = dead)
constexpr uint32_t kPlayerDllOff = 2340u;        // game_player: character object (per-character dll)
constexpr uint32_t kPlayerItemSlotsOff = 2504u;  // game_player: equipped slots object
constexpr uint32_t kSlotConsumableGidOff = 56u;  // slots object: slot 14 (consumable) global id
constexpr uint32_t kSlotConsumableCountOff = 76u;  // slots object: consumables left this stage
constexpr uint32_t kGetHpVtableOff = 660u;       // character object: float GetHP()

constexpr int kMaxPlayers = 6;  // HoD rooms hold up to 6 players

constexpr const char* kCharNames[] = {
    "?",          "Soma Cruz", "Alucard",   "Jonathan Morris", "Julius Belmont", "Richter Belmont",
    "Shanoa",     "Charlotte Aulin", "Yoko Belnades", "Maria Renard", "Simon Belmont", "Getsu Fuma",
    "Sorin Valcrest", "Rafe Harrow",
};
constexpr int kLastCharId = static_cast<int>(std::size(kCharNames)) - 1;
constexpr const char* kStageNames[12] = {
    "Unknown",          "Ch. 1 - Gergoth",      "Ch. 2 - Puppet Master", "Ch. 3 - Menace",
    "Ch. 4 - Brauner",  "Ch. 5 - Death",        "Ch. 6 - Dracula",       "Ch. 7 - Astarte",
    "Ch. 8 - Legion",   "Ch. 9 - Beelzebub",    "Ch. 10 - R. The Count", "Ch. 11 - Ryukotsuki",
};
constexpr const char* kTierNames[4] = {"Normal", "Hard", "Hard+", "Legend"};
constexpr const char* kResultNames[4] = {"?", "clear", "fail", "abort"};

// ---- Wire format (extras sideband, type 8; type 7 is the damage meter) -----------------
constexpr uint8_t kStatsWireVer = 1u;

#pragma pack(push, 1)
struct RunStatsPacket {
  uint32_t magic;    // extras sideband header
  uint8_t version;
  uint8_t type;
  uint8_t stats_ver;
  uint8_t chapter;   // 1..11, 0 = survival / unknown
  uint8_t tier_mode; // 0 Normal, 1 Hard, 2 Hard+, 3 Legend
  uint8_t result;    // 0 boss down (stage still running), 1 clear, 2 fail, 3 abort
  uint8_t char_id;   // 1..11
  uint8_t flags;     // bit 0: boss fight seen, bit 1: solo
  uint16_t deaths;
  uint16_t heals;
  uint32_t damage_taken;
  uint32_t clear_ms;
  uint32_t boss_ms;
  uint32_t stage_nonce;  // the sender's stage counter (resends carry the same one)
  char player_name[28];
  uint64_t session_id;   // the sender's XSession: packets from another party are dropped
  // The sender's own damage dealt (damage meter), so the log never waits on the type-7 packets.
  float dealt_boss;
  float dealt_total;
  uint16_t kills;
  uint8_t dealt_known;   // 0 = the sender's meter was off
  uint8_t pad;
};
#pragma pack(pop)
static_assert(sizeof(RunStatsPacket) == 80, "RunStatsPacket wire layout mismatch");

struct PlayerStats {
  uint32_t vip = 0;  // 0 = this client
  bool local = false;
  std::string name;
  int char_id = 0;
  int deaths = 0;
  uint32_t damage = 0;
  int heals = 0;
  uint32_t clear_ms = 0;
  uint32_t boss_ms = 0;
  bool boss_seen = false;
  int result = 0;  // 0 = a boss-down snapshot, the stage was still running
  // Damage dealt (damage meter), filled for the log and the card.
  bool dealt_known = false;
  float boss_damage = 0.0f, total_damage = 0.0f;
  int kills = 0;
};

struct StageRecord {
  bool valid = false;  // a stage started (and the record belongs to it)
  bool ended = false;
  bool finalized = false;  // the TSV line is written
  int chapter = 0;
  bool is_hard = false;
  bool solo = true;
  bool survival = false;
  int tier_mode = 0;
  int result = 0;
  uint32_t clear_ms = 0;
  uint32_t boss_ms = 0;
  uint32_t fight_ms = 0;  // damage meter: first boss hit -> boss down (0 = not measured)
  bool boss_seen = false;
  int expected = 1;
  std::string date;
  Clock::time_point ended_at{};
  std::vector<PlayerStats> players;  // local first once the stage ended
};

struct State {
  std::mutex mutex;
  std::filesystem::path tsv_path;

  // The running stage (local measurements).
  bool active = false;
  Clock::time_point stage_start{};
  Clock::time_point boss_end{};
  int deaths = 0;
  double damage = 0.0;
  int heals = 0;
  int char_id = 0;
  bool was_skeleton = false;
  uint32_t stage_nonce = 0;
  std::unordered_map<uint32_t, uint32_t> peer_nonce;  // newest stage nonce seen per peer
  // Lowest nonce accepted per peer for the running record: set past the peer's last attempt at
  // every stage start, so a late resend of a same-chapter attempt can't land in the new record.
  std::unordered_map<uint32_t, uint32_t> peer_nonce_floor;

  StageRecord rec;  // the running stage, then the last ended one

  // Resends of our own packet (UDP may drop one).
  RunStatsPacket last_pkt{};
  int resends_left = 0;
  Clock::time_point next_resend{};

  // Card visibility.
  Clock::time_point card_until{};
  Clock::time_point manual_until{};
  bool card_seen_results = false;
};

State& S() {
  static State s;
  return s;
}

// Read without the mutex by the per-call ModifyHP hook.
std::atomic<bool> g_active{false};
std::atomic<uint32_t> g_local_player{0};

// Sorin's method table is the mod's own copy and lies low in guest memory (seen at 0x3011E010).
using harmony::guest::IsGuestPtr;

uint32_t LoadU32(uint32_t addr) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem || !IsGuestPtr(addr)) return 0u;
  const auto* p = mem->TranslateVirtual<const uint8_t*>(addr);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

uint8_t LoadU8(uint32_t addr) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return 0u;
  const auto* p = mem->TranslateVirtual<const uint8_t*>(addr);
  return p ? *p : 0u;
}

int ReadLocalCharId() {
  const int cid = LoadU8(kSaveManagerAddr + kSaveCharIdOff);
  return (cid >= 1 && cid <= kLastCharId) ? cid : 0;
}

std::string LocalName() {
  std::string tag = harmony::netplay::Gamertag();
  return tag.empty() ? std::string("You") : tag;
}

std::string Clean(std::string s) {
  for (char& c : s) {
    if (c == '\t' || c == '\n' || c == '\r' || c == ';') c = ' ';
  }
  return s;
}

uint32_t MsBetween(Clock::time_point a, Clock::time_point b) {
  if (a == Clock::time_point{} || b <= a) return 0u;
  return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count());
}

std::string FormatTime(uint32_t ms) {
  if (ms == 0u) return "-";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%u:%02u.%u", ms / 60000u, (ms / 1000u) % 60u, (ms % 1000u) / 100u);
  return buf;
}

std::string Seconds(uint32_t ms) {
  if (ms == 0u) return "";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.1f", ms / 1000.0);
  return buf;
}

std::string LocalDate() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  localtime_s(&tm, &t);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
  return buf;
}

const char* CharName(int cid) { return (cid >= 1 && cid <= kLastCharId) ? kCharNames[cid] : "?"; }

std::string StageLabel(const StageRecord& r) {
  if (r.survival) return "Survival";
  return (r.chapter >= 1 && r.chapter <= 11) ? kStageNames[r.chapter] : "Unknown";
}

std::string DescribePlayer(const PlayerStats& p) {
  std::string out = fmt::format("{}: char={} deaths={} damage={} heals={} clear={} boss={}", p.name,
                                CharName(p.char_id), p.deaths, p.damage, p.heals, Seconds(p.clear_ms),
                                p.boss_seen ? Seconds(p.boss_ms) : "-");
  if (p.dealt_known) {
    out += fmt::format(" dealt_boss={:.0f} dealt_total={:.0f} kills={}", p.boss_damage, p.total_damage, p.kills);
  }
  return out;
}

// Damage dealt per player: the local meter for this client; for a teammate the totals its own
// run stats packet carried, else the meter's latest type-7 totals for that address.
void FillDealt(PlayerStats& p) {
  if (!p.local && p.dealt_known) return;  // from the teammate's packet
  harmony::damage_meter::DealtTotals d;
  p.dealt_known = harmony::damage_meter::LookupDealt(p.local ? 0u : p.vip, &d);
  if (!p.dealt_known) return;
  p.boss_damage = d.boss_damage;
  p.total_damage = d.total_damage;
  p.kills = d.kills;
}

// Players whose final (stage ended) numbers are in.
int FinalCount(const StageRecord& r) {
  int n = 0;
  for (const auto& p : r.players) n += (p.local || p.result != 0) ? 1 : 0;
  return n;
}

// Appends the stage line to the TSV and logs the party (once per stage).
void FinalizeLocked(State& s) {
  auto& r = s.rec;
  if (!r.valid || !r.ended || r.finalized) return;
  r.finalized = true;
  for (auto& p : r.players) FillDealt(p);
  if (r.fight_ms == 0) r.fight_ms = harmony::damage_meter::FightMs();
  std::sort(r.players.begin() + (r.players.empty() ? 0 : 1), r.players.end(),
            [](const PlayerStats& a, const PlayerStats& b) { return a.name < b.name; });

  std::string party;
  for (const auto& p : r.players) {
    if (!party.empty()) party += " ; ";
    party += DescribePlayer(p);
  }
  REXLOG_INFO("[run_stats] Party stats: {} {} {} {} | {}/{} players | {}", StageLabel(r),
              kTierNames[std::clamp(r.tier_mode, 0, 3)], r.solo ? "solo" : "co-op",
              kResultNames[std::clamp(r.result, 0, 3)], r.players.size(), r.expected, party);

  if (s.tsv_path.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(s.tsv_path.parent_path(), ec);
  const bool fresh = !std::filesystem::exists(s.tsv_path, ec) ||
                     std::filesystem::file_size(s.tsv_path, ec) == 0;
  std::ofstream out(s.tsv_path, std::ios::app | std::ios::binary);
  if (!out) {
    REXLOG_WARN("[run_stats] Cannot write {}", s.tsv_path.string());
    return;
  }
  if (fresh) {
    out << "date\tmod_version\tchapter\tstage\tdifficulty\ttier\tmode\tresult\tclear_s\tboss_s\tplayers";
    for (int i = 1; i <= kMaxPlayers; ++i) {
      out << "\tp" << i << "_name\tp" << i << "_character\tp" << i << "_deaths\tp" << i
          << "_damage_taken\tp" << i << "_heals\tp" << i << "_boss_damage\tp" << i << "_total_damage\tp" << i
          << "_kills";
    }
    out << "\n";
  }
  out << r.date << '\t' << harmony::mod_tiers::ModVersion() << '\t'
      << (r.survival ? 0 : r.chapter) << '\t' << StageLabel(r) << '\t'
      << (r.is_hard ? "Hard" : "Normal") << '\t' << kTierNames[std::clamp(r.tier_mode, 0, 3)]
      << '\t' << (r.solo ? "solo" : "co-op") << '\t' << kResultNames[std::clamp(r.result, 0, 3)]
      << '\t' << Seconds(r.clear_ms) << '\t' << (r.boss_seen ? Seconds(r.boss_ms) : "") << '\t'
      << r.players.size();
  for (int i = 0; i < kMaxPlayers; ++i) {
    if (i < static_cast<int>(r.players.size())) {
      const auto& p = r.players[i];
      out << '\t' << Clean(p.name) << '\t' << CharName(p.char_id) << '\t' << p.deaths << '\t'
          << p.damage << '\t' << p.heals;
      if (p.dealt_known) {
        out << '\t' << std::lround(p.boss_damage) << '\t' << std::lround(p.total_damage) << '\t' << p.kills;
      } else {
        out << "\t\t\t";
      }
    } else {
      out << "\t\t\t\t\t\t\t\t";
    }
  }
  out << "\n";
  REXLOG_INFO("[run_stats] Logged the stage to {}", s.tsv_path.string());
}

void SendPacket(const RunStatsPacket& pkt) {
  if (!harmony::netplay::online::Connected()) return;
  harmony::extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

// The local player's numbers so far (or at the stage end).
PlayerStats LocalRowLocked(const State& s, Clock::time_point now) {
  PlayerStats me;
  me.local = true;
  me.name = LocalName();
  me.char_id = s.char_id;
  me.deaths = s.deaths;
  me.damage = static_cast<uint32_t>(std::lround(std::max(0.0, s.damage)));
  me.heals = s.heals;
  me.clear_ms = MsBetween(s.stage_start, now);
  // Boss fight: the damage meter's first boss hit (by anyone) -> boss down. The boss BGM slot was
  // tried first, but it reads as live from the stage start, so it timed the whole stage.
  me.boss_ms = harmony::damage_meter::FightMs();
  me.boss_seen = me.boss_ms > 0;
  return me;
}

RunStatsPacket BuildPacketLocked(const State& s, const PlayerStats& me, int result) {
  const auto& r = s.rec;
  RunStatsPacket pkt{};
  harmony::extras_packet::Stamp(pkt, harmony::extras_packet::kPktRunStats);
  pkt.stats_ver = kStatsWireVer;
  pkt.chapter = static_cast<uint8_t>(r.survival ? 0 : std::clamp(r.chapter, 0, 11));
  pkt.tier_mode = static_cast<uint8_t>(r.tier_mode);
  pkt.result = static_cast<uint8_t>(result);
  pkt.char_id = static_cast<uint8_t>(me.char_id);
  pkt.flags = static_cast<uint8_t>((me.boss_seen ? 1u : 0u) | (r.solo ? 2u : 0u));
  pkt.deaths = static_cast<uint16_t>(std::clamp(me.deaths, 0, 65535));
  pkt.heals = static_cast<uint16_t>(std::clamp(me.heals, 0, 65535));
  pkt.damage_taken = me.damage;
  pkt.clear_ms = me.clear_ms;
  pkt.boss_ms = me.boss_ms;
  pkt.stage_nonce = s.stage_nonce;
  std::snprintf(pkt.player_name, sizeof(pkt.player_name), "%s", me.name.c_str());
  pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
  harmony::damage_meter::DealtTotals d;
  if (harmony::damage_meter::LookupDealt(0u, &d)) {
    pkt.dealt_known = 1u;
    pkt.dealt_boss = d.boss_damage;
    pkt.dealt_total = d.total_damage;
    pkt.kills = static_cast<uint16_t>(std::clamp(d.kills, 0, 65535));
  }
  return pkt;
}

// ---- Results card (non-interactive overlay, never takes focus) ----------------------

struct CardSnapshot {
  bool show = false;
  StageRecord rec;
};

CardSnapshot CaptureCard() {
  CardSnapshot c;
  const auto now = Clock::now();
  std::lock_guard lock(S().mutex);
  auto& s = S();
  if (!s.rec.valid || !s.rec.ended) return c;
  const bool manual = now < s.manual_until;
  if (!manual) {
    // On its own only when no MVP card covered the stage: a wipe or time-out, or a clear where the
    // damage meter never saw the boss go down. Same F6 toggle as the MVP card.
    if (!harmony::damage_meter::CardEnabled() || s.rec.result == 3) return c;
    if (s.rec.result == 1 && harmony::damage_meter::BossDownSeen()) return c;
    // Up from the stage end until the results screen is left (at least 20 s, at most 3 min).
    const bool results = harmony::stage_flow::IsOnResultsScreen();
    if (results) {
      s.card_seen_results = true;
      s.card_until = std::max(s.card_until, now + std::chrono::seconds(2));
    }
    if (now >= s.card_until) return c;
  }
  c.show = true;
  c.rec = s.rec;
  return c;
}

CardSnapshot CaptureCardWithDealt() {
  CardSnapshot c = CaptureCard();
  if (!c.show) return c;
  for (auto& p : c.rec.players) FillDealt(p);
  if (c.rec.fight_ms == 0) c.rec.fight_ms = harmony::damage_meter::FightMs();
  return c;
}

class ResultsCardDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit ResultsCardDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override {
    const CardSnapshot c = CaptureCardWithDealt();
    if (!c.show) return;
    const auto& r = c.rec;

    // Left side, vertically centred: clear of the FPS counter (top-left), the tier badge and loot
    // feed (top-right), notices (bottom-centre) and the game's own results table (centre).
    ImGui::SetNextWindowBgAlpha(0.86f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 9.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    const ImVec4 accent = r.result == 1 ? ImVec4(0.98f, 0.82f, 0.36f, 1.0f)
                                        : ImVec4(0.95f, 0.45f, 0.40f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(accent.x, accent.y, accent.z, 0.85f));
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (harmony::ui_layout::Begin("##hrmod_results_card",
                                  ImVec2(14.0f, io.DisplaySize.y * 0.42f), ImVec2(0.0f, 0.5f), kFlags)) {
      ImGui::TextColored(accent, "STAGE RESULTS  %s",
                         r.result == 1 ? "CLEAR" : (r.result == 3 ? "ENDED" : "FAILED"));
      ImGui::SameLine(0.0f, 10.0f);
      ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 1.0f), "%s  |  %s", StageLabel(r).c_str(),
                         kTierNames[std::clamp(r.tier_mode, 0, 3)]);
      // Boss fight: the damage meter's first boss hit -> boss down.
      const uint32_t fight = r.fight_ms ? r.fight_ms : (r.boss_seen ? r.boss_ms : 0u);
      ImGui::TextColored(ImVec4(0.70f, 0.92f, 1.0f, 1.0f), "%s time %s    Boss fight %s",
                         r.result == 1 ? "Clear" : "Stage", FormatTime(r.clear_ms).c_str(),
                         fight ? FormatTime(fight).c_str() : "-");
      ImGui::Separator();
      constexpr ImGuiTableFlags kTable = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg;
      bool any_dealt = false;
      for (const auto& p : r.players) any_dealt = any_dealt || p.dealt_known;
      if (ImGui::BeginTable("##hrmod_results_rows", any_dealt ? 8 : 5, kTable)) {
        ImGui::TableSetupColumn("Player");
        ImGui::TableSetupColumn("Character");
        if (any_dealt) {
          ImGui::TableSetupColumn("Boss dmg");
          ImGui::TableSetupColumn("Total dmg");
          ImGui::TableSetupColumn("Kills");
        }
        ImGui::TableSetupColumn("Deaths");
        ImGui::TableSetupColumn("Damage taken");
        ImGui::TableSetupColumn("Heals used");
        ImGui::TableHeadersRow();
        for (const auto& p : r.players) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::TextColored(p.local ? ImVec4(0.65f, 0.96f, 0.65f, 1.0f)
                                     : ImVec4(0.60f, 0.88f, 1.0f, 1.0f),
                             "%s", p.name.c_str());
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(CharName(p.char_id));
          if (any_dealt) {
            ImGui::TableNextColumn();
            if (p.dealt_known) ImGui::Text("%.0f", p.boss_damage); else ImGui::TextDisabled("-");
            ImGui::TableNextColumn();
            if (p.dealt_known) ImGui::Text("%.0f", p.total_damage); else ImGui::TextDisabled("-");
            ImGui::TableNextColumn();
            if (p.dealt_known) ImGui::Text("%d", p.kills); else ImGui::TextDisabled("-");
          }
          ImGui::TableNextColumn();
          if (p.deaths > 0) {
            ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.50f, 1.0f), "%d", p.deaths);
          } else {
            ImGui::TextUnformatted("0");
          }
          ImGui::TableNextColumn();
          ImGui::Text("%u", p.damage);
          ImGui::TableNextColumn();
          ImGui::Text("%d", p.heals);
        }
        ImGui::EndTable();
      }
      const int missing = r.expected - FinalCount(r);
      if (missing > 0 && !r.finalized) {
        ImGui::TextDisabled("Waiting for %d teammate(s)...", missing);
      } else if (missing > 0) {
        ImGui::TextDisabled("%d teammate(s) sent no stats (older mod version?)", missing);
      }
      ImGui::TextDisabled("Logged to hrmod/run_stats.tsv  |  hide: F6 > HUD");
    }
    ImGui::End();
    ImGui::PopStyleColor(1);
    ImGui::PopStyleVar(3);
  }
};

std::mutex g_ui_mutex;
ResultsCardDialog* g_card = nullptr;

}  // namespace

// ---- Public API -----------------------------------------------------------------------

const char* CharacterName(int id) { return CharName(id); }

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(S().mutex);
  S().tsv_path = user_data_root / "hrmod" / "run_stats.tsv";
  REXLOG_INFO("[run_stats] Stage log {}", S().tsv_path.string());
}

void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* /*app_context*/) {
  std::lock_guard lock(g_ui_mutex);
  if (drawer && !g_card) g_card = new ResultsCardDialog(drawer);
}

void Shutdown() {
  {
    std::lock_guard lock(S().mutex);
    FinalizeLocked(S());
  }
  ResultsCardDialog* card = nullptr;
  {
    std::lock_guard lock(g_ui_mutex);
    card = g_card;
    g_card = nullptr;
  }
  delete card;
}

void OnStageStarted(int chapter, bool is_hard, bool is_solo, bool is_survival) {
  if (harmony::practice::Active()) return;  // no line in the log, no card, no achievements
  const int hard_level = harmony::mod_tiers::ActiveHardTierLevel();  // 0 Hard, 1 Hard+, 2 Legend
  const int cid = ReadLocalCharId();
  harmony::prestige::OnStageStarted();
  harmony::achievements::OnStageStarted(is_hard ? 1 + std::clamp(hard_level, 0, 2) : 0);
  std::lock_guard lock(S().mutex);
  auto& s = S();
  FinalizeLocked(s);  // the previous stage's line, if its teammates never answered
  const auto now = Clock::now();
  s.active = true;
  s.stage_start = now;
  s.boss_end = {};
  s.deaths = 0;
  s.damage = 0.0;
  s.heals = 0;
  s.char_id = cid;
  s.was_skeleton = false;
  ++s.stage_nonce;
  for (const auto& [vip, n] : s.peer_nonce) s.peer_nonce_floor[vip] = n + 1;
  s.resends_left = 0;
  s.card_until = {};
  s.manual_until = {};
  s.card_seen_results = false;
  s.rec = StageRecord{};
  s.rec.valid = true;
  s.rec.chapter = chapter;
  s.rec.is_hard = is_hard;
  s.rec.solo = is_solo;
  s.rec.survival = is_survival;
  s.rec.tier_mode = is_hard ? 1 + std::clamp(hard_level, 0, 2) : 0;
  g_active.store(true);
  REXLOG_INFO("[run_stats] Measuring Chapter {} {} ({}) as {}", chapter,
              kTierNames[s.rec.tier_mode], is_solo ? "solo" : "co-op", CharName(cid));
}

void OnStageEnded(int result) {
  RunStatsPacket pkt{};
  bool send = false;
  harmony::achievements::StageEnd end;
  {
    std::lock_guard lock(S().mutex);
    auto& s = S();
    if (!s.active) return;
    s.active = false;
    g_active.store(false);
    const auto now = Clock::now();
    auto& r = s.rec;
    r.ended = true;
    r.ended_at = now;
    r.result = result;
    r.date = LocalDate();
    r.clear_ms = MsBetween(s.stage_start, now);
    r.boss_ms = harmony::damage_meter::FightMs();
    r.boss_seen = r.boss_ms > 0;
    if (s.char_id == 0) s.char_id = ReadLocalCharId();

    PlayerStats me = LocalRowLocked(s, now);
    me.result = result;
    r.players.erase(std::remove_if(r.players.begin(), r.players.end(),
                                   [](const PlayerStats& p) { return p.local; }),
                    r.players.end());
    r.players.insert(r.players.begin(), me);

    int peers = 0;
    if (!r.solo && harmony::netplay::online::Connected()) {
      const uint32_t self = harmony::netplay::online::VirtualIp();
      for (const auto& p : harmony::netplay::online::Peers()) {
        if (p.vip != 0u && p.vip != self && p.reachable) ++peers;
      }
    }
    // The host knows its session's roster; a guest counts the room's reachable peers.
    const int members = harmony::netplay::sessions::HostedMemberCount();
    r.expected = std::min(kMaxPlayers, members > 0 ? members : 1 + peers);
    s.card_until = now + std::chrono::seconds(20);

    REXLOG_INFO("[run_stats] Stage stats (local): {} {} {} | {}", StageLabel(r),
                kTierNames[std::clamp(r.tier_mode, 0, 3)], kResultNames[std::clamp(result, 0, 3)],
                DescribePlayer(me));

    if (!r.solo) {
      pkt = BuildPacketLocked(s, me, result);
      s.last_pkt = pkt;
      s.resends_left = 2;
      s.next_resend = now + std::chrono::milliseconds(1500);
      send = true;
    }
    end = {r.survival ? 0 : r.chapter, r.tier_mode, me.char_id, me.deaths, me.heals, r.clear_ms, result == 1, result == 3};
    if (FinalCount(r) >= r.expected) FinalizeLocked(s);
  }
  if (send) SendPacket(pkt);
  harmony::achievements::OnStageEnded(end);
  harmony::prestige::OnStageEnded(end.chapter, end.cleared && end.tier == 3);
}

void OnBossDown() {
  RunStatsPacket pkt{};
  bool send = false;
  {
    std::lock_guard lock(S().mutex);
    auto& s = S();
    if (!s.active || s.boss_end != Clock::time_point{}) return;
    s.boss_end = Clock::now();
    const uint32_t fight = harmony::damage_meter::FightMs();
    REXLOG_INFO("[run_stats] Boss down {} s into the stage, fight {} s", Seconds(MsBetween(s.stage_start, s.boss_end)),
                fight ? Seconds(fight) : std::string("unknown (damage meter off)"));
    // The MVP card opens now: share the numbers so far so it can show the party's deaths, damage
    // taken and heals next to the damage dealt. The stage end sends the final numbers.
    if (!s.rec.solo) {
      if (s.char_id == 0) s.char_id = ReadLocalCharId();
      pkt = BuildPacketLocked(s, LocalRowLocked(s, s.boss_end), 0);
      // Resent like the final packet (UDP may drop one); OnStageEnded replaces it with the final.
      s.last_pkt = pkt;
      s.resends_left = 2;
      s.next_resend = s.boss_end + std::chrono::milliseconds(1500);
      send = true;
    }
  }
  if (send) SendPacket(pkt);
}

std::vector<PartyRow> PartySnapshot() {
  std::vector<PartyRow> out;
  std::lock_guard lock(S().mutex);
  auto& s = S();
  if (!s.rec.valid) return out;
  const auto now = Clock::now();
  const PlayerStats me = s.active ? LocalRowLocked(s, s.boss_end != Clock::time_point{} ? s.boss_end : now)
                                  : PlayerStats{};
  auto add = [&](const PlayerStats& p) {
    PartyRow row;
    row.vip = p.local ? 0u : p.vip;
    row.local = p.local;
    row.name = p.name;
    row.character = CharName(p.char_id);
    row.deaths = p.deaths;
    row.damage_taken = p.damage;
    row.heals = p.heals;
    row.stage_ms = p.clear_ms;
    row.dealt_known = p.dealt_known;
    row.boss_damage = p.boss_damage;
    row.total_damage = p.total_damage;
    row.kills = p.kills;
    out.push_back(std::move(row));
  };
  if (s.active) add(me);
  for (const auto& p : s.rec.players) {
    if (p.local && s.active) continue;
    add(p);
  }
  return out;
}

void Tick() {
  RunStatsPacket pkt{};
  bool send = false;
  {
    std::lock_guard lock(S().mutex);
    auto& s = S();
    const auto now = Clock::now();
    if (s.resends_left > 0 && now >= s.next_resend) {
      --s.resends_left;
      s.next_resend = now + std::chrono::milliseconds(2500);
      pkt = s.last_pkt;
      send = true;
    }
    auto& r = s.rec;
    if (r.valid && r.ended && !r.finalized && now - r.ended_at >= std::chrono::seconds(12)) {
      FinalizeLocked(s);
    }
  }
  if (send) SendPacket(pkt);
}

void OnLocalPlayerTick(uint32_t game_player) {
  if (!g_active.load(std::memory_order_relaxed) || !game_player) return;
  g_local_player.store(game_player, std::memory_order_relaxed);
  const uint32_t opd_cur = LoadU32(game_player + kPlayerOpdCurOff);
  const uint32_t opd_skl = LoadU32(game_player + kPlayerOpdSkeletonOff);
  const bool skeleton = opd_cur != 0u && opd_skl != 0u && opd_cur == opd_skl;
  std::lock_guard lock(S().mutex);
  auto& s = S();
  if (!s.active) return;
  if (skeleton && !s.was_skeleton) {
    ++s.deaths;
    REXLOG_INFO("[run_stats] Death {} this stage", s.deaths);
  }
  s.was_skeleton = skeleton;
  if (s.char_id == 0) s.char_id = ReadLocalCharId();
}

bool WantsHpChange(uint32_t game_player) {
  return game_player != 0u && g_active.load(std::memory_order_relaxed) &&
         g_local_player.load(std::memory_order_relaxed) == game_player;
}

float ReadPlayerHp(PPCContext& ctx, uint8_t* base, uint32_t game_player) {
  const uint32_t dll = LoadU32(game_player + kPlayerDllOff);
  const uint32_t vt = LoadU32(dll);
  const uint32_t fn = LoadU32(vt + kGetHpVtableOff);
  if (!IsGuestPtr(dll) || !IsGuestPtr(vt) || !IsGuestPtr(fn)) return -1.0f;
  const PPCContext saved = ctx;
  ctx.r3.u64 = dll;
  REX_CALL_INDIRECT_FUNC(fn);
  const double hp = ctx.f1.f64;
  ctx = saved;
  return (std::isfinite(hp) && hp >= 0.0 && hp < 1.0e6) ? static_cast<float>(hp) : -1.0f;
}

void OnHpChanged(float before, float after) {
  if (before < 0.0f || after < 0.0f) return;
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] run_stats hp {:.0f} -> {:.0f}", before, after);
  }
  if (after >= before) return;
  harmony::achievements::OnHurt();
  std::lock_guard lock(S().mutex);
  if (S().active) S().damage += static_cast<double>(before - after);
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(RunStatsPacket)) return;
  RunStatsPacket pkt{};
  std::memcpy(&pkt, data, sizeof(pkt));
  if (pkt.stats_ver != kStatsWireVer) return;
  pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
  std::lock_guard lock(S().mutex);
  auto& s = S();
  auto& r = s.rec;
  // A resend of the peer's previous stage (a quick-farm replay is the same chapter).
  // Another party (public room search reaches other hosts too), like damage_meter does.
  const uint64_t my_session = harmony::netplay::sessions::CurrentSessionId();
  if (my_session != 0u && pkt.session_id != 0u && pkt.session_id != my_session) return;
  auto& known_nonce = s.peer_nonce[from_vip];
  if (pkt.stage_nonce < known_nonce) return;
  if (auto f = s.peer_nonce_floor.find(from_vip); f != s.peer_nonce_floor.end() && pkt.stage_nonce < f->second) {
    known_nonce = std::max(known_nonce, pkt.stage_nonce);
    return;  // the attempt before this stage started
  }
  const bool new_attempt = pkt.stage_nonce > known_nonce;
  known_nonce = pkt.stage_nonce;
  const int want_ch = r.survival ? 0 : r.chapter;
  if (!r.valid || pkt.chapter != want_ch) {
    REXLOG_INFO("[run_stats] Ignored stats from {} (Chapter {}, this stage: {})", pkt.player_name,
                pkt.chapter, r.valid ? std::to_string(want_ch) : std::string("none"));
    return;
  }
  PlayerStats p;
  p.vip = from_vip;
  p.name = pkt.player_name[0] ? std::string(pkt.player_name) : std::string("Teammate");
  p.char_id = pkt.char_id;
  p.deaths = pkt.deaths;
  p.damage = pkt.damage_taken;
  p.heals = pkt.heals;
  p.clear_ms = pkt.clear_ms;
  p.boss_ms = pkt.boss_ms;
  p.boss_seen = (pkt.flags & 1u) != 0;
  p.result = std::min<int>(pkt.result, 3);
  if (pkt.dealt_known && std::isfinite(pkt.dealt_boss) && std::isfinite(pkt.dealt_total) && pkt.dealt_boss >= 0.0f &&
      pkt.dealt_total >= 0.0f && pkt.dealt_total < 1e8f) {
    p.dealt_known = true;
    p.boss_damage = pkt.dealt_boss;
    p.total_damage = pkt.dealt_total;
    p.kills = pkt.kills;
  }
  auto it = std::find_if(r.players.begin(), r.players.end(),
                         [&](const PlayerStats& e) { return !e.local && e.vip == from_vip; });
  // A boss-down snapshot never replaces the final numbers of the same attempt (UDP can reorder).
  if (it != r.players.end() && !new_attempt && p.result == 0 && it->result != 0) return;
  const bool newly_final = p.result != 0 && (it == r.players.end() || it->result == 0 || new_attempt);
  if (newly_final && r.finalized) {
    REXLOG_INFO("[run_stats] Late stats from {} (shown, not in the log): {}", p.name, DescribePlayer(p));
  }
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] run_stats received {} ({})", DescribePlayer(p), p.result == 0 ? "boss down" : "final");
  }
  if (it == r.players.end()) {
    r.players.push_back(std::move(p));
  } else {
    *it = std::move(p);
  }
  if (newly_final && r.ended && !r.finalized && FinalCount(r) >= r.expected) FinalizeLocked(s);
}

void DrawMenuSection() {
  if (!ImGui::CollapsingHeader("Stage Results & Run Log")) return;
  ImGui::Indent(6.0f);
  ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
  ImGui::TextDisabled(
      "When the boss goes down, the MVP card adds each player's deaths, damage taken and healing "
      "items used to the damage dealt. A stage that fails (wipe or time-out) gets a results card "
      "with the same numbers. Every client measures its own player and shares it with the party. "
      "Both cards follow the card setting in F6 > HUD. Display only: nothing "
      "changes in the game.");
  std::string tsv;
  bool have_last = false;
  {
    std::lock_guard lock(S().mutex);
    tsv = S().tsv_path.string();
    have_last = S().rec.valid && S().rec.ended;
  }
  ImGui::TextDisabled("Every stage is always logged to %s (one line per stage).", tsv.c_str());
  ImGui::PopTextWrapPos();
  if (!have_last) ImGui::BeginDisabled();
  if (ImGui::Button("Show the last stage's results (30 s)")) {
    std::lock_guard lock(S().mutex);
    S().manual_until = Clock::now() + std::chrono::seconds(30);
  }
  if (!have_last) ImGui::EndDisabled();
  ImGui::Unindent(6.0f);
}

}  // namespace harmony::run_stats

// ---- Hook: healing items --------------------------------------------------------------
//
// sub_8245B100(slots, global_item_id, from_slot) applies a consumable's effect. Using the
// equipped consumable (sub_82448F08) passes the player's slots object (game_player +2504); the
// item is spent there: the count at slots +76 (and the save's copy) goes down by one. Counting
// that drop for the local player's slots object gives the items used this stage.

extern "C" REX_FUNC(__imp__sub_8245B100);

REX_HOOK_RAW(sub_8245B100) {
  using namespace harmony::run_stats;
  const uint32_t slots = ctx.r3.u32;
  const uint32_t local = g_local_player.load(std::memory_order_relaxed);
  const bool track = g_active.load(std::memory_order_relaxed) && local != 0u && slots != 0u &&
                     LoadU32(local + kPlayerItemSlotsOff) == slots;
  const uint32_t gid = track ? LoadU32(slots + kSlotConsumableGidOff) : 0u;
  const uint32_t before = track ? LoadU32(slots + kSlotConsumableCountOff) : 0u;
  __imp__sub_8245B100(ctx, base);
  if (!track) return;
  const uint32_t after = LoadU32(slots + kSlotConsumableCountOff);
  if (before == 0u || before > 999u || after >= before) return;
  std::lock_guard lock(S().mutex);
  if (!S().active) return;
  S().heals += static_cast<int>(before - after);
  REXLOG_INFO("[run_stats] Healing item used (item {}, {} left); {} this stage", gid, after,
              S().heals);
}
