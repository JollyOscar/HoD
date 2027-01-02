#pragma once

#include <cstdint>

struct PPCContext;

// Critical hits (rule, colours and the "!": crits_core.h). Weapons, subweapons and spells of every character, on every
// difficulty; dual crushes never crit. Each client rolls for its own player's hits and the damage it deals is what the
// others get, so nothing is sent. A teammate's screen shows its own, normal number for the same hit.
namespace harmony::crits {

// Around everything the game does for one hit on an enemy, so a crit only marks its own number.
class HitScope {
 public:
  HitScope();
  ~HitScope();
  HitScope(const HitScope&) = delete;
  HitScope& operator=(const HitScope&) = delete;

 private:
  bool before_;
};

// Game thread, inside a HitScope: the finished damage of a hit on an enemy. Rolls if it is the local player's.
double OnHit(PPCContext& ctx, uint8_t* base, double damage, uint32_t attack_handle);

// asset_patch.cpp: what is in the files the game holds.
void SetColoursLoaded(bool loaded);
void SetMarkLoaded(bool sheet, bool loaded);

void TestSetLuck(int luck);  // test driver: roll as if the player had this LCK (0 at the start), -1 = their own

}  // namespace harmony::crits
