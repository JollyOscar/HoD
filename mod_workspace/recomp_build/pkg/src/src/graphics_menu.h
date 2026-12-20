// harmonyrecomp - in-game graphics menu (F6) and FPS counter (F2)
//
// Both windows exist only while they are switched on: the SDK's ImGui drawer
// hooks window input and repaints continuously as long as any dialog exists,
// so nothing changes for the game while they are closed.

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "netplay/online.h"

#include <rex/ui/imgui_dialog.h>

#include "jukebox.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "settings_tabs.h"

namespace harmony {

// Value of the show_fps setting (saved in harmonyrecomp.toml).
bool ShowFps();
void SetShowFps(bool on);

// Parse error of harmonyrecomp.toml at startup, empty if it was fine. The SDK
// ignores an unreadable file completely, so the graphics menu shows this.
void SetConfigError(std::string message);

// Sets keys in harmonyrecomp.toml without touching the rest of the file (used
// at exit to remember the window size and fullscreen state).
void WriteConfigValues(const std::filesystem::path& config_path,
                       const std::vector<std::pair<std::string, std::string>>& values);
const std::string& ConfigError();

// Small FPS readout in the top-left corner. Counts guest frames (the game's own
// buffer swaps), not window repaints.
class FpsCounterDialog final : public rex::ui::ImGuiDialog {
 public:
  using FrameCounter = std::function<uint32_t()>;
  FpsCounterDialog(rex::ui::ImGuiDrawer* drawer, FrameCounter guest_frames);
  // Display only: keyboard/mouse mode keeps the mouse (SDK change 14).
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  FrameCounter guest_frames_;
  std::chrono::steady_clock::time_point last_poll_;
  uint32_t last_count_ = 0;
  bool have_sample_ = false;
  double fps_ = 0.0;
  std::vector<netplay::online::PeerInfo> peers_;  // refreshed with the FPS
};

// Settings window (F6) with modular, resizable, pop-out tabs (Graphics, Controls,
// Online, Saves, Expansion, Loot, Character, Boss Rush, Jukebox, HUD) and a title-bar [X] close button.
class GraphicsMenuDialog final : public rex::ui::ImGuiDialog {
 public:
  using ToggleFps = std::function<void(bool)>;
  using ToggleTierHud = std::function<void(bool)>;
  using CloseMenu = std::function<void()>;
  GraphicsMenuDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                     ToggleFps toggle_fps, ToggleTierHud toggle_tier_hud = {},
                     CloseMenu request_close = {});
  ~GraphicsMenuDialog() override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  void DrawTabContent(int tab_index);
  void DrawGraphics();
  void DrawSaves();
  void DrawHud();

  std::filesystem::path config_path_;
  ToggleFps toggle_fps_;
  ToggleTierHud toggle_tier_hud_;
  CloseMenu request_close_;
  bool close_requested_ = false;
  int active_tab_ = 0;
  std::string status_;
  std::string saves_status_;
  // Values at startup, to flag settings that only apply after a restart.
  std::string start_scale_;
  std::string start_aa_;
  std::string start_fullscreen_;
  std::string start_language_;
  std::string start_aspect_;
  ControlsTab controls_;
  OnlineTab online_;
  mod_tiers::ModTierTab expansion_;
  extras::LootTab loot_;
  extras::BuildsTab builds_;
  extras::BossRushTab boss_rush_;
  jukebox::JukeboxTab jukebox_;
};

}  // namespace harmony
