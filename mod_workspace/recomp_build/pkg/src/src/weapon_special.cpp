// Hit count and hit interval of a weapon's command special (down, down-forward, forward + attack:
// the long slash of the Muramasa family), per weapon.
//
// How the game does it: the special is an object of its own (constructor sub_82571768). Its hitbox
// may hit the same target again after +276 seconds, a value the constructor reads from the special's
// record. It appears once the object's clock (+368) is past 0.05 s and goes away with the object at
// 0.5 s; the slashes are drawn until then too. That is room for 3 hits, 0.167 s apart.
//
// What this file changes, for the weapons in kSpecials only:
//  1. The hitbox gets the table's interval (sub_82571E88, which creates it).
//  2. After 0.05 s the object's clock runs slower, so that hitbox and slashes last just long enough
//     for the table's number of hits, and end together as before.
//  3. The game ends the special with the player's attack animation, which is too early now (Alucard's
//     is about 0.4 s). It gets the game's other rule instead: it may last a given time. The player's
//     own machine sends that rule to the other players along with the request (sub_8244CA98).
//  4. That rule alone would let the special go on while the player is being hit, so it still ends
//     when the player does anything but move or attack normally (sub_8244CE88).
//  5. A weapon with its own clip (weapon_sound.cpp) plays that once instead of the special's opening
//     sound and its run of sword swings. The sound of each hit stays.
//  6. The blades take turns in the table's two colours. The game gives each blade the next of 8 rainbow
//     colours. The choice depends on the blade's number only, so every player sees the same.
//  7. A special may be chained: the full motion, entered again while the slash is out, starts the next
//     one at once. (The game recognises a motion during the special too, but ignores it.) The slash
//     before it stays until it has done all its hits; the game would remove it. A target has one timer
//     for all of a player's slashes, which would swallow hits of those that overlap, so each slash gets
//     its own, and counts its hits (sub_8224E4E8). After the table's number
//     of specials in a row the last slash has to end first; then a new chain may begin. The game starts
//     every one of them by its own rules, MP and message to the other players included.
//  8. A special may start in the air, where the game has none: jumping and falling ask for it the way
//     standing does. The player hangs there while the slash is out and for the chain window, then falls.
//     After that the next one has to wait until the player has landed. Chains on the ground and in the
//     air count together. The other players' machines get the action, position and slash as always; they
//     only have to let that player hang too, and swing again for each slash.
// Damage per hit, MP cost and input stay the game's own. All times are seconds, so the frame rate
// does not matter.

#include "generated/default/harmonyrecomp_init.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>

#include "achievements.h"
#include "asset_patch.h"
#include "fly_xp.h"
#include "rival.h"
#include "skill_levels.h"
#include "weapon_sound.h"
#include "weapon_special.h"
#include "yamato_id.h"
#include "yamato_look_core.h"

extern "C" REX_FUNC(__imp__sub_82449A40);
extern "C" REX_FUNC(__imp__sub_8244CA98);
extern "C" REX_FUNC(__imp__sub_8244CE88);
extern "C" REX_FUNC(__imp__sub_822328E8);
extern "C" REX_FUNC(__imp__sub_822334A8);
extern "C" REX_FUNC(__imp__sub_82250AD8);
extern "C" REX_FUNC(__imp__sub_82453918);
extern "C" REX_FUNC(__imp__sub_82571A88);
extern "C" REX_FUNC(__imp__sub_82571EF0);
extern "C" REX_FUNC(__imp__sub_82571E88);
extern "C" REX_FUNC(__imp__sub_8224E4E8);
extern "C" REX_FUNC(sub_82487E28);  // (r3 handle): ends an effect, if it is still there

namespace {

struct Special {
  uint32_t weapon;
  uint32_t hits;    // on a target that stays in the slash
  float interval;  // seconds between two hits
  uint32_t chain;        // specials in a row, each may start while the last is still out
  float chain_window;    // seconds after a slash in which the next one still belongs to its chain
  uint32_t row_even, row_odd;  // colours of the blades, in turn: rows of opd/common/c_com00.col
  bool air;                    // may start in the air
};

constexpr Special kSpecials[] = {
    {harmony::kYamatoWeaponId, 6u, 0.1f, 4u, 0.4f, harmony::yamato_look::kWaveRow,
     harmony::yamato_look::kDarkRow, true},  // Yamato: light blue (its normal attack's wave), dark blue
};

constexpr uint32_t kRehitOffset = 276u;   // f32
constexpr uint32_t kClockOffset = 368u;   // f32
constexpr uint32_t kWeaponOffset = 400u;  // u32
constexpr float kHitboxStart = 0.05f;     // the object's clock when the hitbox appears
constexpr float kObjectEnd = 0.5f;        // and when the object ends
constexpr uint32_t kKindSkill = 9u;       // effect request: a weapon's command special
constexpr uint32_t kSkillLongSlash = 18u;  // the Muramasa family's
constexpr uint32_t kUntilActionEnds = 1u;  // how long an effect stays with the player
constexpr uint32_t kForTime = 2u;
constexpr double kLongestTime = 2.0;  // the special ends itself well before this
// Player: the effect that stays for a time (sub_8244CA98 fills these in).
constexpr uint32_t kTimedEffect = 2572u;      // handle, 0 = none
constexpr uint32_t kTimedEffectId = 2592u;
constexpr uint32_t kTimedEffectKind = 2612u;
constexpr uint32_t kEffectAction = 2624u;     // the action an effect belongs to
constexpr uint32_t kTimedEffectAge = 2636u;   // f32
constexpr uint32_t kTimedEffectTime = 2640u;  // f32: it ends at this age
constexpr uint32_t kCharacter = 2340u;        // the character object
constexpr uint32_t kGetActionVtable = 960u;   // character object: int GetAction()
constexpr int32_t kActionFirstOther = 24;    // below: standing, moving, falling, normal attack; 28 = hit
constexpr float kEndMargin = 0.025f;
// The hitbox's own interval is a little shorter: frame times vary, and 6 frames at 60 FPS or 3 at 30 FPS
// that come to just under 0.1 s would otherwise make a hit wait for the next one, and the last one miss
// the end of the slash. (One hit too many is not counted, see sub_8224E4E8.)
constexpr float kIntervalSlack = 0.008f;

const Special* FindWeapon(uint32_t weapon) {
  for (const Special& special : kSpecials) {
    if (special.weapon == weapon) return &special;
  }
  return nullptr;
}

const Special* Find(rex::memory::Memory* mem, uint32_t self) {
  const auto* p = mem && self ? mem->TranslateVirtual<const uint8_t*>(self + kWeaponOffset) : nullptr;
  return p ? FindWeapon(rex::memory::load_and_swap<uint32_t>(p)) : nullptr;
}

uint32_t LoadU(rex::memory::Memory* mem, uint32_t addr) {
  const auto* p = addr ? mem->TranslateVirtual<const uint8_t*>(addr) : nullptr;
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

void StoreU(rex::memory::Memory* mem, uint32_t addr, uint32_t value) {
  rex::memory::store_and_swap<uint32_t>(mem->TranslateVirtual<uint8_t*>(addr), value);
}

float LoadF(rex::memory::Memory* mem, uint32_t addr) {
  return rex::memory::load_and_swap<float>(mem->TranslateVirtual<const uint8_t*>(addr));
}

void StoreF(rex::memory::Memory* mem, uint32_t addr, float value) {
  rex::memory::store_and_swap<float>(mem->TranslateVirtual<uint8_t*>(addr), value);
}

// Sounds. Ids are places in the game's sound name table.
constexpr uint32_t kSoundOpening = 63u;    // SE_EN_HARPIE_4WAY
constexpr uint32_t kEquippedWeapon = 312u;  // character object: weapon id
// The special's own animation. The same opening sound also starts a normal swing (action 23).
constexpr int32_t kActionSpecialSoma = 37;
constexpr int32_t kActionSpecialAlucard = 39;
constexpr uint32_t kPlayerX = 2284u;        // player, f32
constexpr uint32_t kPlayerY = 2288u;

// Slashes drawn by a special that plays its own clip: each would play a sword swing on its first
// frame (sub_82571EF0). They live for a few frames, and at most about 30 are drawn per special.
class QuietSlashes {
 public:
  void Add(uint32_t slash) {
    std::lock_guard lock(mutex_);
    slashes_[next_] = slash;
    next_ = (next_ + 1) % slashes_.size();
  }
  bool Take(uint32_t slash) {
    std::lock_guard lock(mutex_);
    for (uint32_t& s : slashes_) {
      if (s != slash) continue;
      s = 0;
      return true;
    }
    return false;
  }

 private:
  std::mutex mutex_;
  std::array<uint32_t, 128> slashes_{};
  size_t next_ = 0;
};
QuietSlashes g_quiet_slashes;
// Blades: a palette row is the sprite part's own number (110) plus this value, modulo 256
// (yamato_wave.cpp).
constexpr uint32_t kBladePartRow = 110u;
constexpr uint32_t kBladeCount = 408u;    // special, u32: blades drawn so far
constexpr uint32_t kBladePalette = 88u;   // blade, u16
constexpr uint32_t kBladePart = 60u;      // blade: its sprite, or 0
constexpr uint32_t kPartPalette = 84u;    // sprite, u16
thread_local const Special* t_drawing = nullptr;  // inside sub_82571A88 of this special ...
thread_local uint32_t t_drawing_self = 0;         // ... object
thread_local bool t_drawing_quiet = false;  // inside sub_82571A88 of such a special
thread_local bool t_no_sound = false;       // inside sub_82571EF0 of such a slash

// The action the player does, or -1.
int32_t GetAction(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t vtable_offset) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t character = LoadU(mem, player + kCharacter);
  const uint32_t get_action = character ? LoadU(mem, LoadU(mem, character) + vtable_offset) : 0u;
  if (!get_action) return -1;
  const PPCContext saved = ctx;
  ctx.r3.u64 = character;
  REX_CALL_INDIRECT_FUNC(get_action);
  const int32_t action = ctx.r3.s32;
  ctx = saved;
  return action;
}

// Chains. Only this machine's own player starts them: other players' specials arrive as messages, and
// have an entry here for hanging in the air only.
constexpr uint32_t kDllRequest[] = {0x830A6680u, 0x830186F8u};  // dllsoma, dllalucard: "start this skill"
// The game's "a skill was asked for: start it if the MP suffice" -> 1 if it did (r3 action object). Its
// actions on the ground call it first thing every tick.
constexpr uint32_t kDllStartSkill[] = {0x830AC148u, 0x8301D7B0u};
// Tick of the actions 11 to 16: jumps and falls.
constexpr uint32_t kDllAirTick[2][6] = {
    {0x830A2A40u, 0x830A2B10u, 0x830A2AA8u, 0x830A2B88u, 0x830A26A0u, 0x830A2730u},
    {0x830138A0u, 0x83013BB0u, 0x83013B28u, 0x83013BF8u, 0x83013070u, 0x83013100u}};
// The special's action: begin, tick, animation over.
constexpr uint32_t kDllSpecial[2][3] = {{0x830A33F0u, 0x830A3830u, 0x830A3BA8u},
                                        {0x830150C8u, 0x83015810u, 0x83015B40u}};
constexpr uint32_t kObjectCharacter = 4u, kObjectBody = 8u;  // action object
constexpr uint32_t kBodySpeedX = 336u, kBodySpeedY = 340u;   // f32
constexpr uint32_t kBodyAccelX = 344u, kBodyAccelY = 348u;
// Character object.
constexpr uint32_t kFloor = 60u;            // what it stands on, 0 = in the air
constexpr uint32_t kPhysics = 308u;         // 0 = ground, 3 = air
constexpr uint32_t kPhysicsAir = 3u;
constexpr uint32_t kPending = 356u;         // action asked for; the game takes no other request until 0
constexpr uint32_t kSkill = 364u, kSkillWeapon = 368u;  // of the request
constexpr uint32_t kDllAction = 572u;       // the action the character does
constexpr uint32_t kNextAction = 580u;      // 0 = none
constexpr uint32_t kNextActionPose = 588u;
constexpr uint32_t kPose = 584u;            // animation
// The special's animation, a swing on the ground, and the same weapon's jump attack.
constexpr uint32_t kSwingPose[2][2] = {{157u, 159u}, {121u, 124u}};
constexpr uint32_t kActionStand = 1u, kActionFall = 15u;
constexpr uint32_t kLocalPlayer = 2352u;    // player: 1 = this machine's own
constexpr uint32_t kGetMpVtable = 144u;
constexpr uint32_t kSetNextActionVtable = 344u;  // (r4 action, r5 pose)

constexpr float kShortestGap = 0.1f;  // seconds between two specials; a motion takes longer by hand

struct Chain {
  uint32_t character = 0;
  uint32_t weapon = 0;
  uint32_t count = 0;        // specials so far, 0 = no chain
  float since = 0.0f;        // seconds since the last one began
  bool requested = false;    // the game was asked for the next one
  bool air = false;          // the player hangs in the air, or did and has not landed since
  bool air_over = false;     // ... did: no special until the player has landed
  bool remote = false;       // another machine's player
  uint32_t owed = 0;         // ... whose slashes arrived without a swing so far
  bool early = false;        // ... whose swing began before its slash arrived
  bool swinging = false;     // ... whose swing has begun and is under way
  uint64_t used = 0;         // g_chain_ticks when it was last looked at
  float gravity = 0.0f;      // taken from the fall while the player hangs, 0 = not taken
  double cost = 0.0;         // MP
};
std::mutex g_chain_mutex;
std::array<Chain, 12> g_chains{};
uint64_t g_chain_ticks = 0;
std::atomic<PPCFunc*> g_request[2]{};

Chain* FindChain(uint32_t character) {
  for (Chain& chain : g_chains) {
    if (character && chain.character == character) return &chain;
  }
  return nullptr;
}

Chain& AddChain(uint32_t character) {
  if (Chain* chain = FindChain(character)) return *chain;
  Chain* oldest = &g_chains[0];
  for (Chain& chain : g_chains) {
    if (chain.used < oldest->used) oldest = &chain;
  }
  *oldest = Chain{};
  oldest->used = ++g_chain_ticks;
  oldest->character = character;
  return *oldest;
}

float SlashTime(const Special& special) { return static_cast<float>(special.hits) * special.interval; }

// The actions from which the game starts a special: on the ground, also out of a normal attack.
bool CanStartSpecial(uint32_t action) {
  return (action >= 1u && action <= 9u) || (action >= 17u && action <= 21u) || action == 23u || action == 24u;
}

bool IsAir(uint32_t action) { return action >= 11u && action <= 16u; }

bool IsSpecial(uint32_t action) {
  return action == static_cast<uint32_t>(kActionSpecialSoma) || action == static_cast<uint32_t>(kActionSpecialAlucard);
}

// (r3 character, r4 command, r5 skill, r6 weapon, r7, r8, r9, f1 MP cost): the player's motion was
// recognised. The game ignores it while a special is under way.
template <size_t N>
void Request(PPCContext& ctx, uint8_t* base) {
  const Special* special = ctx.r5.u32 == kSkillLongSlash ? FindWeapon(ctx.r6.u32) : nullptr;
  if (special) {
    std::lock_guard lock(g_chain_mutex);
    Chain& chain = AddChain(ctx.r3.u32);
    chain.weapon = special->weapon;
    chain.cost = ctx.f1.f64;
    if (chain.air_over || IsSpecial(LoadU(REX_KERNEL_MEMORY(), chain.character + kNextAction))) return;
    if (chain.count && chain.since < kShortestGap) return;
    if (chain.count >= special->chain) {
      if (chain.since < SlashTime(*special)) return;
      chain.count = 0;
    } else if (chain.since >= SlashTime(*special) + special->chain_window) {
      chain.count = 0;
    }
    chain.requested = true;
    if (IsSpecial(LoadU(REX_KERNEL_MEMORY(), chain.character + kDllAction))) {
      StoreU(REX_KERNEL_MEMORY(), chain.character + kPending, 0u);  // the one under way
    }
  }
  g_request[N].load(std::memory_order_acquire)(ctx, base);
}

// A special of this machine's player began.
void ChainBegan(uint32_t character) {
  std::lock_guard lock(g_chain_mutex);
  Chain* chain = FindChain(character);
  if (!chain || !chain->requested) return;
  chain->requested = false;
  ++chain->count;
  chain->since = 0.0f;
}

// Does the player still hang? While the slash is out, and then for as long as another one may follow.
bool Hangs(const Chain& chain) {
  const Special* special = FindWeapon(chain.weapon);
  if (!special || !chain.air || chain.air_over || !chain.count) return false;
  const float slash = SlashTime(*special);
  return chain.since < (chain.count < special->chain ? slash + special->chain_window : slash);
}

// Each tick: time passes. Anything but moving, jumping, falling or attacking normally ends the chain,
// and in the air anything but hanging does.
void ChainTick(rex::memory::Memory* mem, uint32_t character, bool remote, float seconds) {
  std::lock_guard lock(g_chain_mutex);
  Chain* chain = FindChain(character);
  if (remote && character) {
    if (const Special* special = FindWeapon(LoadU(mem, character + kEquippedWeapon)); special && special->air) {
      chain = &AddChain(character);
      chain->remote = true;
      chain->weapon = special->weapon;
    }
  }
  if (!chain) return;
  chain->used = ++g_chain_ticks;
  chain->since += seconds;
  const uint32_t action = LoadU(mem, character + kDllAction);
  const bool special = IsSpecial(action) || IsSpecial(LoadU(mem, character + kNextAction));
  if (!IsSpecial(action)) chain->swinging = false;
  if (chain->air && !special) {
    if (LoadU(mem, character + kFloor) && !IsAir(action)) {
      chain->air = chain->air_over = false;  // landed
    } else if (action != kActionFall || !Hangs(*chain)) {
      chain->air_over = true;
    }
  }
  if (!FindWeapon(chain->weapon)) {
    *chain = Chain{};
  } else if (!(special || CanStartSpecial(action) || IsAir(action))) {
    const Chain old = *chain;
    *chain = Chain{};
    chain->character = character;
    chain->weapon = old.weapon;
    chain->air = chain->air_over = old.air;
  }
}

// Another machine's player began one.
void RemoteBegan(uint32_t character, bool in_air) {
  std::lock_guard lock(g_chain_mutex);
  Chain* chain = FindChain(character);
  const Special* special = chain ? FindWeapon(chain->weapon) : nullptr;
  if (!special) return;
  const bool next = chain->count < special->chain && chain->since < SlashTime(*special) + special->chain_window;
  chain->count = next ? chain->count + 1 : 1;
  chain->since = 0.0f;
  chain->swinging = true;
  chain->early = chain->owed == 0;
  if (chain->owed) --chain->owed;
  if (in_air) {
    chain->air = true;
    chain->air_over = false;
  }
}

// A slash of another machine's player arrived. It belongs to the swing under way, or to one still to come.
void RemoteSlash(uint32_t character) {
  std::lock_guard lock(g_chain_mutex);
  Chain* chain = FindChain(character);
  const Special* special = chain && chain->remote ? FindWeapon(chain->weapon) : nullptr;
  if (!special) return;
  if (chain->since >= SlashTime(*special) + special->chain_window) {
    chain->owed = 0;
    chain->early = false;
  }
  if (!std::exchange(chain->early, false) && chain->owed < special->chain) ++chain->owed;
}

// Each tick, another machine's player: the game does not begin an action again that is still under way
// here, so without this the second of two quick specials would have no swing and no sound.
void RemoteNext(PPCContext& ctx, uint8_t* base, uint32_t character) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t action = LoadU(mem, character + kDllAction);
  if (!IsSpecial(action) || LoadU(mem, character + kNextAction)) return;
  {
    std::lock_guard lock(g_chain_mutex);
    const Chain* chain = FindChain(character);
    if (!chain || !chain->remote || !chain->swinging || !chain->owed || chain->since < kShortestGap) return;
  }
  const PPCContext saved = ctx;
  ctx.r3.u64 = character;
  ctx.r4.u64 = action;
  ctx.r5.u64 = 0;
  REX_CALL_INDIRECT_FUNC(LoadU(mem, LoadU(mem, character) + kSetNextActionVtable));
  ctx = saved;
}

std::atomic<PPCFunc*> g_air_tick[2][6]{};
std::atomic<PPCFunc*> g_special[2][3]{};

// Asks the game to start the special that was asked for where it would not: in the air, or during
// another one. (r3 action object) -> true if it did
bool StartSpecial(PPCContext& ctx, uint8_t* base, size_t who, uint32_t character, bool from_air) {
  auto* mem = REX_KERNEL_MEMORY();
  const Special* special =
      LoadU(mem, character + kSkill) == kSkillLongSlash ? FindWeapon(LoadU(mem, character + kSkillWeapon)) : nullptr;
  if (!special || (from_air && !special->air) || LoadU(mem, character + kNextAction)) return false;
  {
    std::lock_guard lock(g_chain_mutex);
    const Chain* chain = FindChain(character);
    if (!chain || !chain->requested || chain->air_over) return false;
  }
  const PPCContext saved = ctx;
  REX_CALL_INDIRECT_FUNC(kDllStartSkill[who]);
  const bool started = (ctx.r3.u32 & 0xFFu) != 0;
  ctx = saved;
  if (started && from_air) {
    std::lock_guard lock(g_chain_mutex);
    if (Chain* chain = FindChain(character)) chain->air = true;
  }
  return started;
}

// (r3 action object)
template <size_t Who, size_t N>
void AirTick(PPCContext& ctx, uint8_t* base) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t self = ctx.r3.u32;
  const uint32_t character = LoadU(mem, self + kObjectCharacter), body = LoadU(mem, self + kObjectBody);
  if (!character || !body) return g_air_tick[Who][N].load(std::memory_order_acquire)(ctx, base);
  // The fall gets its gravity back before every tick, so that nothing can leave the player without it.
  if (N + 11u == kActionFall) {
    std::lock_guard lock(g_chain_mutex);
    if (Chain* chain = FindChain(character); chain && chain->gravity != 0.0f) {
      StoreF(mem, body + kBodyAccelY, chain->gravity);
      chain->gravity = 0.0f;
    }
  }
  if (StartSpecial(ctx, base, Who, character, true)) return;
  g_air_tick[Who][N].load(std::memory_order_acquire)(ctx, base);
  if (N + 11u != kActionFall || LoadU(mem, character + kNextAction)) return;
  std::lock_guard lock(g_chain_mutex);
  Chain* chain = FindChain(character);
  if (!chain || !Hangs(*chain)) return;
  chain->gravity = LoadF(mem, body + kBodyAccelY);
  for (uint32_t field : {kBodySpeedX, kBodySpeedY, kBodyAccelX, kBodyAccelY}) StoreF(mem, body + field, 0.0f);
}

// The special's own action, made for the ground: it stops the player, and leaves at once if there is
// no floor.
template <size_t Who, size_t N>
void SpecialAction(PPCContext& ctx, uint8_t* base) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t character = LoadU(mem, ctx.r3.u32 + kObjectCharacter);
  if (N == 1 && character && StartSpecial(ctx, base, Who, character, false)) return;
  bool air = false, remote = false;
  const bool in_air = character && !LoadU(mem, character + kFloor);
  {
    std::lock_guard lock(g_chain_mutex);
    const Chain* chain = FindChain(character);
    air = in_air && chain && chain->air;
    remote = chain && chain->remote;
  }
  if (air) StoreU(mem, character + kFloor, 1u);
  g_special[Who][N].load(std::memory_order_acquire)(ctx, base);
  if (N == 0 && remote && LoadU(mem, character + kPose) == kSwingPose[Who][0]) {
    RemoteBegan(character, in_air);
    air = in_air;
  }
  if (!air) return;
  StoreU(mem, character + kFloor, 0u);
  if (N == 0) {
    StoreU(mem, character + kPhysics, kPhysicsAir);
    if (LoadU(mem, character + kPose) == kSwingPose[Who][0]) StoreU(mem, character + kPose, kSwingPose[Who][1]);
  }
  // Standing up again would also give back the jumps used so far.
  if (LoadU(mem, character + kNextAction) == kActionStand) {
    StoreU(mem, character + kNextAction, kActionFall);
    StoreU(mem, character + kNextActionPose, 0u);
  }
}

template <size_t Who, size_t... N>
constexpr std::array<PPCFunc*, sizeof...(N)> AirTicks(std::index_sequence<N...>) {
  return {&AirTick<Who, N>...};
}
template <size_t Who, size_t... N>
constexpr std::array<PPCFunc*, sizeof...(N)> SpecialActions(std::index_sequence<N...>) {
  return {&SpecialAction<Who, N>...};
}
constexpr std::array<PPCFunc*, 6> kAirTick[2] = {AirTicks<0>(std::make_index_sequence<6>{}),
                                                 AirTicks<1>(std::make_index_sequence<6>{})};
constexpr std::array<PPCFunc*, 3> kSpecialAction[2] = {SpecialActions<0>(std::make_index_sequence<3>{}),
                                                       SpecialActions<1>(std::make_index_sequence<3>{})};

}  // namespace

namespace harmony::weapon_special {

void Install() {
  auto* runtime = rex::Runtime::instance();
  auto* dispatcher = runtime ? runtime->function_dispatcher() : nullptr;
  if (!dispatcher) return;
  auto wrap = [&](uint32_t address, PPCFunc* wrapper, std::atomic<PPCFunc*>& original) {
    PPCFunc* current = dispatcher->GetFunction(address);
    if (!current || current == wrapper) return;  // DLL not loaded, or already wrapped
    original.store(current, std::memory_order_release);
    dispatcher->SetFunction(address, wrapper);
  };
  wrap(kDllRequest[0], &Request<0>, g_request[0]);
  wrap(kDllRequest[1], &Request<1>, g_request[1]);
  for (size_t who = 0; who < 2; ++who) {
    for (size_t n = 0; n < 6; ++n) wrap(kDllAirTick[who][n], kAirTick[who][n], g_air_tick[who][n]);
    for (size_t n = 0; n < 3; ++n) wrap(kDllSpecial[who][n], kSpecialAction[who][n], g_special[who][n]);
  }
}

}  // namespace harmony::weapon_special

// sub_82449A40(r3 player) -> 1 if a skill was asked for: compares the player's inputs with the motions
REX_HOOK_RAW(sub_82449A40) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t character = mem && ctx.r3.u32 ? LoadU(mem, ctx.r3.u32 + kCharacter) : 0u;
  __imp__sub_82449A40(ctx, base);
  if (!character || IsSpecial(LoadU(mem, character + kDllAction)) || IsSpecial(LoadU(mem, character + kNextAction))) {
    return;
  }
  double cost = 0.0;
  {
    std::lock_guard lock(g_chain_mutex);
    const Chain* chain = FindChain(character);
    if (!chain || !Hangs(*chain) || chain->since < SlashTime(*FindWeapon(chain->weapon))) return;
    cost = chain->cost;
  }
  // Too little MP for another one: nothing to wait for in the air.
  const PPCContext saved = ctx;
  ctx.r3.u64 = character;
  REX_CALL_INDIRECT_FUNC(LoadU(mem, LoadU(mem, character) + kGetMpVtable));
  const bool enough = ctx.f1.f64 >= cost;
  ctx = saved;
  if (enough) return;
  std::lock_guard lock(g_chain_mutex);
  if (Chain* chain = FindChain(character)) chain->air_over = true;
}

namespace {

// Slashes that are still out after the player began the next special. The game keeps one per player.
struct OldSlash {
  uint32_t player = 0, handle = 0, action = 0;
  float age = 0.0f;
};
std::mutex g_old_slash_mutex;
std::array<OldSlash, 24> g_old_slashes{};

// Takes the player's slash out of the game's hands: it goes on by itself, to its own end.
void KeepSlash(rex::memory::Memory* mem, uint32_t player) {
  const uint32_t handle = LoadU(mem, player + kTimedEffect);
  if (!handle || LoadU(mem, player + kTimedEffectId) != kSkillLongSlash ||
      LoadU(mem, player + kTimedEffectKind) != kKindSkill) {
    return;
  }
  std::lock_guard lock(g_old_slash_mutex);
  for (OldSlash& slash : g_old_slashes) {
    if (slash.handle) continue;
    slash = {player, handle, LoadU(mem, player + kEffectAction), 0.0f};
    StoreU(mem, player + kTimedEffect, 0u);
    return;
  }
}

// Each tick: they end with the player's attack like the newest one (4. above).
void OldSlashTick(PPCContext& ctx, uint8_t* base, uint32_t player, int32_t action, float seconds) {
  std::array<uint32_t, 24> ended{};
  size_t count = 0;
  {
    std::lock_guard lock(g_old_slash_mutex);
    for (OldSlash& slash : g_old_slashes) {
      if (!slash.handle || slash.player != player) continue;
      slash.age += seconds;
      const bool cut = action >= kActionFirstOther && action != static_cast<int32_t>(slash.action);
      if (cut) ended[count++] = slash.handle;
      if (cut || slash.age > kLongestTime) slash = {};
    }
  }
  const PPCContext saved = ctx;
  for (size_t i = 0; i < count; ++i) {
    ctx.r3.u64 = ended[i];
    sub_82487E28(ctx, base);
  }
  ctx = saved;
}

}  // namespace

// sub_8244CA98(r3 player, r4 id, r5 kind, r6 weapon id, r7 how long it stays, r8 action, ...,
// f1 time): creates an effect the player asked for
REX_HOOK_RAW(sub_8244CA98) {
  // The request from another player's machine already says kForTime. It carries the weapon id as a
  // signed byte: 240 arrives as -16.
  const uint32_t weapon = ctx.r6.u32 & 0xFFu;
  const bool ours = ctx.r5.u32 == kKindSkill && ctx.r4.u32 == kSkillLongSlash &&
                    (ctx.r7.u32 == kUntilActionEnds || ctx.r7.u32 == kForTime) &&
                    FindWeapon(weapon);
  const uint32_t player = ctx.r3.u32, action = ctx.r8.u32;
  if (ours) {
    KeepSlash(REX_KERNEL_MEMORY(), player);
    if (const uint32_t character = LoadU(REX_KERNEL_MEMORY(), player + kCharacter)) {
      if (ctx.r7.u32 == kUntilActionEnds) {
        ChainBegan(character);
      } else {
        RemoteSlash(character);
      }
    }
    ctx.r6.u64 = weapon;
    ctx.r7.u64 = kForTime;
    ctx.f1.f64 = kLongestTime;
  }
  {
    if (player && LoadU(REX_KERNEL_MEMORY(), player + kLocalPlayer) == 1u && !harmony::rival::Is(player)) {
      harmony::fly_xp::OnCast(ctx.r5.u32);
      harmony::achievements::OnCast(ctx.r5.u32, ctx.r4.u32);
    }
    const harmony::skill_levels::Casting casting(ctx.r5.u32, ctx.r4.u32);  // a function can only be hooked once
    __imp__sub_8244CA98(ctx, base);
  }
  // The game notes the action for kUntilActionEnds only; sub_8244CE88 below needs it here too.
  if (ours) StoreU(REX_KERNEL_MEMORY(), player + kEffectAction, action);
}

// sub_8244CE88(r3 player, f1 frame time): starts the effects a player asked for and ends those whose
// time is up
REX_HOOK_RAW(sub_8244CE88) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t player = ctx.r3.u32;
  if (mem && player) {
    ChainTick(mem, LoadU(mem, player + kCharacter), LoadU(mem, player + kLocalPlayer) != 1u,
              static_cast<float>(ctx.f1.f64));
  }
  if (mem && player && LoadU(mem, player + kCharacter)) {
    if (LoadU(mem, player + kLocalPlayer) != 1u) RemoteNext(ctx, base, LoadU(mem, player + kCharacter));
    OldSlashTick(ctx, base, player, GetAction(ctx, base, player, kGetActionVtable), static_cast<float>(ctx.f1.f64));
  }
  // Only a special from kSpecials is ever a timed effect of this kind and id (sub_8244CA98 above).
  if (mem && player && LoadU(mem, player + kTimedEffect) &&
      LoadU(mem, player + kTimedEffectId) == kSkillLongSlash &&
      LoadU(mem, player + kTimedEffectKind) == kKindSkill) {
    const int32_t action = GetAction(ctx, base, player, kGetActionVtable);
    if (action >= kActionFirstOther && action != static_cast<int32_t>(LoadU(mem, player + kEffectAction))) {
      StoreF(mem, player + kTimedEffectAge, LoadF(mem, player + kTimedEffectTime));
    }
  }
  __imp__sub_8244CE88(ctx, base);
}

// sub_82571A88(r3 this, f1 frame time): moves with the player, draws slashes, advances the clock
REX_HOOK_RAW(sub_82571A88) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t self = ctx.r3.u32;
  const Special* special = Find(mem, self);
  const float before = special ? LoadF(mem, self + kClockOffset) : 0.0f;
  t_drawing = special;
  t_drawing_self = self;
  t_drawing_quiet = special && harmony::weapon_sound::Ready(special->weapon);
  __imp__sub_82571A88(ctx, base);
  t_drawing = nullptr;
  t_drawing_quiet = false;
  if (!special || before <= kHitboxStart) return;
  const float after = LoadF(mem, self + kClockOffset);
  if (after <= before) return;  // ended
  // Just short of the time one more hit would need, so that the last hit fits at 30 FPS too.
  const float active = static_cast<float>(special->hits) * special->interval - kEndMargin;
  StoreF(mem, self + kClockOffset,
         before + (after - before) * (kObjectEnd - kHitboxStart) / active);
}

namespace {

constexpr uint32_t kHandle = 4u;      // object: its handle
constexpr uint32_t kHitTimers = 16u;  // more than there are slashes at a time; targets never forget a timer
// Hitbox.
constexpr uint32_t kBoxOwner = 16u;   // handle of its object
constexpr uint32_t kBoxGroup = 40u;   // low 16 bits: a target has one timer per player and group; the game uses 8
constexpr uint32_t kBoxSize = 44u;

// The slashes, newest over oldest. A slash's place is the number of its timer.
struct TimedSlash {
  uint32_t handle = 0;
  uint32_t max_hits = 0;                                // per target
  std::vector<std::pair<uint32_t, uint32_t>> hits;      // target (its timers), hits so far
};
std::mutex g_timer_mutex;
std::array<TimedSlash, kHitTimers> g_timer_slashes{};
uint32_t g_timer_next = 0;

void AddTimedSlash(uint32_t handle, uint32_t max_hits) {
  std::lock_guard lock(g_timer_mutex);
  for (const TimedSlash& slash : g_timer_slashes) {
    if (slash.handle == handle) return;
  }
  TimedSlash& slash = g_timer_slashes[g_timer_next];
  slash.handle = handle;
  slash.max_hits = max_hits;
  slash.hits.clear();
  g_timer_next = (g_timer_next + 1u) % kHitTimers;
}

// 1 to kHitTimers, or 0: not such a slash. full: it has done all its hits on this target.
uint32_t HitTimerOf(uint32_t handle, uint32_t target, bool& full) {
  if (!handle) return 0u;
  std::lock_guard lock(g_timer_mutex);
  for (uint32_t i = 0; i < kHitTimers; ++i) {
    const TimedSlash& slash = g_timer_slashes[i];
    if (slash.handle != handle) continue;
    for (const auto& [other, hits] : slash.hits) full = full || (other == target && hits >= slash.max_hits);
    return i + 1u;
  }
  return 0u;
}

void CountHit(uint32_t handle, uint32_t target) {
  std::lock_guard lock(g_timer_mutex);
  for (TimedSlash& slash : g_timer_slashes) {
    if (slash.handle != handle) continue;
    for (auto& [other, hits] : slash.hits) {
      if (other != target) continue;
      ++hits;
      return;
    }
    slash.hits.emplace_back(target, 1u);
    return;
  }
}

}  // namespace

// sub_8224E4E8(r3 hit: its first word is the hitbox, r4 the target's timers, r5) -> 1 if the hit counts:
// that timer is over, and starts again. Other targets may be looking at the same hitbox, so the slash's
// own group goes into a copy.
REX_HOOK_RAW(sub_8224E4E8) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t hit = ctx.r3.u32, box = LoadU(mem, hit);
  const uint32_t owner = LoadU(mem, box ? box + kBoxOwner : 0u), target = ctx.r4.u32;
  bool full = false;
  const uint32_t timer = HitTimerOf(owner, target, full);
  if (!timer) return __imp__sub_8224E4E8(ctx, base);
  if (full) {
    ctx.r3.u64 = 0;
    return;
  }
  constexpr uint32_t kFrame = 160u, kHitCopy = 80u, kHitSize = 16u, kBoxCopy = 96u;
  const uint32_t caller = ctx.r1.u32, frame = caller - kFrame;
  StoreU(mem, frame, caller);
  for (uint32_t i = 0; i < kHitSize; i += 4u) StoreU(mem, frame + kHitCopy + i, LoadU(mem, hit + i));
  for (uint32_t i = 0; i < kBoxSize; i += 4u) StoreU(mem, frame + kBoxCopy + i, LoadU(mem, box + i));
  StoreU(mem, frame + kHitCopy, frame + kBoxCopy);
  StoreU(mem, frame + kBoxCopy + kBoxGroup, LoadU(mem, box + kBoxGroup) | (timer << 8u));
  ctx.r1.u64 = frame;
  ctx.r3.u64 = frame + kHitCopy;
  __imp__sub_8224E4E8(ctx, base);
  ctx.r1.u64 = caller;
  if (ctx.r3.u32 & 0xFFu) CountHit(owner, target);
}

// sub_82571E88(r3 this): creates the hitbox once the clock is past kHitboxStart
REX_HOOK_RAW(sub_82571E88) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t self = ctx.r3.u32;
  if (const Special* special = Find(mem, self)) {
    StoreF(mem, self + kRehitOffset, special->interval - kIntervalSlack);
    AddTimedSlash(LoadU(mem, self + kHandle), special->hits);
  }
  __imp__sub_82571E88(ctx, base);
}

// sub_822328E8(r3 result, r4 object): hands a new object to the game. A blade has its rainbow colour by
// then and is drawn after this.
REX_HOOK_RAW(sub_822328E8) {
  if (t_drawing && ctx.r4.u32 && harmony::asset_patch::HasYamatoRows()) {
    auto* mem = REX_KERNEL_MEMORY();
    const uint32_t blade = ctx.r4.u32;
    const uint32_t row = LoadU(mem, t_drawing_self + kBladeCount) % 2u == 0u ? t_drawing->row_even : t_drawing->row_odd;
    const auto palette = static_cast<uint16_t>((row - kBladePartRow) & 0xFFu);
    rex::memory::store_and_swap<uint16_t>(mem->TranslateVirtual<uint8_t*>(blade + kBladePalette), palette);
    if (const uint32_t part = LoadU(mem, blade + kBladePart)) {
      rex::memory::store_and_swap<uint16_t>(mem->TranslateVirtual<uint8_t*>(part + kPartPalette), palette);
    }
  }
  __imp__sub_822328E8(ctx, base);
}

// sub_822334A8(r3 this, r4, f1): base constructor of drawn effects, the slashes among them
REX_HOOK_RAW(sub_822334A8) {
  const uint32_t self = ctx.r3.u32;
  __imp__sub_822334A8(ctx, base);
  if (t_drawing_quiet) {
    g_quiet_slashes.Add(self);
  } else {
    g_quiet_slashes.Take(self);  // the memory of a slash that never had its first frame
  }
}

// sub_82571EF0(r3 this): a slash's first frame, plays the sword swing
REX_HOOK_RAW(sub_82571EF0) {
  t_no_sound = g_quiet_slashes.Take(ctx.r3.u32);
  __imp__sub_82571EF0(ctx, base);
  t_no_sound = false;
}

// sub_82250AD8(r3 sound id, r4 x, r5 y) -> cue handle or -1: plays a sound effect at a place
REX_HOOK_RAW(sub_82250AD8) {
  if (t_no_sound) {
    ctx.r3.s64 = -1;
    return;
  }
  __imp__sub_82250AD8(ctx, base);
}

// sub_82453918(r3 player, r4 sound id): plays an action's opening sound where the player is
REX_HOOK_RAW(sub_82453918) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t player = ctx.r3.u32;
  if (mem && player && ctx.r4.u32 == kSoundOpening) {
    const uint32_t character = LoadU(mem, player + kCharacter);
    const uint32_t weapon = character ? LoadU(mem, character + kEquippedWeapon) : 0u;
    const int32_t action = harmony::weapon_sound::Ready(weapon) ? GetAction(ctx, base, player, kGetActionVtable) : -1;
    if (action == kActionSpecialSoma || action == kActionSpecialAlucard) {
      harmony::weapon_sound::PlayAt(weapon, player, LoadF(mem, player + kPlayerX), LoadF(mem, player + kPlayerY));
      ctx.r3.s64 = -1;
      return;
    }
  }
  __imp__sub_82453918(ctx, base);
}
