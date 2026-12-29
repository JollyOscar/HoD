#pragma once

#include <rex/ui/imgui_dialog.h>

namespace harmony {

// Controller on-screen keyboard for every text box (logic: osk_core.h).
//
// The boxes are Dear ImGui InputText fields: the mod's own in F6 (player name, server,
// room code, palette and preset names, searches, randomizer seed) and the SDK's "type a
// name" box that opens when the game calls XamShowKeyboardUI. While one is being edited
// this invisible window keeps the controller's buttons from Dear ImGui (key ownership,
// so its A no longer confirms the box and its B no longer throws the edit away), draws a
// keyboard over everything and types the chosen keys into the box as keyboard input.
// Display and input only: nothing is sent to the party; the setting is local.
class OnScreenKeyboardDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit OnScreenKeyboardDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {}
  // Never takes the mouse or keyboard from the game (SDK change 14): it only acts while
  // a text box of another window, which has them, is being edited.
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override;
};

// F6 > Settings > Controls > Controller, "On-screen keyboard" (cvar onscreen_keyboard, default on).
bool OnScreenKeyboardEnabled();
void SetOnScreenKeyboardEnabled(bool on);
// UI thread, each frame: the page with the text box says itself how to open the keyboard.
void HideOnScreenKeyboardHint();

}  // namespace harmony
