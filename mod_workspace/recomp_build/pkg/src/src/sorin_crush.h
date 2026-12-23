// Sorin Valcrest's dual crush: with any partner (another Sorin included) the pair cuts the whole
// screen to pieces and it breaks like glass, on every player's screen.
//
// The game pairs characters 1..9 through a table and gives everybody else its last crush (Aura Blast,
// id 8). Starting it, the prompt, the 60 MP each and the co-op messages stay the game's own; only the
// object that crush creates behaves differently when one of the two is Sorin (sorin_crush.cpp).
#pragma once

#include <string>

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
// cuts only, no shake. Display only.
int ScreenEffect();
void SetScreenEffect(int look);
void Preview();  // F6 menu: once, without a crush

// Any thread, while a crush of Sorin's hides the picture: enemies all but stand still (a factor for
// their clock, else 1) and no player on this PC can be hurt.
float EnemyClock();
bool Shielded();
void OnStep(float dt);  // once per step of the game's update loop, with its time

// Test bed, for one player alone: everything but the crush object itself (and so its hits).
void TestShow();
std::string DescribeForTest();

}  // namespace harmony::sorin_crush
