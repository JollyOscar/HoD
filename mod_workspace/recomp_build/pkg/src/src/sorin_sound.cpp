// See sorin_sound.h. Every voice line and sound effect of the game is a cue started by name in
// sub_82591818(name, 0) -> handle, -1 = none. Voices get there through sub_825993B0 (with a place) or
// sub_82599468, which first swap VX_ for VXJ_ by language. The names of Soma's lines carry the number of
// the player's slot (VX_SOM1_ATK1 alone or for the first player).

#include "sorin_sound.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/types.h>

#include "sorin_moves.h"
#include "sorin_sound_core.h"
#include "sorin_voice_core.h"
#include "testbot.h"
#include "weapon_sound.h"

extern "C" REX_FUNC(__imp__sub_82591818);

namespace harmony::sorin_sound {
namespace {

namespace ws = harmony::weapon_sound;
using Clock = std::chrono::steady_clock;

constexpr float kFriendClub = 0.5f;   // a friend's music is quieter than one's own
constexpr float kFriendAura = 0.6f;
constexpr uint32_t kClubKey = 1u;     // one loop for all taunting Sorins
constexpr int kPerfectLines[] = {5, 1, 5, 3};  // short grunts, mostly the low one
constexpr auto kCrushNames = std::chrono::milliseconds(1500);  // the name comes as the crush begins
constexpr float kHmphDelay = 0.28f;  // on the burst, as he throws his arms out; sorin_awaken.wav makes room for it

// The players seen in the last moments. The game steps its players on several threads: g_mutex guards
// them and whose music plays; every function below the namespace takes it.
std::mutex g_mutex;
struct Who {
  uint32_t player = 0;
  bool sorin = false, local = false;
  int slot = -1;
  float x = 0, y = 0;
  Clock::time_point at{};
  Clock::time_point crush_at{};  // began a dual crush with a Sorin in it
  // of a Sorin
  Lasting last;
  bool lasting_known = false;
  float taunting = 0;  // seconds
  harmony::sorin::AttackVoice attack;
  size_t perfects = 0;
};
std::array<Who, 8> g_who{};
uint32_t g_club_owner = 0;
Clock::time_point g_club_at{};

bool Fresh(const Who& w) { return w.player && Clock::now() - w.at < std::chrono::milliseconds(500); }
Who* Find(uint32_t player) {
  for (Who& w : g_who) {
    if (w.player == player && player) return &w;
  }
  return nullptr;
}
Who* Add(uint32_t player) {
  if (Who* w = Find(player)) return w;
  Who* old = &g_who[0];
  for (Who& w : g_who) {
    if (w.at < old->at) old = &w;
  }
  *old = {};
  old->player = player;
  return old;
}

void Say(Who& w, int line, float volume = 1.0f, float delay = 0.0f) {
  ws::PlayAt(ws::kSorinVoice + static_cast<uint32_t>(line), w.player, w.x, w.y, volume, delay);
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin voice {} for {}", harmony::sorin::kLineNames[line], w.local ? "him" : "a friend");
  }
}

// Whose line is it? The number in its name, else the only player here.
Who* Speaker(int slot) {
  if (slot > 0) {
    for (Who& w : g_who) {
      if (Fresh(w) && w.slot == slot - 1) return &w;
    }
  }
  Who* only = nullptr;
  for (Who& w : g_who) {
    if (!Fresh(w)) continue;
    if (only) return nullptr;
    only = &w;
  }
  return only;
}

// True: this was a line of Soma's that Sorin has dealt with.
bool TakeCue(std::string_view name) {
  harmony::sorin::Cue cue;
  if (!harmony::sorin::ParseSomaCue(name, &cue)) return false;
  std::lock_guard lock(g_mutex);
  Who* w = Speaker(cue.slot);
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] soma cue {}: speaker slot {}, sorin {}", name, w ? w->slot : -9, w && w->sorin);
  }
  if (!w || !w->sorin) return false;
  const bool crush = cue.line.starts_with("WAZA") && Clock::now() - w->crush_at < kCrushNames;
  const int line = crush ? harmony::sorin::kLineCrushStart : harmony::sorin::ClipFor(cue.line);
  if (!ws::Ready(ws::kSorinVoice + static_cast<uint32_t>(line < 0 ? harmony::sorin::kLineDeath : line))) return false;
  if (line < 0 || (harmony::sorin::IsAttackLine(line) && !w->attack.Speak() && !crush)) return true;
  Say(*w, line);
  return true;
}

// The cue to play in place of this one, empty = this one.
std::string CrushCue(std::string_view name) {
  harmony::sorin::CrushCry cry = harmony::sorin::CrushCryFor(name);
  if (cry.name.empty()) return {};
  std::lock_guard lock(g_mutex);
  const Who* w = Speaker(cry.slot);
  if (!w || Clock::now() - w->crush_at >= kCrushNames) return {};
  return std::move(cry.name);
}

}  // namespace

void OnPlayer(uint32_t player, bool sorin, bool local, int slot, float x, float y, float dt) {
  std::lock_guard lock(g_mutex);
  Who& w = *Add(player);
  if (w.sorin != sorin) w.last = {}, w.lasting_known = false;
  w.sorin = sorin;
  w.local = local;
  w.slot = slot;
  w.x = x;
  w.y = y;
  w.at = Clock::now();
  if (dt > 0.0f && dt < 0.25f) w.attack.Step(dt);
  if (local) ws::Listener(player, x, y);
}

void OnLasting(uint32_t player, bool local, const Lasting& now, float x, float y, float dt) {
  std::lock_guard lock(g_mutex);
  Who* w = Find(player);
  if (!w) return;
  const Lasting was = w->lasting_known ? w->last : now;
  w->last = now;
  w->lasting_known = true;
  if (now.awake) ws::KeepLoop(ws::kSorinAura, player, x, y, local ? 1.0f : kFriendAura, 0.0f);
  if (was.awake && !now.awake) Play(ws::kSorinAwakenEnd, player, x, y);
  if (!local && now.blades && !was.blades) Play(ws::kSorinBlades, player, x, y);

  if (!now.taunt) {
    w->taunting = 0.0f;
    return;
  }
  if (w->taunting <= 0.0f) Play(ws::kSorinSigh, player, x, y);
  w->taunting += std::max(dt, 0.0001f);
  // One Sorin leads the music: the one who has it, unless this PC's own player wants it.
  const auto t = Clock::now();
  const bool free = g_club_owner == player || t - g_club_at > std::chrono::milliseconds(150);
  if (!free && !local) return;
  if (g_club_owner != player && harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin club music for {}", local ? "him" : "a friend");
  }
  g_club_owner = player;
  g_club_at = t;
  ws::KeepLoop(ws::kSorinClub, kClubKey, x, y, local ? 1.0f : kFriendClub, w->taunting);
}

bool Play(uint32_t clip, uint32_t player, float x, float y, float delay) {
  const bool own = ws::Ready(clip);
  if (own) ws::PlayAt(clip, player, x, y, 1.0f, delay);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin sound {:#x}: {}", clip, own ? "his own" : "the game's");
  return own;
}

void Slash(uint32_t player, uint32_t weapon, uint32_t look, float x, float y) {
  const uint32_t n = harmony::sorin::SlashOf(weapon, look);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin slash weapon {} touch {}", weapon, n);
  ws::PlayAt(ws::kSorinSlash + n, player, x, y);
}

void Perfect(uint32_t player) {
  std::lock_guard lock(g_mutex);
  Who* w = Find(player);
  if (w && w->attack.Speak()) Say(*w, kPerfectLines[w->perfects++ % std::size(kPerfectLines)]);
}

bool Awaken(uint32_t player, float x, float y) {
  if (!Play(ws::kSorinAwaken, player, x, y)) return false;
  std::lock_guard lock(g_mutex);
  if (Who* w = Find(player)) Say(*w, harmony::sorin::kLineAwaken, 1.0f, kHmphDelay);
  return true;
}

void OnCrush(uint32_t player, uint32_t partner) {
  std::lock_guard lock(g_mutex);
  for (const uint32_t p : {player, partner}) {
    if (Who* w = Find(p)) w->crush_at = Clock::now();
  }
}

void CrushShout(uint32_t player) {
  std::lock_guard lock(g_mutex);
  Who* w = Find(player);
  if (w && w->sorin && ws::Ready(ws::kSorinVoice + harmony::sorin::kLineCrush)) Say(*w, harmony::sorin::kLineCrush);
}

}  // namespace harmony::sorin_sound

// sub_82591818(cue name, start offset) -> cue handle or -1
REX_HOOK_RAW(sub_82591818) {
  auto* mem = REX_KERNEL_MEMORY();
  if (mem && ctx.r3.u32 >= 0x10000u) {
    const auto* p = mem->TranslateVirtual<const char*>(ctx.r3.u32);
    if (p[0] == 'V' && p[1] == 'X' && harmony::sorin_sound::TakeCue({p, strnlen(p, 64)})) {
      ctx.r3.s64 = -1;
      return;
    }
    if (std::strncmp(p, "SE_HIT_", 7) == 0 && harmony::sorin_moves::HitSoundIsOurs()) {
      if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin ultimate keeps {} quiet", std::string_view(p, strnlen(p, 64)));
      ctx.r3.s64 = -1;
      return;
    }
    if (p[0] == 'V' && p[1] == 'X') {
      const std::string cry = harmony::sorin_sound::CrushCue({p, strnlen(p, 64)});
      if (!cry.empty() && cry.size() < 0x40) {
        // On the game's stack, above the area the callee may write its arguments to.
        const uint32_t sp = ctx.r1.u32, name = sp - 0xC0u + 0x80u;
        std::memcpy(mem->TranslateVirtual<char*>(name), cry.c_str(), cry.size() + 1);
        if (harmony::testbot::Active()) REXLOG_INFO("[test] crush name {} -> {}", std::string_view(p, strnlen(p, 64)), cry);
        ctx.r1.u64 = sp - 0xC0u;
        rex::memory::store_and_swap<uint32_t>(mem->TranslateVirtual<uint8_t*>(ctx.r1.u32), sp);
        ctx.r3.u64 = name;
        __imp__sub_82591818(ctx, base);
        ctx.r1.u64 = sp;
        return;
      }
    }
    if (harmony::testbot::Active() && std::strncmp(p, "BGM", 3) != 0) {
      REXLOG_INFO("[test] game sound {}", std::string_view(p, strnlen(p, 64)));
    }
  }
  __imp__sub_82591818(ctx, base);
}
