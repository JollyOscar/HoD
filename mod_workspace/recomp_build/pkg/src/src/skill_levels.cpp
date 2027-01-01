// Levels 10 to 15 for everybody's skills (who has them and numbers: skill_levels_core.h).
//
// The game's level lookup (sub_823CA6D8) keeps answering 9 at most, and its other counts stop at nine copies. So everything
// that counts levels stays as it was, the attack of weapons that grow with skills above all (sub_8245D178, mastery_growth.cpp).
// Only these see the higher level:
//  - experience: the game stops at 99,999, where level 9 begins; from there on the mod adds it (AddXp),
//  - copies: souls, dark magic and spells may stack past nine (sub_823C9800, the most of an item the game holds),
//  - power: sub_82533878 is attack1 + (attack2 - attack1) / 8 * r6 with r6 = level - 1 and no limit, so r6 = 9..14
//    gives steps as big as the game's own,
//  - healing: Soul Steal (BeforeHit) and the blood of Dark Metamorphosis (sub_82460B38),
//  - the bar in the equipment menu (sub_823F48E8) and the level written next to an item (sub_823E4AB0).
// Levels 10-12 need Hard+ unlocked, 13-15 Legend: this player's own unlocks, in co-op too. Free Play does not count.
// Each client works out its own player's hits, so a teammate's shot needs nothing.

#include "generated/default/harmonyrecomp_init.h"

#include <array>
#include <atomic>
#include <bit>
#include <optional>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/types.h>

#include "mod_tiers.h"
#include "notice.h"
#include "retired_skills_core.h"
#include "skill_levels.h"
#include "skill_levels_core.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_823C9800);
extern "C" REX_FUNC(__imp__sub_823E4AB0);
extern "C" REX_FUNC(__imp__sub_823F48E8);
extern "C" REX_FUNC(__imp__sub_82547228);
extern "C" REX_FUNC(__imp__sub_82460B38);

namespace {

using namespace harmony::skill_levels;

constexpr uint32_t kSave = 0x82933588u;       // SaveManager
constexpr uint32_t kSaveCharacter = 4033u;    // u8, from 1
constexpr uint32_t kProbeSlot = 49u;          // an experience slot no skill uses
constexpr uint32_t kCharacterOff = 2328u, kLocalOff = 2352u;  // player: character, 1 = this machine's

// The bars of the four skill slots as sub_823F48E8 draws them.
constexpr uint32_t kFirstSkillSlot = 8u, kSkillSlots = 4u;
// The opening in the frame's picture is a little larger than the game's own bar (659, 557, 360 x 4), and in it the picture's
// marks for eight parts show. A black strip covers all of it. The 14 parts of 24, with marks of 2 between them, lie on it
// from the game's own top edge down: any higher and their colour would hide half of the frame's upper line.
constexpr float kBarX = 658.0f, kBarY = 556.0f, kBarH = 5.0f, kPartTop = 1.0f, kBarStep = 64.0f, kPartW = 24.0f, kGap = 2.0f;
constexpr float kBarW = (kPartW + kGap) * kParts - kGap;
constexpr float kBackDepth = 1.24f, kDepth = 1.25f;  // both in front of the frame's picture
constexpr uint32_t kPageLayer = 192u;         // of the menu page
constexpr uint32_t kPlainMaterial = 0x82925068u;

// The effect a player's timed skill runs as: its handle (-1 = none), the skill's id and the kind of the request. And the
// message "touched blood" with the HP in it.
constexpr uint32_t kTimedEffect = 2572u, kTimedId = 2592u, kTimedKind = 2612u, kDarkMagicRequest = 4u;
constexpr uint32_t kMessageId = 4u, kMessageHp = 20u, kTouchedBlood = 274u;

std::atomic<int> g_test_unlock{-1};
thread_local bool t_tetra = false;            // Tetra Spirit is calling its four ghosts
thread_local std::optional<Item> t_cast;      // the skill being cast; category 0 = something else, like a weapon's special attack

uint32_t XpAt(uint32_t character, uint32_t id) { return kSave + 4120u + (2446u + (character - 1u) * 50u + id) * 4u; }

uint32_t CopiesAt(uint32_t gid) { return kSave + 4120u + 1000u + gid; }  // u8, the copies in the upper half

int Unlocked() {
  const int test = g_test_unlock.load(std::memory_order_relaxed);
  if (test >= 0) return Cap(test >= 1, test >= 2);
  return Cap(harmony::mod_tiers::IsHardPlusUnlocked(), harmony::mod_tiers::IsLegendUnlocked());
}

int CopiesLevel(uint8_t* base, Item skill) {
  return std::max(kGameMax, LevelOfCopies(REX_LOAD_U8(CopiesAt(GidOf(skill))) >> 4, Unlocked()));
}

// This machine's own Alucard gets `hp` from one of his healing spells: how much it really is.
int HealOf(uint8_t* base, Item skill, int hp) {
  static std::array<std::atomic<int>, 2> g_left{};
  auto& left = g_left[skill.id == kSoulSteal.id];
  int rest = left.load(std::memory_order_relaxed);
  const int level = CopiesLevel(base, skill), now = Heal(hp, level, &rest);
  left.store(rest, std::memory_order_relaxed);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] skill heal id={} level={} {} -> {}", skill.id, level, hp, now);
  return now;
}

bool OwnAlucard(uint8_t* base, uint32_t player) {
  return player != 0u && REX_LOAD_U32(player + kLocalOff) == 1u && REX_LOAD_U32(player + kCharacterOff) == 2u;
}

uint8_t* GuestBase() {
  auto* mem = REX_KERNEL_MEMORY();
  return mem ? mem->virtual_membase() : nullptr;
}

void Quad(PPCContext& ctx, uint8_t* base, uint32_t layer, float depth, float x0, float y0, float x1, float y1,
          uint32_t rgba) {
  ctx.r3.u64 = 13u;  // quads
  ctx.r4.u64 = 4u;   // corners
  ctx.r6.u64 = 0u;   // no texture
  ctx.r7.u64 = layer;
  ctx.r8.u64 = REX_LOAD_U32(kPlainMaterial);
  ctx.r9.u64 = 1u;
  ctx.f1.f64 = depth;
  sub_824714E0(ctx, base);
  const uint32_t at = ctx.r3.u32;
  if (at == 0u) return;
  const float corner[4][2] = {{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}};
  const auto put = [&](uint32_t to, float value) { REX_STORE_U32(to, std::bit_cast<uint32_t>(value)); };
  for (uint32_t i = 0; i < 4u; ++i) {
    put(at + i * 40u, corner[i][0]);
    put(at + i * 40u + 4u, corner[i][1]);
    put(at + i * 40u + 8u, 0.0f);
    put(at + i * 40u + 12u, 1.0f);
    REX_STORE_U32(at + i * 40u + 28u, rgba);
  }
}

void DrawBar(PPCContext& ctx, uint8_t* base, uint32_t layer, uint32_t slot, int cap, const std::array<float, kParts>& fill) {
  const float y0 = kBarY + kBarStep * static_cast<float>(slot), y1 = y0 + kBarH;
  const float top = y0 + kPartTop;
  Quad(ctx, base, layer, kBackDepth, kBarX, y0, kBarX + kBarW, y1, kFrame);  // seen above and between the parts
  for (int part = 0; part < kParts; ++part) {
    const float x0 = kBarX + (kPartW + kGap) * static_cast<float>(part);
    const float filled = fill[part], split = x0 + kPartW * filled;
    if (filled < 1.0f) Quad(ctx, base, layer, kDepth, split, top, x0 + kPartW, y1, BackColour(part, cap));
    if (filled > 0.0f) Quad(ctx, base, layer, kDepth, x0, top, split, y1, FillColour(part));
  }
}

}  // namespace

namespace harmony::skill_levels {

uint32_t CategoryOfHit(uint32_t character, uint32_t kind, uint32_t id) {
  const uint32_t category = SkillOf(character, kind, id).category;
  return ByCopies(category) ? 0u : category;
}

bool Covers(uint32_t character, uint32_t category, uint32_t id) { return Has(character, category, id); }

int Level(uint32_t character, uint32_t id) {
  uint8_t* base = GuestBase();
  return base ? LevelOf(REX_LOAD_U32(XpAt(character, id)), Unlocked()) : kGameMax;
}

bool AddXp(uint32_t character, uint32_t category, uint32_t id, void (*add)(void* arg, uint32_t id), void* arg) {
  uint8_t* base = GuestBase();
  if (!base || !Has(character, category, id) || ByCopies(category)) return false;
  const uint32_t xp = REX_LOAD_U32(XpAt(character, id));
  if (xp < kGameMaxXp) return false;
  // The game's add would cut the count back to 99,999. It runs on an empty slot instead, to see what the hit is worth.
  const uint32_t probe = XpAt(character, kProbeSlot);
  const uint32_t before = REX_LOAD_U32(probe);
  REX_STORE_U32(probe, 0u);
  add(arg, kProbeSlot);
  const uint32_t gain = REX_LOAD_U32(probe);
  REX_STORE_U32(probe, before);
  const int cap = Unlocked();
  const uint32_t now = Add(xp, gain, cap);
  if (now != xp) REX_STORE_U32(XpAt(character, id), now);
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] skill xp char={} id={} {} + {} -> {} cap={}", character, id, xp, gain, now, cap);
  }
  return true;
}

Casting::Casting(uint32_t request_kind, uint32_t id) { t_cast = Item{CategoryOfRequest(request_kind), id}; }
Casting::~Casting() { t_cast.reset(); }

void BeforePower(PPCContext& ctx, uint8_t* base) {
  if (CategoryOfKind(ctx.r3.u32) == 0u) return;
  const uint32_t from = ctx.r6.u32 & 0xFFu;
  const bool log = harmony::testbot::Active();
  if (from != static_cast<uint32_t>(kGameMax - 1) && !log) return;  // used below level 9
  const PPCContext saved = ctx;
  ctx.r3.u64 = saved.r5.u32;
  sub_8245CD58(ctx, base);  // owner handle -> player
  const uint32_t player = ctx.r3.u32;
  ctx = saved;
  if (player == 0u || REX_LOAD_U32(player + kLocalOff) != 1u) return;
  const uint32_t character = REX_LOAD_U32(player + kCharacterOff);
  Item skill = t_cast ? *t_cast : SkillOf(character, ctx.r3.u32, ctx.r4.u32);
  if (t_tetra && skill.category == kSummonSpirit.category && skill.id == kSummonSpirit.id) skill = kTetraSpirit;
  if (!Has(character, skill.category, skill.id)) return;
  int level = static_cast<int>(from) + 1;
  if (level == kGameMax) {
    level = ByCopies(skill.category) ? CopiesLevel(base, skill) : Level(character, skill.id);
    ctx.r6.u64 = static_cast<uint32_t>(level - 1);
  }
  if (log) {
    REXLOG_INFO("[test] skill power char={} category={} id={} level={} (asked for kind {} id {})", character, skill.category, skill.id,
                level, ctx.r3.u32, ctx.r4.u32);
  }
}

void BeforeHit(PPCContext& ctx, uint8_t* base) {
  if (ctx.f1.f64 != -kSoulHeal || !OwnAlucard(base, ctx.r3.u32)) return;
  ctx.f1.f64 = -static_cast<double>(HealOf(base, kSoulSteal, 1));
}

void OnMainLoopTick(uint8_t* base) {
  // Every frame and not once at the start: the game reads the save late, and again when another profile is picked.
  const int found = retired_skills::CleanSave(base + kSave + 4120u);
  if (found == 0) return;
  REXLOG_INFO("[mod] {} old +1 / +2 skills in the save became the normal ones", found);
  notice::Post("The +1 and +2 skills are gone: every skill now goes up to level 15. Yours became the normal ones.", 12.0);
}

bool TestSetLevel(uint32_t character, uint32_t category, uint32_t id, int level, uint32_t less) {
  uint8_t* base = GuestBase();
  if (!harmony::testbot::Active() || !base || !Has(character, category, id) || level < kGameMax || level > kMax) return false;
  const uint32_t own = CopiesAt(GidOf({category, id}));
  const uint32_t copies = ByCopies(category) ? static_cast<uint32_t>(level) : std::max(1u, static_cast<uint32_t>(REX_LOAD_U8(own)) >> 4);
  REX_STORE_U8(own, static_cast<uint8_t>(copies << 4 | (REX_LOAD_U8(own) & 0x0Fu)));
  if (!ByCopies(category)) REX_STORE_U32(XpAt(character, id), XpOf(level) - less);
  return true;
}

void TestUnlock(int tier) {
  if (harmony::testbot::Active()) g_test_unlock = tier;
}

}  // namespace harmony::skill_levels

// sub_823C9800(r3 global item id) -> the most of an item the game holds: 0, 1 or 9.
REX_HOOK_RAW(sub_823C9800) {
  const uint32_t gid = ctx.r3.u32;
  __imp__sub_823C9800(ctx, base);
  const Item item = ItemOf(gid);
  if (ctx.r3.u32 != static_cast<uint32_t>(kGameMax) || FullStack(item.category, item.id) == kGameMax) return;
  ctx.r3.u64 = static_cast<uint32_t>(MostCopies(Unlocked(), REX_LOAD_U8(CopiesAt(gid)) >> 4));
}

// sub_823F48E8(r3 menu page): the level bars of the four skill slots. Ours cover the game's.
REX_HOOK_RAW(sub_823F48E8) {
  const uint32_t character = REX_LOAD_U8(kSave + kSaveCharacter);
  const uint32_t layer = REX_LOAD_U32(ctx.r3.u32 + kPageLayer);
  __imp__sub_823F48E8(ctx, base);
  const PPCContext saved = ctx;
  const int cap = Unlocked();
  for (uint32_t slot = 0; slot < kSkillSlots; ++slot) {
    const uint32_t gid = REX_LOAD_U32(kSave + 4120u + (character * 15u + kFirstSkillSlot + slot - 5u) * 4u);
    if (!HasGid(character, gid)) continue;
    const Item item = ItemOf(gid);
    std::array<float, kParts> fill{};
    if (ByCopies(item.category)) {
      const int copies = REX_LOAD_U8(CopiesAt(gid)) >> 4;
      for (int part = 0; part < kParts; ++part) fill[part] = FilledByCopies(part, copies, cap);
    } else {
      ctx.r3.u64 = character;
      ctx.r4.u64 = gid;
      sub_823E5050(ctx, base);  // how far the game's own bar is filled
      const float growth = static_cast<float>(ctx.f1.f64);
      const uint32_t xp = REX_LOAD_U32(XpAt(character, item.id));
      for (int part = 0; part < kParts; ++part) fill[part] = Filled(part, growth, xp, cap);
    }
    DrawBar(ctx, base, layer, slot, cap, fill);
  }
  ctx = saved;
}

// sub_823E4AB0(r3 global item id, r4 -> first number, ...): the numbers in an item's details, for a use-levelled skill its level.
REX_HOOK_RAW(sub_823E4AB0) {
  const uint32_t gid = ctx.r3.u32, number = ctx.r4.u32;
  __imp__sub_823E4AB0(ctx, base);
  const uint32_t character = REX_LOAD_U8(kSave + kSaveCharacter);
  const Item item = ItemOf(gid);
  if (!HasGid(character, gid) || ByCopies(item.category) || REX_LOAD_U32(number) != static_cast<uint32_t>(kGameMax)) return;
  REX_STORE_U32(number, static_cast<uint32_t>(Level(character, item.id)));
}

// sub_82460B38(r3 player, r4 message): the blood of Dark Metamorphosis is a message with the HP in it.
REX_HOOK_RAW(sub_82460B38) {
  const uint32_t player = ctx.r3.u32, message = ctx.r4.u32, at = message + kMessageHp;
  if ((REX_LOAD_U32(message + kMessageId) & 0x7FFFFFFFu) != kTouchedBlood || !OwnAlucard(base, player) ||
      REX_LOAD_U32(player + kTimedEffect) == ~0u || REX_LOAD_U32(player + kTimedId) != kDarkMetamorphosis.id ||
      REX_LOAD_U32(player + kTimedKind) != kDarkMagicRequest) {
    __imp__sub_82460B38(ctx, base);
    return;
  }
  const uint32_t before = REX_LOAD_U32(at);
  const int hp = static_cast<int>(std::bit_cast<float>(before));  // the game has rounded it
  if (hp > 0) REX_STORE_U32(at, std::bit_cast<uint32_t>(static_cast<float>(HealOf(base, kDarkMetamorphosis, hp))));
  __imp__sub_82460B38(ctx, base);
  REX_STORE_U32(at, before);
}

// sub_82547228(r3 Tetra Spirit): calls its four ghosts.
REX_HOOK_RAW(sub_82547228) {
  t_tetra = true;
  __imp__sub_82547228(ctx, base);
  t_tetra = false;
}
