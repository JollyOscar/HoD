// harmonyrecomp - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

#include <toml++/toml.hpp>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/graphics/command_processor.h>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#include <rex/system/flags.h>
#include <rex/ui/keybinds.h>


#include "controller_remap.h"
#include "database.h"
#include "crash_log.h"
#include "dlc.h"
#include "game_fixes.h"
#include "game_dialog_nav.h"
#include "graphics_menu.h"
#include "jukebox.h"
#include "map_ping.h"
#include "osk.h"
#include "player_cards.h"
#include "prestige.h"
#include "prestige_page.h"
#include "sorin_crush.h"
#include "mod_extras.h"
#include "run_stats.h"
#include "mod_tiers.h"
#include "randomizer.h"
#include "sorin_moves.h"
#include "stage_flow.h"
#include "testbot.h"
#include "saves.h"
#include "netplay/netplay.h"
#include "notice.h"
#include "ui_layout.h"
#include "ui_pad.h"
#include "level_up.h"
#include "lobby_countdown.h"
#include "achievements.h"
#include "menu_pages.h"
#include "card_sound.h"
#include "weapon_sound.h"
#include "update_check.h"

class HarmonyrecompApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<HarmonyrecompApp>(new HarmonyrecompApp(ctx, "harmonyrecomp",
        PPCImageConfig));
  }

  // Remember where the runtime settings live (harmonyrecomp.toml next to the
  // exe), so the graphics menu saves to the same file the F4 menu uses.
  //
  // Also find the game data without --game_data_root. The SDK reads that
  // option before it loads harmonyrecomp.toml, so a value in the file alone
  // would never be used; read it here ourselves, then fall back to the
  // project's assets folder relative to the exe.
  void OnConfigurePaths(rex::PathConfig& paths) override {
    harmony::RaiseTimerResolution();
    config_path_ = paths.config_path;
    FindGameDataRoot(paths);
    // With title update 2 the game reads its updated files from the update:
    // device (data/player, data/text, ...). build.py copied them over the
    // game data, next to default.xexp, so update: is the game data folder too.
    std::error_code ec;
    title_update_ = !paths.game_data_root.empty() &&
                    std::filesystem::exists(paths.game_data_root / "default.xexp", ec);
    if (paths.update_data_root.empty() && title_update_) {
      paths.update_data_root = paths.game_data_root;
    }
    // Auto-isolate user_data when a local user_data folder exists next to the
    // modded install, even if launched directly without --user_data_root.
    if (REXCVAR_GET(user_data_root).empty()) {
      const auto exe_dir = rex::filesystem::GetExecutableFolder();
      for (const auto& candidate : {exe_dir / "user_data", exe_dir / ".." / "user_data"}) {
        if (std::filesystem::is_directory(candidate, ec)) {
          auto canon = std::filesystem::weakly_canonical(candidate, ec);
          paths.user_data_root = ec ? candidate : canon;
          if (REXCVAR_GET(cache_path).empty()) {
            paths.cache_root = paths.user_data_root / "cache";
          }
          break;
        }
      }
    }
    harmony::mod_tiers::Init(paths.user_data_root, paths.game_data_root);
    harmony::stage_flow::Init(paths.user_data_root);
    harmony::jukebox::Init(paths.user_data_root, rex::filesystem::GetExecutableFolder());
    harmony::extras::Init(paths.user_data_root, paths.game_data_root);
    harmony::saves::SetUserDataRoot(paths.user_data_root);
    harmony::prestige::Init(paths.user_data_root);
    harmony::prestige_page::Init(paths.game_data_root);
    harmony::rando::Init(paths.user_data_root, paths.game_data_root);
    harmony::run_stats::Init(paths.user_data_root);
    harmony::ui_layout::Init(paths.user_data_root);
    harmony::level_up::Init(paths.user_data_root, paths.game_data_root);
    harmony::achievements::Init(paths.user_data_root, paths.game_data_root);
    harmony::database::Init(paths.user_data_root, paths.game_data_root);
    harmony::card_sound::Init(paths.user_data_root, paths.game_data_root);
    harmony::weapon_sound::Init(paths.user_data_root, paths.game_data_root);
    harmony::sorin_moves::Init(paths.user_data_root, paths.game_data_root);
  }

  void FindGameDataRoot(rex::PathConfig& paths) {
    if (!paths.game_data_root.empty()) {
      return;
    }
    std::vector<std::filesystem::path> candidates;
    if (auto from_file = ReadGameDataRootFromConfig(); !from_file.empty()) {
      candidates.push_back(from_file);
    }
    const auto exe_dir = rex::filesystem::GetExecutableFolder();
    candidates.push_back(exe_dir / "assets");
    candidates.push_back(exe_dir / ".." / ".." / ".." / "assets");  // out/build/<preset>/
    for (const auto& dir : candidates) {
      std::error_code ec;
      if (std::filesystem::exists(dir / "default.xex", ec)) {
        paths.game_data_root = std::filesystem::weakly_canonical(dir, ec);
        if (ec) {
          paths.game_data_root = dir;
        }
        return;
      }
    }
  }

  // A title update applied at build time leaves default.xexp and *.dllp next
  // to the binaries; the recompiled code was generated from the patched
  // modules, so the runtime must apply the same patches when it loads them.
  // Without a title update there is no patch file and nothing changes.
  void OnLoadXexImage(std::string& xex_image) override {
    (void)xex_image;
    REXCVAR_SET(xex_apply_patches, true);
    // The loader also reads this (SDK change 9): the cvar set here may be a
    // different copy than the one rexruntime.dll checks.
#ifdef _WIN32
    _putenv_s("REX_XEX_APPLY_PATCHES", "1");
#else
    setenv("REX_XEX_APPLY_PATCHES", "1", 1);
#endif
  }

  // Runtime and kernel exist now; start the LAN lobby service if netplay is on.
  void OnPostSetup() override {
    // Not in OnCreateDialogs: there is no runtime yet when the dialogs are made.
    if (auto* gpu = static_cast<rex::graphics::GraphicsSystem*>(runtime() ? runtime()->graphics_system() : nullptr)) {
      harmony::sorin_crush::InitUi(immediate_drawer(), gpu->presenter());
      harmony::player_cards::InitUi(immediate_drawer(), gpu->presenter());
    }
    harmony::achievements::InitUi(immediate_drawer());
    harmony::lobby_countdown::InitUi(immediate_drawer());
    harmony::database::InitUi(immediate_drawer());
    harmony::prestige_page::InitUi(immediate_drawer());
    harmony::InstallGameFixes(runtime());
    harmony::InstallControllerRemap(runtime());
    harmony::ui_pad::Install(drawer_, runtime());
    harmony::mod_tiers::LogStatus();
    harmony::extras::LogStatus();
    harmony::rando::LogStatus();
    // Other players must run the same game + expansion mod version; DLC differences
    // are only pointed out (see netplay/lobby.cpp).
    harmony::netplay::SetBuildInfo(title_update_ ? "2.04-ExMod3.3.14-rafe" : "1.04-ExMod3.3.11",
                                   harmony::BuiltDlcPackages());
    harmony::netplay::Startup();
    harmony::jukebox::StartNetSync();
    harmony::stage_flow::StartNetSync();
    harmony::extras::StartNetSync();
    harmony::extras::MaybeStartImageDump();
    harmony::testbot::Start();  // dev test bed only (HRMOD_TEST_SCRIPT); does nothing otherwise
  }

  // The game is loaded (title ID known) but its main thread has not started:
  // install the player's DLC packages so the game's content scan finds them.
  void OnPostLaunchModule(rex::system::XThread* thread) override {
    (void)thread;
    harmony::InstallDlcPackages(runtime());
    harmony::saves::SetUserDataRoot(runtime()->user_data_root());
  }

  // Logging is up now; report a settings file the SDK could not parse. The SDK
  // logs that error before the log file exists, so it was invisible so far.
  void OnPostInitLogging() override {
    harmony::InstallCrashLog();
    std::error_code ec;
    if (config_path_.empty() || !std::filesystem::exists(config_path_, ec)) {
      return;
    }
    try {
      (void)toml::parse_file(config_path_.string());
    } catch (const toml::parse_error& err) {
      std::string message = std::string(err.description());
      const auto& where = err.source().begin;
      message += " (line " + std::to_string(where.line) + ", column " +
                 std::to_string(where.column) + ")";
      REXLOG_ERROR("{} is invalid and was ignored: {}", config_path_.filename().string(), message);
      harmony::SetConfigError(std::move(message));
    }
  }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    drawer_ = drawer;
    HideLauncherConsole();
    // Before any game dialog in the draw order, so it can fix the box's selection each frame.
    game_dialog_nav_ = std::make_unique<harmony::GameDialogNavDialog>(drawer);
    // Also before every window with a text box (F6, the game's name box): it claims the
    // controller for the box being edited before they read it.
    onscreen_keyboard_ = std::make_unique<harmony::OnScreenKeyboardDialog>(drawer);
    harmony::notice::Init(drawer, &app_context());
    harmony::mod_tiers::InitPatchNotesUi(drawer, &app_context());
    harmony::stage_flow::InitUi(drawer, &app_context());
    harmony::extras::InitUi(drawer, &app_context());
    harmony::menu_pages::InitUi(drawer, &app_context());
    harmony::run_stats::InitUi(drawer, &app_context());
    rex::ui::RegisterBind("bind_boss_warp", "F3", "Boss Practice Warp (Host / Solo)",
                          [] { harmony::extras::WarpToBossHotkey(); });
    rex::ui::RegisterBind("bind_loot_feed_player", "F1", "Loot feed: switch player",
                          [] { harmony::extras::CycleLootFeedPlayerHotkey(); });
    rex::ui::RegisterBind("bind_quick_farm", "F5", "Post-Boss Quick Farm replay",
                          [] { harmony::stage_flow::QuickFarmHotkey(); });
    rex::ui::RegisterBind("bind_graphics_menu", "F6", "Toggle settings menu",
                          [this] { ToggleGraphicsMenu(); });
    rex::ui::RegisterBind("bind_fps_counter", "F2", "Toggle FPS counter",
                          [this] { SetFpsCounter(!harmony::ShowFps()); });
    // Fullscreen is borderless (a window covering the monitor, no mode change).
    rex::ui::RegisterBind("bind_fullscreen", "F11", "Toggle fullscreen", [this] {
      if (auto* w = window()) w->SetFullscreen(!w->IsFullscreen());
    });
    // 30 FPS glitch toggle for speedruns (remembers & restores user's normal FPS limit).
    rex::ui::RegisterBind("bind_fps_30_60", "F7", "Toggle 30 FPS glitch limit", [this] {
      const std::string cur_vsync = rex::cvar::GetFlagByName("vsync");
      const std::string cur_rate = rex::cvar::GetFlagByName("vsync_rate");
      const bool at_30 = (cur_vsync == "true" && cur_rate == "30");
      if (!at_30) {
        saved_vsync_ = cur_vsync.empty() ? "true" : cur_vsync;
        saved_vsync_rate_ = cur_rate.empty() ? "60" : cur_rate;
        rex::cvar::SetFlagByName("vsync", "true");
        rex::cvar::SetFlagByName("vsync_rate", "30");
        harmony::notice::Post("Frame rate limit: 30 FPS (Glitch Mode)", 3.0);
      } else {
        const std::string restore_vsync = saved_vsync_.empty() ? "true" : saved_vsync_;
        const std::string restore_rate = saved_vsync_rate_.empty() ? "60" : saved_vsync_rate_;
        rex::cvar::SetFlagByName("vsync", restore_vsync);
        rex::cvar::SetFlagByName("vsync_rate", restore_rate);
        if (restore_vsync != "true") {
          harmony::notice::Post("Frame rate limit: Unlocked", 3.0);
        } else {
          harmony::notice::Post("Frame rate limit: " + restore_rate + " FPS", 3.0);
        }
      }
    });
    rex::ui::RegisterBind("bind_tier_hud", "F8", "Toggle Expansion tier HUD",
                          [this] { SetTierHud(!harmony::mod_tiers::ShowTierHud()); });
    rex::ui::RegisterBind("bind_patch_notes", "F9", "Toggle Expansion patch notes",
                          [] { harmony::mod_tiers::TogglePatchNotes(); });
    rex::ui::RegisterBind("bind_jukebox_next", "F10", "Jukebox next track",
                          [] { harmony::jukebox::NextTrackHotkey(); });
    // Mini music player keys: the numpad is free in the game's keyboard layout.
    rex::ui::RegisterBind("bind_music_play_pause", "Numpad5", "Jukebox play / pause",
                          [] { harmony::jukebox::TogglePlayPauseHotkey(); });
    rex::ui::RegisterBind("bind_music_prev", "Numpad4", "Jukebox previous song",
                          [] { harmony::jukebox::PrevTrackHotkey(); });
    rex::ui::RegisterBind("bind_music_next", "Numpad6", "Jukebox next song",
                          [] { harmony::jukebox::NextTrackHotkey(); });
    rex::ui::RegisterBind("bind_music_vol_up", "Numpad8", "Jukebox volume up",
                          [] { harmony::jukebox::VolumeStepHotkey(+5); });
    rex::ui::RegisterBind("bind_music_vol_down", "Numpad2", "Jukebox volume down",
                          [] { harmony::jukebox::VolumeStepHotkey(-5); });
    rex::ui::RegisterBind("bind_music_shuffle", "Numpad7", "Jukebox shuffle on/off",
                          [] { harmony::jukebox::ToggleShuffleHotkey(); });
    rex::ui::RegisterBind("bind_music_repeat", "Numpad9", "Jukebox repeat song on/off",
                          [] { harmony::jukebox::ToggleRepeatHotkey(); });
    rex::ui::RegisterBind("bind_music_player", "Numpad0", "Show / hide the mini music player",
                          [] { harmony::jukebox::ToggleMiniPlayerHotkey(); });
    rex::ui::RegisterBind("bind_music_mouse", "NumpadPlus",
                          "Mouse to the mini music player and back (keyboard/mouse mode)",
                          [this] { SetMusicMouse(!music_mouse_); });
    rex::ui::RegisterBind("bind_sell_extras", "F12", "Sell Extras in the shop (press twice)",
                          [] { harmony::extras::SellExtrasHotkey(); });
    rex::ui::RegisterBind("bind_map_ping", "G", "Co-op map ping (mark where you stand)", [] {
      // The bind is a letter key: typing a "g" into a text box (Loot viewer search, loadout or
      // palette name, jukebox search, player name) must not ping the party.
      if (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput) return;
      harmony::map_ping::SendPing();
    });
    if (harmony::ShowFps()) {
      SetFpsCounter(true);
    }
    if (harmony::mod_tiers::ShowTierHud()) {
      SetTierHud(true);
    }
    harmony::mod_tiers::MaybeShowStartupPatchNotes();
    REXLOG_INFO("HarmonyRecomp {}", harmony::BuildVersion());
    harmony::StartUpdateCheck();
  }

  // Runs before the SDK tears down the ImGui drawer.
  void OnShutdown() override {
    harmony::testbot::Shutdown();
    if (!harmony::testbot::Active()) RememberWindow();  // bots never resize the install's window
    harmony::netplay::Shutdown();
    rex::ui::UnregisterBind("bind_boss_warp");
    rex::ui::UnregisterBind("bind_quick_farm");
    rex::ui::UnregisterBind("bind_loot_feed_player");
    rex::ui::UnregisterBind("bind_graphics_menu");
    rex::ui::UnregisterBind("bind_fps_counter");
    rex::ui::UnregisterBind("bind_fullscreen");
    rex::ui::UnregisterBind("bind_fps_30_60");
    rex::ui::UnregisterBind("bind_tier_hud");
    rex::ui::UnregisterBind("bind_patch_notes");
    rex::ui::UnregisterBind("bind_jukebox_next");
    for (const char* b : {"bind_music_play_pause", "bind_music_prev", "bind_music_next",
                          "bind_music_vol_up", "bind_music_vol_down", "bind_music_shuffle",
                          "bind_music_repeat", "bind_music_player", "bind_music_mouse"}) {
      rex::ui::UnregisterBind(b);
    }
    rex::ui::UnregisterBind("bind_sell_extras");
    graphics_menu_.reset();
    music_mouse_.reset();
    fps_counter_.reset();
    tier_hud_.reset();
    game_dialog_nav_.reset();
    onscreen_keyboard_.reset();
    harmony::menu_pages::Shutdown();
    harmony::achievements::Shutdown();
    harmony::database::Shutdown();
    harmony::sorin_crush::Shutdown();
    harmony::player_cards::Shutdown();
    harmony::prestige_page::Shutdown();
    harmony::lobby_countdown::Shutdown();
    harmony::run_stats::Shutdown();
    harmony::level_up::Shutdown();
    harmony::card_sound::Shutdown();
    harmony::weapon_sound::Shutdown();
    harmony::extras::Shutdown();
    harmony::stage_flow::Shutdown();
    harmony::jukebox::Shutdown();
    harmony::mod_tiers::ShutdownPatchNotesUi();
    harmony::notice::Shutdown();
    drawer_ = nullptr;
  }

 private:
  // If launched synchronously from an older launch_modded.bat (cmd.exe), hide the
  // launcher console window once the game UI has loaded so it stays out of the way.
  static void HideLauncherConsole() {
#ifdef _WIN32
    const DWORD self_pid = GetCurrentProcessId();
    DWORD parent_pid = 0;
    DWORD conhost_pid = 0;
    std::wstring parent_name;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
      PROCESSENTRY32W pe{};
      pe.dwSize = sizeof(pe);
      if (Process32FirstW(snap, &pe)) {
        do {
          if (pe.th32ProcessID == self_pid) {
            parent_pid = pe.th32ParentProcessID;
            break;
          }
        } while (Process32NextW(snap, &pe));
      }
      if (parent_pid != 0) {
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
          do {
            std::wstring exe_l(pe.szExeFile);
            std::transform(exe_l.begin(), exe_l.end(), exe_l.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            if (pe.th32ProcessID == parent_pid) {
              parent_name = std::move(exe_l);
            } else if (pe.th32ParentProcessID == parent_pid && exe_l == L"conhost.exe") {
              conhost_pid = pe.th32ProcessID;
            }
          } while (Process32NextW(snap, &pe));
        }
      }
      CloseHandle(snap);
    }
    if (parent_pid == 0 || parent_name != L"cmd.exe") return;

    struct HideCtx {
      DWORD parent_pid;
      DWORD conhost_pid;
      int hidden;
    } ctx{parent_pid, conhost_pid, 0};

    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL {
          if (!IsWindowVisible(hwnd)) return TRUE;
          auto* c = reinterpret_cast<HideCtx*>(lparam);
          wchar_t cls[64] = {};
          GetClassNameW(hwnd, cls, 64);
          const std::wstring cls_s(cls);
          const bool is_conhost = (cls_s == L"ConsoleWindowClass");
          const bool is_wt = (cls_s == L"CASCADIA_HOSTING_WINDOW_CLASS");
          if (!is_conhost && !is_wt) return TRUE;

          wchar_t title[256] = {};
          GetWindowTextW(hwnd, title, 256);
          std::wstring title_l(title);
          std::transform(title_l.begin(), title_l.end(), title_l.begin(),
                         [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
          const bool title_match = (title_l.find(L"launch_modded") != std::wstring::npos) ||
                                   (title_l.find(L"castlevania hod") != std::wstring::npos);

          DWORD win_pid = 0;
          GetWindowThreadProcessId(hwnd, &win_pid);
          if ((is_conhost &&
               (win_pid == c->parent_pid || (c->conhost_pid != 0 && win_pid == c->conhost_pid) ||
                title_match)) ||
              (is_wt && title_match)) {
            ShowWindow(hwnd, SW_HIDE);
            ++c->hidden;
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));

    if (ctx.hidden > 0) {
      REXLOG_INFO("[mod] Hid {} launcher console window(s) after game startup", ctx.hidden);
    }
#endif
  }
  // The next start opens the window as it was left: fullscreen or not, and
  // the window's size (window_width/window_height, logical pixels).
  void RememberWindow() {
    auto* w = window();
    if (!w || config_path_.empty()) return;
    std::vector<std::pair<std::string, std::string>> values;
    values.push_back({"fullscreen", w->IsFullscreen() ? "true" : "false"});
    if (!w->IsFullscreen()) {
      const uint32_t width = w->GetActualLogicalWidth();
      const uint32_t height = w->GetActualLogicalHeight();
      if (width >= 320 && height >= 180) {
        values.push_back({"window_width", std::to_string(width)});
        values.push_back({"window_height", std::to_string(height)});
      }
    }
    harmony::WriteConfigValues(config_path_, values);
  }

  std::filesystem::path ReadGameDataRootFromConfig() const {
    std::error_code ec;
    if (config_path_.empty() || !std::filesystem::exists(config_path_, ec)) {
      return {};
    }
    try {
      auto table = toml::parse_file(config_path_.string());
      if (auto value = table["game_data_root"].value<std::string>()) {
        return std::filesystem::path(*value);
      }
    } catch (const toml::parse_error&) {
      // Reported in OnPostInitLogging once logging is available.
    }
    return {};
  }

  // Dialogs are created when switched on and destroyed when switched off.
  // A dialog never destroys itself: the FPS checkbox lives in the graphics
  // menu and only adds/removes the FPS window, which the SDK's drawer handles
  // safely during its draw loop (RemoveDialog adjusts the loop index).
  void ToggleGraphicsMenu() {
    if (graphics_menu_) {
      graphics_menu_.reset();
    } else if (drawer_) {
      graphics_menu_ = std::make_unique<harmony::GraphicsMenuDialog>(
          drawer_, config_path_, [this](bool on) { SetFpsCounter(on); },
          [this](bool on) { SetTierHud(on); },
          [this] { app_context().CallInUIThreadDeferred([this] { graphics_menu_.reset(); }); });
    }
  }

  void SetTierHud(bool on) {
    harmony::mod_tiers::SetShowTierHud(on);
    if (!on) {
      tier_hud_.reset();
    } else if (!tier_hud_ && drawer_) {
      tier_hud_ = std::make_unique<harmony::mod_tiers::TierHudDialog>(drawer_);
    }
  }

  // Keyboard/mouse mode holds the mouse for the game; a dialog that wants the mouse makes the SDK
  // let go of it (SDK change 14), so the mini music player's buttons can be clicked. The game gets
  // no keyboard/mouse input meanwhile (a controller still works).
  class MusicMouseDialog final : public rex::ui::ImGuiDialog {
   public:
    explicit MusicMouseDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

   protected:
    void OnDraw(ImGuiIO&) override {}
  };

  void SetMusicMouse(bool on) {
    if (!on) {
      music_mouse_.reset();
      harmony::jukebox::SetMouseMode(false);
      harmony::notice::Post("Mouse back to the game", 2.0);
    } else if (!music_mouse_ && drawer_) {
      music_mouse_ = std::make_unique<MusicMouseDialog>(drawer_);
      harmony::jukebox::SetMouseMode(true);
      harmony::notice::Post("Mouse on the music player (Numpad + gives it back to the game)", 3.0);
    }
  }

  void SetFpsCounter(bool on) {
    harmony::SetShowFps(on);
    if (!on) {
      fps_counter_.reset();
    } else if (!fps_counter_ && drawer_) {
      fps_counter_ = std::make_unique<harmony::FpsCounterDialog>(
          drawer_, [this] { return GuestFrameCount(); });
    }
  }

  // Guest frames = the game's buffer swaps (swap_count, SDK change 12; counter()
  // would add the 60 vblanks per second).
  uint32_t GuestFrameCount() const {
    auto* gs = static_cast<rex::graphics::GraphicsSystem*>(runtime() ? runtime()->graphics_system()
                                                                      : nullptr);
    auto* cp = gs ? gs->command_processor() : nullptr;
    return cp ? cp->swap_count() : 0;
  }

  std::filesystem::path config_path_;
  bool title_update_ = false;
  std::string saved_vsync_;
  std::string saved_vsync_rate_;
  rex::ui::ImGuiDrawer* drawer_ = nullptr;
  std::unique_ptr<harmony::GraphicsMenuDialog> graphics_menu_;
  std::unique_ptr<harmony::FpsCounterDialog> fps_counter_;
  std::unique_ptr<MusicMouseDialog> music_mouse_;
  std::unique_ptr<harmony::mod_tiers::TierHudDialog> tier_hud_;
  std::unique_ptr<harmony::GameDialogNavDialog> game_dialog_nav_;
  std::unique_ptr<harmony::OnScreenKeyboardDialog> onscreen_keyboard_;
};
