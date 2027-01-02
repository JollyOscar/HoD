// See book_canvas.h.

#include "book_canvas.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace harmony::book {
namespace {

// The next letter of UTF-8 text as Latin-1; '?' for what the game's fonts are not asked for here.
uint32_t Next(std::string_view s, size_t& at) {
  const auto c = static_cast<uint8_t>(s[at++]);
  if (c < 0x80u) return c;
  uint32_t code = c >= 0xE0u ? 0u : c & 0x1Fu;
  bool wide = c >= 0xE0u;
  while (at < s.size() && (static_cast<uint8_t>(s[at]) & 0xC0u) == 0x80u) code = code << 6 | (static_cast<uint8_t>(s[at++]) & 0x3Fu);
  return !wide && code < 256u ? code : U'?';
}

}  // namespace

// ---- Art

constexpr const char* kButtonSheet = "menu/ranktex_0.dds";

Texture Art::Make(const game_art::Picture& p, bool sharp) {
  Texture t;
  if (p.w == 0 || !make) return t;
  t.id = make(p, sharp);
  if (t.id == ImTextureID{}) return t;
  t.w = static_cast<float>(p.w);
  t.h = static_cast<float>(p.h);
  int x0 = p.w, y0 = p.h, x1 = 0, y1 = 0;
  for (int y = 0; y < p.h; ++y) {
    for (int x = 0; x < p.w; ++x) {
      if (p.rgba[static_cast<size_t>(y * p.w + x) * 4u + 3u] < 32u) continue;
      x0 = std::min(x0, x), x1 = std::max(x1, x + 1);
      y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
    }
  }
  if (x1 > x0) t.x0 = static_cast<float>(x0), t.y0 = static_cast<float>(y0), t.x1 = static_cast<float>(x1), t.y1 = static_cast<float>(y1);
  return t;
}

const Texture& Art::Get(const std::string& path, bool sharp) {
  const auto it = textures_.find(path);
  if (it != textures_.end()) return it->second;
  game_art::Picture picture;
  const size_t number = path.find('#'), colours = path.find('|');
  if (read && number != std::string::npos && colours != std::string::npos) {
    const std::string opd = path.substr(0, number), folder = opd.substr(0, opd.rfind('/') + 1);
    picture = game_art::ReadFigure(read(opd), std::atoi(path.c_str() + number + 1), read(path.substr(colours + 1)),
                                   [&](const std::string& name) { return read(folder + name); });
  } else if (read) {
    picture = game_art::ReadDds(read(path));
  }
  if (path.find("enemy/dictionary/") != std::string::npos) game_art::MendCuts(picture);
  if (path == kButtonSheet) game_art::AsOnScreen(picture), game_art::Soften(picture);
  return textures_[path] = Make(picture, sharp);
}

const Texture* Art::Soon(const std::string& path, bool sharp) {
  if (const auto it = textures_.find(path); it != textures_.end()) return &it->second;
  if (ms_per_frame > 0.0 && spent_ms_ >= ms_per_frame) return nullptr;
  const auto start = std::chrono::steady_clock::now();
  const Texture& t = Get(path, sharp);
  spent_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  return &t;
}

const Texture& Art::Sprite(const std::string& csr, const std::string& col, int row, int x, int y, int w, int h) {
  const std::string key = csr + "|" + std::to_string(row) + "|" + std::to_string(x) + "|" + std::to_string(y);
  const auto it = textures_.find(key);
  if (it != textures_.end()) return it->second;
  return textures_[key] = read ? Make(game_art::ReadSprite(read(csr), read(col), row, x, y, w, h), false) : Texture{};
}

const Art::Letters& Art::Font(Face face, int crisp) {
  const auto it = fonts_.find({face, crisp});
  if (it != fonts_.end()) return it->second;
  if (!arc_read_ && read) arc_ = read("arc/font.arc");
  arc_read_ = true;
  constexpr const char* kFiles[][2] = {{"03mlscv.kbf", "/mlscv.0.dds"}, {"04arrab.kbf", "/arrab.0.dds"}, {"05garricob.kbf", "/garricob.0.dds"}, {"06convsym.kbf", "/convsym.0.dds"}};
  const auto& files = kFiles[static_cast<size_t>(face)];
  Letters l;
  l.font = game_art::ReadFont(game_art::FromArc(arc_, files[0]), game_art::FromArc(arc_, files[1]));
  game_art::Crisp(l.font, crisp);
  l.texture = Make(l.font.picture, false);
  l.texture.w /= static_cast<float>(crisp), l.texture.h /= static_cast<float>(crisp);  // the letters' places stay those of the game's picture
  l.font.picture = {};
  Letters& kept = fonts_[{face, crisp}] = std::move(l);
  if (fonts_.size() >= static_cast<size_t>(Face::kCount)) arc_ = {}, arc_read_ = false;
  return kept;
}

// ---- Canvas

Canvas::Canvas(Art& art, ImDrawList* draw, ImVec2 screen, const Place& place) : art_(art), draw_(draw), place_(place) {
  scale_ = std::min(screen.x / kWide, screen.y / kHigh);
  left_ = (screen.x - kWide * scale_) * 0.5f;
  top_ = (screen.y - kHigh * scale_) * 0.5f;
  first_ = draw->VtxBuffer.Size;
}

// About as fine as the screen shows them: finer ones would get rough edges.
void Canvas::Crisp() {
  crisp_ = std::clamp(static_cast<int>(std::ceil(scale_)), 1, 4);
  edge_ = false;
}

// How much taller the book is at x: its middle is nearer than its edges.
float Canvas::Bend(float x) const {
  const float t = std::clamp(1.0f - std::fabs(x - place_.spine) / place_.width, 0.0f, 1.0f);
  return 1.0f + place_.bend * std::sin(t * 1.5708f);
}

void Canvas::Finish() {
  const float middle = place_.top + place_.high * 0.5f;
  for (int i = first_; i < draw_->VtxBuffer.Size; ++i) {
    ImVec2& p = draw_->VtxBuffer[i].pos;
    p = ImVec2(left_ + (p.x + (place_.shift ? place_.shift(p.x) : 0.0f)) * scale_, top_ + (middle + (p.y - middle) * Bend(p.x)) * scale_);
  }
  first_ = draw_->VtxBuffer.Size;
}

ImVec2 Canvas::Mouse() const {
  const ImVec2 m = ImGui::GetIO().MousePos;
  const float x = (m.x - left_) / scale_, y = (m.y - top_) / scale_;
  const float middle = place_.top + place_.high * 0.5f;
  return {x, middle + (y - middle) / Bend(x)};
}

void Canvas::Book() {
  Fill({-kWide, -kHigh, kWide * 3.0f, kHigh * 3.0f}, IM_COL32(8, 4, 3, 255));
  // The cover: the game's own background, its red part under the pages.
  if (const Texture& cover = art_.Get("menu/wallTest2.dds")) {
    constexpr float kW = 1530.0f, kH = 850.0f;
    constexpr float kTop = kHigh * 0.5f - kH * 0.545f, kStrip = 0.1f;
    const auto across = [&](float y, float high, float from, float part) {  // the picture, and its left edge again on the right
      Image(cover, {kSpine - kW * 0.612f, y, kW, high}, {0.0f, from * cover.h, cover.w, part * cover.h});
      Image(cover, {kRightPage.x + kPageW + 14.0f, y, kW * 0.22f, high}, {cover.w * 0.22f, from * cover.h, -cover.w * 0.22f, part * cover.h});
    };
    // On screens less wide than 16:9 there is more table to see: its upper edge again, upside down.
    across(kTop + kH - 6.0f, kH * kStrip * 1.3f, kStrip, -kStrip);
    across(kTop - kH * kStrip + 6.0f, kH * kStrip, kStrip, -kStrip);
    across(kTop, kH, 0.0f, 1.0f);
  }
  Pages();
}

void Canvas::Pages() {
  const Box left{place_.spine - place_.width, place_.top, place_.width, place_.high}, right{place_.spine, place_.top, place_.width, place_.high};
  const Texture& l = art_.Get("menu/left_page00.dds");
  const Texture& r = art_.Get("menu/right_page00.dds");
  if (l) Image(l, left);
  else Fill(left, IM_COL32(186, 160, 122, 255));
  if (r) Image(r, right);
  else Fill(right, IM_COL32(186, 160, 122, 255));
  for (int i = 0; i < 12; ++i) {  // the fold
    const float d = static_cast<float>(i) * 2.5f;
    const ImU32 shade = IM_COL32(40, 18, 6, 70 - 6 * i);
    Fill({place_.spine - d - 2.5f, place_.top, 2.5f, place_.high}, shade);
    Fill({place_.spine + d, place_.top, 2.5f, place_.high}, shade);
  }
}

float Canvas::Width(Face face, float size, std::string_view text) const {
  const auto& l = art_.Font(face, std::max(crisp_, 1));
  if (!l.texture) return ImGui::GetFont()->CalcTextSizeA(size * 0.7f, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
  const float k = size / static_cast<float>(l.font.line);
  float w = 0.0f;
  for (size_t at = 0; at < text.size();) w += (static_cast<float>(l.font.letters[Next(text, at)].step) - closer_) * k;
  return w;
}

float Canvas::Text(Face face, float size, float x, float y, std::string_view text, ImU32 colour, float align) {
  const float width = Width(face, size, text);
  if (text.empty()) return 0.0f;
  Fitted(face, size, x - width * align, y, width + 1.0f, text, colour);
  return width;
}

void Canvas::Fitted(Face face, float size, float x, float y, float room, std::string_view text, ImU32 colour, float align) {
  const auto& l = art_.Font(face, std::max(crisp_, 1));
  const float width = Width(face, size, text), squeeze = width > room ? room / width : 1.0f;
  x += (room - width * squeeze) * align;
  if (!l.texture) {
    draw_->AddText(ImGui::GetFont(), size * 0.7f * squeeze, {x, y + size * 0.12f}, colour, text.data(), text.data() + text.size());
    return;
  }
  const float k = size / static_cast<float>(l.font.line);
  const auto run = [&](float dx, float dy, ImU32 c) {
    float at_x = x + dx;
    for (size_t at = 0; at < text.size();) {
      const game_art::Letter& g = l.font.letters[Next(text, at)];
      if (g.w > 0) {
        const float gx = at_x + static_cast<float>(g.x) * k * squeeze, gy = y + dy + static_cast<float>(g.y) * k;
        const auto u = static_cast<float>(g.u), v = static_cast<float>(g.v), w = static_cast<float>(g.w), h = static_cast<float>(g.h);
        draw_->AddImage(l.texture.id, {gx, gy}, {gx + w * k * squeeze, gy + h * k}, {u / l.texture.w, v / l.texture.h},
                        {(u + w) / l.texture.w, (v + h) / l.texture.h}, c);
      }
      at_x += (static_cast<float>(g.step) - closer_) * k * squeeze;
    }
  };
  // The game's letters have a light edge below, as if pressed into the paper.
  if (edge_ && face != Face::kButtons) run(size * 0.045f, size * 0.045f, IM_COL32(255, 240, 210, static_cast<int>((colour >> IM_COL32_A_SHIFT) * 90u / 255u)));
  run(0.0f, 0.0f, colour);
}

std::vector<std::string> Canvas::Wrap(Face face, float size, float width, std::string_view text) const {
  std::vector<std::string> lines;
  std::string line;
  for (size_t at = 0; at < text.size();) {
    const size_t to = std::min(text.find(' ', at), text.size());
    const std::string word(text.substr(at, to - at));
    at = to + 1;
    const std::string longer = line.empty() ? word : line + " " + word;
    if (!line.empty() && Width(face, size, longer) > width) {
      lines.push_back(std::move(line));
      line = word;
    } else {
      line = longer;
    }
  }
  if (!line.empty()) lines.push_back(std::move(line));
  return lines;
}

void Canvas::Image(const Texture& t, Box at, Box from, ImU32 colour) {
  if (!t) return;
  if (from.w == 0.0f) from = {0.0f, 0.0f, t.w, t.h};
  // In strips, so that it can bend.
  const int strips = std::max(1, static_cast<int>(at.w / 24.0f));
  for (int i = 0; i < strips; ++i) {
    const float a = static_cast<float>(i) / static_cast<float>(strips), b = static_cast<float>(i + 1) / static_cast<float>(strips);
    draw_->AddImage(t.id, {at.x + at.w * a, at.y}, {at.x + at.w * b, at.y + at.h}, {(from.x + from.w * a) / t.w, from.y / t.h},
                    {(from.x + from.w * b) / t.w, (from.y + from.h) / t.h}, colour);
  }
}

void Canvas::Icon(const std::string& sheet, int cell, float x, float y, float size) {
  constexpr int kCell = 16;
  const Texture& t = art_.Get("gimmick/icon/" + sheet + ".dds", true);
  if (!t || t.w < kCell || cell < 0) return;
  const int across = static_cast<int>(t.w) / kCell;
  const Box from{static_cast<float>(cell % across * kCell), static_cast<float>(cell / across * kCell), kCell, kCell};
  if (from.y + kCell <= t.h) Image(t, {x, y, size, size}, from);
}

void Canvas::Line(float x0, float y0, float x1, float y1, float thick, ImU32 colour) {
  const int parts = std::max(1, static_cast<int>(std::fabs(x1 - x0) / 40.0f));
  for (int i = 0; i < parts; ++i) {
    const float a = static_cast<float>(i) / static_cast<float>(parts), b = static_cast<float>(i + 1) / static_cast<float>(parts);
    draw_->AddLine({x0 + (x1 - x0) * a, y0 + (y1 - y0) * a}, {x0 + (x1 - x0) * b, y0 + (y1 - y0) * b}, colour, thick);
  }
}

void Canvas::Fill(Box at, ImU32 colour) {
  const ImDrawListFlags flags = draw_->Flags;
  draw_->Flags &= ~ImDrawListFlags_AntiAliasedFill;  // soft edges would show between the parts
  const int parts = std::max(1, static_cast<int>(at.w / 40.0f));
  for (int i = 0; i < parts; ++i) {
    const float a = at.w * static_cast<float>(i) / static_cast<float>(parts), b = at.w * static_cast<float>(i + 1) / static_cast<float>(parts);
    draw_->AddRectFilled({at.x + a, at.y}, {at.x + b, at.y + at.h}, colour);
  }
  draw_->Flags = flags;
}

void Canvas::Frame(Box at) {
  const auto ring = [&](float in, float thick) {
    const float x0 = at.x + in, y0 = at.y + in, x1 = at.x + at.w - in, y1 = at.y + at.h - in;
    Line(x0, y0, x1, y0, thick), Line(x0, y1, x1, y1, thick);
    Line(x0, y0, x0, y1, thick), Line(x1, y0, x1, y1, thick);
  };
  ring(0.0f, 2.8f);
  ring(4.5f, 1.0f);
}

void Canvas::Star(float x, float y, float r, ImU32 colour) {
  ImVec2 p[10];
  for (int i = 0; i < 10; ++i) {
    const float a = -1.5708f + static_cast<float>(i) * 0.62832f, d = i % 2 == 0 ? r : r * 0.42f;
    p[i] = {x + std::cos(a) * d, y + std::sin(a) * d};
  }
  draw_->AddConcavePolyFilled(p, 10, colour);
}

void Canvas::Pen(float x, float y) {
  constexpr float kW = 40.0f, kH = 20.0f;
  const Texture& pen = art_.Sprite("opd/menu/f_pen2.csr", "opd/menu/c_pen2.col", 0, 0, 2, 52, 26);
  if (pen) Image(pen, {x - kW, y - kH * 0.5f, kW, kH});
  else draw_->AddTriangleFilled({x - 12.0f, y - 6.0f}, {x, y}, {x - 12.0f, y + 6.0f}, kRed);
}

float Canvas::Button(char button, float x, float y, float size, bool on) {
  // Beside the game's own prompts: the coloured button they show, 48 x 48 in its sheet. Size and place measured on them.
  if (const size_t which = std::string_view("ABXY").find(button); !edge_ && (on || crisp_ > 0) && which != std::string_view::npos) {
    if (const Texture& sheet = art_.Get(kButtonSheet)) {
      const float kx = size * 0.02300f, ky = size * 0.0221f;
      Image(sheet, {x + size * 0.5f - 24.5f * kx, y + size * 0.5f - 23.5f * ky, 48.0f * kx, 46.0f * ky}, {48.0f * static_cast<float>(which), 33.0f, 48.0f, 46.0f}, on ? IM_COL32_WHITE : IM_COL32(120, 112, 104, 150));
      return size;
    }
  }
  const auto& l = art_.Font(Face::kButtons);
  char code = button;
  ImU32 colour = IM_COL32(70, 60, 54, 255);
  if (button == 'A') colour = IM_COL32(62, 122, 40, 255);
  else if (button == 'B') colour = IM_COL32(178, 28, 22, 255);
  else if (button == 'X') colour = IM_COL32(36, 84, 170, 255);
  else if (button == 'Y') colour = IM_COL32(214, 138, 20, 255);
  else if (button == 'L') code = 0x5F;
  else if (button == 'R') code = 0x60;
  else if (button == '+') code = '9';
  if (!on) colour = IM_COL32(110, 104, 96, 255);
  if (!l.texture) return Text(Face::kText, size, x, y, std::string(1, button), colour);
  const game_art::Letter& g = l.font.letters[static_cast<uint8_t>(code)];
  const float k = size / static_cast<float>(std::max(1, g.h)), w = static_cast<float>(g.w) * k;
  // The letter is cut out of the button's shape: something light has to lie below.
  const auto lighter = [&](int shift) { return static_cast<int>(((colour >> shift) & 0xFFu) * 6u / 10u + 90u); };
  const ImU32 below = edge_ ? IM_COL32(240, 230, 205, 255) : IM_COL32(lighter(IM_COL32_R_SHIFT), lighter(IM_COL32_G_SHIFT), lighter(IM_COL32_B_SHIFT), 255);
  if (button != '+') draw_->AddRectFilled({x + w * 0.2f, y + size * 0.2f}, {x + w * 0.8f, y + size * 0.8f}, below);
  Image(l.texture, {x, y, w, size}, {static_cast<float>(g.u), static_cast<float>(g.v), static_cast<float>(g.w), static_cast<float>(g.h)}, colour);
  return w;
}

float Canvas::Bar(Box at, float from, float to) {
  Line(at.x, at.y, at.x, at.y + at.h, 1.2f), Line(at.x + at.w, at.y, at.x + at.w, at.y + at.h, 1.2f);
  const float y0 = at.y + at.h * from, y1 = std::max(y0 + 34.0f, at.y + at.h * to), middle = (y0 + y1) * 0.5f, x = at.x + at.w * 0.5f;
  constexpr ImU32 kBone = IM_COL32(196, 158, 96, 255), kEdge = IM_COL32(70, 42, 18, 255);
  for (const auto& [grow, colour] : {std::pair{1.2f, kEdge}, std::pair{0.0f, kBone}}) {
    draw_->AddRectFilled({x - 2.6f - grow, y0 + 3.0f - grow}, {x + 2.6f + grow, y1 - 3.0f + grow}, colour, 2.0f);
    for (const float y : {y0 + 3.0f, y1 - 3.0f}) {
      draw_->AddCircleFilled({x - 3.0f, y}, 3.0f + grow, colour);
      draw_->AddCircleFilled({x + 3.0f, y}, 3.0f + grow, colour);
    }
  }
  const Texture& skull = art_.Sprite("opd/menu/f_ui_equip0c.csr", "opd/menu/c_ui_equip.col", 15, 90, 64, 38, 34);
  if (skull) Image(skull, {x - 12.0f, middle - 11.0f, 24.0f, 22.0f}, {skull.x0, skull.y0, skull.x1 - skull.x0, skull.y1 - skull.y0});
  return middle;
}

}  // namespace harmony::book
