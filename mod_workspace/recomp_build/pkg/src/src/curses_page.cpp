// The curses and practice pages: see curses_page.h.
//
// Chapter select (page 32, sub_82414908 every frame) doesn't use X. Its texts: +0 the line at the top (text 0x10005D), then the
// rest. While our page is open its step is left out, so it stands still under ours.

#include "generated/default/harmonyrecomp_init.h"

#include "curses_page.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

#include <imgui.h>

#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "curses_page_core.h"
#include "curses_page_view.h"
#include "boss_hud.h"
#include "database.h"
#include "menu_modes.h"
#include "mod_tiers.h"
#include "practice.h"
#include "testbot.h"

namespace harmony::curses_page {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u;
constexpr uint32_t kUp = 1u, kStickUp = 17u, kDown = 2u, kStickDown = 18u, kLeft = 3u, kStickLeft = 19u, kRight = 4u, kStickRight = 20u, kButtonA = 13u, kButtonB = 14u, kButtonX = 15u;
constexpr uint32_t kSoundBack = 0u, kSoundMove = 1u, kSoundConfirm = 4u;
constexpr uint32_t kHint = 0x10005Du, kBuffer = 256u;
constexpr auto kFresh = std::chrono::milliseconds(250);  // chapter select steps every frame while it is there

enum class Kind { kNone, kCurses, kPractice };
struct Shared {
  Kind kind = Kind::kNone;
  View view;
  practice::Options practice;
  bool open = false;
  Clock::time_point at{};
};
std::mutex g_mutex;
Shared g_shared;
// Game thread
Page g_page;
Kind g_kind = Kind::kNone;

template <class... Args>
uint32_t Call(PPCContext& ctx, uint8_t* base, PPCFunc* function, Args... args) {
  const PPCContext saved = ctx;
  const uint32_t values[] = {static_cast<uint32_t>(args)..., 0u};
  constexpr size_t kCount = sizeof...(args);
  if constexpr (kCount > 0) ctx.r3.u64 = values[0];
  if constexpr (kCount > 1) ctx.r4.u64 = values[1];
  if constexpr (kCount > 2) ctx.r5.u64 = values[2];
  function(ctx, base);
  const uint32_t result = ctx.r3.u32;
  ctx = saved;
  return result;
}

Buttons Read(PPCContext& ctx, uint8_t* base) {
  const uint32_t pad = REX_LOAD_U32(kSave + kSavePad);
  const auto pressed = [&](uint32_t button) { return (Call(ctx, base, sub_82445228, button, pad) & 0xFFu) != 0u; };
  const auto repeats = [&](uint32_t button) { return (Call(ctx, base, sub_824452A0, button, pad) & 0xFFu) != 0u; };
  Buttons b;
  b.open = pressed(kButtonX);
  if (!g_page.open) return b;
  b.ok = pressed(kButtonA);
  b.back = pressed(kButtonB);
  b.up = repeats(kUp) || repeats(kStickUp);
  b.down = repeats(kDown) || repeats(kStickDown);
  b.left = repeats(kLeft) || repeats(kStickLeft);
  b.right = repeats(kRight) || repeats(kStickRight);
  return b;
}

// The game's own words again when the page closes, in its language.
void ShowHint(PPCContext& ctx, uint8_t* base, uint32_t page) {
  std::string words = g_kind == Kind::kPractice ? practice::kHint : HintText(mod_tiers::EffectiveGodMode());
  if (!g_page.open) {
    static const uint32_t buffer = REX_KERNEL_MEMORY()->SystemHeapAlloc(kBuffer);
    if (!buffer) return;
    REX_STORE_U8(buffer, 0u);
    Call(ctx, base, sub_823DC188, buffer, kBuffer, kHint);
    words = REX_KERNEL_MEMORY()->TranslateVirtual<const char*>(buffer);
  }
  const uint32_t line = REX_LOAD_U32(page);
  menu_modes::SetText(ctx, base, line, words);
  Call(ctx, base, sub_823DC8B8, line);  // puts it in the middle, by its number of lines
}

}  // namespace

void OnSelectOpened() { g_page = {}; }

bool OnSelectStep(PPCContext& ctx, uint8_t* base, uint32_t page) {
  const bool was_open = g_page.open;
  const curses::Set before = mod_tiers::OwnCurses();
  Buttons buttons = Read(ctx, base);
  if (!g_page.open) {
    g_kind = menu_modes::OnDailyRow(base, page) ? Kind::kNone : menu_modes::OnPracticeRow(base, page) ? Kind::kPractice : Kind::kCurses;
    if (g_kind == Kind::kNone) buttons.open = false;  // that one has its own curses
  }
  Result result{Sound::kNone, before};
  if (g_kind == Kind::kPractice) {
    practice::Options options = practice::Get();
    const uint32_t offered = menu_modes::ChaptersOffered(base, page);
    options.chapter = practice::ChapterFor(offered, options.chapter);
    const practice::Result step = practice::Step(g_page, buttons, options, offered);
    result.sound = step.sound;
    if (step.options != options) practice::Set(step.options);
    if (step.options.chapter != options.chapter) menu_modes::OnPracticeChanged(ctx, base, page);
  } else {
    result = Step(g_page, buttons, before);
    if (result.set != before) mod_tiers::SetCurses(result.set);
  }
  if (result.sound != Sound::kNone) {
    Call(ctx, base, sub_823DC270, result.sound == Sound::kBack ? kSoundBack : result.sound == Sound::kMove ? kSoundMove : kSoundConfirm);
    if (testbot::Active() && g_kind == Kind::kPractice) {
      const practice::Options o = practice::Get();
      REXLOG_INFO("[test] practice page: open={} row={} chapter={} hp={} still={} safe={} mp={}", g_page.open, g_page.row, o.chapter, o.endless_hp,
                  o.stands_still, o.safe, o.full_mp);
    } else if (testbot::Active()) {
      REXLOG_INFO("[test] curses page: open={} row={} set={}", g_page.open, g_page.row, result.set);
    }
  }
  if (g_page.open != was_open) ShowHint(ctx, base, page);
  {
    std::lock_guard lock(g_mutex);
    g_shared = {g_kind, {mod_tiers::OwnCurses(), g_page.row, mod_tiers::EffectiveGodMode()}, practice::Get(), g_page.open, Clock::now()};
  }
  return was_open || g_page.open;
}

bool IsShown() {
  std::lock_guard lock(g_mutex);
  return g_shared.open && Clock::now() - g_shared.at <= kFresh;
}

void Draw(ImGuiIO& io) {
  Shared now;
  {
    std::lock_guard lock(g_mutex);
    now = g_shared;
  }
  if (now.at == Clock::time_point{} || Clock::now() - now.at > kFresh || io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) return;
  book::Art* art = database::GameArt();
  if (!art) return;
  ImDrawList* draw = ImGui::GetBackgroundDrawList();  // under the mod's own windows
  const bool practice = now.kind == Kind::kPractice;
  if (now.kind == Kind::kNone) return;
  if (!now.open) DrawButton(*art, draw, io.DisplaySize, practice ? practice::kButton : ButtonText(now.view.set));
  else if (practice) DrawPractice(*art, draw, io.DisplaySize, now.practice, now.view.row, boss_hud::BossName(now.practice.chapter));
  else DrawPage(*art, draw, io.DisplaySize, now.view);
}

}  // namespace harmony::curses_page
