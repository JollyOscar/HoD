// Every use-levelled skill raises weapon attack.
//
// The game grows a weapon from atk1 to atk2 with (sum of skill levels) / (9 * number of skills),
// over a skill list at the end of the character's player_*.def: sub_8245D178(r3 character index,
// r4 weapon id) -> f1 attack, with both numbers from sub_8245D320(index, u32* sum, u32* max). The
// lists leave out five subweapons, four of Shanoa's glyphs, Charlotte's three R. spells and Maria's Xuan Wu. This adds their
// levels on top (mastery_growth_core.h), past atk2, so they raise the maximum. A skill the player
// does not own has level 0. The whip's look (sub_8244D4E8) still follows the game's own list.
// Each client works out its own player's attack; teammates get the finished value.

#include "generated/default/harmonyrecomp_init.h"

#include <atomic>

#include <rex/hook.h>
#include <rex/logging.h>

#include "custom_gear_core.h"
#include "mastery_growth_core.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8245D178);

namespace {

constexpr uint32_t kCharTable = 0x8291D968u;    // -> {?, begin, end} of 808-byte character records
constexpr uint32_t kWeaponTable = 0x8291D970u;  // -> {?, base table, ?, DLC tables}
constexpr uint32_t kWeaponRecordSize = 150u;
constexpr uint32_t kByCopies = 1u, kByUse = 2u;  // how the skills of a character's list level

}  // namespace

REX_HOOK_RAW(sub_8245D178) {
  using namespace harmony::mastery_growth;
  const uint32_t index = ctx.r3.u32;
  const uint32_t weapon = ctx.r4.u32;
  __imp__sub_8245D178(ctx, base);
  if (harmony::testbot::Active()) {
    static std::atomic<double> last{-1.0};
    if (last.exchange(ctx.f1.f64) != ctx.f1.f64) {
      REXLOG_INFO("[test] weapon growth index={} weapon={} attack={:.4f}", index, weapon, ctx.f1.f64);
    }
  }
  // Badelaire grows with play time and the game knows it by its id: Badelaire +1 grows the same way.
  if (weapon != harmony::custom_gear::kBadelaire &&
      harmony::custom_gear::BaseOf(weapon) == harmony::custom_gear::kBadelaire) {
    const uint32_t table = REX_LOAD_U32(kWeaponTable);
    const auto record = [&](uint32_t id) -> uint32_t {
      ctx.r3.u64 = REX_LOAD_U32(table + 4u);
      ctx.r4.u64 = table + 12u;
      ctx.r5.u64 = id;
      ctx.r6.u64 = kWeaponRecordSize;
      sub_8246D8E8(ctx, base);
      return ctx.r3.u32;
    };
    const double plain = ctx.f1.f64;
    ctx.r3.u64 = index;
    ctx.r4.u64 = harmony::custom_gear::kBadelaire;
    __imp__sub_8245D178(ctx, base);
    const double grown = ctx.f1.f64;
    ctx.f1.f64 = plain;
    if (table == 0u || REX_LOAD_U32(table + 4u) == 0u) return;
    const uint32_t vanilla_rec = record(harmony::custom_gear::kBadelaire), own_rec = record(weapon);
    if (vanilla_rec == 0u || own_rec == 0u) return;
    const auto atk = [&](uint32_t rec, uint32_t off) { return static_cast<int16_t>(REX_LOAD_U16(rec + off)); };
    ctx.f1.f64 = static_cast<float>(harmony::custom_gear::GrowLike(
        grown, atk(vanilla_rec, 28u), atk(vanilla_rec, 30u), atk(own_rec, 28u), atk(own_rec, 30u)));
    return;
  }

  const uint32_t chars = REX_LOAD_U32(kCharTable);
  const uint32_t weapons = REX_LOAD_U32(kWeaponTable);
  if (chars == 0u || weapons == 0u || REX_LOAD_U32(weapons + 4u) == 0u) return;
  const uint32_t begin = REX_LOAD_U32(chars + 4u);
  if (index >= (REX_LOAD_U32(chars + 8u) - begin) / 808u) return;
  const uint32_t rec = begin + index * 808u;
  if (const uint32_t how = REX_LOAD_U16(rec + 788u); how != kByCopies && how != kByUse) return;
  const uint32_t char_id = REX_LOAD_U32(rec);
  const Extra extra = ExtraFor(char_id);
  if (extra.count == 0u) return;

  const double vanilla = ctx.f1.f64;
  ctx.r3.u64 = REX_LOAD_U32(weapons + 4u);
  ctx.r4.u64 = weapons + 12u;
  ctx.r5.u64 = weapon;
  ctx.r6.u64 = kWeaponRecordSize;
  sub_8246D8E8(ctx, base);  // the game's weapon record lookup
  const uint32_t w = ctx.r3.u32;
  double result = vanilla;
  if (w != 0u) {
    const int atk1 = static_cast<int16_t>(REX_LOAD_U16(w + 28u));
    const int atk2 = static_cast<int16_t>(REX_LOAD_U16(w + 30u));
    if (atk2 > atk1) {
      const float growth = static_cast<float>((vanilla - atk1) / (atk2 - atk1));
      float levels = 0.0f;
      for (uint32_t i = 0; i < extra.count; ++i) {
        ctx.r3.u64 = char_id;
        ctx.r4.u64 = extra.category;
        ctx.r5.u64 = extra.first + i;
        sub_823CA6D8(ctx, base);  // the game's own level lookup: 0 = not owned, else 1..9
        levels += LevelOf(extra, extra.first + i, ctx.r3.u32, growth);
      }
      const uint32_t listed_max = REX_LOAD_U16(rec + 790u) * kMaxLevel;
      result = static_cast<float>(vanilla + (atk2 - atk1) * Growth(extra, levels, listed_max));
      if (harmony::testbot::Active()) {
        static double last = -1.0;
        static uint32_t last_char = 0;
        if (result != last || char_id != last_char) {
          last = result;
          last_char = char_id;
          REXLOG_INFO("[test] weapon attack char={} weapon={} atk={}..{} extra_levels={:.2f} vanilla={:.3f} now={:.3f}",
                      char_id, weapon, atk1, atk2, levels, vanilla, result);
        }
      }
    }
  }
  ctx.f1.f64 = result;
}
