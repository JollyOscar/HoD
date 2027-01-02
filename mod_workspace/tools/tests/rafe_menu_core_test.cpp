// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/rafe_menu_core_test.cpp
#include "rafe_menu_core.h"
#include "rafe_text.h"
#include "sorin_skills_core.h"

#include <cstdio>
#include <set>
#include <string>

using namespace harmony::rafe_menu;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static bool Fits(const char* text) {  // two lines of up to 33 letters, plain ones: the game's font has no others here
  int lines = 1, len = 0;
  for (const char* c = text; *c; ++c) {
    if (*c == '\n') { ++lines; len = 0; continue; }
    if (++len > 33 || *c < 32 || *c > 126) return false;
  }
  return lines <= 2;
}

int main() {
  // what stands where: today's cards, then all of them
  int have[kCards] = {3, 1, 0, 0, 1, 1, 0};
  const auto level = [&](int card) { return have[card]; };
  CHECK(CardInSlot(8, kFlame, level) == CardOf(kMagician) && CardInSlot(10, kFlame, level) == CardOf(kChariot));
  CHECK(CardInSlot(9, kFlame, level) == -1 && CardInSlot(11, kFlame, level) == -1);
  CHECK(CardInSlot(12, kFrost, level) == CardOf(kFrost) && CardInSlot(12, kStorm, level) == -1 && CardInSlot(12, kNoSuit, level) == -1);
  CHECK(CardInSlot(7, kFlame, level) == -1 && CardInSlot(13, kFlame, level) == -1);
  CHECK(NextSuit(kFlame, level) == kFrost && NextSuit(kFrost, level) == kFlame && NextSuit(kNoSuit, level) == kFlame);
  have[CardOf(kFrost)] = 0;
  CHECK(NextSuit(kFlame, level) == kFlame);
  have[CardOf(kFrost)] = have[CardOf(kStorm)] = 1;
  CHECK(NextSuit(kFrost, level) == kStorm && NextSuit(kStorm, level) == kFlame);
  CHECK(BarOf(0) < 0.0f && BarOf(1) == 0.0f && BarOf(5) == 0.5f && BarOf(9) == 1.0f && BarOf(20) == 1.0f);

  // his subweapon: its row, the slot it is worn in, the row whose list the game opens for that slot
  CHECK(harmony::sorin_skills::kRowSlots[kSubweaponRow] == kSubweaponRowSlot && harmony::sorin_skills::kRowSlots[kRowOfItsList] == kSubweaponSlot);
  CHECK(kSubweaponSlot >= kFirstSlot && kSubweaponSlot < kFirstSlot + kSlots && kSubweaponRowSlot == kFirstSlot + kSlots);

  // ids: nobody else's, and there and back
  std::set<uint32_t> cells, texts;
  for (int card = 0; card < kCards; ++card) {
    CHECK(CardOfGid(GidOf(card)) == card && harmony::sorin_skills::SkillOfGid(GidOf(card)) == harmony::sorin_skills::kNone);
    CHECK(cells.insert(CellOf(card)).second && CellOf(card) > 36u && CellOf(card) < harmony::sorin_skills::kFirstCell);
    CHECK(CardText(NameId(card) >> 22, (NameId(card) >> 16) & 63u, NameId(card) & 0xFFFFu) == kInfo[card].name);
    for (int s = 0; s < kSuits; ++s) {
      const uint32_t id = DescId(card, static_cast<Suit>(s));
      const char* text = CardText(id >> 22, (id >> 16) & 63u, id & 0xFFFFu);
      CHECK(text && Fits(text));
      CHECK(texts.insert(id).second);
      if (Is(ArcanaOfCard(card))) CHECK(text == kPairText[card][s] && std::string(text).find(kInfo[CardOf(static_cast<Suit>(s))].name) != std::string::npos);
      CHECK(harmony::sorin_skills::TextOfParts(id >> 22, (id >> 16) & 63u, id & 0xFFFFu) == nullptr);
    }
    // the icon: opaque card in the middle, nothing at the edge
    const auto icon = SheetIcon(card);
    CHECK(icon.cell == CellOf(card) && icon.art[0] == 0 && icon.art[8 * 16 + 8] != 0 && icon.art[15 * 16 + 15] == 0);
  }
  CHECK(CardOfGid(0) == -1 && CardOfGid(2161 + 19) == -1 && CardOfGid(2161 + 27) == -1 && GidOf(-1) == 0u);
  CHECK(CardText(41u << 4, 13u, 7u) == nullptr && CardText(41u << 4, 14u, 7u << 4) == nullptr && CardText(41u << 4, 14u, 3u) == nullptr);
  CHECK(CardText(0u, 13u, 0u) == nullptr);

  // his name without the Fuma DLC, and his first whip
  CHECK(TextOfParts(16u << 4, 6u, 2u) == kFullName && TextOfParts(16u << 4, 6u, 1u) == nullptr);
  uint8_t def[4 + 144 + 140] = {0, 0, 0, 2};
  def[4 + 3] = 12, def[4 + 137] = 1;                      // Sorin, one mastery entry
  uint8_t* his = def + 4 + 144;
  his[3] = 13, his[44 + 2] = kStartWhipGid >> 8, his[44 + 3] = kStartWhipGid & 0xFF;
  CHECK(!GiveSpareWhip(def, 100) && GiveSpareWhip(def, sizeof def) && (his[46] << 8 | his[47]) == kSpareWhipGid && !GiveSpareWhip(def, sizeof def));

  if (!failures) std::puts("rafe_menu_core: ok");
  return failures != 0;
}
