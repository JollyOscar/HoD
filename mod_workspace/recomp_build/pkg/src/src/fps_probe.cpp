// Test bed: finds game logic that counts frames instead of time (see fps_probe.h).

#include "fps_probe.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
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
std::string g_label, g_name;
uint32_t g_bytes = harmony::fps_probe::kBytes, g_enemy_bytes = harmony::fps_probe::kEnemyBytes;
Clock::time_point g_until;
Clock::time_point g_started;
uint64_t g_skipped = 0;  // objects left out (unreadable, freed during their update, tables full)
std::unordered_map<uint32_t, Class> g_classes;  // by vtable

// The object being updated (game thread only).
uint32_t g_obj = 0, g_vt = 0, g_len = 0;
double g_dt = 0.0;
std::vector<uint8_t> g_before;

uint32_t U32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}

// Readable length at p, up to want (0 if none).
uint32_t ReadableLen(const void* p, uint32_t want) {
  MEMORY_BASIC_INFORMATION mbi{};
  if (!VirtualQuery(p, &mbi, sizeof(mbi))) return 0;
  if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
  const auto end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
  const auto have = end - reinterpret_cast<uintptr_t>(p);
  return static_cast<uint32_t>(std::min<uintptr_t>(have, want)) & ~3u;
}

std::string Codename(uint8_t* base, uint32_t obj) {
  if (ReadableLen(base + obj, kEnemyParamPtrOff + 4) < kEnemyParamPtrOff + 4) return {};
  const uint32_t rec = U32(base + obj + kEnemyParamPtrOff);
  if (rec < 0x40000000u || rec >= 0xA0000000u || ReadableLen(base + rec, 96) < 96) return {};
  const uint8_t* s = base + rec + kRecordNameOff;
  std::string out;
  for (size_t n = 0; n < 16 && s[n]; ++n) {
    const uint8_t c = s[n];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return {};
    out += static_cast<char>(c);
  }
  return out.size() >= 2 && out.size() < 16 ? out : std::string{};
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
  REXLOG_INFO("[test] fps_probe {} end", sum);
  return sum;
}

}  // namespace

namespace harmony::fps_probe {

void Start(const std::string& label, double seconds, const std::string& name, uint32_t bytes,
           uint32_t enemy_bytes) {
  std::lock_guard lock(g_mutex);
  g_classes.clear();
  g_label = label.empty() ? "probe" : label;
  g_name = name;
  g_bytes = std::clamp<uint32_t>(bytes & ~3u, 0x100u, 0x10000u);
  g_enemy_bytes = std::clamp<uint32_t>(enemy_bytes & ~3u, g_bytes, 0x20000u);
  g_skipped = 0;
  g_started = Clock::now();
  g_until = g_started + std::chrono::milliseconds(static_cast<int64_t>(seconds * 1000.0));
  g_on.store(true);
  REXLOG_INFO("[test] fps_probe {} start seconds={:.1f} name={} bytes={} enemy_bytes={}", g_label, seconds,
              name.empty() ? "-" : name, g_bytes, g_enemy_bytes);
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
    // g_until, g_name and the sizes are written by Start on the test thread: read them under the lock.
    std::lock_guard lock(g_mutex);
    if (!g_on.load(std::memory_order_relaxed)) return;
    if (Clock::now() >= g_until) {
      g_on.store(false);
      Report();
      return;
    }
    if (obj == 0 || obj >= 0xA0000000u) return;
    want = g_bytes;
    if (!g_name.empty()) {
      // Only look the codename up for classes that may be the enemy (a class has one codename).
      auto it = g_classes.find(vt);
      if (it == g_classes.end() || it->second.name == g_name) want = g_enemy_bytes;
    }
  }
  const uint32_t len = ReadableLen(base + obj, want);
  if (len < 16) return;
  g_before.assign(base + obj, base + obj + len);
  g_obj = obj, g_vt = vt, g_len = len, g_dt = dt;
}

void After(uint8_t* base) {
  if (g_obj == 0) return;
  const uint32_t obj = g_obj;
  g_obj = 0;
  std::lock_guard lock(g_mutex);
  if (!g_on.load(std::memory_order_relaxed)) return;
  // Freed or reused during its own update (a shot that hit): its bytes say nothing.
  if (ReadableLen(base + obj, g_len) < g_len || U32(base + obj) != g_vt) {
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
    if (ReadableLen(base + g_vt, 20) == 20) c.update = U32(base + g_vt + 16);
    c.name = Codename(base, obj);
  }
  Class& c = it->second;
  ++c.calls;
  c.dt += g_dt;
  if (c.objs.size() < kObjsPerClass && std::find(c.objs.begin(), c.objs.end(), obj) == c.objs.end()) {
    c.objs.push_back(obj);
  }
  const uint8_t* now = base + obj;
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

}  // namespace harmony::fps_probe
