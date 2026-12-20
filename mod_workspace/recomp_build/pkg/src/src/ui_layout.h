// Movable, resizable mod overlays (F6 > HUD > Edit layout). Local only: nothing here is sent to the
// party and nothing is host-synced.
//
// Every mod overlay opens its window through ui_layout::Begin instead of SetNextWindowPos +
// ImGui::Begin. Normally that places the window where the player saved it (or at the overlay's
// default spot) and applies the player's size. While the layout is unlocked (F6 > HUD > "Unlock
// layout"), overlays take the mouse: drag to move, mouse wheel over one to resize. Overlays that
// are not on screen at that moment show a labelled placeholder so they can be placed too.
// "Lock in" saves the layout to user_data/mod_ui_layout.toml; it is restored on the next launch.
//
// Positions are saved as a fraction of the screen at the overlay's own anchor (its pivot), so a
// right-anchored panel stays right-anchored when it grows and the layout survives a resolution change.

#pragma once

#include <filesystem>

#include <imgui.h>

namespace harmony::ui_layout {

// Startup: loads user_data/mod_ui_layout.toml (missing file = every overlay at its default).
void Init(const std::filesystem::path& user_data_root);

// ImGui thread. Replaces `SetNextWindowPos(default_pos, ImGuiCond_Always, pivot); ImGui::Begin(id,
// nullptr, flags)`. `id` must be one of the overlays listed in ui_layout.cpp. Other SetNextWindow*
// calls (bg alpha, size) may still come before it. Always pair with ImGui::End(), as with Begin.
bool Begin(const char* id, ImVec2 default_pos, ImVec2 pivot, ImGuiWindowFlags flags);

// The player's size factor for an overlay (1 = default). For overlays that draw fixed pixel sizes
// (bars, progress bars): multiply those by it. Text scales by itself.
float Scale(const char* id);

// True when the player moved this overlay away from its default spot.
bool IsMoved(const char* id);

// True while the layout is unlocked for editing.
bool Editing();

// F6 > HUD tab: the "Unlock layout" / "Reset layout" buttons.
void DrawHudSection();

// F6 dialog, while Editing(): the small "Edit layout" toolbar (lock in, cancel, reset, per-overlay
// size sliders) plus placeholders for overlays that are not on screen. Draw it instead of the
// settings window so it does not cover the overlays.
void DrawEditor(ImGuiIO& io);

// F6 closed while editing: keep the changes (same as "Lock in").
void FinishEditing();

}  // namespace harmony::ui_layout
