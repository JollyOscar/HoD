// Test bed: finds game logic that counts frames instead of time (see fps_probe.h).

#include "fps_probe.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <rex/logging.h>

namespace {

using Clock = std::chrono::steady_clock;

constexpr size_t kSamples = 16;          // changes kept per field (old, new)
constexpr size_t kFieldsPerClass = 4096;
constexpr size_t kClasses = 1024;
constexpr size_t kObjsPerClass = 64;
constexpr uint32_t kEnemyParamPtrOff = 192u;  // as in enemy_speed.cpp
constexpr uint32_t kRecordNameOff = 80u;

struct Field {
  uint32_t changes = 0;
  std::vector<std::pair<uint32_t, uint32_t>> samples;
};

struct Class {
  uint32_t update = 0;  // vtable[4], the update function
  std::string name;     // enemy codename, if it is one
  uint64_t calls = 0;
  double dt = 0.0;
  std::vector<uint32_t> objs;
  std::map<uint32_t, Field> fields;  // by offset
};

std::atomic<bool> g_on{false};
std::mutex g_mutex;  // the tables below (game thread writes, test thread reads at the end)
std::string g_label;
harmony::fps_probe::Options g_opt;
Clock::time_point g_until;
Clock::time_point g_started;
uint64_t g_skipped = 0;  // objects left out (unreadable, freed during their update, tables full)
std::unordered_map<uint32_t, Class> g_classes;  // by vtable

// The object being updated (game thread only).
uint32_t g_obj = 0, g_vt = 0, g_len = 0;
double g_dt = 0.0;
std::vector<uint8_t> g_before, g_after;
std::unordered_map<uint32_t, Clock::time_point> g_hurt;  // last time per object

// Motion: one row per object and update.
constexpr uint32_t kEnemyPosOff = 88u, kShotPosOff = 44u, kObjIdOff = 4u;
constexpr size_t kMaxCsv = 64u << 20;
std::string g_csv;

uint32_t U32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}

// Copies up to want bytes from p, fewer at the end of readable memory; returns how many. A copy that may
// fail, not VirtualQuery: that one walks the emulator's 4 GB block and took the game to 3 FPS here.
uint32_t Read(const void* p, uint32_t want, std::vector<uint8_t>& out) {
  want &= ~3u;
  while (want >= 4u) {
    if (out.size() < want) out.resize(want);
    SIZE_T got = 0;
    if (ReadProcessMemory(GetCurrentProcess(), p, out.data(), want, &got) && got == want) return want;
    want = (want / 2u) & ~3u;
  }
  return 0;
}

bool ReadU32(const void* p, uint32_t* v) {
  uint32_t raw = 0;
  SIZE_T got = 0;
  if (!ReadProcessMemory(GetCurrentProcess(), p, &raw, 4, &got) || got != 4) return false;
  *v = __builtin_bswap32(raw);
  return true;
}

std::string Codename(uint8_t* base, uint32_t obj) {
  uint32_t rec = 0;
  uint8_t s[16];
  SIZE_T got = 0;
  if (!ReadU32(base + obj + kEnemyParamPtrOff, &rec) || rec < 0x40000000u || rec >= 0xA0000000u) return {};
  if (!ReadProcessMemory(GetCurrentProcess(), base + rec + kRecordNameOff, s, sizeof(s), &got) || got != sizeof(s)) return {};
  std::string out;
  for (size_t n = 0; n < 16 && s[n]; ++n) {
    const uint8_t c = s[n];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return {};
    out += static_cast<char>(c);
  }
  return out.size() >= 2 && out.size() < 16 ? out : std::string{};
}

float F32(uint32_t bits) {
  float v;
  std::memcpy(&v, &bits, 4);
  return v;
}

std::string Hex8(uint32_t v) { return fmt::format("{:08x}", v); }

// Writes the result lines; g_mutex held.
std::string Report() {
  const double secs = std::chrono::duration<double>(Clock::now() - g_started).count();
  size_t fields = 0;
  for (const auto& [vt, c] : g_classes) {
    REXLOG_INFO("[test] fps_probe {} class vt={:#x} update={:#x} name={} objs={} calls={} dt={:.6f}", g_label, vt,
                c.update, c.name.empty() ? "-" : c.name, c.objs.size(), c.calls, c.dt);
    for (const auto& [off, f] : c.fields) {
      if (f.changes < 4) continue;  // set once (spawn, state change): not a per-frame step
      std::string s;
      for (const auto& [a, b] : f.samples) s += (s.empty() ? "" : ",") + Hex8(a) + ":" + Hex8(b);
      REXLOG_INFO("[test] fps_probe {} field vt={:#x} off={} changes={} s={}", g_label, vt, off, f.changes, s);
      ++fields;
    }
  }
  const std::string sum = fmt::format("{} seconds {:.1f} classes {} fields {} skipped {}", g_label, secs,
                                      g_classes.size(), fields, g_skipped);
  if (g_opt.motion) {
    std::ofstream(fmt::format("fps_motion_{}.csv", g_label), std::ios::binary) << g_csv;
    g_csv.clear();
    g_csv.shrink_to_fit();
  }
  REXLOG_INFO("[test] fps_probe {} end", sum);
  return sum;
}

}  // namespace

namespace harmony::fps_probe {

void Start(const std::string& label, double seconds, const Options& options) {
  std::lock_guard lock(g_mutex);
  g_classes.clear();
  g_label = label.empty() ? "probe" : label;
  g_opt = options;
  g_opt.bytes = std::clamp<uint32_t>(g_opt.bytes & ~3u, 0x200u, 0x10000u);
  g_opt.enemy_bytes = std::clamp<uint32_t>(g_opt.enemy_bytes & ~3u, g_opt.bytes, 0x20000u);
  g_skipped = 0;
  g_hurt.clear();
  g_csv.clear();
  if (g_opt.motion) {
    g_csv = "ms,dt,vt,obj,id,enemy,x,y";
    for (size_t i = 0; i < std::max(g_opt.watch.size(), g_opt.watch_shot.size()); ++i) g_csv += fmt::format(",w{}", i);
    g_csv += "\n";
  }
  g_started = Clock::now();
  g_until = g_started + std::chrono::milliseconds(static_cast<int64_t>(seconds * 1000.0));
  g_on.store(true);
  REXLOG_INFO("[test] fps_probe {} start seconds={:.1f} name={} bytes={} enemy_bytes={}", g_label, seconds,
              g_opt.name.empty() ? "-" : g_opt.name, g_opt.bytes, g_opt.enemy_bytes);
}

std::string Stop() {
  std::lock_guard lock(g_mutex);
  if (g_on.exchange(false)) return Report();
  return g_label + " ended";
}

bool Running() { return g_on.load(std::memory_order_relaxed); }

void Before(uint8_t* base, uint32_t obj, uint32_t vt, double dt) {
  g_obj = 0;
  if (!g_on.load(std::memory_order_relaxed)) return;
  uint32_t want = 0;
  {
    // g_until and the options are written by Start on the test thread: read them under the lock.
    std::lock_guard lock(g_mutex);
    if (!g_on.load(std::memory_order_relaxed)) return;
    if (Clock::now() >= g_until) {
      g_on.store(false);
      Report();
      return;
    }
    if (obj == 0 || obj >= 0xA0000000u) return;
    want = g_opt.bytes;
    if (!g_opt.name.empty()) {
      // Only look the codename up for classes that may be the enemy (a class has one codename).
      auto it = g_classes.find(vt);
      if (it == g_classes.end() || it->second.name == g_opt.name) want = g_opt.enemy_bytes;
    }
  }
  const uint32_t len = Read(base + obj, want, g_before);
  if (len < 16) return;
  g_obj = obj, g_vt = vt, g_len = len, g_dt = dt;
}

void After(uint8_t* base) {
  if (g_obj == 0) return;
  const uint32_t obj = g_obj;
  g_obj = 0;
  std::lock_guard lock(g_mutex);
  if (!g_on.load(std::memory_order_relaxed)) return;
  // Freed or reused during its own update (a shot that hit): its bytes say nothing.
  if (Read(base + obj, g_len, g_after) < g_len || U32(g_after.data()) != g_vt) {
    ++g_skipped;
    return;
  }
  auto it = g_classes.find(g_vt);
  if (it == g_classes.end()) {
    if (g_classes.size() >= kClasses) {
      ++g_skipped;
      return;
    }
    it = g_classes.emplace(g_vt, Class{}).first;
    Class& c = it->second;
    ReadU32(base + g_vt + 16, &c.update);
    c.name = Codename(base, obj);
  }
  Class& c = it->second;
  ++c.calls;
  c.dt += g_dt;
  if (c.objs.size() < kObjsPerClass && std::find(c.objs.begin(), c.objs.end(), obj) == c.objs.end()) {
    c.objs.push_back(obj);
  }
  const uint8_t* now = g_after.data();
  if (g_opt.motion && g_csv.size() < kMaxCsv && g_len >= 0x100u) {
    const uint32_t pos = c.name.empty() ? kShotPosOff : kEnemyPosOff;
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - g_started).count();
    g_csv += fmt::format("{:.3f},{:.6f},{:x},{:x},{},{},{:.4f},{:.4f}", ms, g_dt, g_vt, obj, U32(now + kObjIdOff),
                         c.name.empty() ? "-" : c.name, F32(U32(now + pos)), F32(U32(now + pos + 4)));
    if (c.name.empty() || c.name == g_opt.name) {
      for (uint32_t off : c.name.empty() ? g_opt.watch_shot : g_opt.watch) {
        g_csv += off + 4 <= g_len ? "," + Hex8(U32(now + off)) : std::string(",");
      }
    }
    g_csv += '\n';
  }
  if (!g_opt.fields) return;
  for (uint32_t off = 4; off + 4 <= g_len; off += 4) {  // +0 is the vtable
    if (std::memcmp(g_before.data() + off, now + off, 4) == 0) continue;
    auto f = c.fields.find(off);
    if (f == c.fields.end()) {
      if (c.fields.size() >= kFieldsPerClass) continue;
      f = c.fields.emplace(off, Field{}).first;
    }
    ++f->second.changes;
    if (f->second.samples.size() < kSamples) {
      f->second.samples.emplace_back(U32(g_before.data() + off), U32(now + off));
    }
  }
}

bool HurtNow(uint8_t* base, uint32_t obj, uint32_t vt) {
  if (!g_on.load(std::memory_order_relaxed)) return false;
  std::lock_guard lock(g_mutex);
  if (g_opt.hurt_ms == 0) return false;
  const auto it = g_classes.find(vt);
  if (it == g_classes.end() || it->second.name.empty() || it->second.name != g_opt.name) return false;
  const auto now = Clock::now();
  const auto [last, first] = g_hurt.try_emplace(obj, now);
  if (!first && now - last->second < std::chrono::milliseconds(g_opt.hurt_ms)) return false;
  last->second = now;
  return true;
}

}  // namespace harmony::fps_probe
