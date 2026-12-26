// F6 > Character > Sorin's Moves. Words and numbers: sorin_movelist_core.h.

#include "sorin_movelist.h"

#include <string>
#include <vector>

#include <imgui.h>

#include "sorin_counter.h"
#include "sorin_movelist_core.h"
#include "sorin_skills.h"

namespace harmony::sorin_movelist {

namespace {

void Bullets(const std::vector<std::string>& lines) {
  for (const std::string& line : lines) {
    ImGui::Bullet();
    ImGui::TextWrapped("%s", line.c_str());
  }
}

void DrawMoves() {
  constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
  if (!ImGui::BeginTable("##sorin_moves", 4, kFlags)) return;
  const float em = ImGui::GetFontSize();
  ImGui::TableSetupColumn("Button", ImGuiTableColumnFlags_WidthFixed, em * 7.5f);
  ImGui::TableSetupColumn("Move", ImGuiTableColumnFlags_WidthFixed, em * 7.5f);
  ImGui::TableSetupColumn("Cost", ImGuiTableColumnFlags_WidthFixed, em * 7.0f);
  ImGui::TableSetupColumn("What it does", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableHeadersRow();
  for (const auto& m : sorin::movelist::Moves(sorin_counter::On())) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextWrapped("%s", m.input.c_str());
    ImGui::TableSetColumnIndex(1);
    ImGui::TextWrapped("%s", m.name.c_str());
    if (m.skill != sorin_skills::kNone) ImGui::TextDisabled("Level %d", sorin_skills::Level(m.skill));
    ImGui::TableSetColumnIndex(2);
    if (m.cost.empty()) {
      ImGui::TextDisabled("-");
    } else {
      ImGui::TextWrapped("%s", m.cost.c_str());
    }
    ImGui::TableSetColumnIndex(3);
    ImGui::TextWrapped("%s", m.what.c_str());
  }
  ImGui::EndTable();
}

void DrawSwords() {
  ImGui::TextWrapped("%s", sorin::movelist::kSwordNote);
  constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##sorin_swords", 5, kFlags)) return;
  ImGui::TableSetupColumn("Sword", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableSetupColumn("Draw damage");
  ImGui::TableSetupColumn("Time to glint");
  ImGui::TableSetupColumn("Reach");
  ImGui::TableSetupColumn("MP back");
  ImGui::TableHeadersRow();
  for (const auto& s : sorin::movelist::Swords()) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(s.names);
    ImGui::TableSetColumnIndex(1);
    ImGui::Text("%d%%", s.traits.power_pct);
    ImGui::TableSetColumnIndex(2);
    ImGui::Text("%d%%", s.traits.charge_pct);
    ImGui::TableSetColumnIndex(3);
    ImGui::Text("%d%%", s.traits.reach_pct);
    ImGui::TableSetColumnIndex(4);
    ImGui::Text("%d", s.traits.perfect_mp);
  }
  ImGui::EndTable();
}

}  // namespace

void DrawPanel(bool playing_him) {
  ImGui::PushTextWrapPos(0.0f);
  if (playing_him) {
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "You are playing Sorin.");
  } else {
    ImGui::TextDisabled("Sorin Valcrest: pick him under Change Characters.");
  }
  ImGui::TextWrapped("Hold X and let go right when his sheath glints: that perfect draw is the move everything "
                     "else of his is built on.");
  ImGui::Separator();
  DrawMoves();
  Bullets(sorin::movelist::InputNotes());
  ImGui::Spacing();
  if (ImGui::CollapsingHeader("Focus", ImGuiTreeNodeFlags_DefaultOpen)) Bullets(sorin::movelist::FocusNotes());
  if (ImGui::CollapsingHeader("What each sword changes")) DrawSwords();
  ImGui::PopTextWrapPos();
}

}  // namespace harmony::sorin_movelist
