// A dead player keeps the loot of the chests their teammates open.
//
// Every client rolls each chest for its own player, dead or not, and sends the player object event 260
// (+8 the sender's handle, +20 global item id, +24 "used on the spot": food and refills). Its handler
// sub_82460F40 starts with two questions to the character module, "dying?" (vtable +156) and "skeleton?"
// (+168), and throws the item away on either. Both are plain bytes of the module's object, the same two in
// all 11 character modules (Sorin runs on Soma's). For an item from a chest they read 0 until both
// questions are asked and are back before anything else runs, so stats and the rest see a dead player.
//
// Not kept: food and refills (nothing to eat with) and the Water of Life (a skeleton can't carry one, and
// blue chests are only for who opens them). Souls and enemy drops send the same event and stay as they are.
// Each client decides for its own player; for a teammate's copy it only shows the item bubble.

#include "generated/default/harmonyrecomp_init.h"

#include <rex/hook.h>
#include <rex/logging.h>

#include "dead_loot.h"
#include "mod_extras.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_82460F40);

namespace {

constexpr uint32_t kEventItem = 260u;
constexpr uint32_t kPlayerModule = 2340u, kPlayerIsLocal = 2352u;
constexpr uint32_t kDying = 596u, kSkeleton = 597u;  // bytes of the character module's object
constexpr uint32_t kWaterOfLife = 2343u;
constexpr uint32_t kObjects = 0x8291D9F0u;           // -> object manager, +172 its handle table
constexpr uint32_t kChestVtable = 0x821E7700u;       // set by the chest's constructor sub_823A83F8
constexpr uint32_t kSaveGold = 0x82933588u + 13452u;

// The player module whose two bytes read 0 right now, and what they really are.
thread_local uint32_t t_module = 0;
thread_local uint8_t t_dying = 0, t_skeleton = 0;

// The object behind a handle, 0 when it is gone.
uint32_t ObjectOf(uint8_t* base, uint32_t handle) {
  const uint32_t manager = handle ? REX_LOAD_U32(kObjects) : 0u;
  const uint32_t table = manager ? REX_LOAD_U32(manager + 172u) : 0u;
  if (!table) return 0u;
  const uint32_t slot = table + ((handle << 4) & 0xFFFF0u);
  return REX_LOAD_U32(slot) == handle ? REX_LOAD_U32(slot + 4u) : 0u;
}

bool IsChest(uint8_t* base, uint32_t object) { return object && REX_LOAD_U32(object) == kChestVtable; }

// One line per item in test builds: bot tests count the drops that really reach the inventory.
void LogItem(uint8_t* base, uint32_t player, uint32_t gid, uint32_t flag, int before, uint32_t gold_before,
             const char* state) {
  const bool local = player == harmony::extras::TestLocalPlayer();
  REXLOG_INFO("[test] chest item gid {} flag {} owned {} -> {} player {:#010x} {} ({}) state {} gold {} -> {}",
              gid, flag, before, harmony::extras::TestOwnedCount(gid), player, local ? "local" : "teammate",
              harmony::extras::TestDescribeItem(gid), state, gold_before, REX_LOAD_U32(kSaveGold));
}

void Restore(uint8_t* base) {
  if (!t_module) return;
  REX_STORE_U8(t_module + kDying, t_dying);
  REX_STORE_U8(t_module + kSkeleton, t_skeleton);
  t_module = 0;
}

}  // namespace

namespace harmony::dead_loot {

void OnPastDeadCheck() {
  if (t_module) Restore(REX_KERNEL_MEMORY()->virtual_membase());
}

}  // namespace harmony::dead_loot

// sub_82460F40(player, event) -> the player's handler for event 260 (an item for this player) and 261
REX_HOOK_RAW(sub_82460F40) {
  const uint32_t player = ctx.r3.u32, event = ctx.r4.u32;
  const uint32_t module = player ? REX_LOAD_U32(player + kPlayerModule) : 0u;
  if (!event || !module || (REX_LOAD_U32(event + 4u) & 0x7FFFFFFFu) != kEventItem) {
    __imp__sub_82460F40(ctx, base);
    return;
  }
  const uint32_t gid = REX_LOAD_U32(event + 20u), used_on_the_spot = REX_LOAD_U8(event + 24u);
  const uint8_t dying = REX_LOAD_U8(module + kDying), skeleton = REX_LOAD_U8(module + kSkeleton);
  const bool test = harmony::testbot::Active();
  const int owned = test ? harmony::extras::TestOwnedCount(gid) : 0;
  const uint32_t gold = test ? REX_LOAD_U32(kSaveGold) : 0u;

  if ((dying || skeleton) && !used_on_the_spot && gid != kWaterOfLife &&
      IsChest(base, ObjectOf(base, REX_LOAD_U32(event + 8u)))) {
    t_dying = dying;
    t_skeleton = skeleton;
    t_module = module;
    REX_STORE_U8(module + kDying, 0);
    REX_STORE_U8(module + kSkeleton, 0);
    if (REX_LOAD_U32(player + kPlayerIsLocal) == 1u) {
      REXLOG_INFO("[mod] Chest item {} kept while {}", gid, skeleton ? "a skeleton" : "dying");
    }
  }
  __imp__sub_82460F40(ctx, base);
  Restore(base);  // normally done by OnPastDeadCheck already

  if (test) LogItem(base, player, gid, used_on_the_spot, owned, gold, skeleton ? "skeleton" : dying ? "dying" : "alive");
}
