#pragma once

#include <cstdint>

#include <rex/ui/imgui_dialog.h>

namespace harmony {

// The button that answers a game message box must not reach the game too. The box
// answers on key down (Space = A in keyboard+mouse play, or the pad's A), and the
// game, which got no new input while the box was up, then saw A still held on its
// own menu: answering No on the Exit Game box opened it again at once. While a game
// box is open every held button is kept from the game, and after it closes each one
// stays hidden until it is released. Called from the XInputGetState hook
// (testbot.cpp) with the X_INPUT_STATE the game reads (big-endian, guest memory).
void FilterPadForGameDialog(uint8_t* x_input_state);
// The same for a page of the mod's own (menu_pages.cpp), every frame it is drawn.
void KeepPadFromGame();

// Keeps a button selected in the game's own message boxes ("Any unsaved data
// will be lost. Are you sure?" after Exit Game, save prompts...).
//
// Those boxes are Dear ImGui modals drawn by the SDK (prebuilt rexruntime.dll),
// so they cannot be changed here. Escape (the Start key in keyboard+mouse
// play) is Dear ImGui's "nav cancel": it clears the selected button, and after
// that Enter/Space do nothing until an arrow key selects a button again, so the
// box looked dead to a keyboard player. A mouse click anywhere on the box hides
// the keyboard highlight, and Dear ImGui ignores Enter/Space while it is hidden,
// with the same result. This invisible window, drawn before the game's box every
// frame, shows the highlight again (or selects the first button when none is
// selected) whenever the box has keyboard focus.
class GameDialogNavDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit GameDialogNavDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {}
  // Display only: never takes the mouse or keyboard from the game (SDK change 14).
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override;
};

}  // namespace harmony
