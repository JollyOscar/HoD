// See curses_page_view.h.
//
// The Shop page is made by sub_82437870. Its tables: text places 0x828FD528 and sizes 0x828FD5C0 (x, y; 2/3 of them = the
// 1280 x 720 units here, y = the line the letters stand on), pictures shop1_l0 / shop1_r0, ticks and pen from p_pen2.opd.

#include "curses_page_view.h"

#include <cstddef>
#include <iterator>
#include <string>
#include <vector>

#include "curses_page_core.h"

namespace harmony::curses_page {
namespace {

using book::Box;
using book::Canvas;
using book::Face;

// Where the book of the game's preparation menus lies on the screen.
constexpr book::Place kPaper{778.0f, 469.0f, 96.0f, 597.0f, 0.036f};
// Its pages are curved towards the fold, which moves what is printed there a little. Measured on a picture of the Shop page.
float Shift(float x) {
  constexpr float kKnots[][2] = {{341.0f, 0.0f}, {527.0f, 2.0f}, {659.0f, 10.0f}, {730.0f, 14.0f}, {777.9f, 16.0f}, {778.0f, -6.0f}, {821.0f, -4.0f}, {833.0f, -1.0f}, {947.0f, 3.0f}, {1204.0f, 1.0f}, {1248.0f, 0.0f}};
  if (x <= kKnots[0][0]) return 0.0f;
  for (size_t i = 1; i < std::size(kKnots); ++i) {
    const auto& [x0, d0] = kKnots[i - 1];
    const auto& [x1, d1] = kKnots[i];
    if (x < x1) return d0 + (d1 - d0) * (x - x0) / (x1 - x0);
  }
  return 0.0f;
}
constexpr book::Place kPrint{kPaper.spine, kPaper.width, kPaper.top, kPaper.high, kPaper.bend, Shift};
constexpr float kBig = 43.0f, kSmall = 38.0f, kButton = 30.6f;  // heights of a line of its texts: the fonts' own size, a bit less for the buttons
constexpr ImU32 kBlack = IM_COL32(0, 0, 0, 255), kMarked = IM_COL32(255, 0, 0, 255);
constexpr float kNarrow = 0.9f;  // the list on the right has narrower letters
constexpr float kLeft = 372.0f, kLeftWidth = 296.0f, kLinePitch = 35.0f;
constexpr float kListX = 947.0f, kListY = 246.0f, kListPitch = 42.0f;

float Rise(Canvas& c, Face face, float size) {  // from the top of a line to where its letters stand
  const auto& font = c.art().Font(face).font;
  const auto& h = font.letters['H'];
  return font.line > 0 ? static_cast<float>(h.y + h.h) * size / static_cast<float>(font.line) : size * 0.75f;
}
void Text(Canvas& c, Face face, float size, float x, float line, const std::string& words, ImU32 colour = kBlack, float align = 0.0f, float narrow = 1.0f) {
  c.Tight(face == Face::kTitle ? 2.0f : 1.0f);
  const float width = c.Width(face, size, words) * narrow, left = x - width * align, top = line - Rise(c, face, size);
  c.Fitted(face, size, left, top, width, words, kBlack);
  if (colour != kBlack) c.Fitted(face, size, left - 0.7f, top - 0.7f, width, words, colour);  // the black one is its shadow
}

void Tick(Canvas& c, float x, float line) {
  const book::Texture& t = c.art().Get("opd/menu/p_pen2.opd#18|opd/menu/c_pen2.col");
  if (t) c.Image(t, {x, line - 34.0f, 44.0f, 30.0f}, {t.x0, t.y0, t.x1 - t.x0, t.y1 - t.y0});
  else Text(c, Face::kText, kSmall, x + 10.0f, line, "x", book::kRed);
}

void Prompt(Canvas& c, char button, float x, float line, const std::string& words) {
  c.Tight(0.0f);  // the letter in the button is a lighter tone of it, too
  const float width = c.Button(button, x, line - 26.0f, 31.0f);
  Text(c, Face::kTitle, kButton, x + width + 5.0f, line, words);
}

// What a page shows in the places of the Shop page's texts.
struct Line {
  std::string name;
  bool ticked = false;
};
struct Shop {
  std::string left, right;         // the headings of the two pages
  std::string name, text;          // about the row the hand is on
  std::string label, value;        // in the bar at the bottom
  std::vector<Line> lines;
  int row = 0;
};

void DrawShop(book::Art& art, ImDrawList* draw, ImVec2 screen, const Shop& shop) {
  Canvas paper(art, draw, screen, kPaper);
  paper.Pages();
  paper.Finish();
  Canvas c(art, draw, screen, kPrint);
  const Box left{kPaper.spine - kPaper.width, kPaper.top, kPaper.width, kPaper.high};
  const Box right{kPaper.spine, kPaper.top, kPaper.width, kPaper.high};
  if (const auto& t = art.Get("menu/shop1_l0.dds")) c.Image(t, left);
  if (const auto& t = art.Get("menu/shop1_r0.dds")) c.Image(t, right);

  Text(c, Face::kTitle, kBig, 354.0f, 165.0f, shop.left);
  Text(c, Face::kTitle, kBig, 833.0f, 179.0f, shop.right);

  float line = 233.0f;
  Text(c, Face::kTitle, kBig, kLeft, line, shop.name);
  line += 41.0f;
  c.Tight(1.0f);  // as Text prints it, so that the lines are measured right
  for (const std::string& words : c.Wrap(Face::kText, kSmall, kLeftWidth, shop.text)) {
    Text(c, Face::kText, kSmall, kLeft, line, words);
    line += kLinePitch;
  }
  Text(c, Face::kText, kSmall, 527.0f, 470.0f, shop.label, kBlack, 0.3f);
  Text(c, Face::kText, kSmall, 709.0f, 470.0f, shop.value, kBlack, 1.0f);

  for (int i = 0; i < static_cast<int>(shop.lines.size()); ++i) {
    const Line& entry = shop.lines[static_cast<size_t>(i)];
    const float y = kListY + kListPitch * static_cast<float>(i);
    if (entry.ticked) Tick(c, 896.0f, y);
    Text(c, Face::kTitle, kBig, kListX, y, entry.name, i == shop.row ? kMarked : kBlack, 0.0f, kNarrow);
    if (i == shop.row) c.Pen(872.0f, y - 13.0f);
  }
  Prompt(c, 'A', 403.0f, 673.0f, "OK");
  Prompt(c, 'B', 559.0f, 673.0f, "Back");
  c.Finish();
}

}  // namespace

void DrawPage(book::Art& art, ImDrawList* draw, ImVec2 screen, const View& view) {
  const curses::Info& info = curses::kInfos[static_cast<size_t>(view.row)];
  Shop shop{"Curses", "Handicaps", info.name, info.text, "Bonus LCK", LuckText(view.set, view.god_mode), {}, view.row};
  for (int i = 0; i < kRows; ++i) shop.lines.push_back({curses::kInfos[static_cast<size_t>(i)].name, curses::Has(view.set, At(i))});
  DrawShop(art, draw, screen, shop);
}

void DrawPractice(book::Art& art, ImDrawList* draw, ImVec2 screen, practice::Options options, int row, const std::string& boss) {
  const practice::RowText& info = practice::kRowTexts[row];
  Shop shop{"Practice", "Options", row == practice::kBoss ? boss : info.name, info.text, "Chapter", std::to_string(options.chapter), {}, row};
  for (int i = 0; i < practice::kRows; ++i) {
    const bool* on = practice::Switch(options, i);
    shop.lines.push_back({practice::kRowTexts[i].name, on && *on});
  }
  DrawShop(art, draw, screen, shop);
}

void DrawButton(book::Art& art, ImDrawList* draw, ImVec2 screen, const std::string& words) {
  DrawPrompt(art, draw, screen, 'X', 949.0f, 664.0f, words);
}

void DrawPrompt(book::Art& art, ImDrawList* draw, ImVec2 screen, char button, float x, float line, const std::string& words) {
  Canvas c(art, draw, screen, kPrint);
  Prompt(c, button, x, line, words);
  c.Finish();
}

}  // namespace harmony::curses_page
