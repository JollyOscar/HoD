// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_crush_core_test.cpp
#include <cstdio>

#include "sorin_crush_core.h"

using namespace harmony::sorin_crush::core;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}

int main() {
  bool whole = true, count = true, convex = true, gone = true, still = true;
  size_t lo = 9999, hi = 0;
  for (uint32_t seed = 0; seed < 3000; ++seed) {
    const Glass g = Break(seed, 16.0f / 9.0f);
    float area = 0;
    for (const Shard& s : g.shards) {
      area += Area(s.poly);
      for (size_t i = 0; i < s.poly.size(); ++i) {
        const P &a = s.poly[i], &b = s.poly[(i + 1) % s.poly.size()], &c = s.poly[(i + 2) % s.poly.size()];
        convex &= (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) > -1e-4f;
      }
      gone &= PoseAt(s, kPicture).alpha == 0.0f;
      const Pose p = PoseAt(s, kFreeze), q = PoseAt(s, kBreak);
      still &= p.dx == 0.0f && p.dy == 0.0f && std::hypot(q.dx, q.dy) < 0.03f && q.turn == 0.0f && q.alpha == 1.0f;
    }
    whole &= std::fabs(area - 16.0f / 9.0f) < 2e-3f;
    lo = std::min(lo, g.shards.size());
    hi = std::max(hi, g.shards.size());
  }
  count = lo >= 30 && hi <= 260;
  std::printf("  %zu to %zu shards\n", lo, hi);
  Check(whole, "the shards together are exactly the screen");
  Check(convex, "every shard is convex");
  Check(count, "neither a few slabs nor dust");
  Check(still, "the picture stands still between freeze and break");
  Check(gone, "no shard is left at the end");
  Check(kPicture <= kHoldTicks / 60.0f, "over before the crush lets the pair go");
  bool order = true;
  for (int i = 1; i < kCuts; ++i) order &= CutAt(i) > CutAt(i - 1) + kCutDraw;
  Check(order, "one cut after the other");
  Check(ShieldLeft(kHoldTicks / 60.0f) > 0.0f, "still shielded when the pair is let go");
  Check(StrengthFor(Look::kLight, true).extras == 0.0f && StrengthFor(Look::kOff, true).extras == 0.0f, "Light and Off stay calm");
  Check(CutAt(kCuts - 1) + kCutDraw <= kFreeze && kCapture < kFreeze && kFreeze < kBreak, "steps in order");

  float most = 0;
  for (uint32_t seed = 0; seed < 300; ++seed) {
    const Glass g = Break(seed, 16.0f / 9.0f);
    for (float t = 0; t < 3.4f; t += 1.0f / 240) {
      const P s = ShakeAt(g, t);
      if (t < kBreak) most = std::max(most, std::max(std::fabs(s.x), std::fabs(s.y)));
    }
    const P end = ShakeAt(g, kPicture);
    most = std::max(most, std::hypot(end.x, end.y) > 1e-3f ? 1.0f : 0.0f);
  }
  Check(most <= kMaxShake * 0.5f, "the shaken picture always fills the screen, and the shake ends");

  Check(ShieldLeft(0) > kPicture && ShieldLeft(kPicture) > kGrace * 0.99f && ShieldLeft(kPicture + kGrace) == 0.0f &&
            ShieldLeft(NAN) == 0.0f,
        "the shield lasts as long as the picture, plus the grace time");

  // Someone who can be hit never gets a still or solid picture, whatever the setting.
  bool safe = true;
  for (const Look l : {Look::kFull, Look::kLight, Look::kOff}) {
    const Strength s = StrengthFor(l, false);
    safe &= !s.still && s.glass < 0.5f;
  }
  Check(safe && StrengthFor(Look::kFull, true).still && !StrengthFor(Look::kLight, true).still, "who sees how much");

  // Against the game's other crushes: Bloody Cross 130 x 4 hits, Grand Cross 45 x 13.
  float total = 0;
  for (int i = 0; i < kBeats; ++i) total += BeatPower(i);
  Check(total >= 520.0f && total <= 600.0f, "total power among the other crushes");
  Check(std::fabs(HitPower(PowerWith(80, 20), 20, 20, 130) - PowerWith(130, 20)) < 0.01f, "the game's own formula");
  Check(std::fabs(HitPower(PowerWith(160, 20), 20, 20, 130) - PowerWith(260, 20)) < 0.01f, "Hard's doubling kept");
  Check(HitPower(PowerWith(80, 10), 10, 40, 130) > HitPower(PowerWith(80, 10), 10, 10, 130), "STR counts for Sorin");
  Check(HitPower(NAN, 0, 0, 40) == 1.0f && HitPower(0, 50, 50, 40) >= 1.0f, "odd input stays harmless");
  std::printf("%s\n", g_fail ? "FAILED" : "ALL PASS");
  return g_fail ? 1 : 0;
}
