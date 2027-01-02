// Movable, resizable mod overlays. See ui_layout.h.

#include "ui_layout.h"
#include "ui_layout_core.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>

#include <fmt/format.h>
#include <rex/logging.h>
#include <toml++/toml.hpp>

namespace harmony::ui_layout {
namespace {

// Every overlay that can be moved. The default spot here is only used for its placeholder before
// the overlay has been drawn once this session; the overlay's own call passes its live default.
struct OverlayDef {
  const char* id;    // ImGui window id, as the overlay passes it
  const char* name;  // shown in the editor
  ImVec2 anchor;     // default spot = anchor * screen size + offset
  ImVec2 offset;
  ImVec2 pivot;
  ImVec2 placeholder;  // placeholder size (px at scale 1) until the overlay was seen
};

constexpr std::array<OverlayDef, 21> kOverlays = {{
    {"##harmony_mod_tier", "Difficulty tier / host settings", {1.0f, 0.0f}, {-8.0f, 8.0f}, {1.0f, 0.0f}, {230.0f, 64.0f}},
    {"##hrmod_boss_hp", "Boss HP bar", {0.5f, 1.0f}, {0.0f, -10.0f}, {0.5f, 1.0f}, {640.0f, 48.0f}},
    {"##hrmod_rival", "Rival HP bar", {0.5f, 1.0f}, {0.0f, -10.0f}, {0.5f, 1.0f}, {640.0f, 48.0f}},
    {"##hrmod_loot_feed", "Loot feed", {1.0f, 0.0f}, {-12.0f, 62.0f}, {1.0f, 0.0f}, {300.0f, 120.0f}},
    {"##hrmod_lobby_loot", "Party loot (lobby)", {1.0f, 0.0f}, {-12.0f, 62.0f}, {1.0f, 0.0f}, {320.0f, 160.0f}},
    {"##hrmod_mvp_card", "MVP card", {0.5f, 0.30f}, {0.0f, 0.0f}, {0.5f, 0.0f}, {460.0f, 200.0f}},
    {"##hrmod_results_card", "Stage results card", {0.0f, 0.42f}, {14.0f, 0.0f}, {0.0f, 0.5f}, {300.0f, 200.0f}},
    {"##hrmod_endless_card", "Endless scoreboard", {0.5f, 0.22f}, {0.0f, 0.0f}, {0.5f, 0.0f}, {520.0f, 220.0f}},
    {"##hrmod_boss_rush", "Boss Rush / Endless timer", {0.0f, 0.0f}, {10.0f, 78.0f}, {0.0f, 0.0f}, {250.0f, 80.0f}},
    {"##hrmod_practice", "Practice damage", {0.0f, 0.0f}, {10.0f, 78.0f}, {0.0f, 0.0f}, {250.0f, 80.0f}},
    {"##hrmod_skl_revive", "Skeleton self-revive", {0.5f, 1.0f}, {0.0f, -34.0f}, {0.5f, 1.0f}, {270.0f, 60.0f}},
    {"##hrmod_shop_sell", "Sell Extras (prep screen)", {0.634f, 0.65f}, {0.0f, 0.0f}, {0.0f, 0.0f}, {400.0f, 130.0f}},
    {"##harmony_stage_flow_hud", "Stage flow banner", {0.5f, 0.0f}, {0.0f, 14.0f}, {0.5f, 0.0f}, {320.0f, 60.0f}},
    {"##hrmod_level_up", "Level-up popup", {0.5f, 0.14f}, {0.0f, 0.0f}, {0.5f, 0.0f}, {260.0f, 34.0f}},
    {"##hrmod_achievement", "Achievement popup", {0.5f, 0.74f}, {0.0f, 0.0f}, {0.5f, 1.0f}, {300.0f, 70.0f}},
    {"##hrmod_card_reward", "Card reward message", {0.5f, 0.6f}, {0.0f, 0.0f}, {0.5f, 1.0f}, {300.0f, 60.0f}},
    {"##harmony_notice", "Notices", {0.5f, 1.0f}, {0.0f, -24.0f}, {0.5f, 1.0f}, {360.0f, 40.0f}},
    {"##harmony_mod_patch_notes", "Patch notes card", {1.0f, 1.0f}, {-14.0f, -14.0f}, {1.0f, 1.0f}, {420.0f, 240.0f}},
    {"##hrmod_music_player", "Mini music player", {0.0f, 1.0f}, {14.0f, -14.0f}, {0.0f, 1.0f}, {290.0f, 119.0f}},
    {"##hrmod_countdown", "Lobby countdown", {0.0508f, 0.0361f}, {0.0f, 0.0f}, {0.0f, 0.0f}, {330.0f, 83.0f}},
    {"##harmony_fps", "FPS counter", {0.0f, 0.0f}, {8.0f, 8.0f}, {0.0f, 0.0f}, {110.0f, 40.0f}},
}};
constexpr size_t kCount = kOverlays.size();

constexpr float kMinScale = 0.5f;
constexpr float kMaxScale = 3.0f;

// What is saved.
struct Saved {
  bool moved = false;
  float fx = 0.0f;  // anchor point (window pos + size * pivot) as a fraction of the screen
  float fy = 0.0f;
  float scale = 1.0f;
  bool IsDefault() const { return !moved && std::fabs(scale - 1.0f) < 0.001f; }
};

// Runtime only.
struct Live {
  int last_frame = -1000;  // ImGui frame the overlay last drew itself
  bool have_default = false;
  ImVec2 default_pos{0.0f, 0.0f};
  ImVec2 pivot{0.0f, 0.0f};
  ImVec2 size{0.0f, 0.0f};  // last real size at scale 1
  bool dragging = false;
};

struct State {
  std::mutex mutex;
  std::filesystem::path path;
  std::array<Saved, kCount> saved{};
  std::array<Saved, kCount> before_edit{};
  std::array<Live, kCount> live{};
  bool editing = false;
  std::string status;
};

State& S() {
  static State s;
  return s;
}

int Find(const char* id) {
  for (size_t i = 0; i < kCount; ++i) {
    if (std::strcmp(kOverlays[i].id, id) == 0) return static_cast<int>(i);
  }
  return -1;
}

// TOML key: the id without the leading "##".
const char* Key(size_t i) {
  const char* id = kOverlays[i].id;
  return id[0] == '#' && id[1] == '#' ? id + 2 : id;
}

ImVec2 DefaultPos(const State& s, size_t i, const ImVec2& display) {
  if (s.live[i].have_default) return s.live[i].default_pos;
  const OverlayDef& d = kOverlays[i];
  return ImVec2(d.anchor.x * display.x + d.offset.x, d.anchor.y * display.y + d.offset.y);
}

ImVec2 Pivot(const State& s, size_t i) { return s.live[i].have_default ? s.live[i].pivot : kOverlays[i].pivot; }

// Where the overlay's anchor goes this frame: its saved or default spot, moved just enough that the
// whole window stays on screen (a centred card saved near an edge used to hang half off it). Its size
// is the last size it drew at (scaled), or the placeholder size before it was seen.
ImVec2 TargetPos(const State& s, size_t i, const ImVec2& display) {
  const Saved& v = s.saved[i];
  const ImVec2 p = v.moved ? ImVec2(v.fx * display.x, v.fy * display.y) : DefaultPos(s, i, display);
  const Live& l = s.live[i];
  const ImVec2 base = (l.size.x > 0.0f && l.size.y > 0.0f) ? l.size : kOverlays[i].placeholder;
  const float sc = v.scale > 0.0f ? v.scale : 1.0f;
  const ImVec2 pivot = Pivot(s, i);
  return ImVec2(core::ClampAxis(p.x, base.x * sc, pivot.x, display.x),
                core::ClampAxis(p.y, base.y * sc, pivot.y, display.y));
}

void SaveLocked(State& s) {
  if (s.path.empty()) return;
  std::error_code ec;
  std::string text =
      "# HoD Expansion Mod: your overlay layout (F6 > HUD > Unlock layout). Only your screen.\n"
      "# x / y = where the overlay's anchor sits, as a fraction of the screen. Delete this file to reset.\n";
  int n = 0;
  for (size_t i = 0; i < kCount; ++i) {
    const Saved& v = s.saved[i];
    if (v.IsDefault()) continue;
    text += fmt::format("\n[{}]\nmoved = {}\nx = {:.5f}\ny = {:.5f}\nscale = {:.2f}\n", Key(i),
                        v.moved ? "true" : "false", v.fx, v.fy, v.scale);
    ++n;
  }
  if (n == 0) {
    std::filesystem::remove(s.path, ec);
    s.status.clear();
    REXLOG_INFO("[layout] layout reset to defaults");
    return;
  }
  std::filesystem::create_directories(s.path.parent_path(), ec);
  auto tmp = s.path;
  tmp += ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      REXLOG_WARN("[layout] cannot write {}", tmp.string());
      s.status = "Could not save the layout file.";
      return;
    }
    out << text;
  }
  std::filesystem::rename(tmp, s.path, ec);
  if (ec) {
    REXLOG_WARN("[layout] cannot replace {}: {}", s.path.string(), ec.message());
    s.status = "Could not save the layout file.";
    return;
  }
  s.status.clear();  // an earlier "could not save" no longer applies
  REXLOG_INFO("[layout] saved {} customised overlay(s)", n);
}

void StartEditingLocked(State& s) {
  s.before_edit = s.saved;
  for (auto& l : s.live) l.dragging = false;
  s.editing = true;
  s.status.clear();
}

void StopEditingLocked(State& s, bool keep) {
  if (!s.editing) return;
  if (keep) {
    SaveLocked(s);
  } else {
    s.saved = s.before_edit;
  }
  for (auto& l : s.live) l.dragging = false;
  s.editing = false;
}

// Inside the overlay's (or placeholder's) window, while editing: drag to move, wheel to resize,
// and an outline with the overlay's name.
void EditFrameLocked(State& s, size_t i, bool placeholder) {
  ImGuiIO& io = ImGui::GetIO();
  Saved& v = s.saved[i];
  Live& l = s.live[i];
  const ImVec2 pos = ImGui::GetWindowPos();
  const ImVec2 size = ImGui::GetWindowSize();
  if (!placeholder && v.scale > 0.0f) l.size = ImVec2(size.x / v.scale, size.y / v.scale);

  const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) l.dragging = true;
  if (l.dragging) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      l.dragging = false;
    } else if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
      v.moved = true;
    }
    if (v.moved && io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f) {
      const ImVec2 pivot = Pivot(s, i);
      v.fx = std::clamp((pos.x + size.x * pivot.x) / io.DisplaySize.x, 0.0f, 1.0f);
      v.fy = std::clamp((pos.y + size.y * pivot.y) / io.DisplaySize.y, 0.0f, 1.0f);
    }
  }
  if (hovered && io.MouseWheel != 0.0f) {
    const float next = std::round((v.scale + 0.1f * io.MouseWheel) * 10.0f) / 10.0f;
    v.scale = std::clamp(next, kMinScale, kMaxScale);
  }

  const bool hot = hovered || l.dragging;
  const ImU32 col = hot ? IM_COL32(255, 210, 80, 255) : IM_COL32(90, 200, 255, 200);
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  dl->AddRect(ImVec2(pos.x - 2.0f, pos.y - 2.0f), ImVec2(pos.x + size.x + 2.0f, pos.y + size.y + 2.0f), col,
              3.0f, 0, hot ? 2.5f : 1.5f);
  const std::string label = fmt::format("{}  x{:.1f}", kOverlays[i].name, v.scale);
  const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
  ImVec2 at(pos.x, pos.y - ts.y - 4.0f);
  if (at.y < 0.0f) at.y = pos.y + size.y + 4.0f;
  dl->AddRectFilled(ImVec2(at.x - 3.0f, at.y - 1.0f), ImVec2(at.x + ts.x + 3.0f, at.y + ts.y + 1.0f),
                    IM_COL32(0, 0, 0, 170), 2.0f);
  dl->AddText(at, col, label.c_str());
}

// Places and opens window `window_id` for overlay `i`. Caller holds the lock only around our own
// state; ImGui::Begin itself never calls back into this file.
bool BeginEntry(size_t i, const char* window_id, ImGuiWindowFlags flags, bool placeholder) {
  auto& s = S();
  std::unique_lock lock(s.mutex);
  const ImGuiIO& io = ImGui::GetIO();
  if (!s.live[i].dragging) {
    ImGui::SetNextWindowPos(TargetPos(s, i, io.DisplaySize), ImGuiCond_Always, Pivot(s, i));
  }
  const bool editing = s.editing;
  const float scale = s.saved[i].scale;
  lock.unlock();

  if (editing) {
    flags &= ~(ImGuiWindowFlags_NoMouseInputs | ImGuiWindowFlags_NoMove);
    flags |= ImGuiWindowFlags_NoScrollWithMouse;
  }
  const bool open = ImGui::Begin(window_id, nullptr, flags);
  ImGui::SetWindowFontScale(scale);
  const ImVec2 drawn = ImGui::GetWindowSize();
  lock.lock();
  // Remember the real size (at scale 1) for keeping it on screen; a placeholder's size isn't real.
  if (!placeholder && scale > 0.0f && drawn.x > 1.0f && drawn.y > 1.0f) {
    s.live[i].size = ImVec2(drawn.x / scale, drawn.y / scale);
  }
  if (editing) EditFrameLocked(s, i, placeholder);
  return open;
}

}  // namespace

void Init(const std::filesystem::path& user_data_root) {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  s.path = user_data_root / "mod_ui_layout.toml";
  std::error_code ec;
  if (!std::filesystem::exists(s.path, ec)) return;
  try {
    std::ifstream in(s.path, std::ios::binary);
    auto tbl = toml::parse(in, s.path.string());
    int n = 0;
    for (size_t i = 0; i < kCount; ++i) {
      const auto* t = tbl[Key(i)].as_table();
      if (!t) continue;
      Saved v;
      v.moved = (*t)["moved"].value_or(false);
      v.fx = std::clamp(static_cast<float>((*t)["x"].value_or(0.0)), 0.0f, 1.0f);
      v.fy = std::clamp(static_cast<float>((*t)["y"].value_or(0.0)), 0.0f, 1.0f);
      v.scale = std::clamp(static_cast<float>((*t)["scale"].value_or(1.0)), kMinScale, kMaxScale);
      s.saved[i] = v;
      ++n;
    }
    REXLOG_INFO("[layout] loaded {} customised overlay(s) from {}", n, s.path.filename().string());
  } catch (const std::exception& err) {
    REXLOG_WARN("[layout] failed to parse mod_ui_layout.toml, using defaults: {}", err.what());
    s.saved = {};
  }
}

bool Begin(const char* id, ImVec2 default_pos, ImVec2 pivot, ImGuiWindowFlags flags) {
  const int i = Find(id);
  if (i < 0) {
    ImGui::SetNextWindowPos(default_pos, ImGuiCond_Always, pivot);
    return ImGui::Begin(id, nullptr, flags);
  }
  {
    auto& s = S();
    std::lock_guard lock(s.mutex);
    Live& l = s.live[i];
    l.last_frame = ImGui::GetFrameCount();
    l.have_default = true;
    l.default_pos = default_pos;
    l.pivot = pivot;
  }
  return BeginEntry(static_cast<size_t>(i), id, flags, false);
}

float Scale(const char* id) {
  const int i = Find(id);
  if (i < 0) return 1.0f;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return s.saved[i].scale;
}

bool IsMoved(const char* id) {
  const int i = Find(id);
  if (i < 0) return false;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return s.saved[i].moved;
}

bool Editing() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  return s.editing;
}

void FinishEditing() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  StopEditingLocked(s, true);
}

void DrawHudSection() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (ImGui::Button("Unlock layout (move / resize)##layout")) StartEditingLocked(s);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Drag any overlay to move it, mouse wheel over it to resize it,\n"
                      "then press Lock in. Saved on this PC and restored next launch.");
  }
  ImGui::SameLine();
  int custom = 0;
  for (const auto& v : s.saved) custom += v.IsDefault() ? 0 : 1;
  ImGui::BeginDisabled(custom == 0);
  if (ImGui::Button("Reset layout##layout")) {
    s.saved = {};
    SaveLocked(s);
  }
  ImGui::EndDisabled();
  if (custom > 0) {
    ImGui::SameLine();
    ImGui::TextDisabled("%d overlay%s customised", custom, custom == 1 ? "" : "s");
  }
  if (!s.status.empty()) ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s", s.status.c_str());
}

void DrawEditor(ImGuiIO& io) {
  auto& s = S();
  // Toolbar.
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.40f), ImGuiCond_Appearing,
                          ImVec2(0.5f, 0.5f));
  constexpr ImGuiWindowFlags kToolbarFlags =
      ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
  bool keep_open = true;
  if (ImGui::Begin("Edit overlay layout (F6)###hrmod_layout_editor", &keep_open, kToolbarFlags)) {
    std::lock_guard lock(s.mutex);
    ImGui::TextUnformatted("Drag an overlay to move it. Mouse wheel over it to resize it.");
    ImGui::TextDisabled("Grey boxes are overlays that are not on screen right now.");
    ImGui::TextDisabled("Only your screen; nothing is sent to the party.");
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.55f, 0.25f, 1.0f));
    const bool lock_in = ImGui::Button("Lock in");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    const bool cancel = ImGui::Button("Cancel");
    ImGui::SameLine();
    if (ImGui::Button("Reset all")) s.saved = {};
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Every overlay back to its default spot and size.");

    if (ImGui::CollapsingHeader("Sizes##layout")) {
      for (size_t i = 0; i < kCount; ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(kOverlays[i].name);
        ImGui::SameLine(ImGui::GetFontSize() * 15.0f);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
        ImGui::SliderFloat("##scale", &s.saved[i].scale, kMinScale, kMaxScale, "x%.1f");
        ImGui::SameLine();
        ImGui::BeginDisabled(s.saved[i].IsDefault());
        if (ImGui::SmallButton("Reset")) s.saved[i] = Saved{};
        ImGui::EndDisabled();
        ImGui::PopID();
      }
    }
    if (lock_in) {
      StopEditingLocked(s, true);
    } else if (cancel) {
      StopEditingLocked(s, false);
    }
  }
  ImGui::End();
  if (!keep_open) FinishEditing();  // the [X] keeps the changes, like closing F6

  // Placeholders for overlays that did not draw last frame.
  if (!Editing()) return;
  const int frame = ImGui::GetFrameCount();
  for (size_t i = 0; i < kCount; ++i) {
    ImVec2 size;
    float scale;
    {
      std::lock_guard lock(s.mutex);
      if (s.live[i].last_frame >= frame - 1) continue;
      size = s.live[i].size.x > 1.0f ? s.live[i].size : kOverlays[i].placeholder;
      scale = s.saved[i].scale;
    }
    ImGui::SetNextWindowSize(ImVec2(size.x * scale, size.y * scale), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.45f);
    constexpr ImGuiWindowFlags kPhFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    const std::string wid = fmt::format("##hrmod_layout_ph_{}", Key(i));
    if (BeginEntry(i, wid.c_str(), kPhFlags, true)) {
      ImGui::TextDisabled("%s", kOverlays[i].name);
      ImGui::TextDisabled("(not on screen now)");
    }
    ImGui::End();
  }
}

}  // namespace harmony::ui_layout
