// Offline test of the in-game database (src/database_core.h, database_text.h, database_pages.h) on made-up tables.
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/database_core_test.cpp && ./a.out
// The real tables are never in this repo; mod_workspace/tools/imgui_checks/run_database_view.py draws the pages of an install.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "database_pages.h"

using namespace harmony::database;

static int failures = 0;
#define CHECK(x)                                              \
  do {                                                        \
    if (!(x)) {                                               \
      std::printf("FAIL line %d: %s\n", __LINE__, #x);        \
      ++failures;                                             \
    }                                                         \
  } while (0)

namespace {

void P16(Bytes& b, size_t at, int v) {
  b[at] = static_cast<uint8_t>(v >> 8);
  b[at + 1] = static_cast<uint8_t>(v);
}
void P32(Bytes& b, size_t at, uint32_t v) {
  P16(b, at, static_cast<int>(v >> 16));
  P16(b, at + 2, static_cast<int>(v & 0xFFFFu));
}
void PFloat(Bytes& b, size_t at, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  P32(b, at, v);
}
void PText(Bytes& b, size_t at, const char* s) { std::memcpy(&b[at], s, std::strlen(s)); }

Bytes MakeTexts(const std::vector<std::vector<std::string>>& kinds) {
  size_t lines = 0, chars = 0;
  for (const auto& k : kinds) {
    lines += k.size();
    for (const auto& s : k) chars += s.size();
  }
  const size_t counts = 28, table = counts + 4, index = table + kinds.size() * 4, pool = index + lines * 4;
  Bytes b(pool + chars);
  PText(b, 0, "TXRC");
  const uint8_t key[4] = {17, 34, 51, 7};
  std::memcpy(&b[4], key, 4);
  P32(b, 12, counts);
  P32(b, 16, static_cast<uint32_t>(table));
  P32(b, 20, static_cast<uint32_t>(index));
  P32(b, 24, static_cast<uint32_t>(pool));
  P16(b, counts, static_cast<int>(kinds.size()));
  size_t line = 0, at = 0;
  for (size_t k = 0; k < kinds.size(); ++k) {
    P16(b, table + k * 4, static_cast<int>(kinds[k].size()));
    P16(b, table + k * 4 + 2, static_cast<int>(line));
    for (const auto& s : kinds[k]) {
      P32(b, index + line++ * 4, static_cast<uint32_t>(s.size() << 22 | at));
      for (const char c : s) {
        const size_t abs = pool + at++;
        b[abs] = static_cast<uint8_t>(static_cast<uint8_t>(c) ^ ((key[abs % 3] + abs / 3 * key[3]) & 0xFF));
      }
    }
  }
  return b;
}

Bytes MakeTable(const char* magic, uint32_t count, uint32_t first, size_t size) {
  Bytes b(20 + count * size);
  PText(b, 0, magic);
  P32(b, 8, count);
  P32(b, 12, first);
  return b;
}

Data Sample(bool rafe = false) {
  Package game, dlc;
  std::vector<std::vector<std::string>> t(15);
  t[0] = {"Test Sword", "Test Whip"};
  t[1] = {"A sword for\na test.", "It\xE2\x80\x99s a straw-\nberry whip."};
  t[2] = {"Quick Ring", "NO_DATA"};
  t[3] = {"", ""};
  t[4] = {"Old Pie"};
  t[5] = {"Smells."};
  t[9] = {"Test Bat"};
  t[10] = {"Flies."};
  t[13] = {"Test Knife"};
  t[14] = {"Thrown."};
  game.files.emplace_back("textres_en.txrc", MakeTexts(t));

  Bytes w = MakeTable("WEPN", 2, 0, 150);
  size_t r = 20;
  P16(w, r + 6, 4), P16(w, r + 10, 0x201), P16(w, r + 14, 3), P16(w, r + 28, 40), P16(w, r + 30, 40), P32(w, r + 48, 900);
  P16(w, r + 42, 2), P32(w, r + 52, 3), P32(w, r + 56, 0), P32(w, r + 60, 0), P16(w, r + 144, 5), P16(w, r + 146, 2);
  r += 150;
  P16(w, r + 6, 17), P16(w, r + 28, 3), P16(w, r + 30, 60), P32(w, r + 52, 0x1C), P32(w, r + 56, 1), P32(w, r + 60, 1), P16(w, r + 144, 1);
  game.files.emplace_back("weaponset.dat", w);

  Bytes k = MakeTable("WSKL", 2, 0, 54);
  P16(k, 20 + 54 + 12, 8), P16(k, 20 + 54 + 28, 70), P16(k, 20 + 54 + 34, 12), P16(k, 20 + 54 + 36, 4), P16(k, 20 + 54 + 38, 30);
  game.files.emplace_back("weaponskillset.dat", k);

  Bytes g = MakeTable("GURD", 2, 0, 78);
  r = 20;
  P16(g, r + 12, 5), P16(g, r + 14, 1), P16(g, r + 18, 0x7FF), P16(g, r + 20, -5), P16(g, r + 38, 100), P16(g, r + 44, 50), P16(g, r + 60, 2);
  P32(g, r + 78, 1);  // the second one is an id kept free
  game.files.emplace_back("guardset.dat", g);

  Bytes u = MakeTable("USEI", 1, 0, 58);
  P16(u, 20 + 18, -100), P32(u, 20 + 26, 0x400);
  game.files.emplace_back("useset.dat", u);

  Bytes s = MakeTable("SWPN", 1, 0, 70);
  P16(s, 20 + 6, 4), P16(s, 20 + 10, 4), P16(s, 20 + 12, 20), P16(s, 20 + 16, 6), P16(s, 20 + 32, 0x1C), P16(s, 20 + 64, 1);
  game.files.emplace_back("subweaponset.dat", s);

  Bytes e(12 + 96);
  PText(e, 0, "ENEM");
  r = 12;
  P16(e, r + 6, 10), P16(e, r + 14, 6), P16(e, r + 28, 3), P16(e, r + 30, 0), P16(e, r + 70, 20), P16(e, r + 22, 64), P16(e, r + 26, 700), P16(e, r + 48, -50), P16(e, r + 54, 100);
  PText(e, r + 80, "tbat");
  game.files.emplace_back("EnemyParam.dat", e);

  // Chapter 1 on Normal: two of the bat, enemies three times as tough.
  Bytes m(200);
  PText(m, 0, "SSD*");
  P32(m, 4, 40), P32(m, 12, 100), P16(m, 24, 2), P16(m, 28, 2);
  for (int i = 0; i < 6; ++i) PFloat(m, static_cast<size_t>(48 + 4 * i), i == 0 ? 3.0f : 1.5f);
  PText(m, 100 + 8, "tbat"), PText(m, 132 + 8, "tbat");
  game.files.emplace_back("stage00_00_set.dat", m);

  Bytes d(4 + 140 + 4);
  P32(d, 0, 1), P32(d, 4, 3), P16(d, 4 + 28, 300), P16(d, 4 + 30, 100), P32(d, 4 + 44, Gid(kWeapon, 1)), P32(d, 4 + 140, Gid(kSubweapon, 0));
  d[4 + 34] = 5, d[4 + 137] = 1;
  if (rafe) P32(d, 4, 13);
  dlc.files.emplace_back("player_default.def", d);
  return Read({game, dlc}, "V\t3\t1\nC\t1\t0\tboss\t1\t1\t3\t0\t100\t250\t1\tL\nC\t1\t9\tboss\t1\t1\t3\t0\t100\t250\t1\tL\nC\tbroken\n");
}

bool Shows(const Page& p, const std::string& text) {
  for (const Block& b : p) {
    if (b.text.find(text) != std::string::npos || b.value.find(text) != std::string::npos) return true;
    for (const auto& row : b.rows) {
      for (const Cell& c : row) {
        if (c.text.find(text) != std::string::npos) return true;
      }
    }
  }
  return false;
}

void Reading() {
  const Data d = Sample();
  const Item* sword = d.Find(kWeapon, 0);
  CHECK(sword && sword->name == "Test Sword" && sword->desc == "A sword for a test.");
  CHECK(sword->attack == 40 && sword->stats[0] == 3 && sword->price == 900 && sword->rarity == 5 && sword->stock == 2 && sword->elements == 0x201u);
  CHECK(sword->mask == (Bit(1) | Bit(2)));  // no Sorin here, so nothing is his
  CHECK(d.Find(kWeapon, 1)->desc == "It's a strawberry whip.");
  const Item* ring = d.Find(kArmour, 0);
  CHECK(ring && ring->effect == 1 && ring->value == 50 && ring->resists[0] == -5 && ring->resists[9] == 100 && ring->def == 2);
  CHECK(!d.Find(kArmour, 1));
  CHECK(d.Find(kConsumable, 0)->amount == -100);
  CHECK(d.Find(Type::kMoney, 6));
  CHECK(d.enemies.size() == 1u && d.enemies[0].placed[1][0] == 2 && d.enemies[0].drops[0].rate == 20);
  CHECK(d.stages[1][0].known && d.stages[1][0].mult[0] == 3.0f && !d.stages[1][1].known);
  CHECK(d.characters[3].hp == 300 && d.characters[3].grows == std::vector<uint32_t>{1551u} && d.characters[3].starts.size() == 1u);
  CHECK(d.chests.size() == 1u && d.chests[0].high == 250);

  // Files that were cut off give less, never a crash.
  Bytes cut = MakeTexts({{"a", "b"}});
  for (size_t n = cut.size(); n-- > 0;) {
    cut.resize(n);
    CHECK(Texts(cut).Get(0, 1).size() <= 1u);
  }
  Data none;
  ReadItems(Bytes(19), Texts(), none);
  ReadStage(Bytes{'S', 'S', 'D', '*', 255, 255, 255, 255}, 1, 0, none);
  ReadCharacters(Bytes(3, 255), none);
  CHECK(none.items.empty() && !none.stages[1][0].known);
}

void Rules() {
  CHECK(Damage(100, 0) == 100.0 && std::abs(Damage(100, 20) - 90.0 * 236.0 / 256.0) < 1e-9 && Damage(1, 200) == 1.0);
  CHECK(Scaled(64, 10) == 64 + 10 * 1.25);
  CHECK(PowerAt(4, 24, 1) == 4 && PowerAt(4, 24, 9) == 24 && PowerAt(4, 24, 5) == 14);
  CHECK(RealChance(0) == 0.0 && std::abs(RealChance(1000) - 1.0) < 1e-9);
  // What topic:enemy_drops says.
  CHECK(std::abs(RealChance(10) - 0.018) < 0.0005 && std::abs(RealChance(20) - 0.027) < 0.0005 && std::abs(RealChance(50) - 0.057) < 0.0005);
}

void Pages() {
  const Book book(Sample());
  View view;
  const Page sword = book.Make("item:3:0", view);
  CHECK(Shows(sword, "Soma, Alucard") && Shows(sword, "Curse") && Shows(sword, "once you have beaten Chapter 6, 900 gold"));
  CHECK(Shows(sword, "1-2.5%") && Shows(sword, "Test Bat") && Shows(sword, "2%"));
  CHECK(Shows(book.Make("item:3:1", view), "3 to 60") && Shows(book.Make("item:3:1", view), "Jonathan starts with it"));
  CHECK(Shows(book.Make("item:4:0", view), "50% faster") && Shows(book.Make("item:4:0", view), "Poison 100%") && Shows(book.Make("item:4:0", view), "Slash 5%"));
  CHECK(Shows(book.Make("item:13:0", view), "this hurts you") && Shows(book.Make("item:13:0", view), "Poison"));
  CHECK(Shows(book.Make("item:5:0", view), "Jonathan, Julius, Richter"));
  const Page bat = book.Make("enemy:tbat", view);
  CHECK(Shows(bat, "Slash (+50%)") && Shows(bat, "Fire") && Shows(bat, "30") && Shows(bat, "Test Sword"));
  CHECK(Shows(book.Make("char:3", view), "300 HP") && Shows(book.Make("char:3", view), "Test Knife"));
  CHECK(!book.Find("moves:sorin") && book.Make("char:99", view).empty() && book.Make("item:3:77", view).empty() && book.Make("", view).empty());
  view.owned = [](uint32_t gid) { return gid == 51u ? 4 : -1; };
  view.options = {{"Gold", "7x"}};
  CHECK(Shows(book.Make("item:3:0", view), "4") && !Shows(book.Make("item:3:1", view), "You own"));
  CHECK(Shows(book.Make("topic:options", view), "7x") && Shows(book.Make("topic:cards", view), "73 blue cards"));

  // Every page has something on it, and every link leads to a page.
  for (const Entry& e : book.entries()) {
    const Page p = book.Make(e.key, view);
    CHECK(!p.empty() && !e.name.empty());
    for (const Block& b : p) {
      CHECK(b.link.empty() || book.Find(b.link));
      for (const auto& row : b.rows) {
        CHECK(row.size() == b.head.size());
        for (const Cell& c : row) CHECK(c.link.empty() || book.Find(c.link));
      }
    }
  }
}

// Every page has a picture that exists, and weapons say what their command special does.
void Whole() {
  Data d = Sample();
  Item soul;
  soul.type = kSoul, soul.id = 10, soul.name = "Test Bat", soul.desc = "Increase MND.", soul.mask = Bit(1), soul.soul_kind = 3;
  soul.power = 1, soul.power_top = 9, soul.copies = 9;
  Item spell;
  spell.type = kSpell, spell.id = 8, spell.name = "Test Fire", spell.mask = Bit(7), spell.power = 3, spell.power_top = 9;
  for (const Item& x : {soul, spell}) d.item_at[{x.type, x.id}] = d.items.size(), d.items.push_back(x);
  Enemy teacher;
  teacher.code = "honeb", teacher.name = "Test Pillar", teacher.score = 1;
  d.enemies.push_back(teacher);
  Crush pair{"Test Crush", "Boom.", 1u, 50, 60, Bit(3), Bit(5)}, rest{"Test Blast", "Boom.", 0u, 50, 60, 0u, 0x1FFu};
  d.crushes = {pair, rest};
  const Book book(std::move(d));
  for (const Entry& e : book.entries()) {
    const std::string key = book.PictureOf(e.key);
    CHECK(key.rfind("button:", 0) == 0 ? key.size() == 8u : book.Find(key) != nullptr);
  }
  CHECK(book.PictureOf("item:6:10") == "enemy:tbat" && book.PictureOf("item:3:0") == "item:3:0" && book.PictureOf("crush:0") == "char:3");
  CHECK(book.PictureOf("nonsense") == "button:A");
  const Page sword = book.Make("item:3:0", {});
  CHECK(Shows(sword, "Special attack") && Shows(sword, "70% of the weapon's attack") && Shows(sword, "Up to 4, 0.5 seconds apart") && Shows(sword, "12"));
  CHECK(!Shows(book.Make("item:3:1", {}), "Special attack"));
  CHECK(SpecialUsers(-1) == 0u && SpecialUsers(18) == (Bit(1) | Bit(2) | Bit(kSorin)) && SpecialUsers(3) == (Bit(1) | Bit(kSorin)) && SpecialUsers(25) == Bit(10));
  CHECK(Shows(book.Make("item:6:10", {}), "+1 MND with one copy, +9 MND with 9"));
  CHECK(Shows(book.Make("item:8:8", {}), "Test Pillar") && Shows(book.Make("item:8:8", {}), "Charlotte has it from the start"));
  CHECK(Shows(book.Make("enemy:honeb", {}), "Test Fire") && Shows(book.Make("enemy:tbat", {}), "700") && Shows(book.Make("enemy:tbat", {}), "MND 64") && Shows(book.Make("enemy:tbat", {}), "25% less"));
  CHECK(Shows(book.Make("crush:0", {}), "Richter") && Shows(book.Make("crush:1", {}), "Every pair that has no attack"));
}

void Searching() {
  const Book book(Sample());
  CHECK(!book.Search("test sword", -1, "", 0).empty() && book.Search("TEST SWORD", -1, "", 0)[0]->key == "item:3:0");
  CHECK(book.Search("test sword", -1, "", 3).empty());       // not Jonathan's
  CHECK(book.Search("  curse  sword ", static_cast<int>(Section::kGear), "", 0).size() == 1u);
  CHECK(book.Search("zzz", -1, "", 0).empty());
  CHECK(book.Search("", static_cast<int>(Section::kGear), "Whips", 0).size() == 1u);
  CHECK(book.Search("luck", -1, "", 0)[0]->key == "topic:luck");
  CHECK(book.Groups(static_cast<int>(Section::kGear)).size() == 3u);
}

// A file that could not be read is said, instead of "nothing drops this".
void Holes() {
  CHECK(Book(Read(std::vector<Package>{}, "")).Missing() == "items and their names, enemies, chapters, chest drops");
  Data d = Sample();
  d.chests.clear();
  const Book book(std::move(d));
  CHECK(book.Missing() == "chest drops");
  for (const auto& e : book.entries()) {
    for (const Block& b : book.Make(e.key, {})) CHECK(b.text.find("No chest, shop or enemy") == std::string::npos);
  }
}

// The hand-written pages: a link that names nothing would just be missing on the page.
void Words() {
  std::set<std::string> keys;
  for (const Topic& t : kTopics) CHECK(keys.insert(std::string("topic:") + t.key).second);
  for (const Topic& t : kTopics) {
    const std::string body = t.body;
    for (size_t at = 0; at < body.size();) {
      const size_t end = std::min(body.find('\n', at), body.size());
      const std::string line = body.substr(at, end - at);
      at = end + 1;
      CHECK(!line.empty());
      if (line.rfind("> topic:", 0) == 0 && !keys.count(line.substr(2))) {
        std::printf("FAIL topic:%s links to %s\n", t.key, line.c_str() + 2);
        ++failures;
      }
      for (const char c : line) CHECK(static_cast<unsigned char>(c) < 127u);  // the mod's font
    }
  }
  for (size_t c = 1; c <= kCharacters; ++c) CHECK(kGuides[c].title[0] != 0 && kGuides[c].play[0] != 0);
  CHECK(Effect(0, 0).text.empty() && Effect(6, 2).text.find("+0.4 MP") != std::string::npos && Effect(9, 1).text.find("+0.3 per second") != std::string::npos);
  CHECK(Effect(23, 30).text.find("LONGER") != std::string::npos && Effect(23, -40).text.find("40% shorter") != std::string::npos);
  CHECK(Effect(28, 80).text.find("8%") != std::string::npos && Effect(18, 1).unsure);
}

}  // namespace

// The mod's character 13: only where the install has him.
void Rafe() {
  const Book without(Sample()), with(Sample(true));
  const View view;
  for (const char* key : {"char:13", "moves:rafe", "card:0", "card:6"}) {
    CHECK(!without.Find(key) && without.Make(key, view).empty());
    CHECK(with.Find(key) && !with.Make(key, view).empty() && with.PictureOf(key) == "char:13");  // no bosses in here
  }
  CHECK(!without.Listed(13) && with.Listed(13) && !with.Listed(12) && with.Listed(1));
  CHECK(without.data().Find(kWeapon, 1)->mask == 0x1Cu);  // the game's own mask, nothing added
  CHECK(Shows(with.Make("char:13", view), "What raises the weapon's attack") && Shows(with.Make("char:13", view), "the Vampire Killer only"));
  CHECK(Who(kEveryone) == "Everybody" && Who(kEveryone, kEveryone | Bit(kRafe)) == "Everybody but Rafe");
  for (int card = 0; card < harmony::rafe::kCards; ++card) CHECK(Shows(with.Make("card:" + std::to_string(card), view), "Where to get it"));
}

int main() {
  Reading();
  Rafe();
  Rules();
  Pages();
  Whole();
  Searching();
  Holes();
  Words();
  if (failures == 0) std::printf("database_core_test: all passed\n");
  return failures == 0 ? 0 : 1;
}
