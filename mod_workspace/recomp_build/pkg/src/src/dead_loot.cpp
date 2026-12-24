// A dead player keeps the loot of the chests their teammates open.
//
// Every client rolls each chest for its own player, dead or not, and sends the player object event 260
// (+8 the sender's handle, +20 global item id, +24 "used on the spot": food and refills). Its handler
// sub_82460F40 starts with two questions to the character module, "dead?" (method +156) and "skeleton?"
// (+168), and throws the item away on either. For an item from a chest the module gets a copy of its method
// table in which both answer no, only until the two are asked: its own table is back before anything else
// runs, so stats and the rest see a dead player.
//
// Not kept: food and refills (nothing to eat with) and the Water of Life (a skeleton can't carry one, and
// blue chests are only for who opens them). Souls and enemy drops send the same event and stay as they are.
// Each client decides for its own player; for a teammate's copy it only shows the item bubble.

#include "generated/default/harmonyrecomp_init.h"

#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>

#include "dead_loot.h"
#include "mod_extras.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_82460F40);

namespace {

constexpr uint32_t kEventItem = 260u;
constexpr uint32_t kPlayerModule = 2340u, kPlayerIsLocal = 2352u;
constexpr uint32_t kIsDead = 156u, kIsSkeleton = 168u;  // methods of the character module
constexpr uint32_t kTableHead = 16u, kTableBytes = 2048u;  // type info in front, highest slot used is below 1200
constexpr uint32_t kWaterOfLife = 2343u;
constexpr uint32_t kObjects = 0x8291D9F0u;           // -> object manager, +172 its handle table
constexpr uint32_t kChestVtable = 0x821E7700u;       // set by the chest's constructor sub_823A83F8
constexpr uint32_t kSaveGold = 0x82933588u + 13452u;

// Per thread, because players are stepped on several: the copied table, and the module that has it right now
// with its own table.
thread_local uint32_t t_copy = 0, t_module = 0, t_own_table = 0;

// Method of the copied table: "no".
void AnswerNo(PPCContext& ctx, uint8_t*) { ctx.r3.u64 = 0; }

bool Ask(PPCContext& ctx, uint8_t* base, uint32_t module, uint32_t method) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = module;
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(module) + method));
  const bool yes = (ctx.r3.u32 & 0xFFu) != 0u;
  ctx = saved;
  return yes;
}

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
  REX_STORE_U32(t_module, t_own_table);
  t_module = 0;
}

bool AnswerNoFor(uint8_t* base, uint32_t module) {
  static const uint32_t no = REX_KERNEL_STATE()->function_dispatcher()->AllocateThunk(&AnswerNo, 0);
  auto* mem = REX_KERNEL_MEMORY();
  if (!t_copy) t_copy = mem->SystemHeapAlloc(kTableHead + kTableBytes);
  if (!no || !t_copy) return false;
  t_own_table = REX_LOAD_U32(module);
  std::memcpy(mem->TranslateVirtual<uint8_t*>(t_copy), mem->TranslateVirtual<uint8_t*>(t_own_table - kTableHead),
              kTableHead + kTableBytes);
  const uint32_t table = t_copy + kTableHead;
  REX_STORE_U32(table + kIsDead, no);
  REX_STORE_U32(table + kIsSkeleton, no);
  t_module = module;
  REX_STORE_U32(module, table);
  return true;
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
  const bool dead = Ask(ctx, base, module, kIsDead), skeleton = Ask(ctx, base, module, kIsSkeleton);
  const bool test = harmony::testbot::Active();
  const int owned = test ? harmony::extras::TestOwnedCount(gid) : 0;
  const uint32_t gold = test ? REX_LOAD_U32(kSaveGold) : 0u;

  if ((dead || skeleton) && !used_on_the_spot && gid != kWaterOfLife &&
      IsChest(base, ObjectOf(base, REX_LOAD_U32(event + 8u))) && AnswerNoFor(base, module) &&
      REX_LOAD_U32(player + kPlayerIsLocal) == 1u) {
    REXLOG_INFO("[mod] Chest item {} kept while {}", gid, skeleton ? "a skeleton" : "dying");
  }
  __imp__sub_82460F40(ctx, base);
  Restore(base);  // normally done by OnPastDeadCheck already

  if (test) LogItem(base, player, gid, used_on_the_spot, owned, gold, skeleton ? "skeleton" : dead ? "dying" : "alive");
}
