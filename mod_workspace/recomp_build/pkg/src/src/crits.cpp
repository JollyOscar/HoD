// Critical hits: see crits.h and crits_core.h.
//
//   Roll     the finished damage of a hit, after the enemy's DEF and the blue card rewards: sub_8245F478 (damage_meter.cpp), and for
//            the boss parts that leave it out the damage formula sub_82227B70 (crush_scale.cpp).
//   Number   sub_825A8088(place, damage) makes a damage number and hands it to sub_825A6818(result, number), which puts
//            it in the list. sub_825A7C80(number) is its step. A crit's number is known by its palette alone.

#include "generated/default/harmonyrecomp_init.h"

#include "crits.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <random>

#include <rex/hook.h>
#include <rex/logging.h>

#include "crits_core.h"
#include "damage_meter.h"
#include "testbot.h"
#include "weapon_sound.h"

extern "C" REX_FUNC(sub_822300F0);  // (player) -> LCK, with everything the mod adds (mod_tiers.cpp)
extern "C" REX_FUNC(__imp__sub_825A8088);
extern "C" REX_FUNC(__imp__sub_825A6818);
extern "C" REX_FUNC(__imp__sub_825A7C80);

namespace harmony::crits {
namespace {

constexpr uint32_t kPlayerIsLocal = 2352u;
constexpr uint32_t kPlayerX = 2284u, kPlayerY = 2288u;  // f32

// Damage number
constexpr uint32_t kNumberClock = 8u;   // -> +12 f32: its age in seconds
constexpr uint32_t kNumberDigits = 12u;  // -> the digits
constexpr uint32_t kAge = 12u;
constexpr uint32_t kOffsetX = 8u, kSprites = 28u, kPlacesAt = 52u, kScaleX = 80u, kScaleY = 84u;  // of the digits
constexpr uint32_t kSpritePalette = 84u;  // u16
constexpr uint32_t kSpriteAutoSmooth = 156u;  // u8, see Dress
constexpr float kPlaceWidth = 7.0f;

thread_local bool t_crit = false;       // the hit being worked out is one
thread_local bool t_crit_number = false;  // the number being made belongs to one

std::atomic<bool> g_colours{false}, g_mark_sheet{false}, g_mark_frame{false};
std::atomic<int> g_test_luck{0};  // bots: no crits unless asked for, so that damage can be compared

float LoadF(uint8_t* base, uint32_t address) {
  PPCRegister r;
  r.u32 = REX_LOAD_U32(address);
  return r.f32;
}
void StoreF(uint8_t* base, uint32_t address, float v) {
  PPCRegister r;
  r.f32 = v;
  REX_STORE_U32(address, r.u32);
}

float LuckOf(PPCContext& ctx, uint8_t* base, uint32_t player) {
  if (const int test = g_test_luck.load(std::memory_order_relaxed); test >= 0 && harmony::testbot::Active()) return static_cast<float>(test);
  const PPCContext saved = ctx;
  ctx.r3.u64 = player;
  sub_822300F0(ctx, base);
  const float luck = static_cast<float>(ctx.f1.f64);
  ctx = saved;
  return luck;
}

float Roll() {
  // Our own dice: the game's must fall the same on every PC.
  thread_local std::minstd_rand dice{std::random_device{}()};
  return std::uniform_real_distribution<float>(0.0f, 1.0f)(dice);
}

// Heard from where the player stands, so a crit far away is as clear as one next to them.
void PlayCrit(uint8_t* base, uint32_t player) {
  static std::atomic<int64_t> last{-kSoundGapMs};
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  int64_t before = last.load(std::memory_order_relaxed);
  if (!SoundDue(before, now) || !last.compare_exchange_strong(before, now)) return;
  harmony::weapon_sound::PlayAt(harmony::weapon_sound::kCrit, player, LoadF(base, player + kPlayerX), LoadF(base, player + kPlayerY));
  if (harmony::testbot::Active()) REXLOG_INFO("[test] crit sound ready={}", harmony::weapon_sound::Ready(harmony::weapon_sound::kCrit) ? 1 : 0);
}

void SetScale(uint8_t* base, uint32_t digits, float age) {
  const float scale = NumberScale(age);
  StoreF(base, digits + kScaleX, scale);
  StoreF(base, digits + kScaleY, scale);
}

void Dress(uint8_t* base, uint32_t number) {
  const uint32_t digits = REX_LOAD_U32(number + kNumberDigits);
  if (digits == 0u) return;
  for (uint32_t i = 0; i < kPlaces; ++i) {
    const uint32_t sprite = REX_LOAD_U32(digits + kSprites + 4u * i);
    REX_STORE_U16(sprite + kSpritePalette, kPalette);
    // sub_823D1FE8 smooths a sprite whose scale is not a whole number, and a crit's never is. Off: hard pixels at
    // any size, like the normal numbers next to it.
    REX_STORE_U8(sprite + kSpriteAutoSmooth, 0u);
  }
  SetScale(base, digits, 0.0f);
  if (!g_mark_sheet.load(std::memory_order_relaxed) || !g_mark_frame.load(std::memory_order_relaxed)) return;
  int32_t place[kPlaces];
  for (uint32_t i = 0; i < kPlaces; ++i) place[i] = static_cast<int32_t>(REX_LOAD_U32(digits + kPlacesAt + 4u * i));
  if (!AddMark(place, static_cast<int32_t>(kMarkFrame))) return;
  for (uint32_t i = 0; i < kPlaces; ++i) REX_STORE_U32(digits + kPlacesAt + 4u * i, static_cast<uint32_t>(place[i]));
  StoreF(base, digits + kOffsetX, LoadF(base, digits + kOffsetX) + 0.5f * kPlaceWidth);  // the whole stays in the middle
}

}  // namespace

HitScope::HitScope() : before_(t_crit) { t_crit = false; }
HitScope::~HitScope() { t_crit = before_; }

double OnHit(PPCContext& ctx, uint8_t* base, double damage, uint32_t attack_handle) {
  t_crit = false;
  if (!(damage > 0.0)) return damage;
  const uint32_t player = harmony::damage_meter::SoloAttackOwner(base, attack_handle);
  if (player == 0u || REX_LOAD_U32(player + kPlayerIsLocal) != 1u) return damage;
  const float luck = LuckOf(ctx, base, player);
  t_crit = IsCrit(luck, Roll());
  if (t_crit) PlayCrit(base, player);
  const double out = t_crit ? static_cast<float>(damage * kDamage) : damage;
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] crit roll luck={:.1f} chance={:.2f} crit={} {:.3f} -> {:.3f}", luck, ChancePercent(luck), t_crit ? 1 : 0, damage, out);
  }
  return out;
}

void SetColoursLoaded(bool loaded) { g_colours.store(loaded, std::memory_order_relaxed); }
void SetMarkLoaded(bool sheet, bool loaded) { (sheet ? g_mark_sheet : g_mark_frame).store(loaded, std::memory_order_relaxed); }
void TestSetLuck(int luck) { g_test_luck.store(luck, std::memory_order_relaxed); }

}  // namespace harmony::crits

namespace hc = harmony::crits;

REX_HOOK_RAW(sub_825A8088) {
  const bool before = hc::t_crit_number;
  hc::t_crit_number = hc::t_crit && ctx.r4.s32 > 0 && hc::g_colours.load(std::memory_order_relaxed);
  if (hc::t_crit && harmony::testbot::Active()) REXLOG_INFO("[test] crit number {} dressed={}", ctx.r4.s32, hc::t_crit_number ? 1 : 0);
  __imp__sub_825A8088(ctx, base);
  hc::t_crit_number = before;
}

REX_HOOK_RAW(sub_825A6818) {
  if (hc::t_crit_number && ctx.r4.u32 != 0u) hc::Dress(base, ctx.r4.u32);
  __imp__sub_825A6818(ctx, base);
}

REX_HOOK_RAW(sub_825A7C80) {
  const uint32_t number = ctx.r3.u32;
  __imp__sub_825A7C80(ctx, base);
  const uint32_t digits = REX_LOAD_U32(number + hc::kNumberDigits);
  if (REX_LOAD_U16(REX_LOAD_U32(digits + hc::kSprites) + hc::kSpritePalette) != hc::kPalette) return;
  hc::SetScale(base, digits, hc::LoadF(base, REX_LOAD_U32(number + hc::kNumberClock) + hc::kAge));
}
