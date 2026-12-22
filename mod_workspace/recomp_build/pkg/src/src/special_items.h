#pragma once

#include <cstdint>
#include <span>
#include <string>

struct ImVec4;

// Items whose name gets a pulsing blue outline (display only, on this machine only).
namespace harmony::special_items {

struct Item {
  int item_type;  // 3 = weapon
  int local_id;
  int stars;            // shown rating; the game's own record stays at 5 (the randomizer's table has it)
  uint32_t char_mask;   // bit (character id - 1), as in patchers/gear.py
};
std::span<const Item> All();

// The rating the mod shows for an item: the special one, else `stars` as given.
int Stars(int item_type, int local_id, int stars);

bool IsSpecial(int item_type, int local_id);
bool IsSpecialGid(uint32_t global_item_id);

// ImGui: an item name in the given colour, with the outline behind it when special.
void Name(const std::string& name, const ImVec4& colour, bool special);

}  // namespace harmony::special_items
