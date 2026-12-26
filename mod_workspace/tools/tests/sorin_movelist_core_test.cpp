// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_movelist_core_test.cpp
// Run from the repo root: the sword names are checked against mod_workspace/patchers/sorin_gear.py.
#include "sorin_movelist_core.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace harmony::sorin;
using namespace harmony::sorin::movelist;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static bool Has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

static const Move* Find(const std::vector<Move>& moves, const std::string& name) {
  for (const Move& m : moves) {
    if (m.name == name) return &m;
  }
  return nullptr;
}

// "Murasame, +1, +2" -> Murasame, Murasame +1, Murasame +2
static std::vector<std::string> Expand(const std::string& names) {
  std::vector<std::string> out;
  std::string base, part;
  std::stringstream in(names);
  while (std::getline(in, part, ',')) {
    while (!part.empty() && part.front() == ' ') part.erase(part.begin());
    if (!part.empty() && part.front() == '+') {
      out.push_back(base + " " + part);
    } else {
      base = part;
      out.push_back(part);
    }
  }
  return out;
}

int main() {
  CHECK(Num(1.1f) == "1.1" && Num(14.0) == "14" && Num(0.55f) == "0.55" && Num(0.0) == "0" && Num(-0.001) == "0");
  CHECK(Times(2.0) == "2x" && Secs(0.193f) == "0.19 s" && Px(170.4) == "170 px" && Pct(0.85f) == "85%");
  CHECK(Frames(kTune.draw_window) == 12);  // the patch notes say "about 12 frames"

  const auto moves = Moves();
  CHECK(Moves(false).size() == moves.size() - 1u);  // the counter's row only while it is on
  CHECK(moves.size() == 14u);
  for (const Move& m : moves) {
    CHECK(!m.input.empty() && !m.name.empty() && !m.what.empty());
    for (const std::string* s : {&m.input, &m.name, &m.cost, &m.what}) {
      CHECK(!Has(*s, "nan") && !Has(*s, "inf") && !Has(*s, ".00") && !Has(*s, "  "));
    }
  }

  // Every number on the page is the one the moves use.
  const auto& t = kTune;
  const Move* draw = Find(moves, "Quickdraw");
  const Move* perfect = Find(moves, "Perfect draw");
  const Move* far = Find(moves, "Distant cut");
  const Move* dash = Find(moves, "Dash cut");
  const Move* blades = Find(moves, "Orbiting blades");
  const Move* awake = Find(moves, "Awakened form");
  const Move* dive = Find(moves, "Draw off a dive kick");
  const Move* taunt = Find(moves, "Taunt");
  CHECK(draw && perfect && far && dash && blades && awake && dive && taunt);
  if (failures) return 1;

  CHECK(Has(draw->what, Secs(t.draw_charge)) && Has(draw->what, Times(t.draw_power) + " his attack") &&
        Has(draw->what, Px(t.draw_reach)) && Has(draw->what, Secs(kChainTime)) && Has(draw->what, "3 draws"));
  CHECK(draw->what.find("0.55 s") != std::string::npos);
  CHECK(Has(perfect->what, Secs(t.draw_window)) && Has(perfect->what, Times(t.draw_perfect_power)) &&
        Has(perfect->what, "(2x a late draw)") && Has(perfect->what, "3 cuts") && Has(perfect->what, Px(t.draw_perfect_reach)) &&
        Has(perfect->what, "+1 focus"));
  CHECK(perfect->cost == "gives 6-10 MP back" && PerfectMpLow() == 6 && PerfectMpHigh() == 10);

  CHECK(far->input == "Y" && far->cost == "10.5 MP");
  CHECK(Has(far->what, Px(t.far_near)) && Has(far->what, Px(t.far_range)) && Has(far->what, Px(t.far_rise)) &&
        Has(far->what, Px(t.far_default)) && Has(far->what, "4 cuts") && Has(far->what, Times(t.far_power)));
  const Move* great = Find(moves, "Great distant cut");
  CHECK(great && great->input == "Hold Y, let go" && great->cost == "18 MP" && Has(great->what, Secs(t.far_charge)) &&
        Has(great->what, Px(t.far_big_width)) && Has(great->what, "7 cuts") && Has(great->what, Times(t.far_big_power)));
  float hardest = 0;
  for (const Beat& b : kFarBeats) hardest = std::max(hardest, b.share);
  CHECK(kFarBeats[std::size(kFarBeats) - 1].share == hardest);  // "the last one hardest"

  CHECK(dash->input == "Left / right + B" && dash->cost == "7 MP");
  CHECK(Has(dash->what, Px(t.dash_speed * t.dash_time)) && Has(dash->what, Secs(t.dash_delay)) &&
        Has(dash->what, "3 cuts") && Has(dash->what, Times(t.dash_power)) && Has(dash->what, "can't be hurt"));

  CHECK(blades->input == "Up + Y or RB" && blades->cost == "16 MP");
  CHECK(Has(blades->what, "4 blades") && Has(blades->what, Secs(t.blade_time)) && Has(blades->what, Times(t.blade_power)) &&
        Has(blades->what, Secs(t.blade_rehit)) && Has(blades->what, Times(t.blade_shot_power)));

  CHECK(awake->input == "B, no direction" && awake->cost == "5 focus, then 6 MP a second");
  CHECK(Has(awake->what, Times(t.awake_power)) && Has(awake->what, Pct(t.awake_charge)) && Has(awake->what, "50% of their MP"));
  const Move* up = Find(moves, "Rising cut");
  CHECK(up && up->input == "Up + B" && up->cost == "7 MP" && Has(up->what, "3 cuts") && Has(up->what, Times(rise::kTune.power)) &&
        Has(up->what, Px(rise::kTune.front)) && Has(up->what, Px(rise::kTop)));
  const Move* ult = Find(moves, "Final Draw");
  CHECK(ult && ult->input == "B, awakened" && ult->cost == "5 bright diamonds");
  CHECK(ult && Has(ult->what, "14 cuts") && Has(ult->what, "7.5x his attack") && Has(ult->what, "230 px") && Has(ult->what, "2 s"));

  CHECK(Has(dive->what, Secs(t.dive_early)) && Has(taunt->what, Secs(kTauntWait)));

  const auto input = InputNotes();
  CHECK(input.size() == 4u && Has(input[0], "up to level 15") && Has(input[1], Secs(t.input_buffer)));
  const auto focus = FocusNotes();
  CHECK(focus.size() == 5u && Has(focus[0], "Up to 5 pips") && Has(focus[1], Secs(t.focus_hold)) &&
        Has(focus[2], Pct(t.focus_power)) && Has(focus[2], Pct(t.focus_perfect)) && Has(focus[3], "5 pips") && Has(focus[4], "5 pay for his ultimate"));

  // Swords: one row per look plus the borrowed ones, with the traits the draw uses.
  const auto swords = Swords();
  CHECK(swords.size() == kSwordLooks + 1u);
  for (uint32_t i = 0; i < kSwordLooks; ++i) {
    CHECK(swords[i].traits.power_pct == kDrawTraits[i].power_pct && swords[i].traits.charge_pct == kDrawTraits[i].charge_pct &&
          swords[i].traits.reach_pct == kDrawTraits[i].reach_pct && swords[i].traits.perfect_mp == kDrawTraits[i].perfect_mp);
  }
  CHECK(swords.back().traits.power_pct == kBorrowedTraits.power_pct && std::string(swords.back().names) == kBorrowedName);

  // Each name on a row is a sword of that look in the patcher (by id), and every one of his 30 swords is named.
  std::ifstream py("mod_workspace/patchers/sorin_gear.py");
  CHECK(py.good());
  if (!py.good()) {
    std::printf("run from the repo root\n");
    return 1;
  }
  std::stringstream text;
  text << py.rdbuf();
  const std::string src = text.str();
  std::map<std::string, uint32_t> ids;
  const std::regex rec(R"re("id":\s*(\d+),[^}\n]*?"name":\s*"([^"]+)")re");
  for (auto it = std::sregex_iterator(src.begin(), src.end(), rec); it != std::sregex_iterator(); ++it) {
    ids[(*it)[2].str()] = static_cast<uint32_t>(std::stoul((*it)[1].str()));
  }
  std::map<uint32_t, int> named;
  for (uint32_t look = 0; look < kSwordLooks; ++look) {
    for (const std::string& name : Expand(kSwordNames[look])) {
      if (name == "Yamato") {
        CHECK(OwnLook(harmony::kYamatoWeaponId) == look);
        continue;
      }
      const auto found = ids.find(name);
      if (found == ids.end()) {
        std::printf("not in sorin_gear.py: %s\n", name.c_str());
        CHECK(found != ids.end());
        continue;
      }
      if (OwnLook(found->second) != look) std::printf("%s (id %u) has look %u, listed under %u\n", name.c_str(), found->second, OwnLook(found->second), look);
      CHECK(OwnLook(found->second) == look);
      ++named[found->second];
    }
  }
  for (uint32_t id = kFirstWeaponId; id < kFirstWeaponId + kWeaponCount; ++id) {
    if (named[id] != 1) std::printf("sword %u named %d times\n", id, named[id]);
    CHECK(named[id] == 1);
  }

  if (failures == 0) std::printf("sorin_movelist_core_test: all passed\n");
  return failures ? 1 : 0;
}
