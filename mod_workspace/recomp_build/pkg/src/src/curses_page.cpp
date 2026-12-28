// The curses page: see curses_page.h.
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
#include "database.h"
#include "menu_modes.h"
#include "mod_tiers.h"
#include "testbot.h"

namespace harmony::curses_page {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u;
constexpr uint32_t kUp = 1u, kStickUp = 17u, kDown = 2u, kStickDown = 18u, kButtonA = 13u, kButtonB = 14u, kButtonX = 15u;
constexpr uint32_t kSoundBack = 0u, kSoundMove = 1u, kSoundConfirm = 4u;
constexpr uint32_t kHint = 0x10005Du, kBuffer = 256u;
constexpr auto kFresh = std::chrono::milliseconds(250);  // chapter select steps every frame while it is there

struct Shared {
  View view;
  bool open = false;
  Clock::time_point at{};
};
std::mutex g_mutex;
Shared g_shared;
Page g_page;  // game thread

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
  return b;
}

// The game's own words again when the page closes, in its language.
void ShowHint(PPCContext& ctx, uint8_t* base, uint32_t page) {
  std::string words = HintText(mod_tiers::EffectiveGodMode());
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
  if (!g_page.open && menu_modes::OnDailyRow(base, page)) buttons.open = false;  // that one has its own
  const Result result = Step(g_page, buttons, before);
  if (result.set != before) mod_tiers::SetCurses(result.set);
  if (result.sound != Sound::kNone) {
    Call(ctx, base, sub_823DC270, result.sound == Sound::kBack ? kSoundBack : result.sound == Sound::kMove ? kSoundMove : kSoundConfirm);
    if (testbot::Active()) REXLOG_INFO("[test] curses page: open={} row={} set={}", g_page.open, g_page.row, result.set);
  }
  if (g_page.open != was_open) ShowHint(ctx, base, page);
  {
    std::lock_guard lock(g_mutex);
    g_shared = {{mod_tiers::OwnCurses(), g_page.row, mod_tiers::EffectiveGodMode()}, g_page.open, Clock::now()};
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
  if (now.open) DrawPage(*art, draw, io.DisplaySize, now.view);
  else DrawButton(*art, draw, io.DisplaySize, now.view.set);
}

}  // namespace harmony::curses_page
