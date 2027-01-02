// Attack probe for the balance harness: see balance_probe.h.

#include "generated/default/harmonyrecomp_init.h"

#include "balance_probe.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "damage_meter.h"
#include "rafe.h"
#include "rival.h"
#include "testbot.h"

// AddCollider(r3 shape, r4 flags, r5 room, r6 owner handle, r7, r8 damage, r10 knockback, f1 re-hit s,
// stack +84 attack id)
extern "C" REX_FUNC(__imp__sub_823C4C40);
// GetStats(r3 character id, r4 out): every total the game shows and fights with, from the save's equipment
extern "C" REX_FUNC(__imp__sub_8245D9A0);
extern "C" REX_FUNC(sub_8245D9A0);
// The book menu's own two calls (sub_823EBCC8): Equip(r3 loadout, r4 global item id, r5 slot), Unequip(r3 loadout, r4 slot)
extern "C" REX_FUNC(__imp__sub_8245A400);
extern "C" REX_FUNC(__imp__sub_8245A7D0);

namespace harmony::balance_probe {
namespace {

constexpr uint32_t kSaveManagerAddr = 0x82933588u;
constexpr uint32_t kRosterPtrAddr = 0x8291D968u;  // -> {.., first record, end}
constexpr uint32_t kPlayerDllOff = 2340u;
constexpr uint32_t kLoadoutOff = 2504u;  // player -> its 15 equipped item ids
constexpr uint32_t kGetCharIdVtableOff = 576u;  // character object: int GetCharacterId() (sub_8245D9A0)
constexpr uint32_t kGetMpVtableOff = 664u;  // character object: float GetMP() (sub_8244E3C8 calls it)

struct Attack {
  uint32_t owner = 0;  // handle of the player or of the shot, so two shots stay apart
  uint32_t id = 0, flags = 0;
  int32_t damage = 0;
  float rehit = 0.0f;
  int first = 0, last = 0, frames = 0;
  double t0 = 0.0, t1 = 0.0;
  float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};  // left, top, right, bottom around the player
  uint32_t shape = 0;
};

struct Hit {
  double t;
  uint32_t enemy;
  float drop;
  bool lethal;
};

struct State {
  std::mutex mutex;
  std::string label;
  std::vector<Attack> attacks;
  std::vector<Hit> hits;
  int frame = 0;
  int char_id = 0;  // the character really playing, from its own module
  double time = 0.0;
  float x = 0.0f, y = 0.0f, x0 = 0.0f, y0 = 0.0f, max_dx = 0.0f, max_dy = 0.0f;
  float mp0 = -1.0f, mp_min = 1e9f, mp = -1.0f;
  bool have_pos = false;
  std::vector<std::pair<double, float>> spent;  // (time, MP) each time a skill took its MP
};

std::atomic<bool> g_armed{false};
std::atomic<bool> g_peers{false};
std::atomic<double> g_game_time{0.0};

struct StatsJob {
  int char_id, slot;
  uint32_t gid;
  bool shown;  // with what the mod adds, as a menu shows it
};
std::mutex g_stats_mutex;
std::vector<StatsJob> g_stats_jobs;
std::atomic<bool> g_stats_pending{false};
struct EquipJob {
  int slot;
  uint32_t gid;
};
std::vector<EquipJob> g_equip_jobs;  // under g_stats_mutex
std::atomic<bool> g_equip_pending{false};
std::atomic<bool> g_book_pending{false}, g_gear_pending{false};
std::string g_gear_label;  // under g_stats_mutex

constexpr float kArenaEvery = 0.1f;
std::atomic<bool> g_arena{false};
std::mutex g_arena_mutex;
std::string g_arena_line;  // this step's colliders
float g_arena_t = 0.0f, g_arena_next = 0.0f;

constexpr uint32_t kBodyFlags = 0x40000009u;  // an enemy's body box
constexpr float kBodyNear = 160.0f;
std::atomic<bool> g_boxes{false};
std::mutex g_boxes_mutex;
float g_boxes_x = 0.0f, g_boxes_y = 0.0f;
std::unordered_map<uint32_t, int> g_boxes_step;  // this step's body boxes near that spot, by owner
std::atomic<int> g_body_lines{0};  // body boxes still to be written to the log, near this spot
float g_log_x = 0.0f, g_log_y = 0.0f;
int g_boxes_last = -1;                           // most boxes of one owner in the last whole step, -1 = none yet

State& S() {
  static State s;
  return s;
}

bool IsGuestPtr(uint32_t a) { return a >= 0x10000u && a < 0xA0000000u; }  // system heap included

uint32_t LoadU32(uint8_t* base, uint32_t addr) {
  if (!IsGuestPtr(addr)) return 0;
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}

float LoadF32(uint8_t* base, uint32_t addr) {
  const uint32_t bits = LoadU32(base, addr);
  float f;
  std::memcpy(&f, &bits, 4);
  return std::isfinite(f) ? f : 0.0f;
}

int ReadCharId(PPCContext& ctx, uint8_t* base, uint32_t player) {
  const uint32_t dll = LoadU32(base, player + kPlayerDllOff);
  const uint32_t fn = LoadU32(base, LoadU32(base, dll) + kGetCharIdVtableOff);
  if (!IsGuestPtr(dll) || !IsGuestPtr(fn)) return 0;
  const PPCContext saved = ctx;
  ctx.r3.u64 = dll;
  REX_CALL_INDIRECT_FUNC(fn);
  const int id = ctx.r3.s32;
  ctx = saved;
  return id;
}

float ReadMp(PPCContext& ctx, uint8_t* base, uint32_t player) {
  const uint32_t dll = LoadU32(base, player + kPlayerDllOff);
  const uint32_t fn = LoadU32(base, LoadU32(base, dll) + kGetMpVtableOff);
  if (!IsGuestPtr(dll) || !IsGuestPtr(fn)) return -1.0f;
  const PPCContext saved = ctx;
  ctx.r3.u64 = dll;
  REX_CALL_INDIRECT_FUNC(fn);
  const double mp = ctx.f1.f64;
  ctx = saved;
  return std::isfinite(mp) ? static_cast<float>(mp) : -1.0f;
}

void OnArenaCollider(PPCContext& ctx, uint8_t* base) {
  if (harmony::damage_meter::TestIsLocalAttack(base, ctx.r6.u32)) return;
  const uint32_t shape = ctx.r3.u32;
  std::string s = fmt::format(" {:x}/{:x}/{}/{}", ctx.r6.u32, ctx.r4.u32, ctx.r8.s32, LoadU32(base, shape + 4u));
  for (uint32_t i = 0; i < 4; ++i) s += fmt::format(",{:.0f}", LoadF32(base, shape + 8u + 4u * i));
  std::lock_guard lock(g_arena_mutex);
  if (g_arena_line.size() < 6000) g_arena_line += s;
}

void OnBodyBox(PPCContext& ctx, uint8_t* base) {
  if (ctx.r4.u32 != kBodyFlags) return;
  const uint32_t shape = ctx.r3.u32;
  const float x = (LoadF32(base, shape + 8u) + LoadF32(base, shape + 16u)) * 0.5f;
  const float y = (LoadF32(base, shape + 12u) + LoadF32(base, shape + 20u)) * 0.5f;
  std::lock_guard lock(g_boxes_mutex);
  if (g_body_lines.load() > 0 && std::fabs(x - g_log_x) < 140.0f && std::fabs(y - g_log_y) < 140.0f) {
    --g_body_lines;
    REXLOG_INFO("[test] body box of {:#x}: {:.0f} {:.0f} {:.0f} {:.0f}", ctx.r6.u32, LoadF32(base, shape + 8u), LoadF32(base, shape + 12u),
                LoadF32(base, shape + 16u), LoadF32(base, shape + 20u));
  }
  if (std::fabs(x - g_boxes_x) < kBodyNear && std::fabs(y - g_boxes_y) < kBodyNear) ++g_boxes_step[ctx.r6.u32];
}

void BoxesStep() {
  std::lock_guard lock(g_boxes_mutex);
  g_boxes_last = 0;
  for (const auto& [owner, n] : g_boxes_step) g_boxes_last = std::max(g_boxes_last, n);
  g_boxes_step.clear();
}

void ArenaStep(float x, float y, float dt) {
  std::string line;
  float t;
  {
    std::lock_guard lock(g_arena_mutex);
    line.swap(g_arena_line);
    t = g_arena_t += dt;
    if (t < g_arena_next) return;
    g_arena_next = t + kArenaEvery;
  }
  REXLOG_INFO("[test] [arena] {:.2f} {:.0f},{:.0f}{}", t, x, y, line);
}

void RunEquipJob(PPCContext& ctx, uint8_t* base, uint32_t player, const EquipJob& job) {
  const uint32_t loadout = LoadU32(base, player + kLoadoutOff);
  if (!IsGuestPtr(loadout)) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = loadout;
  if (job.gid != 0u) {
    ctx.r4.u64 = job.gid;
    ctx.r5.u64 = static_cast<uint32_t>(job.slot);
    __imp__sub_8245A400(ctx, base);
  } else {
    ctx.r4.u64 = static_cast<uint32_t>(job.slot);
    __imp__sub_8245A7D0(ctx, base);
  }
  ctx = saved;
  REXLOG_INFO("[test] [equip-now] slot={} gid={} now={}", job.slot, job.gid,
              LoadU32(base, loadout + static_cast<uint32_t>(job.slot) * 4u));
}

// What the book object does (sub_82399608) after its opening animation: menu 17, then no more input for the players.
void OpenBook(PPCContext& ctx, uint8_t* base) {
  constexpr uint32_t kMenuManagerPtr = 0x8291D954u, kOpen = 917u, kMenu = 920u;
  const uint32_t menu = LoadU32(base, LoadU32(base, kMenuManagerPtr));
  if (!IsGuestPtr(menu)) return;
  const PPCContext saved = ctx;
  base[menu + kOpen] = 1;
  rex::memory::store_and_swap<uint32_t>(base + menu + kMenu, 17u);
  ctx.r3.u64 = 2u;
  __imp__sub_82401300(ctx, base);
  ctx = saved;
  REXLOG_INFO("[test] open_book");
}

void LogGearNow(PPCContext& ctx, uint8_t* base, uint32_t local) {
  constexpr uint32_t kPlayerListPtr = 0x8291D968u;
  std::string label;
  {
    std::lock_guard lock(g_stats_mutex);
    label = g_gear_label;
  }
  const uint32_t handles = LoadU32(base, LoadU32(base, kPlayerListPtr) + 20u);
  for (uint32_t i = 0; IsGuestPtr(handles) && i < 6u; ++i) {
    const uint32_t handle = LoadU32(base, handles + 4u * i);
    if (handle == 0u) continue;
    const PPCContext saved = ctx;
    ctx.r3.u64 = handle;
    __imp__sub_8245CD58(ctx, base);
    const uint32_t player = ctx.r3.u32;
    ctx = saved;
    const uint32_t gear = LoadU32(base, player + kLoadoutOff);
    if (!IsGuestPtr(gear)) continue;
    std::string items;
    for (uint32_t slot = 0; slot < 15u; ++slot) items += fmt::format("{}{}", slot ? "," : "", LoadU32(base, gear + 4u * slot));
    REXLOG_INFO("[test] [gear-now] {} player={} {} gear={}", label, i, player == local ? "own" : "seen", items);
  }
}

void OnCollider(PPCContext& ctx, uint8_t* base) {
  const int32_t damage = ctx.r8.s32;
  if (g_peers.load(std::memory_order_relaxed) ? !harmony::damage_meter::TestIsPeerAttack(base, ctx.r6.u32)
                                               : damage <= 0 || !harmony::damage_meter::TestIsLocalAttack(base, ctx.r6.u32)) {
    return;
  }
  const uint32_t shape = ctx.r3.u32, flags = ctx.r4.u32;
  const uint32_t id = LoadU32(base, ctx.r1.u32 + 84u);
  const uint32_t kind = LoadU32(base, shape + 4u);
  const float rehit = static_cast<float>(ctx.f1.f64);
  float v[4];
  for (uint32_t i = 0; i < 4; ++i) v[i] = LoadF32(base, shape + 8u + 4u * i);
  auto& s = S();
  std::lock_guard lock(s.mutex);
  Attack* a = nullptr;
  for (auto it = s.attacks.rbegin(); it != s.attacks.rend() && !a; ++it) {
    if (it->owner == ctx.r6.u32 && it->id == id && it->flags == flags && it->damage == damage && s.frame - it->last <= 3) a = &*it;
  }
  if (!a) {
    if (s.attacks.size() >= 400) return;
    a = &s.attacks.emplace_back();
    a->owner = ctx.r6.u32;
    a->id = id;
    a->flags = flags;
    a->damage = damage;
    a->rehit = rehit;
    a->first = s.frame;
    a->last = -1;
    a->t0 = s.time;
    a->shape = kind;
  }
  if (a->last != s.frame) ++a->frames;
  a->last = s.frame;
  a->t1 = s.time;
  a->box[0] = std::min(a->box[0], std::min(v[0], v[2]) - s.x);
  a->box[1] = std::min(a->box[1], std::min(v[1], v[3]) - s.y);
  a->box[2] = std::max(a->box[2], std::max(v[0], v[2]) - s.x);
  a->box[3] = std::max(a->box[3], std::max(v[1], v[3]) - s.y);
}

uint8_t* SaveByte(uint32_t off) {
  auto* mem = REX_KERNEL_MEMORY();
  return mem ? mem->TranslateVirtual<uint8_t*>(kSaveManagerAddr + off) : nullptr;
}

void RunStatsJob(PPCContext& ctx, uint8_t* base, const StatsJob& job) {
  constexpr uint32_t kSlots = 15u, kOutSize = 0x200u;
  uint8_t* eq = SaveByte(4160u + static_cast<uint32_t>(job.char_id - 1) * 60u);
  if (!eq) return;
  uint8_t worn[kSlots * 4u];
  std::memcpy(worn, eq, sizeof(worn));
  std::memset(eq, 0, sizeof(worn));
  rex::memory::store_and_swap<uint32_t>(eq + job.slot * 4, job.gid);
  const PPCContext saved = ctx;
  ctx.r1.u64 = saved.r1.u32 - 0x400u;
  const uint32_t out = ctx.r1.u32 + 0x100u;
  std::memset(base + out, 0, kOutSize);
  ctx.r3.u64 = static_cast<uint32_t>(job.char_id);
  ctx.r4.u64 = out;
  if (job.shown) sub_8245D9A0(ctx, base);
  else __imp__sub_8245D9A0(ctx, base);
  ctx = saved;
  std::memcpy(eq, worn, sizeof(worn));
  std::string words;
  for (uint32_t off = 8u; off < 320u; off += 4u) {
    const uint32_t raw = LoadU32(base, out + off);
    if (raw == 0u) continue;
    const float f = LoadF32(base, out + off);
    words += std::fabs(f) > 1e-3f && std::fabs(f) < 1e6f ? fmt::format(" {}={:.3f}", off, f)
                                                         : fmt::format(" {}={:#x}", off, raw);
  }
  REXLOG_INFO("[test] [gear-stats] char={} slot={} gid={}{}", job.char_id, job.slot, job.gid, words);
}

}  // namespace

void OnPlayerStep(PPCContext& ctx, uint8_t* base, uint32_t game_player, float x, float y, float dt) {
  g_game_time.store(g_game_time.load(std::memory_order_relaxed) + dt, std::memory_order_relaxed);
  if (g_stats_pending.exchange(false)) {
    std::vector<StatsJob> jobs;
    {
      std::lock_guard lock(g_stats_mutex);
      jobs.swap(g_stats_jobs);
    }
    for (const auto& job : jobs) RunStatsJob(ctx, base, job);
  }
  if (g_equip_pending.exchange(false)) {
    std::vector<EquipJob> jobs;
    {
      std::lock_guard lock(g_stats_mutex);
      jobs.swap(g_equip_jobs);
    }
    for (const auto& job : jobs) RunEquipJob(ctx, base, game_player, job);
  }
  if (g_book_pending.exchange(false)) OpenBook(ctx, base);
  if (g_gear_pending.exchange(false)) LogGearNow(ctx, base, game_player);
  if (g_arena.load(std::memory_order_relaxed)) ArenaStep(x, y, dt);
  if (g_boxes.load(std::memory_order_relaxed)) BoxesStep();
  if (!g_armed.load(std::memory_order_relaxed)) return;
  const float mp = ReadMp(ctx, base, game_player);
  const int char_id = ReadCharId(ctx, base, game_player);
  auto& s = S();
  std::lock_guard lock(s.mutex);
  ++s.frame;
  s.char_id = char_id;
  s.time += dt;
  if (!s.have_pos) {
    s.have_pos = true;
    s.x0 = x;
    s.y0 = y;
    s.mp0 = mp;
  }
  s.x = x;
  s.y = y;
  if (s.mp >= 0.0f && s.mp - mp > 1.0f && s.spent.size() < 200) s.spent.push_back({s.time, s.mp - mp});
  s.mp = mp;
  s.mp_min = std::min(s.mp_min, mp);
  if (std::fabs(x - s.x0) > std::fabs(s.max_dx)) s.max_dx = x - s.x0;
  if (std::fabs(y - s.y0) > std::fabs(s.max_dy)) s.max_dy = y - s.y0;
}

void OnLocalHit(uint32_t enemy, float hp_drop, bool lethal) {
  if (!g_armed.load(std::memory_order_relaxed)) return;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (s.hits.size() < 400) s.hits.push_back({s.time, enemy, hp_drop, lethal});
}

void Start(const std::string& label, bool peers) {
  if (!harmony::testbot::Active()) return;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  s.label = label;
  s.attacks.clear();
  s.hits.clear();
  s.spent.clear();
  s.frame = 0;
  s.time = 0.0;
  s.max_dx = s.max_dy = 0.0f;
  s.mp0 = s.mp = -1.0f;
  s.mp_min = 1e9f;
  s.have_pos = false;
  g_peers = peers;
  g_armed = true;
}

void Stop() {
  g_armed = false;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  REXLOG_INFO("[test] [probe] {} attacks={} hits={} frames={} secs={:.3f} mp={:.1f}->{:.1f} min={:.1f} moved=({:.0f},{:.0f}) char={}",
              s.label, s.attacks.size(), s.hits.size(), s.frame, s.time, s.mp0, s.mp,
              s.have_pos ? s.mp_min : -1.0f, s.max_dx, s.max_dy, s.char_id);
  for (const auto& a : s.attacks) {
    REXLOG_INFO("[test] [probe-atk] {} t={:.3f}..{:.3f} frames={} dmg={} rehit={:.4f} owner={:#x} id={:#x} flags={:#x} shape={} "
                "box=({:.0f},{:.0f},{:.0f},{:.0f})",
                s.label, a.t0, a.t1, a.frames, a.damage, a.rehit, a.owner, a.id, a.flags, a.shape, a.box[0], a.box[1],
                a.box[2], a.box[3]);
  }
  for (const auto& [t, cost] : s.spent) REXLOG_INFO("[test] [probe-mp] {} t={:.3f} cost={:.1f}", s.label, t, cost);
  for (const auto& h : s.hits) {
    REXLOG_INFO("[test] [probe-hit] {} t={:.3f} enemy={:#x} drop={:.2f} lethal={}", s.label, h.t, h.enemy, h.drop,
                h.lethal);
  }
}

bool TestSetChar(int char_id) {
  if (!harmony::testbot::Active() || char_id < 1 || char_id > 13) return false;
  auto* mem = REX_KERNEL_MEMORY();
  uint8_t* p = SaveByte(4032u);
  if (!mem || !p) return false;
  // The game keeps the roster index (+4032) next to the ID (+4033) and loads the character by the
  // index: find the ID in the roster like sub_8245C6E8 (808-byte records, ID first).
  uint8_t* base = mem->TranslateVirtual<uint8_t*>(0u);
  const uint32_t roster = LoadU32(base, kRosterPtrAddr);
  const uint32_t first = LoadU32(base, roster + 4u), end = LoadU32(base, roster + 8u);
  if (!IsGuestPtr(first) || end <= first || (end - first) / 808u > 64u) return false;
  for (uint32_t i = 0; i < (end - first) / 808u; ++i) {
    if (LoadU32(base, first + i * 808u) != static_cast<uint32_t>(char_id)) continue;
    p[0] = static_cast<uint8_t>(i);
    p[1] = static_cast<uint8_t>(char_id);
    return true;
  }
  return false;
}

bool TestSetEquip(int char_id, int slot, uint32_t gid) {
  if (!harmony::testbot::Active() || char_id < 1 || char_id > 13 || slot < 0 || slot > 14 || gid >= 8331u) return false;
  uint8_t* own = SaveByte(5120u + gid);
  uint8_t* eq = SaveByte(4160u + static_cast<uint32_t>(char_id - 1) * 60u + static_cast<uint32_t>(slot) * 4u);
  if (!own || !eq) return false;
  if (gid != 0u && (*own >> 4) == 0) *own = static_cast<uint8_t>(0x10u | (*own & 0x0Fu));  // owned x1
  rex::memory::store_and_swap<uint32_t>(eq, gid);
  return true;
}

uint32_t TestEquipped(int char_id, int slot) {
  if (char_id < 1 || char_id > 13 || slot < 0 || slot > 14) return 0u;
  const uint8_t* eq = SaveByte(4160u + static_cast<uint32_t>(char_id - 1) * 60u + static_cast<uint32_t>(slot) * 4u);
  return eq ? rex::memory::load_and_swap<uint32_t>(eq) : 0u;
}

bool TestEquipNow(int slot, uint32_t gid) {
  if (!harmony::testbot::Active() || slot < 0 || slot > 14 || gid >= 8331u) return false;
  uint8_t* own = SaveByte(5120u + gid);
  if (!own) return false;
  // Souls, spells and martial arts get stronger with every copy: nine is the most.
  if (gid >= 1551u) *own = static_cast<uint8_t>(0x90u | (*own & 0x0Fu));
  else if (gid != 0u && (*own >> 4) == 0) *own = static_cast<uint8_t>(0x10u | (*own & 0x0Fu));
  std::lock_guard lock(g_stats_mutex);
  g_equip_jobs.push_back({slot, gid});
  g_equip_pending = true;
  return true;
}

void TestOpenBook() { g_book_pending = harmony::testbot::Active(); }

void TestGearNow(const std::string& label) {
  std::lock_guard lock(g_stats_mutex);
  g_gear_label = label;
  g_gear_pending = harmony::testbot::Active();
}

double TestGameTime() { return g_game_time.load(std::memory_order_relaxed); }

void TestArena(bool on) {
  if (!harmony::testbot::Active()) return;
  std::lock_guard lock(g_arena_mutex);
  g_arena_line.clear();
  g_arena_t = g_arena_next = 0.0f;
  g_arena = on;
}

int TestBodyBoxes(float x, float y) {
  if (!harmony::testbot::Active()) return -1;
  std::lock_guard lock(g_boxes_mutex);
  g_boxes_x = x, g_boxes_y = y;
  if (!g_boxes.exchange(true)) g_boxes_step.clear(), g_boxes_last = -1;
  return g_boxes_last;
}

void TestLogBodies(float x, float y, int lines) {
  if (!harmony::testbot::Active()) return;
  std::lock_guard lock(g_boxes_mutex);
  g_log_x = x, g_log_y = y;
  g_body_lines = lines;
}

void TestBodyBoxesOff() { g_boxes = false; }

bool TestClearChapter(int chapter, bool hard) {
  // Beaten flags: {Normal, Hard} per chapter from +18132. Chapter 6 on Normal opens the shop's second stock.
  if (!harmony::testbot::Active() || chapter < 1 || chapter > 32) return false;
  uint8_t* flag = SaveByte(18132u + static_cast<uint32_t>(chapter - 1) * 2u + (hard ? 1u : 0u));
  if (!flag) return false;
  *flag = 1;
  return true;
}

bool TestGearStats(int char_id, int slot, uint32_t gid, bool shown) {
  if (!harmony::testbot::Active() || char_id < 1 || char_id > 13 || slot < 0 || slot > 14 || gid >= 8331u) return false;
  std::lock_guard lock(g_stats_mutex);
  g_stats_jobs.push_back({char_id, slot, gid, shown});
  g_stats_pending = true;
  return true;
}

bool TestSetMastery(int char_id, uint32_t category, uint32_t sub_id, int level) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!harmony::testbot::Active() || !mem || char_id < 1 || char_id > 13 || category > 15u || sub_id >= (category == 6u || category == 8u ? 200u : 50u) ||
      level < 0 || level > 9) {
    return false;
  }
  constexpr uint32_t kItemRanges = 0x821D4878u;  // first global id per category, then the 8 XP thresholds at +72
  uint8_t* base = mem->TranslateVirtual<uint8_t*>(0u);
  uint8_t* own = SaveByte(5120u + LoadU32(base, kItemRanges + category * 4u) + sub_id);
  if (category >= 6u && category <= 8u) {  // the level of souls, dark magic and spells is how many copies are owned
    if (own) *own = static_cast<uint8_t>(static_cast<uint32_t>(level) << 4 | (*own & 0x0Fu));
    return own != nullptr;
  }
  uint8_t* xp = SaveByte(4120u + (2446u + static_cast<uint32_t>(char_id - 1) * 50u + sub_id) * 4u);
  if (!own || !xp) return false;
  *own = static_cast<uint8_t>((level > 0 ? 0x10u : 0u) | (*own & 0x0Fu));
  rex::memory::store_and_swap<uint32_t>(
      xp, level > 1 ? LoadU32(base, kItemRanges + 72u + static_cast<uint32_t>(level - 2) * 4u) : 0u);
  return true;
}

bool TestSetGold(uint32_t gold) {
  uint8_t* p = harmony::testbot::Active() && gold <= 99999999u ? SaveByte(13452u) : nullptr;
  if (!p) return false;
  rex::memory::store_and_swap<uint32_t>(p, gold);
  return true;
}

}  // namespace harmony::balance_probe

REX_HOOK_RAW(sub_823C4C40) {
  ctx.r4.u64 = harmony::rival::BoxGroup(ctx.r6.u32, ctx.r3.u32, ctx.r4.u32, static_cast<uint32_t>(ctx.lr));
  harmony::rafe::OnBox(base, ctx.r3.u32, ctx.r4.u32, ctx.r6.u32, static_cast<uint32_t>(ctx.lr));
  if (harmony::balance_probe::g_armed.load(std::memory_order_relaxed)) {
    harmony::balance_probe::OnCollider(ctx, base);
  }
  if (harmony::balance_probe::g_arena.load(std::memory_order_relaxed)) {
    harmony::balance_probe::OnArenaCollider(ctx, base);
  }
  if (harmony::balance_probe::g_boxes.load(std::memory_order_relaxed) || harmony::balance_probe::g_body_lines.load(std::memory_order_relaxed) > 0) harmony::balance_probe::OnBodyBox(ctx, base);
  __imp__sub_823C4C40(ctx, base);
}
