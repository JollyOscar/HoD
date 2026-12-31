// The lobby countdown: in a finalized online lobby a player who is ready presses X, and after 10 seconds that everybody sees the stage starts, with
// whoever isn't ready or still stands in the shop or the equipment menu brought back and made ready. X again (any ready player) starts at
// once, B in the lobby (anybody) cancels it. Everybody needs this version: the host keeps the time and tells the others
// (virtual UDP port 47663); the start itself is stage_flow's lobby pass (FlowMode::kLobbyCountdown).
//
// Rules, packet, letters: lobby_countdown_core.h. Pictures and sounds: mod_assets/countdown -> hrmod/countdown (tools/gen_countdown.py).
// Movable in F6 > HUD. Offline test: tools/tests/lobby_countdown_core_test.cpp; bot scenario lobby_countdown, bot action countdown.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

struct ImGuiIO;
struct PPCContext;
namespace rex::ui {
class ImmediateDrawer;
}  // namespace rex::ui

namespace harmony::lobby_countdown {

void Init(const std::filesystem::path& game_data_root);
void InitUi(rex::ui::ImmediateDrawer* drawer);
void Shutdown();  // before the drawer goes
void StartNetSync();

// Game thread, round a step of the lobby (page 12 or 13): reads X and B, and keeps from the game what it must not see.
class LobbyStep {
 public:
  LobbyStep(PPCContext& ctx, uint8_t* base, uint32_t lobby, uint32_t page);
  ~LobbyStep();
  LobbyStep(const LobbyStep&) = delete;
  LobbyStep& operator=(const LobbyStep&) = delete;
};

// Game thread: the game asks whether a button was pressed (sub_82445228). True = answered here.
bool OnButton(PPCContext& ctx);

void Draw(ImGuiIO& io);  // UI thread

std::string DescribeForTest();

}  // namespace harmony::lobby_countdown
