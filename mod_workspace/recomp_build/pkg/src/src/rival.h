// Rival (in work, a probe): a second character in a solo stage that fights the player. Only the test driver can arm it
// (action `rival`), so players never meet it. What the game does by itself and what is changed here: rival.cpp.
#pragma once

#include <cstdint>
#include <string>

struct PPCContext;

namespace harmony::rival {

bool Is(uint32_t player);  // whether this player object is the rival

// Round the game's step of a player: with "whole step" on, the game takes the rival for this PC's own player during it.
class StepScope {
 public:
  explicit StepScope(uint32_t player);
  ~StepScope();
  StepScope(const StepScope&) = delete;
  StepScope& operator=(const StepScope&) = delete;

 private:
  uint32_t player_ = 0, control_ = 0;
};

// Round TakeDamage: lets the player's hits land on the rival, and logs the hits of both.
class HitScope {
 public:
  HitScope(PPCContext& ctx, uint8_t* base, uint32_t victim, uint32_t attack_handle, double damage);
  ~HitScope();
  HitScope(const HitScope&) = delete;
  HitScope& operator=(const HitScope&) = delete;

 private:
  enum class Kind : uint8_t { kNone, kOnRival, kOnPlayer };
  PPCContext& ctx_;
  uint8_t* base_;
  Kind kind_ = Kind::kNone;
  uint32_t victim_ = 0, control_ = 0, deaths_ = 0;
  uint8_t unhurt_ = 0;
  float hp_ = 0.0f;
  double damage_ = 0.0;
};

// Round ReadPlayerInput (sub_824495E8): true when the rival's pad was filled in and the caller must call EndInput after it.
bool BeginInput(PPCContext& ctx, uint8_t* base, uint32_t player, float dt);
void EndInput(uint32_t player);

// Round the place where the game starts an attack: from the hook on sub_82448A58 to the start of sub_82447D40 (hooked in cards.cpp).
void BeginAttack(uint32_t player);
void EndAttack(uint32_t player);

// Round AddCollider (balance_probe's hook): logs the attack boxes of the rival that hurt, in a fight.
void OnAttackBox(uint8_t* base, uint32_t shape, uint32_t flags, uint32_t owner, int32_t damage);

// Test driver. character 0 = none. Counts for the next solo stage.
void TestArm(int character);
void TestFight(bool on);
void TestWholeStep(bool on);
void TestSetHp(float hp);  // at the rival's next step
bool TestThere();
bool TestPos(float* x, float* y);
std::string TestDescribe();

}  // namespace harmony::rival
