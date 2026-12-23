// +1 / +2 subweapons and spells for Getsu Fuma, Charlotte and Yoko (tables: patchers/custom_skills.py).
//
// The game knows a skill by its id everywhere: the character module picks the cast animation from it,
// the shot code the shot, the loader the sprites. A new id matches none of these. So whenever the game
// takes a skill out of a player's four skill slots to use it, it sees the vanilla skill the +1 / +2 one is
// made from, and the attack, its MP cost and what teammates see are that skill's. Only the attack power is
// looked up with the item really used.
//
// Level: a +1 / +2 skill has its own, which makes only that skill stronger, like the vanilla ones: Fuma's and Yoko's
// grow with use (the game's save has 50 XP slots per character, by skill id, and most are empty), Charlotte's with
// copies. It never feeds the vanilla skill's level, because that one raises weapon attack for good (MasteryId).
//
// Charlotte learns hers like the vanilla spells, by absorbing the enemy's attack with her book: on Hard+ the attack
// teaches the +1 in place of the vanilla spell, on Legend the +2 (sub_8244B838). Same odds.
//
// Each client works out its own player's hits, so a teammate's copy of a shot is display only.

#include "generated/default/harmonyrecomp_init.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>

#include "custom_skills.h"
#include "custom_skills_core.h"
#include "mod_tiers.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8244B838);
extern "C" REX_FUNC(__imp__sub_82450C88);
extern "C" REX_FUNC(__imp__sub_82451BA8);
extern "C" REX_FUNC(__imp__sub_824626F0);
extern "C" REX_FUNC(__imp__sub_8248A690);
extern "C" REX_FUNC(__imp__sub_8248AF98);
extern "C" REX_FUNC(__imp__sub_8248D998);

namespace {

using namespace harmony::custom_skills;

constexpr uint32_t kSlotsOff = 2504u;     // player -> {gid per equipment slot}
constexpr uint32_t kFirstSkillSlot = 8u;  // 8..11
constexpr uint32_t kSkillSlots = 4u;
constexpr uint32_t kCharacterOff = 2328u; // the character's number, from 1
constexpr uint32_t kLocalOff = 2352u;     // 1 = this machine's player
constexpr uint32_t kSpellKind = 8u;       // sub_82533878's kind for Charlotte's spells
constexpr uint32_t kUsedOff = 2736u;      // which attack the skill just started is: 2..5 = slot 8..11

constexpr uint32_t kCharTable = 0x8291D968u;  // -> {?, begin, end} of 808-byte character records
constexpr uint32_t kCharRecordSize = 808u;
constexpr uint32_t kAttackManager = 0x8291D9F0u;  // -> attacks: +172 = {handle, attack, ?, ?} per slot

// While the power of Charlotte's +1 / +2 spell is worked out: copies of it and of the vanilla one. Else 0.
thread_local uint32_t t_own_copies = 0u, t_vanilla_copies = 0u;

std::atomic<uint32_t> g_test_wear{0u};
std::array<uint32_t, 8> g_last{};  // the local player's last used item per vanilla skill, newest first

// The +1 / +2 of each use-levelled skill the local player used most recently, and when (steady clock ms).
struct Upgrade {
  std::atomic<uint32_t> gid{0u};
  std::atomic<int64_t> at_ms{0};
};
std::array<Upgrade, kUseLevelled> g_upgrades;

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

uint32_t LastUsed(uint32_t base_gid) {
  for (const uint32_t gid : g_last) {
    if (gid != 0u && BaseGid(gid) == base_gid) return gid;
  }
  return 0u;
}

void Remember(uint32_t gid) {
  uint32_t carry = gid;
  for (uint32_t& entry : g_last) {
    const uint32_t old = entry;
    entry = carry;
    if (old == 0u || BaseGid(old) == BaseGid(gid)) return;
    carry = old;
  }
}

// Shows the vanilla skills in the player's four skill slots while it exists.
class VanillaSlots {
 public:
  VanillaSlots(uint8_t* base, uint32_t player) : base_(base) {
    slots_ = player != 0u ? REX_LOAD_U32(player + kSlotsOff) : 0u;
    if (slots_ == 0u) return;
    for (uint32_t i = 0; i < kSkillSlots; ++i) {
      const uint32_t at = slots_ + (kFirstSkillSlot + i) * 4u;
      real_[i] = REX_LOAD_U32(at);
      if (BaseGid(real_[i]) != real_[i]) REX_STORE_U32(at, BaseGid(real_[i]));
    }
  }
  ~VanillaSlots() {
    uint8_t* base = base_;
    if (slots_ == 0u) return;
    for (uint32_t i = 0; i < kSkillSlots; ++i) {
      const uint32_t at = slots_ + (kFirstSkillSlot + i) * 4u;
      if (BaseGid(real_[i]) != real_[i] && REX_LOAD_U32(at) == BaseGid(real_[i])) REX_STORE_U32(at, real_[i]);
    }
  }
  VanillaSlots(const VanillaSlots&) = delete;
  VanillaSlots& operator=(const VanillaSlots&) = delete;

  uint32_t Real(uint32_t slot) const {
    return slot >= kFirstSkillSlot && slot < kFirstSkillSlot + kSkillSlots ? real_[slot - kFirstSkillSlot] : 0u;
  }

 private:
  uint8_t* base_;
  uint32_t slots_ = 0u;
  uint32_t real_[kSkillSlots]{};
};

// Copies of all spells in Charlotte's own list that count as a full collection: nine of each.
uint32_t MostCopies(uint8_t* base) {
  const uint32_t chars = REX_LOAD_U32(kCharTable);
  if (chars == 0u) return 0u;
  const uint32_t end = REX_LOAD_U32(chars + 8u);
  for (uint32_t rec = REX_LOAD_U32(chars + 4u); rec != 0u && rec + kCharRecordSize <= end; rec += kCharRecordSize) {
    if (REX_LOAD_U32(rec) == CharacterOf(kSpell)) return REX_LOAD_U16(rec + 790u) * 9u;
  }
  return 0u;
}

// Where the attack that hit a player (sub_8244B838's r4) keeps the item it teaches, 0 = no such attack any more.
// The game finds the attack by its handle in the same way.
uint32_t TaughtItemAt(uint8_t* base, uint32_t hit) {
  const uint32_t box = hit != 0u ? REX_LOAD_U32(hit) : 0u;
  const uint32_t handle = box != 0u ? REX_LOAD_U32(box + 16u) : 0u;
  const uint32_t manager = REX_LOAD_U32(kAttackManager);
  if (handle == 0u || manager == 0u) return 0u;
  const uint32_t entry = REX_LOAD_U32(manager + 172u) + (handle & 0xFFFFu) * 16u;
  if (REX_LOAD_U32(entry) != handle) return 0u;
  const uint32_t attack = REX_LOAD_U32(entry + 4u);
  return attack != 0u ? attack + 280u : 0u;
}

uint32_t BaseOfKind(uint32_t kind, uint32_t id) { return BaseOf(CategoryOfKind(kind), id); }

}  // namespace

namespace harmony::custom_skills {

void TestWear(uint32_t gid) { g_test_wear = gid; }

uint32_t MasteryId(uint32_t kind, uint32_t id) {
  const uint32_t category = CategoryOfKind(kind);
  if (category == 0u) return id;
  const uint32_t gid = GidOf(category, id);
  const uint32_t index = UseLevelIndex(gid);
  if (index == kNoUseLevel) return id;
  const Upgrade& up = g_upgrades[index];
  return XpGid(gid, LastUsed(gid), up.gid, NowMs() - up.at_ms) - ItemOf(gid).first_gid;
}

void BeforeSkillPower(PPCContext& ctx, uint8_t* base) {
  const uint32_t soul_spell = SpellOfSoulShot(ctx.r3.u32, ctx.r4.u32);
  const uint32_t category = soul_spell != kNoSpell ? kSpell : CategoryOfKind(ctx.r3.u32);
  const uint32_t id = soul_spell != kNoSpell ? soul_spell : ctx.r4.u32;
  if (category == 0u) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = saved.r5.u32;
  sub_8245CD58(ctx, base);  // owner handle -> player
  const uint32_t player = ctx.r3.u32;
  ctx = saved;
  // Nobody else has these skills. Soma's own souls 39 and 3 come through here too, and g_last outlives a change of character.
  const uint32_t character = player != 0u ? REX_LOAD_U32(player + kCharacterOff) : 0u;
  if (character != CharacterOf(category)) {
    if (soul_spell != kNoSpell && harmony::testbot::Active()) REXLOG_INFO("[test] soul {} of character {} keeps its power", ctx.r4.u32, character);
    return;
  }
  const uint32_t gear = REX_LOAD_U32(player + kSlotsOff);
  if (gear == 0u) return;
  uint32_t slots[kSkillSlots];
  for (uint32_t i = 0; i < kSkillSlots; ++i) slots[i] = REX_LOAD_U32(gear + (kFirstSkillSlot + i) * 4u);
  const uint32_t gid = GidOf(category, id);
  const bool local = REX_LOAD_U32(player + kLocalOff) == 1u;
  const uint32_t used = UsedFor(gid, local ? LastUsed(gid) : 0u, slots);
  if (used == gid) return;
  if (soul_spell != kNoSpell) ctx.r3.u64 = kSpellKind;
  ctx.r4.u64 = used - ItemOf(used).first_gid;
  if (local) {
    const PPCContext call = ctx;
    ctx.r3.u64 = CharacterOf(category);
    ctx.r4.u64 = category;
    ctx.r5.u64 = used - ItemOf(used).first_gid;
    sub_823CA6D8(ctx, base);  // level 1..9, 0 = not owned
    const uint32_t level = ctx.r3.u32;
    if (category == kSpell) {
      ctx = call;
      ctx.r3.u64 = CharacterOf(category);
      ctx.r4.u64 = category;
      ctx.r5.u64 = id;
      sub_823CA6D8(ctx, base);  // a spell's level = its copies
      t_own_copies = level;
      t_vanilla_copies = ctx.r3.u32;
    }
    ctx = call;
    ctx.r6.u64 = level > 0u ? level - 1u : 0u;
  }
  if (harmony::testbot::Active()) REXLOG_INFO("[test] skill power {} for {} level {}", used, gid, ctx.r6.u32);
}

void AfterSkillPower() { t_own_copies = t_vanilla_copies = 0u; }

}  // namespace harmony::custom_skills

// sub_8244B838(r3 player, r4 hit): Charlotte's book catches an enemy attack; the roll, the item she gets and the name on
// screen all come from the attack's item, so that one is swapped for as long as the game looks at it.
REX_HOOK_RAW(sub_8244B838) {
  const uint32_t hit = ctx.r4.u32;
  const int tier = harmony::mod_tiers::ActiveHardTierLevel();
  const uint32_t at = tier > 0 || harmony::testbot::Active() ? TaughtItemAt(base, hit) : 0u;
  const uint32_t gid = at != 0u ? REX_LOAD_U32(at) : 0u;
  const uint32_t learned = ItemOf(gid).category == kSpell ? GidOf(kSpell, LearnedSpell(gid - kSpellGid, tier)) : gid;
  if (gid != 0u && harmony::testbot::Active()) {
    REXLOG_INFO("[test] absorb: attack with {} teaches {} (tier {})", gid, learned, tier);
  }
  if (learned == gid) {
    __imp__sub_8244B838(ctx, base);
    return;
  }
  REX_STORE_U32(at, learned);
  __imp__sub_8244B838(ctx, base);
  if (TaughtItemAt(base, hit) == at && REX_LOAD_U32(at) == learned) REX_STORE_U32(at, gid);
}

// sub_82450C88(r3 player) -> 1 when a skill was started: the local player pressed the skill button.
REX_HOOK_RAW(sub_82450C88) {
  const uint32_t player = ctx.r3.u32;
  if (const uint32_t wear = g_test_wear.exchange(0u); wear != 0u && REX_LOAD_U32(player + kSlotsOff) != 0u) {
    REX_STORE_U32(REX_LOAD_U32(player + kSlotsOff) + kFirstSkillSlot * 4u, wear);
  }
  const VanillaSlots slots(base, player);
  __imp__sub_82450C88(ctx, base);
  if (ctx.r3.u32 == 0u) return;
  const uint32_t gid = slots.Real(REX_LOAD_U32(player + kUsedOff) + kFirstSkillSlot - 2u);
  if (ItemOf(gid).category == 0u) return;
  Remember(gid);
  if (const uint32_t index = UseLevelIndex(BaseGid(gid)); index != kNoUseLevel && BaseGid(gid) != gid) {
    g_upgrades[index].gid = gid;
    g_upgrades[index].at_ms = NowMs();
  }
  if (harmony::testbot::Active()) REXLOG_INFO("[test] skill {} used as {}", gid, BaseGid(gid));
}

// sub_82451BA8(r3 player) -> f1: the share of all her spell copies the local player owns, part of every spell's power.
// Its other caller (what teammates are told) runs outside a power call and keeps the game's value.
REX_HOOK_RAW(sub_82451BA8) {
  __imp__sub_82451BA8(ctx, base);
  if (t_own_copies == 0u) return;
  ctx.f1.f64 = Collection(static_cast<float>(ctx.f1.f64), t_own_copies, t_vanilla_copies, MostCopies(base));
}

// sub_824626F0(r3 player, r4 packet, r5): a teammate's packet. "Attack started" names the slot only.
REX_HOOK_RAW(sub_824626F0) {
  const VanillaSlots slots(base, ctx.r3.u32);
  __imp__sub_824626F0(ctx, base);
}

// Sprites and code of an equipped skill, loaded ahead: sub_8248A690(r3 kind, r4 id), sub_8248AF98(r3 spell)
// and sub_8248D998(r3 kind, r4 id).
REX_HOOK_RAW(sub_8248A690) {
  ctx.r4.u64 = BaseOfKind(ctx.r3.u32, ctx.r4.u32);
  __imp__sub_8248A690(ctx, base);
}

REX_HOOK_RAW(sub_8248AF98) {
  ctx.r3.u64 = BaseOf(kSpell, ctx.r3.u32);
  __imp__sub_8248AF98(ctx, base);
}

REX_HOOK_RAW(sub_8248D998) {
  ctx.r4.u64 = BaseOfKind(ctx.r3.u32, ctx.r4.u32);
  __imp__sub_8248D998(ctx, base);
}
