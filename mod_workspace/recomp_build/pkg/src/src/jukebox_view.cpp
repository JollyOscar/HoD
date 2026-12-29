// See jukebox_view.h.

#include "jukebox_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <unordered_map>
#include <utility>

namespace harmony::jukebox_view {
namespace {

// ---- Letters
// A typeface at exactly the size it is shown in: the game's letters are 2 to 3 times as large as here and would look torn if the screen
// just skipped pixels. The baseline lies on a whole pixel; twice as fine across, so that letters keep their distances.

enum class Face { kSerif, kSerifBold, kPlain, kPlainBold, kCount };

struct Glyph {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // from the pen on the baseline
  float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
  float step = 0;
};
struct Letters {
  ImTextureID texture{};
  float cap = 0.0f;  // height of an H
  std::unordered_map<uint32_t, Glyph> glyphs;
};

struct Fonts {
  book::Art* art = nullptr;
  bool read = false;
  std::array<game_art::Font, 2> game;            // text, title
  std::array<game_art::Bytes, 4> files;          // Windows' typefaces per Face
  std::array<std::string, 3> first;              // serif, plain, plain bold
  std::map<std::pair<int, int>, Letters> baked;  // (Face, or Face + 10 for Windows' one; pixels)
};
Fonts& F() {
  static Fonts f;
  return f;
}

game_art::Bytes ReadFile(const std::string& path) {
  if (path.empty()) return {};
  std::ifstream in(path, std::ios::binary);
  return in ? game_art::Bytes(std::istreambuf_iterator<char>(in), {}) : game_art::Bytes{};
}

// Puts pictures of letters next to each other.
class Sheet {
 public:
  static constexpr int kWide = 512;
  ImVec2 Add(int w, int h) {
    if (x_ + w + 1 > kWide) x_ = 1, y_ += row_ + 1, row_ = 0;
    const ImVec2 at(static_cast<float>(x_), static_cast<float>(y_));
    x_ += w + 1, row_ = std::max(row_, h);
    const size_t need = static_cast<size_t>(kWide) * static_cast<size_t>(y_ + row_ + 1);
    if (alpha.size() < need) alpha.resize(need);
    return at;
  }
  std::vector<uint8_t> alpha;
  ImTextureID Make(const book::Art& art) const {
    game_art::Picture p;
    p.w = kWide, p.h = static_cast<int>(alpha.size() / kWide);
    p.rgba.assign(alpha.size() * 4u, 255u);
    for (size_t i = 0; i < alpha.size(); ++i) p.rgba[i * 4u + 3u] = alpha[i];
    return art.make ? art.make(p, false) : ImTextureID{};
  }

 private:
  int x_ = 1, y_ = 1, row_ = 0;
};

void ToTexture(Letters& l, const Sheet& sheet, const book::Art& art) {
  l.texture = sheet.Make(art);
  const float high = static_cast<float>(sheet.alpha.size() / Sheet::kWide);
  for (auto& [code, g] : l.glyphs) g.u0 /= Sheet::kWide, g.u1 /= Sheet::kWide, g.v0 /= high, g.v1 /= high;
}

Letters BakeGame(const game_art::Font& font, int px, const book::Art& art) {
  Letters out;
  const game_art::Letter& cap = font.letters['H'];
  if (cap.h <= 0 || font.picture.w == 0) return out;
  constexpr float kAcross = 2.0f;
  const float k = static_cast<float>(px) * 0.64f / static_cast<float>(cap.h), base = static_cast<float>(cap.y + cap.h);
  const game_art::Picture& from = font.picture;
  Sheet sheet;
  for (uint32_t code = 32; code < font.letters.size(); ++code) {
    const game_art::Letter& g = font.letters[code];
    if (!g.known) continue;
    Glyph made;
    made.step = static_cast<float>(g.step) * k;
    if (g.w > 0 && g.h > 0) {
      const int top = static_cast<int>(std::floor((static_cast<float>(g.y) - base) * k)), low = static_cast<int>(std::ceil((static_cast<float>(g.y + g.h) - base) * k));
      const int w = static_cast<int>(std::ceil(static_cast<float>(g.w) * k * kAcross)), h = std::max(1, low - top);
      const ImVec2 at = sheet.Add(w, h);
      for (int y = 0; y < h; ++y) {
        const float sy0 = static_cast<float>(top + y) / k + base - static_cast<float>(g.y), sy1 = sy0 + 1.0f / k;
        for (int x = 0; x < w; ++x) {
          const float sx0 = static_cast<float>(x) / (k * kAcross), sx1 = sx0 + 1.0f / (k * kAcross);
          float sum = 0.0f;
          for (int j = std::max(0, static_cast<int>(sy0)); j < g.h && static_cast<float>(j) < sy1; ++j) {
            const float part_y = std::min(sy1, static_cast<float>(j + 1)) - std::max(sy0, static_cast<float>(j));
            if (part_y <= 0.0f || g.v + j >= from.h) continue;
            for (int i = static_cast<int>(sx0); i < g.w && static_cast<float>(i) < sx1; ++i) {
              const float part_x = std::min(sx1, static_cast<float>(i + 1)) - std::max(sx0, static_cast<float>(i));
              if (part_x <= 0.0f || g.u + i >= from.w) continue;
              sum += part_x * part_y * static_cast<float>(from.rgba[static_cast<size_t>((g.v + j) * from.w + g.u + i) * 4u + 3u]);
            }
          }
          const size_t to = (static_cast<size_t>(at.y) + static_cast<size_t>(y)) * Sheet::kWide + static_cast<size_t>(at.x) + static_cast<size_t>(x);
          sheet.alpha[to] = static_cast<uint8_t>(std::clamp(sum * k * k * kAcross, 0.0f, 255.0f));
        }
      }
      made.x0 = static_cast<float>(g.x) * k, made.x1 = made.x0 + static_cast<float>(w) / kAcross;
      made.y0 = static_cast<float>(top), made.y1 = static_cast<float>(top + h);
      made.u0 = at.x, made.v0 = at.y, made.u1 = at.x + static_cast<float>(w), made.v1 = at.y + static_cast<float>(h);
    }
    out.glyphs[code] = made;
  }
  out.cap = static_cast<float>(cap.h) * k;
  ToTexture(out, sheet, art);
  return out;
}

// Windows' typefaces, through an atlas of our own that is thrown away again.
Letters BakeFile(game_art::Bytes& file, int px, const book::Art& art) {
  Letters out;
  if (file.size() < 1024) return out;
  static constexpr ImWchar kRanges[] = {0x20, 0x17F, 0x370, 0x52F, 0x1E00, 0x1EFF, 0x2010, 0x2026, 0};
  ImFontAtlas atlas;
  atlas.Flags |= ImFontAtlasFlags_NoMouseCursors | ImFontAtlasFlags_NoBakedLines;
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;
  config.OversampleH = 2;
  ImFont* font = atlas.AddFontFromMemoryTTF(file.data(), static_cast<int>(file.size()), static_cast<float>(px), &config, kRanges);
  if (!font) return out;
  unsigned char* pixels = nullptr;
  int w = 0, h = 0;
  atlas.GetTexDataAsAlpha8(&pixels, &w, &h);
  ImFontBaked* baked = font->GetFontBaked(static_cast<float>(px));
  const ImFontGlyph* cap = baked ? baked->FindGlyphNoFallback('H') : nullptr;
  if (!pixels || !cap) return out;
  const float base = std::round(cap->Y1);
  game_art::Picture p;
  p.w = w, p.h = h;
  p.rgba.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 255u);
  for (size_t i = 0; i < static_cast<size_t>(w) * static_cast<size_t>(h); ++i) p.rgba[i * 4u + 3u] = pixels[i];
  out.texture = art.make ? art.make(p, false) : ImTextureID{};
  out.cap = cap->Y1 - cap->Y0;
  for (const ImFontGlyph& g : baked->Glyphs) out.glyphs[g.Codepoint] = {g.X0, g.Y0 - base, g.X1, g.Y1 - base, g.U0, g.V0, g.U1, g.V1, g.AdvanceX};
  return out;
}

const Letters& Baked(int key, int px) {
  Fonts& f = F();
  const auto [it, fresh] = f.baked.try_emplace({key, px});
  if (fresh && f.art) {
    if (key < 2) it->second = BakeGame(f.game[static_cast<size_t>(key)], px, *f.art);
    else if (key >= 10) it->second = BakeFile(f.files[static_cast<size_t>(key - 10)], px, *f.art);
  }
  return it->second;
}

int Pixels(float px) { return std::clamp(static_cast<int>(std::lround(px)), 8, 72); }

// The letters that have all of this text; null: the overlay's own font.
const Letters* For(Face face, int px, std::string_view text) {
  for (const int key : {static_cast<int>(face), static_cast<int>(face) + 10}) {
    if (key < 10 && key > 1) continue;
    const Letters& l = Baked(key, px);
    if (!l.texture) continue;
    bool all = true;
    for (size_t at = 0; at < text.size() && all;) all = l.glyphs.contains(NextChar(text, at));
    if (all) return &l;
  }
  return nullptr;
}

float TextWidth(Face face, float size, std::string_view text) {
  if (text.empty()) return 0.0f;
  const int px = Pixels(size);
  const Letters* l = For(face, px, text);
  if (!l) return ImGui::GetFont()->CalcTextSizeA(static_cast<float>(px), 1e9f, 0.0f, text.data(), text.data() + text.size()).x;
  float w = 0.0f;
  for (size_t at = 0; at < text.size();) w += l->glyphs.at(NextChar(text, at)).step;
  return w;
}

// middle = the height at which the capital letters have their middle.
void DrawLetters(ImDrawList* draw, Face face, float size, float x, float middle, std::string_view text, ImU32 colour) {
  if (text.empty() || (colour >> IM_COL32_A_SHIFT) == 0u) return;
  const int px = Pixels(size);
  const Letters* l = For(face, px, text);
  if (!l) {
    draw->AddText(ImGui::GetFont(), static_cast<float>(px), {std::round(x), std::round(middle - static_cast<float>(px) * 0.5f)}, colour, text.data(), text.data() + text.size());
    return;
  }
  const float y = std::round(middle + l->cap * 0.5f);
  int count = 0;
  for (size_t at = 0; at < text.size();) count += l->glyphs.at(NextChar(text, at)).x1 != 0.0f ? 1 : 0;
  if (count == 0) return;
  draw->PushTexture(l->texture);
  draw->PrimReserve(count * 6, count * 4);
  for (size_t at = 0; at < text.size();) {
    const Glyph& g = l->glyphs.at(NextChar(text, at));
    if (g.x1 != 0.0f) draw->PrimRectUV({x + g.x0, y + g.y0}, {x + g.x1, y + g.y1}, {g.u0, g.v0}, {g.u1, g.v1}, colour);
    x += g.step;
  }
  draw->PopTexture();
}

// ---- Looks

struct Colours {
  ImU32 text, title, dim, accent, on_accent, line, track, knob, mark, play, on_play, solid, card;
  Face body, bold;
  float round, body_size;
};
constexpr Colours kColours[] = {
    {IM_COL32(220, 203, 160, 255), IM_COL32(246, 231, 187, 255), IM_COL32(176, 155, 112, 255), IM_COL32(217, 169, 63, 255), IM_COL32(26, 18, 6, 255), IM_COL32(109, 83, 37, 255),
     IM_COL32(84, 69, 42, 255), IM_COL32(246, 231, 187, 255), IM_COL32(217, 169, 63, 36), IM_COL32(214, 165, 60, 255), IM_COL32(26, 18, 6, 255), IM_COL32(20, 15, 10, 252), IM_COL32(0, 0, 0, 84),
     Face::kSerif, Face::kSerifBold, 1.0f, 15.0f},
    {IM_COL32(36, 22, 12, 255), IM_COL32(22, 12, 6, 255), IM_COL32(74, 46, 27, 255), IM_COL32(192, 16, 16, 255), IM_COL32(243, 226, 192, 255), IM_COL32(90, 58, 34, 170),
     IM_COL32(141, 110, 78, 255), IM_COL32(36, 22, 12, 255), IM_COL32(192, 16, 16, 28), IM_COL32(36, 22, 12, 255), IM_COL32(243, 226, 192, 255), IM_COL32(190, 168, 132, 255), IM_COL32(255, 242, 208, 30),
     Face::kSerif, Face::kSerifBold, 0.0f, 15.0f},
    {IM_COL32(217, 219, 227, 255), IM_COL32(255, 255, 255, 255), IM_COL32(148, 153, 168, 255), IM_COL32(236, 85, 96, 255), IM_COL32(20, 21, 27, 255), IM_COL32(255, 255, 255, 46),
     IM_COL32(255, 255, 255, 43), IM_COL32(255, 255, 255, 255), IM_COL32(236, 85, 96, 36), IM_COL32(255, 255, 255, 255), IM_COL32(20, 21, 27, 255), IM_COL32(18, 19, 26, 252), IM_COL32(255, 255, 255, 12),
     Face::kPlain, Face::kPlainBold, 5.0f, 14.0f},
};

enum class Icon { kPrev, kPlay, kPause, kNext, kShuffle, kRepeat, kSound, kNote, kFolder, kFind, kGear, kDown };

// Everything a widget needs, for the time of one Draw call.
struct Kit {
  Kit(Look l, float s, float a) : look(l), c(kColours[static_cast<size_t>(l)]), scale(s), alpha(a), draw(ImGui::GetWindowDrawList()) {}
  Look look;
  Colours c;
  float scale, alpha;
  ImDrawList* draw;
  bool row_starts = true;

  ImU32 In(ImU32 colour, float k = 1.0f) const {
    const auto a = static_cast<ImU32>(static_cast<float>(colour >> IM_COL32_A_SHIFT) * std::clamp(alpha * k, 0.0f, 1.0f));
    return (colour & ~IM_COL32_A_MASK) | a << IM_COL32_A_SHIFT;
  }
  float Px(float v) const { return v * scale; }
  float Body() const { return c.body_size * scale; }

  float Words(float x, float middle, std::string_view text, ImU32 colour, float size = 0.0f, bool bold = false, float align = 0.0f) const {
    if (size == 0.0f) size = Body();
    const Face face = bold ? c.bold : c.body;
    const float w = TextWidth(face, size, text);
    DrawLetters(draw, face, size, x - w * align, middle, text, In(colour));
    return w;
  }
  float Wide(std::string_view text, float size = 0.0f, bool bold = false) const { return TextWidth(bold ? c.bold : c.body, size == 0.0f ? Body() : size, text); }
  std::string Short(std::string_view text, float room, float size = 0.0f, bool bold = false) const {
    return Shorten(text, room, [&](std::string_view t) { return Wide(t, size, bold); });
  }

  void Draw(Icon icon, ImVec2 middle, float size, ImU32 colour) const;
  void Back(ImVec2 from, ImVec2 to, float strength) const;
  void Track(ImVec2 from, float width, float part, bool knob) const;
  void Medal(ImVec2 middle, float r, bool hot) const;

  // ---- Widgets. All of one height, in rows that go on in the next line when there is no room.
  float RowHigh() const { return Px(26.0f); }
  void Row() { row_starts = true; }
  void Place(float width, float gap = 8.0f) {
    if (!row_starts) {
      ImGui::SameLine(0.0f, Px(gap));
      if (ImGui::GetContentRegionAvail().x < width) ImGui::NewLine();
    }
    row_starts = false;
  }
  // An invisible button: the mouse, a finger or a controller can press it.
  static bool Hit(const char* id, ImVec2 size) { return ImGui::InvisibleButton(id, {std::max(size.x, 1.0f), std::max(size.y, 1.0f)}, ImGuiButtonFlags_EnableNav); }
  static bool Hot() { return ImGui::IsItemHovered() || ImGui::IsItemFocused(); }
  static void Tip(const char* text) {
    if (text && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("%s", text);
  }

  void Label(std::string_view text, bool dim = true, float room = 0.0f) {
    const std::string shown = room > 0.0f ? Short(text, room) : std::string(text);
    const float w = Wide(shown);
    Place(w);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy({w, RowHigh()});
    Words(at.x, at.y + RowHigh() * 0.5f, shown, dim ? c.dim : c.text);
  }
  bool Button(const char* id, std::string_view text, const char* tip = nullptr, bool strong = false, int icon = -1) {
    const float pad = Px(10.0f), pic = icon >= 0 ? Px(19.0f) : 0.0f, w = Wide(text) + pad * 2.0f + pic, h = RowHigh();
    Place(w);
    const bool pressed = Hit(id, {w, h});
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const bool hot = Hot();
    if (strong) draw->AddRectFilled(a, b, In(c.accent, hot ? 1.0f : 0.88f), Px(c.round));
    else if (hot) draw->AddRectFilled(a, b, In(c.mark), Px(c.round));
    if (!strong) draw->AddRect(a, b, In(hot ? c.accent : c.line), Px(c.round));
    const ImU32 ink = strong ? c.on_accent : c.text;
    if (icon >= 0) Draw(static_cast<Icon>(icon), {a.x + pad + Px(6.0f), (a.y + b.y) * 0.5f}, Px(13.0f), ink);
    Words(a.x + pad + pic, (a.y + b.y) * 0.5f, text, ink);
    Tip(tip);
    return pressed;
  }
  bool Link(const char* id, std::string_view text, const char* tip = nullptr) {
    const float w = Wide(text), h = RowHigh();
    Place(w, 14.0f);
    const bool pressed = Hit(id, {w, h});
    LinkLook(ImGui::GetItemRectMin(), w, h, text);
    Tip(tip);
    return pressed;
  }
  void LinkLook(ImVec2 a, float w, float h, std::string_view text) const {
    const bool hot = Hot();
    Words(a.x, a.y + h * 0.5f, text, hot ? c.accent : c.text);
    const float y = std::round(a.y + h * 0.5f + Body() * 0.62f);
    draw->AddLine({a.x, y}, {a.x + w, y}, In(hot ? c.accent : c.line));
  }
  bool Switch(const char* id, std::string_view text, bool on, const char* tip) {
    const float box = Px(26.0f), high = Px(14.0f), w = box + Px(7.0f) + Wide(text), h = RowHigh();
    Place(w, 14.0f);
    const bool pressed = Hit(id, {w, h});
    const ImVec2 a = ImGui::GetItemRectMin();
    const float middle = a.y + h * 0.5f, r = high * 0.5f;
    draw->AddRectFilled({a.x, middle - r}, {a.x + box, middle + r}, In(on ? c.accent : c.track), r);
    draw->AddCircleFilled({on ? a.x + box - r : a.x + r, middle}, r - Px(2.0f), In(look == Look::kParchment ? c.on_accent : c.knob));
    if (Hot()) draw->AddRect({a.x, middle - r}, {a.x + box, middle + r}, In(c.title), r);
    Words(a.x + box + Px(7.0f), middle, text, c.text);
    Tip(tip);
    return pressed;
  }
  // Buttons in one frame, one of them lit. Returns the one that was pressed, or -1.
  int Choice(const char* id, const char* const* names, const char* const* tips, int count, int lit, ImVec2 at, float high, float size, float pad, bool room_for_mouse) {
    int pressed = -1;
    float x = at.x;
    for (int i = 0; i < count; ++i) {
      const float w = Wide(names[i], size) + pad * 2.0f;
      bool hot = false;
      if (room_for_mouse) {
        ImGui::SetCursorScreenPos({x, at.y});
        ImGui::PushID(i);
        if (Hit(id, {w, high})) pressed = i;
        ImGui::PopID();
        hot = Hot();
        Tip(tips ? tips[i] : nullptr);
      }
      if (i == lit) draw->AddRectFilled({x, at.y}, {x + w, at.y + high}, In(c.accent), Px(c.round), count == 1 ? 0 : i == 0 ? ImDrawFlags_RoundCornersLeft : i == count - 1 ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone);
      else if (hot) draw->AddRectFilled({x, at.y}, {x + w, at.y + high}, In(c.mark));
      Words(x + pad, at.y + high * 0.5f, names[i], i == lit ? c.on_accent : c.text, size);
      x += w;
    }
    draw->AddRect(at, {x, at.y + high}, In(c.line), Px(c.round));
    return pressed;
  }
  float ChoiceWide(const char* const* names, int count, float size, float pad) const {
    float w = 0.0f;
    for (int i = 0; i < count; ++i) w += Wide(names[i], size) + pad * 2.0f;
    return w;
  }
  int ChoiceRow(const char* id, const char* const* names, const char* const* tips, int count, int lit) {
    const float w = ChoiceWide(names, count, Body(), Px(10.0f)), high = Px(23.0f);
    Place(w);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    const int pressed = Choice(id, names, tips, count, lit, {at.x, at.y + (RowHigh() - high) * 0.5f}, high, Body(), Px(10.0f), true);
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy({w, RowHigh()});
    return pressed;
  }
  bool IconButton(const char* id, Icon icon, ImVec2 middle, float size, bool lit, bool faint, const char* tip, bool takes_mouse, bool* pressed) const {
    bool hot = false;
    if (takes_mouse) {
      const float r = size * 0.95f;
      ImGui::SetCursorScreenPos({middle.x - r, middle.y - r});
      *pressed = Hit(id, {r * 2.0f, r * 2.0f});
      hot = Hot();
      Tip(tip);
    }
    Draw(icon, middle, size, hot ? c.title : lit ? c.accent : faint ? c.dim : c.text);
    if (lit) draw->AddRectFilled({middle.x - size * 0.72f, middle.y + size * 0.78f}, {middle.x + size * 0.72f, middle.y + size * 0.78f + Px(2.0f)}, In(c.accent));
    return hot;
  }
  // Dear ImGui's own slider (mouse, controller, keyboard), unseen, below a bar of ours.
  bool Slide(const char* id, float* value, float low, float high_value, ImVec2 at, float width, bool takes_mouse) const {
    const float high = Px(18.0f);
    bool changed = false;
    if (takes_mouse) {
      constexpr ImGuiCol kUnseen[] = {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Border};
      for (const ImGuiCol col : kUnseen) ImGui::PushStyleColor(col, 0u);
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, std::max(0.0f, (high - ImGui::GetFontSize()) * 0.5f)});
      ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 1.0f);
      ImGui::SetCursorScreenPos({at.x, at.y - high * 0.5f});
      ImGui::SetNextItemWidth(width);
      changed = ImGui::SliderFloat(id, value, low, high_value, "", ImGuiSliderFlags_NoInput);
      ImGui::PopStyleVar(2);
      ImGui::PopStyleColor(static_cast<int>(std::size(kUnseen)));
    }
    Track(at, width, high_value > low ? (*value - low) / (high_value - low) : 0.0f, true);
    return changed;
  }
  // A box that shows what is chosen and opens a list.
  bool BeginPick(const char* id, std::string_view shown, float width, const char* tip = nullptr) {
    Place(width);
    const float h = RowHigh();
    const bool pressed = Hit(id, {width, h});
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const bool hot = Hot();
    if (hot) draw->AddRectFilled(a, b, In(c.mark), Px(c.round));
    draw->AddRect(a, b, In(hot ? c.accent : c.line), Px(c.round));
    Words(a.x + Px(10.0f), a.y + h * 0.5f, Short(shown, width - Px(36.0f)), c.text);
    Draw(Icon::kDown, {b.x - Px(13.0f), a.y + h * 0.5f}, Px(10.0f), c.accent);
    Tip(tip);
    if (pressed) ImGui::OpenPopup(id);
    ImGui::SetNextWindowPos({a.x, b.y + 1.0f}, ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints({std::max(width, Px(200.0f)), 0.0f}, {std::max(width, Px(420.0f)), Px(340.0f)});
    if (!ImGui::BeginPopup(id)) return false;
    kept_ = draw;
    draw = ImGui::GetWindowDrawList();
    return true;
  }
  void EndPick() {
    ImGui::EndPopup();
    draw = kept_;
  }
  bool Option(int id, std::string_view text, bool chosen) {
    const float w = std::max(ImGui::GetContentRegionAvail().x, Wide(text) + Px(16.0f)), h = Px(24.0f);
    ImGui::PushID(id);
    const bool pressed = Hit("##option", {w, h});
    ImGui::PopID();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    if (chosen && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
    if (ImGui::IsRectVisible(a, b)) {
      if (Hot() || chosen) draw->AddRectFilled(a, b, In(c.mark));
      Words(a.x + Px(8.0f), (a.y + b.y) * 0.5f, text, chosen ? c.accent : c.text);
    }
    if (pressed) ImGui::CloseCurrentPopup();
    return pressed;
  }
  void Rule() const {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    draw->AddLine(at, {at.x + ImGui::GetContentRegionAvail().x, at.y}, In(c.line));
    ImGui::Dummy({1.0f, 1.0f});
  }
  void Progress(const Load& load, float width) {
    Place(width);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float h = RowHigh();
    ImGui::Dummy({width, h});
    draw->AddRectFilled(at, {at.x + width, at.y + h}, In(c.card), Px(c.round));
    draw->AddRectFilled(at, {at.x + width * std::clamp(load.part, 0.0f, 1.0f), at.y + h}, In(c.accent, 0.35f), Px(c.round));
    draw->AddRect(at, {at.x + width, at.y + h}, In(c.line), Px(c.round));
    Words(at.x + Px(10.0f), at.y + h * 0.5f, Short(load.words, width - Px(20.0f)), c.text);
  }
  void Paragraph(std::string_view text, bool dim = true) {
    const float room = ImGui::GetContentRegionAvail().x;
    std::string line;
    const auto put = [&] {
      const ImVec2 at = ImGui::GetCursorScreenPos();
      ImGui::Dummy({1.0f, Px(20.0f)});
      Words(at.x, at.y + Px(10.0f), line, dim ? c.dim : c.text);
    };
    for (size_t at = 0; at < text.size();) {
      const size_t to = std::min(text.find(' ', at), text.size());
      const std::string longer = line.empty() ? std::string(text.substr(at, to - at)) : line + " " + std::string(text.substr(at, to - at));
      if (!line.empty() && Wide(longer) > room) put(), line = std::string(text.substr(at, to - at));
      else line = longer;
      at = to + 1;
    }
    if (!line.empty()) put();
  }
  // A list with a frame of its own.
  void BeginList(const char* id) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
    const ImVec2 size(room.x, std::max(Px(120.0f), room.y));
    draw->AddRectFilled(at, {at.x + size.x, at.y + size.y}, In(c.card), Px(c.round));
    draw->AddRect(at, {at.x + size.x, at.y + size.y}, In(c.line), Px(c.round));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {Px(8.0f), Px(6.0f)});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
    kept_list_ = draw;
    draw = ImGui::GetWindowDrawList();
  }
  void EndList() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    draw = kept_list_;
  }
  bool Find(const char* id, const char* hint, char* text, size_t size, float least) {
    if (!row_starts) {
      ImGui::SameLine(0.0f, Px(8.0f));
      if (ImGui::GetContentRegionAvail().x < Px(least)) ImGui::NewLine();
    }
    row_starts = false;
    const float h = RowHigh(), w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {Px(26.0f), (h - ImGui::GetFontSize()) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, Px(c.round));
    ImGui::SetNextItemWidth(w);
    const bool changed = ImGui::InputTextWithHint(id, hint, text, size);
    ImGui::PopStyleVar(2);
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    draw->AddRect(a, b, In(ImGui::IsItemActive() ? c.accent : c.line), Px(c.round));
    Draw(Icon::kFind, {a.x + Px(13.0f), (a.y + b.y) * 0.5f}, Px(12.0f), c.dim);
    return changed;
  }

 private:
  ImDrawList* kept_ = nullptr;
  ImDrawList* kept_list_ = nullptr;
};

// On a grid of 16 x 16 round the middle.
void Kit::Draw(Icon icon, ImVec2 m, float size, ImU32 colour) const {
  const float k = size / 16.0f;
  const ImU32 ink = In(colour);
  const auto at = [&](float x, float y) { return ImVec2(m.x + (x - 8.0f) * k, m.y + (y - 8.0f) * k); };
  const auto box = [&](float x0, float y0, float x1, float y1) { draw->AddRectFilled(at(x0, y0), at(x1, y1), ink); };
  const auto line = [&](std::initializer_list<ImVec2> points, float thick = 1.6f) {
    for (const ImVec2& p : points) draw->PathLineTo(at(p.x, p.y));
    draw->PathStroke(ink, 0, std::max(1.0f, thick * k));
  };
  switch (icon) {
    case Icon::kPrev: box(2.5f, 3, 4.5f, 13), draw->AddTriangleFilled(at(13, 3), at(13, 13), at(5.5f, 8), ink); break;
    case Icon::kNext: box(11.5f, 3, 13.5f, 13), draw->AddTriangleFilled(at(3, 3), at(10.5f, 8), at(3, 13), ink); break;
    case Icon::kPlay: draw->AddTriangleFilled(at(4.5f, 2.5f), at(13.5f, 8), at(4.5f, 13.5f), ink); break;
    case Icon::kPause: box(4, 3, 7, 13), box(9, 3, 12, 13); break;
    case Icon::kShuffle:
      line({{1, 4}, {4, 4}, {10, 12}, {14, 12}}), line({{1, 12}, {4, 12}, {6, 9.4f}}), line({{8, 6.6f}, {10, 4}, {14, 4}});
      line({{12, 2}, {14, 4}, {12, 6}}), line({{12, 10}, {14, 12}, {12, 14}});
      break;
    case Icon::kRepeat:
      line({{3, 8}, {3, 4}, {13, 4}}), line({{11, 2}, {13, 4}, {11, 6}});
      line({{13, 8}, {13, 12}, {3, 12}}), line({{5, 10}, {3, 12}, {5, 14}});
      break;
    case Icon::kSound:
      box(1.5f, 6, 4.5f, 10), draw->AddQuadFilled(at(4.4f, 6), at(8, 3), at(8, 13), at(4.4f, 10), ink);
      for (const float r : {3.2f, 6.0f}) draw->PathArcTo(at(8.5f, 8), r * k, -0.85f, 0.85f, 10), draw->PathStroke(ink, 0, std::max(1.0f, 1.4f * k));
      break;
    case Icon::kNote:
      draw->AddEllipseFilled(at(4.3f, 12), {2.3f * k, 1.9f * k}, ink), draw->AddEllipseFilled(at(11.3f, 10.8f), {2.3f * k, 1.9f * k}, ink);
      box(5.4f, 3.5f, 6.8f, 12), box(12.3f, 2.3f, 13.7f, 10.8f);
      draw->AddQuadFilled(at(5.4f, 3.2f), at(13.7f, 1.6f), at(13.7f, 4.4f), at(5.4f, 6), ink);
      break;
    case Icon::kFolder: box(1.5f, 5, 14.5f, 13), box(1.5f, 3.2f, 7, 5.2f); break;
    case Icon::kFind: draw->AddCircle(at(7, 7), 4.2f * k, ink, 0, std::max(1.0f, 1.6f * k)), line({{10, 10}, {14, 14}}, 1.8f); break;
    case Icon::kGear:
      draw->AddCircle(at(8, 8), 3.6f * k, ink, 0, std::max(1.0f, 2.2f * k));
      for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * 0.7854f;
        line({{8 + std::cos(a) * 4.5f, 8 + std::sin(a) * 4.5f}, {8 + std::cos(a) * 7, 8 + std::sin(a) * 7}}, 1.8f);
      }
      break;
    case Icon::kDown: draw->AddTriangleFilled(at(2, 5), at(14, 5), at(8, 12), ink); break;
  }
}

// The board everything lies on.
void Kit::Back(ImVec2 a, ImVec2 b, float strength) const {
  if (look == Look::kModern) {
    draw->AddRectFilled(a, b, In(IM_COL32(18, 19, 26, 255), strength), Px(9.0f));
    draw->AddRect(a, b, In(IM_COL32(255, 255, 255, 30)), Px(9.0f));
    return;
  }
  if (look == Look::kBrass) {
    const ImU32 top = In(IM_COL32(31, 24, 17, 255), strength), low = In(IM_COL32(12, 9, 7, 255), strength);
    draw->AddRectFilledMultiColor(a, b, top, top, low, low);
    draw->AddRect(a, b, In(IM_COL32(192, 149, 63, 255)), 0.0f, 0, std::max(1.0f, std::round(scale)));
    const float in = std::round(Px(3.0f));
    draw->AddRect({a.x + in, a.y + in}, {b.x - in, b.y - in}, In(c.line));
    return;
  }
  draw->AddRectFilled(a, b, In(IM_COL32(186, 160, 122, 255)));
  if (F().art) {
    if (const book::Texture& page = F().art->Get("menu/left_page00.dds")) {
      // The empty middle of the page, as much of it as keeps its grain in proportion.
      const float w = b.x - a.x, h = b.y - a.y, k = std::min({page.w * 0.7f / w, page.h * 0.7f / h, 1.4f});
      const float u = w * k / page.w * 0.5f, v = h * k / page.h * 0.5f;
      draw->AddImage(page.id, a, b, {0.5f - u, 0.5f - v}, {0.5f + u, 0.5f + v}, In(IM_COL32_WHITE));
    }
  }
  draw->AddRectFilled(a, b, In(IM_COL32(255, 237, 192, 34)));
  for (int i = 0; i < 6; ++i) {  // darker towards the edges
    const float in = Px(static_cast<float>(i) * 1.6f + 1.0f);
    draw->AddRect({a.x + in, a.y + in}, {b.x - in, b.y - in}, In(IM_COL32(90, 53, 24, 60 - i * 10)), 0.0f, 0, Px(1.6f));
  }
  draw->AddRect(a, b, In(IM_COL32(74, 5, 5, 255)), 0.0f, 0, std::max(1.0f, std::round(Px(2.0f))));
}

void Kit::Track(ImVec2 from, float width, float part, bool knob) const {
  part = std::clamp(part, 0.0f, 1.0f);
  const float half = std::max(1.0f, Px(knob ? 1.5f : 1.0f)), y = std::round(from.y), x = from.x + 2.5f + (width - 5.0f) * part;
  draw->AddRectFilled({from.x, y - half}, {from.x + width, y + half}, In(c.track), half);
  if (part > 0.0f) draw->AddRectFilled({from.x, y - half}, {x, y + half}, In(c.accent), half);
  if (!knob) return;
  const float r = Px(4.6f);
  if (look == Look::kBrass) draw->AddQuadFilled({x - r, y}, {x, y - r}, {x + r, y}, {x, y + r}, In(c.knob));
  else draw->AddCircleFilled({x, y}, r, In(c.knob));
}

// The round button in the middle.
void Kit::Medal(ImVec2 m, float r, bool hot) const {
  if (look != Look::kBrass) {
    draw->AddCircleFilled(m, hot ? r * 1.06f : r, In(hot && look == Look::kParchment ? c.accent : c.play));
    return;
  }
  draw->AddCircleFilled(m, r + Px(1.2f), In(IM_COL32(58, 42, 15, 255)));
  constexpr int kRings = 9;
  for (int i = 0; i < kRings; ++i) {  // the light falls on it from the upper left
    const float t = static_cast<float>(i) / (kRings - 1), k = 1.0f - t * 0.88f;
    const auto mix = [&](int from, int to) { return static_cast<int>(static_cast<float>(from) + static_cast<float>(to - from) * t); };
    draw->AddCircleFilled({m.x - r * 0.26f * t, m.y - r * 0.34f * t}, r * k, In(IM_COL32(mix(186, 250), mix(136, 226), mix(40, 154), hot ? 255 : 246)));
  }
}

constexpr const char* kSources[] = {"Custom", "HoD + DLC", "Both"};
constexpr const char* kSourceTips[] = {
    "Play, Next, Prev, Shuffle and the next song use only your music/ folder.",
    "Play, Next, Prev, Shuffle and the next song use only HoD's own soundtrack + DLC songs.\nHoD songs loop in the game's player; the jukebox moves on after the time set under\nF6 > Jukebox > Player.",
    "Your music/ folder and HoD's soundtrack + DLC together (in order: your songs, then\nHoD's; with Shuffle, one mixed pool)."};
constexpr const char* kShuffleTip = "Shuffle: every song plays once before any song repeats. Numpad 7.";
constexpr const char* kRepeatTip = "Repeat this song. Off: the next song starts when it ends. Numpad 9.";
constexpr const char* kPinnedTip = "This song was set for this stage or boss (or is locked), so it always repeats.";
constexpr const char* kGameTip = "Stop the jukebox and go back to HoD's own music.";

// The parts both players share; the position of the seek bar moves only when it is let go: no burst of seeks (and lobby packets) while dragging.
struct Seeking {
  bool held = false;
  float to = 0.0f;
};
void SeekBar(const Kit& k, const Player& p, Seeking& s, float x, float width, float y, float size, bool takes_mouse, Press& out) {
  float value = s.held ? s.to : p.pos;
  const float side = std::max(k.Wide("0:00", size), k.Wide(Clock(p.len), size)) + k.Px(8.0f);
  k.Slide("##seek", &value, 0.0f, p.len, {x + side, y}, width - side * 2.0f, takes_mouse);
  if (takes_mouse && ImGui::IsItemActive()) {
    s.held = true, s.to = value;
  } else if (s.held) {
    s.held = false;
    out = {Do::kSeek, s.to};
  }
  k.Words(x, y, Clock(value), k.c.dim, size);
  k.Words(x + width, y, Clock(p.len), k.c.dim, size, false, 1.0f);
}
void Transport(const Kit& k, const Player& p, float middle_x, float y, float r, float apart, float icon, bool takes_mouse, Press& out) {
  bool pressed = false;
  k.IconButton("##prev", Icon::kPrev, {middle_x - apart, y}, icon, false, false, "Previous song (Numpad 4)", takes_mouse, &pressed);
  if (pressed) out = {Do::kPrev}, pressed = false;
  bool hot = false;
  if (takes_mouse) {
    ImGui::SetCursorScreenPos({middle_x - r, y - r});
    if (Kit::Hit("##play", {r * 2.0f, r * 2.0f})) out = {Do::kPlayPause};
    hot = Kit::Hot();
    Kit::Tip(p.playing ? "Pause (Numpad 5)" : "Play (Numpad 5)");
  }
  k.Medal({middle_x, y}, r, hot);
  k.Draw(p.playing ? Icon::kPause : Icon::kPlay, {middle_x + (p.playing ? 0.0f : r * 0.08f), y}, r * 0.95f, k.c.on_play);
  k.IconButton("##next", Icon::kNext, {middle_x + apart, y}, icon, false, false, "Next song (Numpad 6 or F10)", takes_mouse, &pressed);
  if (pressed) out = {Do::kNext};
}
void Toggles(const Kit& k, const Player& p, float x, float y, float apart, float icon, bool takes_mouse, Press& out) {
  bool pressed = false;
  k.IconButton("##shuffle", Icon::kShuffle, {x, y}, icon, p.shuffle, true, kShuffleTip, takes_mouse, &pressed);
  if (pressed) out = {Do::kShuffle}, pressed = false;
  k.IconButton("##repeat", Icon::kRepeat, {x + apart, y}, icon, p.repeat || p.pinned, true, p.pinned ? kPinnedTip : kRepeatTip, takes_mouse, &pressed);
  if (pressed) out = {Do::kRepeat};
}
bool Volume(const Kit& k, const Player& p, float x, float width, float y, float icon, float size, bool takes_mouse, Press& out) {
  k.Draw(Icon::kSound, {x + icon * 0.5f, y}, icon, k.c.text);
  float value = static_cast<float>(p.volume);
  const float side = k.Wide("100", size) + k.Px(7.0f), from = x + icon + k.Px(6.0f);
  const bool changed = k.Slide("##volume", &value, 0.0f, 100.0f, {from, y}, x + width - side - from, takes_mouse);
  const bool held = takes_mouse && ImGui::IsItemActive();
  if (takes_mouse) Kit::Tip("Volume of the jukebox (Numpad 8 / 2)");
  if (changed && std::lround(value) != p.volume) out = {Do::kVolume, std::round(value)};
  k.Words(x + width, y, std::to_string(p.volume), k.c.dim, size, false, 1.0f);
  return held;
}

}  // namespace

void SetTypefaces(const std::string& serif, const std::string& plain, const std::string& plain_bold) { F().first = {serif, plain, plain_bold}; }

void Prepare(book::Art* art) {
  Fonts& f = F();
  if (art != f.art) f.baked.clear();  // their textures went with it
  f.art = art;
  if (!art || f.read) return;
  f.read = true;
  if (art->read) {
    const game_art::Bytes arc = art->read("arc/font.arc");
    constexpr const char* kFiles[2][2] = {{"04arrab.kbf", "/arrab.0.dds"}, {"03mlscv.kbf", "/mlscv.0.dds"}};
    for (size_t i = 0; i < f.game.size(); ++i) f.game[i] = game_art::ReadFont(game_art::FromArc(arc, kFiles[i][0]), game_art::FromArc(arc, kFiles[i][1]));
  }
  const auto one_of = [](std::initializer_list<std::string> paths) {
    for (const std::string& path : paths) {
      if (game_art::Bytes bytes = ReadFile(path); !bytes.empty()) return bytes;
    }
    return game_art::Bytes{};
  };
  const std::string windows = "C:\\Windows\\Fonts\\";
  f.files[0] = one_of({f.first[0], windows + "georgia.ttf", windows + "times.ttf"});
  f.files[1] = one_of({f.first[0], windows + "georgiab.ttf", windows + "timesbd.ttf"});
  f.files[2] = one_of({f.first[1], windows + "segoeui.ttf", windows + "arial.ttf"});
  f.files[3] = one_of({f.first[2], windows + "seguisb.ttf", windows + "arialbd.ttf"});
}

void Clear() {
  F().baked.clear();
  F().art = nullptr;
}

// ---- The player on the screen

ImVec2 PlayerSize(bool all, bool hint, float scale) {
  return {std::round(290.0f * scale), std::round((all ? (hint ? 137.0f : 119.0f) : 46.0f) * scale)};
}

Press DrawPlayer(const Player& p, Look look, bool all, float scale, float alpha, bool takes_mouse, bool* held) {
  Kit k(look, scale, alpha);
  const ImVec2 a = ImGui::GetWindowPos(), b(a.x + ImGui::GetWindowWidth(), a.y + ImGui::GetWindowHeight());
  k.Back(a, b, 0.95f);
  Press out;
  static Seeking seeking;
  const float pad = k.Px(12.0f), x = a.x + pad, w = b.x - a.x - pad * 2.0f;
  const float small = k.Px(look == Look::kModern ? 12.0f : 13.5f), title = k.Px(look == Look::kModern ? 14.5f : 17.0f);
  // First line: a note (or what stopped it), the song, and the time or whose music it is.
  const float y0 = a.y + k.Px(18.0f), after = x + k.Px(19.0f);
  k.Draw(p.paused ? Icon::kPause : Icon::kNote, {x + k.Px(6.0f), y0}, k.Px(12.5f), k.c.accent);
  std::string right = p.note;
  if (!all) right = p.len > 0.1f ? Clock(p.pos) + " / " + Clock(p.len) : p.note;
  if (right.empty() && p.paused) right = "Paused";
  right = k.Short(right, w * 0.42f, small);
  const float side = right.empty() ? 0.0f : k.Words(x + w, y0, right, k.c.dim, small, false, 1.0f) + k.Px(10.0f);
  k.Words(after, y0, k.Short(p.title, x + w - side - after, title, true), k.c.title, title, true);
  if (!all) {
    if (p.len > 0.1f) k.Track({x, a.y + k.Px(34.5f)}, w, p.pos / p.len, false);
    else k.Words(x, a.y + k.Px(33.5f), k.Short(p.sub, w, k.Px(12.0f)), k.c.dim, k.Px(12.0f));
    seeking.held = false;
    return out;
  }
  const float y1 = a.y + k.Px(40.0f), y2 = a.y + k.Px(67.0f), y3 = a.y + k.Px(98.0f);
  if (p.len > 0.1f) SeekBar(k, p, seeking, x, w, y1, small, takes_mouse, out);
  else k.Words(x, y1, k.Short(p.sub, w, small), k.c.dim, small), seeking.held = false;
  Transport(k, p, x + k.Px(42.0f), y2, k.Px(13.5f), k.Px(31.0f), k.Px(12.5f), takes_mouse, out);
  Toggles(k, p, x + k.Px(112.0f), y2, k.Px(29.0f), k.Px(13.0f), takes_mouse, out);
  const bool sound = Volume(k, p, x + k.Px(164.0f), w - k.Px(164.0f), y2, k.Px(13.0f), small, takes_mouse, out);
  const float high = k.Px(20.0f);
  // The game's letters are wider in some places than Windows': both parts of the last line have to fit.
  float last = small;
  while (last > k.Px(9.0f) && k.ChoiceWide(kSources, 3, last, k.Px(8.0f)) + k.Px(12.0f) + k.Wide("Game music", last) > w) last -= 0.5f;
  if (const int source = k.Choice("##source", kSources, kSourceTips, 3, p.source, {x, y3 - high * 0.5f}, high, last, k.Px(8.0f), takes_mouse); source >= 0) out = {Do::kSource, static_cast<float>(source)};
  if (p.ours) {
    const char* words = "Game music";
    const float wide = k.Wide(words, last);
    if (takes_mouse) {
      ImGui::SetCursorScreenPos({x + w - wide, y3 - high * 0.5f});
      if (Kit::Hit("##game", {wide, high})) out = {Do::kGameMusic};
      Kit::Tip(kGameTip);
    }
    const bool hot = takes_mouse && Kit::Hot();
    k.Words(x + w - wide, y3, words, hot ? k.c.accent : k.c.text, last);
    const float under = std::round(y3 + small * 0.62f);
    k.draw->AddLine({x + w - wide, under}, {x + w, under}, k.In(hot ? k.c.accent : k.c.line));
  }
  if (p.mouse_hint) k.Words(x, a.y + k.Px(121.0f), "Numpad + gives the mouse back to the game", k.c.accent, small);
  if (held) *held = seeking.held || sound;
  return out;
}

// ---- The Jukebox tab

namespace {

bool Has(std::string_view text, std::string_view part) {
  const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
  return part.empty() || std::search(text.begin(), text.end(), part.begin(), part.end(), [&](char a, char b) { return low(a) == low(b); }) != text.end();
}

// Dear ImGui's own parts (text boxes, scroll bars, pop-up lists, the controller's frame) in the look's colours.
class ImGuiColours {
 public:
  explicit ImGuiColours(const Colours& c) {
    const std::pair<ImGuiCol, ImU32> all[] = {
        {ImGuiCol_Text, c.text}, {ImGuiCol_TextDisabled, c.dim}, {ImGuiCol_PopupBg, c.solid}, {ImGuiCol_Border, c.line}, {ImGuiCol_FrameBg, c.card},
        {ImGuiCol_FrameBgHovered, c.mark}, {ImGuiCol_FrameBgActive, c.mark}, {ImGuiCol_ScrollbarBg, 0u}, {ImGuiCol_ScrollbarGrab, c.track},
        {ImGuiCol_ScrollbarGrabHovered, c.accent}, {ImGuiCol_ScrollbarGrabActive, c.accent}, {ImGuiCol_NavCursor, c.accent}, {ImGuiCol_TextSelectedBg, c.mark},
        {ImGuiCol_ChildBg, 0u}};
    for (const auto& [col, colour] : all) ImGui::PushStyleColor(col, colour), ++count_;
  }
  ~ImGuiColours() { ImGui::PopStyleColor(count_); }
  ImGuiColours(const ImGuiColours&) = delete;
  ImGuiColours& operator=(const ImGuiColours&) = delete;

 private:
  int count_ = 0;
};

// The song that plays, with everything one presses often.
void Deck(Kit& k, const Tab& t, Press& out) {
  static Seeking seeking;
  const Player& p = t.now;
  const float w = ImGui::GetContentRegionAvail().x, high = k.Px(110.0f), pad = k.Px(14.0f);
  const ImVec2 a = ImGui::GetCursorScreenPos();
  k.draw->AddRectFilled(a, {a.x + w, a.y + high}, k.In(k.c.card), k.Px(k.c.round * 1.6f));
  k.draw->AddRect(a, {a.x + w, a.y + high}, k.In(k.c.line), k.Px(k.c.round * 1.6f));
  const float x = a.x + pad, in = w - pad * 2.0f, y0 = a.y + k.Px(22.0f), y1 = a.y + k.Px(51.0f), y2 = a.y + k.Px(83.0f), title = k.Px(k.look == Look::kModern ? 19.0f : 21.0f);
  k.Draw(p.paused ? Icon::kPause : Icon::kNote, {x + k.Px(7.0f), y0}, k.Px(15.0f), k.c.accent);
  const std::string right = k.Short(p.note.empty() && p.paused ? "Paused" : p.note, in * 0.4f);
  const float side = right.empty() ? 0.0f : k.Words(x + in, y0, right, k.c.dim, 0.0f, false, 1.0f) + k.Px(12.0f), after = x + k.Px(24.0f);
  k.Words(after, y0, k.Short(p.title, x + in - side - after, title, true), k.c.title, title, true);
  if (p.len > 0.1f) SeekBar(k, p, seeking, x, in, y1, k.Body(), true, out);
  else k.Words(x, y1, k.Short(p.sub, in), k.c.dim), seeking.held = false;
  Toggles(k, p, x + k.Px(10.0f), y2, k.Px(31.0f), k.Px(15.0f), true, out);
  const float sound = std::min(k.Px(150.0f), in * 0.32f);
  Transport(k, p, x + std::min(in * 0.5f, in - sound - k.Px(62.0f)), y2, k.Px(17.0f), k.Px(37.0f), k.Px(15.0f), true, out);
  Volume(k, p, x + in - sound, sound, y2, k.Px(15.0f), k.Body(), true, out);
  ImGui::SetCursorScreenPos(a);
  ImGui::Dummy({w, high});
}

void Songs(Kit& k, const Tab& t, TabState& state, int list, Press& out) {
  const auto& songs = t.songs[list];
  k.Row();
  if (list == kMine) {
    if (k.Button("##folder", "Open folder", t.folder.c_str(), false, static_cast<int>(Icon::kFolder))) out = {Do::kOpenFolder};
    if (k.Button("##rescan", "Rescan", "Look for new songs in the folder.")) out = {Do::kRescan};
  }
  if (!songs.empty()) {
    if (k.Button("##on", "All on", "Put every song of this list in the shuffle.")) out = {Do::kAllOn, 0.0f, -1, list};
    if (k.Button("##off", "All off", "Take every song of this list out of the shuffle.")) out = {Do::kAllOff, 0.0f, -1, list};
  }
  char* find = state.find[list];
  k.Find(list == kMine ? "##find_mine" : "##find_hod", list == kMine ? "Search my music" : "Search HoD and DLC songs", find, sizeof(state.find[list]), 130.0f);
  int in_shuffle = 0;
  for (const Song& s : songs) in_shuffle += s.shuffled ? 1 : 0;
  if (!songs.empty()) k.Paragraph("In the shuffle: " + std::to_string(in_shuffle) + " of " + std::to_string(songs.size()) + ". The arrows on the left put a song in or take it out.");
  k.BeginList("##songs");
  if (songs.empty()) {
    if (list == kMine) {
      k.Paragraph("No songs of your own yet.", false);
      k.Paragraph("Press Open folder, drop in .mp3, .wav, .flac or .ogg files (folders inside it work too), then press Rescan.");
      k.Paragraph("Friends' songs are under Lobby songs, and Sync with lobby plays yours for everybody.");
    } else {
      k.Paragraph("The game hasn't loaded its list of songs yet. Go past the title screen.");
    }
  }
  const float high = k.Px(26.0f), box = k.Px(30.0f), wide = ImGui::GetContentRegionAvail().x;
  for (int i = 0; i < static_cast<int>(songs.size()); ++i) {
    const Song& s = songs[static_cast<size_t>(i)];
    if (!Has(s.name, find) && !Has(s.tag, find)) continue;
    ImGui::PushID(i);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool seen = ImGui::IsRectVisible(at, {at.x + wide, at.y + high});
    if (Kit::Hit("##tick", {box, high})) out = {Do::kTick, s.shuffled ? 0.0f : 1.0f, i, list};
    const bool tick_hot = Kit::Hot();
    Kit::Tip(s.shuffled ? "In the shuffle. Press to leave it out." : "Not in the shuffle. Press to put it in.");
    ImGui::SameLine(0.0f, 0.0f);
    if (Kit::Hit("##play_song", {std::max(1.0f, wide - box), high})) out = {Do::kPlaySong, 0.0f, i, list};
    if (seen) {
      if (s.playing || Kit::Hot()) k.draw->AddRectFilled({at.x + box, at.y}, {at.x + wide, at.y + high}, k.In(k.c.mark));
      const float middle = at.y + high * 0.5f;
      if (s.shuffled || tick_hot) k.Draw(Icon::kShuffle, {at.x + box * 0.5f, middle}, k.Px(13.0f), s.shuffled ? k.c.accent : k.c.dim);
      else k.draw->AddCircleFilled({at.x + box * 0.5f, middle}, k.Px(1.8f), k.In(k.c.dim));
      float room = wide - box - k.Px(16.0f);
      const std::string_view right = s.playing ? std::string_view("Playing") : s.tag;
      if (list == kHod || s.playing) room -= k.Words(at.x + wide - k.Px(8.0f), middle, right, k.c.dim, k.Body() * 0.88f, false, 1.0f) + k.Px(10.0f);
      k.Words(at.x + box + k.Px(8.0f), middle, k.Short(s.name, room), s.playing ? k.c.accent : k.c.text);
    }
    ImGui::PopID();
  }
  k.EndList();
}

void Overrides(Kit& k, const Tab& t, Press& out) {
  k.Row();
  if (k.Button("##clear", "Clear all", "Every place plays the game's own music again.")) out = {Do::kClearOverrides};
  k.Label("Pick a song for a place in the game.");
  if (t.play_mode != 0) k.Paragraph("These only play while the playback mode is \"" + std::string(t.play_modes.empty() ? "" : t.play_modes[0]) + "\".");
  k.BeginList("##slots");
  const float names = k.Px(130.0f);
  for (int i = 0; i < static_cast<int>(t.slots.size()); ++i) {
    const Slot& s = t.slots[static_cast<size_t>(i)];
    ImGui::PushID(i);
    if (!s.heading.empty()) {
      k.Row();
      ImGui::Dummy({1.0f, k.Px(6.0f)});
      const ImVec2 at = ImGui::GetCursorScreenPos();
      ImGui::Dummy({1.0f, k.Px(24.0f)});
      k.Words(at.x, at.y + k.Px(12.0f), s.heading, k.c.title, 0.0f, true);
    }
    const ImVec2 at = ImGui::GetCursorScreenPos();
    k.Words(at.x + k.Px(8.0f), at.y + k.RowHigh() * 0.5f, k.Short(s.name, names - k.Px(12.0f)), k.c.text);
    ImGui::SetCursorScreenPos({at.x + names, at.y});
    k.Row();
    const float width = std::min(k.Px(340.0f), ImGui::GetContentRegionAvail().x - k.Px(4.0f));
    if (k.BeginPick("##song", s.song.empty() ? "The game's own" : s.song, std::max(k.Px(120.0f), width))) {
      if (k.Option(-1, "The game's own", s.song.empty())) out = {Do::kOverride, 0.0f, -1, kMine, i};
      for (const int list : {kMine, kHod}) {
        if (t.songs[list].empty()) continue;
        k.Rule();
        k.Row();
        k.Label(list == kMine ? "My music" : "HoD + DLC");
        for (int n = 0; n < static_cast<int>(t.songs[list].size()); ++n) {
          const std::string_view name = t.songs[list][static_cast<size_t>(n)].name;
          if (k.Option(list * 100000 + n, name, !s.song.empty() && name == s.song)) out = {Do::kOverride, 0.0f, n, list, i};
        }
      }
      k.EndPick();
    }
    ImGui::Dummy({1.0f, k.Px(3.0f)});
    ImGui::PopID();
  }
  k.EndList();
}

void Lobby(Kit& k, const Tab& t, TabState& state, Press& out) {
  k.Row();
  if (k.Button("##refresh", "Refresh")) out = {Do::kRefreshLobby};
  if (t.missing > 0 && k.Button("##all", "Download all missing (" + std::to_string(t.missing) + ")", "Save every song you don't have to your music/ folder.")) out = {Do::kFetchAll};
  k.Find("##find_lobby", "Search songs or friends", state.find[2], sizeof(state.find[2]), 130.0f);
  k.BeginList("##lobby");
  if (!t.online) k.Paragraph("Join an online co-op room to see and download friends' songs.");
  else if (t.lobby.empty()) k.Paragraph("No shared songs from your teammates yet. Press Refresh to ask again.");
  const float high = k.Px(28.0f), wide = ImGui::GetContentRegionAvail().x, box = k.Wide("Download") + k.Px(20.0f);
  for (int i = 0; i < static_cast<int>(t.lobby.size()); ++i) {
    const LobbySong& s = t.lobby[static_cast<size_t>(i)];
    if (!Has(s.name, state.find[2]) && !Has(s.from, state.find[2])) continue;
    ImGui::PushID(i);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float middle = at.y + high * 0.5f;
    if (s.got == Got::kNo) {
      ImGui::SetCursorScreenPos({at.x, at.y + k.Px(1.0f)});
      k.Row();
      if (k.Button("##get", "Download")) out = {Do::kFetchLobby, 0.0f, i};
    } else {
      k.Words(at.x + k.Px(10.0f), middle, s.got == Got::kOwned ? "Owned" : s.got == Got::kSaving ? "Saving" : "Queued", s.got == Got::kOwned ? k.c.dim : k.c.accent);
    }
    char size[32];
    std::snprintf(size, sizeof(size), "%.1f MB", static_cast<double>(s.mb));
    const std::string right = k.Short(s.from, wide * 0.3f) + ", " + size;
    const float side = k.Words(at.x + wide - k.Px(8.0f), middle, right, k.c.dim, k.Body() * 0.88f, false, 1.0f);
    k.Words(at.x + box + k.Px(12.0f), middle, k.Short(s.name, wide - box - side - k.Px(34.0f)), k.c.text);
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy({wide, high});
    ImGui::PopID();
  }
  k.EndList();
}

void PlayerPage(Kit& k, const Tab& t, Press& out) {
  constexpr const char* kModes[] = {"Off", "Always", "While a jukebox song plays", "Pop up on song change"};
  k.BeginList("##player");
  k.Row();
  k.Label("Look", false);
  if (const int look = k.ChoiceRow("##look", kLookNames, nullptr, static_cast<int>(Look::kCount), static_cast<int>(t.look)); look >= 0) out = {Do::kLook, static_cast<float>(look)};
  ImGui::Dummy({1.0f, k.Px(8.0f)});
  k.Row();
  k.Label("Show the small player", false);
  if (k.BeginPick("##mode", kModes[std::clamp(t.mini_mode, 0, 3)], k.Px(220.0f))) {
    for (int i = 0; i < 4; ++i) {
      if (k.Option(i, kModes[i], i == t.mini_mode)) out = {Do::kMiniMode, static_cast<float>(i)};
    }
    k.EndPick();
  }
  ImGui::Dummy({1.0f, k.Px(8.0f)});
  k.Row();
  k.Label("HoD songs: next song after", false);
  k.Place(k.Px(210.0f));
  const ImVec2 at = ImGui::GetCursorScreenPos();
  float seconds = static_cast<float>(t.hod_seconds);
  ImGui::BeginGroup();
  if (k.Slide("##hod", &seconds, 0.0f, 600.0f, {at.x, at.y + k.RowHigh() * 0.5f}, k.Px(150.0f), true)) {
    const int value = seconds < 15.0f ? 0 : std::max(static_cast<int>(seconds) / 15 * 15, 30);
    if (value != t.hod_seconds) out = {Do::kHodSeconds, static_cast<float>(value)};
  }
  Kit::Tip("HoD's own songs loop inside the game's player and never end by themselves.\nThe jukebox moves on after this long. Songs picked for a stage or boss, or locked, always loop.");
  ImGui::EndGroup();
  k.Words(at.x + k.Px(162.0f), at.y + k.RowHigh() * 0.5f, t.hod_seconds <= 0 ? std::string("never") : Clock(static_cast<float>(t.hod_seconds)), k.c.dim);
  ImGui::SetCursorScreenPos(at);
  ImGui::Dummy({k.Px(210.0f), k.RowHigh()});
  ImGui::Dummy({1.0f, k.Px(8.0f)});
  k.Paragraph("The small player shows the song and its time. It opens to all its buttons with the mouse on it, after one of its keys, and while F6 is open.");
  k.Paragraph("Numpad 5 play or pause, 4 and 6 previous and next (F10 too), 8 and 2 volume, 7 shuffle, 9 repeat, 0 show or hide it, + gives it the mouse and back.");
  k.Paragraph("Move or resize it with F6 > HUD > Unlock layout. Keys: bind_music_* in harmonyrecomp.toml. All of this is only on your screen.");
  k.EndList();
}

}  // namespace

std::vector<Press> DrawTab(const Tab& t, TabState& state) {
  std::vector<Press> presses;
  Press out;
  const auto next = [&] {
    if (out.what != Do::kNothing) presses.push_back(out);
    out = {};
  };
  const ImGuiColours colours(kColours[static_cast<size_t>(t.look)]);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 12.0f});
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8.0f, 6.0f});
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
  const ImVec2 room = ImGui::GetContentRegionAvail();
  // The list at its lower end needs some height: in a small window the whole page scrolls.
  if (ImGui::BeginChild("##jukebox", room, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened)) {
    Kit k(t.look, 1.0f, 1.0f);
    const ImVec2 a = ImGui::GetWindowPos();
    k.Back(a, {a.x + ImGui::GetWindowWidth(), a.y + ImGui::GetWindowHeight()}, 1.0f);

    if (!t.where.empty()) k.Row(), k.Label(t.where, true, ImGui::GetContentRegionAvail().x);
    Deck(k, t, out);
    next();
    k.Row();
    if (t.can_save && k.Button("##save", "Save this song to my music", "Keeps this shared song in your music/ folder.", true)) out = {Do::kSaveSong};
    if (t.can_fetch && k.Button("##fetch", "Download this song", "Saves the song your friend is playing to your music/ folder.", true)) out = {Do::kFetchSong};
    next();
    if (t.sync.on) k.Row(), k.Progress(t.sync, ImGui::GetContentRegionAvail().x);
    if (t.save.on) {
      k.Row();
      k.Progress(t.save, ImGui::GetContentRegionAvail().x - k.Wide("Cancel") - k.Px(30.0f));
      if (k.Button("##cancel", "Cancel")) out = {Do::kCancelSave};
      next();
    }

    k.Row();
    k.Label("Play from");
    if (const int source = k.ChoiceRow("##source", kSources, kSourceTips, 3, t.now.source); source >= 0) out = {Do::kSource, static_cast<float>(source)};
    next();
    if (k.Link("##game", "Game music", kGameTip)) out = {Do::kGameMusic};
    const int mode = std::clamp(t.play_mode, 0, std::max(0, static_cast<int>(t.play_modes.size()) - 1));
    if (!t.play_modes.empty() && k.BeginPick("##mode", t.play_modes[static_cast<size_t>(mode)], std::min(k.Px(280.0f), ImGui::GetContentRegionAvail().x), "Playback mode")) {
      for (int i = 0; i < static_cast<int>(t.play_modes.size()); ++i) {
        if (k.Option(i, t.play_modes[static_cast<size_t>(i)], i == mode)) out = {Do::kPlayMode, static_cast<float>(i)};
      }
      k.EndPick();
    }
    next();
    k.Rule();
    k.Row();
    if (k.Switch("##sync", "Sync with lobby", t.lobby_sync,
                 "Everybody in the room who has this on hears the same song at the same moment.\nJoining a room drops you into its song. Any of them can change the music for all."))
      out = {Do::kLobbySync, t.lobby_sync ? 0.0f : 1.0f};
    next();
    if (k.Switch("##share", "Share my songs", t.lobby_share,
                 "Lets teammates hear and download the songs in your music/ folder (up to 25 MB each),\nand you theirs. Off: your folder stays private."))
      out = {Do::kLobbyShare, t.lobby_share ? 0.0f : 1.0f};
    next();
    if (!t.room.empty()) k.Label(t.room);
    if (t.cached > 0 && !t.room.empty() && k.Link("##clear_cache", "Clear cache", "Deletes the friends' songs kept for playing along. Your music/ folder is not touched.")) out = {Do::kClearCache};
    next();
    k.Rule();

    // The pages below.
    const std::string names[] = {"My music", "HoD + DLC", "Stage and boss songs", "Lobby songs", "Player"};
    const std::string counts[] = {std::to_string(t.songs[kMine].size()), std::to_string(t.songs[kHod].size()), "", std::to_string(t.lobby.size()), ""};
    state.opened_lobby = false;
    k.Row();
    for (int i = 0; i < 5; ++i) {
      const bool on = static_cast<int>(state.page) == i;
      const float count = counts[i].empty() ? 0.0f : k.Wide(counts[i], k.Body() * 0.86f) + k.Px(5.0f), w = k.Wide(names[i]) + count + (i == 4 ? k.Px(19.0f) : 0.0f);
      k.Place(w, 18.0f);
      ImGui::PushID(i);
      if (Kit::Hit("##page", {w, k.RowHigh()})) {
        state.opened_lobby = i == static_cast<int>(Page::kLobby) && !on;
        state.page = static_cast<Page>(i);
      }
      ImGui::PopID();
      const ImVec2 at = ImGui::GetItemRectMin();
      const float middle = at.y + k.RowHigh() * 0.5f - k.Px(1.0f);
      const ImU32 ink = on || Kit::Hot() ? k.c.title : k.c.dim;
      float x = at.x;
      if (i == 4) k.Draw(Icon::kGear, {x + k.Px(6.0f), middle}, k.Px(13.0f), ink), x += k.Px(19.0f);
      x += k.Words(x, middle, names[i], ink);
      if (!counts[i].empty()) k.Words(x + k.Px(5.0f), middle, counts[i], k.c.dim, k.Body() * 0.86f);
      if (on) k.draw->AddRectFilled({at.x, at.y + k.RowHigh() - k.Px(2.0f)}, {at.x + w, at.y + k.RowHigh()}, k.In(k.c.accent));
    }
    switch (state.page) {
      case Page::kMine: Songs(k, t, state, kMine, out); break;
      case Page::kHod: Songs(k, t, state, kHod, out); break;
      case Page::kOverrides: Overrides(k, t, out); break;
      case Page::kLobby: Lobby(k, t, state, out); break;
      case Page::kPlayer: PlayerPage(k, t, out); break;
    }
    next();
  }
  ImGui::EndChild();
  ImGui::PopStyleVar(3);
  return presses;
}

}  // namespace harmony::jukebox_view
