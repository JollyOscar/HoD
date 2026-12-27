// See database_view.h.

#include "database_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <imgui.h>

namespace harmony::database {
namespace {

using book::Box;
using book::Canvas;
using book::Face;
using book::kFaint;
using book::kInk;
using book::kPale;
using book::kRed;

constexpr float kBody = 22.0f, kBodyLine = 22.5f, kSmall = 19.0f, kSmallLine = 19.0f, kColumn = book::kLeftText.w;
constexpr float kFactLabel = 142.0f;
constexpr ImU32 kUnsureInk = IM_COL32(140, 58, 0, 255), kLinkInk = IM_COL32(28, 58, 128, 255);

// The colours of F6 > Loot, as ink.
ImU32 StarInk(int stars, ImU32 plain) {
  if (stars >= 5) return IM_COL32(128, 66, 0, 255);
  if (stars == 4) return IM_COL32(112, 32, 138, 255);
  if (stars == 3) return IM_COL32(20, 78, 140, 255);
  return plain;
}

// The game's sheet of an item's icon.
const char* SheetOf(const Item& x) {
  return x.type == kWeapon ? "icon00_weapon" : x.type == kArmour ? "icon00_armor" : x.type == kConsumable ? "icon00_item" : "icon00_sub";
}
std::string Two(int n) {
  char b[16];
  std::snprintf(b, sizeof(b), "%02d", n);
  return b;
}
std::string EnemyPicture(int id) {
  // Dracula's second and third form are not in the game's compendium: how they stand in the fight.
  if (id == 53) return "boss/X1DR01/P_X1DR01.OPD#5|boss/X1DR01/C_X1DRA.COL";
  if (id == 54) return "boss/DRA3/P_DRA3.OPD#0|boss/DRA3/C_DRA3.COL";
  // Fuma's chapter has its pictures under numbers of their own.
  char b[48];
  std::snprintf(b, sizeof(b), "enemy/dictionary/enemy_%03d.dds", id >= 109 ? id + 7 : id);
  return b;
}

void Plate(Canvas& c, const Item& x, float left, float top, float size) {
  c.Fill({left, top, size, size}, IM_COL32(52, 12, 8, 255));
  const float in = size * 0.09f;
  c.Icon(SheetOf(x), x.icon, left + in, top + in, size - 2.0f * in);
  constexpr ImU32 kGilt = IM_COL32(150, 112, 52, 255);
  c.Line(left, top, left + size, top, 1.4f, kGilt), c.Line(left, top + size, left + size, top + size, 1.4f, kGilt);
  c.Line(left, top, left, top + size, 1.4f, kGilt), c.Line(left + size, top, left + size, top + size, 1.4f, kGilt);
}

// The picture that stands for a page, small. Its place is a little wider than high.
void Small(const Book& book, const std::string& page, Canvas& c, float left, float top, float size) {
  const std::string key = book.PictureOf(page);
  if (const Item* item = book.ItemOf(key)) {
    Plate(c, *item, left, top, size);
    return;
  }
  if (key.rfind("button:", 0) == 0) {
    c.Button(key.back(), left + size * 0.05f, top + size * 0.05f, size * 0.9f);
    return;
  }
  const std::string path = PictureFile(book, key);
  if (path.empty()) return;
  const book::Texture* soon = c.art().Soon(path, key[0] == 'e');
  if (!soon || !*soon) return;  // comes in a moment: its place stays free
  const book::Texture& t = *soon;
  const float w = t.x1 - t.x0, h = t.y1 - t.y0, zoom = std::min((size + 4.0f) / w, size / h);
  c.Image(t, {left + (size - w * zoom) * 0.5f, top + (size - h * zoom) * 0.5f, w * zoom, h * zoom}, {t.x0, t.y0, w, h});
}

}  // namespace

std::string PictureFile(const Book& book, const std::string& key) {
  if (key.rfind("char:", 0) == 0) return "menu/g_face" + Two(std::atoi(key.c_str() + 5) - 1) + ".dds";
  const Enemy* enemy = key.rfind("enemy:", 0) == 0 ? book.data().FindEnemy(key.substr(6)) : nullptr;
  return enemy ? EnemyPicture(enemy->id) : std::string();
}

struct Viewer::Input {
  bool up = false, down = false, left = false, right = false, a = false, b = false, x = false, y = false, l = false, r = false;
  bool page_up = false, page_down = false, click = false, moved = false;
  int wheel = 0;
  ImVec2 mouse;
};

void Viewer::Open(const std::string& key) {
  next_ = key;
}

void Viewer::Go(const std::string& key) {
  if (key.empty() || key == key_) return;
  back_.push_back({key_, spread_, picked_});
  if (back_.size() > 50u) back_.erase(back_.begin());
  key_ = key;
  spread_ = 0;
  picked_ = -1;
}

bool Viewer::Clicked(const Canvas&, const Box& at, const Input& in) const { return in.click && at.Has(in.mouse); }

bool Viewer::Draw(const Book& book, const Live& live, book::Art& art) {
  Input in;
  const bool busy = ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
  art.NextFrame();
  Canvas c(art, ImGui::GetWindowDrawList(), ImGui::GetIO().DisplaySize);
  if (!busy && !was_busy_) {
    const auto key = [](std::initializer_list<ImGuiKey> keys, bool repeat) {
      return std::any_of(keys.begin(), keys.end(), [&](ImGuiKey k) { return ImGui::IsKeyPressed(k, repeat); });
    };
    in.up = key({ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow}, true);
    in.down = key({ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow}, true);
    in.left = key({ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow}, true);
    in.right = key({ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow}, true);
    in.a = key({ImGuiKey_GamepadFaceDown, ImGuiKey_Enter}, false);
    in.b = key({ImGuiKey_GamepadFaceRight, ImGuiKey_Escape, ImGuiKey_Backspace}, false) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    in.x = key({ImGuiKey_GamepadFaceLeft, ImGuiKey_X, ImGuiKey_Slash}, false);
    in.y = key({ImGuiKey_GamepadFaceUp, ImGuiKey_Y}, false);
    in.l = key({ImGuiKey_GamepadL1, ImGuiKey_Q}, true);
    in.r = key({ImGuiKey_GamepadR1, ImGuiKey_E}, true);
    in.page_up = key({ImGuiKey_PageUp}, true);
    in.page_down = key({ImGuiKey_PageDown}, true);
  }
  in.click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
  in.moved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
  in.wheel = static_cast<int>(ImGui::GetIO().MouseWheel);
  in.mouse = c.Mouse();
  was_busy_ = busy;

  if (!next_.empty()) {
    if (const Entry* e = book.Find(next_)) {
      key_ = next_;
      section_ = static_cast<int>(e->section);
      search_[0] = 0;
      changed_ = true;
      open_ = true;
      spread_ = 0;
      picked_ = -1;
    }
    next_.clear();
  }
  if (changed_) {
    found_ = book.Search(search_, search_[0] != 0 ? -1 : section_, "", character_);
    changed_ = false;
    const auto at = std::find_if(found_.begin(), found_.end(), [&](const Entry* e) { return e->key == key_; });
    row_ = at == found_.end() ? 0 : static_cast<int>(at - found_.begin());
    if (!open_ && !found_.empty()) key_ = found_[static_cast<size_t>(row_)]->key, spread_ = 0, picked_ = -1;
  }

  c.Book();
  Make(book, live, c);
  bool leave = false;
  const bool was_open = open_;
  if (open_) {
    Entry_(book, live, c, in);
  } else {
    if (in.b && (section_ != 0 || search_[0] != 0)) {  // back to the contents
      key_ = "section:" + std::to_string(std::max(section_, 1));
      section_ = 0;
      search_[0] = 0;
      typing_ = false;
      changed_ = true;
      first_ = 0;
      in.b = false;
    } else if (in.b) {
      leave = true;
    }
    List(book, live, c, in);
  }
  if (const std::string gone = book.Missing(); !gone.empty()) {
    c.Fitted(Face::kSmall, kSmall, 124.0f, 20.0f, 1036.0f, "Could not be read from your game's files: " + gone + ". Pages that need them are missing or incomplete.", kRed);
  }
  if (was_open != open_) made_for_.clear();
  c.Finish();
  return leave;
}

// ---- The list

void Viewer::Step(int by) {
  if (found_.empty()) return;
  row_ = std::clamp(row_ + by, 0, static_cast<int>(found_.size()) - 1);
  const std::string& key = found_[static_cast<size_t>(row_)]->key;
  if (key != key_) key_ = key, spread_ = 0, picked_ = -1;
}

void Viewer::Prompt(Canvas& c, float& x, float y, char button, const char* text) {
  x += c.Button(button, x, y, 24.0f) + 5.0f;
  x += c.Text(Face::kText, 23.0f, x, y - 1.0f, text) + 20.0f;
}

void Viewer::List(const Book& book, const Live& live, Canvas& c, const Input& in) {
  constexpr Box kPage = book::kLeftText;
  constexpr float kRow = 25.0f, kListTop = 156.0f;
  constexpr int kShown = 18;
  constexpr int kSections = static_cast<int>(Section::kCount);

  // The scroll with the section's name.
  if (const book::Texture& art = c.art().Get("menu/screen_L0.dds")) c.Image(art, {book::kLeftPage.x + 6.0f, 22.0f, 540.0f, 100.0f}, {0.0f, 0.0f, 704.0f, 130.0f});
  const bool searching = search_[0] != 0 || typing_;
  const Box kLeftArrow{kPage.x + 20.0f, 58.0f, 34.0f, 28.0f}, kRightArrow{kPage.x + kPage.w - 64.0f, 58.0f, 34.0f, 28.0f}, kName{kPage.x + 60.0f, 52.0f, kPage.w - 130.0f, 40.0f};
  int turn = (in.r || Clicked(c, kRightArrow, in) ? 1 : 0) - (in.l || Clicked(c, kLeftArrow, in) ? 1 : 0);
  if (turn != 0) {
    section_ = (std::max(section_, 0) + turn + kSections) % kSections;
    search_[0] = 0;
    typing_ = false;
    changed_ = true;
    row_ = first_ = 0;
    key_.clear();
  }
  c.Button('L', kLeftArrow.x, 62.0f, 20.0f);
  c.Button('R', kRightArrow.x, 62.0f, 20.0f);
  if (!searching) c.Fitted(Face::kTitle, 36.0f, kName.x, 54.0f, kName.w, kSectionNames[static_cast<size_t>(std::max(section_, 0))], kInk, 0.5f);

  // Search: a real text box, so that the on-screen keyboard works on it.
  if (in.x || Clicked(c, kName, in)) typing_ = type_now_ = true;
  if (typing_ || search_[0] != 0) {
    const float k = std::min(ImGui::GetIO().DisplaySize.x / book::kWide, ImGui::GetIO().DisplaySize.y / book::kHigh);
    const float left = (ImGui::GetIO().DisplaySize.x - book::kWide * k) * 0.5f, top = (ImGui::GetIO().DisplaySize.y - book::kHigh * k) * 0.5f;
    c.Finish();  // the box is not part of the bent page
    ImGui::SetCursorScreenPos({left + (kName.x + 8.0f) * k, top + 58.0f * k});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(60, 34, 16, 40));
    ImGui::PushStyleColor(ImGuiCol_Text, kInk);
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, kInk);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, kPale);
    ImGui::PushFont(nullptr, 20.0f * k);
    ImGui::SetNextItemWidth((kName.w - 16.0f) * k);
    if (type_now_) ImGui::SetKeyboardFocusHere();
    type_now_ = false;
    if (ImGui::InputTextWithHint("##search", "Search everything...", search_, sizeof(search_))) {
      changed_ = true;
      row_ = first_ = 0;
      key_.clear();
    }
    if (ImGui::IsItemDeactivated()) typing_ = false;
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    c.Skip();
  }

  // For whom.
  const Box kWho{kPage.x + 10.0f, 122.0f, kPage.w - 20.0f, 24.0f};
  if (in.y || Clicked(c, kWho, in)) {
    character_ = (character_ + 1) % ((book.has_sorin() ? kCharacters : kCharacters - 1) + 1);
    changed_ = true;
  }
  float x = kWho.x;
  x += c.Button('Y', x, kWho.y, 21.0f) + 6.0f;
  const std::string who = character_ == 0 ? "For everybody" : std::string("For ") + kCharacterNames[static_cast<size_t>(character_)] + (character_ == live.playing ? " (you)" : "");
  c.Text(Face::kText, 21.0f, x, kWho.y, who);
  c.Text(Face::kSmall, kSmall, kWho.x + kWho.w, kWho.y + 2.0f, std::to_string(found_.size()) + (section_ == 0 && !searching ? " sections" : " pages"), kPale, 1.0f);

  bool enter = false;
  const Box kFrame{kPage.x - 4.0f, kListTop - 6.0f, kPage.w + 6.0f, kRow * kShown + 13.0f};
  c.Frame(kFrame);
  const int count = static_cast<int>(found_.size());
  if (count == 0) {
    c.Text(Face::kText, kBody, kPage.x + 24.0f, kListTop + 10.0f, "Nothing found. Try one word, or everybody.");
  } else {
    if (in.up) Step(-1);
    if (in.down) Step(1);
    if (in.page_up || in.wheel > 0) Step(in.page_up ? -kShown : -3);
    if (in.page_down || in.wheel < 0) Step(in.page_down ? kShown : 3);
    if (in.left || in.right) {  // to the next kind
      const auto kind = [&](int i) { return found_[static_cast<size_t>(i)]->group; };
      int to = row_;
      const int by = in.right ? 1 : -1;
      if (by < 0 && to > 0) --to;
      while (to + by >= 0 && to + by < count && kind(to + by) == kind(to)) to += by;
      if (by > 0 && to + 1 < count) ++to;
      Step(to - row_);
      if (by > 0) first_ = row_;
    }
    first_ = std::clamp(first_, std::max(0, row_ - kShown + 1), row_);
    first_ = std::clamp(first_, 0, std::max(0, count - kShown));
    for (int i = first_; i < std::min(count, first_ + kShown); ++i) {
      const Entry& e = *found_[static_cast<size_t>(i)];
      const float y = kListTop + static_cast<float>(i - first_) * kRow;
      const Box at{kPage.x + 6.0f, y, kPage.w - 40.0f, kRow};
      if (Clicked(c, at, in)) {
        if (i == row_) enter = true;
        Step(i - row_);
      }
      const bool picked = i == row_;
      Small(book, e.key, c, kPage.x + 45.0f, y + 1.0f, 23.0f);
      const float left = kPage.x + 76.0f;
      const float right = kPage.x + kPage.w - 40.0f;
      // The first row of a kind says which.
      const bool first_of_kind = !e.group.empty() && (i == first_ || found_[static_cast<size_t>(i - 1)]->group != e.group);
      const float kind = first_of_kind ? std::min(c.Width(Face::kSmall, 17.0f, e.group), 120.0f) : 0.0f;
      c.Fitted(Face::kTitle, 21.0f, left, y + 1.0f, right - left - (kind > 0.0f ? kind + 10.0f : 0.0f), e.name, picked ? kRed : StarInk(e.stars, kInk));
      if (kind > 0.0f) c.Fitted(Face::kSmall, 17.0f, right - kind, y + 4.0f, kind + 1.0f, e.group, kPale);
      if (picked) c.Pen(kPage.x + 42.0f, y + kRow * 0.5f);
    }
    if (count > kShown) {
      const Box bar{kPage.x + kPage.w - 24.0f, kListTop + 4.0f, 8.0f, kRow * kShown - 8.0f};
      c.Bar(bar, static_cast<float>(first_) / static_cast<float>(count), static_cast<float>(first_ + kShown) / static_cast<float>(count));
    }
  }
  float px = kPage.x + 4.0f;
  constexpr float kPromptY = 632.0f;
  if (typing_) {
    c.Fitted(Face::kText, 21.0f, px, kPromptY, kPage.w - 8.0f, "Type, then Enter. Controller: press any button for a keyboard.", kPale);
    if (live.typing) live.typing();
  } else {
    if (Clicked(c, {px, kPromptY, 90.0f, 26.0f}, in) || in.a) enter = true;
    Prompt(c, px, kPromptY, 'A', "Open");
    if (Clicked(c, {px, kPromptY, 95.0f, 26.0f}, in)) typing_ = type_now_ = true;
    Prompt(c, px, kPromptY, 'X', "Search");
    if (section_ != 0) Prompt(c, px, kPromptY, '+', "Kind");
    Prompt(c, px, kPromptY, 'B', section_ != 0 || search_[0] != 0 ? "Contents" : "Close");
  }
  if (enter && !found_.empty()) {
    if (const Entry& e = *found_[static_cast<size_t>(row_)]; e.section == Section::kContents) {
      section_ = std::atoi(e.key.c_str() + e.key.find(':') + 1);
      changed_ = true;
      row_ = first_ = 0;
      key_.clear();
    } else {
      open_ = true;
    }
  }
  if (open_) {
    back_.clear();
    spread_ = 0;
    picked_ = -1;
  } else {
    Input none;
    none.mouse = {-1.0f, -1.0f};
    Column(c, 0, book::kRightText, none);
    if (columns_.size() > 1u) c.Text(Face::kSmall, kSmall, book::kRightText.x + book::kRightText.w, kPromptY + 3.0f, std::to_string(columns_.size()) + " pages in all", kPale, 1.0f);
  }
}

// ---- An open entry

void Viewer::Entry_(const Book& book, const Live& live, Canvas& c, const Input& in) {
  const int spreads = std::max(1, (static_cast<int>(columns_.size()) + 1) / 2);
  spread_ = std::clamp(spread_, 0, spreads - 1);
  const auto range = [&] {
    const size_t l = static_cast<size_t>(spread_) * 2u, r = std::min(l + 1u, columns_.size() - 1u);
    return std::pair<size_t, size_t>(columns_.empty() ? 0u : columns_[l].from, columns_.empty() ? 0u : columns_[r].to);
  };
  const auto next = [&](int from, int by) {  // the next row in view that leads somewhere, or -1
    const auto [lo, hi] = range();
    for (int i = from; i >= static_cast<int>(lo) && i < static_cast<int>(hi); i += by) {
      if (!rows_[static_cast<size_t>(i)].link.empty()) return i;
    }
    return -1;
  };
  const auto flip = [&](int by, bool from_end) {
    const int to = std::clamp(spread_ + by, 0, spreads - 1);
    if (to == spread_) return;
    spread_ = to;
    picked_ = from_end ? next(static_cast<int>(range().second) - 1, -1) : next(static_cast<int>(range().first), 1);
  };
  if (picked_ < 0) picked_ = next(static_cast<int>(range().first), 1);
  if (in.down) {
    const int to = next(picked_ < 0 ? static_cast<int>(range().first) : picked_ + 1, 1);
    if (to >= 0) picked_ = to;
    else flip(1, false);
  }
  if (in.up) {
    const int to = picked_ < 0 ? -1 : next(picked_ - 1, -1);
    if (to >= 0) picked_ = to;
    else flip(-1, true);
  }
  const float kEdgeY = 632.0f;
  const Box kPrev{book::kRightText.x + 230.0f, kEdgeY, 60.0f, 26.0f}, kNext{book::kRightText.x + 410.0f, kEdgeY, 60.0f, 26.0f};
  if (in.right || in.page_down || in.wheel < 0 || Clicked(c, kNext, in)) flip(1, false);
  if (in.left || in.page_up || in.wheel > 0 || Clicked(c, kPrev, in)) flip(-1, false);

  const size_t left = static_cast<size_t>(spread_) * 2u;
  // Behind the text, as on the game's equipment pages.
  if (spread_ == 0 && key_.rfind("char:", 0) == 0) c.Image(c.art().Get("menu/ui_chara" + Two(std::atoi(key_.c_str() + 5) - 1) + ".dds"), book::kRightPage, {}, IM_COL32(255, 255, 255, 170));
  Column(c, left, book::kLeftText, in);
  Column(c, left + 1u, book::kRightText, in);
  float x = book::kLeftText.x + 4.0f;
  const bool on_link = picked_ >= 0;
  if (on_link) Prompt(c, x, kEdgeY, 'A', "Go there");
  const bool back = in.b || Clicked(c, {x, kEdgeY, 90.0f, 26.0f}, in);
  Prompt(c, x, kEdgeY, 'B', "Back");
  if (back_.empty() && found_.size() > 1u) {
    x += c.Button('L', x, kEdgeY + 2.0f, 20.0f) + 4.0f;
    Prompt(c, x, kEdgeY, 'R', "Next entry");
  }
  const Item* item = book.ItemOf(key_);
  if (item && book.Drops(*item) && live.wished && live.set_wished) {
    float wx = book::kRightText.x + 4.0f;
    const bool wished = live.wished(item->type, item->id);
    if (in.x || Clicked(c, {wx, kEdgeY, 200.0f, 26.0f}, in)) live.set_wished(item->type, item->id, !wished);
    Prompt(c, wx, kEdgeY, 'X', wished ? "On your wishlist" : "Add to wishlist");
  }
  if (spreads > 1) {
    const float middle = (kPrev.x + kNext.x + kNext.w) * 0.5f;
    c.Text(Face::kText, 22.0f, middle, kEdgeY, "Page " + std::to_string(spread_ + 1) + " of " + std::to_string(spreads), kInk, 0.5f);
    if (spread_ > 0) c.Text(Face::kTitle, 26.0f, kPrev.x + 20.0f, kEdgeY - 3.0f, "<");
    if (spread_ + 1 < spreads) c.Text(Face::kTitle, 26.0f, kNext.x + 24.0f, kEdgeY - 3.0f, ">");
  }
  if ((in.l || in.r) && back_.empty()) {
    Step(in.r ? 1 : -1);
  } else if (back) {
    if (back_.empty()) {
      open_ = false;
      changed_ = true;
    } else {
      key_ = back_.back().key;
      spread_ = back_.back().spread;
      picked_ = back_.back().picked;
      back_.pop_back();
    }
  } else if (in.a && picked_ >= 0) {
    Go(std::string(rows_[static_cast<size_t>(picked_)].link));
  }
}

void Viewer::Column(Canvas& c, size_t column, const Box& at, const Input& in) {
  if (column >= columns_.size()) return;
  float y = at.y;
  if (const int head = columns_[column].head; head >= 0) {
    const Row& r = rows_[static_cast<size_t>(head)];
    r.draw(c, at.x, y, false);
    y += r.h;
  }
  for (size_t i = columns_[column].from; i < columns_[column].to; ++i) {
    const Row& r = rows_[i];
    if (!r.link.empty() && Box{at.x, y, at.w, r.h}.Has(in.mouse)) {
      if (in.moved) picked_ = static_cast<int>(i);
      if (in.click) {
        Go(std::string(r.link));
        return;
      }
    }
    const bool picked = open_ && static_cast<int>(i) == picked_;
    r.draw(c, at.x, y, picked);
    if (picked) c.Pen(at.x - 2.0f, y + std::min(r.h, kBodyLine) * 0.5f);
    y += r.h;
  }
}

// ---- What is on the pages

void Viewer::Add(float h, std::function<void(Canvas&, float, float, bool)> draw, std::string link, bool keep) {
  rows_.push_back({h, std::move(link), keep, -1, false, std::move(draw)});
}

void Viewer::Make(const Book& book, const Live& live, Canvas& c) {
  const Entry* entry = book.Find(key_);
  if (!entry) {
    rows_.clear();
    columns_.clear();
    made_for_.clear();
    return;
  }
  const Item* item = book.ItemOf(key_);
  // The number owned and the options change while a page is open.
  std::string made_for = key_ + "|" + std::to_string(character_) + "|" + (item && live.owned ? std::to_string(live.owned(item->gid())) : "");
  if (key_ == "topic:options") {
    for (const auto& [name, value] : live.options) made_for += "|" + value;
  }
  if (made_for == made_for_) return;
  made_for_ = made_for;
  View view;
  view.character = character_;
  view.owned = live.owned;
  view.options = live.options;
  view.counter = live.counter;
  rows_.clear();
  Header(book, *entry, c);
  for (const Block& b : book.Make(key_, view)) {
    if (Shown(*entry, b)) BlockRows(book, b, c);
  }
  Flow();
}

// Not what the top of the page shows already.
bool Viewer::Shown(const Entry& entry, const Block& b) {
  if (b.kind != Block::Kind::kFact) return true;
  if (entry.key.rfind("item:", 0) == 0) return b.text != "Kind" && b.text != "Rarity";
  if (entry.key.rfind("char:", 0) == 0) return b.text != "Health and magic" && b.text != "Stats";
  return true;
}

float Viewer::High(size_t from, size_t to, int head) const {
  float h = head >= 0 ? rows_[static_cast<size_t>(head)].h : 0.0f;
  for (size_t i = from; i < to; ++i) h += rows_[i].h;
  return h;
}

// Fills one page after the other.
void Viewer::Flow() {
  columns_.clear();
  constexpr float kHigh = book::kLeftText.h - 26.0f;
  size_t from = 0;
  while (from < rows_.size()) {
    const int head = rows_[from].head;
    float used = head >= 0 ? rows_[static_cast<size_t>(head)].h : 0.0f;
    size_t to = from;
    while (to < rows_.size() && used + rows_[to].h <= kHigh) used += rows_[to++].h;
    if (to == from) ++to;  // higher than a page: on a page of its own
    if (to < rows_.size()) {
      size_t cut = to;
      while (cut > from + 1 && rows_[cut - 1].keep) --cut;
      if (cut > from + 1) to = cut;
    }
    columns_.push_back({from, to, head});
    from = to;
  }
  // Two last pages side by side, the right one nearly empty: let a whole part begin there instead.
  if (columns_.empty() || columns_.size() % 2u != 0u) return;
  Leaf &l = columns_[columns_.size() - 2u], &r = columns_.back();
  float best = High(r.from, r.to, r.head);
  if (best > kHigh * 0.45f) return;
  size_t cut = 0;
  for (size_t i = l.from + 1u; i < l.to; ++i) {
    if (!rows_[i].part) continue;
    const float right = High(i, r.to, -1), lower = std::min(High(l.from, i, l.head), right);
    if (right <= kHigh && lower > best) best = lower, cut = i;
  }
  if (cut != 0u) l.to = r.from = cut, r.head = -1;
}

void Viewer::Header(const Book& book, const Entry& entry, Canvas& c) {
  const Item* item = book.ItemOf(entry.key);
  const int character = entry.key.rfind("char:", 0) == 0 ? std::atoi(entry.key.c_str() + 5) : 0;
  const int chapter = entry.key.rfind("chapter:", 0) == 0 ? std::atoi(entry.key.c_str() + 8) : 0;
  const Enemy* enemy = entry.key.rfind("enemy:", 0) == 0 ? book.data().FindEnemy(entry.key.substr(6)) : nullptr;
  if (chapter != 0) enemy = book.data().FindEnemy(kChapterInfo[static_cast<size_t>(chapter)].boss);
  const std::string name = entry.name, kind = entry.group;
  const int stars = entry.stars;
  if (item) {
    const Item x = *item;
    const std::string own = book.PictureOf(entry.key), other = own != entry.key ? own : std::string();
    Add(96.0f, [&book, x, name, kind, stars, other](Canvas& k, float left, float y, bool) {
      if (other.empty()) {
        Plate(k, x, left + 2.0f, y + 2.0f, 80.0f);
      } else {  // a soul: whose it is, and the game's icon of all souls in the corner
        k.Fill({left + 2.0f, y + 2.0f, 80.0f, 80.0f}, IM_COL32(60, 30, 12, 34));
        Small(book, other, k, left + 6.0f, y + 6.0f, 72.0f);
        k.Frame({left + 2.0f, y + 2.0f, 80.0f, 80.0f});
        Plate(k, x, left + 60.0f, y + 60.0f, 24.0f);
      }
      k.Fitted(Face::kTitle, 38.0f, left + 98.0f, y - 2.0f, kColumn - 100.0f, name);
      for (int i = 0; i < stars; ++i) k.Star(left + 107.0f + static_cast<float>(i) * 21.0f, y + 51.0f, 9.5f, StarInk(stars, kPale));
      k.Text(Face::kText, 21.0f, left + 98.0f, y + 62.0f, kind, kPale);
    }, {}, true);
    return;
  }
  const std::string key = entry.key;
  const bool large = enemy || character != 0 || key.rfind("crush:", 0) == 0;  // its pictures come below
  Add(50.0f, [&book, name, key, large](Canvas& k, float left, float y, bool) {
    if (!large) Small(book, key, k, left + 2.0f, y, 40.0f);
    const float in = large ? 0.0f : 54.0f;
    k.Fitted(Face::kTitle, 40.0f, left + in, y, kColumn - in, name);
  }, {}, true);
  if (key.rfind("crush:", 0) == 0) {
    // Who does it with whom.
    const Crush crush = book.data().crushes[static_cast<size_t>(std::atoi(key.c_str() + 6))];
    const uint32_t shown = crush.first != 0u ? crush.first : kEveryone;
    const float high = crush.first != 0u ? 62.0f : 124.0f;
    Add(high + 8.0f, [&book, crush, shown](Canvas& k, float left, float y, bool) {
      float x = left + 4.0f, down = y;
      const auto faces = [&](uint32_t who) {
        for (int c = 1; c <= kCharacters; ++c) {
          if ((who & Bit(c)) == 0u) continue;
          if (x + 56.0f > left + kColumn) x = left + 4.0f, down += 62.0f;
          Small(book, "char:" + std::to_string(c), k, x, down, 52.0f);
          x += 60.0f;
        }
      };
      faces(shown);
      if (crush.first == 0u) return;
      k.Text(Face::kTitle, 40.0f, x + 2.0f, down + 6.0f, "+", kPale);
      x += 30.0f;
      faces(crush.second);
    }, {}, true);
    return;
  }
  if (enemy) {
    const std::string path = EnemyPicture(enemy->id);
    if (path.empty() || !c.art().Get(path, true)) return;
    Add(214.0f, [path](Canvas& k, float left, float y, bool) {
      const book::Texture& t = k.art().Get(path, true);
      constexpr float kW = 400.0f, kH = 200.0f;
      const float x = left + (kColumn - kW) * 0.5f, w = t.x1 - t.x0, h = t.y1 - t.y0;
      const float zoom = std::min({1.25f, (kW - 24.0f) / w, (kH - 20.0f) / h});
      k.Fill({x, y, kW, kH}, IM_COL32(60, 30, 12, 34));
      // One that the edge of the game's picture cuts off goes on behind the frame.
      const float side = path.find('#') == std::string::npos && t.x1 >= t.w - 8.0f ? kW - w * zoom - 3.0f : (kW - w * zoom) * 0.5f;
      k.Image(t, {x + side, y + (kH - h * zoom) * 0.5f, w * zoom, h * zoom}, {t.x0, t.y0, w, h});
      k.Frame({x, y, kW, kH});
    }, {}, true);
  } else if (character != 0) {
    const std::string path = "menu/ui_face" + Two(character - 1) + ".dds";
    const Character who = book.data().characters[static_cast<size_t>(character)];
    Add(224.0f, [path, who](Canvas& k, float left, float y, bool) {
      k.Image(k.art().Get(path), {left, y, 280.0f, 210.0f});
      const auto line = [&](int i, const char* label, int v) {
        const float at = y + 4.0f + static_cast<float>(i) * 28.0f;
        k.Text(Face::kTitle, 25.0f, left + 312.0f, at, label);
        k.Text(Face::kTitle, 25.0f, left + kColumn - 8.0f, at, std::to_string(v), kInk, 1.0f);
      };
      line(0, "HP", who.hp), line(1, "MP", who.mp);
      for (int i = 0; i < 5; ++i) line(2 + i, kStatNames[static_cast<size_t>(i)], who.stats[static_cast<size_t>(i)]);
    }, {}, true);
  } else {
    Add(12.0f, [](Canvas& k, float left, float y, bool) {
      k.Line(left, y, left + kColumn, y, 2.4f);
      k.Line(left, y + 4.0f, left + kColumn, y + 4.0f, 1.0f);
    }, {}, true);
  }
}

void Viewer::Paragraph(Canvas& c, const std::string& text, ImU32 colour, float indent, const char* mark) {
  const std::vector<std::string> lines = c.Wrap(Face::kText, kBody, kColumn - indent, text);
  for (size_t i = 0; i < lines.size(); ++i) {
    const std::string line = lines[i], sign = mark && i == 0 ? mark : "";
    const bool last = i + 1 == lines.size();
    Add(kBodyLine + (last ? 5.0f : 0.0f), [line, sign, colour, indent](Canvas& k, float x, float y, bool) {
      if (sign == "-") k.Star(x + 8.0f, y + 12.0f, 4.5f, colour);
      else if (!sign.empty()) k.Text(Face::kText, kBody, x + 2.0f, y, sign, colour);
      k.Text(Face::kText, kBody, x + indent, y, line, colour);
    }, {}, i == 0 && !last);  // no line alone at the bottom of a page
  }
}

void Viewer::BlockRows(const Book& book, const Block& b, Canvas& c) {
  switch (b.kind) {
    case Block::Kind::kHead: {
      const std::string text = b.text;
      if (!rows_.empty()) Add(8.0f, [](Canvas&, float, float, bool) {});
      Add(34.0f, [text](Canvas& k, float x, float y, bool) {
        k.Fitted(Face::kTitle, 28.0f, x, y - 1.0f, kColumn, text);
        k.Line(x, y + 29.0f, x + kColumn, y + 29.0f, 1.0f, kFaint);
      }, {}, true);
      rows_.back().part = true;
      break;
    }
    case Block::Kind::kText:
      Paragraph(c, b.text, kInk, 0.0f, nullptr);
      break;
    case Block::Kind::kBullet:
      Paragraph(c, b.text, kInk, 20.0f, "-");
      break;
    case Block::Kind::kUnsure:
      Paragraph(c, "Not confirmed: " + b.text, kUnsureInk, 20.0f, "?");
      break;
    case Block::Kind::kLink: {
      const std::string text = b.text;
      const std::string key = b.link;
      const int stars = b.stars;
      Add(26.0f, [&book, text, key, stars](Canvas& k, float x, float y, bool picked) {
        Small(book, key, k, x + 6.0f, y + 1.0f, 22.0f);
        k.Fitted(Face::kText, kBody, x + 36.0f, y + 1.0f, kColumn - 40.0f, text, picked ? kRed : StarInk(stars, kLinkInk));
      }, b.link);
      break;
    }
    case Block::Kind::kFact: {
      const std::vector<std::string> lines = c.Wrap(Face::kText, kBody, kColumn - kFactLabel, b.value);
      const std::vector<std::string> labels = c.Wrap(Face::kText, kBody, kFactLabel - 8.0f, b.text);
      const size_t n = std::max(lines.size(), labels.size());
      for (size_t i = 0; i < n; ++i) {
        const std::string value = i < lines.size() ? lines[i] : "", label = i < labels.size() ? labels[i] : "";
        const bool leads = !b.link.empty() && book.Find(b.link);
        Add(kBodyLine + (i + 1 == n ? 4.0f : 0.0f), [value, label](Canvas& k, float x, float y, bool picked) {
          k.Text(Face::kText, kBody, x, y, label, picked ? kRed : kPale);
          k.Text(Face::kText, kBody, x + kFactLabel, y, value);
        }, i == 0 && leads ? b.link : std::string(), i + 1 < n);
      }
      break;
    }
    case Block::Kind::kTable:
      TableRows(book, b, c);
      break;
  }
}

void Viewer::TableRows(const Book& book, const Block& b, Canvas& c) {
  const size_t n = b.head.size();
  if (n == 0) return;
  // Items and enemies with their picture in front.
  const auto pictured = [&](const std::string& key) { return book.ItemOf(key) || key.rfind("enemy:", 0) == 0; };
  const float picture = std::any_of(b.rows.begin(), b.rows.end(), [&](const std::vector<Cell>& row) { return pictured(row[0].link); }) ? 25.0f : 0.0f;
  // Columns as wide as they need, then what is left (or missing) shared out.
  std::vector<float> need(n), least(n);
  constexpr float kGap = 10.0f;
  for (size_t i = 0; i < n; ++i) {
    const auto measure = [&](Face face, const std::string& text) {
      need[i] = std::max(need[i], c.Width(face, kSmall, text) + kGap);
      for (size_t at = 0; at < text.size();) {
        const size_t to = std::min(text.find(' ', at), text.size());
        least[i] = std::max(least[i], c.Width(face, kSmall, std::string_view(text).substr(at, to - at)) + kGap);
        at = to + 1;
      }
    };
    measure(Face::kText, b.head[i]);
    for (const auto& row : b.rows) measure(Face::kText, row[i].text);
    if (i == 0) need[i] += picture, least[i] += picture;
  }
  float needs = 0.0f, leasts = 0.0f;
  for (size_t i = 0; i < n; ++i) needs += need[i], leasts += least[i];
  std::vector<float> left(n + 1);
  for (size_t i = 0; i < n; ++i) {
    float w = need[i];
    if (needs > kColumn) w = leasts >= kColumn || needs <= leasts ? least[i] * kColumn / leasts : least[i] + (need[i] - least[i]) * (kColumn - leasts) / (needs - leasts);
    else if (i == 0) w += kColumn - needs;
    left[i + 1] = left[i] + w;
  }
  const std::vector<std::string> head = b.head;
  const int heading = static_cast<int>(rows_.size());
  Add(24.0f, [head, left](Canvas& k, float x, float y, bool) {
    k.Fill({x, y + 1.0f, kColumn, 21.0f}, IM_COL32(60, 28, 12, 46));
    for (size_t i = 0; i < head.size(); ++i) k.Fitted(Face::kText, kSmall, x + left[i] + 4.0f, y + 2.0f, left[i + 1] - left[i] - 6.0f, head[i]);
  }, {}, true);
  for (size_t r = 0; r < b.rows.size(); ++r) {
    std::vector<std::vector<std::string>> cells;
    std::vector<int> stars;
    std::string link;
    size_t lines = 1;
    for (size_t i = 0; i < n; ++i) {
      const Cell& cell = b.rows[r][i];
      cells.push_back(c.Wrap(Face::kText, kSmall, left[i + 1] - left[i] - 6.0f - (i == 0 ? picture : 0.0f), cell.text));
      if (cell.text.rfind("  ", 0) == 0 && !cells.back().empty()) cells.back()[0] = "    " + cells.back()[0].substr(cells.back()[0].find_first_not_of(' '));
      lines = std::max(lines, cells.back().size());
      stars.push_back(cell.stars);
      if (link.empty()) link = cell.link;
    }
    const bool leads = !link.empty(), last = r + 1 == b.rows.size();
    const Entry* shown = picture > 0.0f ? book.Find(b.rows[r][0].link) : nullptr;
    const float high = kSmallLine * static_cast<float>(lines) + 3.0f;
    Add(high + (last ? 7.0f : 0.0f), [&book, shown, picture, cells, stars, left, leads, high](Canvas& k, float x, float y, bool picked) {
      if (shown) Small(book, shown->key, k, x + 5.0f, y + 1.0f, 20.0f);
      for (size_t i = 0; i < cells.size(); ++i) {
        const ImU32 ink = i != 0 ? kInk : picked ? kRed : StarInk(stars[i], leads ? kLinkInk : kInk);
        const float in = i == 0 ? picture : 0.0f;
        for (size_t j = 0; j < cells[i].size(); ++j) {
          k.Fitted(Face::kText, kSmall, x + left[i] + 4.0f + in, y + 1.0f + static_cast<float>(j) * kSmallLine, left[i + 1] - left[i] - 5.0f - in, cells[i][j], ink);
        }
      }
      k.Line(x, y + high - 0.5f, x + kColumn, y + high - 0.5f, 0.8f, kFaint);
    }, link);
    rows_.back().head = heading;
  }
}

}  // namespace harmony::database
