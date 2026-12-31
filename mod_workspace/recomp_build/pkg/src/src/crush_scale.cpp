// Dual crushes keep up with Hard+, Legend and Endless: see crush_scale.h / crush_scale_core.h.
//
// How the game does it (TU2):
//   sub_82533878(kind, id, owner handle, level) -> a skill's power (hooked in custom_gear_moves.cpp). Kind 9 = dual crush: table value,
//     x2 when the Hard flag (SaveManager+4036) is set, then P + P * INT / 64 + INT / 4 with INT =
//     the average of the owner's and the partner's (owner+2672) sub_824526D0.
//   A crush object (sub_82534A18) has flag 0x8 at +8, owner handle +164, partner handle +168 (0 for
//     every other skill), kind +360.
//   sub_82227B70(f1 power, f2 DEF, f3, r5 elements, r6 resistances, ...) -> damage. For enemies r6 is
//     enemy+196. Enemy: +176 DEF, +192 its record (u32 DEF at +16), +236 boss flag.
//   sub_825928D0(i) -> the loaded stage's multiplier i (0 mob HP, 2 mob DEF, 3 boss HP, 5 boss DEF).

#include "generated/default/harmonyrecomp_init.h"

#include "crush_scale.h"

#include <atomic>
#include <cmath>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>

#include "card_rewards.h"
#include "crits.h"
#include "crush_scale_core.h"
#include "endless.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_82227B70);  // DamageFormula
extern "C" REX_FUNC(__imp__sub_824526D0);  // PlayerInt(player)
extern "C" REX_FUNC(__imp__sub_8245CD58);  // PlayerForHandle(handle)
extern "C" REX_FUNC(__imp__sub_825928D0);  // StageMultiplier(index)
extern "C" REX_FUNC(__imp__sub_822AA030);  // Menace part hit(enemy, attack, part)
extern "C" REX_FUNC(__imp__sub_822AA278);  // Menace part hit(enemy, attack, part)
extern "C" REX_FUNC(__imp__sub_822F5D38);  // boss part hit(enemy, attack): its pool is half the boss's max HP

namespace harmony::crush_scale {
namespace {

constexpr uint32_t kWorldPtrAddr = 0x8291D9F0u;       // *(this)+172: handle table (as in damage_meter.cpp)
constexpr uint32_t kPlayerListPtrAddr = 0x8291D968u;  // *(this)+20: the 6 player handles
constexpr uint32_t kCrushKind = 9;
constexpr uint32_t kCrushCount = 9;  // ids 0..8
constexpr uint32_t kEnemyResistOff = 196;

std::atomic<uint32_t> g_stage{0};  // chapter | tier << 8 | start_tier << 12 | wave << 16

// Game thread: the enemy whose damage is worked out next, when a dual crush hits it.
thread_local uint32_t t_crush_enemy = 0;
// The same inside a boss part's hit function, for any attack: these take the formula's damage as it is.
thread_local uint32_t t_part_enemy = 0, t_part_attack = 0;

core::Stage LoadedStage() {
  const uint32_t v = g_stage.load(std::memory_order_relaxed);
  core::Stage s;
  s.chapter = static_cast<int>(v & 0xFFu);
  s.tier = static_cast<int>((v >> 8) & 0xFu);
  s.start_tier = static_cast<int>((v >> 12) & 0xFu);
  s.wave = static_cast<int>(v >> 16);
  return s;
}

uint32_t LoadU32(const uint8_t* base, uint32_t addr) {
  if (addr < 0x40000000u || addr >= 0xA0000000u) return 0;
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}

uint32_t ObjectForHandle(const uint8_t* base, uint32_t handle) {
  if (handle == 0) return 0;
  const uint32_t table = LoadU32(base, LoadU32(base, kWorldPtrAddr) + 172u);
  if (!table) return 0;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  return LoadU32(base, entry) == handle ? LoadU32(base, entry + 4u) : 0;
}

bool IsPlayerHandle(const uint8_t* base, uint32_t handle) {
  if (handle == 0) return false;
  const uint32_t slots = LoadU32(base, LoadU32(base, kPlayerListPtrAddr) + 20u);
  for (uint32_t i = 0; slots && i < 6u; ++i) {
    if (LoadU32(base, slots + 4u * i) == handle) return true;
  }
  return false;
}

// Some crushes spawn extra shots without sub_82534A18: those only carry the partner (+168). A crush
// whose partner is gone by the time it spawns has no partner, but still its kind and id.
bool IsCrush(const uint8_t* base, uint32_t attack_handle) {
  const uint32_t obj = ObjectForHandle(base, attack_handle);
  if (!obj || (LoadU32(base, obj + 8u) & 0x2Au) != 0x8u) return false;  // not a player's skill object
  return IsPlayerHandle(base, LoadU32(base, obj + 168u)) ||
         (LoadU32(base, obj + 360u) == kCrushKind && LoadU32(base, obj + 356u) < kCrushCount);
}

uint32_t PlayerForHandle(PPCContext& ctx, uint8_t* base, uint32_t handle) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = handle;
  __imp__sub_8245CD58(ctx, base);
  const uint32_t p = ctx.r3.u32;
  ctx = saved;
  return p;
}

float PlayerInt(PPCContext& ctx, uint8_t* base, uint32_t player) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = player;
  __imp__sub_824526D0(ctx, base);
  const float v = static_cast<float>(ctx.f1.f64);
  ctx = saved;
  return v;
}

float StageMultiplier(PPCContext& ctx, uint8_t* base, uint32_t index) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = index;
  __imp__sub_825928D0(ctx, base);
  const float v = static_cast<float>(ctx.f1.f64);
  ctx = saved;
  return v;
}

core::HitScale ScaleForEnemy(PPCContext& ctx, uint8_t* base, uint32_t enemy, const core::Stage& s) {
  const bool boss = base[enemy + 236u] != 0;
  core::Mults loaded;
  loaded.hp = StageMultiplier(ctx, base, boss ? 3u : 0u);
  loaded.def = StageMultiplier(ctx, base, boss ? 5u : 2u);
  const uint32_t record = LoadU32(base, enemy + 192u);
  const float base_def = record ? static_cast<float>(LoadU32(base, record + 16u)) : 0.0f;
  return core::ForHit(s, boss, loaded, harmony::endless::EnemyHpMult(), base_def);
}

// A boss part's hit function: r3 = the enemy, r4 = the attack (*(r4)+16 = its handle).
struct PartHit {
  harmony::crits::HitScope crit_scope;
  uint32_t prev = t_crush_enemy, prev_enemy = t_part_enemy, prev_attack = t_part_attack;
  PartHit(const PPCContext& ctx, const uint8_t* base) {
    const uint32_t handle = LoadU32(base, LoadU32(base, ctx.r4.u32) + 16u);
    t_crush_enemy = core::Active(LoadedStage()) && IsCrush(base, handle) ? ctx.r3.u32 : 0u;
    t_part_enemy = ctx.r3.u32;
    t_part_attack = handle;
  }
  ~PartHit() {
    t_crush_enemy = prev;
    t_part_enemy = prev_enemy;
    t_part_attack = prev_attack;
  }
};

}  // namespace

void SetStage(int chapter, int tier, int wave, int start_tier) {
  const auto clamp = [](int v, int hi) { return static_cast<uint32_t>(v < 0 ? 0 : (v > hi ? hi : v)); };
  g_stage.store(clamp(chapter, 255) | clamp(tier, 3) << 8 | clamp(start_tier, 3) << 12 | clamp(wave, 0xFFFF) << 16,
                std::memory_order_relaxed);
}

void OnAttack(uint8_t* base, uint32_t enemy, uint32_t attack_handle) {
  t_crush_enemy = enemy && core::Active(LoadedStage()) && IsCrush(base, attack_handle) ? enemy : 0u;
}

}  // namespace harmony::crush_scale

namespace cs = harmony::crush_scale;

void harmony::crush_scale::OnSkillPower(PPCContext& ctx, uint8_t* base, uint32_t kind, uint32_t owner_handle) {
  if (kind != cs::kCrushKind) return;
  const cs::core::Stage s = cs::LoadedStage();
  if (!cs::core::UndoHardDoubling(s)) return;
  const uint32_t owner = cs::PlayerForHandle(ctx, base, owner_handle);
  if (!owner) return;
  float avg_int = cs::PlayerInt(ctx, base, owner);
  if (const uint32_t partner = cs::PlayerForHandle(ctx, base, cs::LoadU32(base, owner + 2672u))) {
    avg_int = (avg_int + cs::PlayerInt(ctx, base, partner)) * 0.5f;
  }
  const float power = static_cast<float>(ctx.f1.f64);
  ctx.f1.f64 = cs::core::UndoubledPower(power, avg_int);
  static int logged = 0;
  if (harmony::testbot::Active() && logged++ < 10) {
    REXLOG_INFO("[test] crush power {:.1f} -> {:.1f} (Normal start, INT {:.1f})", power, ctx.f1.f64, avg_int);
  }
}

static void CrushFormula(PPCContext& ctx, uint8_t* base, uint32_t enemy) {
  const cs::core::Stage s = cs::LoadedStage();
  const cs::core::HitScale k = cs::ScaleForEnemy(ctx, base, enemy, s);
  const double power = ctx.f1.f64, def = ctx.f2.f64;
  ctx.f2.f64 = static_cast<float>(def * k.def);
  __imp__sub_82227B70(ctx, base);
  const double hit = ctx.f1.f64;
  ctx.f1.f64 = static_cast<float>(hit * k.damage);
  if (harmony::testbot::Active()) {
    static int logged = 0;
    if (logged < 60) {
      ++logged;
      REXLOG_INFO("[test] crush hit {:#x}: ch {} tier {} wave {} start {} power {:.1f} def {:.2f} -> {:.2f}, "
                  "damage {:.2f} x{:.4f} = {:.2f}",
                  enemy, s.chapter, s.tier, s.wave, s.start_tier, power, def, def * k.def, hit, k.damage,
                  ctx.f1.f64);
    }
  }
}

REX_HOOK_RAW(sub_82227B70) {
  const uint32_t enemy = ctx.r6.u32 - cs::kEnemyResistOff;
  if (cs::t_crush_enemy != 0 && cs::t_crush_enemy == enemy) CrushFormula(ctx, base, enemy);
  else __imp__sub_82227B70(ctx, base);
  if (cs::t_part_enemy != 0 && cs::t_part_enemy == enemy) {
    const double dealt = harmony::card_rewards::Dealt(base, ctx.f1.f64, enemy, cs::t_part_attack);
    ctx.f1.f64 = harmony::crits::OnHit(ctx, base, dealt, cs::t_part_attack);
  }
}

#define HRMOD_CRUSH_PART_HOOK(fn)             \
  REX_HOOK_RAW(fn) {                          \
    const cs::PartHit part(ctx, base);        \
    __imp__##fn(ctx, base);                   \
  }

HRMOD_CRUSH_PART_HOOK(sub_822AA030)
HRMOD_CRUSH_PART_HOOK(sub_822AA278)
HRMOD_CRUSH_PART_HOOK(sub_822F5D38)
