// Sorin Valcrest's dual crush: with any partner (another Sorin included) the pair cuts the whole
// screen to pieces and it breaks like glass, on every player's screen.
//
// The game pairs characters 1..9 through a table and gives everybody else its last crush (Aura Blast,
// id 8). Starting it, the prompt, the 60 MP each and the co-op messages stay the game's own; only the
// object that crush creates behaves differently when one of the two is Sorin (sorin_crush.cpp).
#pragma once

struct ImGuiIO;
namespace rex::ui {
class ImmediateDrawer;
class Presenter;
}  // namespace rex::ui

namespace harmony::sorin_crush {

void InitUi(rex::ui::ImmediateDrawer* drawer, rex::ui::Presenter* presenter);
void Shutdown();  // before the drawer goes
void Draw(ImGuiIO& io);

// How much of it this player sees: 0 full, 1 light (clear glass, the picture never stops), 2 faint
// cuts only. Display only. A player who can be hit never gets more than light.
int ScreenEffect();
void SetScreenEffect(int look);
void Preview();  // F6 menu: once, without a crush

}  // namespace harmony::sorin_crush
