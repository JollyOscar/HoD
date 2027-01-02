// Offline unit test for the card auras (src/card_aura_core.h). No game files needed.
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/card_aura_core_test.cpp -o card_aura_core_test   (one line)
//   ./card_aura_core_test
// Exit code 0 = every check passed.

#include "card_aura_core.h"

#include <cstdio>
#include <memory>
#include <set>
#include <string>

using namespace harmony::card_aura;

static int g_fail = 0;
#define CHECK_FOR(cond, name)                                                  \
  do {                                                                         \
    if (!(cond)) {                                                             \
      ++g_fail;                                                                \
      std::printf("FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, name, #cond);   \
    }                                                                          \
  } while (0)
#define CHECK(cond) CHECK_FOR(cond, "-")

// A plain figure: 16 x 44 with two legs, and a sword held out to the right.
static void Figure(Shape* s) {
  for (int y = -44; y < 0; ++y) {
    const int half = y < -34 ? 4 : y < -18 ? 8 : 6;
    for (int x = -half; x < half; ++x) {
      if (y < -18 || x < -1 || x > 0) s->Set(x, y, false);
    }
  }
  for (int x = 8; x < 40; ++x) s->Set(x, -26, true);
  s->height = s->MeasureHeight();
  s->key = 1;
  s->eye.ok = true;  // running fast: the trail of the eye reaches past the edge of the canvas
  s->eye.x = 3;
  s->eye.y = -38;
  for (int i = 0; i < Shape::kTrail; ++i) s->eye.trail[static_cast<size_t>(i)] = {-7.0 * i, 2.0 * i};
}

int main() {
  auto shape = std::make_unique<Shape>();
  auto a = std::make_unique<Canvas>(), b = std::make_unique<Canvas>();
  Figure(shape.get());
  CHECK(shape->height == 44.0);
  CHECK(shape->Hidden(kCX + 20, kFeet - 26) && !shape->Body(kCX + 20, kFeet - 26));
  shape->Set(1000, 0, false);  // off the canvas: ignored

  CHECK(kLookCount == 36);
  std::set<int> ids;
  std::set<std::string> names;
  for (const Look& l : kLooks) {
    ids.insert(static_cast<int>(l.id));
    names.insert(l.name);
    CHECK_FOR(FindLook(static_cast<int>(l.id)) == &l && l.picks >= (l.id == Id::kEcho ? 0 : 1) && l.picks <= kMaxPicks, l.name);
    std::set<std::string> picks;
    for (int i = 0; i < l.picks; ++i) picks.insert(l.pick[static_cast<size_t>(i)].name);
    CHECK_FOR(static_cast<int>(picks.size()) == l.picks, l.name);
  }
  CHECK(ids.size() == 36 && names.size() == 36);
  CHECK(!FindLook(0) && !FindLook(3) && !FindLook(23) && !FindLook(46) && !FindLook(255));

  // Rainbow: comes round again, and grey gets a colour
  CHECK(Rainbow(0x3A78EB, 1.0) != 0x3A78EB);
  CHECK(Rainbow(0x3A78EB, 1.0) == Rainbow(0x3A78EB, 1.0 + kRainbowSeconds));
  const Rgb grey = Unpack(Rainbow(0x808080, 1.0));
  CHECK(grey.r != grey.g || grey.g != grey.b);

  for (const Look& l : kLooks) {
    if (l.id == Id::kEcho) continue;  // the game draws it
    auto work = std::make_unique<art::Work>(), work2 = std::make_unique<art::Work>();
    const Colours plain = DefaultColours(l);
    int most = 0, drawn = 0;
    bool moves = false;
    for (int f = 0; f < 80; ++f) {
      Render(l, plain, f * 0.05, *shape, work.get(), a.get());
      int strips = 0;
      bool sane = true;
      Strips(*a, [&](int x0, int x1, int y, int r, int g, int bl, int al) {
        ++strips;
        sane = sane && x0 < x1 && x0 >= -kCX && x1 <= kW - kCX && y >= -kFeet && y < kH - kFeet && std::min({r, g, bl}) >= 0 &&
               std::max({r, g, bl, al}) <= 255 && al > 0;
      });
      CHECK_FOR(sane, l.name);
      most = std::max(most, strips);
      drawn += strips > 0;
      if (f == 0) *b = *a;
      else moves = moves || a->px != b->px;
      // Cut off at the edge of the canvas = a visible rectangle
      bool edge = false;
      for (int x = 0; x < kW; ++x) edge = edge || a->px[static_cast<size_t>(x * 4 + 3)] > 0.02f || a->px[static_cast<size_t>(((kH - 1) * kW + x) * 4 + 3)] > 0.02f;
      for (int y = 0; y < kH; ++y) edge = edge || a->px[static_cast<size_t>(y * kW * 4 + 3)] > 0.02f || a->px[static_cast<size_t>((y * kW + kW - 1) * 4 + 3)] > 0.02f;
      CHECK_FOR(!edge, l.name);
    }
    CHECK_FOR(drawn >= 40 && moves, l.name);  // sparks pause now and then
    CHECK_FOR(most < 2000, l.name);  // 6 players stay under the 65536 corners of one draw list

    // Every picker changes the picture, whichever moment it is looked at
    for (int i = 0; i < l.picks; ++i) {
      Colours other = plain;
      other[static_cast<size_t>(i)] = 0x20E0C0;
      bool changed = false;
      for (int f = 0; f < 80 && !changed; f += 4) {
        Render(l, plain, f * 0.05, *shape, work.get(), a.get());
        Render(l, other, f * 0.05, *shape, work2.get(), b.get());
        changed = a->px != b->px;
      }
      CHECK_FOR(changed, l.name);
    }
    std::printf("%-16s at most %d strips\n", l.name, most);
  }

  // What lies on the ground passes behind the legs, not across them. No look may cover a leg pixel all the time (a ring that
  // stands still), and those with nothing else near the feet never. Blood runes: the front of its lower belt hangs there.
  for (const Look& l : kLooks) {
    auto work = std::make_unique<art::Work>();
    const bool never = l.id == Id::kMoon || l.id == Id::kSkulls || l.id == Id::kStorm || l.id == Id::kClock;
    std::set<int> always;
    for (int f = 0; f < 80; ++f) {
      Render(l, DefaultColours(l), f * 0.05, *shape, work.get(), a.get());
      std::set<int> covered;
      bool near_feet = false;
      for (int y = kFeet - 9; y < kFeet - 1; ++y) {
        for (int x = kCX - 6; x < kCX + 6; ++x) {
          if (!shape->Body(x, y) || a->px[static_cast<size_t>((y * kW + x) * 4 + 3)] <= 0.0f) continue;
          covered.insert(y * kW + x);
          near_feet = near_feet || y >= kFeet - 5 || l.id == Id::kClock;
        }
      }
      if (never) CHECK_FOR(!near_feet, l.name);
      if (f == 0) always = covered;
      else std::erase_if(always, [&](int k) { return !covered.count(k); });
    }
    CHECK_FOR(always.empty() || l.id == Id::kRunes, l.name);
  }

  // The outline is only outside the body
  Render(*FindLook(static_cast<int>(Id::kOutline)), DefaultColours(*FindLook(static_cast<int>(Id::kOutline))), 0.5, *shape,
         std::make_unique<art::Work>().get(), a.get());
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      if (shape->Body(x, y)) CHECK(a->px[static_cast<size_t>((y * kW + x) * 4 + 3)] == 0.0f);
    }
  }

  // The picture on the screen: the newest one not ahead of it, also when the count starts again from 0
  struct Seen {
    uint32_t swap = 0;
  };
  std::array<Seen, kHistory> seen{};
  CHECK(AtSwap(seen, 5) == nullptr);
  for (uint32_t swap = 1; swap <= 12; ++swap) seen[swap % kHistory].swap = swap;
  CHECK(AtSwap(seen, 12)->swap == 12 && AtSwap(seen, 11)->swap == 11 && AtSwap(seen, 40)->swap == 12);
  CHECK(AtSwap(seen, 4) == nullptr);
  seen[0].swap = 0xFFFFFFFFu;
  CHECK(AtSwap(seen, 0)->swap == 0xFFFFFFFFu);
  // An aura goes with the picture its player is in, however long that one stays, and ends soon after the player's last
  CHECK(StillThere(100, 100) && StillThere(100, 101) && StillThere(100, 103) && !StillThere(100, 104) && !StillThere(100, 5000));
  CHECK(StillThere(0xFFFFFFFFu, 1) && !StillThere(101, 100));
  CHECK(Solidity(0xFFFFFFFFu) == 1.0f && Solidity(0xFF000000u) == 0.0f && Solidity(0xFF808080u) > 0.5f && Solidity(0xFF808080u) < 0.51f);

  // An empty shape (nothing read) must not crash
  auto none = std::make_unique<Shape>();
  auto work = std::make_unique<art::Work>();
  for (const Look& l : kLooks) Render(l, DefaultColours(l), 1.0, *none, work.get(), a.get());

  std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
  return g_fail ? 1 : 0;
}
