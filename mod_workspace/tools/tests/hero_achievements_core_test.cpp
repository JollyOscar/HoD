// Offline unit test for each character's own achievements (src/hero_achievements_core.h).
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/hero_achievements_core_test.cpp -o hero_achievements_core_test   (one line)
#include "hero_achievements_core.h"

#include <cstdio>
#include <initializer_list>

using namespace harmony::achievements;
namespace sl = harmony::skill_levels;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static bool Has(const Set& s, Id id) { return s[Index(id)]; }
static bool Only(const Set& s, Id id) { return Has(s, id) && s.count() == 1; }

static Clear Won(int hero, int chapter, int tier) { return {.chapter = chapter, .tier = tier, .character = hero, .ms = 600000}; }

static HeroStage Used(uint32_t category, std::initializer_list<uint32_t> ids) {
  HeroStage s;
  s.OnStageStarted(0);
  for (const uint32_t id : ids) s.OnCast({category, id});
  return s;
}

int main() {
  // ---- The rules and the list agree
  for (const HeroRule& rule : rules::kAll) {
    CHECK(Of(rule.id).hero == rule.hero);
    CHECK((rule.kind == HeroRule::Kind::kFinish || rule.kind == HeroRule::Kind::kOneCast) ? rule.category != 0 && rule.ids != 0 : true);
    if (rule.kind == HeroRule::Kind::kFinish || rule.kind == HeroRule::Kind::kOneCast) {
      CHECK(!sl::ByCopies(rule.category));  // the game tells no hits of those
      for (uint32_t id = 0; id < 64; ++id) {
        if (rule.ids & SkillBit(id)) CHECK(rule.category == kRafePairs ? id < 12 && rule.hero == 13 : id == 9 ? rule.hero == 3 : sl::Has(static_cast<uint32_t>(rule.hero), rule.category, id));
      }
    }
  }
  for (const Info& info : kInfos) {  // each is earned in exactly one way: by a rule, by the save, or by Sorin's stage
    if (info.hero == 0 || info.hero == kSorinCharacter) continue;
    int n = 0;
    for (const HeroRule& rule : rules::kAll) n += rule.id == info.id ? 1 : 0;
    CHECK(n + (ProgressOf(info.id, {}).goal > 0 ? 1 : 0) == 1);
  }

  // ---- Rafe's cards
  {
    using namespace harmony::rafe;
    HeroStage s;
    s.OnStageStarted(0);
    int ready = 0;
    for (int a = 0; a < kArcanas; ++a) {
      for (int k = 0; k < kSuits; ++k) {
        const auto arcana = static_cast<Arcana>(a);
        const auto suit = static_cast<Suit>(k);
        if (!Ready(arcana, suit) || !StartsWith(CardOf(arcana)) || !StartsWith(CardOf(suit))) continue;
        CHECK(!s.OnClear(Won(13, 1, 0)).test(Index(Id::kFullSpread)));
        s.OnCast(PairSkill(arcana, suit));
        if (++ready == 4) break;
      }
      if (ready == 4) break;
    }
    CHECK(ready == 4 && Only(s.OnClear(Won(13, 1, 0)), Id::kFullSpread));  // the cards he starts with are enough
    CHECK(s.OnClear(Won(3, 1, 0)).none());                                 // nobody else's
    CHECK(Only(HeroStage().OnClear(Won(13, 5, 2)), Id::kThirteenthCard) && HeroStage().OnClear(Won(13, 5, 1)).none());
    CHECK(PairSkill(kNoArcana, kFlame).category == 0u);
    HeroStage b;
    b.OnStageStarted(0);
    b.OnAttack(7, true, true, 10.0);
    CHECK(b.OnKill(13, 7, true, 10.0).none());                      // the game counts the kill first
    CHECK(Only(b.OnSkillHit(13, PairSkill(kMagician, kFrost), 10.0), Id::kFinalReading));
    HeroStage w;
    w.OnStageStarted(0);
    w.OnAttack(7, true, true, 10.0);
    CHECK(w.OnKill(13, 7, true, 10.0).none() && w.OnSkillHit(13, PairSkill(kMagician, kFrost), 11.0).none());  // the whip did it
  }

  // ---- Different skills in one chapter
  CHECK(Used(sl::kSoul, {0, 1, 2}).OnClear(Won(1, 1, 0)).none());
  CHECK(Only(Used(sl::kSoul, {0, 1, 2, 5}).OnClear(Won(1, 1, 0)), Id::kPowerOfDominance));
  CHECK(Used(sl::kSoul, {0, 1, 2, 2}).OnClear(Won(1, 1, 0)).none());   // the same twice
  CHECK(Used(sl::kSoul, {0, 1, 2, 4}).OnClear(Won(1, 1, 0)).none());   // Puppet Master doesn't attack
  CHECK(Used(sl::kSoul, {0, 1, 2, 87}).OnClear(Won(1, 1, 0)).count() == 1);  // ids past 63
  CHECK(Used(sl::kSoul, {0, 1, 2, 5}).OnClear(Won(2, 1, 0)).none());   // somebody else
  CHECK(Only(Used(sl::kDarkMagic, {1, 2, 3}).OnClear(Won(2, 1, 0)), Id::kDarkRepertoire));
  CHECK(Used(sl::kDarkMagic, {0, 1, 2, 4}).OnClear(Won(2, 1, 0)).none());
  CHECK(Only(Used(sl::kSubweapon, {0, 1, 2, 9}).OnClear(Won(3, 1, 0)), Id::kFullToolbox));
  CHECK(Only(Used(sl::kGlyph, {0, 1, 2, 3}).OnClear(Won(6, 1, 0)), Id::kGlyphScholar));
  CHECK(Used(sl::kGlyph, {0, 1, 2, 4}).OnClear(Won(6, 1, 0)).none());  // Magnes
  CHECK(Only(Used(sl::kSpell, {0, 1, 3, 4, 5}).OnClear(Won(7, 1, 0)), Id::kShowOff));
  CHECK(Used(sl::kSpell, {0, 1, 2, 3, 4}).OnClear(Won(7, 1, 0)).none());  // Heal
  CHECK(Only(Used(sl::kSpirit, {0, 1, 2}).OnClear(Won(8, 1, 0)), Id::kBelnadesMagic));
  CHECK(Only(Used(sl::kBeast, {0, 1, 2, 3}).OnClear(Won(9, 1, 0)), Id::kFourFriends));
  CHECK(Used(sl::kBeast, {0, 1, 2, 4}).OnClear(Won(9, 1, 0)).none());  // the Hymn is no beast
  {
    HeroStage s = Used(sl::kSpirit, {0, 1});
    s.OnSkillHit(8, {sl::kSpirit, 2}, 1.0);  // a hit counts as used too
    CHECK(Has(s.OnClear(Won(8, 1, 0)), Id::kBelnadesMagic));
    s.OnStageStarted(0);
    CHECK(s.OnClear(Won(8, 1, 0)).none());   // a new stage starts over
  }

  // ---- Without something
  CHECK(Only(HeroStage().OnClear(Won(1, 6, 2)), Id::kMyOwnMan) && HeroStage().OnClear(Won(1, 6, 1)).none());
  CHECK(HeroStage().OnClear(Won(1, 5, 3)).none());
  CHECK(!Has(Used(sl::kSoul, {0}).OnClear(Won(1, 6, 3)), Id::kMyOwnMan) && Has(Used(sl::kSoul, {4}).OnClear(Won(1, 6, 3)), Id::kMyOwnMan));
  CHECK(Only(HeroStage().OnClear(Won(10, 2, 1)), Id::kNothingButTheWhip) && HeroStage().OnClear(Won(10, 2, 0)).none());
  CHECK(Used(sl::kSubweapon, {5}).OnClear(Won(10, 2, 3)).none());
  CHECK(Has(HeroStage().OnClear(Won(7, 2, 2)), Id::kNoTimeToHeal) && Used(sl::kSpell, {2}).OnClear(Won(7, 2, 2)).none());
  const auto with = [](Clear c, int deaths, int heals) {
    c.deaths = deaths;
    c.heals = heals;
    return HeroStage().OnClear(c);
  };
  CHECK(!Has(with(Won(7, 2, 2), 0, 1), Id::kNoTimeToHeal) && Has(with(Won(7, 2, 2), 1, 0), Id::kNoTimeToHeal));
  for (const auto& [hero, chapter, id] : {std::tuple{3, 4, Id::kOutOfTheFrame}, {6, 6, Id::kDominus}, {9, 6, Id::kChildsPlay}}) {
    CHECK(Only(with(Won(hero, chapter, 2), 0, 3), id) && with(Won(hero, chapter, 2), 1, 0).none());
    CHECK(with(Won(hero, chapter, 1), 0, 0).none() && with(Won(hero, 1, 3), 0, 0).none());
  }
  CHECK(Has(with(Won(10, 10, 2), 0, 0), Id::kNintendoHard) && !Has(with(Won(10, 10, 2), 1, 0), Id::kNintendoHard) &&
        !Has(with(Won(10, 10, 2), 0, 1), Id::kNintendoHard));
  CHECK(Only(with(Won(11, 11, 3), 2, 0), Id::kTheLastBrother) && with(Won(11, 11, 3), 0, 1).none());
  {
    Clear c = Won(5, 3, 2);
    CHECK(HeroStage().OnClear(c).none());
    c.ms = kStormMs - 1;
    CHECK(Only(HeroStage().OnClear(c), Id::kAllegro));
    c.warped = true;
    CHECK(HeroStage().OnClear(c).none());
    c.warped = false;
    c.god = true;
    CHECK(HeroStage().OnClear(c).none());
    c.god = false;
    c.chapter = 0;  // Survival
    CHECK(HeroStage().OnClear(c).none());
  }

  // ---- The last hit on a boss. The hit, its experience and the kill come in any order.
  constexpr uint32_t kBoss = 0x100, kOther = 0x200;
  constexpr sl::Item kPlane{sl::kSubweapon, 9}, kKnife{sl::kSubweapon, 0};
  const auto boss = [&](auto play, int tier = 0) {
    HeroStage s;
    s.OnStageStarted(tier);
    return play(s);
  };
  CHECK(Only(boss([&](HeroStage& s) {
    s.OnAttack(kBoss, true, true, 10.0);
    s.OnSkillHit(3, kPlane, 10.0);
    return s.OnKill(3, kBoss, true, 10.0);
  }), Id::kPaperCut));
  CHECK(Only(boss([&](HeroStage& s) {
    s.OnSkillHit(3, kPlane, 10.0);
    s.OnAttack(kBoss, true, true, 10.0);
    return s.OnKill(3, kBoss, true, 11.5);  // counted later
  }), Id::kPaperCut));
  CHECK(Only(boss([&](HeroStage& s) {
    s.OnAttack(kBoss, true, true, 10.0);
    CHECK(s.OnKill(3, kBoss, true, 10.0).none());
    return s.OnSkillHit(3, kPlane, 10.0);
  }), Id::kPaperCut));
  CHECK(boss([&](HeroStage& s) {  // the whip did it
    s.OnAttack(kBoss, true, true, 10.0);
    s.OnSkillHit(3, kPlane, 10.0);
    s.OnAttack(kBoss, true, true, 10.8);
    CHECK(s.OnKill(3, kBoss, true, 10.8).none());
    return s.OnSkillHit(3, kPlane, 11.2);  // too late for that one
  }).none());
  CHECK(boss([&](HeroStage& s) {  // another subweapon, another player, an ordinary enemy
    s.OnAttack(kBoss, true, true, 10.0);
    s.OnSkillHit(3, kKnife, 10.0);
    Set out = s.OnKill(3, kBoss, true, 10.0);
    s.OnSkillHit(3, kPlane, 20.0);
    s.OnAttack(kBoss, false, true, 20.0);
    out |= s.OnKill(3, kBoss, true, 20.0);
    s.OnAttack(kOther, true, false, 30.0);
    s.OnSkillHit(3, kPlane, 30.0);
    return out | s.OnKill(3, kOther, false, 30.0);
  }).none());
  CHECK(Only(boss([&](HeroStage& s) {  // hit in one part, counted in another
    s.OnAttack(kBoss + 1, true, true, 10.0);
    s.OnSkillHit(3, kPlane, 10.0);
    return s.OnKill(3, kBoss, true, 10.0);
  }), Id::kPaperCut));
  const auto cross = [&](int tier) {
    return boss([&](HeroStage& s) {
      s.OnHurt(9.0);
      s.OnAttack(kBoss, true, true, 8.0);
      s.OnAttack(kBoss, true, true, 10.0);
      s.OnSkillHit(4, {sl::kSubweapon, 3}, 10.0);
      return s.OnKill(4, kBoss, true, 10.0);
    }, tier);
  };
  CHECK(cross(1).none() && Only(cross(2), Id::kGrandCross));

  // ---- One use, several kills
  const auto pour = [&](int hero, sl::Item skill, int kills, int cast_again_after) {
    return boss([&](HeroStage& s) {
      Set out;
      s.OnCast(skill);
      for (int i = 0; i < kills; ++i) {
        const double t = 1.0 + 0.3 * i;
        if (i == cast_again_after) s.OnCast(skill);
        s.OnAttack(kOther + static_cast<uint32_t>(i), true, false, t);
        s.OnSkillHit(hero, skill, t);
        out |= s.OnKill(hero, kOther + static_cast<uint32_t>(i), false, t);
      }
      return out;
    });
  };
  constexpr sl::Item kWater{sl::kSubweapon, 2}, kLightning{sl::kSpirit, 2};
  CHECK(pour(5, kWater, 3, -1).none() && Only(pour(5, kWater, 4, -1), Id::kHolyDownpour) && pour(5, kWater, 5, 2).none());
  CHECK(Only(pour(8, kLightning, 4, -1), Id::kChainLightning) && pour(4, kWater, 9, -1).none());

  // ---- A boss without losing HP
  const auto fight = [&](int tier, double hurt, bool mine) {
    return boss([&](HeroStage& s) {
      s.OnAttack(kBoss, false, true, 10.0);
      s.OnHurt(hurt);
      if (mine) s.OnAttack(kBoss, true, true, 12.0);
      return s.OnKill(4, kBoss, true, 40.0);
    }, tier);
  };
  CHECK(Only(fight(1, 5.0, true), Id::kUntouchedByTime));
  CHECK(fight(1, 20.0, true).none() && fight(0, 5.0, true).none() && fight(1, 5.0, false).none());

  std::printf(failures ? "%d FAILED\n" : "hero_achievements_core_test: all passed\n", failures);
  return failures ? 1 : 0;
}
