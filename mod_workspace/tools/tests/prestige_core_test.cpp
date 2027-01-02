// Offline unit test for Prestige (src/prestige_core.h): levels, bonuses, seals, the reset of the save, the file, the packet.
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/prestige_core_test.cpp -o prestige_core_test   (one line)
#include "prestige_core.h"

#include <cstdio>

using namespace harmony::prestige;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

using Bytes = std::vector<uint8_t>;
static uint32_t Get(const Bytes& b, uint32_t at) { return uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | b[at + 3]; }
static void Set(Bytes& b, uint32_t at, uint32_t v) { for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (24 - 8 * i)); }
static uint32_t Slot(int character, int slot) { return 40u + static_cast<uint32_t>((character - 1) * 15 + slot) * 4u; }

static void Bonuses() {
  CHECK(StatPercent(0) == 0 && StatPercent(3) == 6 && StatPercent(10) == 20 && StatPercent(11) == 20 && StatPercent(-1) == 0);
  CHECK(Luck(3) == 9 && Luck(10) == 30);
  CHECK(SkillXpPercent(10) == 50 && SoulPercent(10) == 50 && AbsorbPercent(10) == 100 && AbsorbPercent(1) == 10);
  CHECK(GoldPercent(0) == 0 && GoldPercent(1) == 10 && GoldPercent(10) == 100 && GoldPercent(11) == 100);
  CHECK(RaisedGold(1000, 0) == 1000 && RaisedGold(1000, 1) == 1100 && RaisedGold(1000, 10) == 2000 && RaisedGold(2, 1) == 2 && RaisedGold(5, 1) == 6);
  CHECK(RaisedGold(0, 10) == 0 && RaisedGold(-50, 10) == -50 && RaisedGold(99999999, 10) == 99999999);
  // The shop pays a quarter, rounded down: the same as Sell Extras, which raises the quarter itself
  for (int64_t price : {1, 4, 7, 400, 1001, 2000000}) for (int level = 0; level <= 10; ++level) CHECK(RaisedPrice(price, level) / 4 == RaisedGold(price / 4, level));
  CHECK(RaisedPrice(1001, 0) == 1001 && RaisedPrice(0, 10) == 0);
  // A stat: always up to the next whole number, whatever it was
  CHECK(RaisedStat(100.0f, 0) == 100.0f && RaisedStat(100.0f, 1) == 102.0f && RaisedStat(10.0f, 1) == 11.0f && RaisedStat(51.0f, 1) == 53.0f);
  CHECK(RaisedStat(50.0f, 10) == 60.0f && RaisedStat(55.0f, 10) == 66.0f && RaisedStat(150.0f, 1) == 153.0f);
  CHECK(RaisedStat(0.0f, 10) == 0.0f && RaisedStat(-5.0f, 10) == -5.0f);  // gear that takes some away isn't made worse
}

static void Seals() {
  CHECK(Count(0) == 0 && Count(kAllSeals) == 11 && Count(0xFFFF) == 11 && Count(0b1010) == 2);
  CHECK(CanPrestige(0, kAllSeals) && CanPrestige(9, kAllSeals) && !CanPrestige(10, kAllSeals) && !CanPrestige(0, kAllSeals & ~1u));
  Clear c{3, true, false, false, false, false};
  CHECK(WhyNot(c) == nullptr);
  for (bool Clear::* cheat : {&Clear::free_play, &Clear::god_mode, &Clear::infinite_mp, &Clear::boss_warp}) {
    Clear bad = c;
    bad.*cheat = true;
    CHECK(WhyNot(bad) != nullptr);
  }
  Clear normal = c;
  normal.legend = false;
  CHECK(!Counts(normal) && Counts(c) && !Counts(Clear{0, true}) && !Counts(Clear{12, true}));
  Saved s;
  CHECK(AddSeal(&s, 3) && s.seals == 0b100 && !AddSeal(&s, 3) && !AddSeal(&s, 0) && !AddSeal(&s, 12) && s.seals == 0b100);
  s.level = kMaxLevel;
  CHECK(!AddSeal(&s, 4));  // nothing left to collect for
}

static void File() {
  const Saved s{4, 0b10110, true};
  CHECK(FromText(ToText(s)) == s && FromText(ToText(Saved{})) == Saved{});
  CHECK(FromText("") == Saved{} && FromText("level = 99\nseals = 70000\n") == Saved{} && FromText("level = x\nseals = 5\n") == (Saved{0, 5, false}));
}

static void Reset() {
  Bytes old(kSaveSize, 0), fresh(kSaveSize, 0);
  for (uint32_t i = 0; i < 40; ++i) old[i] = 7, fresh[i] = 1;                  // settings
  Set(old, 9332, 5000000);                                                    // gold
  Set(old, 9336, 3600), Set(old, 9400, 812), Set(old, 9464, 99999);           // playtime, kills, damage of character 1
  Set(old, 9336 + 60, 5), Set(old, 9400 + 60, 6), Set(old, 9464 + 60, 7);     // ... and of the 16th
  old[9768] = old[9768 + 11] = 1;                                             // has had the starter gear
  Set(old, 9784, 1200), Set(old, 9784 + 799 * 4, 3);                          // skill experience
  old[12984] = 4;                                                             // potions in the pocket
  old[13000] = 3, old[13001] = 5;                                             // outfits
  fresh[13000] = 1;
  for (uint32_t at = 13016; at < 13272; at += 4) Set(fresh, at, 0xFFFFFFFFu);  // scores
  Set(old, 13020, 47000), Set(old, 13276, 8000);
  old[14012] = old[14013] = old[14012 + 21] = 1;                              // clears
  old[14076] = 11, fresh[14076] = 1;                                          // last chapter
  Set(old, 14080, 77), Set(old, 14080 + 255 * 4, 78);                         // enemies in the compendium
  const auto item = [&](uint32_t gid, uint8_t v) { old[1000 + gid] = v; };
  item(100, 0x93);   // a weapon: 9 copies, seen and new
  item(1551, 0x11);  // subweapon
  item(1651, 0xF1);  // soul, 15 copies
  item(2060, 0x91);  // the last spell
  item(2061, 0x01);  // glyph seen, not owned
  item(2221, 0x31);  // martial art
  item(2320, 0x11);  // the last one
  item(2321, 0x91);  // a potion
  item(8330, 0x11);
  Set(old, Slot(1, 0), 100), Set(old, Slot(1, 6), 1651), Set(old, Slot(1, 7), 1651), Set(old, Slot(1, 8), 2221), Set(old, Slot(1, 14), 2321);

  Bytes out = Cleared(old, fresh);
  CHECK(out.size() == kSaveSize);
  CHECK(out[0] == 7 && out[39] == 7);
  CHECK(Get(out, 9332) == 0);
  CHECK(Get(out, 9336) == 3600 && Get(out, 9400) == 812 && Get(out, 9464) == 99999);
  CHECK(Get(out, 9336 + 60) == 5 && Get(out, 9400 + 60) == 6 && Get(out, 9464 + 60) == 7);
  CHECK(out[9768] == 0 && out[9768 + 11] == 0 && Get(out, 9784) == 0 && Get(out, 9784 + 799 * 4) == 0 && out[12984] == 0);
  CHECK(out[13000] == 3 && out[13001] == 5 && Get(out, 13020) == 47000 && Get(out, 13276) == 8000);
  CHECK(out[14012] == 0 && out[14013] == 0 && out[14012 + 21] == 0 && out[14076] == 1);
  CHECK(Get(out, 14080) == 77 && Get(out, 14080 + 255 * 4) == 78);
  CHECK(out[1100] == 0x03 && out[1000 + 2321] == 0x01 && out[1000 + 8330] == 0x01);  // gone, still in the compendium
  CHECK(out[2551] == 0x11 && out[2651] == 0x11 && out[3060] == 0x11 && out[3061] == 0x01 && out[3221] == 0x11 && out[3320] == 0x11);
  for (int slot = 0; slot < 15; ++slot) CHECK(Get(out, Slot(1, slot)) == 0);

  // The game hands out the starter gear: one of each, over what was there, in every slot
  for (int slot = 0; slot < 15; ++slot) Set(out, Slot(1, slot), 200 + slot);
  Set(out, Slot(1, 6), 1652), out[2652] = 0x11, out[2651] = 0x21;
  Finish(old, &out);
  CHECK(Get(out, Slot(1, 0)) == 200 && Get(out, Slot(1, 14)) == 214);          // gear is the starter's
  CHECK(Get(out, Slot(1, 6)) == 1651 && Get(out, Slot(1, 8)) == 2221);         // the skills are back on
  CHECK(Get(out, Slot(1, 7)) == 207);                                          // not twice: there is one copy now
  CHECK(out[2651] == 0x11 && out[2652] == 0x11);
  CHECK(Cleared(Bytes(10), fresh).empty() && Cleared(old, Bytes(10)).empty());
}

static void Told() {
  const Packet p = MakePacket(0x1122334455667788ull, 3, true, "Frank with a very very long name");
  CHECK(sizeof(Packet) == 48 && p.type == kPktPrestige && p.name[sizeof(p.name) - 1] == 0);
  Packet got;
  CHECK(Parse(reinterpret_cast<const uint8_t*>(&p), sizeof(p), p.session_id, &got) && got.level == 3 && got.just == 1);
  CHECK(!Parse(reinterpret_cast<const uint8_t*>(&p), sizeof(p), 5, &got) && !Parse(reinterpret_cast<const uint8_t*>(&p), sizeof(p) - 1, p.session_id, &got));
  Packet bad = p;
  bad.level = 11;
  CHECK(!Parse(reinterpret_cast<const uint8_t*>(&bad), sizeof(bad), p.session_id, &got));
  News news;
  CHECK(!news.Heard(1, 2, false) && !news.Heard(1, 2, false));  // who was there before
  CHECK(news.Heard(1, 3, true) && !news.Heard(1, 3, true) && !news.Heard(1, 3, false));
  CHECK(news.Heard(2, 3, true) && news.Heard(1, 4, true));
  CHECK(news.Level(1) == 4 && news.Level(2) == 3 && news.Level(9) == 0);
}

int main() {
  Bonuses();
  Seals();
  File();
  Reset();
  Told();
  std::printf(failures ? "prestige_core: %d failed\n" : "prestige_core: all passed\n", failures);
  return failures != 0;
}
