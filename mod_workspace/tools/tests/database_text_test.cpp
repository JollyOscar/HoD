// Offline test: the numbers written by hand in the in-game database (src/database_text.h) still match the mod's code.
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/database_text_test.cpp && ./a.out
// Run from the repo root: a few numbers live in files no test can include (mod_tiers.h / .cpp, patchers/difficulty.py)
// and are read from them as text ("mod_tiers.h" named here so test_plan.py lists this test when it changes).
//
// When a balance change makes this fail, change the sentence in database_text.h (or build it from the constant), not
// this test: the test only says which sentence went stale.

#include <cmath>
#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>

#include "card_rewards_core.h"
#include "cards_core.h"
#include "database_core.h"
#include "database_text.h"
#include "endless_core.h"
#include "party_scale_core.h"
#include "pity_core.h"
#include "rush_loot_core.h"

using namespace harmony;

static int failures = 0;

namespace {

std::string Body(std::string_view key) {
  for (const database::Topic& t : database::kTopics) {
    if (key == t.key) return t.body;
  }
  std::printf("FAIL: no topic '%.*s' in database_text.h\n", static_cast<int>(key.size()), key.data());
  ++failures;
  return {};
}

// The topic must say this, word for word.
void Says(std::string_view key, const std::string& words, const char* source) {
  const std::string body = Body(key);
  if (body.empty() || body.find(words) != std::string::npos) return;
  std::printf("FAIL: topic '%.*s' should say \"%s\" (from %s)\n", static_cast<int>(key.size()), key.data(), words.c_str(), source);
  ++failures;
}

// 0.0125 -> "1.25", 0.5 -> "0.5", 10 -> "10": the way the topics write numbers.
std::string Num(double v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.2f", v);
  std::string s = buf;
  while (s.back() == '0') s.pop_back();
  if (s.back() == '.') s.pop_back();
  return s;
}
std::string Pct(double fraction) { return Num(fraction * 100.0) + "%"; }

// Looser, for sentences that are still being reworded: every number that the pattern's group 1 catches in the topic is
// this one, and there is at least one.
void SaysNumber(std::string_view key, const char* pattern, double expected, const char* source) {
  const std::string body = Body(key);
  if (body.empty()) return;
  const std::regex re(pattern);
  int seen = 0;
  for (auto it = std::sregex_iterator(body.begin(), body.end(), re); it != std::sregex_iterator(); ++it, ++seen) {
    if (std::stod((*it)[1].str()) == expected) continue;
    std::printf("FAIL: topic '%.*s' says \"%s\", the code says %s (from %s)\n", static_cast<int>(key.size()), key.data(), it->str().c_str(),
                Num(expected).c_str(), source);
    ++failures;
  }
  if (seen) return;
  std::printf("FAIL: topic '%.*s' no longer matches %s (from %s); update this test\n", static_cast<int>(key.size()), key.data(), pattern, source);
  ++failures;
}

std::string ReadText(const char* path) {
  std::ifstream in(path);
  if (!in) {
    std::printf("FAIL: can't read %s (run from the repo root)\n", path);
    ++failures;
    return {};
  }
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

// The first number the pattern's group 1 catches, or NAN.
double Find(const std::string& text, const char* pattern, const char* what) {
  std::smatch m;
  if (std::regex_search(text, m, std::regex(pattern))) return std::stod(m[1].str());
  std::printf("FAIL: %s not found (pattern %s); update this test\n", what, pattern);
  ++failures;
  return NAN;
}

}  // namespace

int main() {
  // ---- Enemy cards (cards_core.h, card_rewards_core.h)
  Says("tiers", "Enemy cards: " + Pct(cards::DropRate(1)) + " per kill on Hard+, " + Pct(cards::DropRate(2)) + " on Legend", "cards_core.h DropRate");
  Says("cards", "Hard+ (" + Pct(cards::DropRate(1)) + " per kill) and Legend (" + Pct(cards::DropRate(2)) + ")", "cards_core.h DropRate");
  Says("cards", "Gold (bosses): +" + std::to_string(cards::kLuckPerGold) + " LCK each", "cards_core.h kLuckPerGold");
  Says("luck", "Gold enemy cards give +" + std::to_string(cards::kLuckPerGold) + " LCK each", "cards_core.h kLuckPerGold");
  Says("cards", "MP comes back " + Pct(cards::kMpRegenPerGreen) + " faster each", "cards_core.h kMpRegenPerGreen");
  Says("mp", "Green enemy cards raise recovery by " + Pct(cards::kMpRegenPerGreen) + " each", "cards_core.h kMpRegenPerGreen");
  {
    int xp_at = 0, hurt_at = 0;
    for (int blue = 0; blue <= card_rewards::kAllBlue; ++blue) {
      if (!xp_at && card_rewards::SkillXpPercent(blue) > 0) xp_at = blue;
      if (!hurt_at && card_rewards::TakenMult(blue, card_rewards::Target::kRegular) < 1.0) hurt_at = blue;
    }
    Says("skill_levels", std::to_string(xp_at) + " blue enemy cards: +" + std::to_string(card_rewards::SkillXpPercent(xp_at)) + "%",
         "card_rewards_core.h SkillXpPercent");
    Says("defense", "by " + Pct(1.0 - card_rewards::TakenMult(hurt_at, card_rewards::Target::kRegular)) + " once you own " + std::to_string(hurt_at),
         "card_rewards_core.h TakenMult");
  }

  // ---- Pity (pity_core.h)
  {
    const pity::Params gentle = pity::ParamsForMode(1), strong = pity::ParamsForMode(2);
    Says("pity", "Gentle (the mod's standard): starts after " + std::to_string(gentle.soft_start) + " such chests, sure at " + std::to_string(gentle.hard_cap),
         "pity_core.h ParamsForMode(1)");
    Says("pity", "Strong: starts after " + std::to_string(strong.soft_start) + ", sure at " + std::to_string(strong.hard_cap), "pity_core.h ParamsForMode(2)");
    if (pity::kDefaultMode != 1) {
      std::printf("FAIL: topic 'pity' calls Gentle the mod's standard, but pity::kDefaultMode is %d\n", pity::kDefaultMode);
      ++failures;
    }
  }

  // ---- Endless (endless_core.h)
  Says("endless", "Each wave gives enemies " + Pct(endless::core::kHpPerWave) + " more HP and " + Pct(endless::core::kAtkPerWave) + " more damage", "endless_core.h");
  Says("endless", "makes them " + Pct(endless::core::kSpeedPerWave) + " faster (up to " + Pct(endless::core::kSpeedCap - 1.0f) + ")", "endless_core.h");

  // ---- Party size (party_scale_core.h)
  Says("options", "Party-Size Boss HP: " + std::to_string(party_scale::PercentPerPlayer(1)) + "% or " + std::to_string(party_scale::PercentPerPlayer(2)) + "% more boss HP",
       "party_scale_core.h PercentPerPlayer");

  // ---- Boss Rush exclusive (rush_loot_core.h)
  {
    const rush_loot::Exclusive& y = rush_loot::kExclusives[0];
    Says("rush", Pct(y.per_10000 / 10000.0) + " per run", "rush_loot_core.h kExclusives");
    if (y.min_tier != 3 || y.chapter != 11) {
      std::printf("FAIL: topic 'rush' says Ryukotsuki's chest on Legend; kExclusives[0] is chapter %d, tier %d\n", y.chapter, y.min_tier);
      ++failures;
    }
  }

  // ---- What a listed chance really is (database_core.h RealChance)
  for (const int listed : {1, 2, 5}) {
    Says("enemy_drops", Num(listed) + (listed == 1 ? "% is really about " : "% about ") + Num(std::round(database::RealChance(listed * 10) * 1000.0) / 10.0) + "%",
         "database_core.h RealChance");
  }

  // ---- Host options' defaults (mod_tiers.h) and the tiers' rewards (mod_tiers.cpp): files no test can include
  {
    const std::string h = ReadText("mod_workspace/recomp_build/pkg/src/src/mod_tiers.h");
    if (!h.empty()) {
      Says("skill_levels", "The mod's standard is " + Num(Find(h, R"(int mastery_exp_mult = (\d+);)", "mastery_exp_mult default")) + "x", "mod_tiers.h");
      Says("shop", "The mod's standard is " + Num(Find(h, R"(int gold_mult = (\d+);)", "gold_mult default")) + "x", "mod_tiers.h");
      Says("death", "standard is " + Num(Find(h, R"(int skeleton_revive_kills = (\d+);)", "skeleton_revive_kills default")) + " kills", "mod_tiers.h");
    }
    const std::string cpp = ReadText("mod_workspace/recomp_build/pkg/src/src/mod_tiers.cpp");
    if (!cpp.empty()) {
      const std::string luck = R"(int TierLuckBonus\(\) \{[^}]*?case 1: return (\d+);)";
      const std::string luck2 = R"(int TierLuckBonus\(\) \{[^}]*?case 2: return (\d+);)";
      const double plus = Find(cpp, luck.c_str(), "TierLuckBonus Hard+"), legend = Find(cpp, luck2.c_str(), "TierLuckBonus Legend");
      for (const char* key : {"tiers", "enemy_drops"}) {
        SaysNumber(key, R"(\+(\d+) (?:LCK|luck)[^.\n]*? on Hard\+)", plus, "mod_tiers.cpp TierLuckBonus");
        SaysNumber(key, R"(Hard\+,? (?:and )?\+(\d+) on Legend)", legend, "mod_tiers.cpp TierLuckBonus");
      }
      const std::string speed = R"(float TierEnemySpeed\(\) \{[^}]*?case 1: return ([\d.]+)f;)";
      const std::string speed2 = R"(float TierEnemySpeed\(\) \{[^}]*?case 2: return ([\d.]+)f;)";
      Says("tiers", "enemies move " + Pct(Find(cpp, speed.c_str(), "TierEnemySpeed Hard+") - 1.0) + " faster", "mod_tiers.cpp TierEnemySpeed");
      Says("tiers", "and " + Pct(Find(cpp, speed2.c_str(), "TierEnemySpeed Legend") - 1.0) + " faster", "mod_tiers.cpp TierEnemySpeed");
    }
  }

  // ---- Hard+ and Legend against Hard (patchers/difficulty.py: [Mob HP, Mob ATK, Mob DEF, ...])
  {
    const std::string py = ReadText("mod_workspace/patchers/difficulty.py");
    if (!py.empty()) {
      const auto mults = [&](const char* preset) {
        const std::string pattern = std::string("\"") + preset + R"(": \{[^}]*?"early_mults": \[([\d.]+), ([\d.]+), ([\d.]+))";
        std::smatch m;
        std::array<double, 3> v{NAN, NAN, NAN};
        if (std::regex_search(py, m, std::regex(pattern))) {
          for (size_t i = 0; i < 3; ++i) v[i] = std::stod(m[i + 1].str());
        } else {
          std::printf("FAIL: preset %s not found in difficulty.py; update this test\n", preset);
          ++failures;
        }
        return v;
      };
      const auto word = [](double hp) { return hp == 2.0 ? std::string("twice") : hp == 4.0 ? std::string("four times") : Num(hp) + "x"; };
      const auto plus = mults("hard_plus"), legend = mults("legend");
      Says("tiers", "Hard+ is new: " + word(plus[0]) + " the HP of Hard, " + Num(plus[1]) + "x its attack, " + Num(plus[2]) + "x its DEF",
           "patchers/difficulty.py hard_plus");
      Says("tiers", "Legend is new: " + word(legend[0]) + " the HP of Hard, " + Num(legend[1]) + "x its attack, " + Num(legend[2]) + "x its DEF",
           "patchers/difficulty.py legend");
    }
  }

  if (failures) std::printf("%d sentence(s) in database_text.h no longer match the code\n", failures);
  else std::printf("database_text_test: every checked number in database_text.h matches the code\n");
  return failures ? 1 : 0;
}
