// See prestige_view.h. Places are those of the design pictures, which are 2560 x 1440, so twice the canvas's units.

#include "prestige_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "prestige_core.h"

namespace harmony::prestige_page {
namespace {

using book::Canvas;
using book::Face;

constexpr ImU32 kInk = IM_COL32(0, 0, 0, 255), kSoft = IM_COL32(66, 46, 32, 255), kRed = IM_COL32(150, 12, 12, 255), kGreen = IM_COL32(24, 84, 26, 255);
constexpr ImU32 kGrey = IM_COL32(104, 82, 64, 255), kGoldLine = IM_COL32(168, 120, 40, 255), kDark = IM_COL32(26, 14, 12, 255);
// The design is drawn for the smaller book of the lobby; this one fills the screen, so everything on it is that much bigger.
constexpr float kGrow = 1.12f, kGrowY = 352.0f;

constexpr ImU32 Colour(uint32_t rgb, int alpha = 255) { return IM_COL32(prestige_art::R(rgb), prestige_art::G(rgb), prestige_art::B(rgb), alpha); }
std::string Name(const char* what, int n) {
  char text[24];
  std::snprintf(text, sizeof(text), "%s-%02d", what, n);
  return text;
}

// size as in the design's letters, whose lines are higher than the game's; the middle of the small letters at y.
constexpr float kLine = 1.24f / 2.0f;
float Words(Canvas& c, float x, float y, float size, const std::string& text, ImU32 colour = kInk, float align = 0.5f, float room = 0.0f) {
  const float high = size * kLine;
  if (room > 0.0f && c.Width(Face::kText, high, text) > room / 2.0f) {
    c.Fitted(Face::kText, high, x / 2.0f - room / 2.0f * align, y / 2.0f - high * 0.5f, room / 2.0f, text, colour, align);
    return room;
  }
  return c.Text(Face::kText, high, x / 2.0f, y / 2.0f - high * 0.5f, text, colour, align) * 2.0f;
}
void Rule(Canvas& c, ImDrawList* draw, float x0, float x1, float y, ImU32 colour) {
  const float m = (x0 + x1) / 4.0f, at = y / 2.0f;
  c.Line(x0 / 2.0f, at, m - 13.0f, at, 1.5f, colour), c.Line(m + 13.0f, at, x1 / 2.0f, at, 1.5f, colour);
  draw->AddQuadFilled({m - 6.5f, at}, {m, at - 6.5f}, {m + 6.5f, at}, {m, at + 6.5f}, colour);
}
void Arrow(ImDrawList* draw, float x, float y, ImU32 colour, float scale) {
  const auto at = [&](float dx, float dy) { return ImVec2((x + dx * scale) / 2.0f, (y + dy * scale) / 2.0f); };
  draw->AddRectFilled(at(-46, -13), at(7, 13), colour);
  draw->AddTriangleFilled(at(6, -36), at(48, 0), at(6, 36), colour);
}
void Bar(Canvas& c, ImDrawList* draw, float x0, float x1, float y, float high, float part, uint32_t rgb) {
  const ImVec2 a(x0 / 2.0f, y / 2.0f), b(x1 / 2.0f, (y + high) / 2.0f);
  draw->AddRectFilled(a, b, kDark, 5.0f);
  draw->AddRect(a, b, kGoldLine, 5.0f, 0, 2.5f);
  if (part <= 0.0f) return;
  const float w = (b.x - a.x - 9.0f) * std::min(part, 1.0f), h = b.y - a.y - 9.0f;
  constexpr int kSteps = 10;
  for (int i = 0; i < kSteps; ++i) {  // round, like a tube
    const float k = 0.62f + 0.38f * std::sin(3.14159f * (static_cast<float>(i) + 0.5f) / kSteps);
    const auto dim = [&](int v) { return static_cast<int>(static_cast<float>(v) * k); };
    c.Fill({a.x + 4.5f, a.y + 4.5f + h * static_cast<float>(i) / kSteps, w, h / kSteps + 0.2f}, IM_COL32(dim(prestige_art::R(rgb)), dim(prestige_art::G(rgb)), dim(prestige_art::B(rgb)), 255));
  }
}
// The orb's picture without glow is 64 high, with it 92
void OrbAt(Canvas& c, const Source& from, int level, float x, float y, float times) {
  const book::Texture t = from.picture(level > 0 ? Name("glow", level) : Name("orb", 1));
  if (t) c.Image(t, {(x - t.w * times / 2.0f) / 2.0f, (y - t.h * times / 2.0f) / 2.0f, t.w * times / 2.0f, t.h * times / 2.0f}, {}, level > 0 ? IM_COL32_WHITE : IM_COL32(0, 0, 0, 70));
}
void Prompt(Canvas& c, char button, float x, float y, const std::string& text, bool on = true, float room = 740.0f) {
  c.Button(button, x / 2.0f - 15.0f, y / 2.0f - 15.0f, 30.0f, on);
  Words(c, x + 46.0f, y, 48.0f, text, on ? kInk : kGrey, 0.0f, room - 46.0f);
}
ImVec2 Mouse(const Canvas& c) {
  const ImVec2 m = c.Mouse();
  return {book::kSpine + (m.x - book::kSpine) / kGrow, kGrowY + (m.y - kGrowY) / kGrow};
}
bool Clicked(const Canvas& c, float x, float y, float w) {
  return ImGui::IsMouseClicked(ImGuiMouseButton_Left) && book::Box{x / 2.0f - 20.0f, y / 2.0f - 20.0f, w / 2.0f, 40.0f}.Has(Mouse(c));
}
bool Accept() { return ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false); }
bool AcceptHeld() { return ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown) || ImGui::IsKeyDown(ImGuiKey_Enter); }
bool Back() { return ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false); }

struct Bonus {
  std::string value, name;
};
std::vector<Bonus> Bonuses(int level) {
  const auto percent = [](int v) { return "+" + std::to_string(v) + "%"; };
  using namespace prestige;
  return {{percent(StatPercent(level)), "STR, INT, CON, MND"}, {"+" + std::to_string(Luck(level)), "LCK"}, {percent(SkillXpPercent(level)), "Skill XP"},
          {percent(SoulPercent(level)), "Soul gain"}, {percent(AbsorbPercent(level)), "Spell/Glyph chance"}, {percent(GoldPercent(level)), "Gold earned"}};
}

}  // namespace

// ---- The seals

void Pages::Seals(Canvas& c, const Live& live, const Source& from, Wish& wish) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const int count = prestige::Count(live.seals), next = live.level + 1;
  const bool last = live.level >= prestige::kMaxLevel, ready = prestige::CanPrestige(live.level, live.seals);
  constexpr float kLeft = 812.0f, kRight = 1742.0f;
  Words(c, kLeft, 200.0f, 118.0f, "Prestige");
  OrbAt(c, from, live.level, kLeft, 488.0f, 5.0f);
  Words(c, kLeft, 728.0f, 58.0f, live.level > 0 ? "Level " + std::to_string(live.level) : "No level yet");
  if (last) {
    Words(c, kLeft, 880.0f, 76.0f, "The highest level");
    Words(c, kLeft, 966.0f, 54.0f, "All ten levels are yours.", kInk, 0.5f, 800.0f);
  } else {
    Words(c, kLeft, 853.0f, 76.0f, std::to_string(count) + " of 11 chapters");
    Words(c, kLeft, 928.0f, 54.0f, "beaten on Legend");
    Bar(c, draw, 512.0f, 1112.0f, 988.0f, 44.0f, static_cast<float>(count) / prestige::kChapters, 0xB0181C);
    Words(c, kLeft, 1093.0f, 50.0f, ready ? "Ready for level " + std::to_string(next) + "!" : std::to_string(prestige::kChapters - count) + " more to reach level " + std::to_string(next), ready ? kGreen : kRed);
  }

  Words(c, kRight, 213.0f, 76.0f, "Legend seals");
  c.Line(1412.0f / 2.0f, 271.0f / 2.0f, 2072.0f / 2.0f, 271.0f / 2.0f, 2.0f, kInk);
  for (int i = 0; i < prestige::kChapters; ++i) {
    const int row = i / 4, column = i % 4;
    const float x = 1457.0f + static_cast<float>(column) * 190.0f + (row == 2 ? 95.0f : 0.0f), y = 398.0f + static_cast<float>(row) * 200.0f;
    const bool done = last || (live.seals >> i & 1u) != 0u;
    const std::string number = std::to_string(i + 1);
    if (done) {
      if (const book::Texture t = from.picture(Name("seal", i + 1))) c.Image(t, {x / 2.0f - 36.0f, y / 2.0f - 36.0f, 72.0f, 72.0f});
      Words(c, x + 2.0f, y - 1.0f, 74.0f, number, IM_COL32(70, 4, 10, 255));
      Words(c, x, y - 5.0f, 74.0f, number, IM_COL32(255, 196, 150, 255));
    } else {
      for (int a = 0; a < 18; ++a) {
        const float from_a = static_cast<float>(a) * 0.34907f;
        draw->PathArcTo({x / 2.0f, y / 2.0f}, 28.0f, from_a, from_a + 0.192f, 4);
        draw->PathStroke(IM_COL32(70, 48, 34, 255), 0, 2.5f);
      }
      Words(c, x, y - 5.0f, 74.0f, number, IM_COL32(92, 68, 50, 255));
    }
  }

  const bool can = ready && !live.look_only;
  if (!last) Prompt(c, 'A', 1442.0f, 1008.0f, can ? "Continue" : ready ? "Prestige in the main menu or a lobby" : "Collect all 11 seals to Prestige", can, 680.0f);
  Prompt(c, 'B', 1442.0f, 1093.0f, "Back");
  if (Back() || Clicked(c, 1442.0f, 1093.0f, 260.0f)) {
    wish.leave = true;
    wish.sounds.push_back(Sound::kBack);
  } else if (Accept() || Clicked(c, 1442.0f, 1008.0f, 680.0f)) {
    if (can) page_ = Page::kConfirm, held_ = 0.0f, asked_ = false, let_go_ = false;
    wish.sounds.push_back(can ? Sound::kAccept : Sound::kDenied);
  }
}

// ---- What you lose, what you keep

void Pages::Confirm(Canvas& c, ImDrawList* draw, const Live& live, const Source& from, float dt, Wish& wish) {
  constexpr float kLeft = 811.0f, kRight = 1748.0f, x0 = 1378.0f, x1 = 2118.0f, kColumn = 1772.0f;
  const int now = live.level, next = std::min(prestige::kMaxLevel, now + 1);
  Words(c, kLeft, 212.0f, 118.0f, "Prestige");
  OrbAt(c, from, now, 601.0f, 470.0f, 4.0f), OrbAt(c, from, next, 1021.0f, 470.0f, 4.0f);
  Words(c, 601.0f, 672.0f, 58.0f, now > 0 ? "Level " + std::to_string(now) : "Now", kSoft), Words(c, 1021.0f, 672.0f, 58.0f, "Level " + std::to_string(next));
  Arrow(draw, kLeft, 470.0f, kInk, 1.0f);
  Rule(c, draw, 398.0f, 1224.0f, 752.0f, kInk);
  Words(c, kLeft, 826.0f, 64.0f, "Your bonuses");
  const auto old_bonus = Bonuses(now), new_bonus = Bonuses(next);
  for (size_t i = 0; i < new_bonus.size(); ++i) {
    const float y = 910.0f + static_cast<float>(i) * 62.0f;
    Words(c, 398.0f, y, 46.0f, new_bonus[i].name, kInk, 0.0f);
    Words(c, 998.0f, y, 46.0f, now > 0 ? old_bonus[i].value : "0", kSoft, 1.0f);
    Arrow(draw, 1033.0f, y + 3.0f, kInk, 0.42f);
    Words(c, 1224.0f, y, 50.0f, new_bonus[i].value, kGreen, 1.0f);
  }
  const auto block = [&](float y, const char* head, ImU32 colour, std::initializer_list<const char*> items) {
    const float w = Words(c, x0, y, 72.0f, head, colour, 0.0f);
    c.Line((x0 + w + 26.0f) / 2.0f, (y + 8.0f) / 2.0f, x1 / 2.0f, (y + 8.0f) / 2.0f, 2.0f, colour);
    int i = 0;
    for (const char* item : items) {
      Words(c, i % 2 == 0 ? x0 : kColumn, y + 94.0f + static_cast<float>(i / 2) * 68.0f, 54.0f, item, colour, 0.0f);
      ++i;
    }
  };
  block(200.0f, "You lose", kRed, {"Gear", "Gold", "Skill levels", "Chapters"});
  block(464.0f, "You keep", kInk, {"Skills", "Martial arts", "Enemy cards", "Cosmetics", "Kill count", "Damage dealt", "Achievements", "Playtime"});
  Rule(c, draw, x0, x1, 840.0f, kInk);
  const bool failed = live.reset == Live::Reset::kFailed;
  Words(c, kRight, 904.0f, failed ? 50.0f : 66.0f, failed ? "Not done: " + live.failed : "This can't be undone.", kRed, 0.5f, x1 - x0);

  // Held from here on, not the press that opened the page
  const bool hand = book::Box{x0 / 2.0f, 480.0f, (x1 - x0) / 2.0f, 86.0f}.Has(Mouse(c)) && ImGui::IsMouseDown(ImGuiMouseButton_Left);
  const bool down = AcceptHeld() || hand;
  if (!down) let_go_ = true;
  if (!asked_) {
    const float before = held_;
    held_ = down && let_go_ ? held_ + dt : 0.0f;
    if (before == 0.0f && held_ > 0.0f) wish.sounds.push_back(Sound::kHold);
    else if (held_ > 0.0f && static_cast<int>(before) != static_cast<int>(held_) && held_ < prestige::kHoldSeconds) wish.sounds.push_back(Sound::kHold);
    if (held_ >= static_cast<float>(prestige::kHoldSeconds)) {
      asked_ = true;
      to_ = next;
      wish.reset = true;
    }
  } else if (live.reset == Live::Reset::kDone) {
    page_ = Page::kDeath, at_ = 0.0f, frame_ = heard_ = -1;
  } else if (failed) {
    asked_ = false, let_go_ = false, held_ = 0.0f;
    wish.sounds.push_back(Sound::kDenied);
  }
  Bar(c, draw, x0, x1, 976.0f, 58.0f, held_ / static_cast<float>(prestige::kHoldSeconds), kColours[next]);
  Prompt(c, 'A', 1410.0f, 1094.0f, "Hold for 5 seconds to Prestige", true, 730.0f);
  Prompt(c, 'B', 1410.0f, 1180.0f, "Back");
  if (!asked_ && (Back() || Clicked(c, 1410.0f, 1180.0f, 260.0f))) {
    page_ = Page::kSeals;
    wish.sounds.push_back(Sound::kBack);
  }
}

// ---- Death

prestige_art::Light& Pages::LightFor(ImVec2 screen) {
  const float wide = std::max(1280.0f, 720.0f * screen.x / std::max(1.0f, screen.y));
  if (!light_ || std::fabs(wide - light_wide_) > 1.0f) {
    light_ = std::make_shared<prestige_art::Light>(std::min(1024, static_cast<int>(wide * 0.375f)), 270, wide);
    light_wide_ = wide;
  }
  return *light_;
}

void Pages::Behind(ImDrawList* draw, const Source& from, ImVec2 screen, const std::vector<uint8_t>& light) {
  behind_ = from.moving(0, light_->w(), light_->h(), light, false);
  const float k = std::min(screen.x / 1280.0f, screen.y / 720.0f), w = light_wide_ * k, h = 720.0f * k;
  draw->AddRectFilled({0.0f, 0.0f}, screen, IM_COL32(9, 5, 9, 255));
  draw->AddImage(behind_, {(screen.x - w) / 2.0f, (screen.y - h) / 2.0f}, {(screen.x + w) / 2.0f, (screen.y + h) / 2.0f});
}

void Pages::Death(ImDrawList* draw, const Source& from, ImVec2 screen, Wish& wish) {
  using namespace prestige_art;
  const int i = std::min(kDeathFrames - 1, static_cast<int>(at_ / kDeathStep));
  for (const auto& [frame, sound] : {std::pair{0, Sound::kDeath}, std::pair{kRaise, Sound::kRaise}, std::pair{kCut, Sound::kCut}}) {
    if (i >= frame && heard_ < frame) heard_ = frame, wish.sounds.push_back(sound);
  }
  Light& light = LightFor(screen);
  if (i != frame_ || !scene_) {
    frame_ = i;
    const int old = std::max(1, to_ - 1);
    static const Picture kNone;
    // From no level at all there is no old orb: he cuts the empty air where the first one comes from
    const Layer l = DeathFrame(i, from.figure, to_ > 1 ? from.pixels(Name("orb", old)) : kNone, to_ > 1 ? from.pixels(Name("glow", old)) : kNone, kColours[to_]);
    scene_ = from.moving(1, l.w, l.h, l.rgba, true);
    Behind(draw, from, screen, light.Death(i, kColours[to_]));
  } else {
    Behind(draw, from, screen, light.Death(i, kColours[to_]));
  }
  const float k = std::min(screen.x / 1280.0f, screen.y / 720.0f), left = (screen.x - 1280.0f * k) / 2.0f + static_cast<float>(Shake(i)) * 4.0f * k, top = (screen.y - 720.0f * k) / 2.0f;
  draw->AddImage(scene_, {left, top}, {left + 1280.0f * k, top + 720.0f * k});
  if (at_ >= kDeathFrames * kDeathStep) page_ = Page::kNew, at_ = 0.0f, heard_ = -1;
}

// ---- The new level

void Pages::New(ImDrawList* draw, const Source& from, ImVec2 screen, Wish& wish) {
  constexpr float kSeconds = 2.9f;  // until all the words are there
  const float t = 0.40f + 0.60f * at_ / kSeconds;
  if (heard_ < 0) heard_ = 0, wish.sounds.push_back(Sound::kBurst);
  if (t >= 0.50f && heard_ < 1) heard_ = 1, wish.sounds.push_back(Sound::kWords);
  prestige_art::Light& light = LightFor(screen);
  Behind(draw, from, screen, light.Ceremony(t, kColours[to_]));

  const book::Place flat{640.0f, 640.0f, 0.0f, 720.0f, 0.0f};
  Canvas c(*from.game, draw, screen, flat);
  c.LightEdge(false);
  uint32_t seed = 5u;
  const auto random = [&seed] {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 16) / 65536.0f;
  };
  for (int i = 0; i < 80; ++i) {  // embers
    const float a = random() * 6.283f, run = std::fmod(random() + t * 0.27f, 1.0f), lift = random() * 30.0f * std::min(t, 2.0f), size = random() < 0.67f ? 2.0f : 4.0f;
    const float q = 110.0f + run * 330.0f, x = 640.0f + std::cos(a) * q * 1.25f, y = 232.0f + std::sin(a) * q * 0.62f - lift;
    const float shine = std::max(0.0f, 1.0f - q / 480.0f) * std::min(1.0f, run * 8.0f) * std::clamp((t - 0.40f) / 0.08f, 0.0f, 1.0f);
    if (y < 425.0f) draw->AddRectFilled({x, y}, {x + size, y + size}, Colour(kColours[to_], static_cast<int>(255.0f * shine)));
  }
  if (const book::Texture orb = from.picture(Name("glow", to_))) c.Image(orb, {640.0f - 184.0f, 232.0f - 184.0f, 368.0f, 368.0f});
  if (const float i = at_ / 0.07f; i < 16.0f && to_ > 1) {
    if (const book::Texture old = from.picture(Name("orb", to_ - 1))) {
      for (const prestige_art::Piece& p : prestige_art::Pieces(i)) {
        c.Image(old, {p.x * 4.0f, p.y * 4.0f, static_cast<float>(p.w) * 4.0f, static_cast<float>(p.h) * 4.0f}, {static_cast<float>(p.u), static_cast<float>(p.v), static_cast<float>(p.w), static_cast<float>(p.h)},
                IM_COL32(255, 255, 255, static_cast<int>(255.0f * (1.0f - i / 16.0f))));
      }
    }
  }
  const auto fade = [t](float from_t) { return static_cast<int>(255.0f * std::clamp((t - from_t) / 0.08f, 0.0f, 1.0f)); };
  if (const book::Texture name = from.picture(Name("name", to_)); name && fade(0.50f) > 0) c.Image(name, {640.0f - 250.0f, 450.0f - 75.0f, 500.0f, 150.0f}, {}, IM_COL32(255, 255, 255, fade(0.50f)));
  if (const int a = fade(0.56f)) Rule(c, draw, 400.0f, 2160.0f, 1032.0f, IM_COL32(150, 104, 44, a));
  const auto rgba = [](uint32_t rgb, int a) { return Colour(rgb, a); };
  const auto bonuses = Bonuses(to_);
  float all = 0.0f;
  std::vector<float> wide;
  for (const Bonus& b : bonuses) wide.push_back(std::max(c.Width(Face::kText, 50.0f * kLine, b.name), c.Width(Face::kText, 88.0f * kLine, b.value)) * 2.0f), all += wide.back();
  constexpr float kGap = 88.0f;
  float x = 1280.0f - (all + kGap * static_cast<float>(bonuses.size() - 1)) / 2.0f;
  for (size_t i = 0; i < bonuses.size(); ++i) {
    const int a = fade(0.60f + 0.04f * static_cast<float>(i));
    if (a > 0) Words(c, x + wide[i] / 2.0f, 1112.0f, 88.0f, bonuses[i].value, rgba(0x9CD476, a)), Words(c, x + wide[i] / 2.0f, 1192.0f, 50.0f, bonuses[i].name, rgba(0xEEE2CE, a));
    x += wide[i] + kGap;
  }
  if (const int a = fade(0.84f)) Words(c, 1280.0f, 1322.0f, 60.0f, "A new cycle begins.", rgba(0xD6C0A4, a));
  c.Finish();
  if (t >= 0.92f && (Accept() || Back() || ImGui::IsMouseClicked(ImGuiMouseButton_Left))) {
    wish.leave = true;
    wish.sounds.push_back(Sound::kAccept);
  }
}

Wish Pages::Draw(const Live& live, const Source& from, ImDrawList* draw, ImVec2 screen, float dt) {
  Wish wish;
  at_ += dt;
  if (page_ == Page::kDeath) {
    Death(draw, from, screen, wish);
  } else if (page_ == Page::kNew) {
    New(draw, from, screen, wish);
  } else {
    Canvas c(*from.game, draw, screen);
    c.Book();
    c.Crisp();
    const int first = draw->VtxBuffer.Size;
    if (page_ == Page::kSeals) Seals(c, live, from, wish);
    else Confirm(c, draw, live, from, dt, wish);
    for (int i = first; i < draw->VtxBuffer.Size; ++i) {
      ImVec2& p = draw->VtxBuffer[i].pos;
      p = {book::kSpine + (p.x - book::kSpine) * kGrow, kGrowY + (p.y - kGrowY) * kGrow};
    }
    c.Finish();
  }
  return wish;
}

void DrawOrb(ImDrawList* draw, const Source& from, int level, ImVec2 at, float high, float alpha) {
  if (level < 1 || level > prestige::kMaxLevel || !from.picture) return;
  const book::Texture t = from.picture(Name("glow", level));
  const float half = high * 92.0f / 64.0f / 2.0f;
  if (t) draw->AddImage(t.id, {std::round(at.x - half), std::round(at.y - half)}, {std::round(at.x + half), std::round(at.y + half)}, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, static_cast<int>(255.0f * alpha)));
}

void DrawMessage(ImDrawList* draw, const Source& from, ImVec2 screen, const std::string& name, int level, float age, float until) {
  const float alpha = std::clamp(std::min(age / 0.35f, (until - age) / 0.5f), 0.0f, 1.0f);
  if (alpha <= 0.0f || !from.game) return;
  const book::Place flat{640.0f, 640.0f, 0.0f, 720.0f, 0.0f};
  Canvas c(*from.game, draw, screen, flat);
  c.LightEdge(false);
  const auto a = [alpha](int v) { return static_cast<int>(static_cast<float>(v) * alpha); };
  const std::string text = name + " reached Prestige " + std::to_string(level);
  const float w = c.Width(Face::kText, 50.0f * kLine, text) * 2.0f + 190.0f, x = std::min(2023.0f - w / 2.0f, 2540.0f - w), y = 288.0f - 16.0f * (1.0f - std::min(1.0f, age / 0.35f));
  const ImVec2 p0(x / 2.0f, y / 2.0f), p1((x + w) / 2.0f, (y + 104.0f) / 2.0f);
  draw->AddRectFilled(p0, p1, IM_COL32(16, 10, 8, a(235)));
  draw->AddRect(p0, p1, IM_COL32(170, 124, 48, a(255)), 0.0f, 0, 1.5f);
  draw->AddRect({p0.x + 3.5f, p0.y + 3.5f}, {p1.x - 3.5f, p1.y - 3.5f}, IM_COL32(96, 66, 28, a(255)));
  if (const book::Texture t = from.picture(Name("glow", level))) c.Image(t, {(x - 16.0f) / 2.0f, (y - 46.0f) / 2.0f, 92.0f, 92.0f}, {}, IM_COL32(255, 255, 255, a(255)));
  Words(c, x + 150.0f, y + 51.0f, 50.0f, text, IM_COL32(244, 222, 170, a(255)), 0.0f);
  c.Finish();
}

}  // namespace harmony::prestige_page
