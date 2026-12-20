#pragma once

#include <rex/ui/imgui_dialog.h>

namespace harmony {

// Keeps a button selected in the game's own message boxes ("Any unsaved data
// will be lost. Are you sure?" after Exit Game, save prompts...).
//
// Those boxes are Dear ImGui modals drawn by the SDK (prebuilt rexruntime.dll),
// so they cannot be changed here. Escape (the Start key in keyboard+mouse
// play) is Dear ImGui's "nav cancel": it clears the selected button, and after
// that Enter/Space do nothing until an arrow key selects a button again, so the
// box looked dead to a keyboard player. This invisible window, drawn before the
// game's box every frame, selects the box's first button again whenever the
// box has keyboard focus but no button selected.
class GameDialogNavDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit GameDialogNavDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {}
  // Display only: never takes the mouse or keyboard from the game (SDK change 14).
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override;
};

}  // namespace harmony
