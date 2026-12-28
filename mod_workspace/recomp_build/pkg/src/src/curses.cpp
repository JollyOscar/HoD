// Curses in a running stage: see curses.h.

#include "generated/default/harmonyrecomp_init.h"

#include "curses.h"

#include <rex/logging.h>

#include "guest_mem.h"
#include "menu_tiers.h"
#include "mod_tiers.h"
#include "run_stats.h"
#include "stage_flow.h"
#include "testbot.h"

namespace harmony::curses {
namespace {
constexpr uint32_t kPlayerIsLocal = 2352u;
}

Set Active(uint8_t* base) {
  const Set set = mod_tiers::EffectiveCurses();
  return set != 0u && stage_flow::IsInStage() && !menu_tiers::SpecialStage(base) ? set : Set{0};
}

bool Refuses(PPCContext& ctx, uint8_t* base, uint32_t game_player, double hp_change) {
  if (hp_change <= 0.0 || !game_player || guest::U32(game_player + kPlayerIsLocal) != 1u) return false;
  const Set set = Active(base);
  if (!Has(set, Curse::kNoHealing)) return false;
  const float hp = run_stats::ReadPlayerHp(ctx, base, game_player);
  if (!RefusesHeal(set, hp_change, hp, guest::LooksLikeSkeleton(game_player))) return false;
  if (testbot::Active()) REXLOG_INFO("[test] curse: healing of {:.1f} refused at {:.0f} HP", hp_change, hp);
  return true;
}

double OnDamage(uint8_t* base, double damage) {
  if (damage <= 0.0) return damage;  // the game heals and absorbs with negative damage
  const float more = DamageTaken(Active(base));
  if (more == 1.0f) return damage;
  if (testbot::Active()) REXLOG_INFO("[test] curse: hit {:.1f} -> {:.1f}", damage, damage * more);
  return damage * more;
}

std::string DescribeForTest(uint8_t* base) {
  const Set set = Active(base);
  return fmt::format("set={} active={} speed={:.2f} damage={:.2f} luck={}", mod_tiers::EffectiveCurses(), set, EnemySpeed(set), DamageTaken(set),
                     LuckBonus(set, mod_tiers::EffectiveGodMode()));
}

}  // namespace harmony::curses
