// Rafe's cards on the game's own Offensive Gear page (what stands where, texts, icons: rafe_menu_core.h).
//
// The cards are no items: his skill slots in the save are empty and stay empty. While one of the game's menu functions fills or draws
// a page for him those slots hold the ids of his cards, and what the page then asks about an item is answered in the hooks Sorin's
// skills have already (one hook per function): name in special_items.cpp, icon in cards.cpp, texts in sorin_slot.cpp, the rest in
// sorin_skills.cpp. The level bar (sub_823E5050) is hooked here.

#include "generated/default/harmonyrecomp_init.h"

#include "rafe_menu.h"

#include <cmath>

#include <rex/hook.h>
#include <rex/logging.h>

#include "dlc.h"
#include "mod_extras.h"
#include "rafe_cards.h"
#include "rafe_core.h"
#include "rafe_text.h"

extern "C" REX_FUNC(__imp__sub_82445228);  // sub_82445228(button, pad) -> pressed this frame
extern "C" REX_FUNC(__imp__sub_823E5050);
extern "C" REX_FUNC(__imp__sub_823F3010);  // makes the page: r3 = page, r4 = its session
extern "C" REX_FUNC(sub_823DC270);  // menu sound
extern "C" REX_FUNC(sub_823F3E70);  // the page's names
extern "C" REX_FUNC(sub_823F4090);  // the details of its row

namespace harmony::rafe_menu {
namespace {

using rafe_cards::Level;
using rafe_cards::SuitInHand;

constexpr uint32_t kSaveManager = 0x82933588u;
constexpr uint32_t kCurrentCharacter = kSaveManager + 4033u;  // u8, from 1
constexpr uint32_t kPageLeaves = 206u, kPageSession = 208u, kSessionRow = 4u;  // of the page: u8, 1 = on to the list; -> the row
constexpr uint32_t kButtonA = 13u, kConfirmSound = 4u;
constexpr uint32_t SlotAt(uint32_t slot) { return kSaveManager + 4120u + (kCharId * 15u + slot - 5u) * 4u; }  // 15 u32 per character

thread_local bool t_shown = false;
thread_local uint32_t t_row_slot = 0;     // the row's slot inside the page's step, 0 = not on one of his cards
thread_local bool t_new_suit = false;
thread_local bool t_picks_subweapon = false;  // the list of his subweapons was opened from this page

bool IsHis(uint8_t* base) { return REX_LOAD_U8(kCurrentCharacter) == kCharId; }

}  // namespace

ShownCards::ShownCards(uint8_t* base) : base_(base) {
  if (t_shown || !IsHis(base)) return;  // one page inside another: the outer one put them there
  on_ = t_shown = true;
  for (uint32_t i = 0; i < kSlots; ++i) {
    const uint32_t slot = kFirstSlot + i;
    real_[i] = REX_LOAD_U32(SlotAt(slot));
    if (CardOfGid(real_[i]) >= 0) real_[i] = 0u;  // a game that ended inside a page
    REX_STORE_U32(SlotAt(slot), GidOf(CardInSlot(slot, SuitInHand(), &Level)));
  }
  real_row_ = REX_LOAD_U32(SlotAt(kSubweaponRowSlot));
  if (IsSubweapon(real_row_)) real_row_ = 0u;  // the same: nothing of his is ever worn there
  REX_STORE_U32(SlotAt(kSubweaponRowSlot), real_[kSubweaponSlot - kFirstSlot]);
}

ShownCards::~ShownCards() {
  if (!on_) return;
  uint8_t* base = base_;
  for (uint32_t i = 0; i < kSlots; ++i) REX_STORE_U32(SlotAt(kFirstSlot + i), real_[i]);
  REX_STORE_U32(SlotAt(kSubweaponRowSlot), real_row_);
  t_shown = false;
}

void BeforePage(uint8_t* base, uint32_t session) {
  if (!t_picks_subweapon) return;
  t_picks_subweapon = false;
  if (IsHis(base) && session != 0u && REX_LOAD_U32(session + kSessionRow) == kRowOfItsList) REX_STORE_U32(session + kSessionRow, kSubweaponRow);
}

void BeforeStep(uint8_t* base, uint32_t row_slot) {
  t_row_slot = IsHis(base) && row_slot >= kFirstSlot && row_slot <= kSubweaponRowSlot ? row_slot : 0u;
  t_new_suit = false;
}

void AfterStep(PPCContext& ctx, uint8_t* base, uint32_t page) {
  const bool on_subweapon = t_row_slot == kSubweaponRowSlot;
  t_row_slot = 0u;
  if (on_subweapon && REX_LOAD_U8(page + kPageLeaves) != 0u) {  // A: the game goes on to the list of this row
    const uint32_t session = REX_LOAD_U32(page + kPageSession);
    if (session != 0u && REX_LOAD_U32(session + kSessionRow) == kSubweaponRow) {
      REX_STORE_U32(session + kSessionRow, kRowOfItsList);
      t_picks_subweapon = true;
    }
    return;
  }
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
  if (t_row_slot == 0u || t_row_slot == kSubweaponRowSlot || ctx.r3.u32 != kButtonA) return false;
  if (t_row_slot != kSuitSlot) return true;  // an Arcana: there is nothing to pick
  const PPCContext saved = ctx;
  __imp__sub_82445228(ctx, base);
  const bool pressed = (ctx.r3.u32 & 0xFFu) != 0u;
  ctx = saved;
  const Suit now = SuitInHand(), next = NextSuit(now, &Level);
  if (pressed && next != now && rafe_cards::SetSuit(next)) {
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
  // His own whips are in the files of the Fuma DLC.
  REX_STORE_U32(SlotAt(0), harmony::HasFumaDlc() ? harmony::rafe::kStartWhipGid : harmony::rafe::kSpareWhipGid);
  REXLOG_INFO("[rafe] his hand was empty: his first whip is back in it");
}

}  // namespace harmony::rafe_menu

// sub_823E5050(r3 character, r4 global item id) -> how far the level bar of a skill slot is filled, 0..1, below 0 = none
REX_HOOK_RAW(sub_823E5050) {
  using namespace harmony::rafe_menu;
  const int card = ctx.r3.u32 == harmony::rafe::kCharId ? CardOfGid(ctx.r4.u32) : -1;
  if (card < 0) {
    __imp__sub_823E5050(ctx, base);
    return;
  }
  ctx.f1.f64 = BarOf(harmony::rafe_cards::Level(card));
}

REX_HOOK_RAW(sub_823F3010) {
  harmony::rafe_menu::BeforePage(base, ctx.r4.u32);
  __imp__sub_823F3010(ctx, base);
}
