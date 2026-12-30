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
  CHECK(!Find(0) && !Find(31) && !Find(101) && !Find(-1));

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
  CHECK(Unlocked(kPlain, none) && !Unlocked(4, none) && Unlocked(4, one) && !Unlocked(5, one) && Unlocked(30, all));
  CHECK(!Unlocked(31, all) && !Unlocked(101, all) && !Unlocked(-1, all));
  CHECK(UnlockedCount(none) == 0 && UnlockedCount(one) == 1 && UnlockedCount(all) == 30);
  CHECK(Worn({true, true, 4}, one) == 4);
  CHECK(Worn({true, false, 4}, one) == 4);   // hiding the others' doesn't hide one's own
  CHECK(Worn({false, true, 4}, one) == kPlain);
  CHECK(Worn({true, true, 5}, one) == kPlain);  // chosen in a copied file, but not earned
  CHECK(Worn({true, true, 99}, all) == kPlain);
}

static void Saving() {
  for (const Choice& c : {Choice{}, Choice{false, true, 7}, Choice{true, false, 30}, Choice{false, false, 0}}) CHECK(FromText(ToText(c)) == c);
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
  for (const int id : {0, 31, 101, 255}) {  // a card of a newer version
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
  void FaceUp(int row, bool box_empty, float light = 1.0f, bool letters = true) {
    const float x = kCard.x, y = CardTop(row);
    Fill(x, y, kCard.w, kCard.h, {184, 154, 124}, light);
    Fill(x + kPortrait.x, y + kPortrait.y, kPortrait.w, kPortrait.h, {40, 60, 120}, light);
    if (!box_empty) Fill(x + kFree.x + 4, y + kFree.y + 3, 20, 14, {30, 90, 30}, light);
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
      lobby.FaceUp(0, true, light);
      lobby.FaceUp(1, false, light);
      for (int row = 2; row < kRows; ++row) lobby.FaceDown(row);
      const Seen a = Look(lobby.View(), size.game, 0), b = Look(lobby.View(), size.game, 1);
      CHECK_FOR(a.up && b.up, size.name);
      CHECK_FOR(a.box_empty && !b.box_empty, size.name);
      CHECK_FOR(std::abs(a.light - light) < 0.03f, size.name);
      for (int row = 2; row < kRows; ++row) CHECK_FOR(!Look(lobby.View(), size.game, row).up, size.name);
      CHECK_FOR(a.key != 0 && a.key == b.key, size.name);  // the same letters
      // A letter, the paper beside it, and nothing where the portrait is
      const auto ink = [&](float x, float y) {
        return a.ink[static_cast<size_t>(static_cast<int>(y * size.game.h / 720.0f) * a.w + static_cast<int>(x * size.game.w / 1280.0f))];
      };
      CHECK_FOR(ink(9.5f, 12) == 255 && ink(14, 12) == 0 && ink(72.5f, 38) == 255 && ink(30, 40) == 0, size.name);
      const Card& card = *Find(4);
      const std::vector<uint8_t> out = Paint(a, card);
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
  lobby.FaceUp(0, true, 0.2f);
  CHECK(!Look(lobby.View(), all, 0).up);  // nearly black
  lobby.FaceUp(0, true, 1.0f, false);
  CHECK(!Look(lobby.View(), all, 0).up);  // no names: nothing may be covered
  Lobby paper(1280, 720, all);
  paper.Fill(0, 0, 1280, 720, {184, 154, 124});
  for (int row = 0; row < kRows; ++row) CHECK(!Look(paper.View(), all, row).up);  // a page of plain paper
  CHECK(!Look(lobby.View(), all, -1).up && !Look(lobby.View(), all, kRows).up);
  CHECK(!Look({}, all, 0).up && !Look(lobby.View(), {0, 0, 0, 0}, 0).up);
  CHECK(!Look(lobby.View(), {600, 400, 1280, 720}, 5).up);  // reaches out of the picture
}

static void WhoseIsIt() {
  using Rows = std::array<bool, kRows>;
  using Texts = std::array<std::string, kRows>;
  using Out = std::array<int, kRows>;
  const Rows one{true}, two{true, true}, three{true, true, true};
  const std::vector<Player> me{{"Simon", 1, 3}}, pair{{"Simon", 1, 3}, {"Maria", 2, 5}}, trio{{"Simon", 1, 3}, {"Maria", 2, 5}, {"Julius", 3, 0}};
  CHECK((Whose(one, me, {}, {}) == Out{0, -1, -1, -1, -1, -1}));
  CHECK((Whose({}, me, {}, {}) == Out{-1, -1, -1, -1, -1, -1}));
  CHECK((Whose(one, {}, {}, {}) == Out{-1, -1, -1, -1, -1, -1}));
  CHECK((Whose(one, pair, Texts{"Maria"}, {}) == Out{1, -1, -1, -1, -1, -1}));  // the other's, for a moment
  // By name
  CHECK((Whose(two, pair, Texts{"Maria", "Simon"}, {}) == Out{1, 0, -1, -1, -1, -1}));
  // One name is enough for two, but not for three
  CHECK((Whose(two, pair, Texts{"Maria"}, {}) == Out{1, 0, -1, -1, -1, -1}));
  CHECK((Whose(three, trio, Texts{"Maria"}, {}) == Out{1, -1, -1, -1, -1, -1}));
  // A player whose mod says nothing: their card stays as it is, and so do cards nothing is known about
  CHECK((Whose(three, pair, Texts{"Simon", "Sypha", "Maria"}, {}) == Out{0, -1, 1, -1, -1, -1}));
  CHECK((Whose(two, me, {}, {}) == Out{-1, -1, -1, -1, -1, -1}));
  // By the game's list
  CHECK((Whose(three, trio, {}, {1, 0, 2}) == Out{1, 0, 2, -1, -1, -1}));
  CHECK((Whose(two, me, {}, {kNobody, 0}) == Out{-1, 0, -1, -1, -1, -1}));
  CHECK((Whose({true, false, true}, pair, {}, {1, 0}) == Out{1, -1, 0, -1, -1, -1}));
  // The names count more than a list that doesn't fit them, or is too long or too short
  CHECK((Whose(two, pair, Texts{"Maria", "Simon"}, {0, 1}) == Out{1, 0, -1, -1, -1, -1}));
  CHECK((Whose(three, trio, {}, {1, 0}) == Out{-1, -1, -1, -1, -1, -1}));
  CHECK((Whose(two, pair, {}, {7, 0}) == Out{-1, 0, -1, -1, -1, -1}));
  CHECK((Whose(two, pair, {}, {0, 0}) == Out{-1, -1, -1, -1, -1, -1}));
  // Two with the same name: the list tells them apart, the name doesn't
  const std::vector<Player> twins{{"Player", 1, 3}, {"Player", 2, 5}};
  CHECK((Whose(two, twins, Texts{"Player", "Player"}, {}) == Out{-1, -1, -1, -1, -1, -1}));
  CHECK((Whose(two, twins, Texts{"Player", "Player"}, {1, 0}) == Out{1, 0, -1, -1, -1, -1}));

  CHECK(RowOfName(75, 136) == 0 && RowOfName(160, 232) == 1 && RowOfName(75, 616) == 5);
  CHECK(RowOfName(400, 136) == kNobody && RowOfName(75, 180) == kNobody && RowOfName(75, 20) == kNobody && RowOfName(NAN, NAN) == kNobody);
}

int main() {
  List();
  Unlocking();
  Saving();
  Packets();
  Reading();
  WhoseIsIt();
  std::printf(g_fail ? "%d checks failed\n" : "player cards: all checks passed\n", g_fail);
  return g_fail ? 1 : 0;
}
