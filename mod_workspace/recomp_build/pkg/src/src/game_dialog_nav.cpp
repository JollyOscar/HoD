#include "game_dialog_nav.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>

#include <imgui.h>
#include <imgui_internal.h>

#include <rex/logging.h>

namespace harmony {

namespace {
// The SDK names every game dialog's popup "<title>###xam_dialog_<n>" (SDK change 20).
constexpr const char* kGameDialogTag = "###xam_dialog_";
// Frames the box must go without a selected button before it gets one: the
// box selects its default button itself when it opens (SetKeyboardFocusHere),
// which takes a frame or two to land.
constexpr int kFramesWithoutSelection = 3;

ImGuiID g_modal_id = 0;
int g_frames_unselected = 0;
ImGuiID g_logged_modal_id = 0;

// Last time a game box was drawn (steady clock, ms); 0 = none. A stale value (the
// window stopped drawing) counts as closed, so the pad is never held back by mistake.
std::atomic<int64_t> g_dialog_seen_ms{0}, g_page_seen_ms{0};
constexpr int64_t kDialogFreshMs = 250;
// Game thread only: buttons (bits 0..15) and triggers (16 = LT, 17 = RT) held back.
uint32_t g_blocked = 0;
bool g_logged_block = false;
constexpr uint8_t kTriggerHeld = 30;  // XINPUT_GAMEPAD_TRIGGER_THRESHOLD

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
}  // namespace

void KeepPadFromGame() { g_page_seen_ms.store(NowMs(), std::memory_order_relaxed); }

void FilterPadForGameDialog(uint8_t* state) {
  if (!state) return;
  const int64_t seen = std::max(g_dialog_seen_ms.load(std::memory_order_relaxed), g_page_seen_ms.load(std::memory_order_relaxed));
  const bool open = seen != 0 && NowMs() - seen < kDialogFreshMs;
  if (!open && g_blocked == 0) return;
  // X_INPUT_STATE: +0 packet number, +4 wButtons (big-endian), +6 LT, +7 RT.
  const uint16_t buttons = static_cast<uint16_t>((state[4] << 8) | state[5]);
  uint32_t held = buttons;
  if (state[6] > kTriggerHeld) held |= 1u << 16;
  if (state[7] > kTriggerHeld) held |= 1u << 17;
  if (open) g_blocked |= held;
  g_blocked &= held;  // a released button reaches the game again
  if (g_blocked == 0) return;
  const uint16_t out = static_cast<uint16_t>(buttons & ~g_blocked);
  state[4] = static_cast<uint8_t>(out >> 8);
  state[5] = static_cast<uint8_t>(out & 0xFF);
  if (g_blocked & (1u << 16)) state[6] = 0;
  if (g_blocked & (1u << 17)) state[7] = 0;
  if (!open && !g_logged_block) {
    g_logged_block = true;
    REXLOG_INFO("[ui] game dialog closed with a button held ({:#x}); kept from the game until released",
                g_blocked);
  }
}

void GameDialogNavDialog::OnDraw(ImGuiIO&) {
  ImGuiContext* ctx = ImGui::GetCurrentContext();
  if (!ctx) {
    return;
  }
  ImGuiWindow* modal = ImGui::GetTopMostPopupModal();
  if (!modal || !modal->WasActive || !std::strstr(modal->Name, kGameDialogTag)) {
    g_dialog_seen_ms.store(0, std::memory_order_relaxed);
    g_modal_id = 0;
    g_frames_unselected = 0;
    return;
  }
  g_dialog_seen_ms.store(NowMs(), std::memory_order_relaxed);
  if (modal->ID != g_modal_id) {
    g_modal_id = modal->ID;
    g_frames_unselected = 0;
  }
  // Only when the box itself has keyboard focus (or nothing has): a window
  // opened over it, such as the F6 menu, keeps its own focus.
  if (ctx->NavWindow != nullptr && ctx->NavWindow != modal) {
    g_frames_unselected = 0;
    return;
  }
  // Escape (Start in keyboard+mouse play) and B are Dear ImGui's "nav cancel",
  // which clears the selected button. Owning them while the box has focus turns
  // that off: the box never answers to them anyway, so they now do nothing and
  // the selection stays where the player left it (a re-selection would land on
  // the first button, Yes on the Exit Game box, so Escape + Space would leave).
  ImGui::SetKeyOwner(ImGuiKey_Escape, modal->ID);
  ImGui::SetKeyOwner(ImGuiKey_GamepadFaceRight, modal->ID);

  // A selection is pending (init or a move/focus request that lands this frame).
  const bool pending = ctx->NavInitRequest || ctx->NavMoveSubmitted || ctx->NavMoveScoringItems;
  const bool selected = ctx->NavWindow == modal && ctx->NavId != 0;
  // Dear ImGui only lets Enter/Space press the selected button while its
  // keyboard highlight is shown. It is hidden when the box opens and after any
  // mouse click on the box (title bar, background): the keys then did nothing
  // until an arrow key was pressed.
  if ((selected && ctx->NavCursorVisible) || pending) {
    g_frames_unselected = 0;
    return;
  }
  if (++g_frames_unselected < kFramesWithoutSelection) {
    return;
  }
  g_frames_unselected = 0;
  if (selected) {
    ImGui::SetNavCursorVisible(true);  // keep the button the player last used
  } else {
    if (ctx->NavWindow != modal) {
      ImGui::FocusWindow(modal);
    }
    ImGui::NavInitWindow(modal, true);
    ImGui::SetNavCursorVisible(true);
  }
  if (g_logged_modal_id != modal->ID) {
    g_logged_modal_id = modal->ID;
    REXLOG_INFO("[ui] game dialog lost its keyboard selection ({}); selected a button again",
                selected ? "keyboard highlight hidden" : "no button selected");
  }
}

}  // namespace harmony
