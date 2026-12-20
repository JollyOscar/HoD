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
  if ((ctx->NavWindow == modal && ctx->NavId != 0) || pending) {
    g_frames_unselected = 0;
    return;
  }
  if (++g_frames_unselected < kFramesWithoutSelection) {
    return;
  }
  g_frames_unselected = 0;
  if (ctx->NavWindow != modal) {
    ImGui::FocusWindow(modal);
  }
  ImGui::NavInitWindow(modal, true);
  if (g_logged_modal_id != modal->ID) {
    g_logged_modal_id = modal->ID;
    REXLOG_INFO("[ui] game dialog had no button selected; selected its first button again");
  }
}

}  // namespace harmony
