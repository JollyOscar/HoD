// Rafe's cards on the game's own Offensive Gear page (what stands where, texts, icons: rafe_menu_core.h).
//
// The cards are no items: his skill slots in the save are empty and stay empty. While one of the game's menu functions fills or draws
// a page for him those slots hold the ids of his cards, and what the page then asks about an item is answered in the hooks Sorin's
// skills have already (one hook per function): name in special_items.cpp, icon in cards.cpp, texts in sorin_slot.cpp, the rest in
// sorin_skills.cpp. The level bar (sub_823E5050) is hooked here.

#include "generated/default/harmonyrecomp_init.h"

#include "rafe_menu.h"

#include <atomic>
#include <cmath>

#include <rex/hook.h>
#include <rex/logging.h>

#include "mod_extras.h"
#include "rafe_core.h"
#include "rafe_text.h"

extern "C" REX_FUNC(__imp__sub_82445228);  // sub_82445228(button, pad) -> pressed this frame
extern "C" REX_FUNC(__imp__sub_823E5050);
extern "C" REX_FUNC(sub_823DC270);  // menu sound
extern "C" REX_FUNC(sub_823F3E70);  // the page's names
extern "C" REX_FUNC(sub_823F4090);  // the details of its row

namespace harmony::rafe_menu {
namespace {

constexpr uint32_t kSaveManager = 0x82933588u;
constexpr uint32_t kCurrentCharacter = kSaveManager + 4033u;  // u8, from 1
constexpr uint32_t kButtonA = 13u, kConfirmSound = 4u;
constexpr uint32_t SlotAt(uint32_t slot) { return kSaveManager + 4120u + (kRafe * 15u + slot - 5u) * 4u; }  // 15 u32 per character

std::atomic<int> g_suit{kFlame};
int StartLevel(int card) { return StartsWith(card) && Usable(card) ? 1 : 0; }
Suit StartSuit() { return static_cast<Suit>(g_suit.load(std::memory_order_relaxed)); }
void SetStartSuit(Suit suit) { g_suit.store(suit, std::memory_order_relaxed); }
Source g_source{&StartLevel, &StartSuit, &SetStartSuit};

thread_local bool t_shown = false;
thread_local uint32_t t_row_slot = 0;     // the row's slot inside the page's step, 0 = not on one of his cards
thread_local bool t_new_suit = false;

bool IsHis(uint8_t* base) { return REX_LOAD_U8(kCurrentCharacter) == kRafe; }

}  // namespace

void SetSource(const Source& source) { g_source = source; }
int Level(int card) { return card >= 0 && card < kCards ? g_source.level(card) : 0; }
Suit SuitInHand() { return g_source.suit_in_hand(); }

ShownCards::ShownCards(uint8_t* base) : base_(base) {
  if (t_shown || !IsHis(base)) return;  // one page inside another: the outer one put them there
  on_ = t_shown = true;
  for (uint32_t i = 0; i < kSlots; ++i) {
    const uint32_t slot = kFirstSlot + i;
    real_[i] = REX_LOAD_U32(SlotAt(slot));
    if (CardOfGid(real_[i]) >= 0) real_[i] = 0u;  // a game that ended inside a page
    REX_STORE_U32(SlotAt(slot), GidOf(CardInSlot(slot, SuitInHand(), &Level)));
  }
}

ShownCards::~ShownCards() {
  if (!on_) return;
  uint8_t* base = base_;
  for (uint32_t i = 0; i < kSlots; ++i) REX_STORE_U32(SlotAt(kFirstSlot + i), real_[i]);
  t_shown = false;
}

void BeforeStep(uint8_t* base, uint32_t row_slot) {
  t_row_slot = IsHis(base) && row_slot >= kFirstSlot && row_slot <= kSuitSlot ? row_slot : 0u;
  t_new_suit = false;
}

void AfterStep(PPCContext& ctx, uint8_t* base, uint32_t page) {
  t_row_slot = 0u;
  if (!t_new_suit) return;
  t_new_suit = false;
  const PPCContext saved = ctx;
  ctx.r3.u64 = kConfirmSound;
  sub_823DC270(ctx, base);
  ctx.r3.u64 = page;
  sub_823F3E70(ctx, base);
  ctx.r3.u64 = page;
  sub_823F4090(ctx, base);
  ctx = saved;
}

bool HidesPress(PPCContext& ctx, uint8_t* base) {
  if (t_row_slot == 0u || ctx.r3.u32 != kButtonA) return false;
  if (t_row_slot != kSuitSlot) return true;  // an Arcana: there is nothing to pick
  const PPCContext saved = ctx;
  __imp__sub_82445228(ctx, base);
  const bool pressed = (ctx.r3.u32 & 0xFFu) != 0u;
  ctx = saved;
  const Suit now = SuitInHand(), next = NextSuit(now, &Level);
  if (pressed && next != now) {
    g_source.set_suit(next);
    t_new_suit = true;
    REXLOG_INFO("[rafe] Suit in hand from the menu: {}", kInfo[CardOf(next)].name);
  }
  return true;
}

uint32_t MpOf(int card) {
  const Arcana arcana = ArcanaOfCard(card);
  return Is(arcana) ? static_cast<uint32_t>(std::lround(harmony::rafe::MpOf(arcana, SuitInHand()))) : 0u;
}

void OnMainLoopTick(uint8_t* base) {
  if (!harmony::extras::HasRafe()) return;
  if (!harmony::rafe::NeedsWhip(REX_LOAD_U32(SlotAt(0)))) return;
  REX_STORE_U32(SlotAt(0), harmony::rafe::kStartWhipGid);
  REXLOG_INFO("[rafe] his hand was empty: his first whip is back in it");
}

}  // namespace harmony::rafe_menu

// sub_823E5050(r3 character, r4 global item id) -> how far the level bar of a skill slot is filled, 0..1, below 0 = none
REX_HOOK_RAW(sub_823E5050) {
  using namespace harmony::rafe_menu;
  const int card = ctx.r3.u32 == harmony::rafe::kRafe ? CardOfGid(ctx.r4.u32) : -1;
  if (card < 0) {
    __imp__sub_823E5050(ctx, base);
    return;
  }
  ctx.f1.f64 = BarOf(Level(card));
}
