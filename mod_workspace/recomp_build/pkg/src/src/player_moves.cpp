// See player_moves.h.

#include "generated/default/harmonyrecomp_init.h"

#include "player_moves.h"

#include <algorithm>
#include <cmath>

#include <rex/hook.h>

#include "guest_mem.h"

extern "C" REX_FUNC(__imp__sub_824451B0);  // ButtonHeld(button, pad)

namespace harmony::player_moves {
namespace {

using guest::IsGuestPtr;
using namespace guest::raw;

constexpr uint32_t kHandle = 4u, kPos = 2260u, kLoadout = 2504u, kShove = 2520u;  // player object
constexpr uint32_t kGetMpSlot = 664u;                                            // character object's method table
constexpr uint32_t kMapPtr = 0x8291D918u;
constexpr uint32_t kRectVtable = 0x821E10C0u, kRectType = 1u;
constexpr uint32_t kElementFlags = 0x821CA1E4u;  // 12 hit-flag words, one per element bit
constexpr uint32_t kDpadUp = 1u, kDpadDown = 2u, kDpadLeft = 3u, kDpadRight = 4u;
// The game's menu manager and its state: 3 no menu, 4 one opens (a grimoire), 5 it is open, 6 it closes. The book itself asks this
// byte whether it is still being read (sub_82399608).
constexpr uint32_t kMenuManagerPtr = 0x8291D954u, kMenuState = 916u, kMenuOpens = 4u, kMenuCloses = 6u;

uint32_t g_scratch = 0;  // guest memory for the hit shape

// Runs guest functions with the caller's registers put back afterwards.
template <typename Fn>
void Guest(PPCContext& ctx, Fn&& fn) {
  const PPCContext saved = ctx;
  fn();
  ctx = saved;
}

}  // namespace

float Mp(PPCContext& ctx, uint8_t* base, uint32_t dll) {
  const uint32_t vt = U32(dll);
  const uint32_t fn = IsGuestPtr(vt) ? U32(vt + kGetMpSlot) : 0u;
  if (!IsGuestPtr(fn)) return 0.0f;
  double mp = 0;
  Guest(ctx, [&] {
    ctx.r3.u64 = dll;
    REX_CALL_INDIRECT_FUNC(fn);
    mp = ctx.f1.f64;
  });
  return std::isfinite(mp) ? static_cast<float>(mp) : 0.0f;
}

void AddMp(PPCContext& ctx, uint8_t* base, uint32_t player, float delta) {
  Guest(ctx, [&] {
    ctx.r3.u64 = player;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;  // no floating number
    ctx.r6.u64 = 1u;  // no sound
    ctx.f1.f64 = delta;
    sub_8244E3C8(ctx, base);
  });
}

void PlaySound(PPCContext& ctx, uint8_t* base, uint32_t se, float x, float y) {
  Guest(ctx, [&] {
    ctx.r3.u64 = se;
    ctx.r4.s64 = static_cast<int32_t>(x);
    ctx.r5.s64 = static_cast<int32_t>(y);
    sub_82250AD8(ctx, base);
  });
}

Attack ReadAttack(PPCContext& ctx, uint8_t* base, uint32_t player) {
  Attack a;
  const uint32_t loadout = U32(player + kLoadout);
  if (!IsGuestPtr(loadout)) return a;
  const uint32_t gid = U32(loadout);
  double power = 0;
  Guest(ctx, [&] {
    ctx.r3.u64 = gid;
    sub_823C8BE8(ctx, base);
    a.weapon = ctx.r3.u32;
    if (a.weapon == 0xFFFFFFFFu) return;
    ctx.r3.u64 = player;
    ctx.r4.u64 = a.weapon;
    sub_824519C8(ctx, base);
    power = ctx.f1.f64;
    ctx.r3.u64 = a.weapon;
    sub_8246C768(ctx, base);
    a.elements = ctx.r3.u32;
  });
  if (std::isfinite(power) && power > 0) a.power = static_cast<float>(power);
  return a;
}

uint32_t ElementFlags(uint32_t elements) {
  uint32_t flags = 0;
  for (uint32_t i = 0; i < 12u; ++i) {
    if (elements & (1u << i)) flags |= U32(kElementFlags + i * 4u);
  }
  return flags;
}

void AddBox(PPCContext& ctx, uint8_t* base, uint32_t player, const sorin::Rect& box, uint32_t flags, int damage, float rehit, uint32_t attack_id) {
  if (!g_scratch) g_scratch = REX_KERNEL_MEMORY()->SystemHeapAlloc(64);
  const uint32_t map = U32(kMapPtr);
  if (!g_scratch || !IsGuestPtr(map)) return;
  const float cx = (box.x0 + box.x1) * 0.5f, cy = (box.y0 + box.y1) * 0.5f;
  if (!std::isfinite(cx) || !std::isfinite(cy)) return;
  const uint32_t shape = g_scratch, push = g_scratch + 32u;
  PutU32(shape, kRectVtable);
  PutU32(shape + 4u, kRectType);
  PutF32(shape + 8u, box.x0);
  PutF32(shape + 12u, box.y0);
  PutF32(shape + 16u, box.x1);
  PutF32(shape + 20u, box.y1);
  PutF32(push, 0.0f);
  PutF32(push + 4u, 0.0f);
  Guest(ctx, [&] {
    ctx.r3.u64 = map;
    ctx.r4.s64 = static_cast<int32_t>(cx);
    ctx.r5.s64 = static_cast<int32_t>(cy);
    sub_823C3150(ctx, base);
    const uint32_t room = ctx.r3.u32 & 0xFFu;
    ctx.r1.u64 = ctx.r1.u32 - 160u;  // our own frame: the last argument goes on the stack
    PutU32(ctx.r1.u32 + 84u, attack_id);
    ctx.r3.u64 = shape;
    ctx.r4.u64 = flags;
    ctx.r5.u64 = room;
    ctx.r6.u64 = U32(player + kHandle);
    ctx.r7.u64 = 0u;
    ctx.r8.s64 = damage;
    ctx.r10.u64 = push;
    ctx.f1.f64 = rehit;
    sub_823C4C40(ctx, base);
  });
}

// +2520 is the displacement the engine adds to a player's position (a boss pushing him, a moving floor), and the two probes
// give back the x where his body still fits. Small steps, so a thin wall is never skipped.
float Shove(PPCContext& ctx, uint8_t* base, uint32_t player, float dx) {
  const float from = F32(player + kPos) + F32(player + kShove);
  const float y = F32(player + kPos + 4u);
  const float side = dx < 0.0f ? -1.0f : 1.0f;
  float x = from, left = std::fabs(dx);
  Guest(ctx, [&] {
    while (left > 0.0f) {
      const float piece = std::min(left, 12.0f);
      left -= piece;
      ctx.r3.u64 = player;
      ctx.r6.u64 = 1u;
      ctx.r7.u64 = 0u;
      ctx.f1.f64 = x + side * piece;
      ctx.f2.f64 = y;
      (side < 0.0f ? sub_82456668 : sub_82456280)(ctx, base);
      const float to = static_cast<float>(ctx.f1.f64);
      const float gain = (to - x) * side;
      if (!std::isfinite(to) || gain <= 0.0f || gain > piece + 0.5f) break;
      x = to;
      if (gain < piece - 0.5f) break;
    }
  });
  PutF32(player + kShove, F32(player + kShove) + (x - from));
  return std::fabs(x - from);
}

uint32_t Directions(PPCContext& ctx, uint8_t* base, uint32_t pad) {
  uint32_t dirs = 0;
  Guest(ctx, [&] {
    const auto held = [&](uint32_t button, uint32_t bit) {
      ctx.r3.u64 = button;
      ctx.r4.u64 = pad;
      __imp__sub_824451B0(ctx, base);
      if ((ctx.r3.u32 & 0xFFu) != 0u) dirs |= bit;
    };
    held(kDpadLeft, kInLeft);
    held(kDpadRight, kInRight);
    held(kDpadUp, kInUp);
    held(kDpadDown, kInDown);
    if (dirs) return;
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = pad;
    sub_82445318(ctx, base);
    const double x = ctx.f1.f64;
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = pad;
    sub_82445380(ctx, base);
    const double y = ctx.f1.f64;
    dirs |= x < -0.5 ? kInLeft : x > 0.5 ? kInRight : 0u;
    dirs |= y > 0.5 ? kInUp : y < -0.5 ? kInDown : 0u;
  });
  return dirs;
}

bool BookOpen() {
  const uint32_t at = U32(kMenuManagerPtr), menu = IsGuestPtr(at) ? U32(at) : 0u;
  if (!IsGuestPtr(menu)) return false;
  const uint8_t state = *At(menu + kMenuState);
  return state >= kMenuOpens && state <= kMenuCloses;
}

}  // namespace harmony::player_moves
