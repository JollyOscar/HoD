// Enemy speed for Hard+ / Legend.
//
// sub_825BEF78(world, dt) is the engine's per-frame update loop: it walks the world's object
// list (world+200), resolves each handle through the table at world+172 and calls
// obj->vtable[4](obj, dt). Every actor (players, enemies, shots, chests, gimmicks) is updated
// here, so the hook below is the generated body copied verbatim with one change: the dt handed
// to an enemy is multiplied by the tier's enemy speed. Everything an enemy does (walking,
// animation, attack wind-ups, projectiles it spawns with its own timers) runs faster; players
// and everything else keep the real dt.

#include "generated/default/harmonyrecomp_init.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>
#include <mutex>
#include <string>
#include <unordered_map>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/logging.h>

#include "enemy_speed.h"
#include "boss_hud.h"
#include "curses.h"
#include "fps_probe.h"
#include "frame_step.h"
#include "endless.h"
#include "party_scale.h"
#include "practice.h"
#include "rival.h"
#include "sorin_crush.h"
#include "sorin_lift.h"
#include "sorin_moves.h"
#include "mod_tiers.h"

namespace {

// Enemy objects (base game and DLC, bosses included) keep a pointer at +192 to their 96-byte
// EnemyParam record, whose codename sits at +80 (found by logging every object class the loop
// updates). Players, shots, chests and gimmicks have nothing there.
constexpr uint32_t kEnemyParamPtrOff = 192u;
constexpr uint32_t kRecordNameOff = 80u;

enum class Kind : uint8_t { kUnknown, kEnemy, kOther };
struct ClassInfo {
  Kind kind = Kind::kUnknown;
  uint8_t misses = 0;
};

std::mutex g_mutex;
std::unordered_map<uint32_t, ClassInfo> g_classes;  // by vtable

bool Readable(const void* p, size_t len) {
  // A copy that may fail, not VirtualQuery: that one is slow in the emulator's 4 GB block (3 FPS with
  // an enemy tracked every frame).
  static thread_local std::vector<uint8_t> buf;
  if (buf.size() < len) buf.resize(len);
  SIZE_T got = 0;
  return ReadProcessMemory(GetCurrentProcess(), p, buf.data(), len, &got) && got == len;
}

bool LooksLikeCodename(const uint8_t* p, std::string* out) {
  size_t n = 0;
  while (n < 16 && p[n] != 0) {
    const uint8_t c = p[n];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
      return false;
    ++n;
  }
  if (n < 2 || n >= 16) return false;
  out->assign(reinterpret_cast<const char*>(p), n);
  return true;
}

// Classifies an object's class once (by vtable). An object seen before its record pointer is set
// gets a few more looks before the class is called "not an enemy".
bool IsEnemy(uint8_t* base, uint32_t obj, uint32_t vt) {
  {
    std::lock_guard lock(g_mutex);
    auto it = g_classes.find(vt);
    if (it != g_classes.end() && it->second.kind != Kind::kUnknown) {
      return it->second.kind == Kind::kEnemy;
    }
  }
  bool enemy = false;
  std::string name;
  if (obj != 0 && obj < 0xA0000000u && Readable(base + obj, kEnemyParamPtrOff + 4)) {
    const uint32_t rec =
        __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + obj + kEnemyParamPtrOff));
    if (rec >= 0x40000000u && rec < 0xA0000000u && Readable(base + rec, 96) &&
        LooksLikeCodename(base + rec + kRecordNameOff, &name)) {
      enemy = true;
    }
  }
  std::lock_guard lock(g_mutex);
  auto& ci = g_classes[vt];
  if (enemy) {
    ci.kind = Kind::kEnemy;
    REXLOG_INFO("[mod] Enemy speed: class {:#x} is an enemy ({})", vt, name);
  } else if (++ci.misses >= 8) {
    ci.kind = Kind::kOther;
  }
  return enemy;
}

// Lookups of a world object by class (vtable, static in the exe) and the position it keeps at
// pos_off (chests +232, shutters +240, levers +256 = top-left of their box).
std::mutex g_find_mutex;
struct FindRequest {
  uint32_t vt = 0, pos_off = 0;
  float x = 0.0f, y = 0.0f;
  uint32_t found = 0;
};
std::vector<FindRequest> g_find;
std::atomic<bool> g_find_pending{false};

float LoadF32(uint8_t* base, uint32_t addr) {
  const uint32_t bits = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + addr));
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

bool At(uint8_t* base, uint32_t obj, uint32_t pos_off, float x, float y) {
  return std::fabs(LoadF32(base, obj + pos_off) - x) <= 4.0f &&
         std::fabs(LoadF32(base, obj + pos_off + 4u) - y) <= 4.0f;
}

void MatchFindRequests(uint8_t* base, uint32_t obj, uint32_t vt) {
  if (obj == 0 || obj >= 0xA0000000u) return;
  std::lock_guard lock(g_find_mutex);
  bool pending = false;
  for (auto& r : g_find) {
    if (r.found == 0 && r.vt == vt && At(base, obj, r.pos_off, r.x, r.y)) {
      r.found = obj;
      REXLOG_INFO("[mod] Found object {:#x} (class {:#x}) at ({:.0f}, {:.0f})", obj, vt, r.x, r.y);
    }
    pending = pending || r.found == 0;
  }
  if (!pending) g_find_pending.store(false);
}

// Test bed: one pass of the loop logs every object holding the float pair (x, y) at any offset.
std::atomic<int> g_scan_armed{0};
float g_scan_x = 0.0f, g_scan_y = 0.0f, g_scan_r = 0.0f;

void ScanObject(uint8_t* base, uint32_t obj, uint32_t vt) {
  if (obj == 0 || obj >= 0xA0000000u) return;
  for (uint32_t off = 0; off + 8 <= 0x600; off += 4) {
    const float x = LoadF32(base, obj + off), y = LoadF32(base, obj + off + 4);
    if (std::fabs(x - g_scan_x) <= g_scan_r && std::fabs(y - g_scan_y) <= g_scan_r) {
      REXLOG_INFO("[mod] Scan: obj {:#x} vt {:#x} update {:#x} has ({:.0f}, {:.0f}) at +{}", obj, vt,
                  __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + vt + 16)), x, y, off);
    }
  }
}

// Test bed: one pass of the loop logs enemy objects (record + object bytes, and 0x200 bytes
// behind every pointer the object holds), so the HP fields can be found by diffing dumps taken
// before and after the boss is hit. g_track_name keeps the live position of one enemy.
std::atomic<int> g_dump_armed{0};
std::atomic<int> g_dump_seq{0};
std::mutex g_dump_mutex;
std::string g_dump_filter;  // codename, empty = every enemy
uint32_t g_dump_len = 0x800;
bool g_dump_follow = false;
std::string g_track_name;
std::atomic<bool> g_tracking{false};
float g_track_x = 0.0f, g_track_y = 0.0f;
bool g_track_valid = false;
float g_track_hp = 0.0f;  // test bed: enemies of that name are kept at this HP, and the first one seen stays where it is
uint32_t g_track_obj = 0;
float g_track_pin = 0.0f;

constexpr uint32_t kEnemyPosOff = 88u;  // x, y floats (bot probe 2026-12-19)

std::string Hex(const uint8_t* p, uint32_t n) {
  static const char* kHex = "0123456789abcdef";
  std::string out;
  out.reserve(n * 2);
  for (uint32_t i = 0; i < n; ++i) {
    out += kHex[p[i] >> 4];
    out += kHex[p[i] & 15];
  }
  return out;
}

bool EnemyName(uint8_t* base, uint32_t obj, std::string* name) {
  if (obj == 0 || obj >= 0xA0000000u || !Readable(base + obj, kEnemyParamPtrOff + 4)) return false;
  const uint32_t rec = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + obj + kEnemyParamPtrOff));
  return rec >= 0x40000000u && rec < 0xA0000000u && Readable(base + rec, 96) &&
         LooksLikeCodename(base + rec + kRecordNameOff, name);
}

void DumpEnemy(uint8_t* base, uint32_t obj, uint32_t vt, int seq) {
  std::string name;
  if (!EnemyName(base, obj, &name)) return;
  std::string filter;
  uint32_t len;
  bool follow;
  {
    std::lock_guard lock(g_dump_mutex);
    filter = g_dump_filter;
    len = g_dump_len;
    follow = g_dump_follow;
  }
  if (!filter.empty() && name != filter) return;
  if (!Readable(base + obj, len)) len = 0x800;
  if (!Readable(base + obj, len)) return;
  const uint32_t rec = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + obj + kEnemyParamPtrOff));
  REXLOG_INFO("[test] enemy dump {} obj={:#x} vt={:#x} name={} rec={:#x} rec_hex={} obj_hex={}", seq, obj,
              vt, name, rec, Hex(base + rec, 96), Hex(base + obj, len));
  if (!follow) return;
  for (uint32_t off = 0; off + 4 <= len; off += 4) {
    const uint32_t ptr = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + obj + off));
    if (ptr < 0x40000000u || ptr >= 0x50000000u || ptr == obj || ptr == rec) continue;
    if (!Readable(base + ptr, 0x200)) continue;
    REXLOG_INFO("[test] enemy ptr {} obj={:#x} name={} off={} ptr={:#x} hex={}", seq, obj, name, off, ptr,
                Hex(base + ptr, 0x200));
  }
}

// Codename per enemy object for the boss HP bar, re-validated only when its record pointer
// changes (objects are reused), so the per-frame cost is one map lookup.
struct NameCache {
  uint32_t rec = 0;
  std::string name;
};
std::unordered_map<uint32_t, NameCache> g_names;  // game thread only

const std::string* CachedEnemyName(uint8_t* base, uint32_t obj) {
  if (obj == 0 || obj >= 0xA0000000u) return nullptr;
  const uint32_t rec = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + obj + kEnemyParamPtrOff));
  if (g_names.size() > 4096) g_names.clear();  // before taking a reference into the map
  auto& c = g_names[obj];
  if (c.rec != rec) {
    c.rec = rec;
    c.name.clear();
    if (!EnemyName(base, obj, &c.name)) c.name.clear();
  }
  return c.name.empty() ? nullptr : &c.name;
}

void TrackEnemy(uint8_t* base, uint32_t obj) {
  std::string name;
  if (!EnemyName(base, obj, &name)) return;
  std::lock_guard lock(g_dump_mutex);
  if (name != g_track_name) return;
  if (g_track_hp > 0.0f) {
    if (!g_track_obj && LoadF32(base, obj + 152u) > 0.0f) g_track_obj = obj, g_track_pin = LoadF32(base, obj + kEnemyPosOff);
    if (obj == g_track_obj) {
      uint32_t bits;
      std::memcpy(&bits, &g_track_pin, sizeof(bits));
      bits = __builtin_bswap32(bits);
      std::memcpy(base + obj + kEnemyPosOff, &bits, sizeof(bits));
    }
  }
  if (!g_track_obj || obj == g_track_obj) {
    g_track_x = LoadF32(base, obj + kEnemyPosOff);
    g_track_y = LoadF32(base, obj + kEnemyPosOff + 4u);
    g_track_valid = true;
  }
  if (g_track_hp > 0.0f) {
    uint32_t bits;
    std::memcpy(&bits, &g_track_hp, sizeof(bits));
    bits = __builtin_bswap32(bits);
    std::memcpy(base + obj + 152u, &bits, sizeof(bits));
    std::memcpy(base + obj + 156u, &bits, sizeof(bits));
  }
}

// Test bed: enemy clock (see EnemyClockStart). Off unless the test driver arms it.
struct ClockStat {
  std::vector<uint32_t> objs;
  uint64_t frames = 0;
  double real = 0.0, given = 0.0;
};
std::atomic<float> g_test_hold{1.0f};  // test bed only
std::atomic<bool> g_clock_armed{false};
std::mutex g_clock_mutex;
std::unordered_map<std::string, ClockStat> g_clock;  // by enemy codename, "" = everything else

void RecordClock(uint8_t* base, uint32_t obj, bool enemy, double real, double given) {
  std::string name;
  if (enemy && !EnemyName(base, obj, &name)) name = "?";
  std::lock_guard lock(g_clock_mutex);
  auto& st = g_clock[name];
  if (st.objs.size() < 256 && std::find(st.objs.begin(), st.objs.end(), obj) == st.objs.end()) {
    st.objs.push_back(obj);
  }
  ++st.frames;
  st.real += real;
  st.given += given;
}

}  // namespace

namespace harmony::world {

void TestEnemyHold(float mult) { g_test_hold.store(mult, std::memory_order_relaxed); }

void EnemyClockStart() {
  std::lock_guard lock(g_clock_mutex);
  g_clock.clear();
  g_clock_armed.store(true);
}

std::string EnemyClockStop() {
  g_clock_armed.store(false);
  std::lock_guard lock(g_clock_mutex);
  std::string out;
  double er = 0.0, eg = 0.0;
  size_t eobjs = 0;
  for (const auto& [name, st] : g_clock) {
    if (name.empty()) continue;
    er += st.real;
    eg += st.given;
    eobjs += st.objs.size();
    out += fmt::format(" {}:{}obj/{}f/x{:.3f}", name, st.objs.size(), st.frames,
                       st.real > 0.0 ? st.given / st.real : 0.0);
  }
  const auto it = g_clock.find("");
  const double orat = (it != g_clock.end() && it->second.real > 0.0) ? it->second.given / it->second.real : 0.0;
  const size_t oobjs = it != g_clock.end() ? it->second.objs.size() : 0;
  return fmt::format("enemies {} ratio {:.3f} others {} ratio {:.3f} speed {:.2f} |{}", eobjs,
                     er > 0.0 ? eg / er : 0.0, oobjs, orat, harmony::mod_tiers::TierEnemySpeed(), out);
}

void DebugDumpEnemies(const std::string& filter, uint32_t len, bool follow) {
  {
    std::lock_guard lock(g_dump_mutex);
    g_dump_filter = filter;
    g_dump_len = std::clamp<uint32_t>(len & ~3u, 0x100u, 0x4000u);
    g_dump_follow = follow;
  }
  g_dump_seq.fetch_add(1);
  g_dump_armed.store(1);
}

void DebugTrackEnemy(const std::string& name) {
  std::lock_guard lock(g_dump_mutex);
  g_track_name = name;
  g_track_valid = false;
  g_track_obj = 0;
  g_tracking.store(!name.empty());
}

void DebugTrackedEnemyHp(float hp) {
  std::lock_guard lock(g_dump_mutex);
  g_track_hp = hp;
}

bool DebugTrackedEnemyPos(float* x, float* y) {
  std::lock_guard lock(g_dump_mutex);
  if (!g_track_valid) return false;
  *x = g_track_x;
  *y = g_track_y;
  return true;
}

void DebugScanNear(float x, float y, float r) {
  g_scan_x = x;
  g_scan_y = y;
  g_scan_r = r;
  g_scan_armed.store(10);
}

uint32_t FindObject(uint32_t vt, uint32_t pos_off, float x, float y) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return 0;
  auto u32 = [&](uint32_t addr) -> uint32_t {
    const auto* p = mem->TranslateVirtual<const uint8_t*>(addr);
    return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
  };
  auto f32 = [&](uint32_t addr) {
    const uint32_t bits = u32(addr);
    float v;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
  };
  std::lock_guard lock(g_find_mutex);
  for (auto& r : g_find) {
    if (r.vt != vt || r.pos_off != pos_off || r.x != x || r.y != y) continue;
    // Objects are freed when a stage ends: only trust one that is still that class, there.
    if (r.found != 0 && u32(r.found) == vt && std::fabs(f32(r.found + pos_off) - x) <= 4.0f &&
        std::fabs(f32(r.found + pos_off + 4u) - y) <= 4.0f) {
      return r.found;
    }
    r.found = 0;
    g_find_pending.store(true);
    return 0;
  }
  g_find.push_back({vt, pos_off, x, y, 0});
  g_find_pending.store(true);
  return 0;
}

}  // namespace harmony::world

REX_HOOK_RAW(sub_825BEF78) {
  REX_FUNC_PROLOGUE();
  uint32_t ea{};
  harmony::sorin_crush::OnStep(static_cast<float>(ctx.f1.f64));
  harmony::frame_step::OnFrame(ctx.f1.f64);  // framerate_fixes.cpp
  harmony::rival::OnWorldStep(ctx, base, static_cast<float>(ctx.f1.f64));
  const float speed = harmony::mod_tiers::TierEnemySpeed() * harmony::endless::EnemySpeedMult() *
                      harmony::sorin_crush::EnemyClock() * harmony::curses::EnemySpeed(harmony::curses::Active(base)) *
                      harmony::practice::EnemyClock() *
                      g_test_hold.load(std::memory_order_relaxed);
  harmony::party_scale::OnUpdateLoop(base);
  const float party_boss = harmony::party_scale::BossMult();
  const bool endless_hp = harmony::endless::HpTracking();
  bool scan = false;
  if (g_scan_armed.load(std::memory_order_relaxed) > 0) scan = g_scan_armed.fetch_sub(1) > 0;
  const bool boss_hp = harmony::boss_hud::Wanted();
  const bool sorin_aim = harmony::sorin_moves::WantsEnemies();
  const bool dump = g_dump_armed.load(std::memory_order_relaxed) > 0 && g_dump_armed.exchange(0) > 0;
  const int dump_seq = g_dump_seq.load(std::memory_order_relaxed);
  ctx.r12.u64 = ctx.lr;
  ctx.lr = 0x825BEF80;
  __savegprlr_29(ctx, base);
  ctx.fpscr.disableFlushMode();
  REX_STORE_U64(ctx.r1.u32 + -40, ctx.f31.u64);
  ea = -128 + ctx.r1.u32;
  REX_STORE_U32(ea, ctx.r1.u32);
  ctx.r1.u32 = ea;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r3.u32 + 200);
  ctx.r30.u64 = ctx.r3.u64;
  ctx.f31.f64 = ctx.f1.f64;
  ctx.r11.u64 = REX_LOAD_U32(ctx.r10.u32 + 0);
  ctx.cr6.compare<uint32_t>(ctx.r11.u32, ctx.r10.u32, ctx.xer);
  REX_STORE_U32(ctx.r1.u32 + 80, ctx.r11.u32);
  if (ctx.cr6.eq) goto loc_825BF05C;
  ctx.r29.s64 = -2104360960;
  ctx.r31.u64 = REX_LOAD_U32(ctx.r29.u32 + -9784);
loc_825BEFAC:
  ctx.r9.u64 = REX_LOAD_U32(ctx.r11.u32 + 16);
  ctx.r3.s64 = 0;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r30.u32 + 172);
  ctx.r11.u64 = __builtin_rotateleft64(ctx.r9.u32 | (ctx.r9.u64 << 32), 4) & 0xFFFF0;
  ctx.r11.u64 = ctx.r11.u64 + ctx.r10.u64;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r11.u32 + 0);
  ctx.cr6.compare<uint32_t>(ctx.r10.u32, ctx.r9.u32, ctx.xer);
  if (!ctx.cr6.eq) goto loc_825BEFD0;
  ctx.r3.u64 = REX_LOAD_U32(ctx.r11.u32 + 4);
loc_825BEFD0:
  ctx.cr6.compare<uint32_t>(ctx.r31.u32, 0, ctx.xer);
  if (ctx.cr6.eq) goto loc_825BEFE8;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r31.u32 + 220);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  ctx.r11.s64 = 1;
  if (!ctx.cr0.eq) goto loc_825BEFEC;
loc_825BEFE8:
  ctx.r11.s64 = 0;
loc_825BEFEC:
  ctx.r11.u64 = ctx.r11.u32 & 0xFF;
  ctx.cr0.compare<int32_t>(ctx.r11.s32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF008;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r3.u32 + 23);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF008;
  ctx.r11.s64 = 1;
  REX_STORE_U8(ctx.r3.u32 + 23, ctx.r11.u8);
loc_825BF008:
  ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 12);
  ctx.r11.u64 = ctx.r11.u32 & 0x1;
  ctx.cr0.compare<int32_t>(ctx.r11.s32, 0, ctx.xer);
  if (ctx.cr0.eq) goto loc_825BF044;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r3.u32 + 22);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF044;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r3.u32 + 23);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF044;
  ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 0);
  ctx.fpscr.disableFlushMode();
  ctx.f1.f64 = ctx.f31.f64;
  if (g_find_pending.load(std::memory_order_relaxed)) MatchFindRequests(base, ctx.r3.u32, ctx.r11.u32);
  if (scan && Readable(base + ctx.r3.u32, 0x600)) ScanObject(base, ctx.r3.u32, ctx.r11.u32);
  if (dump && IsEnemy(base, ctx.r3.u32, ctx.r11.u32)) DumpEnemy(base, ctx.r3.u32, ctx.r11.u32, dump_seq);
  // Endless: scale this enemy's HP before anything reads it (the boss bar, the damage meter).
  // Party-size boss scaling rides the same tracking, bosses only (party_scale.h).
  if (endless_hp && IsEnemy(base, ctx.r3.u32, ctx.r11.u32)) {
    float extra = 1.0f;
    if (party_boss != 1.0f) {
      const std::string* name = CachedEnemyName(base, ctx.r3.u32);
      if (name && harmony::party_scale::IsBoss(*name)) extra = party_boss;
    }
    harmony::endless::OnEnemyUpdate(base, ctx.r3.u32, extra);
  }
  if (sorin_aim && IsEnemy(base, ctx.r3.u32, ctx.r11.u32)) {
    harmony::sorin_moves::OnEnemyUpdate(ctx.r3.u32);
  }
  if (boss_hp && IsEnemy(base, ctx.r3.u32, ctx.r11.u32)) {
    if (const std::string* name = CachedEnemyName(base, ctx.r3.u32)) {
      harmony::boss_hud::OnEnemyUpdate(base, ctx.r3.u32, *name);
    }
  }
  if (g_tracking.load(std::memory_order_relaxed) && IsEnemy(base, ctx.r3.u32, ctx.r11.u32)) {
    TrackEnemy(base, ctx.r3.u32);
  }
  {  // own scope: the gotos to loc_825BF044 / loc_825BF05C must not cross these initializations
    const bool clock = g_clock_armed.load(std::memory_order_relaxed);
    const bool enemy = (speed != 1.0f || clock) && IsEnemy(base, ctx.r3.u32, ctx.r11.u32);
    if (speed != 1.0f && enemy) {
      ctx.f1.f64 = static_cast<double>(static_cast<float>(ctx.f31.f64) * speed);
    }
    if (clock) RecordClock(base, ctx.r3.u32, enemy, ctx.f31.f64, ctx.f1.f64);
  }
  uint32_t lifted;  // up in the air with Sorin's rising cut
  lifted = 0u;
  if (harmony::sorin_lift::Wanted() && IsEnemy(base, ctx.r3.u32, ctx.r11.u32)) {
    const float share = harmony::sorin_lift::Before(ctx.r3.u32, CachedEnemyName(base, ctx.r3.u32), static_cast<float>(ctx.f31.f64));
    if (share != 1.0f) {
      ctx.f1.f64 = static_cast<double>(static_cast<float>(ctx.f31.f64) * share);
      lifted = ctx.r3.u32;
    }
  }
  {  // own scope, as above
    if (harmony::fps_probe::HurtNow(base, ctx.r3.u32, ctx.r11.u32)) {  // test bed, off unless asked for
      const PPCContext saved = ctx;
      ctx.ctr.u64 = REX_LOAD_U32(ctx.r11.u32 + 132);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      ctx = saved;
    }
    harmony::fps_probe::Before(base, ctx.r3.u32, ctx.r11.u32, ctx.f1.f64);  // test bed, off unless started
    ctx.r11.u64 = REX_LOAD_U32(ctx.r11.u32 + 16);
    ctx.ctr.u64 = ctx.r11.u64;
    ctx.lr = 0x825BF040;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    harmony::fps_probe::After(base);
    if (lifted) harmony::sorin_lift::After(lifted);
  }
  ctx.r31.u64 = REX_LOAD_U32(ctx.r29.u32 + -9784);
loc_825BF044:
  ctx.r3.s64 = ctx.r1.s64 + 80;
  ctx.lr = 0x825BF04C;
  sub_825B65C0(ctx, base);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r30.u32 + 200);
  ctx.r11.u64 = REX_LOAD_U32(ctx.r1.u32 + 80);
  ctx.cr6.compare<uint32_t>(ctx.r11.u32, ctx.r10.u32, ctx.xer);
  if (!ctx.cr6.eq) goto loc_825BEFAC;
loc_825BF05C:
  ctx.r1.s64 = ctx.r1.s64 + 128;
  ctx.fpscr.disableFlushMode();
  ctx.f31.u64 = REX_LOAD_U64(ctx.r1.u32 + -40);
  __restgprlr_29(ctx, base);
  return;
}
