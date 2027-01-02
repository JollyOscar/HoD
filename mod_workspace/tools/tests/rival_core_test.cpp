// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/rival_core_test.cpp
#include <cstdio>
#include <initializer_list>
#include <set>

#include "rival_core.h"

using namespace harmony::rival;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}

int main() {
  constexpr float kDt = 1.0f / 60.0f;
  {
    Brain b;
    Check(b.Step({200.0f}, kDt).held == kRight && b.Step({-200.0f}, kDt).held == kLeft, "walks towards the player");
  }
  for (const float dx : {10.0f, -10.0f}) {
    Brain b;
    int swings = 0, subs = 0, skills = 0;
    uint32_t before = 0;
    bool faced = true;
    for (int i = 0; i < 60 * 20; ++i) {
      const Pad p = b.Step({dx}, kDt);
      swings += (p.pressed & kAttack) != 0u, subs += (p.pressed & kSub) != 0u, skills += (p.pressed & kSkill) != 0u;
      if (p.pressed) faced &= before == (dx < 0.0f ? kLeft : kRight);
      before = p.held;
    }
    Check(swings + subs + skills >= 16 && swings + subs + skills <= 22, "about one attack a second beside the player");
    Check(swings > 3 * subs - 3 && subs >= 1 && skills >= 1, "mostly its weapon, sometimes its skills");
    Check(faced, "turns to the player before each attack");
  }
  {
    Brain b;
    uint32_t pressed = 0;
    for (int i = 0; i < 600; ++i) pressed |= b.Step({300.0f, 0.0f, 2.0f}, kDt).pressed;
    Check(pressed == 0u, "far away and moving: no swing, no jump");
    for (int i = 0; i < 30; ++i) pressed |= b.Step({300.0f, 0.0f, 0.0f}, kDt).pressed;
    Check(pressed == kJump && !b.Lost(), "jumps when something is in its way");
    for (int i = 0; i < 60 * 6; ++i) b.Step({300.0f, 0.0f, 0.0f}, kDt);
    Check(b.Lost(), "gives up on a way that stays shut");
    b.Found();
    Check(!b.Lost(), "and starts anew");
  }
  {
    Brain up, down;
    uint32_t u = 0, d = 0, held = 0;
    for (int i = 0; i < 30; ++i) {
      u |= up.Step({20.0f, -100.0f}, kDt).pressed;
      const Pad p = down.Step({20.0f, 100.0f}, kDt);
      d |= p.pressed, held |= p.held;
    }
    Check(u == kJump && d == kJump && (held & kDown), "jumps up to the player, and down through a platform; no swing past them");
    for (int i = 0; i < 60 * 5; ++i) up.Step({20.0f, -400.0f}, kDt);
    Check(up.Lost(), "far above is out of reach");
  }
  for (const float reach : {30.0f, 36.0f, 88.0f}) {  // a player who stands still: every swing starts at a distance where it hits
    Brain b(reach);
    float x = 2.0f, moved = 0.0f;
    int swings = 0;
    bool far_enough = true, faced = true;
    uint32_t before = 0;
    for (int i = 0; i < 60 * 20; ++i) {
      const Pad p = b.Step({x, 0.0f, moved}, kDt);
      if (p.pressed & (kAttack | kSub | kSkill)) ++swings, far_enough &= std::fabs(x) >= 12.0f && std::fabs(x) <= reach, faced &= before == (x < 0.0f ? kLeft : kRight);
      before = p.held;
      moved = (p.held & kRight) ? 2.0f : (p.held & kLeft) ? -2.0f : 0.0f;
      x -= moved;
    }
    Check(swings >= 11 && far_enough && faced, "keeps a little distance and faces the player");
  }
  {
    Check(MaxHp(1200.0f) == 360.0f && MaxHp(0.0f) == kRules.least_hp, "HP from the boss's");
    Check(DamageTo(5.0f, 1000.0f) == 40.0f && DamageTo(90.0f, 1000.0f) == 90.0f, "a weak weapon still gets there");
    bool rises = true;
    for (int t = 1; t < 4; ++t) rises &= HitShare(t) > HitShare(t - 1);
    Check(rises && HitShare(9) == HitShare(3) && HitShare(-1) == HitShare(0), "hits harder on every difficulty");
  }
  {
    std::set<int> seen;
    bool fine = true;
    for (uint32_t s = 0; s < 500; ++s) {
      const int c = Pick(s, 0xFFFu, 2);
      fine &= c >= 1 && c <= 12 && c != 2 && c == Pick(s, 0xFFFu, 2);
      seen.insert(c);
      fine &= Wait(s) >= kRules.first_wait && Wait(s) <= kRules.first_wait + kRules.more_wait;
    }
    Check(fine && seen.size() == 11, "every other character comes, never the player's own; the same seed gives the same one");
    Check(Pick(7, 1u << 4, 0) == 5 && Pick(7, 1u << 4, 5) == 0 && Pick(7, 0, 0) == 0, "only who is there");
    // A room: one game has every DLC, the other only Julius. Both pick from what the host sends.
    const uint16_t host = kWholeCast, guest = kNoDlcCast | Bit(4), shared = SharedCast(host, {guest}, 1);
    bool differs = false, there = true;
    std::set<int> came;
    for (uint32_t s = 0; s < 500; ++s) {
      differs |= Pick(s, host, 0) != Pick(s, guest, 0);
      const int c = Pick(s, shared, 0);
      there &= c != 0 && (host & guest & Bit(c)) != 0;
      came.insert(c);
    }
    Check(differs, "each picking from its own characters goes wrong");
    Check(shared == guest && there && came.size() == 7, "with the shared ones both have whoever comes, and all of them can");
    Check(SharedCast(guest, {host}, 1) == shared, "whoever hosts");
    Check(SharedCast(kWholeCast, {kWholeCast, kWholeCast}, 2) == kWholeCast, "everybody has everything: the whole cast");
    Check(SharedCast(kWholeCast, {kWholeCast}, 2) == kNoDlcCast && SharedCast(kWholeCast, {}, 1) == kNoDlcCast, "one hasn't answered: no DLC");
    Check(SharedCast(kWholeCast, {kWholeCast, guest}, 1) == guest, "one who has just left only makes it smaller");
    Check(StageId(9, 4) == StageId(9, 4) && StageId(9, 4) != StageId(9, 5) && StageId(9, 4) != StageId(10, 4), "a stage's name");
  }
  {
    Duel d;
    d.Start(1.0f);
    for (int i = 0; i < 59; ++i) d.Step(kDt, false, true, 1200.0f);
    Check(d.phase() == Phase::kWaiting, "waits");
    for (int i = 0; i < 5; ++i) d.Step(kDt, false, false, 1200.0f);
    Check(d.phase() == Phase::kWaiting, "and for a place to stand");
    d.Step(kDt, false, true, 1200.0f);
    Check(d.phase() == Phase::kHere && d.hp() == 360.0f, "comes");
    d.Hurt(359.0f);
    Check(d.phase() == Phase::kHere && !d.beaten(), "still there with 1 HP");
    d.Hurt(5.0f);
    Check(d.phase() == Phase::kFallen && d.beaten() && d.hp() == 0.0f, "beaten");
    for (int i = 0; i < 60 * 3; ++i) d.Step(kDt, false, true, 1200.0f);
    Check(d.phase() == Phase::kGone && d.beaten(), "gone for good");
    Duel guest;
    guest.Follow(Phase::kHere, 100.0f, 360.0f);
    guest.Follow(Phase::kGone, 0.0f, 360.0f);
    Check(!guest.beaten(), "a guest: it left");
    guest.Follow(Phase::kFallen, 0.0f, 360.0f);
    Check(guest.beaten(), "a guest: it was beaten");
    Duel boss;
    boss.Start(0.0f);
    boss.Step(kDt, false, true, 0.0f);
    boss.Step(kDt, true, true, 0.0f);
    Check(boss.phase() == Phase::kGone && !boss.beaten(), "leaves when the boss fight begins, unbeaten");
  }
  {
    Trail t;
    Point p;
    for (int i = 0; i <= 100; ++i) t.Add({static_cast<float>(i) * 10.0f, 50.0f});
    Check(t.Find({1000.0f, 50.0f}, &p) && p.x <= 850.0f && p.x > 800.0f, "steps in behind the player");
    Check(!t.Find({5000.0f, 50.0f}, &p), "not where the player was long ago");
    t.Clear();
    Check(!t.Find({1000.0f, 50.0f}, &p), "nowhere before the player has walked");
  }
  {
    Presses host, guest;
    host.Count(kAttack | kJump);
    Check(host.Since(guest) == (kAttack | kJump), "a press reaches the others");
    guest = host;
    Check(host.Since(guest) == 0u, "once");
  }
  std::printf("%s\n", g_fail ? "FAILED" : "ALL PASS");
  return g_fail ? 1 : 0;
}
