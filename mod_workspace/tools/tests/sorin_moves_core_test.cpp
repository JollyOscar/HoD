// Offline test of Sorin's move rules:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_moves_core_test.cpp
#include <cstdio>
#include <cstdlib>

#include "sorin_fx_art.h"
#include "sorin_ghost_core.h"
#include "sorin_moves_core.h"
#include "sorin_rise_core.h"

using namespace harmony::sorin;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

// Holds for `seconds`, then releases; returns the release result.
static DrawResult HoldFor(float seconds, float dt, const SwordTraits& t = {}, bool awake = false, int* readies = nullptr) {
  DrawCharge d;
  d.Step(true, true, dt, t, awake);
  for (float s = 0; s + dt * 0.5f < seconds; s += dt) {
    if (d.Step(false, true, dt, t, awake) == DrawResult::kReady && readies) ++*readies;
  }
  return d.Step(false, false, dt, t, awake);
}

int main() {
  for (float dt : {1 / 30.0f, 1 / 60.0f, 1 / 144.0f}) {
    int readies = 0;
    CHECK(HoldFor(0.10f, dt) == DrawResult::kNone);
    CHECK(HoldFor(0.50f, dt) == DrawResult::kNone);
    CHECK(HoldFor(0.64f, dt, {}, false, &readies) == DrawResult::kPerfect);
    CHECK(HoldFor(0.72f, dt, {}, false) == DrawResult::kPerfect);  // the window is about 12 frames
    CHECK(readies == 1);
    CHECK(HoldFor(0.90f, dt) == DrawResult::kNormal);
    CHECK(HoldFor(0.54f, dt, {}, true) == DrawResult::kPerfect);  // awakened charges faster
    SwordTraits slow;
    slow.charge = 1.5f;
    CHECK(HoldFor(0.64f, dt, slow) == DrawResult::kNone);
  }
  // After a draw the next charge starts late, also when the button is held right away.
  {
    constexpr float dt = 1.0f / 60.0f;
    DrawCharge d;
    const auto draw = [&](float hold) {
      d.Step(true, true, dt, {}, false);
      for (float t = 0; t < hold; t += dt) d.Step(false, true, dt, {}, false);
      return d.Step(false, false, dt, {}, false);
    };
    CHECK(draw(0.60f) == DrawResult::kPerfect);
    CHECK(draw(0.60f) == DrawResult::kNone);     // still recovering: not charged yet
    CHECK(draw(0.60f) == DrawResult::kPerfect);  // an early release costs no second recovery
    CHECK(draw(0.60f + kTune.draw_recover) == DrawResult::kPerfect);
  }

  DrawCharge idle;
  CHECK(idle.Step(false, true, 0.1f, {}, false) == DrawResult::kNone);  // held without a press: nothing
  CHECK(!idle.charging);

  // Every sword's colours can be told apart from every other's.
  const auto apart = [](Rgb a, Rgb b) { return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b); };
  for (int i = 0; i < kSwords; ++i) {
    for (int j = 0; j < i; ++j) {
      CHECK(apart(kLooks[i].edge, kLooks[j].edge) + apart(kLooks[i].mid, kLooks[j].mid) >= 150);
    }
  }

  for (int look = 0; look < 64; ++look) {
    for (int extra = 0; extra < 4; ++extra) {
      CHECK(PackedLook(PackLook(look, extra)) == look && PackedExtra(PackLook(look, extra)) == extra);
    }
  }

  {  // the effect pictures: file format, how they break up, the counter's own pose
    std::vector<uint8_t> b{'S', 'F', 'X', '1', static_cast<uint8_t>(Piece::kCount)};
    for (int i = 0; i < static_cast<int>(Piece::kCount); ++i) {
      for (const int n : {40, 0, 10, 0, 2, 0, /*run*/ 0, 0, 0, 30, 0, /*run*/ 30, 0, 9, 10, 5}) b.push_back(static_cast<uint8_t>(n));
    }
    FxArt art;
    CHECK(art.Load(b) && art[Piece::kRift].w == 40 && art[Piece::kRift].runs.size() == 2);
    const FxPicture pic = art[Piece::kRift];
    for (const Break how : {Break::kCore, Break::kFront, Break::kCurve}) {
      for (const FxRun& r : pic.runs) {
        CHECK(RunLeft(pic, r, how, 0.0f) == 1.0f && RunLeft(pic, r, how, 1.0f) == 0.0f);
        float last = 1.0f;
        for (int i = 0; i <= 20; ++i) {
          const float left = RunLeft(pic, r, how, static_cast<float>(i) / 20.0f);
          CHECK(left <= last);
          last = left;
        }
      }
    }
    CHECK(AlongCrescent(0.0f, 1.0f) < 0.2f && AlongCrescent(0.6f, 0.0f) > 0.8f);
    b[5 + 6 + 3] = 41;  // a run past the edge of its picture
    CHECK(!art.Load(b) && art[Piece::kRift].runs.empty());
    b[5 + 6 + 3] = 30;
    b.pop_back();
    CHECK(!art.Load(b));
    float perfect = 0.0f, counter = 0.0f;  // his counter's two slashes are worth a perfect draw, in the same box
    for (const Beat& b : kPerfectBeats) perfect += b.share;
    for (const Beat& b : kCounterBeats) counter += b.share;
    CHECK(std::fabs(perfect - counter) < 1e-4f);
    CHECK(std::fabs(std::end(kCounterBeats)[-1].at - std::end(kPerfectBeats)[-1].at) < 1e-4f);
    for (const int dir : {1, -1}) {
      const Rect a = EchoRect(100.0f, 50.0f, dir, 230.0f), c = CounterRect(100.0f, 50.0f, dir, 230.0f);
      CHECK(c.y0 == a.y0 && c.y1 == a.y1 && (dir > 0 ? c.x1 == a.x1 && c.x0 == 102.0f : c.x0 == a.x0 && c.x1 == 98.0f));
    }
    CHECK(FindAnim(kCounterCut) && FindAnim(kCounterCut)->free > 60.0f * kCounterBeats[1].at && !IsDraw(kCounterCut));
  }
  {  // the taunt's ghost: file format and dance
    const uint8_t file[] = {'S', 'G', 'H', '1', 2, 4, 1, 0, 0xFE, 0xC0, 3, 200, 6, 0, 0};
    GhostArt art;
    CHECK(art.Load(file) && art.ticks == 10 && art.frames.size() == 2);
    CHECK(art.frames[0].runs[0].x == -2 && art.frames[0].runs[0].y == -64 && art.frames[0].runs[0].len == 3);
    CHECK(art.At(3.0f) == &art.frames[0] && art.At(4.0f) == &art.frames[1] && art.At(13.0f) == &art.frames[0]);
    CHECK(!art.Load(std::span(file).first(9)) && art.frames.empty() && !art.At(0.0f));
    GhostDance g;
    CHECK(GhostAt(g, 0, 129).x == 0.0f);
    float far = 0;
    for (int i = 0; i < 300; ++i) {
      g.Step(true, 1.0f / 60.0f);
      far = std::max(far, std::fabs(GhostAt(g, 0, 129).x));
    }
    CHECK(far > 60.0f && far <= kGhostWide && !g.Over());
    for (int i = 0; i < 13; ++i) g.Step(false, 1.0f / 60.0f);
    CHECK(g.Over() && GhostAt(g, 0, 129).alpha == 0.0f);
    g.Step(true, 1.0f / 60.0f);
    CHECK(!g.Over() && g.tick < 2.0f);
  }

  Focus f;
  CHECK(!f.Awaken());
  for (int i = 0; i < 9; ++i) f.OnPerfect();
  CHECK(f.pips == kTune.focus_max);
  f.OnHurt();
  CHECK(f.pips == kTune.focus_max - 1);
  CHECK(!f.Awaken());  // it costs all five
  f.OnPerfect();
  CHECK(f.Awaken() && f.awake && f.pips == kTune.focus_max - kTune.focus_awaken && f.bright == 0);
  CHECK(!f.Awaken());
  const int left = f.pips;
  f.OnHurt();
  CHECK(f.bright == 0 && f.pips == left);
  for (int i = 0; i < 9; ++i) f.OnPerfect();
  CHECK(f.pips == left && f.bright == kTune.focus_max);  // awakened, the bright ones fill instead
  f.OnHurt();
  CHECK(f.bright == kTune.focus_max - 1 && f.pips == left);
  f.End();
  CHECK(!f.awake && f.bright == 0);
  f.pips = 1;
  CHECK(f.PerfectPower() > 1.0f && Focus{}.PerfectPower() == 1.0f);
  f.Step(kTune.focus_hold + 0.1f);
  CHECK(f.pips == 0);
  f.Step(100.0f);
  CHECK(f.pips == 0);

  Focus none;
  CHECK(MoveDamage(100, 1.5f, {}, none) == 150);
  CHECK(MoveDamage(0, 1.5f, {}, none) >= 1);
  CHECK(MoveDamage(NAN, 1.5f, {}, none) >= 1);
  CHECK(MoveDamage(1e9f, 2.0f, {}, none) == 9999);
  none.awake = true;
  CHECK(MoveDamage(100, 1.0f, {}, none) == static_cast<int>(100 * kTune.awake_power + 0.5f));

  CHECK(TargetScore(100, 0, 1) >= 0 && TargetScore(100, 0, -1) < 0);
  CHECK(TargetScore(kTune.far_range + 1, 0, 1) < 0 && TargetScore(50, kTune.far_rise + 1, 1) < 0);
  CHECK(TargetScore(100, 0, 1) < TargetScore(200, 0, 1));
  CHECK(TargetScore(NAN, 0, 1) < 0);
  CHECK(TargetScore(5, 0, 1) >= 0 && TargetScore(5, 0, 1) < TargetScore(100, 0, 1));  // right in front of him
  CHECK(TargetScore(-80, 0, 1) >= 0 && TargetScore(-100, 0, 1) < 0);  // he stands in a big one
  CHECK(TargetScore(200, 0, 1) < TargetScore(-20, 0, 1));             // whoever is ahead comes first
  CHECK(TargetScore(700, 0, 1) < 0 && TargetScore(700, 0, 1, true) >= 0 && TargetScore(5, 0, 1, true) < 0);  // the blades fly on

  const Rect l = AheadRect(500, 100, -1, 170, 90), r = AheadRect(500, 100, 1, 170, 90);
  CHECK(l.x0 == 330 && l.x1 == 500 && r.x0 == 500 && r.x1 == 670 && l.y0 == 55 && l.y1 == 145);

  // The flying edge covers every point from the sprite's slash to the full reach, at any frame rate.
  for (const float dt : {1 / 240.0f, 1 / 60.0f, 1 / 30.0f, 0.12f}) {
    for (const bool perfect : {false, true}) {
      const float reach = perfect ? kTune.draw_perfect_reach : kTune.draw_reach;
      float upto = (perfect ? kTune.wave_perfect_from : kTune.wave_from) - kTune.wave_width;
      int frames = 0;
      for (float age = dt; age < 1.0f; age += dt) {
        const Wave w = WaveAt(age, age - dt, reach, perfect);
        if (!w.live) continue;
        ++frames;
        CHECK(w.back <= upto + 0.01f && w.front <= reach + 0.01f && w.front > w.back);
        upto = w.front;
        const Rect a = WaveRect(w, 1000, 50, 1, perfect), b = WaveRect(w, 1000, 50, -1, perfect);
        CHECK(std::fabs(a.x1 - (1000 + w.front)) < 0.01f && std::fabs(b.x0 - (1000 - w.front)) < 0.01f);
      }
      CHECK(frames > 0 && std::fabs(upto - reach) < 0.01f);
    }
  }
  // Moves that cut several times: beats in order, far enough apart for the enemy to be hit by each,
  // over before the move can be used again, and little more than the move's power in all.
  const auto beats = [&](const auto& list, float most) {
    float sum = 0, before = -1;
    for (const Beat& b : list) {
      CHECK(b.at >= before + (before < 0 ? 0.0f : kBeatActive));
      before = b.at;
      sum += b.share;
    }
    CHECK(sum >= 1.0f && sum <= most);
  };
  beats(kFarBeats, 1.12f);
  beats(kDashBeats, 1.12f);
  beats(kFarBigBeats, 1.12f);
  CHECK(kTune.far_delay + LastBeat(kFarBigBeats) + kBeatActive <= kTune.far_big_cooldown);
  CHECK(kTune.far_lead < kTune.far_delay && IsBigFar(kTune.far_big_width) && !IsBigFar(kTune.far_width));
  // The big distant cut gives no more damage for its MP than the quick one, and no more than a little per second.
  {
    const auto sum = [](const auto& list) { float n = 0; for (const Beat& b : list) n += b.share; return n; };
    const float quick = kTune.far_power * sum(kFarBeats), big = kTune.far_big_power * sum(kFarBigBeats);
    CHECK(big / kTune.far_big_mp <= quick / kTune.far_mp);
    CHECK(big / std::max(kTune.far_charge, kTune.far_big_cooldown) <= 1.05f * quick / kTune.far_cooldown);
  }
  // Held distant cut: a tap (even within one frame) is the quick one, a full charge the big one, told once.
  {
    const float dt = 1 / 60.0f;
    FarCharge c;
    CHECK(c.Step(true, false, dt) == FarResult::kQuick && c.Step(false, false, dt) == FarResult::kNone);
    CHECK(c.Step(true, true, dt) == FarResult::kNone);
    int ready = 0;
    for (int i = 0; i < 90; ++i) ready += c.Step(false, true, dt) == FarResult::kReady;
    CHECK(ready == 1 && c.ready && c.Step(false, false, dt) == FarResult::kBig && !c.charging);
    c.Step(true, true, dt);
    c.Cancel();
    CHECK(c.Step(false, true, dt) == FarResult::kNone && c.Step(false, false, dt) == FarResult::kNone);
  }
  // Attack with the stick held to a side: hidden from the game until it is let go; an early release is a swing.
  {
    constexpr float dt = 1.0f / 60.0f;
    RunHold r;
    CHECK(!r.Step(true, true, false, false, false, false, dt) && !r.on);  // standing: the game's own swing
    CHECK(!r.Step(true, true, true, true, false, false, dt) && !r.on);    // the end of a motion: the game's too
    CHECK(!r.Step(true, true, true, false, false, false, dt) && r.on);
    for (int i = 0; i < 12; ++i) CHECK(!r.Step(false, true, false, false, true, false, dt) && r.on);  // he stops: still hidden
    CHECK(r.Step(false, false, true, false, true, false, dt) && !r.on);   // a tap
    CHECK(!r.Step(false, false, true, false, true, false, dt));           // one swing only
    r.Step(true, true, true, false, false, false, dt);
    CHECK(!r.Step(false, false, true, false, true, true, dt));            // the draw comes instead
    r.Step(true, true, true, false, false, false, dt);
    CHECK(!r.Step(false, false, false, false, false, false, dt));         // a hit broke it off
  }
  // In the middle of a move: hidden, and a tap swings after it.
  {
    constexpr float dt = 1.0f / 60.0f;
    RunHold r;
    r.Step(true, true, true, false, false, false, dt, true);
    CHECK(!r.Step(false, false, true, false, true, false, dt, true) && !r.on);
    for (int i = 0; i < 10; ++i) CHECK(!r.Step(false, false, true, false, true, false, dt, true));
    CHECK(r.Step(false, false, false, false, false, false, dt, false));
    CHECK(!r.Step(false, false, false, false, false, false, dt, false));
    for (int pose : {116, 117, 118, 119, 120, 133, 134, 135, 138, 139}) CHECK(KeepsMove(pose));
    for (int pose : {0, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 122, 124, 130, 131, 132, 136, 137, 140, 141, 142, 143}) CHECK(!KeepsMove(pose));
    // The counter's stance loops until the game code ends it; its ending gives way to running and jumping, not to letting go of Down.
    for (int a : {kCounterStand, kCounterAir}) CHECK(IsCounterStance(a) && FindAnim(a)->loop && !IsCounterEnd(a));
    for (int a : {kCounterStandEnd, kCounterAirEnd}) CHECK(IsCounterEnd(a) && !FindAnim(a)->loop && FindAnim(a)->free == 0);
    Pose low;
    low.Play(kCounterStandEnd);
    CHECK(!GivesWay(low, Stance::kCrouch, 0, false) && !GivesWay(low, Stance::kStand, 5, false));
    CHECK(GivesWay(low, Stance::kCrouch, 1, false) && GivesWay(low, Stance::kCrouch, 11, false) && GivesWay(low, Stance::kCrouch, 62, true));
  }
  // A draw let go in a move comes out right after it, as good as it was; then the usual pause before the next charge.
  for (const bool late : {false, true}) {
    constexpr float dt = 1.0f / 60.0f;
    const SwordTraits t;
    DrawCharge c;
    KeptDraw k;
    CHECK(k.Step(c.Step(true, true, dt, t, false), false, c) == DrawResult::kNone);
    int glints = 0;
    const float hold = kTune.draw_charge + (late ? kTune.draw_window + 0.1f : 0.05f);
    for (float s = 0; s < hold; s += dt) glints += k.Step(c.Step(false, true, dt, t, false), false, c) == DrawResult::kReady;
    CHECK(glints == 1);
    CHECK(k.Step(c.Step(false, false, dt, t, false), false, c) == DrawResult::kNone);
    CHECK(k.Step(c.Step(true, true, dt, t, false), false, c) == DrawResult::kNone);  // held again while it waits
    for (int i = 0; i < 20; ++i) CHECK(k.Step(c.Step(false, true, dt, t, false), false, c) == DrawResult::kNone);
    CHECK(k.Step(c.Step(false, true, dt, t, false), true, c) == (late ? DrawResult::kNormal : DrawResult::kPerfect));
    CHECK(std::fabs(c.held + kTune.draw_recover) < 1e-4f && !c.ready && c.charging);
    CHECK(k.Step(c.Step(false, true, dt, t, false), true, c) == DrawResult::kNone);  // once
  }
  // Attack pressed standing still, then the stick: a held button breaks off the swing, a tap does not.
  for (int late = 0; late < 30; ++late) {
    constexpr float dt = 1.0f / 60.0f, length = 0.4f;
    RunHold r;
    r.Step(true, true, false, false, false, false, dt);
    float t = 0;
    int cuts = 0, swings = 0;
    for (int i = 1; i < 60; ++i) {
      t += dt;
      const bool held = i < 40;
      swings += r.Step(false, held, i >= late, false, true, i >= 33, dt);
      if (t < length && r.Cuts(held, i >= late, t, length)) {
        ++cuts;
        CHECK(t >= RunHold::kCutAfter - dt && !r.tap && std::fabs(r.rest - (length - t)) < 1e-4f);
      }
    }
    CHECK(cuts == (static_cast<float>(late) * dt < length - dt ? 1 : 0) || late * dt > length - 2 * dt);
    CHECK(swings == 0);  // he held on: a draw
  }
  {
    constexpr float dt = 1.0f / 60.0f;
    RunHold r;
    r.Step(true, true, false, false, false, false, dt);
    CHECK(!r.Cuts(true, true, 0.05f, 0.4f));   // still a tap
    r.age = 0.12f;
    CHECK(!r.Cuts(false, true, 0.12f, 0.4f) && !r.Cuts(true, false, 0.12f, 0.4f));
    CHECK(r.Cuts(true, true, 0.12f, 0.4f) && r.on && !r.tap);
    // Pressing again at once gives no swing before the old one would have been over.
    float t = 0.12f;
    int swings = 0;
    for (int i = 0; i < 60; ++i) {
      t += dt;
      if (r.Step(i % 6 == 0, i % 6 < 3, true, false, i % 6 > 0, false, dt)) {
        if (!swings) CHECK(t >= 0.4f - dt);
        ++swings;
      }
    }
    CHECK(swings > 0);
  }
  beats(kPerfectBeats, 1.08f);
  CHECK(kTune.far_delay + LastBeat(kFarBeats) + kBeatActive <= kTune.far_cooldown);
  CHECK(kTune.dash_time + kTune.dash_delay + LastBeat(kDashBeats) + kBeatActive <= kTune.dash_cooldown);
  const Rect er = EchoRect(500, 100, 1, 230), el = EchoRect(500, 100, -1, 230);
  CHECK(er.x0 == 500 + kEchoFrom && er.x1 == 730 && el.x1 == 500 - kEchoFrom && el.x0 == 270);
  const Rect sr = SpriteRect(500, 300, 1, 6, -46, 40, 34), sl = SpriteRect(500, 300, -1, 6, -46, 40, 34);
  CHECK(sr.x0 == 506 && sr.x1 == 546 && sr.y0 == 254 && sr.y1 == 288);
  CHECK(sl.x0 == 454 && sl.x1 == 494 && sl.y0 == 254 && sl.y1 == 288);
  for (const SwordLook& look : kLooks) {
    for (uint32_t s = 0; s < 200; ++s) {
      const Mote m = MoteAt(look.spark, s * 13u, 0.1f, 0, 6.28f, 400);
      CHECK(std::isfinite(m.x) && std::isfinite(m.y) && std::hypot(m.x, m.y) < 120 && m.life > 0 && m.life <= 1);
      CHECK(MoteAt(look.spark, s, 2.0f, 0, 6.28f, 400).life == 0);
    }
  }

  float x, y;
  for (int i = 0; i < kBlades; ++i) {
    BladePos(0, 0, 1.3f, i, &x, &y);
    CHECK(std::hypot(x, y) <= kTune.blade_radius + 0.01f);
  }

  Pose pose;
  pose.Play(109);  // perfect draw, then the sheathing flourish when he stands still
  for (int i = 0; i < 22; ++i) pose.Step(1 / 60.0f, true);
  CHECK(pose.id == 110);
  pose.Play(109);
  for (int i = 0; i < 22; ++i) pose.Step(1 / 60.0f, false);
  CHECK(pose.id == 0);
  pose.Play(109, 132);
  for (int i = 0; i < 22; ++i) pose.Step(1 / 60.0f, true);
  CHECK(pose.id == 132);
  for (const int id : kCutChain) CHECK(FindAnim(id) && !FindAnim(id)->loop);
  pose.Play(105);
  for (int i = 0; i < 500; ++i) pose.Step(1 / 60.0f, true);
  CHECK(pose.id == 105 && pose.t < 24.0f);
  const float t_before = pose.t;
  pose.Play(105);
  CHECK(pose.t == t_before);
  pose.Play(3);  // not one of his
  CHECK(pose.id == 0);
  for (const Anim& a : kAnims) CHECK(a.id >= 104 && a.id < kAnimCount && a.ticks > 0);

  // The taunt: the hand goes up, he stays with his face in it, and it comes down from where it is.
  {
    Pose p;
    p.Play(kTauntUp);
    for (int i = 0; i < 64; ++i) p.Step(1 / 60.0f, true);
    CHECK(p.id == kTauntUp && IsTaunt(p.id));
    for (int i = 0; i < 300; ++i) p.Step(1 / 60.0f, true);
    CHECK(p.id == kTauntAnim && IsTaunt(p.id));
    LowerHand(&p);
    CHECK(p.id == kTauntDown && p.t == 0.0f && !IsTaunt(p.id));
    for (int i = 0; i < 20; ++i) p.Step(1 / 60.0f, true);
    CHECK(p.id == 0);
    p.Play(kTauntUp);
    p.t = 5;
    LowerHand(&p);  // let go on the way up: only the last ticks of the way down
    CHECK(p.id == kTauntDown && p.t == 11.0f);
    p.Play(kTauntUp);
    CHECK(!GivesWay(p, Stance::kMove, kGameTaunt, false) && GivesWay(p, Stance::kMove, 1, false));
    CHECK(!KeepsMove(kTauntUp) && !KeepsMove(kTauntDown));
  }

  // The end of a move gives way to what he does next.
  {
    const auto at = [](int id, float ticks) { Pose p; p.Play(id); p.t = ticks; return p; };
    CHECK(!GivesWay(at(117, 5), Stance::kStand, 1, false));   // the dash cut is still landing
    CHECK(GivesWay(at(117, 15), Stance::kMove, 1, false));    // then he runs on
    CHECK(!GivesWay(at(117, 25), Stance::kMove, 0, false));   // standing still: the whole flourish
    CHECK(!GivesWay(at(117, 25), Stance::kMove, kRunStop, false));
    CHECK(!GivesWay(at(119, 20), Stance::kStand, kGameTaunt, false));  // Up is still held from Up + Y
    CHECK(GivesWay(at(118, 16), Stance::kStand, 11, false));  // jumps
    CHECK(!GivesWay(at(118, 30), Stance::kAir, 9, false));    // used in the air: goes on until he lands
    CHECK(GivesWay(at(118, 30), Stance::kAir, 13, false));
    CHECK(GivesWay(at(117, 1), Stance::kStand, 62, true));    // a normal swing must be seen at once
    CHECK(!GivesWay(at(109, 7), Stance::kStand, 62, true));   // but a draw's own hit comes first
    CHECK(GivesWay(at(109, 8), Stance::kStand, 62, true));
    CHECK(!GivesWay(at(105, 500), Stance::kStand, 1, true));  // loops are the caller's business
    CHECK(StanceOf(39) == Stance::kAir && StanceOf(40) == Stance::kAir && StanceOf(23) == Stance::kCrouch);
    for (const Anim& a : kAnims) CHECK(a.free < a.ticks && (!IsDraw(a.id) || a.free >= 8));
  }

  // An attack that ran before a pose goes on after it; anything else starts from its top.
  {
    Under u;
    u.See(22, false, 0);
    u.See(22, false, 9);
    for (int i = 0; i < 14; ++i) {
      u.See(22, true, 3);  // the pose's own ticks don't count
      u.Step(1 / 60.0f);
    }
    CHECK(std::abs(u.Resume(22, 42) - 23) <= 1);
    CHECK(u.Resume(22, 20) == 19);
    u.See(62, true, 0);  // a swing began under the pose
    CHECK(u.Resume(62, 36) == -1);
    u.See(22, true, 0);  // and a second slide after it is a new one
    CHECK(u.Resume(22, 42) == -1);
    u.See(40, false, 9);  // a dive kick bounces: the jump begins under his back flip and goes on after it
    u.See(40, true, 0);
    u.See(11, true, 0);
    for (int i = 0; i < 33; ++i) u.Step(1 / 60.0f);
    CHECK(std::abs(u.Resume(11, 42) - 33) <= 1);
    u.See(1, false, 5);
    CHECK(u.Resume(1, 56) == -1);
  }

  // Dive kick: a draw waits for its end, and the bounce makes the moment come again.
  {
    const SwordTraits t;
    const float dt = 1 / 60.0f;
    const auto dive = [&](int release_at, bool bounce, int after, DrawResult* on_bounce) {
      DrawCharge c;
      DiveDraw v;
      c.Step(true, true, dt, t, false);
      for (int i = 0; i < 60; ++i) c.Step(false, true, dt, t, false);  // ready long ago
      for (int i = 0; i < 20; ++i) {
        CHECK(v.Step(true, false, c.Step(false, i < release_at, dt, t, false), c, t, false, dt) == DrawResult::kNone);
      }
      const bool held = release_at >= 20;
      DrawResult r = v.Step(false, bounce, c.Step(false, held && after > 0, dt, t, false), c, t, false, dt);
      if (on_bounce) *on_bounce = r;
      for (int i = 1; i <= after; ++i) r = v.Step(false, false, c.Step(false, i < after, dt, t, false), c, t, false, dt);
      return r;
    };
    DrawResult first;
    CHECK(dive(99, true, 6, &first) == DrawResult::kPerfect && first == DrawResult::kReady);
    CHECK(dive(99, true, 14, nullptr) == DrawResult::kNormal);  // too late
    CHECK(dive(99, true, 0, nullptr) == DrawResult::kPerfect);  // on the very hit
    CHECK(dive(17, true, 0, nullptr) == DrawResult::kPerfect);  // just before it
    CHECK(dive(5, true, 0, nullptr) == DrawResult::kNormal);
    CHECK(dive(17, false, 0, nullptr) == DrawResult::kNormal);  // landed without a hit
    CHECK(dive(99, false, 6, &first) == DrawResult::kNormal && first == DrawResult::kNone);
    DrawCharge c;  // not ready: the bounce gives nothing
    DiveDraw v;
    c.Step(true, true, dt, t, false);
    v.Step(true, false, DrawResult::kNone, c, t, false, dt);
    CHECK(v.Step(false, true, c.Step(false, true, dt, t, false), c, t, false, dt) == DrawResult::kNone && !c.ready);
  }

  // A skill pressed a moment too early.
  {
    Pressed p;
    CHECK(!p.Waits());
    p.Press(true);
    for (int i = 0; i < 8; ++i) p.Step(1 / 60.0f);
    CHECK(p.Waits() && p.up && p.Use() && !p.Waits());
    p.Press(false);
    for (int i = 0; i < 10; ++i) p.Step(1 / 60.0f);
    CHECK(!p.Waits() && !p.up);
  }

  // His counter turns to what hit him, not for the middle of something big he stands in.
  CHECK(CounterSide(50, 1) == 1 && CounterSide(-50, 1) == -1 && CounterSide(-20, 1) == 1 && CounterSide(50, -1) == 1 && CounterSide(0, -1) == -1);

  // B: what a press becomes.
  {
    using What = SkillPress::What;
    const float t = 1 / 60.0f;
    const auto wait = [&](SkillPress& p, int steps, bool up = false, bool side = false) {
      for (int i = 0; i < steps; ++i) p.Step(t), p.See(up, side, false);
    };
    SkillPress p;
    p.Press(false, 1, false, false);
    CHECK(p.Which() == What::kDash);  // with a side: at once
    p.Press(true, -1, false, false);
    CHECK(p.Which() == What::kDash);  // a side counts more than Up
    p.Press(true, 0, false, false);
    CHECK(p.Which() == What::kUp);
    p.Use();
    p.Press(false, 0, false, true);  // in the air the stick has less time
    CHECK(p.Which() == What::kWait);
    wait(p, 3);
    CHECK(p.Which() == What::kPlain);
    p.Use();
    p.Press(true, 0, false, true);
    CHECK(p.Which() == What::kUp);
    p.Use();
    p.Press(false, 0, true, true);
    CHECK(p.Which() == What::kDown);
    p.Press(false, 1, true, true);
    CHECK(p.Which() == What::kDash);  // down and to a side: in the air the side
    p.Press(false, 1, true, false);
    CHECK(p.Which() == What::kDown);  // on the ground he crouches
    p.Use();
    p.Press(false, 0, false, false);
    p.Step(t), p.See(false, 0, true);  // Down a moment after B
    CHECK(p.Which() == What::kDown);
    p.Use();
    p.Press(false, -1, false, false);  // pressed in a move that lasts: still there after it, with the side held then
    for (int i = 0; i < 20; ++i) p.Step(t), p.See(true, 1, true);
    CHECK(rise::kEndTick <= 20 && p.Waits() && p.Which() == What::kDash && p.side == -1);
    CHECK(kTune.dash_time < kTune.skill_buffer);
    for (int i = 0; i < 3; ++i) p.Step(t);
    CHECK(!p.Waits());  // but not for ever
    p.Use();
    p.Press(false, 0, false, false);
    CHECK(p.Which() == What::kWait);  // alone: waits for the stick
    wait(p, 5);
    CHECK(p.Which() == What::kWait);
    wait(p, 1);
    CHECK(p.Waits() && p.Which() == What::kPlain);
    p.Use();
    p.Press(false, 0, false, false);
    wait(p, 4);
    wait(p, 1, false, true);  // the side comes late
    CHECK(p.Which() == What::kDash);
    wait(p, 1);  // and is let go again
    CHECK(p.Which() == What::kDash);
    p.Use();
    p.Press(false, 0, false, false);
    wait(p, 2, true);
    CHECK(p.Which() == What::kUp);
    p.Use();
    p.Press(false, 0, false, false);
    wait(p, 3);
    CHECK(!p.twice);
    p.Press(false, 0, false, false);  // a very fast second press
    CHECK(p.twice && p.Which() == What::kPlain);
    p.Use();
    p.Press(false, 0, false, false);
    CHECK(!p.twice);
    p.Use();
    p.Press(false, 0, false, false);  // 30 FPS
    for (int i = 0; i < 4 && p.Which() == What::kWait; ++i) p.Step(1 / 30.0f);
    CHECK(p.Waits() && p.Which() == What::kPlain);
  }

  // Awakened aura: burns up, trails when he runs, swings past him when he stops, then settles.
  Aura au;
  for (int i = 0; i < 60; ++i) au.Step(100, 200, true, 1 / 60.0f);
  CHECK(au.level == 1.0f && std::fabs(au.j[Aura::kJoints - 1].x - 100) < 0.01f);
  float px = 100;
  for (int i = 0; i < 60; ++i) au.Step(px += 3.0f, 200, true, 1 / 60.0f);
  const float feet_lag = px - au.j[0].x, tip_lag = px - au.j[Aura::kJoints - 1].x;
  CHECK(tip_lag > 8.0f && tip_lag > 2.0f * feet_lag && tip_lag <= Aura::kMaxLag);
  CHECK(px - au.j[4].x < 10.0f);  // round his head it stays on him
  float past = 0;
  for (int i = 0; i < 180; ++i) {
    au.Step(px, 200, true, 1 / 60.0f);
    past = std::max(past, au.j[Aura::kJoints - 1].x - px);
  }
  CHECK(past > 1.0f && std::fabs(au.j[Aura::kJoints - 1].x - px) < 0.5f);
  for (int i = 0; i < 12; ++i) au.Step(px += 25.0f, 200, true, 1 / 12.0f);  // slow PC: stays stable
  for (int i = 0; i < Aura::kJoints; ++i) CHECK(std::fabs(au.j[i].x - px) <= Aura::kMaxLag + 0.01f);
  au.Step(px + 5000, 200, true, 1 / 60.0f);  // warped: no streak across the room
  CHECK(std::fabs(au.j[Aura::kJoints - 1].x - (px + 5000)) < 0.01f);
  for (int i = 0; i < 60; ++i) au.Step(px, 200, false, 1 / 60.0f);
  CHECK(au.level == 0.0f);

  // Only a hit that took HP counts (bugs: teammates' presses stopped his draw, focus pips vanished).
  CHECK(HitLanded(30.0, 200.0f, 170.0f));
  CHECK(!HitLanded(30.0, 200.0f, 200.0f));   // turned away: blinking after a hit, a teammate's swing
  CHECK(!HitLanded(0.0, 200.0f, 170.0f));    // no damage asked for
  CHECK(!HitLanded(-20.0, 170.0f, 190.0f));  // a heal
  CHECK(HitLanded(30.0, -1.0f, 170.0f));     // HP unreadable: as before
  CHECK(HitLanded(30.0, 200.0f, -1.0f));
  CHECK(HurtStopsDraw(true, 0.0f) && HurtStopsDraw(true, kHurtAfterHit));
  CHECK(!HurtStopsDraw(true, kHurtAfterHit + 0.1f) && !HurtStopsDraw(false, 0.0f));

  View v;
  v.cam_x = 1000; v.cam_y = 500;
  v.win_w = 1280; v.win_h = 720;
  CHECK(std::fabs(v.X(1960) - 640) < 0.01f && std::fabs(v.Y(1040) - 360) < 0.01f);
  v.win_h = 800;  // letterboxed: 40 px bars
  CHECK(std::fabs(v.Y(500) - 40) < 0.01f);
  // Fitted into the game's picture, not the window: a 16:9 picture pillarboxed on 3440x1440.
  View p;
  p.cam_x = 1000; p.cam_y = 500;
  p.win_x = 440; p.win_y = 0; p.win_w = 2560; p.win_h = 1440;
  CHECK(std::fabs(p.X(1000) - 440) < 0.01f && std::fabs(p.X(1960) - 1720) < 0.01f && std::fabs(p.Y(1040) - 720) < 0.01f);
  v.zoom = 0;
  CHECK(!v.Valid());

  std::printf(fails ? "%d FAILED\n" : "sorin_moves_core: all passed\n", fails);
  return fails != 0;
}
