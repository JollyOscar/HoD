// Party damage meter + MVP card: see damage_meter.h.

#include "generated/default/harmonyrecomp_init.h"

#include "damage_meter.h"
#include "achievements.h"
#include "balance_probe.h"
#include "card_rewards.h"
#include "crits.h"
#include "crush_scale.h"
#include "curses.h"
#include "rival.h"
#include "rafe_cards.h"
#include "sorin_moves.h"
#include "ui_layout.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>

#include "extras_packet.h"
#include "mod_extras.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "practice.h"
#include "run_stats.h"
#include "stage_flow.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_82246DF0);  // enemy hit handler (generic)
extern "C" REX_FUNC(__imp__sub_8229CEB8);  // enemy hit handler
extern "C" REX_FUNC(__imp__sub_822BB528);  // enemy hit handler
extern "C" REX_FUNC(__imp__sub_824F97A8);  // enemy hit handler
extern "C" REX_FUNC(__imp__sub_8245F3C8);  // ScaleDefByAttacker(f1 DEF, r4 attack handle)
extern "C" REX_FUNC(__imp__sub_8245F478);  // ScaleDamageByAttacker(f1 damage, r4 attack handle)
extern "C" REX_FUNC(__imp__sub_8243F6D0);  // r3 = 1 in a session with more than one player

namespace harmony::damage_meter {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kWorldPtrAddr = 0x8291D9F0u;  // *(this): world; world+172 = handle table
constexpr uint32_t kPlayerListPtrAddr = 0x8291D968u;  // *(this)+20: the 6 player handles (sub_8245CD58)
constexpr uint32_t kPlayerIsLocal = 2352u;              // player: 1 = this machine's own

#pragma pack(push, 1)
struct DamageStatsPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chapter;
  uint8_t flags;  // bit 0 = final (boss down)
  float boss_damage;
  float total_damage;
  float boss_max_hp;
  uint16_t kills;
  uint16_t hits;
  uint32_t fight_ms;
  uint64_t session_id;  // the sender's XSession: packets from another party are dropped
  uint32_t epoch;       // the sender's stage attempt counter (bumps at every stage start)
  uint32_t seq;         // per sender, increasing: UDP can reorder, older totals are dropped
  char player_name[28];
};
#pragma pack(pop)
static_assert(sizeof(DamageStatsPacket) == 72, "extras packets are on the wire: their size must not change");

struct Stats {
  uint32_t vip = 0;  // the sender's sideband address (0 = this client)
  std::string name;
  float boss_damage = 0.0f;
  float total_damage = 0.0f;
  int kills = 0;
  int hits = 0;
  bool local = false;
  Clock::time_point seen{};
};

struct Attackers {
  uint32_t p0 = 0, p1 = 0;
};

// HP the local player's own hits took off one enemy that the update loop has not credited yet.
// Only the local player's hits are recorded, so HP lost to other players (or synced from the host)
// is never credited here, even when it lands in the same frame.
struct PendingHit {
  float amount = 0.0f;  // damage of the local hits (already halved for a dual crush)
  bool lethal = false;  // a local hit took the enemy to 0 inside its handler
  Clock::time_point at{};
};

// What this machine knows of one peer's packets (kept across stage starts).
struct PeerSeq {
  uint32_t epoch = 0, seq = 0;
  bool any = false;
  uint32_t stale_epoch = 0;  // right after our own stage start: the attempt that just ended
  bool stale_valid = false;
  Clock::time_point stale_until{};
};

struct State {
  std::mutex mutex;
  std::atomic<bool> card_enabled{true};
  std::atomic<bool> share_enabled{true};
  std::atomic<uint32_t> local_player{0};
  int chapter = 0;
  Stats mine;
  std::unordered_map<uint32_t, Stats> remote;  // by peer address (names can repeat)
  std::unordered_map<uint32_t, PeerSeq> peers;
  uint32_t epoch = 0, seq = 0;  // our own stage attempt counter and packet counter
  std::unordered_map<uint32_t, PendingHit> pending;  // enemy -> local hits not yet credited
  // enemy -> the lowest HP this machine has seen it at this stage. Only HP lost below that counts:
  // when HP goes back up (Gergoth's lock at 50%, a host HP sync landing over a local hit) and drops
  // again, the same HP was credited twice (bot logs 2026-12-21: Normal Gergoth 2033 HP, party 2316).
  std::unordered_map<uint32_t, float> low_hp;
  bool dirty = false;
  Clock::time_point last_send{};
  Clock::time_point first_boss_hit{};  // first boss HP drop by anyone
  float boss_drop_seen = 0.0f;          // boss HP lost to anyone, as this machine saw it
  // HP an enemy lost here that nobody was credited for yet: a partner's crush hit can arrive before
  // this machine has worked out the same hit (see RecordLocalHit).
  struct Loose {
    float amount = 0.0f;
    bool boss = false;
    Clock::time_point at{};
  };
  std::unordered_map<uint32_t, Loose> loose;
  // MVP card.
  bool boss_down = false;
  std::string boss_name;
  float boss_max_hp = 0.0f;
  uint32_t fight_ms = 0;
  Clock::time_point card_at{};
  Clock::time_point final_resend{};
  int final_resends = 0;
};

State& S() {
  static State s;
  return s;
}

// Game thread: the enemy whose hit handler is running.
thread_local uint32_t t_hit_enemy = 0;
// Set by the sub_8245F3C8 hook while that handler runs: 1 = the local player's attack, 2 = a dual crush with them.
thread_local int t_local_attack = 0;
thread_local float t_attack_dmg = 0.0f;  // sub_8245F478's result (the hit's final damage)
thread_local bool t_attack_is_player = false;  // the local player's object itself attacks, not a shot, weapon or crush
// HP the hit handlers nested inside the running one took off that same enemy (so it isn't counted twice).
thread_local float t_nested_hp = 0.0f;
thread_local float t_nested_acc = 0.0f;

uint32_t LoadU32(uint8_t* base, uint32_t addr) {
  if (addr < 0x40000000u || addr >= 0xA0000000u) return 0;
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}

// sub_8245CD58 / handle table: object for a world handle, or 0.
uint32_t ObjectForHandle(uint8_t* base, uint32_t handle) {
  if (handle == 0) return 0;
  const uint32_t world = LoadU32(base, kWorldPtrAddr);
  if (!world) return 0;
  const uint32_t table = LoadU32(base, world + 172u);
  if (!table) return 0;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  if (LoadU32(base, entry) != handle) return 0;
  return LoadU32(base, entry + 4u);
}

// sub_8245CD58: the player object for a handle, or 0 unless the handle is one of the 6 player slots.
uint32_t PlayerForHandle(uint8_t* base, uint32_t handle) {
  if (handle == 0) return 0;
  const uint32_t players = LoadU32(base, kPlayerListPtrAddr);
  if (!players) return 0;
  const uint32_t slots = LoadU32(base, players + 20u);
  bool found = false;
  for (uint32_t i = 0; i < 6 && !found; ++i) found = LoadU32(base, slots + 4u * i) == handle;
  return found ? ObjectForHandle(base, handle) : 0;
}

// sub_8245F328: the player(s) behind an attack handle. Flags at +8 (rlwinm in the original):
// 0x2 = the player itself, 0x20 = a shot/weapon (owner handle +164), 0x8 = dual crush (owners +164/+168).
Attackers ResolveAttack(uint8_t* base, uint32_t handle) {
  Attackers a;
  const uint32_t obj = ObjectForHandle(base, handle);
  if (!obj) return a;
  const uint32_t flags = LoadU32(base, obj + 8u);
  if (flags & 0x2u) {
    a.p0 = obj;  // the player itself
  } else if (flags & 0x20u) {
    a.p0 = PlayerForHandle(base, LoadU32(base, obj + 164u));  // a shot or weapon: its owner
  } else if (flags & 0x8u) {
    a.p0 = PlayerForHandle(base, LoadU32(base, obj + 164u));  // dual crush: both owners
    a.p1 = PlayerForHandle(base, LoadU32(base, obj + 168u));
  }
  return a;
}

std::string LocalName() {
  std::string n = harmony::netplay::Gamertag();
  return n.empty() ? std::string("You") : n;
}

void SendLocked(State& s, bool final_pkt) {
  if (!s.share_enabled.load(std::memory_order_relaxed)) return;
  if (!harmony::netplay::online::Connected()) return;
  DamageStatsPacket pkt{};
  harmony::extras_packet::Stamp(pkt, harmony::extras_packet::kPktDamageStats);
  pkt.chapter = static_cast<uint8_t>(std::clamp(s.chapter, 0, 255));
  pkt.flags = final_pkt ? 1u : 0u;
  pkt.boss_damage = s.mine.boss_damage;
  pkt.total_damage = s.mine.total_damage;
  pkt.boss_max_hp = s.boss_max_hp;
  pkt.kills = static_cast<uint16_t>(std::clamp(s.mine.kills, 0, 65535));
  pkt.hits = static_cast<uint16_t>(std::clamp(s.mine.hits, 0, 65535));
  pkt.fight_ms = s.fight_ms;
  pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
  pkt.epoch = s.epoch;
  pkt.seq = ++s.seq;
  const std::string n = LocalName();
  std::memcpy(pkt.player_name, n.data(), std::min(n.size(), sizeof(pkt.player_name) - 1));
  harmony::extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
  s.last_send = Clock::now();
  s.dirty = false;
}

// Each machine's copy of a boss only loses HP to its own player's hits until the game syncs it, so
// every hit is credited in full, also the part the boss never lost: hits into an HP lock (Gergoth
// stops at 50% until his floor-break fall; bot logs 2026-12-21: from 1411 the two players' hits
// came to 576 while the boss lost 395) and a killing blow's overkill. The party's sum is therefore
// held to the boss HP this machine saw go (low_hp rule): when the reported damage is more, every
// player's boss damage is scaled down by the same factor. Packets carry the raw numbers, so all
// machines scale from the same rows.
float BossScaleLocked(const State& s) {
  float sum = s.mine.boss_damage;
  const auto now = Clock::now();
  for (const auto& [vip, st] : s.remote) {
    if (now - st.seen > std::chrono::minutes(2)) continue;
    sum += st.boss_damage;
  }
  if (!(s.boss_drop_seen > 0.0f) || !(sum > s.boss_drop_seen)) return 1.0f;
  return s.boss_drop_seen / sum;
}

void ApplyBossScale(Stats& st, float k) {
  if (!(k < 1.0f)) return;
  const float cut = st.boss_damage * (1.0f - k);
  st.boss_damage -= cut;
  st.total_damage = std::max(0.0f, st.total_damage - cut);
}

std::vector<Stats> RowsLocked(State& s) {
  std::vector<Stats> rows;
  const float k = BossScaleLocked(s);
  Stats me = s.mine;
  me.name = LocalName();
  me.local = true;
  ApplyBossScale(me, k);
  rows.push_back(me);
  const auto now = Clock::now();
  for (const auto& [vip, st] : s.remote) {
    if (now - st.seen > std::chrono::minutes(2)) continue;
    rows.push_back(st);
    ApplyBossScale(rows.back(), k);
  }
  std::sort(rows.begin(), rows.end(), [](const Stats& a, const Stats& b) {
    if (a.boss_damage != b.boss_damage) return a.boss_damage > b.boss_damage;
    if (a.total_damage != b.total_damage) return a.total_damage > b.total_damage;
    return a.name < b.name;  // same order on every machine
  });
  return rows;
}

}  // namespace

bool CardEnabled() { return S().card_enabled.load(std::memory_order_relaxed); }
void SetCardEnabled(bool on) { S().card_enabled.store(on, std::memory_order_relaxed); }
bool ShareEnabled() { return S().share_enabled.load(std::memory_order_relaxed); }
void SetShareEnabled(bool on) { S().share_enabled.store(on, std::memory_order_relaxed); }

bool LookupDealt(uint32_t vip, DealtTotals* out) {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  const Stats* st = nullptr;
  if (vip == 0) {
    // Not measured while both the card and sharing are off (and no test driver).
    if (!(CardEnabled() || ShareEnabled() || harmony::testbot::Active())) return false;
    st = &s.mine;
  } else {
    auto it = s.remote.find(vip);
    if (it == s.remote.end()) return false;
    st = &it->second;
  }
  Stats scaled = *st;
  ApplyBossScale(scaled, BossScaleLocked(s));
  out->boss_damage = scaled.boss_damage;
  out->total_damage = scaled.total_damage;
  out->kills = st->kills;
  return true;
}

uint32_t FightMs() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return s.boss_down ? s.fight_ms : 0u;
}

bool BossDownSeen() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return s.boss_down;
}

bool Wanted() {
  return harmony::stage_flow::IsInStage() &&
         (CardEnabled() || ShareEnabled() || harmony::testbot::Active() || harmony::practice::Active() ||
          harmony::sorin_moves::WantsEnemies() || harmony::rafe_cards::Plays());
}

void SetLocalPlayer(uint32_t game_player) { S().local_player.store(game_player, std::memory_order_relaxed); }

void OnStageReset(int chapter) {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  s.chapter = chapter;
  s.mine = Stats{};
  s.remote.clear();
  ++s.epoch;
  // A packet of the attempt that just ended can still be on its way: drop it for a few seconds.
  const auto now = Clock::now();
  for (auto& [vip, ps] : s.peers) {
    if (!ps.any) continue;
    ps.stale_epoch = ps.epoch;
    ps.stale_valid = true;
    ps.stale_until = now + std::chrono::seconds(10);
  }
  s.pending.clear();
  s.loose.clear();
  s.low_hp.clear();
  s.dirty = false;
  s.first_boss_hit = {};
  s.boss_drop_seen = 0.0f;
  s.boss_down = false;
  s.boss_name.clear();
  s.boss_max_hp = 0.0f;
  s.fight_ms = 0;
  s.final_resends = 0;
}

void OnEnemyHp(uint32_t obj, float prev_hp, float hp, bool is_boss, float max_hp) {
  if (!(prev_hp - std::max(hp, 0.0f) > 0.0f)) return;
  auto& s = S();
  const uint32_t me = s.local_player.load(std::memory_order_relaxed);
  if (!me) return;
  std::lock_guard lock(s.mutex);
  if (s.boss_down) return;  // the card's numbers are final once the boss is down
  // Count only HP lost below the lowest point seen so far (see low_hp).
  if (s.low_hp.size() > 4096) s.low_hp.clear();
  auto low_it = s.low_hp.find(obj);
  // Back at full HP (a new enemy in a reused slot, the next boss form): its drops count from the top.
  const bool fresh = low_it == s.low_hp.end() || (max_hp > 0.0f && prev_hp >= max_hp - 0.5f);
  const float low = fresh ? prev_hp : std::min(low_it->second, prev_hp);
  const float drop = low - std::max(hp, 0.0f);
  s.low_hp[obj] = std::min(low, std::max(hp, 0.0f));
  if (!(drop > 0.0f) || drop > 1e6f) return;
  if (is_boss) {
    s.boss_drop_seen += drop;
    if (s.first_boss_hit == Clock::time_point{}) s.first_boss_hit = Clock::now();
  }
  const auto spare = [&](float amount) {
    if (!(amount > 0.0f) || !harmony::netplay::online::Connected()) return;
    if (s.loose.size() > 1024) s.loose.clear();
    auto& l = s.loose[obj];
    const auto now = Clock::now();
    if (now - l.at > std::chrono::seconds(1)) l.amount = 0.0f;
    l.amount += amount;
    l.boss = is_boss;
    l.at = now;
  };
  auto it = s.pending.find(obj);
  if (it == s.pending.end()) return spare(drop);
  PendingHit& ph = it->second;
  if (Clock::now() - ph.at > std::chrono::seconds(2)) {
    s.pending.erase(it);
    return spare(drop);
  }
  // Never more than this drop, never more than the local hits' own damage.
  const float share = std::min(drop, ph.amount);
  // The kill goes to whoever landed the lethal hit: ours if our handler saw HP reach 0, or if
  // our own damage covers the whole final drop.
  const bool kill = hp <= 0.0f && prev_hp > 0.0f && (ph.lethal || share >= drop - 0.5f);
  ph.amount -= share;
  if (ph.amount <= 0.01f || hp <= 0.0f) s.pending.erase(it);
  spare(drop - share);
  if (!(share > 0.0f)) return;
  s.mine.total_damage += share;
  ++s.mine.hits;
  if (is_boss) {
    s.mine.boss_damage += share;
    harmony::practice::OnBossDamage(share);
  }
  if (kill) ++s.mine.kills;
  s.dirty = true;
  if (harmony::testbot::Active() && is_boss) {
    REXLOG_INFO("[test] meter hit boss {:.0f} (total boss {:.0f})", share, s.mine.boss_damage);
  }
}

void OnBossDown(int chapter, const std::string& boss_name, float boss_max_hp) {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (s.boss_down) return;
  s.boss_down = true;
  s.chapter = chapter;
  s.boss_name = boss_name;
  s.boss_max_hp = boss_max_hp;
  const auto now = Clock::now();
  s.fight_ms = s.first_boss_hit == Clock::time_point{}
                   ? 0u
                   : static_cast<uint32_t>(
                         std::chrono::duration_cast<std::chrono::milliseconds>(now - s.first_boss_hit).count());
  s.card_at = now;
  s.final_resend = now;
  s.final_resends = 0;
  SendLocked(s, true);
  REXLOG_INFO("[mod] MVP card: {} down in {:.1f} s, my boss damage {:.0f}, total {:.0f}, kills {}", boss_name,
              s.fight_ms / 1000.0, s.mine.boss_damage, s.mine.total_damage, s.mine.kills);
}

void Tick() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  const auto now = Clock::now();
  if (s.boss_down) {
    // Re-send the final totals a few times so a late or lossy peer still fills its card.
    if (s.final_resends < 3 && now - s.final_resend > std::chrono::seconds(1)) {
      s.final_resend = now;
      ++s.final_resends;
      SendLocked(s, true);
    }
    return;
  }
  if (s.dirty && now - s.last_send > std::chrono::seconds(2)) SendLocked(s, false);
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(DamageStatsPacket)) return;
  DamageStatsPacket pkt{};
  std::memcpy(&pkt, data, sizeof(pkt));
  pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
  if (!std::isfinite(pkt.boss_damage) || !std::isfinite(pkt.total_damage) || pkt.boss_damage < 0.0f ||
      pkt.total_damage < 0.0f || pkt.boss_damage > 1e7f || pkt.total_damage > 1e8f) {
    return;
  }
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (pkt.chapter != s.chapter) return;  // another stage's leftovers
  // Another party (public room search reaches other hosts too), like stage_flow does.
  const uint64_t my_session = harmony::netplay::sessions::CurrentSessionId();
  if (my_session != 0u && pkt.session_id != 0u && pkt.session_id != my_session) return;
  auto& ps = s.peers[from_vip];
  const auto now = Clock::now();
  if (ps.stale_valid && now < ps.stale_until && pkt.epoch == ps.stale_epoch) return;  // last attempt
  if (ps.any) {
    if (pkt.epoch < ps.epoch) return;                           // an older attempt
    if (pkt.epoch == ps.epoch && pkt.seq <= ps.seq) return;     // reordered: older totals
  }
  if (!ps.any || pkt.epoch != ps.epoch) ps.stale_valid = false;  // the peer's new attempt
  ps.any = true;
  ps.epoch = pkt.epoch;
  ps.seq = pkt.seq;
  auto& st = s.remote[from_vip];
  st.vip = from_vip;
  st.name = pkt.player_name;
  st.boss_damage = pkt.boss_damage;
  st.total_damage = pkt.total_damage;
  st.kills = pkt.kills;
  st.hits = pkt.hits;
  st.seen = Clock::now();
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] meter received {} boss {:.0f} total {:.0f} kills {}{}", st.name, st.boss_damage,
                st.total_damage, st.kills, (pkt.flags & 1u) ? " (final)" : "");
  }
}

void Draw(ImGuiIO& io) {
  auto& s = S();
  std::vector<Stats> rows;
  std::string boss_name;
  float boss_seen = 0.0f;
  uint32_t fight_ms = 0;
  {
    std::lock_guard lock(s.mutex);
    if (!CardEnabled() || !s.boss_down) return;
    if (Clock::now() - s.card_at > std::chrono::seconds(12)) return;
    rows = RowsLocked(s);
    boss_name = s.boss_name;
    boss_seen = s.boss_drop_seen;
    fight_ms = s.fight_ms;
  }
  // Stage results (run_stats.cpp, its own lock): deaths, damage taken and heals by the same
  // sideband address. A teammate who shares those but not their damage still gets a row.
  const auto party = harmony::run_stats::PartySnapshot();
  uint32_t stage_ms = 0;
  std::vector<const harmony::run_stats::PartyRow*> row_party(rows.size(), nullptr);
  for (const auto& p : party) {
    if (p.local) stage_ms = p.stage_ms;
    size_t k = 0;
    while (k < rows.size() && !(p.local ? rows[k].local : (!rows[k].local && rows[k].vip == p.vip))) ++k;
    if (k == rows.size()) {
      Stats extra;
      extra.vip = p.vip;
      extra.name = p.name;
      extra.local = p.local;
      rows.push_back(extra);
      row_party.push_back(&p);
    } else {
      row_party[k] = &p;
    }
  }
  const bool any_party = !party.empty();
  float party_boss = 0.0f;
  for (const auto& r : rows) party_boss += r.boss_damage;
  const float denom = std::max(party_boss, 1.0f);
  int top_kills = 0;
  for (const auto& r : rows) top_kills = std::max(top_kills, r.kills);

  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
  ImGui::SetNextWindowBgAlpha(0.86f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 12.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.78f, 0.28f, 0.9f));
  if (harmony::ui_layout::Begin("##hrmod_mvp_card",
                                ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.30f),
                                ImVec2(0.5f, 0.0f), kFlags)) {
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "%s DEFEATED", boss_name.c_str());
    if (fight_ms > 0) {
      ImGui::SameLine();
      ImGui::TextDisabled("  in %u:%02u.%u", fight_ms / 60000u, (fight_ms / 1000u) % 60u, (fight_ms % 1000u) / 100u);
    }
    if (stage_ms > 0) {
      ImGui::SameLine();
      ImGui::TextDisabled("  |  stage %u:%02u.%u", stage_ms / 60000u, (stage_ms / 1000u) % 60u,
                          (stage_ms % 1000u) / 100u);
    }
    ImGui::Separator();
    constexpr float kBarW = 160.0f;
    if (ImGui::BeginTable("##mvp_rows", any_party ? 8 : 5, ImGuiTableFlags_SizingFixedFit)) {
      ImGui::TableSetupColumn("Player");
      ImGui::TableSetupColumn("Boss damage");
      ImGui::TableSetupColumn("");
      ImGui::TableSetupColumn("Total");
      ImGui::TableSetupColumn("Kills");
      if (any_party) {
        ImGui::TableSetupColumn("Deaths");
        ImGui::TableSetupColumn("Dmg taken");
        ImGui::TableSetupColumn("Heals");
      }
      ImGui::TableHeadersRow();
      for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const ImVec4 col = r.local ? ImVec4(0.55f, 0.85f, 1.0f, 1.0f) : ImVec4(0.92f, 0.92f, 0.92f, 1.0f);
        if (i == 0 && r.boss_damage > 0.0f) {
          ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.25f, 1.0f), "MVP");
          ImGui::SameLine();
        }
        ImGui::TextColored(col, "%s", r.name.c_str());
        if (r.kills > 0 && r.kills == top_kills && rows.size() > 1) {
          ImGui::SameLine();
          ImGui::TextDisabled("(Slayer)");
        }
        ImGui::TableNextColumn();
        ImGui::Text("%.0f", r.boss_damage);
        ImGui::TableNextColumn();
        const float frac = r.boss_damage / denom;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        auto* dl = ImGui::GetWindowDrawList();
        const float h = ImGui::GetTextLineHeight() * 0.7f;
        const float y = p0.y + (ImGui::GetTextLineHeight() - h) * 0.5f;
        dl->AddRectFilled(ImVec2(p0.x, y), ImVec2(p0.x + kBarW, y + h), IM_COL32(50, 40, 40, 220), 2.0f);
        dl->AddRectFilled(ImVec2(p0.x, y), ImVec2(p0.x + kBarW * frac, y + h),
                          r.local ? IM_COL32(90, 170, 240, 255) : IM_COL32(220, 70, 60, 255), 2.0f);
        ImGui::Dummy(ImVec2(kBarW + 6.0f, ImGui::GetTextLineHeight()));
        ImGui::SameLine();
        ImGui::Text("%3.0f%%", frac * 100.0f);
        ImGui::TableNextColumn();
        ImGui::Text("%.0f", r.total_damage);
        ImGui::TableNextColumn();
        ImGui::Text("%d", r.kills);
        if (any_party) {
          const auto* p = row_party[i];
          ImGui::TableNextColumn();
          if (!p) {
            ImGui::TextDisabled("-");
          } else if (p->deaths > 0) {
            ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.50f, 1.0f), "%d", p->deaths);
          } else {
            ImGui::TextUnformatted("0");
          }
          ImGui::TableNextColumn();
          if (p) ImGui::Text("%u", p->damage_taken); else ImGui::TextDisabled("-");
          ImGui::TableNextColumn();
          if (p) ImGui::Text("%d", p->heals); else ImGui::TextDisabled("-");
        }
      }
      ImGui::EndTable();
    }
    // Only when some of the boss HP this machine saw go was reported by nobody (an older build or sharing off).
    if (boss_seen > 0.0f && party_boss < boss_seen * 0.8f) {
      ImGui::TextDisabled("Some players didn't report their damage (older build or sharing off).");
    }
  }
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);
}

uint32_t AttackOwner(uint8_t* base, uint32_t attack_handle) { return ResolveAttack(base, attack_handle).p0; }

uint32_t SoloAttackOwner(uint8_t* base, uint32_t attack_handle) {
  const Attackers a = ResolveAttack(base, attack_handle);
  return a.p1 == 0u ? a.p0 : 0u;
}

bool TestIsLocalAttack(uint8_t* base, uint32_t attack_handle) {
  const uint32_t me = S().local_player.load(std::memory_order_relaxed);
  if (!me) return false;
  const Attackers a = ResolveAttack(base, attack_handle);
  return a.p0 == me || a.p1 == me;
}

bool TestIsPeerAttack(uint8_t* base, uint32_t attack_handle) {
  const uint32_t me = S().local_player.load(std::memory_order_relaxed);
  if (!me) return false;
  const Attackers a = ResolveAttack(base, attack_handle);
  return a.p0 != 0 && a.p0 != me && a.p1 != me;
}

std::string DescribeForTest() {
  // run_stats first, outside our lock (run_stats calls into us under its own lock).
  std::string party;
  for (const auto& p : harmony::run_stats::PartySnapshot()) {
    party += fmt::format("{}[{}{} deaths={} taken={} heals={}]", party.empty() ? "" : ";", p.name,
                         p.local ? "*" : "", p.deaths, p.damage_taken, p.heals);
  }
  auto& s = S();
  std::lock_guard lock(s.mutex);
  std::string out = fmt::format("chapter={} boss_down={} local_player={:#x} rows=", s.chapter, s.boss_down,
                                s.local_player.load());
  const auto rows = RowsLocked(s);
  for (size_t i = 0; i < rows.size(); ++i) {
    out += fmt::format("{}[{}{} boss={:.0f} total={:.0f} kills={} hits={}]", i ? ";" : "", rows[i].name,
                       rows[i].local ? "*" : "", rows[i].boss_damage, rows[i].total_damage, rows[i].kills,
                       rows[i].hits);
  }
  out += fmt::format(" boss_seen={:.0f} scale={:.3f}", s.boss_drop_seen, BossScaleLocked(s));  // boss HP this machine saw go, by anyone; party boss damage scale
  out += " party=" + party;  // run_stats rows the MVP card shows next to the damage
  return out;
}

}  // namespace harmony::damage_meter

// ---- Hooks ----------------------------------------------------------------------------

namespace dm = harmony::damage_meter;

namespace harmony::damage_meter {
namespace {

float LoadF32At(uint8_t* base, uint32_t addr) {
  const uint32_t bits = LoadU32(base, addr);
  float f;
  std::memcpy(&f, &bits, 4);
  return std::isfinite(f) ? f : 0.0f;
}
float LoadHp(uint8_t* base, uint32_t enemy) { return LoadF32At(base, enemy + 152u); }
// Damage-taken accumulator: with other players, sub_82246DF0 adds each hit's final damage here (also when the
// HP itself is left to the host), so it is the game's own number for the hit.
float LoadAcc(uint8_t* base, uint32_t enemy) { return LoadF32At(base, enemy + 556u); }

// The game's own test for "playing with others", the one its hit handlers use to decide whether a hit
// goes to the accumulator. Being connected to the online server is not that: single player and a room
// with nobody else in it take the plain HP path while connected.
bool WithOthers(PPCContext& ctx, uint8_t* base) {
  const PPCContext saved = ctx;
  __imp__sub_8243F6D0(ctx, base);
  const bool with_others = (ctx.r3.u32 & 0xFFu) != 0u;
  ctx = saved;
  return with_others;
}

// After a hit handler ran: remember how much HP the local player's attack took off this enemy.
// The first three handlers write HP (+152) themselves right after sub_8245F3C8, so the drop is
// measured exactly; sub_824F97A8 doesn't, so its next drop is credited once.
void RecordLocalHit(uint32_t enemy, int local_attack, bool by_player, bool measured, float hp_drop,
                    float acc_gain, float attack_dmg, bool lethal, bool with_others) {
  if (local_attack == 0) return;
  harmony::sorin_moves::OnLocalHit(enemy, measured ? hp_drop : attack_dmg);
  harmony::rafe_cards::OnLocalHit(enemy, measured ? hp_drop : attack_dmg, by_player);
  harmony::balance_probe::OnLocalHit(enemy, measured ? hp_drop : attack_dmg, lethal);
  const bool dual = local_attack == 2;
  float amount = 0.0f;
  // With others, sub_82246DF0 adds every hit that lands to the accumulator (+556). A local hit that
  // leaves it alone while HP moves is someone else's damage (a partner's hit or a synced HP change
  // landing in the window), so the accumulator must grow then. Alone it never does: use HP.
  const bool acc_grew = acc_gain > 0.0f && acc_gain < 1e6f;
  if (lethal && harmony::testbot::Active()) {
    REXLOG_INFO("[test] meter lethal hit on {:#x}: hp drop {:.1f}, acc +{:.1f}, measured {}, counted {}", enemy,
                hp_drop, acc_gain, measured, acc_grew || measured || !with_others);
  }
  // Exception: our own handler taking HP to 0 is our lethal hit (the game skips the accumulator then).
  // A dual crush belongs to the player who started it: only their game takes the HP (sub_82246DF0 skips
  // the rest for everyone else), so the partner's game works the hit out, changes nothing, and gets the
  // new HP a moment later. The partner's half is credited from that.
  const bool partner = dual && !acc_grew && !(measured && lethal) && with_others;
  if (!acc_grew && !(measured && lethal) && !partner && with_others) return;
  if (partner) {
    if (!(attack_dmg > 0.0f) || attack_dmg > 1e6f) return;
    amount = attack_dmg * 0.5f;
  } else if (!measured) {
    // sub_824F97A8 doesn't write HP itself: use the accumulator if it grew, else the hit's
    // final damage from sub_8245F478. Either way the credit is capped by the HP that really goes.
    const float d = acc_grew ? acc_gain : attack_dmg;
    if (!(d > 0.0f) || d > 1e6f) return;
    amount = dual ? d * 0.5f : d;
  } else {
    // Both read inside the handler. Seen in co-op: the accumulator can grow on a hit that leaves HP
    // alone (no damage landed), and HP can drop by more than the hit (another write in the window),
    // so take the smaller of the two, and nothing when HP didn't move.
    const float d = acc_grew ? std::min(acc_gain, hp_drop) : hp_drop;
    if (!(d > 0.0f) || d > 1e6f) return;  // no damage (guard, invulnerable)
    amount = dual ? d * 0.5f : d;
  }
  if (harmony::testbot::Active()) {
    static int logged = 0;
    if (logged < 40) {
      ++logged;
      REXLOG_INFO("[test] meter local hit on {:#x}: hp drop {:.1f}, acc +{:.1f}, measured {}, dual {}, partner {}", enemy,
                  hp_drop, acc_gain, measured, dual, partner);
    }
  }
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (partner && !s.boss_down) {
    if (auto l = s.loose.find(enemy); l != s.loose.end() && Clock::now() - l->second.at < std::chrono::seconds(1)) {
      const float early = std::min(amount, l->second.amount);
      if (early > 0.0f) {
        l->second.amount -= early;
        amount -= early;
        s.mine.total_damage += early;
        ++s.mine.hits;
        if (l->second.boss) s.mine.boss_damage += early;
        s.dirty = true;
      }
      if (!(amount > 0.0f)) return;
    }
  }
  if (s.pending.size() > 1024) s.pending.clear();
  auto& ph = s.pending[enemy];
  const auto now = Clock::now();
  if (now - ph.at > std::chrono::seconds(2)) ph = PendingHit{};
  ph.amount += amount;
  ph.lethal = ph.lethal || (measured && lethal);
  ph.at = now;
}

}  // namespace
}  // namespace harmony::damage_meter

// Enemy hit handlers (r3 = the enemy being hit): remember the enemy while the original runs and
// measure the HP the local player's attack took off it.
#define HRMOD_ENEMY_HIT_HOOK(fn, measured)                                              \
  REX_HOOK_RAW(fn) {                                                                    \
    const uint32_t enemy = ctx.r3.u32;                                                  \
    const harmony::crits::HitScope crit_scope;                                          \
    const uint32_t prev_enemy = dm::t_hit_enemy;                                        \
    const int prev_local = dm::t_local_attack;                                          \
    const float prev_dmg = dm::t_attack_dmg;                                            \
    const bool prev_by_player = dm::t_attack_is_player;                                 \
    dm::t_hit_enemy = enemy;                                                            \
    dm::t_local_attack = 0;                                                             \
    dm::t_attack_dmg = 0.0f;                                                            \
    dm::t_attack_is_player = false;                                                     \
    const float prev_nested_hp = dm::t_nested_hp, prev_nested_acc = dm::t_nested_acc;   \
    dm::t_nested_hp = 0.0f;                                                             \
    dm::t_nested_acc = 0.0f;                                                            \
    const bool want = dm::Wanted();                                                     \
    const float hp_before = want ? dm::LoadHp(base, enemy) : 0.0f;                      \
    const float acc_before = want ? dm::LoadAcc(base, enemy) : 0.0f;                    \
    __imp__##fn(ctx, base);                                                             \
    float hp_drop = 0.0f, acc_gain = 0.0f;                                              \
    if (want) {                                                                         \
      const float hp_after = dm::LoadHp(base, enemy);                                   \
      hp_drop = std::max(hp_before, 0.0f) - std::max(hp_after, 0.0f);                   \
      acc_gain = dm::LoadAcc(base, enemy) - acc_before;                                 \
      dm::RecordLocalHit(enemy, dm::t_local_attack, dm::t_attack_is_player,              \
                         measured, hp_drop - dm::t_nested_hp,                            \
                         acc_gain - dm::t_nested_acc, dm::t_attack_dmg,                 \
                         hp_before > 0.0f && hp_after <= 0.0f,                          \
                         dm::t_local_attack != 0 && dm::WithOthers(ctx, base));         \
    }                                                                                   \
    dm::t_hit_enemy = prev_enemy;                                                       \
    dm::t_local_attack = prev_local;                                                    \
    dm::t_attack_dmg = prev_dmg;                                                        \
    dm::t_attack_is_player = prev_by_player;                                            \
    dm::t_nested_hp = prev_nested_hp + (prev_enemy == enemy ? hp_drop : 0.0f);          \
    dm::t_nested_acc = prev_nested_acc + (prev_enemy == enemy ? acc_gain : 0.0f);       \
  }

HRMOD_ENEMY_HIT_HOOK(sub_82246DF0, true)
HRMOD_ENEMY_HIT_HOOK(sub_8229CEB8, true)
HRMOD_ENEMY_HIT_HOOK(sub_822BB528, true)
HRMOD_ENEMY_HIT_HOOK(sub_824F97A8, false)

// sub_8245F3C8(f1 = the enemy's DEF, r4 = attack handle) -> that DEF scaled by the attacker's effect 41.
// Called by the hit handlers above; records who is behind the attack on the enemy being hit.
REX_HOOK_RAW(sub_8245F3C8) {
  const uint32_t enemy = dm::t_hit_enemy;
  harmony::crush_scale::OnAttack(base, enemy, ctx.r4.u32);
  const dm::Attackers a = enemy != 0 ? dm::ResolveAttack(base, ctx.r4.u32) : dm::Attackers{};
  if (a.p0 != 0) {
    const auto local = [&](uint32_t p) { return p != 0 && dm::LoadU32(base, p + dm::kPlayerIsLocal) == 1u; };
    harmony::achievements::OnAttack(enemy, local(a.p0) || local(a.p1));
  }
  if (enemy != 0 && dm::Wanted()) {
    const uint32_t me = dm::S().local_player.load(std::memory_order_relaxed);
    if (me && (a.p0 == me || a.p1 == me)) dm::t_local_attack = (a.p0 && a.p1) ? 2 : 1;
    dm::t_attack_is_player = me && dm::ObjectForHandle(base, ctx.r4.u32) == me;
    if (harmony::testbot::Active()) {
      static int logged = 0;
      if (logged < 20) {
        ++logged;
        const uint32_t src = dm::ObjectForHandle(base, ctx.r4.u32);
        REXLOG_INFO("[test] meter attack on {:#x}: handle {:#x} obj {:#x} flags {:#x} -> players {:#x} {:#x}, local {:#x}",
                    enemy, ctx.r4.u32, src, src ? dm::LoadU32(base, src + 8u) : 0u, a.p0, a.p1,
                    dm::S().local_player.load());
      }
    }
  }
  __imp__sub_8245F3C8(ctx, base);
}

// sub_8245F478(f1 = damage, r4 = attack handle) -> the hit's final damage (the attacker's effect 43).
// Every hit handler calls it right after the damage formula, and so does TakeDamage (sub_8244BF10, r31 = the player hit).
// Blue card rewards come on top, for the local player only, then their critical hits (crits.cpp); then the curse Cruel Foes.
REX_HOOK_RAW(sub_8245F478) {
  const uint32_t attack = ctx.r4.u32;
  const bool player_hit = ctx.lr == 0x8244C420u;
  __imp__sub_8245F478(ctx, base);
  if (player_hit) {
    const uint32_t player = ctx.r31.u32;
    if (harmony::rival::Is(player)) {
      ctx.f1.f64 = harmony::rival::DamageOnRival(ctx, base, ctx.f1.f64);
    } else {
      const double damage = harmony::rival::DamageOnPlayer(ctx, base, player, attack, ctx.f1.f64);
      ctx.f1.f64 = harmony::curses::OnDamage(base, harmony::card_rewards::Taken(base, damage, player, attack));
    }
  } else if (dm::t_hit_enemy != 0) {
    ctx.f1.f64 = harmony::crits::OnHit(ctx, base, harmony::card_rewards::Dealt(base, ctx.f1.f64, dm::t_hit_enemy, attack), attack);
  }
  if (dm::t_hit_enemy != 0 && dm::t_local_attack != 0) dm::t_attack_dmg = static_cast<float>(ctx.f1.f64);
}
