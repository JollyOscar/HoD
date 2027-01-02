// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/rafe_cards_core_test.cpp
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "rafe_found_core.h"
#include "rafe_net_core.h"
#include "safe_file.h"
#include "sorin_skills_core.h"

using namespace harmony::rafe;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}
static bool Near(float a, float b, float by) { return std::fabs(a - b) <= by; }

static void Cards() {
  Check(IdOf(kMagician) == 20 && IdOf(kMoon) == 23 && IdOf(kFlame) == 24 && IdOf(kStorm) == 26, "the ids stay what they are");
  bool back = true;
  for (int i = 0; i < kCards; ++i) back &= CardOfId(IdOf(i)) == i && (ArcanaOfCard(i) == kNoArcana) != (SuitOfCard(i) == kNoSuit);
  Check(back && CardOfId(19) == -1 && CardOfId(27) == -1, "every id is one card, and nothing else is");
  Check(IdOf(kCards - 1) < harmony::sorin_skills::kFirstId && kCategoryGid == harmony::sorin_skills::kCategoryGid, "none of Sorin's ids");
  Check(ArcanaInSlot(8) == kMagician && ArcanaInSlot(9) == kTower && ArcanaInSlot(10) == kChariot && ArcanaInSlot(11) == kMoon &&
            ArcanaInSlot(12) == kNoArcana && ArcanaInSlot(7) == kNoArcana, "the slots of the gear page");
  std::set<std::string> keys;
  bool fits = true;
  for (const Info& i : kInfo) {
    keys.insert(i.key);
    size_t line = 0, lines = 1;
    for (const char* c = i.text; *c; ++c) {
      if (*c == '\n') line = 0, ++lines;
      else fits &= ++line <= 33;
    }
    fits &= lines <= 2;
  }
  Check(keys.size() == kCards && fits, "texts fit the game's box");
  int ready = 0;
  for (int a = 0; a < kArcanas; ++a) {
    for (int s = 0; s < kSuits; ++s) {
      const Pair& p = kPairs[a][s];
      Check(p.mp > 0 && p.power > 0 && p.wait > 0 && p.text[0], "a pair has its numbers");
      ready += p.ready;
    }
  }
  Check(ready == 4 && Ready(kMagician, kFlame) && Ready(kMagician, kFrost) && Ready(kChariot, kFlame) && Ready(kChariot, kFrost), "the first four pairs");
  int certain = 0;
  bool one = true;
  for (int i = 0; i < kCards; ++i) {
    int n = 0;
    for (const BossCard& b : kBossCards) n += b.card == i;
    one &= n == 1 && BossOf(i) <= 52;
    certain += !StartsWith(i);
  }
  Check(one && certain == 3, "each card has one boss of the base game; three are not there from the start");
  Check(CopyPower(1, 1) == 1.0f && CopyPower(0, 0) == 1.0f && CopyPower(2, 1) > 1.0f && CopyPower(99, 99) == CopyPower(9, 9), "copies");
}

static void Hand() {
  const Copies start = Fresh().copies;
  Check(Turn(kFlame, 1, start) == kFrost && Turn(kFrost, 1, start) == kFlame && Turn(kFlame, -1, start) == kFrost, "without Storm both buttons change between two");
  Copies all{};
  all.fill(1);
  Check(Turn(kFlame, 1, all) == kFrost && Turn(kFrost, 1, all) == kStorm && Turn(kStorm, 1, all) == kFlame && Turn(kFlame, -1, all) == kStorm, "with it all three, both ways");
  Copies one{};
  one[static_cast<size_t>(CardOf(kFrost))] = 1;
  Check(Turn(kFrost, 1, one) == kFrost && Turn(kFrost, -1, Copies{}) == kFrost, "nothing to change to");

  const auto press = [](bool up, int side, bool down, bool air) {
    SkillPress p;
    p.Press(up, side, down, air);
    return ArcanaOf(p.Which());
  };
  Check(press(false, 1, false, false) == kChariot && press(false, -1, false, true) == kChariot, "side + B");
  Check(press(true, 0, false, false) == kTower && press(false, 0, true, false) == kMoon, "up + B, down + B");
  SkillPress p;
  p.Press(false, 0, false, false);
  Check(ArcanaOf(p.Which()) == kNoArcana, "B alone waits for the stick");
  p.Step(0.05f);
  p.See(false, 1, false);
  Check(ArcanaOf(p.Which()) == kChariot, "which may come late");
  p.Press(false, 0, false, false);
  for (int i = 0; i < 7; ++i) p.Step(1 / 60.0f);
  Check(p.Waits() && ArcanaOf(p.Which()) == kMagician, "else it is The Magician");

  Waits w;
  Check(MayPlay(kMagician, kFlame, start, w, 100) == Play::kYes, "from the first minute");
  Check(MayPlay(kMagician, kFlame, start, w, MpOf(kMagician, kFlame) - 0.1f) == Play::kNoMp, "MP");
  Check(MayPlay(kTower, kFlame, start, w, 100) == Play::kNoCard && MayPlay(kChariot, kStorm, start, w, 100) == Play::kNoCard, "a card he hasn't");
  Check(MayPlay(kTower, kFlame, all, w, 100) == Play::kNotYet, "a pair that isn't built costs nothing");
  Check(MayPlay(kNoArcana, kFlame, all, w, 100) == Play::kNoCard && MayPlay(kMagician, kNoSuit, all, w, 100) == Play::kNoCard, "nothing");
  w.left[kChariot] = 0.5f;
  Check(MayPlay(kChariot, kFrost, start, w, 100) == Play::kWaits && MayPlay(kMagician, kFrost, start, w, 100) == Play::kYes, "each Arcana waits for itself");
  w.Step(0.6f);
  Check(MayPlay(kChariot, kFrost, start, w, 100) == Play::kYes, "and is over");

  Check(Damage(100, 1.0f, kMagician, kFlame, start) == 100 && Damage(100, 1.0f, kMagician, kFlame, Copies{}) == 100, "damage");
  Copies nine = start;
  nine[static_cast<size_t>(CardOf(kFlame))] = 9;
  Check(Damage(100, 1.0f, kMagician, kFlame, nine) == 116, "nine copies of one card");
  Check(Damage(std::numeric_limits<float>::quiet_NaN(), 1.0f, kMagician, kFlame, start) == 1 && Damage(1e9f, 1.0f, kMagician, kFlame, start) == 9999, "never odd numbers");
  Check(ElementBit(kFlame) == 3 && ElementBit(kFrost) == 4 && ElementBit(kStorm) == 5, "fire, ice, lightning");
}

static void Subweapon() {
  Throw t;
  t.See(true, true, true, 0, false, true);
  Check(t.Holds() && t.Take() && !t.Take(), "Up + X: the game sees one press of B");
  t.See(false, true, false, 1, false, true);
  Check(t.Holds(), "X stays hidden while he holds it, wherever the stick goes");
  t.See(false, false, true, 0, false, true);
  Check(!t.Holds(), "until he lets go");
  t.See(true, true, true, 0, false, true);
  t.See(false, false, true, 0, false, true);
  Check(t.Holds() && t.Take() && !t.Holds(), "a short tap in the pause of a hit still throws");
  t.See(true, true, true, 0, false, true);
  t.See(false, false, true, 0, false, true);
  for (int i = 0; i < 20; ++i) t.Step(1 / 60.0f);
  Check(!t.Holds() && !t.Take(), "but not much later");
  const auto throws = [](bool up, int side, bool down, bool can) {
    Throw x;
    x.See(true, true, up, side, down, can);
    return x.Holds() || x.Take();
  };
  Check(!throws(false, 0, false, true) && !throws(true, 1, false, true) && !throws(true, -1, false, true) && !throws(true, 0, true, true), "any other direction: his whip");
  Check(!throws(true, 0, false, false), "nothing worn, or in a rush: his whip");
}

static void Whip() {
  Mode m;
  Check(!m.On() && LashSpeed(m.suit) == 1.0f, "the usual whip");
  m.Start(kFrost);
  Check(m.On() && LashSpeed(m.suit) < 1.0f && LashSpeed(kFlame) == 1.0f, "only the frozen one is slow");
  m.Step(kTune.mode_time + 0.01f);
  Check(!m.On() && m.suit == kNoSuit, "it ends");

  for (const float fps : {30.0f, 60.0f, 144.0f}) {
    Lash l;
    int fired = 0;
    float at = 0;
    for (int lash = 0; lash < 2; ++lash) {
      for (int i = 0; i < static_cast<int>(0.4f * fps); ++i) {
        const float t = static_cast<float>(i) / fps;
        const bool live = t > 0.1f && t < 0.25f;
        const float reach = 40.0f + 800.0f * std::min(t - 0.1f, 0.07f);  // longest after 0.07 s
        if (l.Step(live, 500.0f + reach, 90.0f, reach, 1 / fps)) ++fired, at = l.x;
      }
    }
    Check(fired == 2 && Near(at, 596.0f, 0.6f), "one explosion a lash, at the far tip");
  }
  for (const float speed : {1.0f, kTune.frost_speed}) {  // his real whip: pictures that stand still, the wind-up behind him first
    for (const float fps : {30.0f, 60.0f, 144.0f}) {
      Lash l;
      float when = 0, at = 0;
      int fired = 0;
      for (int i = 0; i < static_cast<int>(1.2f * fps); ++i) {
        const float t = static_cast<float>(i) / fps, u = t * speed;
        const float tip = u < 0.20f ? -22.0f : u < 0.26f ? 30.0f : u < 0.315f ? 55.0f : 83.0f;
        if (l.Step(u > 0.117f && u < 0.55f, tip, 0, std::fabs(tip), 1 / fps)) ++fired, at = l.x, when = u;
      }
      Check(fired == 1 && at == 83.0f && when > 0.315f && when < 0.45f, "his real lash: once, at the far tip, while it is out");
    }
  }
  Lash broken;
  broken.Step(true, -22, 0, 22, 0.1f);
  Check(!broken.Step(false, 0, 0, 0, 0.02f), "hit while winding up: nothing explodes");
  Lash quick;
  quick.Step(true, 80, 0, 80, 0.02f);
  Check(quick.Step(false, 0, 0, 0, 0.02f) && quick.x == 80.0f && !quick.Step(false, 0, 0, 0, 0.02f), "a whip that is out for one step still counts, once");
  const auto slam = SlamRects(100, 200, 40, 195);
  Check(slam[0].x0 == 40 && slam[0].x1 == 100 && slam[1].y0 < 200 - 60 && slam[1].x0 < 100 && slam[1].x1 > 100, "the stiff whip: in front (left too) and above");
}

static float Run(Rush& r, float fps, int side, bool grounded, float seconds, float* top = nullptr) {
  float x = 0;
  for (int i = 0; i < static_cast<int>(seconds * fps + 0.5f); ++i) {
    const float v = r.Step(1 / fps, side, grounded, false, false);
    if (top) *top = std::max(*top, v);
    x += v / fps;
  }
  return x;
}

static void Rushes() {
  for (const float fps : {30.0f, 60.0f, 144.0f}) {
    Rush r;
    r.Start(kFlame, 1, true);
    const float way = Run(r, fps, 0, true, 1.0f);
    Check(Near(way, kTune.rush_speed * kTune.rush_time, kTune.rush_speed / fps + 1.0f) && !r.on && !r.carries, "the same way at every frame rate; let go = he stops");
  }
  Rush r;
  r.Start(kFlame, -1, true);
  Run(r, 60, -1, true, kTune.rush_time + 0.02f);
  Check(r.carries && !r.on, "held on, he keeps some speed");
  float last = 1e9f;
  bool falls = true;
  while (r.carries) {
    const float v = r.Step(1 / 60.0f, -1, true, false, false);
    falls &= v < last;
    last = v;
  }
  Check(falls && last == 0.0f, "on the ground it runs out into his run");
  r.Start(kFrost, 1, true);
  Run(r, 60, 1, false, kTune.slide_time + 0.05f);
  Check(r.carries && r.Step(1 / 60.0f, 1, false, false, false) == kTune.carry_speed, "in the air it doesn't");
  Check(r.Step(1 / 60.0f, 0, false, false, false) == 0.0f && !r.carries, "until he lets go");
  r.Start(kFrost, 1, false);
  Run(r, 60, 1, false, 5.0f);
  Check(!r.carries, "and never for ever");
  r.Start(kFrost, 1, true);
  Check(r.Low(true) && !r.Low(false) && kTune.slide_body < 39, "low on the ice, not in the air");
  Check(r.Step(1 / 60.0f, 0, true, true, false) == 0.0f && r.t == 0.0f && r.on, "the pause of a hit holds it");
  r.Step(1 / 60.0f, -1, true, false, false);
  Check(!r.on, "the other way stops it");
  r.Start(kFlame, 1, true);
  r.Step(1 / 60.0f, 1, true, false, true);
  Check(!r.on && !r.carries && !r.Low(true), "a hit stops it");

  for (const float step : {5.0f, 23.0f, 100.0f}) {
    Trail t;
    std::vector<float> xs;
    for (float x = 0; x >= -300.0f; x -= step) t.Step(x, true, [&](float at) { xs.push_back(at); });
    bool even = xs.size() >= 12;
    for (size_t i = 1; i < xs.size(); ++i) even &= Near(xs[i - 1] - xs[i], kTune.trail_gap, 0.01f);
    Check(even, "no gap in the fire");
  }
  Trail t;
  int n = 0;
  t.Step(0, true, [&](float) { ++n; });
  t.Step(100, false, [&](float) { ++n; });
  t.Step(200, true, [&](float) { ++n; });
  Check(n == 2, "nothing burns under a jump");
}

static void Finding() {
  Found f = Fresh();
  Check(Has(f.copies, CardOf(kMagician)) && Has(f.copies, CardOf(kChariot)) && Has(f.copies, CardOf(kFlame)) && Has(f.copies, CardOf(kFrost)) &&
            !Has(f.copies, CardOf(kStorm)) && !Has(f.copies, CardOf(kTower)) && !Has(f.copies, CardOf(kMoon)), "what he starts with");
  for (const BossCard& b : kBossCards) {
    if (!b.certain) continue;
    Found g = Fresh();
    const int card = OnBeaten(g, b.boss, 0.99, 0.0);
    if (Usable(b.card)) {
      Check(card == b.card && g.copies[static_cast<size_t>(b.card)] == 1 && OnBeaten(g, b.boss, 0.99, 0.0) == -1, "the first win gives the card, only the first");
      g = Fresh();
      g.copies[static_cast<size_t>(b.card)] = 1;
      Check(OnBeaten(g, b.boss, 0.99, 0.0) == b.card && g.copies[static_cast<size_t>(b.card)] == 2, "also when luck was quicker");
    } else {
      Check(card == -1 && g == Fresh(), "a card he can't use yet isn't given, and its first win is still to come");
    }
  }
  f = Fresh();
  Check(OnBeaten(f, 47, 0.1, 0.0) == CardOf(kMagician) && f.copies[0] == 2 && OnBeaten(f, 47, 0.5, 0.0) == -1, "one more copy, by luck");
  bool usable = true;
  std::set<int> got;
  for (int i = 0; i < 100; ++i) {
    f = Fresh();
    const int card = OnBeaten(f, 7, 0.0, i / 100.0);
    usable &= card >= 0 && Usable(card);
    got.insert(card);
  }
  Check(usable && got.size() == 4 && OnBeaten(f, 7, kAnyEnemy, 0.0) == -1, "any enemy: any card he can use");
  f.copies.fill(kMostCopies);
  Check(OnBeaten(f, 47, 0.0, 0.0) == -1 && OnBeaten(f, 7, 0.0, 0.0) == -1, "never more than nine");

  f = Fresh();
  f.copies[2] = 3, f.won = 5, f.hand = kFrost;
  const auto again = FromText(ToText(f));
  Check(again && *again == f, "the file says it all");
  Check(!FromText("magician = x") && !FromText("magician") && !FromText("= 1") && !FromText("flame = 1\nfro"), "a broken file is noticed");
  Check(FromText("") && *FromText("") == Fresh() && FromText("new_card = 3\r\n# note\r\nflame = 4\r\n")->copies[4] == 4, "an old or a newer file is read");
  Check(FromText("hand = 2\nmagician = 0\nflame = 500")->hand == kFlame && FromText("magician = 0\nflame = 500")->copies[0] == 1 &&
            FromText("flame = 500")->copies[4] == kMostCopies, "never less than the start, never more than nine");
}

// Whatever lies where his file should be, the game starts and he has at least his first cards.
static void Files() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("hod_rafe_test_" + std::to_string(std::random_device{}()));
  fs::create_directories(dir);
  const fs::path file = dir / "mod_rafe.toml";
  const auto put = [&](const std::string& s) { std::ofstream(file, std::ios::binary) << s; };
  Check(!Load(file).bad && Load(file).found == Fresh(), "no file: his first cards");
  Check(Load("").found == Fresh(), "no path at all");
  Found f = Fresh();
  f.copies[0] = 5, f.hand = kFrost;
  Check(harmony::safe_file::Write(file, ToText(f)) && Load(file).found == f && !Load(file).bad, "written and read again");
  put("\xEF\xBB\xBF" + ToText(f));
  Check(Load(file).found == f, "saved by an editor that adds its mark");
  put("");
  Check(Load(file).found == Fresh(), "an empty file");
  put(ToText(f).substr(0, 90));
  Check(Load(file).found.copies[0] >= 1, "half a file");
  put(std::string(300, '\0'));
  Check(Load(file).bad && Load(file).found == Fresh(), "a file of zeros (power cut)");
  put(std::string(200000, '1'));
  Check(Load(file).bad, "far too long");
  fs::remove(file);
  fs::create_directories(file);
  Check(Load(file).bad && Load(file).found == Fresh(), "a folder of that name");
  harmony::safe_file::KeepUnreadable(file);
  Check(!harmony::safe_file::Write(file / "x" / ".." / ".." / "mod_rafe.toml", "a = 1"), "saving there fails and says so");
  std::mt19937 rng(7);
  bool fine = true;
  for (int i = 0; i < 20000; ++i) {  // random damage to a good file, and plain noise
    std::string s = i % 2 ? ToText(f) : std::string(rng() % 120, ' ');
    for (char& c : s) {
      if (i % 2 == 0 || rng() % 40 == 0) c = static_cast<char>(rng());
    }
    const Found got = FromText(s).value_or(Fresh());
    fine &= got == Mended(got) && Has(got.copies, CardOf(got.hand));
  }
  Check(fine, "20000 damaged files: always a hand he can play");
  Found grown = Fresh();
  grown.copies[static_cast<size_t>(CardOf(kFlame))] = 7;
  grown.won = 5;
  const Found after = AfterPrestige(grown);
  Check(after.copies == Fresh().copies && after.won == 5 && after.hand == grown.hand, "a Prestige takes the levels of his cards and leaves the cards");
  Check(AfterPrestige(Fresh()) == Fresh(), "a Prestige changes nothing for a player who never used him");
  fs::remove_all(dir);
}

static void Net() {
  Packet p{};
  Check(Sane(p), "an empty state is fine");
  const auto bad = [&](auto&& change) {
    Packet q{};
    change(q);
    return !Sane(q);
  };
  Check(bad([](Packet& q) { q.kind = 6; }) && bad([](Packet& q) { q.slot = 6; }) && bad([](Packet& q) { q.suit = 3; }) && bad([](Packet& q) { q.mode = 4; }) &&
            bad([](Packet& q) { q.rush = 4; }) && bad([](Packet& q) { q.x1 = std::numeric_limits<float>::infinity(); }), "odd packets are dropped");
  Check(Newer(5, 4, 0.1f) && !Newer(4, 4, 0.1f) && !Newer(3, 4, 0.1f) && Newer(1, 900, 4.0f) && Newer(0, 0xFFFFFFFFu, 0.1f), "only newer states count");
}

int main() {
  Subweapon();
  Cards();
  Hand();
  Whip();
  Rushes();
  Finding();
  Files();
  Net();
  std::printf("%s\n", g_fail ? "FAILED" : "ALL PASS");
  return g_fail ? 1 : 0;
}
