#pragma once

#include <atomic>
#include <cstdint>

// Experience for hitting Beelzebub's flies (fly_xp.cpp): the parts that need no game.
namespace harmony::fly_xp {

// What a hit skill is told about the contact: only this kind is its attack touching something.
constexpr bool IsAttack(uint32_t contact) { return (contact & 2u) != 0; }

// Flags of a world object (+8).
constexpr uint32_t kEnemyOrBoss = 0x44u;  // the game gives experience for these itself
constexpr uint32_t kEnemyShot = 0x10u;

constexpr bool MayBeFly(uint32_t flags) { return (flags & kEnemyShot) != 0 && (flags & kEnemyOrBoss) == 0; }

// One cast is paid for the flies once, however many it touches. A cast that touches none leaves nothing over for the next.
class OncePerCast {
 public:
  void OnCast() { open_.store(true, std::memory_order_relaxed); }
  bool Take() { return open_.exchange(false, std::memory_order_relaxed); }

 private:
  std::atomic<bool> open_{false};
};

}  // namespace harmony::fly_xp
