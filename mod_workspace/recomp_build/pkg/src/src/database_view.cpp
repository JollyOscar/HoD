// See database_view.h.
//
// Every paragraph and table row can be selected, also those that lead nowhere: a controller has no other way to scroll here
// (the SDK gives Dear ImGui the D-pad, the left stick, the bumpers and the four buttons only).

#include "database_view.h"

#include <algorithm>
#include <cstdio>

#include <imgui.h>

namespace harmony::database {
namespace {

const ImVec4 kGold(1.0f, 0.86f, 0.35f, 1.0f), kLinkColour(0.55f, 0.85f, 1.0f, 1.0f), kLabel(0.72f, 0.72f, 0.72f, 1.0f), kUnsureColour(1.0f, 0.70f, 0.40f, 1.0f);

// The colours of F6 > Loot.
ImVec4 StarColour(int stars, const ImVec4& plain) {
  if (stars >= 5) return {1.00f, 0.82f, 0.22f, 1.0f};
  if (stars == 4) return {0.86f, 0.56f, 1.00f, 1.0f};
  if (stars == 3) return {0.45f, 0.85f, 1.00f, 1.0f};
  return plain;
}

float Em() { return ImGui::GetFontSize(); }

// Wrapped text that the controller can stand on. True: pressed.
bool Line(const char* text, const ImVec4& colour, int id, float indent, const char* mark = nullptr) {
  ImGui::PushID(id);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float width = std::max(Em() * 4.0f, ImGui::GetContentRegionAvail().x - indent);
  const float height = ImGui::CalcTextSize(text, nullptr, false, width).y;
  const bool pressed = ImGui::Selectable("##line", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, height));
  ImDrawList* draw = ImGui::GetWindowDrawList();
  if (mark) draw->AddText(ImVec2(at.x + indent - Em() * 0.9f, at.y), ImGui::GetColorU32(colour), mark);
  draw->AddText(ImGui::GetFont(), Em(), ImVec2(at.x + indent, at.y), ImGui::GetColorU32(colour), text, nullptr, width);
  ImGui::PopID();
  return pressed;
}

// A child window starts at the normal text size; menu_pages draws bigger.
bool Child(const char* name, ImVec2 size) {
  const float scale = ImGui::GetFontSize() / ImGui::GetStyle().FontSizeBase;
  const bool open = ImGui::BeginChild(name, size, ImGuiChildFlags_NavFlattened | ImGuiChildFlags_Borders);
  ImGui::SetWindowFontScale(scale);
  return open;
}

}  // namespace

void Viewer::Open(const std::string& key) { Go(key); }

void Viewer::Draw(const Book& book, const Live& live) {
  if (!next_.empty()) {
    if (next_ != key_ && book.Find(next_)) {
      back_.push_back(key_);
      if (back_.size() > 50u) back_.erase(back_.begin());
      key_ = next_;
      top_ = true;
    }
    next_.clear();
  }
  const bool wide = ImGui::GetContentRegionAvail().x > Em() * 62.0f;
  if (const std::string gone = book.Missing(); !gone.empty()) {
    ImGui::PushStyleColor(ImGuiCol_Text, kUnsureColour);
    ImGui::TextWrapped("Could not be read from your game's files: %s. Pages that need them are missing or incomplete. The log has the folders.", gone.c_str());
    ImGui::PopStyleColor();
  }
  Filters(book, live, wide);
  if (changed_) {
    found_ = book.Search(search_, section_, group_, character_);
    changed_ = false;
  }
  if (wide) {
    if (Child("##sections", ImVec2(Em() * 9.5f, 0.0f))) Sections();
    ImGui::EndChild();
    ImGui::SameLine();
  }
  if (Child("##list", ImVec2(std::clamp(ImGui::GetContentRegionAvail().x * 0.30f, Em() * 11.0f, Em() * 20.0f), 0.0f))) List(book);
  ImGui::EndChild();
  ImGui::SameLine();
  if (Child("##page", ImVec2(0.0f, 0.0f))) PageOf(book, live);
  ImGui::EndChild();
}

void Viewer::Filters(const Book& book, const Live& live, bool wide) {
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  ImGui::SetNextItemWidth(wide ? Em() * 18.0f : std::max(Em() * 8.0f, ImGui::GetContentRegionAvail().x * 0.36f));
  if (ImGui::InputTextWithHint("##search", "Search everything...", search_, sizeof(search_))) {
    changed_ = true;
    if (search_[0] != 0) {
      section_ = -1;  // a search looks everywhere; a section can be picked again after it
      group_.clear();
    }
  }
  ImGui::SameLine(0.0f, gap);
  ImGui::SetNextItemWidth(Em() * 10.0f);
  const auto who = [&](int c) {
    if (c == 0) return std::string("Everybody");
    return std::string(kCharacterNames[static_cast<size_t>(c)]) + (c == live.playing ? " (you)" : "");
  };
  if (ImGui::BeginCombo("##character", who(character_).c_str())) {
    for (int c = 0; c <= (book.has_sorin() ? kCharacters : kCharacters - 1); ++c) {
      if (!ImGui::Selectable(who(c).c_str(), c == character_)) continue;
      character_ = c;
      changed_ = true;
    }
    ImGui::EndCombo();
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show only what this character can use, with this character's drop chances.");
  if (!wide) {
    ImGui::SameLine(0.0f, gap);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##section", section_ < 0 ? "All sections" : kSectionNames[static_cast<size_t>(section_)])) {
      Sections();
      ImGui::EndCombo();
    }
  }
  const std::vector<std::string> groups = section_ < 0 ? std::vector<std::string>{} : book.Groups(section_);
  if (groups.size() < 2u) return;
  if (wide) ImGui::SameLine(0.0f, gap);
  ImGui::SetNextItemWidth(wide ? Em() * 14.0f : -1.0f);
  if (ImGui::BeginCombo("##group", group_.empty() ? "All kinds" : group_.c_str())) {
    if (ImGui::Selectable("All kinds", group_.empty())) {
      group_.clear();
      changed_ = true;
    }
    for (const std::string& g : groups) {
      if (!ImGui::Selectable(g.c_str(), g == group_)) continue;
      group_ = g;
      changed_ = true;
    }
    ImGui::EndCombo();
  }
}

void Viewer::Sections() {
  const auto pick = [&](int section, const char* name) {
    if (!ImGui::Selectable(name, section == section_)) return;
    section_ = section;
    group_.clear();
    changed_ = true;
  };
  for (size_t i = 0; i < kSectionNames.size(); ++i) pick(static_cast<int>(i), kSectionNames[i]);
  ImGui::Separator();
  pick(-1, "All sections");
}

void Viewer::List(const Book&) {
  if (found_.empty()) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Nothing found. Try one word, another section, or Everybody.");
    ImGui::PopTextWrapPos();
    return;
  }
  ImGui::TextDisabled("%d found", static_cast<int>(found_.size()));
  ImGuiListClipper clip;
  clip.Begin(static_cast<int>(found_.size()));
  while (clip.Step()) {
    for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
      const Entry& e = *found_[static_cast<size_t>(i)];
      ImGui::PushID(e.key.c_str());
      ImGui::PushStyleColor(ImGuiCol_Text, StarColour(e.stars, ImGui::GetStyleColorVec4(ImGuiCol_Text)));
      if (ImGui::Selectable(e.name.c_str(), e.key == key_)) {
        Go(e.key);
        focus_ = ImGui::GetIO().NavVisible;
      }
      ImGui::PopStyleColor();
      if (section_ < 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s%s", kSectionNames[static_cast<size_t>(e.section)], e.group.empty() ? "" : ": ", e.group.c_str());
      ImGui::PopID();
    }
  }
}

void Viewer::PageOf(const Book& book, const Live& live) {
  if (top_) {
    ImGui::SetScrollY(0.0f);
    top_ = false;
  }
  const Entry* entry = book.Find(key_);
  if (!entry) return;
  const std::string made_for = key_ + "|" + std::to_string(character_);
  const Item* item = book.ItemOf(key_);
  // The options and the number owned change while a page is open.
  if (made_for != page_for_ || item || key_ == "topic:options") {
    View view;
    view.character = character_;
    view.owned = live.owned;
    view.options = live.options;
    view.counter = live.counter;
    page_ = book.Make(key_, view);
    page_for_ = made_for;
  }
  if (focus_) {
    ImGui::SetKeyboardFocusHere();
    focus_ = false;
  }
  ImGui::BeginDisabled(back_.empty());
  const bool back = ImGui::Button("< Back") || (!ImGui::GetIO().WantTextInput && !back_.empty() &&
                                               (ImGui::IsKeyPressed(ImGuiKey_Backspace, false) || ImGui::IsMouseClicked(ImGuiMouseButton(3))));
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::TextDisabled("%s%s%s", kSectionNames[static_cast<size_t>(entry->section)], entry->group.empty() ? "" : " > ", entry->group.c_str());
  if (item && book.Drops(*item) && live.wished && live.set_wished) {
    const bool wished = live.wished(item->type, item->id);
    const char* text = wished ? "On your wishlist" : "Add to wishlist";
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - ImGui::CalcTextSize("On your wishlist").x - Em() * 2.5f));
    if (ImGui::SmallButton(text)) live.set_wished(item->type, item->id, !wished);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The farm planner in F6 > Loot ranks where to get everything on your wishlist.");
  }
  const float scale = ImGui::GetFontSize() / ImGui::GetStyle().FontSizeBase;
  ImGui::SetWindowFontScale(scale * 1.35f);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextColored(StarColour(entry->stars, kGold), "%s", entry->name.c_str());
  ImGui::PopTextWrapPos();
  ImGui::SetWindowFontScale(scale);
  ImGui::Separator();
  for (size_t i = 0; i < page_.size(); ++i) DrawBlock(book, page_[i], static_cast<int>(i));
  if (back) {
    key_ = back_.back();
    back_.pop_back();
    top_ = true;
  }
}

void Viewer::DrawBlock(const Book& book, const Block& b, int id) {
  const ImVec4 plain = ImGui::GetStyleColorVec4(ImGuiCol_Text);
  switch (b.kind) {
    case Block::Kind::kHead:
      ImGui::Spacing();
      Line(b.text.c_str(), kGold, id, 0.0f);
      break;
    case Block::Kind::kText:
      Line(b.text.c_str(), plain, id, 0.0f);
      break;
    case Block::Kind::kBullet:
      Line(b.text.c_str(), plain, id, Em() * 1.4f, "-");
      break;
    case Block::Kind::kUnsure:
      Line(("Not confirmed: " + b.text).c_str(), kUnsureColour, id, Em() * 1.4f, "?");
      break;
    case Block::Kind::kLink:
      if (Line(b.text.c_str(), StarColour(b.stars, kLinkColour), id, Em() * 1.4f, ">")) Go(b.link);
      break;
    case Block::Kind::kFact: {
      const float left = Em() * 11.0f;
      const ImVec2 at = ImGui::GetCursorScreenPos();
      const bool pressed = Line(b.value.c_str(), plain, id, left);
      ImGui::GetWindowDrawList()->AddText(at, ImGui::GetColorU32(kLabel), b.text.c_str());
      if (b.link.empty()) break;
      if (const Entry* to = book.Find(b.link); to && ImGui::IsItemHovered()) ImGui::SetTooltip("Open: %s", to->name.c_str());
      if (pressed) Go(b.link);
      break;
    }
    case Block::Kind::kTable:
      DrawTable(b, id);
      break;
  }
}

void Viewer::DrawTable(const Block& b, int id) {
  constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_BordersOuterH | ImGuiTableFlags_SizingStretchProp;
  ImGui::PushID(id);
  if (ImGui::BeginTable("##table", static_cast<int>(b.head.size()), kFlags)) {
    for (size_t c = 0; c < b.head.size(); ++c) {
      size_t longest = b.head[c].size();
      for (const auto& row : b.rows) longest = std::max(longest, row[c].text.size());
      ImGui::TableSetupColumn(b.head[c].c_str(), ImGuiTableColumnFlags_WidthStretch, static_cast<float>(std::clamp<size_t>(longest, 5, 60)));
    }
    ImGui::TableHeadersRow();
    for (size_t r = 0; r < b.rows.size(); ++r) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::PushID(static_cast<int>(r));
      // The whole row is one thing to stand on; it leads where its first link leads.
      float height = ImGui::GetTextLineHeight();
      const std::string* link = nullptr;
      for (size_t c = 0; c < b.rows[r].size(); ++c) {
        ImGui::TableSetColumnIndex(static_cast<int>(c));
        const Cell& cell = b.rows[r][c];
        height = std::max(height, ImGui::CalcTextSize(cell.text.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y);
        if (!link && !cell.link.empty()) link = &cell.link;
      }
      ImGui::TableSetColumnIndex(0);
      const ImVec2 at = ImGui::GetCursorPos();
      if (ImGui::Selectable("##row", false, ImGuiSelectableFlags_SpanAllColumns, ImVec2(0.0f, height)) && link) Go(*link);
      ImGui::SetCursorPos(at);
      for (size_t c = 0; c < b.rows[r].size(); ++c) {
        ImGui::TableSetColumnIndex(static_cast<int>(c));
        const Cell& cell = b.rows[r][c];
        const ImVec4 plain = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        ImGui::PushStyleColor(ImGuiCol_Text, StarColour(cell.stars, cell.link.empty() ? plain : kLinkColour));
        ImGui::TextWrapped("%s", cell.text.c_str());
        ImGui::PopStyleColor();
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  ImGui::PopID();
}

}  // namespace harmony::database
