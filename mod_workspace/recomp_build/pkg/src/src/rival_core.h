// Rival: the rules of the curse Hunted, no engine. When the rival comes and goes, what it can take and deals, where it steps in and
// what it does with its pad. Offline test tools/tests/rival_core_test.cpp.
//
// All numbers in `kRules` are proposals for Dennis, not measured balance.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace harmony::rival {

struct Rules {
  float first_wait = 40.0f, more_wait = 40.0f;  // seconds in the stage before it comes: the first, plus up to the second
  float boss_share = 0.3f;                      // its HP as a share of the chapter boss's
  float least_hp = 300.0f;
  int most_hits = 25;                           // however weak the player's weapon is, this many hits beat it
  std::array<float, 4> hit_share = {0.07f, 0.09f, 0.12f, 0.15f};  // what one hit of its takes of the player's max HP, per difficulty
};
inline constexpr Rules kRules;

constexpr float HitShare(int tier) { return kRules.hit_share[static_cast<size_t>(std::clamp(tier, 0, 3))]; }
constexpr float MaxHp(float boss_hp) { return std::max(kRules.least_hp, boss_hp * kRules.boss_share); }
constexpr float DamageTo(float hit, float max_hp) { return std::max(hit, max_hp / static_cast<float>(kRules.most_hits)); }

constexpr uint32_t Mix(uint32_t v) {
  v ^= v >> 16;
  v *= 0x7FEB352Du;
  v ^= v >> 15;
  v *= 0x846CA68Bu;
  return v ^ (v >> 16);
}

// Sets of characters: bit n - 1 = character n. Six of the cast are DLC, which not everybody has.
constexpr uint16_t Bit(int character) { return static_cast<uint16_t>(1u << (character - 1)); }
inline constexpr uint16_t kWholeCast = 0xFFFu;
inline constexpr uint16_t kNoDlcCast = Bit(1) | Bit(2) | Bit(3) | Bit(6) | Bit(7) | Bit(12);

// The characters everybody in a room has. `answers`: what each guest's game has. Until all `guests` have answered only the ones
// nobody needs a DLC for.
inline uint16_t SharedCast(uint16_t own, const std::vector<uint16_t>& answers, int guests) {
  if (static_cast<int>(answers.size()) < guests) own &= kNoDlcCast;
  for (const uint16_t a : answers) own &= a;
  return own;
}

// Names a stage in the rival packets. The character is part of it: should two games have picked differently after all, they
// don't listen to each other, and the guest's rival never comes.
constexpr uint32_t StageId(uint32_t seed, int character) { return seed ^ Mix(static_cast<uint32_t>(character)); }

// Which of the characters in `installed` (bit n - 1 = character n) comes. Never the one the player plays, `own` (0 = don't care:
// in a room, where every PC has to pick the same one). 0 = nobody can.
constexpr int Pick(uint32_t seed, uint32_t installed, int own) {
  if (own > 0) installed &= ~(1u << (own - 1));
  int count = 0;
  for (int i = 0; i < 12; ++i) count += static_cast<int>((installed >> i) & 1u);
  if (count == 0) return 0;
  int left = static_cast<int>(Mix(seed ^ 0x52495641u) % static_cast<uint32_t>(count));
  for (int i = 0; i < 12; ++i) {
    if (((installed >> i) & 1u) != 0u && left-- == 0) return i + 1;
  }
  return 0;
}
constexpr float Wait(uint32_t seed) { return kRules.first_wait + kRules.more_wait * static_cast<float>(Mix(seed ^ 0x57414954u) % 1000u) / 999.0f; }

// The numbers are on the wire (rival packet).
enum class Phase : uint8_t {
  kWaiting,  // not there yet
  kHere,
  kFallen,   // beaten, still lying there
  kGone,     // beaten, or it left when the boss fight began
};

// The duel as the PC that decides sees it (alone: this one; in a room: the host's).
class Duel {
 public:
  static constexpr float kFalls = 2.2f;

  void Start(float wait) { *this = {}, wait_ = wait; }

  // `spot`: there is a place where it can step in.
  void Step(float dt, bool boss_fight, bool spot, float boss_hp) {
    if (phase_ == Phase::kWaiting) {
      wait_ -= dt;
      if (boss_fight) phase_ = Phase::kGone;
      else if (wait_ <= 0.0f && spot) phase_ = Phase::kHere, hp_ = max_hp_ = MaxHp(boss_hp);
    } else if (phase_ == Phase::kHere) {
      if (boss_fight) phase_ = Phase::kGone;
    } else if (phase_ == Phase::kFallen) {
      wait_ += dt;
      if (wait_ >= kFalls) phase_ = Phase::kGone;
    }
  }
  void Hurt(float damage) {
    if (phase_ != Phase::kHere) return;
    hp_ = std::max(0.0f, hp_ - damage);
    if (hp_ > 0.0f) return;
    phase_ = Phase::kFallen;
    beaten_ = true;
    wait_ = 0.0f;
  }
  // What the host says, in a guest's game.
  void Follow(Phase phase, float hp, float max_hp) {
    if (phase == Phase::kFallen && phase_ != Phase::kFallen) beaten_ = true, wait_ = 0.0f;
    phase_ = phase, hp_ = hp, max_hp_ = max_hp;
  }

  Phase phase() const { return phase_; }
  bool beaten() const { return beaten_; }
  float hp() const { return hp_; }
  float max_hp() const { return max_hp_; }

 private:
  Phase phase_ = Phase::kWaiting;
  bool beaten_ = false;
  float wait_ = 0.0f, hp_ = 0.0f, max_hp_ = 0.0f;
};

struct Point {
  float x = 0.0f, y = 0.0f;
};

// Where a player has walked, so that the rival only ever steps in where somebody could stand.
class Trail {
 public:
  static constexpr float kStep = 24.0f, kNear = 150.0f, kFar = 420.0f;
  static constexpr size_t kPoints = 64;

  void Add(Point p) {
    if (!points_.empty() && std::hypot(points_.back().x - p.x, points_.back().y - p.y) < kStep) return;
    if (points_.size() >= kPoints) points_.erase(points_.begin());
    points_.push_back(p);
  }
  void Clear() { points_.clear(); }
  // The last place that is out of arm's reach of `at` but still on the screen.
  bool Find(Point at, Point* out) const {
    for (size_t i = points_.size(); i-- > 0;) {
      const float d = std::hypot(points_[i].x - at.x, points_[i].y - at.y);
      if (d < kNear || d > kFar) continue;
      *out = points_[i];
      return true;
    }
    return false;
  }

 private:
  std::vector<Point> points_;
};

// The game's action bits (sub_824495E8, the order of its table of buttons): the first four are the stick.
inline constexpr uint32_t kLeft = 1u, kRight = 2u, kUp = 4u, kDown = 8u, kJump = 0x10u, kAttack = 0x20u, kSub = 0x40u, kSkill = 0x80u;

struct Pad {
  uint32_t held = 0, pressed = 0;
};
struct Sight {
  float dx = 0.0f, dy = 0.0f;  // where the player is, seen from the rival; y goes down
  float moved = 0.0f;          // how far the rival went sideways since the last step
};

// How close it has to be to swing: the whips reach further, Yoko's staff (8) less.
constexpr float Reach(int character) { return character == 8 ? 30.0f : character == 3 || character == 4 || character == 5 || character == 10 ? 88.0f : 36.0f; }

// Walks and jumps after the player and swings: one press, then a pause as long as a slow swing. Every fourth press is a skill
// (the hand of the sub-weapon, then the skill button, in turn).
class Brain {
 public:
  static constexpr float kPause = 1.0f, kTap = 0.08f, kHigh = 56.0f, kJumpHeld = 0.35f, kJumpPause = 1.0f, kStuck = 0.25f;
  // Most weapons start to hit a little in front of their owner, so it doesn't stay on the player's spot.
  static constexpr float kTooClose = 22.0f, kFreeAgain = 0.6f, kBackFor = 0.5f;
  static constexpr float kLost = 4.0f, kLostX = 520.0f, kLostY = 260.0f;

  explicit Brain(float reach = 36.0f) : reach_(reach) {}

  Pad Step(const Sight& s, float dt) {
    since_ += dt;
    jump_ += dt;
    const float away = std::fabs(s.dx);
    lost_ = away > kLostX || std::fabs(s.dy) > kLostY || (away > reach_ && blocked_ > 1.5f) ? lost_ + dt : 0.0f;
    Pad pad;
    if (since_ < kTap) {
      pad.held = button_;
      return pad;
    }
    const uint32_t side = s.dx < 0.0f ? kLeft : kRight;
    const bool level = std::fabs(s.dy) < kHigh;
    if (level && turned_ == 0.0f && since_ >= kFreeAgain && back_ < kBackFor && (away < kTooClose || (back_ > 0.0f && away < reach_ * 0.8f))) {
      back_ += dt;
      turned_ = 0.0f;
      pad.held = s.dx < 0.0f ? kRight : kLeft;
      return pad;
    }
    // `turned_`: a step towards the player comes before every swing, so it looks at them.
    if (away > reach_ || (level && since_ >= kPause && turned_ < kTap)) {
      pad.held = side;
      turned_ = away > reach_ ? 0.0f : turned_ + dt;
      blocked_ = away > reach_ && std::fabs(s.moved) < 20.0f * dt ? blocked_ + dt : 0.0f;
    } else if (level && since_ >= kPause) {
      since_ = turned_ = blocked_ = back_ = 0.0f;
      ++presses_;
      button_ = presses_ % 4 != 0 ? kAttack : presses_ % 8 != 0 ? kSub : kSkill;
      pad.held = pad.pressed = button_;
      return pad;
    }
    const bool above = s.dy < -kHigh && away < 220.0f, below = s.dy > kHigh && away < 60.0f;
    if (jump_ < kJumpHeld) {
      pad.held |= kJump | (drops_ ? kDown : 0u);
    } else if (jump_ >= kJumpPause && (above || below || blocked_ > kStuck)) {
      jump_ = 0.0f;
      drops_ = below;
      pad.held |= kJump | (drops_ ? kDown : 0u);
      pad.pressed |= kJump;
    }
    return pad;
  }
  // It can't get to the player: it should step in anew.
  bool Lost() const { return lost_ >= kLost; }
  void Found() { lost_ = blocked_ = 0.0f; }

 private:
  float reach_, since_ = kPause, turned_ = 0.0f, jump_ = kJumpPause, blocked_ = 0.0f, lost_ = 0.0f, back_ = 0.0f;
  int presses_ = 0;
  uint32_t button_ = kAttack;
  bool drops_ = false;
};

// The buttons of the PC that decides, for the others. A press can be missed between two packets, so they are counted.
struct Presses {
  uint8_t attack = 0, sub = 0, skill = 0, jump = 0;
  void Count(uint32_t pressed) {
    attack = static_cast<uint8_t>(attack + ((pressed & kAttack) != 0u));
    sub = static_cast<uint8_t>(sub + ((pressed & kSub) != 0u));
    skill = static_cast<uint8_t>(skill + ((pressed & kSkill) != 0u));
    jump = static_cast<uint8_t>(jump + ((pressed & kJump) != 0u));
  }
  uint32_t Since(const Presses& before) const {
    return (attack != before.attack ? kAttack : 0u) | (sub != before.sub ? kSub : 0u) | (skill != before.skill ? kSkill : 0u) |
           (jump != before.jump ? kJump : 0u);
  }
};

}  // namespace harmony::rival
