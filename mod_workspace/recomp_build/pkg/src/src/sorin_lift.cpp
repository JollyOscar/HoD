#include "sorin_lift.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "guest_mem.h"
#include "sorin_lift_core.h"
#include "sorin_moves.h"
#include "testbot.h"

namespace harmony::sorin_lift {
namespace {

using Clock = std::chrono::steady_clock;
namespace core = harmony::sorin::lift;

constexpr uint32_t kHandle = 4u, kX = 88u, kY = 92u, kHp = 152u, kRecord = 192u, kIsBoss = 236u, kDying = 466u, kNumber = 552u;
constexpr uint32_t kRecordName = 80u;

uint8_t* At(uint32_t a) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(a); }
uint32_t U32(uint32_t a) { return rex::memory::load_and_swap<uint32_t>(At(a)); }
uint16_t U16(uint32_t a) { return rex::memory::load_and_swap<uint16_t>(At(a)); }
float F32(uint32_t a) {
  const uint32_t bits = U32(a);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}
void PutF32(uint32_t a, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof(bits));
  rex::memory::store_and_swap<uint32_t>(At(a), bits);
}

struct Entry {
  core::Lift lift;
  uint32_t handle = 0;
  float x = 0, y = 0;  // where it stood
  bool own = false;
  float top = 0, age = 0;
  Clock::time_point at{};  // last step
};
struct Remote {
  Caught who;
  float t = 0, cap = 0;
  Clock::time_point at{};
};
std::mutex g_mutex;
std::unordered_map<uint32_t, Entry> g_up;
std::vector<Remote> g_remote;
std::atomic<int> g_busy{0};

void Refresh() { g_busy.store(static_cast<int>(g_up.size() + g_remote.size()), std::memory_order_relaxed); }

bool CanGo(uint32_t enemy, std::string_view name) {
  return *At(enemy + kIsBoss) == 0u && *At(enemy + kDying) == 0u && F32(enemy + kHp) > 0.0f && !name.empty() && !core::Stays(name);
}

// Under the mutex.
void Begin(uint32_t enemy, float t, float cap, bool own, std::string_view name) {
  const uint32_t handle = U32(enemy + kHandle);
  Entry& e = g_up[enemy];
  const bool fresh = e.handle != handle;
  if (fresh) {
    e = {};
    e.handle = handle;
    e.x = F32(enemy + kX);
    e.y = F32(enemy + kY);
  }
  e.own = own;
  e.at = Clock::now();
  e.lift.Catch(t, cap);
  if (fresh && harmony::testbot::Active()) {
    REXLOG_INFO("[test] lift: {} number {} caught {} at {:.3f} s, stood at ({:.0f}, {:.1f})", name, U16(enemy + kNumber), own ? "here" : "by a friend",
                t, F32(enemy + kX), e.y);
  }
}

}  // namespace

bool Catch(uint32_t enemy, float t, float cap, Caught* out) {
  if (!harmony::guest::IsEnemy(enemy)) return false;  // a shot that can be destroyed: no record, no name
  const uint32_t rec = U32(enemy + kRecord);
  if (rec < 0x10000u || rec >= 0xF0000000u) return false;
  const char* p = reinterpret_cast<const char*>(At(rec + kRecordName));
  const std::string_view name(p, strnlen(p, 16));
  if (!CanGo(enemy, name) || !std::isfinite(F32(enemy + kX)) || !std::isfinite(F32(enemy + kY))) return false;
  std::lock_guard lock(g_mutex);
  Begin(enemy, t, cap, true, name);
  *out = {U16(enemy + kNumber), F32(enemy + kX), g_up[enemy].y};
  Refresh();
  return true;
}

void OnRemote(const Caught& who, float t, float cap) {
  if (!(t >= 0.0f && t < 1.0f) || !(cap >= 0.0f)) return;
  std::lock_guard lock(g_mutex);
  if (g_remote.size() < 64) g_remote.push_back({who, t, cap, Clock::now()});
  Refresh();
}

bool Wanted() { return g_busy.load(std::memory_order_relaxed) > 0; }

float Before(uint32_t enemy, const std::string* codename, float dt) {
  std::lock_guard lock(g_mutex);
  const auto now = Clock::now();
  if (!g_remote.empty()) {
    for (auto it = g_remote.begin(); it != g_remote.end();) {
      const bool same = codename && U16(enemy + kNumber) == it->who.number && std::fabs(F32(enemy + kX) - it->who.x) < 300.0f &&
                        std::fabs(F32(enemy + kY) - it->who.y) < 400.0f;
      if (same && CanGo(enemy, *codename)) Begin(enemy, it->t, it->cap, false, *codename);
      it = same || now - it->at > std::chrono::milliseconds(500) ? g_remote.erase(it) : it + 1;
    }
    std::erase_if(g_up, [&](const auto& kv) { return now - kv.second.at > std::chrono::seconds(30); });
    Refresh();
  }
  const auto it = g_up.find(enemy);
  if (it == g_up.end()) return 1.0f;
  Entry& e = it->second;
  // Left over from an earlier enemy, or the game stood still for long: then it comes down from where it is now.
  const bool late = now - e.at > std::chrono::seconds(2);
  if (e.handle != U32(enemy + kHandle) || (late && !e.lift.Resume(F32(enemy + kX) - e.x, e.y - F32(enemy + kY)))) {
    g_up.erase(it);
    Refresh();
    return 1.0f;
  }
  e.at = now;
  e.age += dt;
  float his = -1.0f;
  const bool on = e.own && harmony::sorin_moves::RiseTime(&his);
  const bool dead = *At(enemy + kDying) != 0u || !(F32(enemy + kHp) > 0.0f);
  const bool goes_on = !dead && e.lift.Step(dt, on ? his : -1.0f, e.own && !on);
  e.top = std::max(e.top, e.lift.h);
  if (!dead) {
    PutF32(enemy + kX, e.x);
    PutF32(enemy + kY, e.y - e.lift.h);
  }
  if (goes_on) return core::kTune.clock;
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] lift: number {} {} after {:.2f} s, top {:.0f}, at ({:.0f}, {:.1f})", U16(enemy + kNumber), dead ? "died up there" : "is down",
                e.age, e.top, F32(enemy + kX), F32(enemy + kY));
  }
  g_up.erase(it);
  Refresh();
  return 1.0f;
}

void After(uint32_t enemy) {  // what its own step made of its place does not count: some walk on however little time they get
  std::lock_guard lock(g_mutex);
  const auto it = g_up.find(enemy);
  if (it == g_up.end()) return;
  PutF32(enemy + kX, it->second.x);
  PutF32(enemy + kY, it->second.y - it->second.lift.h);
}

}  // namespace harmony::sorin_lift
