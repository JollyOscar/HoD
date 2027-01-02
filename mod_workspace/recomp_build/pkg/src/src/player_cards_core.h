// Player cards: the list, the unlock rules, the packet, the saved choice, and how a player's card in the lobby is found and read in
// the game's own picture. No game code in here (offline test: tools/tests/player_cards_core_test.cpp).
//
// The game draws all six cards of the lobby itself, on one paper picture for everybody, so a style can't be handed to it. The mod draws
// over the game's picture instead: the art goes on the card with holes where the portrait, the signal bars and the ready mark are, and the
// two names come back in light letters, cut out of that same picture. So every name looks as the game writes it, in every language.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "achievements_core.h"

namespace harmony::player_cards {

struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
};

// A style. The numbers are saved and sent: never change or reuse one. 0 = the game's plain paper card.
struct Card {
  uint8_t id;
  const char* name;
  const char* file;  // hrmod/player_cards/<file>.png
  Rgb text, edge;    // the letters on it and the dark edge round them
  achievements::Id from{};
  int level = 0;  // or: comes with this Prestige level, and moves (prestige_page::Card)
};
constexpr int kPlain = 0;
constexpr const char* kPlainName = "Plain card";

using Ach = achievements::Id;
constexpr Card kCards[] = {
    {1, "Bat swarm", "bat-swarm", {236, 240, 250}, {8, 8, 18}, Ach::kVampireHunter},
    {2, "Cherry blossoms", "cherry-blossoms", {255, 226, 236}, {34, 12, 34}, Ach::kCherryBlossomRoad},
    {3, "Blood roses", "blood-roses", {255, 220, 210}, {18, 6, 8}, Ach::kWeedKiller},
    {4, "Frost", "frost", {240, 252, 255}, {8, 26, 54}, Ach::kColdSnap},
    {5, "Thunderstorm", "thunderstorm", {240, 244, 255}, {10, 12, 30}, Ach::kStormTheCastle},
    {6, "Clockwork", "clockwork", {255, 232, 170}, {26, 12, 6}, Ach::kBossRusher},
    {7, "Golden hoard", "golden-hoard", {255, 244, 190}, {40, 16, 4}, Ach::kDeepPockets},
    {8, "Skulls", "skulls", {255, 232, 200}, {14, 8, 10}, Ach::kSlaughtervania},
    {9, "Blood moon", "blood-moon", {255, 226, 150}, {30, 4, 8}, Ach::kHunterLegend},
    {10, "Magic circle", "magic-circle", {236, 220, 255}, {16, 8, 34}, Ach::kLivingLegend},
    {11, "Stained glass", "stained-glass", {255, 246, 220}, {12, 10, 16}, Ach::kLordOfTheCastle},
    {12, "Watching eyes", "watching-eyes", {255, 232, 206}, {26, 4, 14}, Ach::kStaringContest},
    {13, "Raven feathers", "raven-feathers", {232, 234, 250}, {12, 10, 24}, Ach::kClippedWings},
    {14, "Candlelight", "candlelight", {255, 240, 200}, {40, 12, 6}, Ach::kEndlessNight},
    {15, "Graveyard", "graveyard", {234, 244, 220}, {8, 18, 20}, Ach::kBoned},
    {16, "Grim Reaper", "grim-reaper", {240, 246, 232}, {6, 8, 10}, Ach::kDeathsDoor},
    {17, "Soul fire", "soul-fire", {220, 255, 246}, {2, 20, 34}, Ach::kSoulKeeper},
    {18, "Holy light", "holy-light", {255, 254, 240}, {94, 46, 8}, Ach::kUntouchableLegend},
    {19, "Falling star", "falling-star", {240, 240, 255}, {10, 8, 36}, Ach::kSleepless},
    {20, "Blue slash", "blue-slash", {236, 248, 255}, {4, 14, 44}, Ach::kJudgment},
    {21, "Tarot deck", "tarot-deck", {255, 238, 196}, {36, 6, 14}, Ach::kFullDeck},
    {22, "Golden sun", "golden-sun", {255, 244, 200}, {70, 22, 10}, Ach::kGoldCollector},
    {23, "Twin flames", "twin-flames", {255, 240, 230}, {24, 6, 26}, Ach::kGrimSynergy},
    {24, "Angel wings", "angel-wings", {255, 255, 255}, {30, 38, 80}, Ach::kLifeguard},
    {25, "Inferno", "inferno", {255, 240, 200}, {44, 6, 6}, Ach::kBeyondHard},
    {26, "Pipe organ", "pipe-organ", {255, 240, 206}, {28, 10, 26}, Ach::kFullCast},
    {27, "Broken chains", "broken-chains", {246, 240, 255}, {16, 12, 28}, Ach::kPastTheLimit},
    {28, "Dripping blood", "dripping-blood", {255, 232, 226}, {30, 4, 8}, Ach::kToughBlood},
    {29, "Old library", "old-library", {255, 240, 204}, {26, 12, 6}, Ach::kBookworm},
    {30, "8-bit castle", "8-bit-castle", {252, 252, 252}, {0, 0, 0}, Ach::kBackTo1986},
    {31, "White tiger", "white-tiger", {238, 246, 255}, {8, 16, 40}, Ach::kHereKitty},
    {32, "Lighthouse", "lighthouse", {255, 246, 214}, {8, 18, 36}, Ach::kLightsOut},
    {33, "Haunted gallery", "haunted-gallery", {255, 238, 196}, {10, 20, 26}, Ach::kOutOfTheFrame},
    {34, "Oni mask", "oni-mask", {255, 234, 206}, {24, 8, 26}, Ach::kFamilyBusiness},
    {35, "Alchemist's shelf", "alchemists-shelf", {232, 255, 214}, {20, 12, 10}, Ach::kPackRat},
    {36, "Empty throne", "empty-throne", {255, 232, 200}, {24, 8, 30}, Ach::kGoodbyeFather},
    {37, "Bone dragon", "bone-dragon", {230, 246, 255}, {10, 16, 32}, Ach::kBoneColdJustice},
    {38, "Spider's web", "spiders-web", {240, 236, 255}, {18, 10, 36}, Ach::kPoeticJustice},
    {39, "Sunken cathedral", "sunken-cathedral", {222, 255, 250}, {2, 28, 38}, Ach::kHolyDownpour},
    {40, "Frozen hourglass", "frozen-hourglass", {226, 244, 255}, {8, 14, 44}, Ach::kUntouchedByTime},
};
constexpr int kCardCount = static_cast<int>(std::size(kCards));

// The cards of the Prestige levels: kFrames pictures a second.
constexpr double kFrames = 10.0;
constexpr Card kPrestigeCards[] = {
    {101, "Moonlit blade", "", {240, 246, 252}, {10, 14, 22}, {}, 1},
    {102, "Ghost ship", "", {226, 255, 220}, {6, 24, 18}, {}, 2},
    {103, "Waking coffin", "", {246, 228, 255}, {28, 8, 44}, {}, 3},
    {104, "Howling moon", "", {236, 250, 255}, {12, 16, 44}, {}, 4},
    {105, "Phantom rider", "", {250, 232, 255}, {26, 10, 34}, {}, 5},
    {106, "Death", "", {240, 230, 255}, {24, 10, 44}, {}, 6},
    {107, "Night creatures", "", {255, 226, 220}, {26, 2, 6}, {}, 7},
    {108, "Legion", "", {226, 255, 240}, {6, 24, 24}, {}, 8},
    {109, "Red eclipse", "", {255, 226, 226}, {34, 6, 14}, {}, 9},
    {110, "Richter vs. Dracula", "", {255, 240, 208}, {10, 12, 34}, {}, 10},
};
constexpr int kPrestigeCount = static_cast<int>(std::size(kPrestigeCards));

constexpr const Card* Find(int id) {
  for (const Card& c : kPrestigeCards) {
    if (c.id == id) return &c;
  }
  for (const Card& c : kCards) {
    if (c.id == id) return &c;
  }
  return nullptr;
}

// ---- Unlocked, chosen, worn --------------------------------------------------------

template <typename Has>  // Has(achievements::Id) -> bool; prestige = the player's level
bool Unlocked(int id, Has&& has, int prestige) {
  const Card* card = Find(id);
  return id == kPlain || (card && (card->level > 0 ? prestige >= card->level : has(card->from)));
}
template <typename Has>
int UnlockedCount(Has&& has, int prestige) {
  return std::clamp(prestige, 0, kPrestigeCount) + static_cast<int>(std::count_if(std::begin(kCards), std::end(kCards), [&](const Card& c) { return has(c.from); }));
}

struct Choice {
  bool on = true, show_team = true;
  int card = kPlain;
  bool operator==(const Choice&) const = default;
};
// What the others see: a card this player may not wear (any more) is the plain one.
template <typename Has>
int Worn(const Choice& c, Has&& has, int prestige) {
  return c.on && Unlocked(c.card, has, prestige) ? c.card : kPlain;
}

// user_data/mod_player_cards.toml: three plain lines.
inline std::string ToText(const Choice& c) {
  return std::string("# F6 > Character > Player Cards\nenabled = ") + (c.on ? "true" : "false") + "\nshow_teammates = " +
         (c.show_team ? "true" : "false") + "\ncard = " + std::to_string(c.card) + "\n";
}
// Whatever is missing, damaged or from a newer version stays at its default.
inline Choice FromText(std::string_view text) {
  Choice c;
  while (!text.empty()) {
    const size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    line = line.substr(0, line.find('#'));
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    const auto trim = [](std::string_view s) {
      const size_t from = s.find_first_not_of(" \t\r"), to = s.find_last_not_of(" \t\r");
      return from == std::string_view::npos ? std::string_view() : s.substr(from, to - from + 1);
    };
    const std::string_view key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
    const auto flag = [&](bool* out) {
      if (value == "true" || value == "false") *out = value == "true";
    };
    if (key == "enabled") flag(&c.on);
    if (key == "show_teammates") flag(&c.show_team);
    if (key == "card" && !value.empty() && value.size() <= 3 && value.find_first_not_of("0123456789") == std::string_view::npos) {
      const int id = std::stoi(std::string(value));
      c.card = Find(id) ? id : kPlain;
    }
  }
  return c;
}

// ---- The packet --------------------------------------------------------------------

constexpr uint8_t kPktPlayerCard = 19;  // extras sideband packet type (extras_packet.h)

#pragma pack(push, 1)
struct CardPacket {
  uint32_t magic = 0;
  uint8_t version = 0;
  uint8_t type = 0;
  uint8_t card = 0;  // 0 = the plain one
  uint8_t reserved = 0;
  uint64_t session_id = 0;  // other parties' packets are dropped
  uint64_t xuid = 0;        // the sender, as the game knows them
  char name[16] = {};       // and as their card shows them
};
#pragma pack(pop)
static_assert(sizeof(CardPacket) == 40);

struct Said {
  int card = kPlain;
  uint64_t xuid = 0;
  std::string name;
};
// False: not for us. A card this version doesn't have is the plain one, and a longer packet of a newer version is read as far as we know it.
inline bool ReadPacket(const uint8_t* data, size_t len, uint64_t session, Said* out) {
  CardPacket pkt;
  if (!data || len < sizeof(pkt)) return false;
  std::memcpy(&pkt, data, sizeof(pkt));
  if (pkt.type != kPktPlayerCard || session == 0 || pkt.session_id != session) return false;
  out->card = Find(pkt.card) ? pkt.card : kPlain;
  out->xuid = pkt.xuid;
  out->name.assign(pkt.name, strnlen(pkt.name, sizeof(pkt.name)));
  return true;
}

// ---- Where things are on a card ------------------------------------------------------

// In the game's 1280 x 720 menu units, measured on a 2560 x 1440 picture of the host's lobby. Everything but kCard is counted from the
// top left corner of the card's paper. The art has one pixel for each unit.
struct Box {
  float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};
constexpr int kRows = 6;
constexpr Box kCard{69.0f, 132.5f, 212.5f, 83.5f};
constexpr float kPitch = 96.0f;  // from one card to the next
constexpr Box kPortrait{5.0f, 24.0f, 52.0f, 58.0f};
constexpr Box kStatus{87.5f, 53.5f, 124.5f, 26.0f};    // online: a free box, the signal bars, the ready mark
constexpr float kBarsLeft = 126.0f;                    // where the free box ends
constexpr Box kFree{89.5f, 55.5f, 35.0f, 22.0f};       // the paper in the free box
constexpr Box kMark{186.0f, 58.0f, 22.0f, 17.0f};      // in the ready mark, and nothing but paper beside the ornament that lies there offline
constexpr Box kBarsFoot{128.0f, 76.0f, 27.0f, 2.5f};    // the lowest part of the bars' black box; paper below the ornament
constexpr Box kThings{86.0f, 48.5f, 125.5f, 33.0f};    // all of either, with paper round it
constexpr Box kTagText{2.5f, 1.0f, 205.5f, 22.0f};     // the player's name
constexpr Box kHeroText{58.5f, 25.5f, 150.0f, 27.0f};  // the character's
constexpr Box kBlank{60.0f, 57.0f, 24.0f, 22.0f};     // nothing but paper on every card
constexpr float kInkBottom = 53.0f;  // no letters below
constexpr Box kOrb{177.5f, 0.0f, 32.0f, 32.0f};         // a Prestige level's, right of the character's name
constexpr float kLayerHigh = 82.5f;  // of what Paint() makes: the letters, and down to the end of kThings

// A card slides in from the left and out again: how far it is from its place.
enum class Slide { kRest, kMoving, kAway };
constexpr Slide SlideOf(float x) {
  return x > -1.0f && x < 1.0f ? Slide::kRest : x > -(kCard.x + kCard.w) && x < 1.0f ? Slide::kMoving : Slide::kAway;
}

constexpr float CardTop(int row) { return kCard.y + kPitch * static_cast<float>(row); }

// The left side of the art is a little darker, so that the names stand out.
inline float Shade(float x) {
  constexpr float kFrom = 128.0f, kTo = 172.0f, kDark = 0.78f;
  const float t = std::clamp((x - kFrom) / (kTo - kFrom), 0.0f, 1.0f);
  return kDark + (1.0f - kDark) * t * t * (3.0f - 2.0f * t);
}

// ---- Reading the picture -------------------------------------------------------------

struct Pixels {  // R, G, B, anything
  const uint8_t* at = nullptr;
  int w = 0, h = 0;
  size_t stride = 0;
};

// One place for a card.
struct Seen {
  bool up = false;          // a player's card lies here, face up
  float light = 1.0f;       // how bright: less than 1 while the page fades
  bool box_empty = false;   // nothing in the free box
  bool online = false;      // the bars and the mark are there. Else the game's ornament lies in their place: the art covers it
  int w = 0, h = 0;         // of `ink` and `cover`: the card's width, and down to kLayerHigh
  std::vector<uint8_t> ink; // the letters, 0..255
  std::vector<uint8_t> cover;  // in kThings: 0 = the game's picture stays, 255 = its paper, between = the edge of a thing on the paper
  uint64_t key = 0;         // changes with the letters
};

constexpr float kPaperLight = 154.0f;  // of the paper, at full brightness
constexpr float kDarkest = 0.35f;      // darker than this is no card any more

struct Patch {
  float r = 0.0f, g = 0.0f, b = 0.0f, light = 0.0f, spread = 0.0f;
};
inline Patch Measure(const Pixels& px, const Box& game, float card_x, float card_y, const Box& b) {
  const float k = game.w / 1280.0f, ky = game.h / 720.0f;
  const auto at = [](float v, int most) { return std::clamp(static_cast<int>(std::lround(v)), 0, most); };
  const int x0 = at(game.x + (card_x + b.x) * k, px.w), x1 = at(game.x + (card_x + b.x + b.w) * k, px.w);
  const int y0 = at(game.y + (card_y + b.y) * ky, px.h), y1 = at(game.y + (card_y + b.y + b.h) * ky, px.h);
  Patch out;
  double sum[3] = {}, light = 0.0, square = 0.0;
  int n = 0;
  for (int y = y0; y < y1; ++y) {
    const uint8_t* p = px.at + px.stride * static_cast<size_t>(y) + static_cast<size_t>(x0) * 4u;
    for (int x = x0; x < x1; ++x, p += 4, ++n) {
      const double l = (p[0] + p[1] + p[2]) / 3.0;
      for (int c = 0; c < 3; ++c) sum[c] += p[c];
      light += l;
      square += l * l;
    }
  }
  if (n == 0) return out;
  out.r = static_cast<float>(sum[0] / n), out.g = static_cast<float>(sum[1] / n), out.b = static_cast<float>(sum[2] / n);
  out.light = static_cast<float>(light / n);
  out.spread = static_cast<float>(std::sqrt(std::max(0.0, square / n - (light / n) * (light / n))));
  return out;
}
// The card's tan paper, even and bright enough. The back of an empty place has gold lions on black: far from even.
inline bool IsPaper(const Patch& p) {
  return p.light >= kPaperLight * kDarkest && p.light <= kPaperLight * 1.45f && p.spread <= p.light * 0.12f && p.r > p.g && p.g > p.b &&
         p.r - p.b >= p.light * 0.12f && p.r - p.b <= p.light * 0.60f;
}

// What lies on the paper in kThings, and what is only paper. The game puts different things there (the ready mark and the signal bars online,
// an ornament offline), so nothing about their shape is taken for granted: the paper is followed from its edges until something ends it.
inline void Cover(const Pixels& px, int card_x, int card_y, float kx, float ky, Seen* s) {
  const auto n = static_cast<size_t>(s->w) * static_cast<size_t>(s->h);
  s->cover.assign(n, 0);
  const int x0 = static_cast<int>(std::lround(kThings.x * kx)), x1 = std::min(s->w, static_cast<int>(std::lround((kThings.x + kThings.w) * kx)));
  const int y0 = static_cast<int>(std::lround(kThings.y * ky)), y1 = std::min(s->h, static_cast<int>(std::lround((kThings.y + kThings.h) * ky)));
  const auto place = [&](int x, int y) { return static_cast<size_t>(y * s->w + x); };
  const auto pixel = [&](int x, int y) { return px.at + px.stride * static_cast<size_t>(card_y + y) + static_cast<size_t>(card_x + x) * 4u; };
  const auto light = [&](const uint8_t* p) { return static_cast<float>(p[0] + p[1] + p[2]) / 3.0f / s->light; };
  const auto paper = [&](int x, int y) {
    const uint8_t* p = pixel(x, y);
    const float l = light(p), warm = static_cast<float>(p[0] - p[2]) / s->light;
    return l > 98.0f && l < 220.0f && p[0] >= p[1] && p[1] >= p[2] && warm > l * 0.08f && warm < l * 0.52f;
  };
  // One patch of neighbours that `same` takes, from (x, y): marked in `seen`, its places in `out`.
  std::vector<uint8_t> seen(n);
  std::vector<std::pair<int, int>> out;
  const auto fill = [&](int x, int y, bool corners, const auto& same) {
    const auto add = [&](int xx, int yy) {
      if (xx < x0 || xx >= x1 || yy < y0 || yy >= y1 || seen[place(xx, yy)] || !same(xx, yy)) return;
      seen[place(xx, yy)] = 1;
      out.emplace_back(xx, yy);
    };
    size_t at = out.size();
    add(x, y);
    for (; at < out.size(); ++at) {
      const auto [cx, cy] = out[at];
      for (int d = -1; d <= 1; d += 2) add(cx + d, cy), add(cx, cy + d);
      if (!corners) continue;
      for (int d = -1; d <= 1; d += 2) add(cx + d, cy - 1), add(cx + d, cy + 1);
    }
  };
  for (int x = x0; x < x1; ++x) fill(x, y0, false, paper), fill(x, y1 - 1, false, paper);
  for (int y = y0; y < y1; ++y) fill(x0, y, false, paper), fill(x1 - 1, y, false, paper);
  for (const auto& [x, y] : out) s->cover[place(x, y)] = 255;
  // The rest are things, except what ends above them (the foot of a letter) and specks. A thing is no letter.
  const float unit = kx * ky;
  const int foot = static_cast<int>(std::lround(kInkBottom * ky));
  const auto rest = [&](int x, int y) { return s->cover[place(x, y)] == 0; };
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      if (seen[place(x, y)] || !rest(x, y)) continue;
      out.clear();
      fill(x, y, true, rest);
      const bool low = std::any_of(out.begin(), out.end(), [&](const auto& p) { return p.second >= foot; });
      const bool thing = low && static_cast<float>(out.size()) >= 6.0f * unit;
      for (const auto& [xx, yy] : out) {
        if (thing) s->ink[place(xx, yy)] = 0;
        else s->cover[place(xx, yy)] = 255;
      }
    }
  }
  // The player wants to see the art: the ornament and an empty box give way to it.
  const int bars = static_cast<int>(std::lround(kBarsLeft * kx));
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < (!s->online ? x1 : s->box_empty ? std::min(x1, bars) : x0); ++x) s->cover[place(x, y)] = 255;
  }
  // Where a thing's dark edge runs out into the paper, half of the paper would stay as a light line.
  const std::vector<uint8_t> hard = s->cover;
  const int reach = std::max(1, static_cast<int>(std::lround(kx * 0.5f)));
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      if (hard[place(x, y)]) continue;
      bool near_paper = false;
      for (int d = -reach; d <= reach && !near_paper; ++d) {
        near_paper = (x + d >= x0 && x + d < x1 && hard[place(x + d, y)]) || (y + d >= y0 && y + d < y1 && hard[place(x, y + d)]);
      }
      const float l = light(pixel(x, y));
      if (near_paper && l > 24.0f && l < 150.0f) s->cover[place(x, y)] = static_cast<uint8_t>(l / kPaperLight * 254.0f);
    }
  }
  // One pixel more all round: on the screen the hole in the art may begin a pixel beside this one.
  for (int y = std::max(0, y0 - 1); y < std::min(s->h, y1 + 1); ++y) {
    for (int x = std::max(0, x0 - 1); x < std::min(s->w, x1 + 1); ++x) {
      if (x < x0 || x >= x1 || y < y0 || y >= y1) s->cover[place(x, y)] = 255;
    }
  }
}

// `game` = where the game's 1280 x 720 units lie in the picture.
inline Seen Look(const Pixels& px, const Box& game, int row) {
  Seen s;
  if (!px.at || px.w < 320 || px.h < 180 || !(game.w > 0.0f) || !(game.h > 0.0f) || row < 0 || row >= kRows) return s;
  const float left = kCard.x, top = CardTop(row);
  const Patch blank = Measure(px, game, left, top, kBlank);
  if (!IsPaper(blank)) return s;
  s.light = std::min(1.0f, blank.light / kPaperLight);
  const float kx = game.w / 1280.0f, ky = game.h / 720.0f;
  const int x0 = static_cast<int>(std::lround(game.x + left * kx)), y0 = static_cast<int>(std::lround(game.y + top * ky));
  s.box_empty = IsPaper(Measure(px, game, left, top, kFree));
  s.w = static_cast<int>(std::lround(kCard.w * kx)), s.h = static_cast<int>(std::lround(kLayerHigh * ky));
  if (x0 < 0 || y0 < 0 || x0 + s.w > px.w || y0 + s.h > px.h) return {};
  s.ink.assign(static_cast<size_t>(s.w) * static_cast<size_t>(s.h), 0);
  // The letters are black, the paper never is. Their grey edge stays with the paper: the light letters get one of their own.
  const auto read = [&](const Box& b, float black) {
    const int bx0 = static_cast<int>(std::lround(b.x * kx)), bx1 = std::min(s.w, static_cast<int>(std::lround((b.x + b.w) * kx)));
    const int by0 = static_cast<int>(std::lround(b.y * ky)), by1 = std::min(s.h, static_cast<int>(std::lround((b.y + b.h) * ky)));
    for (int y = by0; y < by1; ++y) {
      const uint8_t* p = px.at + px.stride * static_cast<size_t>(y0 + y) + static_cast<size_t>(x0 + bx0) * 4u;
      for (int x = bx0; x < bx1; ++x, p += 4) {
        const float l = static_cast<float>(p[0] + p[1] + p[2]) / 3.0f / s.light;
        const float a = std::clamp((black + 18.0f - l) / 36.0f, 0.0f, 1.0f);
        s.ink[static_cast<size_t>(y * s.w + x)] = static_cast<uint8_t>(std::lround(a * 255.0f));
      }
    }
  };
  read(kTagText, 86.0f);
  read(kHeroText, 80.0f);
  const Patch bars = Measure(px, game, left, top, kBarsFoot);
  s.online = !IsPaper(Measure(px, game, left, top, kMark)) || bars.light < kPaperLight * 0.25f * s.light;
  Cover(px, x0, y0, kx, ky, &s);
  float found[2] = {};
  for (int y = 0; y < s.h; ++y) {
    for (int x = 0; x < s.w; ++x) found[static_cast<float>(y) >= (kTagText.y + kTagText.h) * ky] += static_cast<float>(s.ink[static_cast<size_t>(y * s.w + x)]) / 255.0f;
  }
  // A name that can't be read must not vanish under the art: then the card stays as the game draws it.
  const float unit = kx * ky;
  if (found[0] < 6.0f * unit || found[1] < 12.0f * unit || found[0] > 1700.0f * unit || found[1] > 1700.0f * unit) return {};
  uint64_t key = 14695981039346656037ull;
  for (const uint8_t v : s.ink) key = (key ^ (v >> 5)) * 1099511628211ull;
  for (const uint8_t v : s.cover) key = (key ^ (v >> 5)) * 1099511628211ull;
  s.key = (key ^ static_cast<uint64_t>(s.w)) | 1u;
  s.up = true;
  return s;
}

// What goes over the art, R, G, B, A, as wide and high as `ink`: the letters in the card's colours with a dark edge of one unit round them,
// and the art itself (`art`: R, G, B, A, `art_w` x `art_h` for the whole card) where kThings has only paper.
inline std::vector<uint8_t> Paint(const Seen& s, const Card& card, const uint8_t* art, int art_w, int art_h) {
  const int r = std::max(1, static_cast<int>(std::lround(static_cast<float>(s.w) / kCard.w)));
  const auto n = static_cast<size_t>(s.w) * static_cast<size_t>(s.h);
  std::vector<uint8_t> wide(n), rim(n);
  for (int pass = 0; pass < 2; ++pass) {  // the brightest within r, first along the lines, then down
    const std::vector<uint8_t>& from = pass == 0 ? s.ink : wide;
    std::vector<uint8_t>& to = pass == 0 ? wide : rim;
    for (int y = 0; y < s.h; ++y) {
      for (int x = 0; x < s.w; ++x) {
        uint8_t most = 0;
        for (int d = -r; d <= r; ++d) {
          const int xx = pass == 0 ? x + d : x, yy = pass == 0 ? y : y + d;
          if (xx >= 0 && yy >= 0 && xx < s.w && yy < s.h) most = std::max(most, from[static_cast<size_t>(yy * s.w + xx)]);
        }
        to[static_cast<size_t>(y * s.w + x)] = most;
      }
    }
  }
  std::vector<uint8_t> out(n * 4u);
  for (size_t i = 0; i < n; ++i) {
    // The letter over its edge, as one half-clear pixel
    const float a = static_cast<float>(s.ink[i]) / 255.0f, b = static_cast<float>(rim[i]) / 255.0f * (1.0f - a), all = a + b;
    const auto mix = [&](uint8_t t, uint8_t e) { return static_cast<uint8_t>(all > 0.0f ? std::lround((t * a + e * b) / all) : e); };
    out[i * 4u] = mix(card.text.r, card.edge.r);
    out[i * 4u + 1u] = mix(card.text.g, card.edge.g);
    out[i * 4u + 2u] = mix(card.text.b, card.edge.b);
    out[i * 4u + 3u] = static_cast<uint8_t>(std::lround(all * 255.0f));
    if (!s.cover[i] || !art || art_w <= 0 || art_h <= 0) continue;
    const float x = (static_cast<float>(i % static_cast<size_t>(s.w)) + 0.5f) / static_cast<float>(s.w);
    const float y = (static_cast<float>(i / static_cast<size_t>(s.w)) + 0.5f) / static_cast<float>(s.h) * kLayerHigh / kCard.h;
    const uint8_t* under = art + static_cast<size_t>(std::min(art_h - 1, static_cast<int>(y * static_cast<float>(art_h))) * art_w +
                                                     std::min(art_w - 1, static_cast<int>(x * static_cast<float>(art_w)))) * 4u;
    const float shade = static_cast<float>(s.cover[i]) / 255.0f * Shade(x * kCard.w);
    for (size_t c = 0; c < 3; ++c) {
      out[i * 4u + c] = static_cast<uint8_t>(std::lround(static_cast<float>(out[i * 4u + c]) * all + static_cast<float>(under[c]) * shade * (1.0f - all)));
    }
    out[i * 4u + 3u] = 255;
  }
  return out;
}

// ---- Whose card is it ------------------------------------------------------------------

struct Player {
  std::string name;
  uint64_t xuid = 0;
  int card = kPlain;
  int prestige = 0;  // their level
};
constexpr int kNobody = -1;

// `players`: this one first, then everybody whose choice is known. `texts`: the names the game wrote on the cards, "" = not found.
// Returns a place in `players` for each card, kNobody = leave it as it is.
inline std::array<int, kRows> Whose(const std::array<bool, kRows>& up, const std::vector<Player>& players,
                                    const std::array<std::string, kRows>& texts) {
  std::array<int, kRows> out;
  out.fill(kNobody);
  std::vector<bool> used(players.size());
  const auto give = [&](int row, int player) {
    out[static_cast<size_t>(row)] = player;
    used[static_cast<size_t>(player)] = true;
  };
  const int cards = static_cast<int>(std::count(up.begin(), up.end(), true));
  if (players.empty() || cards == 0) return out;
  const auto alone = static_cast<size_t>(std::find(up.begin(), up.end(), true) - up.begin());
  const bool other = std::any_of(players.begin() + 1, players.end(), [&](const Player& p) { return p.name == texts[alone]; });
  if (cards == 1 && (!other || players[0].name == texts[alone])) {  // the only card is this player's, unless it says something else
    give(static_cast<int>(alone), 0);
    return out;
  }
  // The name on the card. Two players with one name can't be told apart by it.
  for (int row = 0; row < kRows; ++row) {
    const std::string& text = texts[static_cast<size_t>(row)];
    if (!up[static_cast<size_t>(row)] || text.empty() || std::count(texts.begin(), texts.end(), text) != 1) continue;
    const auto same = [&](const Player& p) { return p.name == text; };
    if (std::count_if(players.begin(), players.end(), same) != 1) continue;
    give(row, static_cast<int>(std::find_if(players.begin(), players.end(), same) - players.begin()));
  }
  // One card and one player left over
  if (static_cast<int>(players.size()) == cards && std::count(used.begin(), used.end(), false) == 1) {
    for (int row = 0; row < kRows; ++row) {
      if (up[static_cast<size_t>(row)] && out[static_cast<size_t>(row)] == kNobody) {
        give(row, static_cast<int>(std::find(used.begin(), used.end(), false) - used.begin()));
      }
    }
  }
  return out;
}

// The characters' names as short as on their cards, for the pictures in the menu.
constexpr const char* kHeroes[] = {"", "Soma", "Alucard", "Jonathan", "Julius", "Richter", "Shanoa", "Charlotte", "Yoko", "Maria", "Simon", "Getsu Fuma", "Sorin", "Rafe"};

}  // namespace harmony::player_cards
