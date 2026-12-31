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

// The art on a card's paper with round corners. `holes`: the portrait and kThings stay open.
void DrawArt(ImDrawList* draw, const Picture& art, ImVec2 at, ImVec2 unit, bool holes, float light, float alpha) {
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
      const auto uv = [&](float x, float y) { return ImVec2(art.from.x + (art.to.x - art.from.x) * x / kArtW, art.from.y + (art.to.y - art.from.y) * y / kArtH); };
      draw->AddImage(art.id, {x_at(a), y_at(y0)}, {x_at(b), y_at(y1)}, uv(a, y0), uv(b, y1));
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
      for (const Box& hole : {kPortrait, kThings}) {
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
  for (const float y : {kCorner, kPortrait.y, kThings.y, kThings.y + kThings.h}) cuts[n++] = y;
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
  const Picture art = card && tab.art ? tab.art(*card) : Picture{};
  if (card && art.id) {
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

  // The free box (a style runs on under it), the signal bars and "not ready"
  const float y0 = kStatus.y, y1 = kStatus.y + kStatus.h;
  const ImU32 line = IM_COL32(24, 18, 14, 255);
  if (!card) draw->AddRect(pt(88.0f, y0 + 0.5f), pt(125.5f, y1 - 0.5f), line, 0.0f, 0, std::max(1.0f, u));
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

  if (card && card->level > 0 && tab.orb) tab.orb(draw, card->level, pt(kOrb.x + kOrb.w * 0.5f, kOrb.y + kOrb.h * 0.5f), kOrb.h * u);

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

Tab::Goal GoalOf(const Tab& tab, const Card& card) {
  if (card.level == 0) return tab.goal(card.from);
  return {"Prestige " + std::to_string(card.level), "Beat every chapter on Legend" + (card.level > 1 ? ", " + std::to_string(card.level) + " times" : std::string()),
          "Prestige " + std::to_string(tab.prestige) + " of " + std::to_string(card.level), static_cast<float>(tab.prestige) / static_cast<float>(card.level)};
}

void DrawHowTo(const Tab& tab, const Card* card) {
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(card ? card->name : kPlainName);
  if (!card) {
    ImGui::TextColored(kOpenText, "Always yours");
    ImGui::PopTextWrapPos();
    return;
  }
  const bool open = Unlocked(card->id, tab.has, tab.prestige);
  const Tab::Goal goal = GoalOf(tab, *card);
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
  if (!o.card || !o.art.id || !o.letters) return;
  DrawArt(draw, o.art, at, unit, true, o.light, o.alpha);
  const int light = static_cast<int>(std::lround(255.0f * o.light));
  const auto y_at = [&](float y) { return std::round(at.y + y * unit.y); };  // as DrawArt has the edges of the hole
  draw->AddImage(o.letters, {std::round(at.x), std::round(at.y)}, {std::round(at.x + kCard.w * unit.x), y_at(kLayerHigh)}, {0.0f, 0.0f}, {1.0f, 1.0f},
                 IM_COL32(light, light, light, static_cast<int>(std::lround(255.0f * o.alpha))));
  DrawFrame(draw, at, unit, o.light, o.alpha);
}

bool DrawTab(Tab& tab) {
  Choice& choice = tab.choice;
  const Choice before = choice;
  ImGui::Checkbox("Use my card", &choice.on);
  ImGui::SameLine(0.0f, ImGui::GetFontSize() * 1.6f);
  ImGui::Checkbox("Show teammates' cards", &choice.show_team);
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off hides them on your screen only. The others still see yours.");
  if (tab.seals) {
    const float gap = ImGui::GetFontSize() * 1.6f, wide = ImGui::CalcTextSize("Prestige seals").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    if (ImGui::GetItemRectMax().x + gap + wide <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) ImGui::SameLine(0.0f, gap);
    if (ImGui::Button("Prestige seals")) tab.seals();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Which chapters you have beaten on Legend for the next Prestige level.");
  }
  ImGui::Spacing();

  static int viewed = -1;  // UI thread only: a locked card can be looked at, but not used
  const int looked = viewed >= 0 ? viewed : choice.card;
  const auto open = [&](int id) { return Unlocked(id, tab.has, tab.prestige); };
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
  ImGui::TextDisabled("%d of %d unlocked", UnlockedCount(tab.has, tab.prestige), kCardCount + kPrestigeCount);
  ImGui::Spacing();

  // All of them, five in a row
  constexpr int kColumns = 5;
  const float gap = std::max(6.0f, em * 0.8f), w = std::floor((width - gap * (kColumns - 1) - 6.0f) / kColumns), h = std::floor(w * kSampleH / kSampleW);
  ImVec2 origin = ImGui::GetCursorScreenPos();
  const auto cell = [&](int i, const Card* card) {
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
    if (!ImGui::IsItemVisible()) return;
    const bool mine = id == choice.card, unlocked = open(id), looked_at = id == looked;
    if (mine || looked_at || hovered) {
      const ImVec2 a(p.x - 3.0f, p.y - 3.0f), b(p.x + w + 3.0f, p.y + h + 3.0f);
      draw->AddRectFilled(a, b, mine ? IM_COL32(58, 50, 22, 255) : IM_COL32(40, 60, 40, 255));
      draw->AddRect(a, b, mine ? ImGui::GetColorU32(kYours) : IM_COL32(230, 230, 230, looked_at ? 255 : 130), 0.0f, 0, std::max(1.0f, em / 13.0f));
    }
    DrawSample(draw, tab, card, p, w, !unlocked);
    const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 name = mine ? ImGui::GetColorU32(kYours) : unlocked ? ImGui::GetColorU32(ImGuiCol_Text) : dim;
    const Tab::Goal goal = card ? GoalOf(tab, *card) : Tab::Goal{};
    FittedLine({p.x, p.y + h + 4.0f}, w, name, card ? card->name : kPlainName);
    FittedLine({p.x, p.y + h + 4.0f + line * 0.92f}, w, mine ? ImGui::GetColorU32(kYours) : dim, mine ? "Yours" : card ? goal.name : "Always yours");
    if (hovered && card) {
      std::string tip = goal.name + ": " + goal.goal;
      if (!unlocked && !goal.progress.empty()) tip += "\n" + goal.progress;
      ImGui::SetTooltip("%s", tip.c_str());
    }
  };
  for (int i = 0; i <= kCardCount; ++i) cell(i, i == 0 ? nullptr : &kCards[i - 1]);
  ImGui::Spacing();
  ImGui::TextColored(kYours, "Prestige cards");
  ImGui::SameLine(0.0f, em);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextDisabled("One for each Prestige level. They move.");
  ImGui::PopTextWrapPos();
  origin = ImGui::GetCursorScreenPos();
  for (int i = 0; i < kPrestigeCount; ++i) cell(i, &kPrestigeCards[i]);
  return !(choice == before);
}

}  // namespace harmony::player_cards
