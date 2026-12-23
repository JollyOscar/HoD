// Miser Ring +1 (guard 250): the attack from gold keeps growing up to 20 million gold instead of 10.
//
// Armour effect 13 adds its value to the player's effect block (+96). sub_8245F188(r3 effect block) ->
// f1 = value x min(gold x 1e-6, 10) is added to the attack of both hands: in the stat totals
// (sub_8245D9A0) and again for each swing (sub_824519C8). The block does not say which ring it came
// from, so each +1 leaves a mark in the fraction the game ignores (miser_ring_core.h).
// Each client works out its own player's attack from its own gold; teammates get the finished value.

#include "generated/default/harmonyrecomp_init.h"

#include <atomic>

#include <rex/hook.h>
#include <rex/logging.h>

#include "miser_ring_core.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8245DF78);
extern "C" REX_FUNC(__imp__sub_8245F188);

namespace {

constexpr uint32_t kArmour = 4u;             // item category
constexpr uint32_t kBlockGoldAttack = 192u;  // stat totals (r9 of sub_8245DF78) -> effect block +96
constexpr uint32_t kEffectGoldAttack = 96u;
constexpr uint32_t kSaveGold = 0x82933588u + 13452u;

float LoadFloat(uint8_t* base, uint32_t address) {
  PPCRegister r;
  r.u32 = REX_LOAD_U32(address);
  return r.f32;
}

}  // namespace

// Adds one worn item to the stat totals: r6 category, r7 id in the category, r9 totals
REX_HOOK_RAW(sub_8245DF78) {
  const uint32_t category = ctx.r6.u32, id = ctx.r7.u32, totals = ctx.r9.u32;
  __imp__sub_8245DF78(ctx, base);
  if (category != kArmour || id != harmony::miser_ring::kRingPlus1 || totals == 0u) return;
  PPCRegister value;
  value.f32 = LoadFloat(base, totals + kBlockGoldAttack) + harmony::miser_ring::kMark;
  REX_STORE_U32(totals + kBlockGoldAttack, value.u32);
}

REX_HOOK_RAW(sub_8245F188) {
  const uint32_t effects = ctx.r3.u32;
  __imp__sub_8245F188(ctx, base);
  if (effects == 0u) return;
  const float value = LoadFloat(base, effects + kEffectGoldAttack);
  if (harmony::miser_ring::Plus1Rings(value) == 0) return;
  const uint32_t gold = REX_LOAD_U32(kSaveGold);
  const double vanilla = ctx.f1.f64;
  ctx.f1.f64 = harmony::miser_ring::Bonus(value, gold);
  if (harmony::testbot::Active()) {
    static std::atomic<uint32_t> last{0xFFFFFFFFu};
    if (last.exchange(gold) != gold) {
      REXLOG_INFO("[test] Miser Ring +1: gold {} attack +{:.2f} (vanilla +{:.2f})", gold, ctx.f1.f64, vanilla);
    }
  }
}
