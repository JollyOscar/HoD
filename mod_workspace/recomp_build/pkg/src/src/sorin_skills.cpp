// Sorin's skills on the game's skill page, and their levels (rules, ids and texts: sorin_skills_core.h).
//
// His skills are code of the mod, not items, so his skill slots in the save are empty and stay empty. While one of
// the game's menu functions fills or draws a page for him, those slots hold the ids of his skills; the few
// questions the page then asks about an item (name, description, icon, MP, level) are answered here. Nothing of
// it is ever in the save, his inventory, a chest or a stage: the slots are put back before the function returns.
//
// XP goes through the game's own function (sub_8245D008), so the party's XP setting, XP gear, the level-up pop-up
// and saving work as for every other hunter. Each PC levels and uses only its own player's skills; the damage of
// his hits is worked out on his PC and sent like any other hit, so nothing new goes over the network.

#include "generated/default/harmonyrecomp_init.h"

#include "sorin_skills.h"

#include <cmath>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "rafe_cards.h"
#include "rafe_core.h"
#include "rafe_menu.h"
#include "skill_levels.h"
#include "sorin_counter.h"
#include "sorin_moves_core.h"
#include "sorin_rise_core.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_823CA6D8);
extern "C" REX_FUNC(__imp__sub_823CA298);
extern "C" REX_FUNC(__imp__sub_823C90C0);
extern "C" REX_FUNC(__imp__sub_823E60C8);
extern "C" REX_FUNC(__imp__sub_823E5950);
extern "C" REX_FUNC(__imp__sub_823E6340);
extern "C" REX_FUNC(__imp__sub_823ED0A0);
extern "C" REX_FUNC(__imp__sub_823F3498);
extern "C" REX_FUNC(__imp__sub_823F36F8);
extern "C" REX_FUNC(__imp__sub_823F3E70);
extern "C" REX_FUNC(__imp__sub_823F4090);

namespace harmony::sorin_skills {
namespace {

constexpr uint32_t kSaveManager = 0x82933588u;
constexpr uint32_t kSaveData = kSaveManager + 4120u;
constexpr uint32_t kCurrentCharacter = kSaveManager + 4033u;  // u8, from 1
constexpr uint32_t kPageRow = 200u, kButtonA = 13u;           // of the Offensive Gear page: the row he is on; the game's number for A
constexpr uint32_t kThresholds = 0x821D4878u + 72u;           // eight u32

// Equipment in the save: 15 u32 per character.
constexpr uint32_t SlotAt(uint32_t slot) { return kSaveData + (kSorin * 15u + slot - 5u) * 4u; }
static_assert(IdOf(kDash) + kSkills <= 50u);  // XP entries per character
constexpr uint32_t XpAt(Skill s) { return kSaveData + (2446u + (kSorin - 1u) * 50u + IdOf(s)) * 4u; }

std::array<std::atomic<int>, kSkills> g_hits{};

uint32_t Load(uint32_t at) {
  return rex::memory::load_and_swap<uint32_t>(REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(at));
}

// His skills are in his skill slots while this exists and he is the character of the menu.
class ShownSlots {
 public:
  explicit ShownSlots(uint8_t* base) : base_(base), on_(REX_LOAD_U8(kCurrentCharacter) == kSorin) {
    if (!on_) return;
    for (uint32_t i = 0; i < kSlots; ++i) {
      real_[i] = REX_LOAD_U32(SlotAt(kFirstSlot + i));
      if (SkillOfGid(real_[i]) != kNone) real_[i] = 0u;  // one page inside another, or a game that ended in one
    }
    outer_ = !t_shown;
    t_shown = true;
    for (uint32_t i = 0; i < kSlots; ++i) {
      REX_STORE_U32(SlotAt(kFirstSlot + i), GidOf(SkillInSlot(kFirstSlot + i, harmony::sorin_counter::On())));
    }
  }
  ~ShownSlots() {
    if (!on_ || !outer_) return;
    uint8_t* base = base_;
    for (uint32_t i = 0; i < kSlots; ++i) REX_STORE_U32(SlotAt(kFirstSlot + i), real_[i]);
    t_shown = false;
  }
  ShownSlots(const ShownSlots&) = delete;
  ShownSlots& operator=(const ShownSlots&) = delete;

 private:
  static thread_local bool t_shown;
  uint8_t* base_;
  bool on_, outer_ = false;
  uint32_t real_[kSlots]{};
};
thread_local bool ShownSlots::t_shown = false;

// While the Offensive Gear page reads the pad with one of his skills selected.
thread_local bool t_on_skill = false;

uint32_t MpOf(Skill s) {
  using harmony::sorin::kTune;
  switch (s) {
    case kDash: return static_cast<uint32_t>(std::lround(kTune.dash_mp));
    case kDistant: return static_cast<uint32_t>(std::lround(kTune.far_mp));
    case kBlades: return static_cast<uint32_t>(std::lround(kTune.blade_mp));
    case kCounter: return static_cast<uint32_t>(std::lround(harmony::sorin::counter::kTune.stance_mp));
    case kRising: return static_cast<uint32_t>(std::lround(harmony::sorin::rise::kTune.mp));
    default: return 0u;  // the awakened form costs focus
  }
}

}  // namespace

int Level(Skill s) {
  if (s <= kNone || s >= kSkills || !REX_KERNEL_MEMORY()) return 1;
  uint32_t thresholds[8];
  for (uint32_t i = 0; i < 8u; ++i) thresholds[i] = Load(kThresholds + i * 4u);
  const int level = LevelOf(Load(XpAt(s)), thresholds);
  return level < skill_levels::kGameMax ? level : skill_levels::Level(kSorin, IdOf(s));
}

bool HidesPress(uint32_t button) { return t_on_skill && button == kButtonA; }

void CountHit(Skill s) {
  if (s > kNone && s < kSkills) g_hits[static_cast<size_t>(s)].fetch_add(1, std::memory_order_relaxed);
}

void AddXp(PPCContext& ctx, uint8_t* base, uint32_t handle) {
  for (int s = 0; s < kSkills; ++s) {
    const int n = g_hits[static_cast<size_t>(s)].exchange(0, std::memory_order_relaxed);
    for (int i = 0; i < n; ++i) {
      const PPCContext saved = ctx;
      ctx.r3.u64 = handle;
      ctx.r4.u64 = kXpKind;
      ctx.r5.u64 = IdOf(static_cast<Skill>(s));
      sub_8245D008(ctx, base);
      ctx = saved;
    }
    if (n > 0 && harmony::testbot::Active()) {
      REXLOG_INFO("[test] sorin skill {} hits {} xp {} level {}", kInfo[s].name, n, Load(XpAt(static_cast<Skill>(s))),
                  Level(static_cast<Skill>(s)));
    }
  }
}

}  // namespace harmony::sorin_skills

using namespace harmony::sorin_skills;

// Rafe's cards are answered in the same hooks: his card behind a question about an item, or -1.
static int CardOf(uint32_t character, uint32_t category, uint32_t id) {
  return character == harmony::rafe::kCharId && category == harmony::rafe::kCategory ? harmony::rafe::CardOfId(id) : -1;
}

// The pages: the equipment page's names, details and drawing, the shop's list of what he wears, and the skill page's
// names, details and drawing.
REX_HOOK_RAW(sub_823E60C8) {
  const ShownSlots shown(base);
  const harmony::rafe_menu::ShownCards rafes(base);
  __imp__sub_823E60C8(ctx, base);
}
REX_HOOK_RAW(sub_823E6340) {
  const ShownSlots shown(base);
  const harmony::rafe_menu::ShownCards rafes(base);
  __imp__sub_823E6340(ctx, base);
}
REX_HOOK_RAW(sub_823E5950) {
  const ShownSlots shown(base);
  const harmony::rafe_menu::ShownCards rafes(base);
  __imp__sub_823E5950(ctx, base);
}
// The step of the Offensive Gear page. A opens the list of what can go into the slot: for his skills it would be empty.
REX_HOOK_RAW(sub_823F3498) {
  t_on_skill = REX_LOAD_U8(kCurrentCharacter) == kSorin && IsSkillSlot(SlotOfRow(REX_LOAD_U32(ctx.r3.u32 + kPageRow)));
  const uint32_t page = ctx.r3.u32;
  harmony::rafe_menu::BeforeStep(base, SlotOfRow(REX_LOAD_U32(page + kPageRow)));
  __imp__sub_823F3498(ctx, base);
  t_on_skill = false;
  harmony::rafe_menu::AfterStep(ctx, base, page);
}
REX_HOOK_RAW(sub_823ED0A0) {
  const ShownSlots shown(base);
  const harmony::rafe_menu::ShownCards rafes(base);
  __imp__sub_823ED0A0(ctx, base);
}
REX_HOOK_RAW(sub_823F3E70) {
  const ShownSlots shown(base);
  const harmony::rafe_menu::ShownCards rafes(base);
  __imp__sub_823F3E70(ctx, base);
}
REX_HOOK_RAW(sub_823F4090) {
  const ShownSlots shown(base);
  const harmony::rafe_menu::ShownCards rafes(base);
  __imp__sub_823F4090(ctx, base);
}
REX_HOOK_RAW(sub_823F36F8) {
  const ShownSlots shown(base);
  const harmony::rafe_menu::ShownCards rafes(base);
  __imp__sub_823F36F8(ctx, base);
}

// sub_823CA6D8(r3 character, r4 item category, r5 id) -> level 1..9, 0 = not owned. More than 9 is for skill_levels.cpp to say.
REX_HOOK_RAW(sub_823CA6D8) {
  const Skill s = ctx.r3.u32 == kSorin ? SkillOfId(ctx.r4.u32, ctx.r5.u32) : kNone;
  if (const int card = CardOf(ctx.r3.u32, ctx.r4.u32, ctx.r5.u32); card >= 0) {
    ctx.r3.u64 = static_cast<uint32_t>(harmony::rafe_cards::Level(card));
    return;
  }
  if (s == kNone) {
    __imp__sub_823CA6D8(ctx, base);
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(std::min(Level(s), harmony::skill_levels::kGameMax));
}

// sub_823CA298(r3 item category, r4 id) -> MP it costs, 0 = none
REX_HOOK_RAW(sub_823CA298) {
  const Skill s = SkillOfId(ctx.r3.u32, ctx.r4.u32);
  if (const int card = CardOf(harmony::rafe::kCharId, ctx.r3.u32, ctx.r4.u32); card >= 0) {
    ctx.r3.u64 = harmony::rafe_menu::MpOf(card);
    return;
  }
  if (s == kNone) {
    __imp__sub_823CA298(ctx, base);
    return;
  }
  ctx.r3.u64 = MpOf(s);
}

// sub_823C90C0(r3 global item id) -> text id of its description
REX_HOOK_RAW(sub_823C90C0) {
  const Skill s = SkillOfGid(ctx.r3.u32);
  if (const int card = harmony::rafe_menu::CardOfGid(ctx.r3.u32); card >= 0) {
    ctx.r3.u64 = harmony::rafe_menu::DescId(card, harmony::rafe_cards::SuitInHand());
    return;
  }
  if (s == kNone) {
    __imp__sub_823C90C0(ctx, base);
    return;
  }
  ctx.r3.u64 = TextId(s, false);
}
