// See player_cards_view.h.

#include "player_cards_view.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
#include <string_view>

namespace harmony::player_cards {
namespace {

constexpr ImU32 kGoldFrame = IM_COL32(196, 146, 60, 255);
constexpr float kCorner = 3.5f;  // of the paper

ImU32 Colour(const Rgb& c, float light, float alpha) {
  const auto part = [&](uint8_t v) { return static_cast<int>(std::lround(static_cast<float>(v) * light)); };
  return IM_COL32(part(c.r), part(c.g), part(c.b), static_cast<int>(std::lround(255.0f * alpha)));
}
Rgb Half(const Rgb& c) { return {static_cast<uint8_t>(c.r / 2), static_cast<uint8_t>(c.g / 2), static_cast<uint8_t>(c.b / 2)}; }

// The left side of the art is a little darker, so that the names stand out.
float Shade(float x) {
  constexpr float kFrom = 128.0f, kTo = 172.0f, kDark = 0.78f;
  const float t = std::clamp((x - kFrom) / (kTo - kFrom), 0.0f, 1.0f);
  return kDark + (1.0f - kDark) * t * t * (3.0f - 2.0f * t);
}

// The art on a card's paper with round corners. `holes`: the portrait and the status boxes stay open.
void DrawArt(ImDrawList* draw, ImTextureID art, ImVec2 at, ImVec2 unit, bool holes, float light, float alpha) {
  const auto x_at = [&](float x) { return std::round(at.x + x * unit.x); };
  const auto y_at = [&](float y) { return std::round(at.y + y * unit.y); };
  constexpr float kArtW = 213.0f, kArtH = 84.0f;
  const auto colour = [&](float x) {
    const int v = static_cast<int>(std::lround(255.0f * light * Shade(x)));
    return IM_COL32(v, v, v, static_cast<int>(std::lround(255.0f * alpha)));
  };
  const auto piece = [&](float x0, float y0, float x1, float y1) {  // in steps, where the shade changes
    constexpr float kStops[] = {128.0f, 139.0f, 150.0f, 161.0f, 172.0f};
    float from = x0;
    const auto quad = [&](float a, float b) {
      if (x_at(b) <= x_at(a) || y_at(y1) <= y_at(y0)) return;
      const int first = draw->VtxBuffer.Size;
      draw->AddImage(art, {x_at(a), y_at(y0)}, {x_at(b), y_at(y1)}, {a / kArtW, y0 / kArtH}, {b / kArtW, y1 / kArtH});
      for (int i = first; i < draw->VtxBuffer.Size; ++i) {
        ImDrawVert& v = draw->VtxBuffer[i];
        v.col = colour(v.pos.x < (x_at(a) + x_at(b)) * 0.5f ? a : b);
      }
    };
    for (const float stop : kStops) {
      if (stop <= from || stop >= x1) continue;
      quad(from, stop);
      from = stop;
    }
    quad(from, x1);
  };
  const auto band = [&](float y0, float y1) {
    // How far the round corners cut in
    const float edge = std::min(y0, kCard.h - y1), in = edge >= kCorner ? 0.0f : kCorner - std::sqrt(std::max(0.0f, kCorner * kCorner - (kCorner - edge) * (kCorner - edge)));
    float from = in;
    if (holes) {
      for (const Box& hole : {kPortrait, kStatus}) {
        if (y0 < hole.y || y1 > hole.y + hole.h) continue;
        piece(from, y0, hole.x, y1);
        from = hole.x + hole.w;
      }
    }
    piece(from, y0, kCard.w - in, y1);
  };
  // Every height where something begins or ends
  constexpr float kStep = 0.5f;
  float cuts[24];
  int n = 0;
  for (float y = 0.0f; y < kCorner; y += kStep) cuts[n++] = y;
  for (const float y : {kCorner, kPortrait.y, kStatus.y, kStatus.y + kStatus.h}) cuts[n++] = y;
  for (float y = kCorner; y >= 0.0f; y -= kStep) cuts[n++] = kCard.h - y;
  cuts[n++] = kPortrait.y + kPortrait.h;
  std::sort(cuts, cuts + n);
  for (int i = 1; i < n; ++i) {
    if (cuts[i] > cuts[i - 1]) band(cuts[i - 1], cuts[i]);
  }
}

void DrawFrame(ImDrawList* draw, ImVec2 at, ImVec2 unit, float light, float alpha) {
  const float thick = std::max(1.0f, unit.x);
  const int a = static_cast<int>(std::lround(255.0f * alpha));
  const auto part = [&](int shift) { return static_cast<int>(static_cast<float>((kGoldFrame >> shift) & 0xFFu) * light); };
  draw->AddRect({at.x, at.y}, {at.x + kCard.w * unit.x, at.y + kCard.h * unit.y},
                IM_COL32(part(IM_COL32_R_SHIFT), part(IM_COL32_G_SHIFT), part(IM_COL32_B_SHIFT), a), kCorner * unit.x, 0, thick);
}

// ---- The sample cards of the tab ------------------------------------------------------

constexpr float kSampleW = 221.5f, kSampleH = 90.5f, kSampleX = 4.5f, kSampleY = 3.5f;  // with the white edge; where the paper begins in it

// Words in the game's letters, or the overlay's where its files are missing. `y` = the line they stand on, `cap` = how high a capital is.
void Letters(ImDrawList* draw, book::Art* game, book::Face face, std::string_view words, float x, float y, float cap, float room, float align,
             ImU32 colour, ImU32 edge, float edge_w) {
  if (words.empty()) return;
  const book::Art::Letters* l = game ? &game->Font(face) : nullptr;
  if (l && !l->texture) l = nullptr;
  if (l) {  // letters the game's font doesn't have here
    for (const char c : words) {
      if (static_cast<uint8_t>(c) >= 0x80u || (c != ' ' && !l->font.letters[static_cast<uint8_t>(c)].known)) l = nullptr;
      if (!l) break;
    }
  }
  const auto each = [&](auto&& put) {  // edge first
    if (edge_w > 0.0f) {
      constexpr float kAround[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
      for (const auto& d : kAround) put(d[0] * edge_w, d[1] * edge_w, edge);
    }
    put(0.0f, 0.0f, colour);
  };
  if (!l) {
    ImFont* font = ImGui::GetFont();
    float size = cap / 0.62f;
    const float wide = font->CalcTextSizeA(size, FLT_MAX, 0.0f, words.data(), words.data() + words.size()).x;
    if (wide > room) size *= room / wide;
    const float left = x + (room - std::min(wide, room)) * align;
    each([&](float dx, float dy, ImU32 c) { draw->AddText(font, size, {left + dx, y - size * 0.78f + dy}, c, words.data(), words.data() + words.size()); });
    return;
  }
  const auto& font = l->font;
  const auto& h = font.letters['H'];
  const float k = cap / static_cast<float>(std::max(1, h.h));
  float wide = 0.0f;
  for (const char c : words) wide += static_cast<float>(font.letters[static_cast<uint8_t>(c)].step) * k;
  const float narrow = wide > room ? room / wide : 1.0f, left = x + (room - wide * narrow) * align, top = y - static_cast<float>(h.y + h.h) * k;
  each([&](float dx, float dy, ImU32 c) {
    float at = left + dx;
    for (const char code : words) {
      const game_art::Letter& g = font.letters[static_cast<uint8_t>(code)];
      if (g.w > 0) {
        const auto u = static_cast<float>(g.u), v = static_cast<float>(g.v), w = static_cast<float>(g.w), high = static_cast<float>(g.h);
        const float gx = at + static_cast<float>(g.x) * k * narrow, gy = top + static_cast<float>(g.y) * k + dy;
        draw->AddImage(l->texture.id, {gx, gy}, {gx + w * k * narrow, gy + high * k}, {u / l->texture.w, v / l->texture.h},
                       {(u + w) / l->texture.w, (v + high) / l->texture.h}, c);
      }
      at += static_cast<float>(g.step) * k * narrow;
    }
  });
}

// A whole card as it looks in the lobby. card = null: the plain one.
void DrawSample(ImDrawList* draw, const Tab& tab, const Card* card, ImVec2 p, float width, bool locked) {
  const float u = width / kSampleW;
  const auto pt = [&](float x, float y) { return ImVec2(p.x + (kSampleX + x) * u, p.y + (kSampleY + y) * u); };
  const auto fill = [&](const Box& b, ImU32 c, float round = 0.0f) { draw->AddRectFilled(pt(b.x, b.y), pt(b.x + b.w, b.y + b.h), c, round * u); };
  draw->AddRectFilled(p, {p.x + width, p.y + kSampleH * u}, IM_COL32(246, 246, 244, 255), 5.0f * u);
  draw->AddRectFilled(pt(-2.0f, -1.5f), pt(kCard.w + 2.0f, kCard.h + 1.5f), IM_COL32(26, 20, 16, 255), 4.0f * u);
  const ImVec2 paper = pt(0.0f, 0.0f), unit(u, u);
  const ImTextureID art = card && tab.art ? tab.art(*card) : ImTextureID{};
  if (card && art) {
    DrawArt(draw, art, paper, unit, false, 1.0f, 1.0f);
  } else if (card) {
    fill({0.0f, 0.0f, kCard.w, kCard.h}, Colour(card->edge, 1.0f, 1.0f), kCorner);
  } else {
    fill({0.0f, 0.0f, kCard.w, kCard.h}, IM_COL32(178, 158, 128, 255), kCorner);
    if (const book::Texture* page = tab.game ? tab.game->Soon("menu/left_page00.dds") : nullptr; page && *page) {
      draw->AddImageRounded(page->id, paper, pt(kCard.w, kCard.h), {0.25f, 0.40f}, {0.25f + kCard.w / 1112.0f, 0.40f + kCard.h / 1408.0f},
                            IM_COL32(255, 255, 255, 255), kCorner * u);
    }
  }
  if (card) DrawFrame(draw, paper, unit, 1.0f, 1.0f);
  else draw->AddRect(pt(1.5f, 1.5f), pt(kCard.w - 1.5f, kCard.h - 1.5f), IM_COL32(70, 58, 44, 255), kCorner * u, 0, std::max(1.0f, 0.7f * u));

  // The portrait: a grey oval in a black square with gold leaves in its corners
  fill(kPortrait, IM_COL32(14, 11, 9, 255));
  for (const float cx : {kPortrait.x + 6.0f, kPortrait.x + kPortrait.w - 6.0f}) {
    for (const float cy : {kPortrait.y + 6.0f, kPortrait.y + kPortrait.h - 6.0f}) {
      draw->AddNgonFilled(pt(cx, cy), 4.2f * u, IM_COL32(168, 122, 52, 255), 4);
      draw->AddNgonFilled(pt(cx, cy), 2.0f * u, IM_COL32(40, 28, 14, 255), 4);
    }
  }
  const ImVec2 middle = pt(kPortrait.x + kPortrait.w * 0.5f, kPortrait.y + kPortrait.h * 0.5f);
  draw->AddEllipseFilled(middle, {25.5f * u, 28.5f * u}, IM_COL32(134, 144, 132, 255), 0.0f, 40);
  if (tab.figure && tab.figure_size.x > 0.0f && tab.figure_size.y > 0.0f) {
    const float k = std::min(1.0f, std::min(46.0f / tab.figure_size.y, 44.0f / tab.figure_size.x)), w = tab.figure_size.x * k, h = tab.figure_size.y * k;
    const float x = kPortrait.x + (kPortrait.w - w) * 0.5f, y = kPortrait.y + 51.0f - h;
    draw->AddImage(tab.figure, pt(x, y), pt(x + w, y + h));
  }

  // The free box, the signal bars and "not ready"
  const float y0 = kStatus.y, y1 = kStatus.y + kStatus.h;
  const ImU32 line = IM_COL32(24, 18, 14, 255);
  if (card) fill({kFree.x - 1.0f, kFree.y - 1.0f, kFree.w + 2.0f, kFree.h + 2.0f}, Colour(Half(card->edge), 1.0f, 1.0f));
  draw->AddRect(pt(88.0f, y0 + 0.5f), pt(125.5f, y1 - 0.5f), line, 0.0f, 0, std::max(1.0f, u));
  draw->AddRectFilled(pt(126.0f, y0), pt(156.5f, y1), IM_COL32(6, 6, 6, 255));
  const ImU32 bars = IM_COL32(240, 238, 214, 255);
  draw->AddRectFilled(pt(129.0f, y0 + 8.0f), pt(135.0f, y0 + 10.0f), bars);
  draw->AddRectFilled(pt(131.0f, y0 + 8.0f), pt(133.0f, y0 + 22.0f), bars);
  for (int i = 0; i < 5; ++i) {
    const float x = 136.0f + 4.0f * static_cast<float>(i);
    draw->AddRectFilled(pt(x, y0 + 19.0f - 2.7f * static_cast<float>(i)), pt(x + 1.8f, y0 + 22.0f), bars);
  }
  draw->AddRectFilled(pt(157.5f, y0), pt(212.0f, y1), line);
  draw->AddRectFilledMultiColor(pt(158.5f, y0 + 1.0f), pt(211.0f, y1 - 1.0f), IM_COL32(206, 34, 30, 255), IM_COL32(206, 34, 30, 255), IM_COL32(140, 10, 12, 255), IM_COL32(140, 10, 12, 255));
  draw->AddRect(pt(161.0f, y0 + 3.5f), pt(208.5f, y1 - 3.5f), IM_COL32(96, 6, 8, 255), 0.0f, 0, std::max(1.0f, u));
  for (const auto& [wide, c] : {std::pair{7.0f, IM_COL32(70, 12, 12, 255)}, std::pair{4.6f, IM_COL32(232, 230, 230, 255)}}) {
    draw->AddLine(pt(175.0f, y0 + 4.5f), pt(194.0f, y1 - 4.5f), c, wide * u);
    draw->AddLine(pt(194.0f, y0 + 4.5f), pt(175.0f, y1 - 4.5f), c, wide * u);
  }

  const ImU32 ink = card ? Colour(card->text, 1.0f, 1.0f) : IM_COL32(20, 14, 10, 255), edge = card ? Colour(card->edge, 1.0f, 1.0f) : 0u;
  const float around = card ? std::max(1.0f, u) : 0.0f;
  const ImVec2 tag = pt(5.0f, 19.0f), hero = pt(kHeroText.x + 4.0f, 45.0f);
  Letters(draw, tab.game, book::Face::kText, tab.name, tag.x, tag.y, 16.0f * u, 200.0f * u, 0.0f, ink, edge, around);
  Letters(draw, tab.game, book::Face::kTitle, tab.hero, hero.x, hero.y, 18.0f * u, (kHeroText.w - 8.0f) * u, 0.5f, ink, edge, around);

  if (!locked) return;
  draw->AddRectFilled(p, {p.x + width, p.y + kSampleH * u}, IM_COL32(10, 12, 12, 168), 5.0f * u);
  const float q = 8.0f * u;  // the padlock
  const ImVec2 at(p.x + width - 17.0f * u, p.y + 14.0f * u);
  const ImU32 brass = IM_COL32(225, 190, 110, 255), dark = IM_COL32(20, 14, 6, 255);
  draw->PathArcTo({at.x, at.y - q * 0.35f}, q * 0.72f, 3.1415927f, 6.2831853f, 12);
  draw->PathLineTo({at.x + q * 0.72f, at.y});
  draw->PathStroke(brass, 0, std::max(1.5f, q * 0.38f));
  draw->AddLine({at.x - q * 0.72f, at.y - q * 0.35f}, {at.x - q * 0.72f, at.y}, brass, std::max(1.5f, q * 0.38f));
  draw->AddRectFilled({at.x - q * 1.25f, at.y - q * 0.2f}, {at.x + q * 1.25f, at.y + q * 1.5f}, brass, q * 0.25f);
  draw->AddRect({at.x - q * 1.25f, at.y - q * 0.2f}, {at.x + q * 1.25f, at.y + q * 1.5f}, dark, q * 0.25f, 0, std::max(1.0f, q * 0.16f));
  draw->AddRectFilled({at.x - q * 0.16f, at.y + q * 0.35f}, {at.x + q * 0.16f, at.y + q * 0.95f}, dark);
}

constexpr ImVec4 kYours(1.0f, 0.84f, 0.35f, 1.0f), kLockedText(1.0f, 0.78f, 0.35f, 1.0f), kOpenText(0.55f, 0.95f, 0.65f, 1.0f);

// A line that always fits: smaller letters where the place is narrow, never cut off.
void FittedLine(ImVec2 at, float room, ImU32 colour, const std::string& words) {
  ImFont* font = ImGui::GetFont();
  const float size = ImGui::GetFontSize(), wide = font->CalcTextSizeA(size, FLT_MAX, 0.0f, words.c_str()).x;
  const float fit = wide > room ? std::max(1.0f, size * room / wide) : size;
  ImGui::GetWindowDrawList()->AddText(font, fit, {at.x, at.y + (size - fit) * 0.5f}, colour, words.c_str());
}

void DrawHowTo(const Tab& tab, const Card* card) {
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(card ? card->name : kPlainName);
  if (!card) {
    ImGui::TextColored(kOpenText, "Always yours");
    ImGui::PopTextWrapPos();
    return;
  }
  const bool open = tab.has(card->from);
  const Tab::Goal goal = tab.goal(card->from);
  ImGui::TextColored(open ? kOpenText : kLockedText, "%s", open ? "Unlocked" : "Locked. How to get it:");
  ImGui::TextUnformatted(goal.name.c_str());
  ImGui::TextUnformatted(goal.goal.c_str());
  ImGui::PopTextWrapPos();
  if (open || goal.progress.empty()) return;
  ImGui::ProgressBar(goal.part, ImVec2(std::min(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 26.0f), ImGui::GetTextLineHeight() * 0.5f), "");
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextDisabled("%s", goal.progress.c_str());
  ImGui::PopTextWrapPos();
}

}  // namespace

void DrawOverGame(ImDrawList* draw, ImVec2 at, ImVec2 unit, const OverGame& o) {
  if (!o.card || !o.art || !o.text) return;
  DrawArt(draw, o.art, at, unit, true, o.light, o.alpha);
  if (o.box_empty) {
    draw->AddRectFilled({at.x + kFree.x * unit.x, at.y + kFree.y * unit.y}, {at.x + (kFree.x + kFree.w) * unit.x, at.y + (kFree.y + kFree.h) * unit.y},
                        Colour(Half(o.card->edge), o.light, o.alpha));
  }
  DrawFrame(draw, at, unit, o.light, o.alpha);
  const int light = static_cast<int>(std::lround(255.0f * o.light));
  draw->AddImage(o.text, at, {at.x + kCard.w * unit.x, at.y + o.text_high * unit.y}, {0.0f, 0.0f}, {1.0f, 1.0f},
                 IM_COL32(light, light, light, static_cast<int>(std::lround(255.0f * o.alpha))));
}

bool DrawTab(Tab& tab) {
  Choice& choice = tab.choice;
  const Choice before = choice;
  ImGui::Checkbox("Use my card", &choice.on);
  ImGui::SameLine(0.0f, ImGui::GetFontSize() * 1.6f);
  ImGui::Checkbox("Show teammates' cards", &choice.show_team);
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off hides them on your screen only. The others still see yours.");
  ImGui::Spacing();

  static int viewed = -1;  // UI thread only: a locked card can be looked at, but not used
  const int looked = viewed >= 0 ? viewed : choice.card;
  const auto open = [&](int id) { return Unlocked(id, tab.has); };
  const float width = ImGui::GetContentRegionAvail().x, line = ImGui::GetTextLineHeightWithSpacing(), em = ImGui::GetFontSize();
  ImDrawList* draw = ImGui::GetWindowDrawList();

  // The card in use, the one that is looked at, and how to get it
  {
    const float w = std::floor(width * 0.262f), h = std::floor(w * kSampleH / kSampleW), gap = em * 0.6f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const Card *mine = Find(choice.card), *other = Find(looked);
    DrawSample(draw, tab, mine, p, w, !open(choice.card));
    FittedLine({p.x, p.y + h + 3.0f}, w, ImGui::GetColorU32(kYours), std::string("Yours: ") + (mine ? mine->name : kPlainName));
    DrawSample(draw, tab, other, {p.x + w + gap, p.y}, w, !open(looked));
    FittedLine({p.x + w + gap, p.y + h + 3.0f}, w, ImGui::GetColorU32(ImGuiCol_Text), other ? other->name : kPlainName);
    ImGui::Dummy({w * 2.0f + gap, h + 3.0f + line});
    ImGui::SameLine(0.0f, gap * 1.4f);
    ImGui::BeginGroup();
    DrawHowTo(tab, other);
    ImGui::EndGroup();
  }
  ImGui::Separator();
  ImGui::TextDisabled("%d of %d unlocked", UnlockedCount(tab.has), kCardCount);
  ImGui::Spacing();

  // All of them, five in a row
  constexpr int kColumns = 5;
  const float gap = std::max(6.0f, em * 0.8f), w = std::floor((width - gap * (kColumns - 1) - 6.0f) / kColumns), h = std::floor(w * kSampleH / kSampleW);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  for (int i = 0; i <= kCardCount; ++i) {
    const Card* card = i == 0 ? nullptr : &kCards[i - 1];
    const int id = card ? card->id : kPlain, column = i % kColumns, row = i / kColumns;
    const float cell_h = h + line * 2.0f + em * 0.6f;
    const ImVec2 p(origin.x + 3.0f + (w + gap) * static_cast<float>(column), origin.y + 3.0f + cell_h * static_cast<float>(row));
    ImGui::SetCursorScreenPos(p);
    ImGui::PushID(id);
    const bool pressed = ImGui::InvisibleButton("##card", {w, h + line * 2.0f}, ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    if (pressed) {
      viewed = id;
      if (open(id)) choice.card = id, choice.on = true;
    }
    if (!ImGui::IsItemVisible()) continue;
    const bool mine = id == choice.card, unlocked = open(id), looked_at = id == looked;
    if (mine || looked_at || hovered) {
      const ImVec2 a(p.x - 3.0f, p.y - 3.0f), b(p.x + w + 3.0f, p.y + h + 3.0f);
      draw->AddRectFilled(a, b, mine ? IM_COL32(58, 50, 22, 255) : IM_COL32(40, 60, 40, 255));
      draw->AddRect(a, b, mine ? ImGui::GetColorU32(kYours) : IM_COL32(230, 230, 230, looked_at ? 255 : 130), 0.0f, 0, std::max(1.0f, em / 13.0f));
    }
    DrawSample(draw, tab, card, p, w, !unlocked);
    const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 name = mine ? ImGui::GetColorU32(kYours) : unlocked ? ImGui::GetColorU32(ImGuiCol_Text) : dim;
    const Tab::Goal goal = card ? tab.goal(card->from) : Tab::Goal{};
    FittedLine({p.x, p.y + h + 4.0f}, w, name, card ? card->name : kPlainName);
    FittedLine({p.x, p.y + h + 4.0f + line * 0.92f}, w, mine ? ImGui::GetColorU32(kYours) : dim, mine ? "Yours" : card ? goal.name : "Always yours");
    if (hovered && card) {
      std::string tip = goal.name + ": " + goal.goal;
      if (!unlocked && !goal.progress.empty()) tip += "\n" + goal.progress;
      ImGui::SetTooltip("%s", tip.c_str());
    }
  }
  return !(choice == before);
}

}  // namespace harmony::player_cards
