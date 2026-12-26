// Offline unit test for Sorin's leveling skills (src/sorin_skills_core.h).
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/sorin_skills_core_test.cpp -o sorin_skills_core_test   (one line)
// Exit code 0 = every check passed. With a file name it also writes the icons there (.ppm, 8x).

#include "sorin_moves_core.h"
#include "sorin_skills_core.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace harmony::sorin_skills;

static int g_fail = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      ++g_fail;                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                               \
  } while (0)

int main(int argc, char** argv) {
  // Ids are in players' saves: these must never change.
  CHECK(IdOf(kDash) == 40 && IdOf(kAwaken) == 41 && IdOf(kDistant) == 42 && IdOf(kBlades) == 43 && IdOf(kCounter) == 44 && IdOf(kRising) == 45);
  CHECK(GidOf(kDash) == 2201);
  CHECK(IdOf(static_cast<Skill>(kSkills - 1)) < 50);  // entries per character in the save
  for (int i = 0; i < kSkills; ++i) {
    const Skill s = static_cast<Skill>(i);
    CHECK(SkillOfGid(GidOf(s)) == s && SkillOfId(kCategory, IdOf(s)) == s && SkillOfId(5, IdOf(s)) == kNone);
  }
  CHECK(SkillOfGid(0) == kNone && SkillOfGid(GidOf(kDash) - 1) == kNone && SkillOfGid(GidOf(kDash) + kSkills) == kNone);
  CHECK(SkillOfGid(0xFFFFFFFFu) == kNone);

  // Levels
  const uint32_t t[8] = {10, 20, 40, 80, 160, 320, 640, 1280};
  CHECK(LevelOf(0, t) == 1 && LevelOf(9, t) == 1 && LevelOf(10, t) == 2 && LevelOf(1279, t) == 8 && LevelOf(1280, t) == 9);
  CHECK(LevelOf(0xFFFFFFFFu, t) == harmony::skill_levels::kGameMax);
  CHECK(Power(1) == kPowerFirst && std::fabs(Power(kMaxLevel) - kPowerTop) < 1e-5f && Power(6) < 1.0f && Power(7) > 1.0f && Drain(1) == 1.0f && Power(0) == Power(1) && Power(99) == Power(kMaxLevel) && Drain(99) == Drain(kMaxLevel));
  for (int l = 2; l <= kMaxLevel; ++l) CHECK(Power(l) > Power(l - 1) && Drain(l) < Drain(l - 1) && Drain(l) > 0.5f);

  // Past 9 the levels are skill_levels': it must know exactly these ids.
  for (uint32_t id = 0; id < 50; ++id) CHECK(harmony::skill_levels::Has(kSorin, kCategory, id) == (SkillOfId(kCategory, id) != kNone));
  CHECK(harmony::skill_levels::GidOf({kCategory, IdOf(kDash)}) == GidOf(kDash) && harmony::skill_levels::CategoryOfKind(kXpKind) == kCategory);

  // Buttons: 8 B, 9 Up + B, 10 Forward + B, 11 Down + B, 12 RB
  CHECK(SkillInSlot(8, true) == kAwaken && GidOf(SkillInSlot(9, true)) == 0u && SkillInSlot(10, true) == kDash);
  int skill_rows = 0;
  for (uint32_t row = 0; row < 8; ++row) skill_rows += IsSkillSlot(SlotOfRow(row));
  CHECK(skill_rows == 5 && !IsSkillSlot(SlotOfRow(0)) && !IsSkillSlot(SlotOfRow(3)) && SlotOfRow(2) == 12 && !IsSkillSlot(SlotOfRow(99)));
  CHECK(SkillInSlot(11, true) == kCounter && SkillInSlot(11, false) == kDash && SkillInSlot(12, false) == kBlades);
  CHECK(SkillInSlot(7, true) == kNone && SkillInSlot(13, true) == kNone);

  // Texts: found through the way the game splits an id, and short enough for its boxes
  for (int i = 0; i < kSkills; ++i) {
    for (const bool name : {true, false}) {
      const uint32_t id = TextId(static_cast<Skill>(i), name);
      CHECK(TextOfParts(id >> 22, id >> 16 & 63u, id & 0xFFFFu) == (name ? kInfo[i].name : kInfo[i].text));
    }
    CHECK(std::strlen(kInfo[i].name) <= 16);
    const std::string text = kInfo[i].text;
    const size_t cut = text.find('\n');
    CHECK(cut != std::string::npos && cut <= 34 && text.size() - cut - 1 <= 34);
  }
  CHECK(!TextOfParts(0, kNameText, 0) && !TextOfParts(kTextPackage << 4, kNameText, kSkills) && !TextOfParts(kTextPackage << 4, 1, 0));

  // Icons: own cells of the 128 pixel high sheet, every letter has a colour, and a cell in use is left alone
  std::vector<uint8_t> sheet(kSubSheetFile);
  std::memcpy(sheet.data(), "DDS ", 4);
  harmony::icon_sheet::Patcher p({SheetIcon(kDash), SheetIcon(kAwaken), SheetIcon(kDistant), SheetIcon(kBlades),
                                    SheetIcon(kCounter), SheetIcon(kRising)});
  sheet[harmony::icon_sheet::PixelOffset(CellOf(kBlades), 5)] = 0xFF;
  p.OnRead(0, sheet.data(), kSubSheetFile);
  for (int i = 0; i < kSkills; ++i) {
    const Skill s = static_cast<Skill>(i);
    CHECK(harmony::icon_sheet::PixelOffset(CellOf(s), 255) < kSubSheetFile && CellOf(s) >= 64);
    CHECK(p.Drawn(CellOf(s)) == (s != kBlades));
    const auto icon = SheetIcon(s);
    for (size_t k = 0; k < icon.art.size(); ++k) CHECK((icon.art[k] != 0) == (kArt[i][k / 16][k % 16] != '.'));
  }

  if (argc > 1) {
    FILE* f = std::fopen(argv[1], "wb");
    std::fprintf(f, "P6 %d 128 255\n", 128 * kSkills);
    for (int y = 0; y < 128; ++y) {
      for (int x = 0; x < 128 * kSkills; ++x) {
        const uint16_t v = SheetIcon(static_cast<Skill>(x / 128)).art[static_cast<size_t>(y / 8 * 16 + x % 128 / 8)];
        const uint8_t rgb[3] = {static_cast<uint8_t>(v ? (v >> 10 & 31) * 8 : 40), static_cast<uint8_t>(v ? (v >> 5 & 31) * 8 : 40),
                                static_cast<uint8_t>(v ? (v & 31) * 8 : 60)};
        std::fwrite(rgb, 1, 3, f);
      }
    }
    std::fclose(f);
  }
  std::printf(g_fail ? "%d checks failed\n" : "ok\n", g_fail);
  return g_fail != 0;
}
