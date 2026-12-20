#include "game_dialog_nav.h"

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
}  // namespace

void GameDialogNavDialog::OnDraw(ImGuiIO&) {
  ImGuiContext* ctx = ImGui::GetCurrentContext();
  if (!ctx) {
    return;
  }
  ImGuiWindow* modal = ImGui::GetTopMostPopupModal();
  if (!modal || !modal->WasActive || !std::strstr(modal->Name, kGameDialogTag)) {
    g_modal_id = 0;
    g_frames_unselected = 0;
    return;
  }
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
  // A selection is pending (init or a move/focus request that lands this frame).
  const bool pending = ctx->NavInitRequest || ctx->NavMoveSubmitted || ctx->NavMoveScoringItems;
  const bool selected = ctx->NavWindow == modal && ctx->NavId != 0;
  // Dear ImGui only lets Enter/Space press the selected button while its
  // keyboard highlight is shown, and any mouse click (a button, the title bar,
  // the box's background) hides it: after a click the keys did nothing until an
  // arrow key was pressed. Escape clears the selection itself.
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
                selected ? "highlight hidden by a click" : "no button selected");
  }
}

}  // namespace harmony
