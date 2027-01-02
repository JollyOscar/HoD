// Offline unit test for the achievements (src/achievements_core.h) and the reader of their pictures (src/png_core.h).
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/achievements_core_test.cpp -o achievements_core_test   (one line)
#include "achievements_core.h"
#include "cards_core.h"
#include "png_core.h"

#include <cstdio>
#include <initializer_list>
#include <set>

using namespace harmony::achievements;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static bool Has(const Set& s, Id id) { return s[Index(id)]; }

static Set After(const Facts& f) { return Reached(f); }

// 3 x 2 pixels, written with Python's zlib: RGB, second line with the Paeth filter
constexpr uint8_t kRgb[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02,
    0x08, 0x02, 0x00, 0x00, 0x00, 0x12, 0x16, 0xf1, 0x4d, 0x00, 0x00, 0x00, 0x1c, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0xe0, 0x12, 0x91, 0xd3,
    0x30, 0xb2, 0x71, 0x0b, 0x88, 0x62, 0x61, 0x64, 0x62, 0x5e, 0x60, 0x74, 0xc4, 0x7c, 0xf6, 0x7f, 0x00, 0x23, 0x14, 0x05, 0x34, 0x9f, 0xae, 0x79,
    0xdb, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};

int main() {
  // ---- The list
  int games = 0, ours = 0;
  std::set<std::string> keys;
  std::set<int> auras;
  for (size_t i = 0; i < kCount; ++i) {
    const Info& info = kInfos[i];
    CHECK(Index(info.id) == i);
    (IsGames(info.id) ? games : ours) += info.points;
    CHECK(keys.insert(info.key).second);
    if (info.aura) CHECK(auras.insert(info.aura).second && harmony::card_aura::FindLook(info.aura));
  }
  CHECK(kCount == 75 && games == 200 && ours == 920);
  for (int hero = 1; hero <= kHeroes; ++hero) {  // three for each character, 45 points together
    int n = 0, points = 0;
    for (const Info& info : kInfos) {
      if (info.hero == hero) ++n, points += info.points;
    }
    CHECK(n == 3 && points == 45);
  }
  CHECK(auras.size() == static_cast<size_t>(harmony::card_aura::kLookCount));
  for (const auto& look : harmony::card_aura::kLooks) CHECK(ForAura(static_cast<int>(look.id)));
  CHECK(!ForAura(0) && !ForAura(3) && Of(Id::kJudgment).aura == 0);
  CHECK(GameId(Id::kLifeguard) == 1 && GameId(Id::kVampireHunter) == 6 && GameId(Id::kHunterLegend) == 12);

  // ---- Nobody starts with one
  CHECK(After({}).none());
  Facts f;
  f.all_cards = 92;
  f.all_gold_cards = 11;
  f.skills_all = 5;
  CHECK(After(f).none());

  // ---- Each goal: one short of it, then there
  const auto edge = [&](Id id, auto set, auto below, auto at) {
    Facts a = f, b = f;
    set(a, below);
    set(b, at);
    CHECK(!Has(After(a), id));
    CHECK(Has(After(b), id));
  };
  edge(Id::kPackRat, [](Facts& x, uint32_t v) { x.item_types = v; }, 299u, 300u);
  edge(Id::kDeepPockets, [](Facts& x, uint32_t v) { x.gold = v; }, 999999u, 1000000u);
  edge(Id::kSlaughtervania, [](Facts& x, uint32_t v) { x.kills = v; }, 9999u, 10000u);
  edge(Id::kClippedWings, [](Facts& x, uint32_t v) { x.harpies = v; }, 99u, 100u);
  edge(Id::kColdSnap, [](Facts& x, uint32_t v) { x.frozen_shades = v; }, 39u, 40u);
  edge(Id::kWeedKiller, [](Facts& x, uint32_t v) { x.plants = v; }, 39u, 40u);
  edge(Id::kStaringContest, [](Facts& x, uint32_t v) { x.eyes = v; }, 49u, 50u);
  edge(Id::kFirstCard, [](Facts& x, int v) { x.cards = v; }, 0, 1);
  edge(Id::kHalfADeck, [](Facts& x, int v) { x.cards = v; }, 45, 46);
  edge(Id::kFullDeck, [](Facts& x, int v) { x.cards = v; }, 91, 92);
  edge(Id::kGoldCollector, [](Facts& x, int v) { x.gold_cards = v; }, 10, 11);
  edge(Id::kSoulKeeper, [](Facts& x, int v) { x.souls = v; }, 24, 25);
  edge(Id::kPastTheLimit, [](Facts& x, int v) { x.top_skill = v; }, 14, 15);
  edge(Id::kFullPower, [](Facts& x, int v) { x.skills_done = v; }, 4, 5);
  edge(Id::kEndlessNight, [](Facts& x, int v) { x.record.endless_bosses = v; }, 9, 10);
  edge(Id::kSleepless, [](Facts& x, int v) { x.record.endless_bosses = v; }, 19, 20);
  edge(Id::kFullCast, [](Facts& x, uint32_t v) { x.record.cast = v; }, 0x81Fu >> 1, 0x83Eu);
  edge(Id::kBossRusher, [](Facts& x, bool v) { x.record.boss_rush = v; }, false, true);
  edge(Id::kPlusOne, [](Facts& x, bool v) { x.plus_item = v; }, false, true);
  edge(Id::kJudgment, [](Facts& x, bool v) { x.yamato = v; }, false, true);
  edge(Id::kBookworm, [](Facts& x, int v) { x.spells = v; }, 19, 20);
  edge(Id::kHighPriestess, [](Facts& x, int v) { x.spirits = v; }, 2, 3);
  edge(Id::kLordOfTheCastle, [](Facts& x, uint32_t v) { x.record.cleared[3] = v; }, kAllChapters & ~Bit(4), kAllChapters);

  // ---- Chapters and difficulties
  const auto clear = [&](int chapter, int tier) {
    Facts x = f;
    Clear c;
    c.chapter = chapter;
    c.tier = tier;
    c.ms = 600000;
    OnClear(c, &x.record);
    return After(x);
  };
  for (int tier = 0; tier < 4; ++tier) {
    const Set six = clear(6, tier);
    CHECK(Has(six, Id::kVampireHunter) == (tier == 0) && Has(six, Id::kHunterLegend) == (tier >= 1));
    CHECK(Has(six, Id::kBeyondHard) == (tier == 2) && Has(six, Id::kLivingLegend) == (tier == 3));
    CHECK(Has(clear(5, tier), Id::kDeathsDoor) == (tier >= 1));
    CHECK(Has(clear(11, tier), Id::kCherryBlossomRoad));
    CHECK(clear(7, tier).none());
  }

  // ---- Chapters one character has cleared
  const auto by = [&](int hero, std::initializer_list<std::pair<int, int>> clears) {
    Facts x = f;
    for (const auto& [chapter, tier] : clears) {
      OnClear({.chapter = chapter, .tier = tier, .character = hero, .ms = 600000}, &x.record);
    }
    return After(x);
  };
  CHECK(Has(by(2, {{6, 0}}), Id::kGoodbyeFather) && !Has(by(1, {{6, 0}}), Id::kGoodbyeFather));
  CHECK(!Has(by(2, {{6, 3}, {10, 1}}), Id::kTwiceBuried) && Has(by(2, {{6, 3}, {10, 2}}), Id::kTwiceBuried));
  CHECK(!Has(by(4, {{6, 0}}), Id::k1999) && Has(by(4, {{6, 1}}), Id::k1999) && Has(by(4, {{6, 3}}), Id::k1999));
  CHECK(Has(by(5, {{6, 2}}), Id::kDieMonster) && !Has(by(4, {{6, 2}}), Id::kDieMonster));
  CHECK(Has(by(10, {{10, 0}}), Id::kBackTo1986) && !Has(by(10, {{11, 0}}), Id::kBackTo1986));
  CHECK(Has(by(11, {{11, 0}}), Id::kFamilyBusiness) && !Has(by(10, {{11, 0}}), Id::kFamilyBusiness));

  // ---- What only the clear itself can earn
  Record r;
  Clear c{.chapter = 3, .tier = 3, .character = 12, .ms = kStormMs - 1};
  Set won = OnClear(c, &r);
  CHECK(Has(won, Id::kStormTheCastle) && Has(won, Id::kUntouchableLegend) && Has(won, Id::kToughBlood) && won.count() == 3);
  CHECK(r.cleared[3] == Bit(3) && r.cast == 1u << 11);
  c.ms = kStormMs;
  CHECK(!Has(OnClear(c, &r), Id::kStormTheCastle));
  c.ms = 1000;
  c.warped = true;
  CHECK(!Has(OnClear(c, &r), Id::kStormTheCastle));
  c.deaths = 1;
  CHECK(!Has(OnClear(c, &r), Id::kUntouchableLegend) && Has(OnClear(c, &r), Id::kToughBlood));
  c.heals = 1;
  CHECK(OnClear(c, &r).none());
  c = {.chapter = 1, .tier = 2};
  CHECK(!Has(OnClear(c, &r), Id::kUntouchableLegend) && Has(OnClear(c, &r), Id::kToughBlood));
  c.tier = 0;
  CHECK(OnClear(c, &r).none());
  const Record before = r;
  c = {.chapter = 9, .tier = 3, .character = 1, .ms = 1000, .god = true};
  CHECK(OnClear(c, &r).none() && r == before);  // God Mode
  c.god = false;
  c.chapter = 0;  // Survival
  CHECK(OnClear(c, &r).none() && r == before);

  // ---- Sorin's own
  CHECK(FinishedByPerfectDraw(0.0f, true) && FinishedByPerfectDraw(kOneDrawSeconds, true));
  CHECK(!FinishedByPerfectDraw(kOneDrawSeconds + 0.01f, true) && !FinishedByPerfectDraw(0.1f, false));
  CHECK(!FinishedByPerfectDraw(-1.0f, true));  // he never hit it
  // The hit that kills is told just after the death was counted.
  CHECK(WasKillingHit(7u, 0.0f, 7u) && WasKillingHit(7u, kKillingHitSeconds, 7u));
  CHECK(!WasKillingHit(7u, 0.5f, 7u) && !WasKillingHit(8u, 0.0f, 7u) && !WasKillingHit(0u, 0.0f, 0u));
  {
    SorinStage st;
    for (int i = 1; i < kUnbrokenDraws; ++i) {
      st.OnDraw(true);
      CHECK(!Has(st.OnPerfectLanded(), Id::kUnbroken));
    }
    st.OnHurt();  // one short, then hit: start over
    CHECK(st.Streak() == 0 && st.Best() == kUnbrokenDraws - 1);
    for (int i = 1; i < kUnbrokenDraws; ++i) st.OnPerfectLanded();
    st.OnDraw(false);  // a draw that isn't perfect breaks it too
    CHECK(st.Streak() == 0);
    for (int i = 1; i < kUnbrokenDraws; ++i) st.OnPerfectLanded();
    st.OnDraw(true);  // a perfect draw into nothing neither counts nor breaks it
    CHECK(st.Streak() == kUnbrokenDraws - 1);
    const Set won = st.OnPerfectLanded();
    CHECK(Has(won, Id::kUnbroken) && won.count() == 1);
    st.OnStageStarted();
    CHECK(st.Streak() == 0 && st.Best() == 0 && !st.Swung());
  }
  {
    const Clear hard_plus{.chapter = 4, .tier = 2, .character = kSorinCharacter, .ms = 600000};
    SorinStage st;
    CHECK(!Has(st.OnClear(hard_plus), Id::kNothingToDiscuss));  // no perfect draw landed: the party won it
    st.OnPerfectLanded();
    CHECK(Has(st.OnClear(hard_plus), Id::kNothingToDiscuss) && st.OnClear(hard_plus).count() == 1);
    Clear c = hard_plus;
    c.tier = 3;
    CHECK(Has(st.OnClear(c), Id::kNothingToDiscuss));
    c.tier = 1;  // Hard
    CHECK(st.OnClear(c).none());
    c = hard_plus;
    c.character = 1;
    CHECK(st.OnClear(c).none());
    c = hard_plus;
    c.god = true;
    CHECK(st.OnClear(c).none());
    c = hard_plus;
    c.chapter = 0;  // Survival
    CHECK(st.OnClear(c).none());
    st.OnSwing();
    CHECK(st.OnClear(hard_plus).none());
    Record rec;
    CHECK(!Has(OnClear(hard_plus, &rec), Id::kNothingToDiscuss));  // only SorinStage gives it
  }
  CHECK(After(f).none());  // nothing in the save earns one of his

  // ---- Runs
  {
    Record rec;
    Run run;
    const Rush rush{true, false, 1, 11, 0};
    for (int ch = 1; ch <= 10; ++ch) run.OnStageEnd(rush, ch, true, false, false, &rec);
    CHECK(!rec.boss_rush);
    run.OnStageEnd(rush, 11, false, true, false, &rec);  // restarted
    CHECK(!rec.boss_rush);
    run.OnStageEnd(rush, 11, true, false, false, &rec);
    CHECK(rec.boss_rush && rec.endless_bosses == 0);
  }
  {
    Record rec;
    Run run;
    Rush rush{true, false, 1, 11, 0};
    for (int ch = 1; ch <= 11; ++ch) run.OnStageEnd(rush, ch, true, false, ch == 4, &rec);
    CHECK(!rec.boss_rush);  // God Mode in one stage
    for (int ch = 1; ch <= 11; ++ch) run.OnStageEnd(rush, ch, true, false, false, &rec);
    CHECK(rec.boss_rush);  // a new run starts clean
    rec = {};
    rush.last = 6;
    for (int ch = 1; ch <= 6; ++ch) run.OnStageEnd(rush, ch, true, false, false, &rec);
    CHECK(!rec.boss_rush);
    rush.last = 11;
    for (int ch = 5; ch <= 11; ++ch) run.OnStageEnd(rush, ch, true, false, false, &rec);
    CHECK(rec.boss_rush);  // chapters 1 to 6 of the same run still count
  }
  {
    Record rec;
    Run run;
    Rush rush{true, true, 1, 11, 0};
    const auto wave = [&](int n, bool cleared, bool by_mod = false) {
      rush.wave = n;
      run.OnStageEnd(rush, 1 + n % 11, cleared, by_mod, false, &rec);
    };
    for (int n = 1; n <= 9; ++n) wave(n, true);
    wave(10, false, true);
    CHECK(rec.endless_bosses == 9);
    wave(10, true);
    CHECK(rec.endless_bosses == 10);
    wave(11, false);  // over
    for (int n = 1; n <= 3; ++n) wave(n, true);
    CHECK(rec.endless_bosses == 10);
    run.OnStageEnd({}, 1, true, false, false, &rec);
    Run late;
    for (int n = 18; n <= 21; ++n) late.OnStageEnd({true, true, 1, 11, n}, 1, true, false, false, &rec);
    CHECK(rec.endless_bosses == 10);  // who joins late has only their own
  }

  // ---- Full Power's lists
  const int want[][2] = {{2, 5}, {3, 17}, {4, 11}, {5, 11}, {6, 7}, {7, 26}, {10, 10}};
  CHECK(std::size(kFullPower) == std::size(want));
  for (size_t i = 0; i < std::size(kFullPower); ++i) {
    CHECK(kFullPower[i].character == static_cast<uint32_t>(want[i][0]) && CountBits(kFullPower[i].ids) == want[i][1]);
  }

  CHECK(LevelOfXp(0) == 0 && LevelOfXp(1) == 1 && LevelOfXp(16) == 2 && LevelOfXp(99998) == 8 && LevelOfXp(99999) == 9);
  CHECK(LevelOfXp(249999) == 14 && LevelOfXp(250000) == 15 && LevelOfXp(4000000) == 15);

  // ---- Old progress
  const char* names[] = {"?", "Soma Cruz", "Alucard", "Jonathan Morris"};
  const std::string log =
      "date\tchapter\tresult\tp1_name\tp1_character\tp2_character\r\n"
      "x\t1\tclear\tme\tAlucard\tSoma Cruz\r\n"
      "x\t2\tfail\tme\tSoma Cruz\t\r\n"
      "x\t0\tclear\tme\tSoma Cruz\t\r\n"
      "x\t3\n"
      "x\t3\tclear\tme\tJonathan Morris\t";
  CHECK(CastFromLog(log, names, 4) == 0b110u);
  {
    const std::string tiers =
        "date\tchapter\ttier\tresult\tp1_character\n"
        "x\t6\tHard+\tclear\tAlucard\nx\t10\tLegend\tclear\tAlucard\nx\t11\tNormal\tfail\tAlucard\n"
        "x\t1\tHard\tclear\tSoma Cruz\nx\t99\tHard\tclear\tSoma Cruz\nx\t?\tHard\tclear\tSoma Cruz\n";
    const auto heroes = HeroesFromLog(tiers, names, 4);
    CHECK(heroes[1][2] == Bit(6) && heroes[1][3] == Bit(10) && heroes[1][0] == 0u && heroes[0][1] == Bit(1) && heroes[2][1] == 0u);
    CHECK(HeroesFromLog(log, names, 4) == decltype(Record::heroes){});  // no difficulty in it
  }
  CHECK(CastFromLog("", names, 4) == 0u && CastFromLog("nonsense\nx\ty", names, 4) == 0u);

  // ---- File and words
  Saved s;
  s.counted = true;
  s.record.cleared = {1, 2, 3, 2047};
  s.dates[Index(Id::kBoned)] = "2026-12-25";
  s.record.heroes[kHeroes - 1] = {1, 0, 0, 64};
  const std::string text = FileText(s);
  CHECK(text.find("cleared_by = [[0, 0, 0, 0], ") != std::string::npos && text.find(", [1, 0, 0, 64]]\n") != std::string::npos);
  CHECK(text.find("counted_characters = false\n") != std::string::npos);
  CHECK(text.find("cleared = [1, 2, 3, 2047]\n") != std::string::npos && text.find("counted_old_progress = true") != std::string::npos);
  CHECK(text.find("[unlocked]\ngame_8 = \"2026-12-25\"\n") != std::string::npos && text.find("first_card") == std::string::npos);
  CHECK(ProgressText(Of(Id::kDeepPockets), {1234567, 1000000}) == "1,000,000 of 1,000,000 gold");
  CHECK(ProgressText(Of(Id::kFullDeck), {61, 92}) == "61 of 92 cards" && ProgressText(Of(Id::kBoned), {0, 0}).empty());
  CHECK(Number(0) == "0" && Number(999) == "999" && Number(1000) == "1,000");
  CHECK(DateText("2026-12-24") == "24 Dec 2026" && DateText("2027-01-05") == "5 Jan 2027" && DateText("before") == "before");

  // ---- Pictures
  using harmony::png::Read;
  const auto pic = Read(kRgb, sizeof(kRgb));
  CHECK(pic.w == 3 && pic.h == 2 && pic.rgba.size() == 24);
  if (pic.rgba.size() == 24) {
    const uint8_t rgba[] = {10, 20, 30, 255, 40, 50, 60, 255, 70, 80, 90, 255, 11, 22, 33, 255, 200, 100, 0, 255, 255, 255, 255, 255};
    CHECK(std::memcmp(pic.rgba.data(), rgba, 24) == 0);
  }
  for (size_t n = 0; n < sizeof(kRgb); ++n) Read(kRgb, n);  // cut off anywhere: no crash
  CHECK(Read(kRgb, 45).w == 0);

  std::printf(failures ? "%d FAILED\n" : "achievements_core_test: all passed\n", failures);
  return failures ? 1 : 0;
}
