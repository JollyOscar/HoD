// What to put on when a saved loadout is loaded at a grimoire. No game or engine code: tools/tests/book_loadouts_core_test.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace harmony::book_loadouts {

constexpr size_t kSlots = 15;
constexpr uint32_t kBareHands = 172u;  // what the game itself writes into an empty hand of some characters

using Gear = std::array<uint32_t, kSlots>;  // global item ids: 0, 1 hands, 2..5 armour, 6, 7 accessories, 8..11 skills, 12, 13 personal, 14 consumable

struct Plan {
  Gear gear{};                    // 0 = empty; never an item twice unless it is owned twice
  std::vector<uint32_t> missing;  // items of the loadout that stay off
};

// The loadout as far as it can be worn. What is missing (usable(gid, slot) false, or too few owned(gid)) leaves its slot as it is now, if that
// still fits with the rest. two_handed(gid): the weapon fills both hands, as one copy.
template <class Usable, class Owned, class TwoHanded>
Plan MakePlan(Gear worn, Gear saved, Usable&& usable, Owned&& owned, TwoHanded&& two_handed) {
  const auto both_hands = [&](uint32_t gid) { return gid != 0u && two_handed(gid); };
  for (Gear* gear : {&worn, &saved}) {
    for (size_t hand = 0; hand < 2; ++hand) {
      if ((*gear)[hand] == kBareHands) (*gear)[hand] = 0u;
    }
  }
  if (both_hands(saved[0])) saved[1] = saved[0];
  else if (both_hands(saved[1])) (saved[0] == 0u ? saved[0] : saved[1]) = saved[0] == 0u ? saved[1] : 0u;

  Plan plan;
  std::array<bool, kSlots> left{};  // not to be had
  std::vector<std::pair<uint32_t, int>> used;
  const auto take = [&](size_t slot, uint32_t gid) {
    if (slot == 1 && both_hands(gid)) return plan.gear[0] == gid;  // the copy in the other hand
    if (!usable(gid, slot)) return false;
    int* count = nullptr;
    for (auto& [id, n] : used) {
      if (id == gid) count = &n;
    }
    if (!count) count = &used.emplace_back(gid, 0).second;
    if (*count >= owned(gid)) return false;
    ++*count;
    return true;
  };
  for (size_t slot = 0; slot < kSlots; ++slot) {
    const uint32_t gid = saved[slot];
    if (gid == 0u) continue;
    if (take(slot, gid)) {
      plan.gear[slot] = gid;
    } else {
      left[slot] = true;
      if (slot != 1 || !both_hands(gid)) plan.missing.push_back(gid);
    }
  }
  if ((left[0] || left[1]) && plan.gear[0] == 0u && plan.gear[1] == 0u) left[0] = left[1] = true;  // better the worn weapons than bare hands
  for (size_t slot = 0; slot < kSlots; ++slot) {
    const uint32_t gid = worn[slot];
    if (!left[slot] || gid == 0u) continue;
    if (slot < 2 && both_hands(gid) && !(left[0] && left[1])) continue;
    if (take(slot, gid)) plan.gear[slot] = gid;
  }
  return plan;
}

}  // namespace harmony::book_loadouts
