// F6 > Character > Rafe's Cards. Words and numbers: rafe_movelist_core.h.

#include "rafe_movelist.h"

#include <imgui.h>

#include "rafe_cards.h"
#include "rafe_movelist_core.h"

namespace harmony::rafe_movelist {

namespace {

constexpr ImGuiTableFlags kTable = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;

void DrawMoves() {
  if (!ImGui::BeginTable("##rafe_moves", 4, kTable)) return;
  const float em = ImGui::GetFontSize();
  ImGui::TableSetupColumn("Button", ImGuiTableColumnFlags_WidthFixed, em * 7.5f);
  ImGui::TableSetupColumn("Move", ImGuiTableColumnFlags_WidthFixed, em * 8.5f);
  ImGui::TableSetupColumn("Cost", ImGuiTableColumnFlags_WidthFixed, em * 4.0f);
  ImGui::TableSetupColumn("What it does", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableHeadersRow();
  for (const auto& m : rafe::movelist::Moves()) {
    const auto cell = [](int column, const std::string& text) {
      ImGui::TableSetColumnIndex(column);
      ImGui::TextWrapped("%s", text.empty() ? "-" : text.c_str());
    };
    ImGui::TableNextRow();
    cell(0, m.input);
    cell(1, m.name);
    cell(2, m.cost);
    cell(3, m.what);
  }
  ImGui::EndTable();
}

void DrawCards() {
  for (int card = 0; card < rafe::kCards; ++card) {
    const int n = rafe_cards::Level(card);
    if (n > 0) {
      ImGui::Text("%s: %d of %d", rafe::kInfo[card].name, n, rafe::kMostCopies);
    } else {
      ImGui::TextDisabled("%s: %s", rafe::kInfo[card].name, rafe::Usable(card) ? "not found yet" : "not in the game yet");
    }
  }
}

}  // namespace

void DrawPanel(bool playing_him) {
  ImGui::PushTextWrapPos(0.0f);
  if (playing_him) {
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "You are playing Rafe.");
  } else {
    ImGui::TextDisabled("Rafe Harrow: pick him under Change Characters.");
  }
  DrawMoves();
  for (const std::string& line : rafe::movelist::Notes()) {
    ImGui::Bullet();
    ImGui::TextWrapped("%s", line.c_str());
  }
  ImGui::Spacing();
  if (ImGui::CollapsingHeader("Your cards", ImGuiTreeNodeFlags_DefaultOpen)) DrawCards();
  ImGui::PopTextWrapPos();
}

}  // namespace harmony::rafe_movelist
