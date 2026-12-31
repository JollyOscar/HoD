// Hard+ and Legend in the game's own menus: see menu_tiers.h.
//
// The game only knows Normal and Hard (SaveManager +4036, 0 / 1) and must never get a third value: chapter select
// would read past its two lists, and Create a Team and the room search would take it for Normal. So the tier
// stays the mod's (mod_tiers) and only the word on screen changes.
//
// Chapter select (page 32; solo, host and guest) is sub_82414380 when it opens and sub_82414908 every frame:
//   +12 difficulty text, +96 0 Normal / 1 Hard, +110 leaving with a chapter picked, +112 Hard unlocked.
// Its LB / RB (buttons 7 / 8) come from sub_824452A0, asked for only when the game would act on them. Between
// Normal and a Hard tier the game's own switch runs (it changes the chapter list); between two Hard tiers the
// press is hidden from it. The tier is saved when a chapter is picked, so B changes nothing.
// A guest's pick there is only a wish shown to the team, and Survival has no tiers: both keep the game's switch.
//
// The other screens write the word in a function of their own:
//   sub_82408DC0 host preparation (+12, when it opens)    sub_82406C80 guest preparation (+16, every frame)
//   sub_8243D358 solo preparation (+8, when it opens)     sub_82422420 chapter title card (+0)

#include "generated/default/harmonyrecomp_init.h"

#include "menu_tiers.h"

#include <cstdint>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "curses_page.h"
#include "prestige_page.h"
#include "menu_modes.h"
#include "menu_tiers_core.h"
#include "mod_tiers.h"
#include "netplay/sessions.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_82414380);
extern "C" REX_FUNC(__imp__sub_82414908);
extern "C" REX_FUNC(__imp__sub_824452A0);  // ButtonRepeats(button, pad): pressed, then again while held
extern "C" REX_FUNC(__imp__sub_82408DC0);
extern "C" REX_FUNC(__imp__sub_82406C80);
extern "C" REX_FUNC(__imp__sub_8243D358);
extern "C" REX_FUNC(__imp__sub_82422420);
extern "C" REX_FUNC(__imp__sub_8240A058);
extern "C" REX_FUNC(__imp__sub_8240B550);
extern "C" REX_FUNC(__imp__sub_82592710);  // ChapterOfStage(stage index) -> chapter, 0 = none
extern "C" REX_FUNC(__imp__sub_823DC188);  // GetText(buffer, size, text id)
extern "C" REX_FUNC(__imp__sub_823DC270);  // PlayMenuSound(n)

namespace harmony::menu_tiers {
namespace {

using mod_tiers::HardTier;

constexpr uint32_t kSave = 0x82933588u, kSaveIsHard = 4036u, kSaveIsSolo = 4038u, kSaveSoloSpecial = 4040u;
// The lobby of a team: at +4 a byte that is 0 in Survival (the game then lists only Chapter 1, sub_82415AF8).
// The host's lobby packet carries it to the guests. SaveManager +4040 is not it: the game only sets that in solo.
constexpr uint32_t kSaveLobby = 19228u, kLobbyIsCoop = 4u;
constexpr uint32_t kPageWord = 12u, kPageHardTab = 96u, kPageRows = 100u, kPageLeaving = 110u, kPageHardUnlocked = 112u;
constexpr uint32_t kLb = 7u, kRb = 8u;
constexpr uint32_t kTextNormal = 0x100068u, kTextHard = 0x100067u;
constexpr uint32_t kSetTextMethod = 8u;  // (text, string, 1); the string is copied
constexpr uint32_t kSoundValue = 2u;
constexpr uint32_t kBuffer = 256u;

// Chapter select while it is open. The menus run on one thread.
struct ChapterSelect {
  uint32_t page = 0;
  HardTier tier = HardTier::kHard;   // shown on the Hard side, not saved yet
  HardTier saved = HardTier::kHard;  // mod_tiers' tier when we last looked
  bool running = false;              // inside the game's step
  bool stepped = false;              // one step a frame
  bool hidden = false;               // that press was kept from the game
};
ChapterSelect g_select;

// What a preparation screen shows now
struct Shown {
  uint32_t screen = 0;
  int step = -1;
};
Shown g_solo, g_host;

uint32_t U32(uint8_t* base, uint32_t address) { return REX_LOAD_U32(address); }
uint8_t U8(uint8_t* base, uint32_t address) { return REX_LOAD_U8(address); }

// Writes the difficulty into a text of the game's: its own words (in its language) for Normal and Hard
void ShowStep(PPCContext& ctx, uint8_t* base, uint32_t widget, int step, const char* where,
              bool log = true) {
  static const uint32_t buffer = REX_KERNEL_MEMORY()->SystemHeapAlloc(kBuffer);
  const uint32_t holder = widget ? U32(base, widget + 16u) : 0u;
  const uint32_t text = holder ? U32(base, holder) : 0u;
  const uint32_t methods = text ? U32(base, text) : 0u;
  const uint32_t set_text = methods ? U32(base, methods + kSetTextMethod) : 0u;
  if (!buffer || !set_text) return;
  auto* words = REX_KERNEL_MEMORY()->TranslateVirtual<char*>(buffer);
  const PPCContext saved = ctx;
  if (step >= kHardPlus) {
    const char* name = mod_tiers::TierName(step == kLegend ? HardTier::kLegend : HardTier::kHardPlus);
    std::memcpy(words, name, std::strlen(name) + 1u);
  } else {
    words[0] = '\0';
    ctx.r3.u64 = buffer;
    ctx.r4.u64 = kBuffer;
    ctx.r5.u64 = step == kHard ? kTextHard : kTextNormal;
    __imp__sub_823DC188(ctx, base);
  }
  ctx.r3.u64 = text;
  ctx.r4.u64 = buffer;
  ctx.r5.u64 = 1;
  REX_CALL_INDIRECT_FUNC(set_text);
  ctx = saved;
  if (log && testbot::Active()) REXLOG_INFO("[test] menu tier: {} shows '{}'", where, words);
}

void PlayMenuSound(PPCContext& ctx, uint8_t* base, uint32_t sound) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = sound;
  __imp__sub_823DC270(ctx, base);
  ctx = saved;
}

int SelectStep(uint8_t* base) {
  return StepOf(U32(base, g_select.page + kPageHardTab) != 0u, static_cast<int>(g_select.tier));
}

// LB or RB on chapter select, seen on its way to the game. True: the game gets it.
bool OnSwitch(uint8_t* base, bool forward) {
  if (g_select.stepped) return false;
  if (U8(base, g_select.page + kPageHardUnlocked) == 0) return true;  // the game ignores it
  const int from = SelectStep(base);
  const int to = NextStep(from, forward, mod_tiers::IsTierSelectable(HardTier::kHardPlus),
                          mod_tiers::IsTierSelectable(HardTier::kLegend));
  g_select.stepped = true;
  if (to != kNormal) g_select.tier = static_cast<HardTier>(to - kHard);
  g_select.hidden = (from == kNormal) == (to == kNormal);
  return !g_select.hidden;
}

}  // namespace

bool Survival(uint8_t* base) {
  if (U8(base, kSave + kSaveIsSolo) != 0) return false;
  const uint32_t lobby = U32(base, kSave + kSaveLobby);
  return lobby != 0u && U8(base, lobby + kLobbyIsCoop) == 0;
}
bool SpecialStage(uint8_t* base) {
  return Survival(base) || U8(base, kSave + kSaveSoloSpecial) != 0;
}
bool Decides(uint8_t* base) {
  return U8(base, kSave + kSaveIsSolo) != 0 || netplay::sessions::IsHosting();
}
// The difficulty the next stage has: the game's Normal / Hard, and on Hard the tier (the host's, for a guest)
int CurrentStep(uint8_t* base) {
  return StepOf(U8(base, kSave + kSaveIsHard) != 0,
                Survival(base) ? 0 : static_cast<int>(mod_tiers::EffectiveTier()));
}
int ShownStep(uint8_t* base, uint32_t select) {
  const HardTier tier = select == g_select.page ? g_select.tier : mod_tiers::LocalTier();
  return StepOf(U32(base, select + kPageHardTab) != 0u, static_cast<int>(tier));
}

void OnPrepTick(PPCContext& ctx, uint8_t* base, uint32_t screen, int page) {
  Shown& shown = page == 40 ? g_solo : g_host;
  if (shown.screen != screen || shown.step < 0) return;
  const int step = CurrentStep(base);
  if (step == shown.step) return;
  shown.step = step;
  ShowStep(ctx, base, U32(base, screen + (page == 40 ? 8u : 12u)), step, page == 40 ? "solo prep" : "host prep");
}

}  // namespace harmony::menu_tiers

using namespace harmony::menu_tiers;

REX_HOOK_RAW(sub_82414380) {
  const uint32_t page = ctx.r3.u32;
  g_select = {};
  harmony::menu_modes::OnSelectOpening(base);
  __imp__sub_82414380(ctx, base);
  harmony::menu_modes::OnSelectOpened(base);
  if (page && harmony::testbot::Active()) {
    REXLOG_INFO("[test] chapter select opens: survival={} rows={}", Survival(base), U32(base, page + kPageRows));
  }
  if (!page || Survival(base) || !Decides(base)) return;
  g_select.page = page;
  harmony::curses_page::OnSelectOpened();
  g_select.tier = g_select.saved = harmony::mod_tiers::LocalTier();
  if (const int step = SelectStep(base); step >= kHardPlus) {
    ShowStep(ctx, base, U32(base, page + kPageWord), step, "chapter select");
  }
}

REX_HOOK_RAW(sub_82414908) {
  const uint32_t page = ctx.r3.u32;
  if (!page || page != g_select.page) {
    const uint32_t hard = page ? U32(base, page + kPageHardTab) : 0u;
    __imp__sub_82414908(ctx, base);
    if (page && U32(base, page + kPageHardTab) != hard && harmony::testbot::Active()) {
      REXLOG_INFO("[test] chapter select: the game's own switch, hard={}", hard == 0u);
    }
    return;
  }
  if (U8(base, page + kPageLeaving) == 0 && harmony::curses_page::OnSelectStep(ctx, base, page)) return;
  const int before = SelectStep(base);
  const bool was_leaving = U8(base, page + kPageLeaving) != 0;
  if (const HardTier now = harmony::mod_tiers::LocalTier(); now != g_select.saved) {
    g_select.tier = g_select.saved = now;  // changed in F6 meanwhile
  }
  harmony::menu_modes::OnSelectTick(base, page);
  g_select.stepped = g_select.hidden = false;
  g_select.running = true;
  __imp__sub_82414908(ctx, base);
  g_select.running = false;
  harmony::menu_modes::OnSelectTicked();
  const int after = SelectStep(base);
  // The game wrote its own "Hard" if its switch ran.
  if (after != before) {
    ShowStep(ctx, base, U32(base, page + kPageWord), after, "chapter select");
    harmony::menu_modes::OnSelectStepChanged(ctx, base, page);
  }
  if (after == kLegend) harmony::prestige_page::OnSelect(U8(base, page + kPageLeaving) != 0 ? 0 : harmony::menu_modes::ChapterOnRow(base, page));
  if (g_select.hidden && after != before) PlayMenuSound(ctx, base, kSoundValue);
  if (!was_leaving && U8(base, page + kPageLeaving) != 0) {
    if (after != kNormal && g_select.tier != g_select.saved) harmony::mod_tiers::SetSelectedTier(g_select.tier);
    harmony::menu_modes::OnSelectPicked(base, page);
    g_select.page = 0;
  }
}

REX_HOOK_RAW(sub_824452A0) {
  const uint32_t button = ctx.r3.u32;
  __imp__sub_824452A0(ctx, base);
  if (!g_select.running || (button != kLb && button != kRb) || (ctx.r3.u32 & 0xFFu) == 0u) return;
  if (!OnSwitch(base, button == kRb)) ctx.r3.u64 = 0;
}

REX_HOOK_RAW(sub_8243D358) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_8243D358(ctx, base);
  if (!screen) return;
  g_solo = {screen, CurrentStep(base)};
  ShowStep(ctx, base, U32(base, screen + 8u), g_solo.step, "solo prep");
  harmony::menu_modes::OnPrepText(ctx, base, screen, 40);
}

REX_HOOK_RAW(sub_82408DC0) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_82408DC0(ctx, base);
  if (!screen) return;
  g_host = {screen, CurrentStep(base)};
  ShowStep(ctx, base, U32(base, screen + 12u), g_host.step, "host prep");
  harmony::menu_modes::OnPrepText(ctx, base, screen, 12);
}

// Runs every frame. The word is empty while there is no chapter (r4, the stage index, is not a real one).
REX_HOOK_RAW(sub_82406C80) {
  const uint32_t screen = ctx.r3.u32, stage = ctx.r4.u32;
  __imp__sub_82406C80(ctx, base);
  if (!screen) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = stage;
  __imp__sub_82592710(ctx, base);
  const bool has_chapter = ctx.r3.u32 != 0u;
  ctx = saved;
  static int logged = -1;
  const int step = has_chapter ? CurrentStep(base) : -1;
  if (step >= kHardPlus) ShowStep(ctx, base, U32(base, screen + 16u), step, "guest prep", step != logged);
  logged = step;
  if (has_chapter) harmony::menu_modes::OnPrepText(ctx, base, screen, 13);
}

REX_HOOK_RAW(sub_82422420) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_82422420(ctx, base);
  if (!screen) return;
  if (const int step = CurrentStep(base); step >= kHardPlus) {
    ShowStep(ctx, base, U32(base, screen), step, "title card");
  }
}

// The lobby's own table of open chapters: 32 pointers at +72, each to a Normal and a Hard byte. The lobby screens
// (host sub_8240B550, guest sub_8240A058) fill it straight from the save, and the host's pick is checked against it:
// without this a pick only Free Play opens became the save's last open chapter on Normal. Same bits as the mask it
// sends the team (sub_822252D0, hooked in mod_tiers.cpp).
namespace {
void OpenLobbyChapters(PPCContext& ctx, uint8_t* base) {
  if (!harmony::mod_tiers::FreePlayUnlockAll()) return;
  constexpr uint32_t kSave = 0x82933588u;
  const uint32_t lobby = REX_LOAD_U32(kSave + 19228u);
  if (!lobby) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = kSave + 4120u;
  sub_822252D0(ctx, base);
  const uint64_t open = ctx.r3.u64;
  ctx = saved;
  for (uint32_t i = 0; i < 32u; ++i) {
    const uint32_t entry = REX_LOAD_U32(lobby + 72u + 4u * i);
    if (!entry) continue;
    if ((open >> i) & 1u) REX_STORE_U8(entry, 1);
    if ((open >> (32u + i)) & 1u) REX_STORE_U8(entry + 1u, 1);
  }
}
}  // namespace

REX_HOOK_RAW(sub_8240B550) {
  __imp__sub_8240B550(ctx, base);
  OpenLobbyChapters(ctx, base);
}

REX_HOOK_RAW(sub_8240A058) {
  __imp__sub_8240A058(ctx, base);
  OpenLobbyChapters(ctx, base);
}
