// Offline unit test for the player cards (src/player_cards_core.h): unlock rules, saved choice, packet, whose card is whose, and finding
// and reading a card in a picture of the lobby. The picture is made up here. No game files needed; reads mod_assets/player_cards.
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/player_cards_core_test.cpp -o player_cards_core_test   (one line)
//   ./player_cards_core_test
// Exit code 0 = every check passed.

#include "player_cards_core.h"
#include "png_core.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

using namespace harmony::player_cards;

static int g_fail = 0;
#define CHECK_FOR(cond, name)                                                  \
  do {                                                                         \
    if (!(cond)) {                                                             \
      ++g_fail;                                                                \
      std::printf("FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, name, #cond);   \
    }                                                                          \
  } while (0)
#define CHECK(cond) CHECK_FOR(cond, "-")

static void List() {
  std::set<int> ids;
  std::set<std::string> names, files;
  std::set<Ach> from;
  for (const Card& c : kCards) {
    ids.insert(c.id), names.insert(c.name), files.insert(c.file), from.insert(c.from);
    const auto bright = [](Rgb x) { return x.r + x.g + x.b; };
    CHECK_FOR(bright(c.text) > bright(c.edge) + 300, c.name);  // light letters, dark edge
  }
  CHECK(kCardCount == 30);
  CHECK(ids.size() == 30 && *ids.begin() == 1 && *ids.rbegin() == 30);
  CHECK(names.size() == 30 && files.size() == 30);
  CHECK(from.size() == 30);  // each its own achievement
  CHECK(!Find(0) && !Find(31) && !Find(100) && !Find(111) && !Find(-1));

  CHECK(kPrestigeCount == 10);
  for (int i = 0; i < kPrestigeCount; ++i) {
    const Card& c = kPrestigeCards[i];
    CHECK_FOR(c.id == 101 + i && c.level == 1 + i && Find(c.id) == &c && names.insert(c.name).second, c.name);
    CHECK_FOR(c.text.r + c.text.g + c.text.b > c.edge.r + c.edge.g + c.edge.b + 300, c.name);
  }

  const auto dir = std::filesystem::path(__FILE__).parent_path() / ".." / ".." / "mod_assets" / "player_cards";
  size_t there = 0;
  for (const auto& e : std::filesystem::directory_iterator(dir)) there += e.path().extension() == ".png" ? 1u : 0u;
  CHECK(there == 30);
  for (const Card& c : kCards) {
    std::ifstream in(dir / (std::string(c.file) + ".png"), std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto p = harmony::png::Read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    CHECK_FOR(p.w == 213 && p.h == 84 && p.rgba.size() == 213u * 84u * 4u, c.file);
  }
}

static void Unlocking() {
  const auto none = [](Ach) { return false; };
  const auto all = [](Ach) { return true; };
  const auto one = [](Ach a) { return a == Ach::kColdSnap; };
  CHECK(Unlocked(kPlain, none, 0) && !Unlocked(4, none, 0) && Unlocked(4, one, 0) && !Unlocked(5, one, 0) && Unlocked(30, all, 0));
  CHECK(!Unlocked(31, all, 0) && !Unlocked(101, all, 0) && !Unlocked(-1, all, 0));
  CHECK(UnlockedCount(none, 0) == 0 && UnlockedCount(one, 0) == 1 && UnlockedCount(all, 0) == 30);
  CHECK(Unlocked(101, none, 1) && !Unlocked(102, all, 1) && Unlocked(110, none, 10) && !Unlocked(110, all, 9) && !Unlocked(111, all, 10));
  CHECK(UnlockedCount(all, 4) == 34 && UnlockedCount(none, 99) == 10);
  CHECK(Worn({true, true, 104}, none, 4) == 104 && Worn({true, true, 104}, all, 3) == kPlain);
  CHECK(Worn({true, true, 4}, one, 0) == 4);
  CHECK(Worn({true, false, 4}, one, 0) == 4);   // hiding the others' doesn't hide one's own
  CHECK(Worn({false, true, 4}, one, 0) == kPlain);
  CHECK(Worn({true, true, 5}, one, 0) == kPlain);  // chosen in a copied file, but not earned
  CHECK(Worn({true, true, 99}, all, 0) == kPlain);
}

static void Saving() {
  for (const Choice& c : {Choice{}, Choice{false, true, 7}, Choice{true, false, 30}, Choice{false, false, 0}, Choice{true, true, 110}}) CHECK(FromText(ToText(c)) == c);
  const Choice fresh;
  CHECK(fresh.on && fresh.show_team && fresh.card == kPlain);
  CHECK(FromText("") == fresh);
  CHECK(FromText("garbage\0\x01\xff = = \n\n[x]\ncard") == fresh);
  CHECK(FromText("card = 99999999999999999999\nenabled = maybe\n") == fresh);
  CHECK(FromText("card = 31\n") == fresh && FromText("card = -1\n") == fresh && FromText("card = \"4\"\n") == fresh);
  CHECK((FromText("enabled=false\r\ncard = 12  # mine\r\nnew_thing = 5\r\n") == Choice{false, true, 12}));
  CHECK((FromText("card = 3") == Choice{true, true, 3}));  // no line end
}

static void Packets() {
  CardPacket pkt;
  pkt.type = kPktPlayerCard;
  pkt.card = 9;
  pkt.session_id = 77;
  pkt.xuid = 0x0009000012345678ull;
  std::memcpy(pkt.name, "Belmont", 8);
  const auto* data = reinterpret_cast<const uint8_t*>(&pkt);
  Said said;
  CHECK(ReadPacket(data, sizeof(pkt), 77, &said) && said.card == 9 && said.xuid == pkt.xuid && said.name == "Belmont");
  CHECK(!ReadPacket(data, sizeof(pkt), 78, &said));  // another party
  CHECK(!ReadPacket(data, sizeof(pkt), 0, &said));
  CHECK(!ReadPacket(nullptr, sizeof(pkt), 77, &said));
  for (size_t n = 0; n < sizeof(pkt); ++n) CHECK(!ReadPacket(data, n, 77, &said));
  std::vector<uint8_t> longer(data, data + sizeof(pkt));
  longer.resize(200, 0xEE);
  CHECK(ReadPacket(longer.data(), longer.size(), 77, &said) && said.card == 9);
  for (const int id : {0, 31, 111, 255}) {  // a card of a newer version
    pkt.card = static_cast<uint8_t>(id);
    CHECK(ReadPacket(data, sizeof(pkt), 77, &said) && said.card == kPlain);
  }
  std::memset(pkt.name, 'x', sizeof(pkt.name));  // no end
  CHECK(ReadPacket(data, sizeof(pkt), 77, &said) && said.name.size() == 16);
  pkt.type = 18;
  CHECK(!ReadPacket(data, sizeof(pkt), 77, &said));
}

// ---- A lobby, made up: tan cards with black letters, dark backs with a bright pattern ----------------

struct Lobby {
  int w, h;
  Box game;
  std::vector<uint8_t> px;
  Lobby(int width, int height, Box where) : w(width), h(height), game(where), px(static_cast<size_t>(width * height) * 4u, 20) {}
  Pixels View() const { return {px.data(), w, h, static_cast<size_t>(w) * 4u}; }
  void Fill(float x, float y, float bw, float bh, Rgb c, float light = 1.0f) {  // in menu units
    const float kx = game.w / 1280.0f, ky = game.h / 720.0f;
    for (int yy = static_cast<int>(std::lround(game.y + y * ky)); yy < static_cast<int>(std::lround(game.y + (y + bh) * ky)); ++yy) {
      for (int xx = static_cast<int>(std::lround(game.x + x * kx)); xx < static_cast<int>(std::lround(game.x + (x + bw) * kx)); ++xx) {
        uint8_t* p = &px[static_cast<size_t>(yy * w + xx) * 4u];
        p[0] = static_cast<uint8_t>(c.r * light), p[1] = static_cast<uint8_t>(c.g * light), p[2] = static_cast<uint8_t>(c.b * light);
      }
    }
  }
  // What the game puts at the bottom of a card: the free box, the signal bars and the ready mark online, its ornament offline
  void Online(int row, bool box_empty, float light = 1.0f, Rgb mark = {200, 30, 30}) {
    const float x = kCard.x, y = CardTop(row);
    Fill(x + 88, y + 54, 37.5f, 25, {24, 18, 14}, light);
    Fill(x + 89, y + 55, 35.5f, 23, {184, 154, 124}, light);
    if (!box_empty) Fill(x + kFree.x + 4, y + kFree.y + 3, 20, 14, {30, 90, 30}, light);
    Fill(x + 126, y + 54, 30.5f, 25, {4, 4, 2}, light);
    Fill(x + 131, y + 60, 2, 14, {240, 238, 214}, light);
    Fill(x + 157.5f, y + 54, 53.5f, 25, mark, light);
  }
  void Ornament(int row, float light = 1.0f, float solid = 1.0f) {  // gold with a dark edge, heads that reach into the letters' lines, holes with paper
    const float x = kCard.x, y = CardTop(row);
    const Rgb paper{184, 154, 124};
    const auto mix = [&](Rgb c) {
      const auto one = [&](uint8_t a, uint8_t b) { return static_cast<uint8_t>(static_cast<float>(a) * solid + static_cast<float>(b) * (1.0f - solid)); };
      return Rgb{one(c.r, paper.r), one(c.g, paper.g), one(c.b, paper.b)};
    };
    for (const float side : {92.0f, 162.0f}) {
      Fill(x + side, y + 50, 16, 30, mix({8, 6, 4}), light);
      Fill(x + side + 1, y + 51, 14, 28, mix({178, 140, 66}), light);
      Fill(x + side + 5, y + 64, 6, 8, mix({8, 6, 4}), light);
      Fill(x + side + 6, y + 65, 4, 6, paper, light);
    }
    Fill(x + 108, y + 57, 54, 15, mix({2, 2, 2}), light);
  }
  void FaceUp(int row, float light = 1.0f, bool letters = true) {
    const float x = kCard.x, y = CardTop(row);
    Fill(x, y, kCard.w, kCard.h, {184, 154, 124}, light);
    Fill(x + kPortrait.x, y + kPortrait.y, kPortrait.w, kPortrait.h, {40, 60, 120}, light);
    if (!letters) return;
    for (int i = 0; i < 8; ++i) Fill(x + 8.0f + 10.0f * static_cast<float>(i), y + 6, 3, 12, {10, 8, 8}, light);
    for (int i = 0; i < 6; ++i) Fill(x + 70.0f + 14.0f * static_cast<float>(i), y + 30, 5, 16, {10, 8, 8}, light);
  }
  void FaceDown(int row) {
    Fill(kCard.x, CardTop(row), kCard.w, kCard.h, {16, 12, 12});
    for (int i = 0; i < 26; i += 2) Fill(kCard.x + 8.0f * static_cast<float>(i), CardTop(row), 5, kCard.h, {190, 150, 90});
  }
};

static void Reading() {
  struct Size {
    int w, h;
    Box game;
    const char* name;
  };
  for (const Size& size : {Size{1280, 720, {0, 0, 1280, 720}, "720p"}, Size{2560, 1440, {0, 0, 2560, 1440}, "1440p"}, Size{3840, 2160, {0, 0, 3840, 2160}, "4K"},
                           Size{3440, 1440, {440, 0, 2560, 1440}, "21:9"}, Size{1920, 1200, {0, 60, 1920, 1080}, "16:10"}}) {
    for (const float light : {1.0f, 0.6f}) {
      Lobby lobby(size.w, size.h, size.game);
      lobby.FaceUp(0, light), lobby.Online(0, true, light);
      lobby.FaceUp(1, light), lobby.Online(1, false, light);
      for (int row = 2; row < kRows; ++row) lobby.FaceDown(row);
      const Seen a = Look(lobby.View(), size.game, 0), b = Look(lobby.View(), size.game, 1);
      CHECK_FOR(a.up && b.up, size.name);
      CHECK_FOR(a.box_empty && !b.box_empty, size.name);
      CHECK_FOR(std::abs(a.light - light) < 0.03f, size.name);
      for (int row = 2; row < kRows; ++row) CHECK_FOR(!Look(lobby.View(), size.game, row).up, size.name);
      CHECK_FOR(a.key != 0 && a.ink == b.ink && a.key != b.key, size.name);  // the same letters, another box
      // A letter, the paper beside it, and nothing where the portrait is
      const auto ink = [&](float x, float y) {
        return a.ink[static_cast<size_t>(static_cast<int>(y * size.game.h / 720.0f) * a.w + static_cast<int>(x * size.game.w / 1280.0f))];
      };
      CHECK_FOR(ink(9.5f, 12) == 255 && ink(14, 12) == 0 && ink(72.5f, 38) == 255 && ink(30, 40) == 0, size.name);
      const Card& card = *Find(4);
      const std::vector<uint8_t> out = Paint(a, card, nullptr, 0, 0);
      CHECK_FOR(out.size() == a.ink.size() * 4u, size.name);
      const auto at = [&](float x, float y) {
        return &out[static_cast<size_t>(static_cast<int>(y * size.game.h / 720.0f) * a.w + static_cast<int>(x * size.game.w / 1280.0f)) * 4u];
      };
      CHECK_FOR(at(9.5f, 12)[0] == card.text.r && at(9.5f, 12)[3] == 255, size.name);
      CHECK_FOR(at(11.5f, 12)[2] == card.edge.b && at(11.5f, 12)[3] == 255, size.name);
      CHECK_FOR(at(15, 12)[3] == 0, size.name);
    }
  }
  const Box all{0, 0, 1280, 720};
  Lobby lobby(1280, 720, all);
  for (int row = 0; row < kRows; ++row) CHECK(!Look(lobby.View(), all, row).up);  // some dark page
  lobby.FaceUp(0, 0.2f);
  CHECK(!Look(lobby.View(), all, 0).up);  // nearly black
  lobby.FaceUp(0, 1.0f, false);
  CHECK(!Look(lobby.View(), all, 0).up);  // no names: nothing may be covered
  Lobby paper(1280, 720, all);
  paper.Fill(0, 0, 1280, 720, {184, 154, 124});
  for (int row = 0; row < kRows; ++row) CHECK(!Look(paper.View(), all, row).up);  // a page of plain paper
  CHECK(!Look(lobby.View(), all, -1).up && !Look(lobby.View(), all, kRows).up);
  CHECK(!Look({}, all, 0).up && !Look(lobby.View(), {0, 0, 0, 0}, 0).up);
  CHECK(!Look(lobby.View(), {600, 400, 1280, 720}, 5).up);  // reaches out of the picture
}

// The place of the bars, the ready mark and the ornament: no paper of the game's may stay to be seen, whatever lies there.
static void Bottom() {
  std::vector<uint8_t> art(213u * 84u * 4u, 255);
  for (size_t i = 0; i < art.size(); i += 4) art[i] = 10, art[i + 1] = 200, art[i + 2] = 90;
  const Card& card = *Find(2);
  struct Size {
    int w, h;
    const char* name;
  };
  for (const Size& size : {Size{1280, 720, "720p"}, Size{1920, 1080, "1080p"}, Size{2560, 1440, "1440p"}, Size{3840, 2160, "4K"}}) {
    const Box all{0, 0, static_cast<float>(size.w), static_cast<float>(size.h)};
    const float k = all.w / 1280.0f;
    for (const float light : {1.0f, 0.6f}) {
      Lobby lobby(size.w, size.h, all);
      for (int row = 0; row < kRows; ++row) lobby.FaceUp(row, light);
      // The foot of a letter that reaches down beside the ornament's heads
      for (int row = 0; row < kRows; ++row) lobby.Fill(kCard.x + 112, CardTop(row) + 46, 5, 5, {10, 8, 8}, light);
      lobby.Online(0, true, light);
      lobby.Online(1, false, light);
      lobby.Online(2, true, light, {40, 150, 60});  // another mark
      lobby.Ornament(3, light);
      lobby.Ornament(4, light, 0.4f);  // on its way in or out
      std::array<Seen, kRows> seen;    // the last one: nothing but paper, between the two
      for (int row = 0; row < kRows; ++row) seen[static_cast<size_t>(row)] = Look(lobby.View(), all, row);
      for (int row = 0; row < kRows; ++row) {
        const Seen& s = seen[static_cast<size_t>(row)];
        const std::string name = std::string(size.name) + " card " + std::to_string(row + 1) + (light < 1.0f ? " dim" : "");
        CHECK_FOR(s.up && s.online == (row < 3), name.c_str());
        if (!s.up) continue;
        const std::vector<uint8_t> out = Paint(s, card, art.data(), 213, 84);
        const auto at = [&](float x, float y) { return static_cast<size_t>(static_cast<int>(y * k) * s.w + static_cast<int>(x * k)); };
        // Letters: the same on all six. None from the ornament, not even from its heads.
        CHECK_FOR(s.ink == seen[5].ink, name.c_str());
        CHECK_FOR(s.ink[at(114, 50)] == 255, name.c_str());
        // Whatever still shows the game's picture is a thing, never its paper.
        int paper = 0, open = 0;
        for (int y = static_cast<int>(std::lround(kThings.y * k)); y < static_cast<int>(std::lround((kThings.y + kThings.h) * k)); ++y) {
          for (int x = static_cast<int>(std::lround(kThings.x * k)); x < static_cast<int>(std::lround((kThings.x + kThings.w) * k)); ++x) {
            const auto i = static_cast<size_t>(y * s.w + x);
            if (out[i * 4u + 3u] == 255) continue;
            ++open;
            const uint8_t* p = &lobby.px[static_cast<size_t>((static_cast<int>(std::lround(CardTop(row) * k)) + y) * lobby.w + static_cast<int>(std::lround(kCard.x * k)) + x) * 4u];
            paper += p[0] == static_cast<uint8_t>(184 * light) && p[1] == static_cast<uint8_t>(154 * light);
          }
        }
        CHECK_FOR(row == 1 ? paper > 0 && paper < 600 * k * k : paper == 0, name.c_str());  // only inside a box that holds something
        CHECK_FOR((open > 0) == (row < 3), name.c_str());
        // The bars and the mark stay, an empty box gives way to the art, one that holds something stays.
        CHECK_FOR(out[at(140, 66) * 4u + 3u] == (row < 3 ? 0 : 255) && out[at(185, 66) * 4u + 3u] == (row < 3 ? 0 : 255), name.c_str());
        CHECK_FOR(out[at(100, 66) * 4u + 3u] == (row == 1 ? 0 : 255), name.c_str());
        // The art as bright as beside the hole
        CHECK_FOR(out[at(105, 81) * 4u + 1u] == static_cast<uint8_t>(std::lround(200.0f * Shade(105.0f))), name.c_str());
      }
      CHECK_FOR(seen[0].key != seen[3].key && seen[0].key != seen[1].key, size.name);
    }
  }
}

static void WhoseIsIt() {
  using Rows = std::array<bool, kRows>;
  using Texts = std::array<std::string, kRows>;
  using Out = std::array<int, kRows>;
  const Rows one{true}, two{true, true}, three{true, true, true};
  const std::vector<Player> me{{"Simon", 1, 3}}, pair{{"Simon", 1, 3}, {"Maria", 2, 5}}, trio{{"Simon", 1, 3}, {"Maria", 2, 5}, {"Julius", 3, 0}};
  CHECK((Whose(one, me, {}) == Out{0, -1, -1, -1, -1, -1}));
  CHECK((Whose({}, me, {}) == Out{-1, -1, -1, -1, -1, -1}));
  CHECK((Whose(one, {}, {}) == Out{-1, -1, -1, -1, -1, -1}));
  CHECK((Whose(one, pair, Texts{"Maria"}) == Out{1, -1, -1, -1, -1, -1}));  // the other's, for a moment
  // By name
  CHECK((Whose(two, pair, Texts{"Maria", "Simon"}) == Out{1, 0, -1, -1, -1, -1}));
  // One name is enough for two, but not for three
  CHECK((Whose(two, pair, Texts{"Maria"}) == Out{1, 0, -1, -1, -1, -1}));
  CHECK((Whose(three, trio, Texts{"Maria"}) == Out{1, -1, -1, -1, -1, -1}));
  // A player whose mod says nothing: their card stays as it is, and so do cards nothing is known about
  CHECK((Whose(three, pair, Texts{"Simon", "Sypha", "Maria"}) == Out{0, -1, 1, -1, -1, -1}));
  CHECK((Whose(two, me, {}) == Out{-1, -1, -1, -1, -1, -1}));
  // Two with the same name: nothing tells them apart, so both cards stay as they are
  const std::vector<Player> twins{{"Player", 1, 3}, {"Player", 2, 5}};
  CHECK((Whose(two, twins, Texts{"Player", "Player"}) == Out{-1, -1, -1, -1, -1, -1}));
}

static void Sliding() {
  CHECK(SlideOf(0.0f) == Slide::kRest && SlideOf(-0.6f) == Slide::kRest);
  CHECK(SlideOf(-14.5f) == Slide::kMoving && SlideOf(-280.0f) == Slide::kMoving);
  CHECK(SlideOf(-282.0f) == Slide::kAway && SlideOf(-341.0f) == Slide::kAway);
  CHECK(SlideOf(700.0f) == Slide::kAway && SlideOf(std::nanf("")) == Slide::kAway);  // not a place for a card
}

int main() {
  List();
  Unlocking();
  Saving();
  Packets();
  Reading();
  Bottom();
  WhoseIsIt();
  Sliding();
  std::printf(g_fail ? "%d checks failed\n" : "player cards: all checks passed\n", g_fail);
  return g_fail ? 1 : 0;
}
