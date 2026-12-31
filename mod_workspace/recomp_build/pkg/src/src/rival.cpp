// Rival: see rival.h.
//
// What the game does (read from its code):
//   sub_8245C990  makes a player: r3 place in the roster, r4 slot; returns its handle. It loads the character's module and pictures.
//   sub_82479998  (the stage scene) calls it in solo for slot 0 and then sets the player up itself (address 0x8247A244 on): what
//                 SetUp does here, right after it. In co-op sub_8247B9D0 does that per lobby player, and also puts them on the list
//                 of players whose state goes over the net: the rival isn't on that one, so the game sends nothing about it.
//                 Set up as another PC's player it never moves: its module then waits for that PC.
//   sub_82459E30  gives a player the gear of their character in this PC's save when they first step, but only the PC's own player.
//   sub_8245C808  is called once, right after the scene has made its players, alone and in co-op: the rival is made just before it.
//   sub_8247C4E0  (the scene ends) takes the players off the list, but the list closes up after each one, so in solo a second
//                 player stays on it when its object is gone, and the next stage end crashes. The rival leaves first here.
//   +2352         the control. 2: TakeDamage does nothing (the owner's PC does it) and the pad isn't read. 1: it also gets what
//                 belongs to this PC's player. The rival is a 2, and a 1 only inside the few calls that need it.
//   +2364 / +2365 scripted input. A player with the first set and the second clear counts as an enemy: players can hit it in every
//                 mode (sub_8244BF10, sub_8244B018), and its weapon hits like an enemy's (sub_8246C408: attack group 0x40000000),
//                 so it hurts the player and no enemy. Always so for the rival.
//   sub_8244A450  adds the boxes of a character's own picture. Its attack box (kicks, a staff that is part of the picture) always goes in
//                 as a player's (0x80000000), scripted or not: BoxGroup puts the rival's among the enemies'. The low bits stay:
//                 sub_823C4EC8 lets two boxes meet only when one is an attack (1 swing, 2 shot, 4 kick) and the other a body (8, 0x10).
//   sub_8244B258  a player is hit by a box. The box keeps the handle of its attack (+16) and of that attack's owner (+20).
//   sub_824470B8  the second half of a player's step. Only here a press of the attack button starts the weapon, only for a control of 1,
//                 and the first half has cleared the scripted masks by then. sub_82448A58 is called right before that part and
//                 sub_82447D40 right after it (nobody else calls them), so BeginAttack and EndAttack sit there.
//   sub_8245CF08  "is every player down?", over the list: the rival doesn't count.
//   sub_82440E68  a player's member number in the room, 0 = not in it. Few callers check for 0: an enemy that is after the rival would be
//                 run by no PC and look for it at (0, 0). So the rival counts as the player it is after; sub_8244F0E8 (makes the name
//                 above a player's head, and crashes on a 0) is left out for it.
//   +12           what the game does with an object: bit 0 its step, bit 1 the second half of it, bit 3 drawing. All off = hidden.
//   +2644 / +2648 the power of the weapon in each hand, for a control of 2 (sub_824519C8). The owner's PC sends it; here we fill it in.

#include "generated/default/harmonyrecomp_init.h"

#include "rival.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <random>
#include <unordered_map>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>

#include "boss_hud.h"
#include "curses.h"
#include "damage_meter.h"
#include "database_core.h"
#include "endless.h"
#include "extras_packet.h"
#include "guest_mem.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "practice.h"
#include "rival_core.h"
#include "run_stats.h"
#include "stage_flow.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8245C808);  // the scene has made and set up all its players
extern "C" REX_FUNC(__imp__sub_8245CF08);  // is every player down?
extern "C" REX_FUNC(__imp__sub_82459E30);  // a player's gear when they first step
extern "C" REX_FUNC(__imp__sub_8247C4E0);  // the stage scene lets go of its players
extern "C" REX_FUNC(__imp__sub_82448A58);  // the last call before the game looks at the attack buttons
extern "C" REX_FUNC(__imp__sub_82440E68);  // a player's member number in the room
extern "C" REX_FUNC(__imp__sub_8244F0E8);  // the name above a player's head
extern "C" REX_FUNC(__imp__sub_8244B258);  // a player is hit by a box
extern "C" REX_FUNC(__imp__sub_8244E268);  // ModifyHP

namespace harmony::rival {
namespace {

using guest::At;
using guest::F32;
using guest::SetU32;
using guest::U32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kFeet = 2260u, kCharacter = 2328u, kModule = 2340u, kControl = 2352u, kScripted = 2364u, kScriptedOff = 2365u,
                   kHeld = 2368u, kPressed = 2372u, kState = 572u, kAttackHand = 2476u, kNoHand = 6u;
constexpr uint32_t kShielded = 2376u, kBlinks = 2464u;  // bytes, either one turns hits away
constexpr uint32_t kOutfit = 88u, kPad = 2356u, kNetId = 2360u, kReadsPad = 2380u, kSince = 2388u, kSinceSeconds = 2396u;  // as the scene fills them
constexpr uint32_t kSetUpMethod = 24u, kMaxHpMethod = 696u, kSinceStart = 0x82931880u, kSecondsStart = 0x82102FDCu;
constexpr uint32_t kPhysics = 88u, kPhysicsX = 328u;  // of the module; then x, y, their speeds
constexpr uint32_t kOwn = 1u, kRemote = 2u;
constexpr uint32_t kSave = 0x82933588u, kSaveIsSolo = 4038u, kSaveHard = 4036u, kSaveUnhurt = 19404u;  // bytes; the last = nothing has hurt the player yet
constexpr uint32_t kStagePtr = 0x8291D9C8u, kStageDeaths = 84u;
constexpr uint32_t kLobby = 19228u, kLobbySeed = 240u;  // of the save object; the seed the host gives every PC for a stage, in the lobby object
constexpr uint32_t kRosterPtr = 0x8291D968u, kRosterStride = 808u;  // the list of characters; a record starts with the character
constexpr uint32_t kHandle = 4u, kDoes = 12u, kDoesAll = 0xBu, kGear = 2504u, kGearOwner = 104u, kHandPower = 2644u;
constexpr uint32_t kNetIdOfRival = 0x7Fu;
constexpr uint32_t kBoxOwner = 20u;
constexpr uint32_t kBodyAttackBox = 0x8244AD1Cu;  // in sub_8244A450, after the call that adds the attack box of a character's own picture
constexpr float kLift = 28.0f;    // it steps in a little above the ground: where a character's place is measured differs by about that
constexpr float kLinger = 3.0f;   // hidden, but still on the player list: its last shots look it up there

#pragma pack(push, 1)
struct RivalPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t phase;      // Phase, host only
  uint8_t from_host;  // 1: everything but `dealt` counts; 0: a guest's `dealt`
  uint64_t session_id;
  uint32_t stage;  // StageId
  uint32_t seq;
  float x, y, hp, max_hp;
  uint32_t held;
  Presses presses;
  float dealt;  // by the sender's player since the stage began
};
#pragma pack(pop)
static_assert(sizeof(RivalPacket) == 52, "extras packets are on the wire: their size must not change");

#pragma pack(push, 1)
struct CastPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint16_t cast;  // Installed
  uint64_t session_id;
};
#pragma pack(pop)
static_assert(sizeof(CastPacket) == 16, "extras packets are on the wire: their size must not change");

// Set while a stage loads, read by the hooks.
std::atomic<uint32_t> g_player{0u}, g_handle{0u};
std::atomic<int> g_steps{0};
std::atomic<uint16_t> g_test_without{0};
std::atomic<int> g_test_character{0};  // -1 = the usual one, but after g_test_wait
std::atomic<float> g_test_wait{5.0f}, g_test_hp{-1.0f};

// Game threads and the net's: never call another module while holding it.
std::mutex g_mutex;
struct Answer {
  uint16_t cast = 0;
  Clock::time_point at{};
};
std::unordered_map<uint32_t, Answer> g_answers;  // host: per guest
uint64_t g_answers_of = 0;                       // the session they are from
std::atomic<uint16_t> g_shared_cast{kNoDlcCast};
struct Stage {
  Duel duel;
  Brain brain{};
  uint32_t seed = 0;
  int character = 0;
  bool hidden = false, on_list = true, reward_taken = false, said_beaten = false;
  float off_list_in = 0.0f, gone_for = 0.0f, last_x = 0.0f;
  std::array<Trail, guest::kPlayerSlots> trails;
  Presses presses, done;  // host: counted here; guest: heard of, and carried out
  bool heard = false;
  uint32_t held = 0, seq = 0, heard_seq = 0;
  float x = 0.0f, y = 0.0f;  // where the host has it
  float dealt = 0.0f;
  std::unordered_map<uint32_t, float> dealt_by;  // host: each guest's, as last heard
  Clock::time_point sent{};
  float ghost = 1.0f;  // of the HP bar
};
Stage g_stage;

thread_local bool t_counted = false;  // the hit being worked out got as far as its damage
thread_local uint32_t t_control = kRemote;  // from BeginInput to EndInput
std::atomic<uint32_t> g_press{0u};          // pressed in the first half of the step, for the second
thread_local uint32_t t_box_owner = 0u;  // the handle a hit box names as the owner of its attack, while a player is hit by it
thread_local uint32_t t_attacker = 0u, t_attacker_control = kRemote;  // from BeginAttack to EndAttack

uint32_t ObjectOf(uint32_t handle) {  // any object of the game, not only one on the list of players
  const uint32_t objects = U32(guest::kObjectsPtr), table = objects ? U32(objects + 172u) : 0u;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  return handle && table && U32(entry) == handle ? U32(entry + 4u) : 0u;
}

// The game's player list: the address of a place in it.
uint32_t Place(uint32_t slot) {
  const uint32_t list = U32(guest::kPlayerListPtr), handles = list ? U32(list + 20u) : 0u;
  return handles ? handles + 4u * slot : 0u;
}
int SlotOf(uint32_t handle) {
  for (uint32_t slot = 0; handle && slot < guest::kPlayerSlots; ++slot) {
    if (U32(Place(slot)) == handle) return static_cast<int>(slot);
  }
  return -1;
}
void TakeOffList(uint32_t handle) {
  if (const int slot = SlotOf(handle); slot >= 0) SetU32(Place(static_cast<uint32_t>(slot)), 0u);
}
// Back to the last free place: the players' own keep their order.
bool PutOnList(uint32_t handle) {
  if (SlotOf(handle) >= 0) return true;
  for (uint32_t slot = guest::kPlayerSlots; slot-- > 1u;) {
    if (U32(Place(slot)) != 0u) continue;
    SetU32(Place(slot), handle);
    return true;
  }
  return false;
}

uint32_t OwnPlayer() {
  for (uint32_t slot = 0; slot < guest::kPlayerSlots; ++slot) {
    const uint32_t p = guest::PlayerInSlot(slot);
    if (p && U32(p + kControl) == kOwn) return p;
  }
  return 0;
}

void SetByte(uint32_t address, uint8_t v) {
  if (uint8_t* p = At(address)) *p = v;
}
uint8_t Byte(uint32_t address) {
  const uint8_t* p = At(address);
  return p ? *p : uint8_t{0};
}
void SetF32(uint32_t address, float v) { SetU32(address, guest::AsBits(v)); }

bool Solo() { return Byte(kSave + kSaveIsSolo) != 0u; }
bool Decides() { return Solo() || netplay::sessions::IsHosting(); }
int Tier() {
  const int above = mod_tiers::ActiveHardTierLevel();
  return above > 0 ? above + 1 : Byte(kSave + kSaveHard) != 0u ? 1 : 0;
}
const char* Name(int character) { return database::kCharacterNames[static_cast<size_t>(std::clamp(character, 0, database::kCharacters))]; }

// Hits by players land on whoever is in this state.
void SetHittable(uint32_t player, bool on) {
  SetByte(player + kScripted, on ? 1u : 0u);
  SetByte(player + kScriptedOff, 0u);
}

// Game calls that may load a module have to run on the thread's own registers, never on a copy: the SDK runs a module's start code
// just below that context's stack pointer (GuestToHostFunction), so with a copy it writes over the stack of the call it interrupts.
// This puts the registers back afterwards.
class KeepRegisters {
 public:
  explicit KeepRegisters(PPCContext& ctx) : ctx_(ctx), saved_(ctx) {}
  ~KeepRegisters() {
    saved_.fpscr = ctx_.fpscr;  // goes with the CPU's own rounding state
    ctx_ = saved_;
  }
  KeepRegisters(const KeepRegisters&) = delete;
  KeepRegisters& operator=(const KeepRegisters&) = delete;

 private:
  PPCContext& ctx_;
  PPCContext saved_;
};

// What the scene does with the solo player it has just made. `outfit`: 0..7.
void SetUp(PPCContext& ctx, uint8_t* base, uint32_t player, uint8_t outfit) {
  const uint32_t module = U32(player + kModule);
  SetU32(player + kControl, kOwn);  // else its module takes no input
  if (module) {
    const KeepRegisters keep(ctx);
    ctx.r3.u64 = module;
    ctx.r4.u64 = kOwn;
    REX_CALL_INDIRECT_FUNC(U32(U32(module) + kSetUpMethod));
  }
  SetU32(player + kNetId, kNetIdOfRival);
  SetU32(player + kPad, 0u);
  SetU32(player + kReadsPad, 1u);
  SetU32(player + kSince, U32(kSinceStart));
  SetU32(player + kSince + 4u, U32(kSinceStart + 4u));
  SetU32(player + kSinceSeconds, U32(kSecondsStart));
  SetByte(player + kOutfit, 0u);
  SetByte(player + kOutfit + 1u, outfit);
}

// The weapon in a hand (0, 1) as the game works it out for its own player.
float HandPower(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t hand) {
  const uint32_t gear = U32(player + kGear), item = gear ? U32(gear + 4u * hand) : 0u;
  if (!item) return 0.0f;
  const KeepRegisters keep(ctx);
  ctx.r3.u64 = item;
  sub_823C8BE8(ctx, base);  // -> its id among the weapons
  const uint32_t id = ctx.r3.u32;
  const uint32_t control = U32(player + kControl);
  SetU32(player + kControl, kOwn);
  ctx.r3.u64 = player;
  ctx.r4.u64 = id;
  sub_824519C8(ctx, base);
  SetU32(player + kControl, control);
  return std::isfinite(ctx.f1.f64) ? static_cast<float>(ctx.f1.f64) : 0.0f;
}

float CallFloat(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t method) {
  const uint32_t module = U32(player + kModule);
  if (!module) return 0.0f;
  const KeepRegisters keep(ctx);
  ctx.r3.u64 = module;
  REX_CALL_INDIRECT_FUNC(U32(U32(module) + method));
  return std::isfinite(ctx.f1.f64) ? static_cast<float>(ctx.f1.f64) : 0.0f;
}

// The game's own HP of the rival. It is kept full until the duel is over: how much it can take is counted in Duel.
void SetGameHp(PPCContext& ctx, uint8_t* base, uint32_t player, float hp) {
  const float now = run_stats::ReadPlayerHp(ctx, base, player);
  const uint32_t control = U32(player + kControl), stage = U32(kStagePtr), deaths = stage ? U32(stage + kStageDeaths) : 0u;
  const uint8_t unhurt = Byte(kSave + kSaveUnhurt);
  SetU32(player + kControl, kOwn);
  {
    const KeepRegisters keep(ctx);
    ctx.r3.u64 = player;
    ctx.f1.f64 = static_cast<double>(hp - now);
    __imp__sub_8244E268(ctx, base);
  }
  SetU32(player + kControl, control);
  SetByte(kSave + kSaveUnhurt, unhurt);
  if (stage) SetU32(stage + kStageDeaths, deaths);
}

void PutAt(uint32_t player, Point at) {
  const uint32_t module = U32(player + kModule), physics = module ? U32(module + kPhysics) : 0u;
  if (physics) {
    SetF32(physics + kPhysicsX, at.x);
    SetF32(physics + kPhysicsX + 4u, at.y);
    SetU32(physics + kPhysicsX + 8u, 0u);
    SetU32(physics + kPhysicsX + 12u, 0u);
  }
  for (uint32_t i = 0; i < 4u; ++i) SetF32(player + kFeet + 4u * i, i % 2u == 0u ? at.x : at.y);
}

void Hide(uint32_t player) {
  SetHittable(player, false);
  SetU32(player + kDoes, U32(player + kDoes) & ~kDoesAll);
}
bool Show(PPCContext& ctx, uint8_t* base, uint32_t player, Point at) {
  if (!PutOnList(U32(player + kHandle))) return false;
  SetU32(player + kDoes, U32(player + kDoes) | kDoesAll);
  PutAt(player, {at.x, at.y - kLift});
  SetGameHp(ctx, base, player, CallFloat(ctx, base, player, kMaxHpMethod));
  SetHittable(player, true);
  return true;
}

// Which characters this install has, bit n - 1 = character n.
// The characters this PC's game has, from its list of them. 0 = not loaded yet.
uint16_t Installed() {
  const uint32_t roster = U32(kRosterPtr);
  const uint32_t begin = roster ? U32(roster + 4u) : 0u, end = roster ? U32(roster + 8u) : 0u;
  if (!begin || end <= begin || (end - begin) / kRosterStride > 32u) return 0;
  uint16_t out = 0;
  for (uint32_t record = begin; record + kRosterStride <= end; record += kRosterStride) {
    if (const uint32_t c = U32(record); c >= 1u && c <= static_cast<uint32_t>(database::kCharacters)) out |= Bit(static_cast<int>(c));
  }
  if (testbot::Active()) out &= static_cast<uint16_t>(~g_test_without.load());
  return out & kWholeCast;  // Rafe (13) is no rival: his cards only listen to the local player
}

bool StageHasOne(uint8_t* base) {
  if (testbot::Active() && g_test_character.load() > 0) return true;
  return !mod_tiers::EffectiveGodMode() && curses::Has(curses::ActiveWhileLoading(base), curses::Curse::kHunted);
}

// `ctx` = the registers at a place where the scene itself makes players (kept).
void Make(PPCContext& ctx, uint8_t* base) {
  constexpr uint32_t kSlot = guest::kPlayerSlots - 1u;
  if (!StageHasOne(base)) return;
  if (U32(Place(kSlot))) {
    REXLOG_INFO("[mod] Rival: no place left in a full room");
    return;
  }
  const bool solo = Solo();
  // The scene starts the game's own random numbers from the same value a little earlier, so every PC has it by now.
  const uint32_t lobby = U32(kSave + kLobby), seed = solo || !lobby ? std::random_device{}() : U32(lobby + kLobbySeed);
  const uint32_t own = OwnPlayer();
  const int forced = testbot::Active() ? g_test_character.load() : 0;
  const int character = forced > 0 ? forced : Pick(seed, solo ? Installed() : mod_tiers::EffectiveSharedCast(), solo && own ? static_cast<int>(U32(own + kCharacter)) : 0);
  if (character <= 0) return;
  const KeepRegisters keep(ctx);
  ctx.r3.u64 = static_cast<uint32_t>(character);
  sub_8245C6E8(ctx, base);
  const uint32_t place = ctx.r3.u32;
  if (place == 0xFFFFFFFFu) return;
  ctx.r3.u64 = place;
  ctx.r4.u64 = kSlot;
  sub_8245C990(ctx, base);
  const uint32_t handle = U32(Place(kSlot)), player = ObjectOf(handle);
  if (!player) {
    REXLOG_WARN("[mod] Rival: the game made nobody for character {}", character);
    return;
  }
  g_handle.store(handle);
  g_player.store(player);
  guest::g_not_a_player.store(player);
  SetUp(ctx, base, player, static_cast<uint8_t>(1u + Mix(seed ^ 0x4F555446u) % 7u));
  if (!U32(player + kCharacter)) SetU32(player + kCharacter, static_cast<uint32_t>(character));
  SetU32(player + kControl, kRemote);
  {
    std::lock_guard lock(g_mutex);
    g_stage = {};
    g_stage.seed = seed;
    g_stage.character = character;
    g_stage.brain = Brain(Reach(character));
    g_stage.duel.Start(forced != 0 ? g_test_wait.load() : Wait(seed));
  }
  REXLOG_INFO("[mod] Rival: {} waits in this stage (seed {:08X}, {} decides)", Name(character), seed, Decides() ? "this PC" : "the host");
}

void Forget() {
  g_player.store(0u);
  g_handle.store(0u);
  guest::g_not_a_player.store(0u);
  g_steps.store(0);
  g_press.store(0u);
  std::lock_guard lock(g_mutex);
  g_stage = {};
}

void Send() {
  const uint64_t session = netplay::sessions::CurrentSessionId();
  if (Solo() || session == 0u) return;
  const bool host = netplay::sessions::IsHosting();
  RivalPacket pkt{};
  {
    std::lock_guard lock(g_mutex);
    const bool busy = g_stage.duel.phase() == Phase::kHere || g_stage.duel.phase() == Phase::kFallen;
    const auto now = Clock::now();
    if (now - g_stage.sent < std::chrono::milliseconds(busy ? 60 : 500)) return;
    g_stage.sent = now;
    extras_packet::Stamp(pkt, extras_packet::kPktRival);
    pkt.phase = static_cast<uint8_t>(g_stage.duel.phase());
    pkt.from_host = host ? 1u : 0u;
    pkt.session_id = session;
    pkt.stage = StageId(g_stage.seed, g_stage.character);
    pkt.seq = ++g_stage.seq;
    pkt.x = g_stage.x;
    pkt.y = g_stage.y;
    pkt.hp = g_stage.duel.hp();
    pkt.max_hp = g_stage.duel.max_hp();
    pkt.held = g_stage.held;
    pkt.presses = g_stage.presses;
    pkt.dealt = g_stage.dealt;
  }
  extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

// The nearest player who isn't down, or 0.
uint32_t Prey(uint32_t rival) {
  uint32_t best = 0;
  float best_far = 0.0f;
  for (uint32_t slot = 0; slot < guest::kPlayerSlots; ++slot) {
    const uint32_t p = guest::PlayerInSlot(slot);
    if (!p || guest::LooksLikeSkeleton(p)) continue;
    const float distance = std::hypot(F32(p + kFeet) - F32(rival + kFeet), F32(p + kFeet + 4u) - F32(rival + kFeet + 4u));
    if (!best || distance < best_far) best = p, best_far = distance;
  }
  return best;
}

}  // namespace

uint32_t StandsFor(uint32_t handle) {
  const uint32_t player = g_player.load(std::memory_order_relaxed);
  if (!player || handle != g_handle.load(std::memory_order_relaxed)) return handle;
  uint32_t other = Prey(player);
  if (!other) other = OwnPlayer();
  return other ? U32(other + kHandle) : handle;
}

bool Is(uint32_t player) { return player != 0u && player == g_player.load(std::memory_order_relaxed); }
bool Wanted() { return g_player.load(std::memory_order_relaxed) != 0u; }
int Slot() { return SlotOf(g_handle.load()); }

uint32_t Attacker(uint8_t* base, uint32_t attack_handle) {
  if (const uint32_t player = damage_meter::AttackOwner(base, attack_handle)) return player;
  // The shot of a shot, or one that is gone already: up from owner to owner. Enemies (0x4, 0x40) have other things in that field.
  constexpr uint32_t kFlags = 8u, kShotOwner = 164u, kIsPlayer = 0x2u, kIsShot = 0x38u, kIsEnemy = 0x44u;
  for (uint32_t handle : {attack_handle, t_box_owner}) {
    for (int step = 0; step < 4 && handle; ++step) {
      const uint32_t object = ObjectOf(handle), flags = object ? U32(object + kFlags) : 0u;
      if (flags & kIsPlayer) return object;
      if ((flags & kIsEnemy) || !(flags & kIsShot)) break;
      handle = U32(object + kShotOwner);
    }
  }
  return 0u;
}

uint32_t BoxGroup(uint32_t owner_handle, uint32_t shape, uint32_t group, uint32_t return_address) {
  constexpr uint32_t kPlayers = 0x80000000u, kEnemies = 0x40000000u, kGroups = 0xC0000000u, kKinds = 0x1Fu, kBody = 0x8u;
  if (!owner_handle || (group & kGroups) != kPlayers || !Wanted()) return group;
  const bool attack = return_address == kBodyAttackBox && owner_handle == g_handle.load();
  if (testbot::Active()) {
    const std::array<float, 4> box{F32(shape + 8u), F32(shape + 12u), F32(shape + 16u), F32(shape + 20u)};
    static std::mutex mutex;
    static std::array<float, 4> body{};  // of this PC's player
    static Clock::time_point said{};
    std::lock_guard lock(mutex);
    if ((group & kKinds) == kBody && U32(ObjectOf(owner_handle) + kControl) == kOwn) body = box;
    if (attack && Clock::now() - said > std::chrono::milliseconds(400)) {
      said = Clock::now();
      REXLOG_INFO("[test] rival box: {:#x} at {:.0f} {:.0f} {:.0f} {:.0f}, the player's body {:.0f} {:.0f} {:.0f} {:.0f}", group, box[0], box[1], box[2],
                  box[3], body[0], body[1], body[2], body[3]);
    }
  }
  return attack ? (group & ~kGroups) | kEnemies : group;
}

HitScope::HitScope(PPCContext& ctx, uint8_t* base, uint32_t victim, uint32_t attack_handle) : ctx_(ctx), base_(base), victim_(victim) {
  if (!Is(victim)) return;
  const uint32_t attacker = Attacker(base, attack_handle);
  {
    std::lock_guard lock(g_mutex);
    refused_ = g_stage.duel.phase() != Phase::kHere || g_stage.hidden;
  }
  // Only this PC's own player: a friend's hits are worked out by their game. Enemies and traps leave it alone.
  if (!attacker || attacker == victim || U32(attacker + kControl) != kOwn) refused_ = true;
  if (refused_) return;
  on_rival_ = true;
  t_counted = false;
  control_ = U32(victim + kControl);
  unhurt_ = Byte(kSave + kSaveUnhurt);
  if (const uint32_t stage = U32(kStagePtr)) deaths_ = U32(stage + kStageDeaths);
  SetU32(victim + kControl, kOwn);
  SetHittable(victim, true);
}

HitScope::~HitScope() {
  if (!on_rival_) return;
  SetU32(victim_ + kControl, control_);
  if (!t_counted && testbot::Active()) {  // the game turned it away itself
    REXLOG_INFO("[test] rival hit: turned away, blinking {} shielded {} state {}", Byte(victim_ + kBlinks), Byte(victim_ + kShielded),
                U32(U32(victim_ + kModule) + kState));
  }
  SetByte(kSave + kSaveUnhurt, unhurt_);  // the player's own record, not the rival's
  if (const uint32_t stage = U32(kStagePtr)) SetU32(stage + kStageDeaths, deaths_);
  bool lives = false;
  {
    std::lock_guard lock(g_mutex);
    lives = g_stage.duel.phase() == Phase::kHere;
  }
  if (lives) SetGameHp(ctx_, base_, victim_, CallFloat(ctx_, base_, victim_, kMaxHpMethod));
}

double DamageOnRival(PPCContext& ctx, uint8_t* base, double damage) {
  t_counted = true;
  const uint32_t player = g_player.load();
  const bool decides = Decides();
  bool over = false;
  float hp = 0.0f, max_hp = 0.0f, given = 0.0f;
  {
    std::lock_guard lock(g_mutex);
    given = DamageTo(static_cast<float>(std::max(damage, 0.0)), g_stage.duel.max_hp());
    g_stage.dealt += given;
    if (decides) g_stage.duel.Hurt(given);
    over = g_stage.duel.phase() != Phase::kHere;
    hp = g_stage.duel.hp(), max_hp = g_stage.duel.max_hp();
  }
  if (testbot::Active()) REXLOG_INFO("[test] rival hit: on rival damage {:.0f} as {:.0f}, hp {:.0f} of {:.0f}", damage, given, hp, max_hp);
  if (over) return 99999.0;
  return std::clamp(static_cast<double>(given), 1.0, std::max(1.0, static_cast<double>(run_stats::ReadPlayerHp(ctx, base, player)) - 1.0));
}

double DamageOnPlayer(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t attack_handle, double damage) {
  if (!Wanted()) return damage;
  if (!Is(Attacker(base, attack_handle))) {
    if (testbot::Active()) {
      const uint32_t object = ObjectOf(attack_handle);
      REXLOG_INFO("[test] rival hit: not its own, damage {:.0f} from {:#x} flags {:#x} owner {:#x}, box owner {:#x}", damage, attack_handle,
                  object ? U32(object + 8u) : 0u, object ? U32(object + 164u) : 0u, t_box_owner);
    }
    return damage;
  }
  const double share = static_cast<double>(std::round(CallFloat(ctx, base, player, kMaxHpMethod) * HitShare(Tier())));
  if (testbot::Active()) REXLOG_INFO("[test] rival hit: on player damage {:.0f} as {:.0f}", damage, share);
  return std::max(1.0, share);
}

bool BeginInput(PPCContext& ctx, uint8_t* base, uint32_t player, float dt) {
  if (!Is(player)) return false;
  g_steps.fetch_add(1);
  dt = std::isfinite(dt) ? std::clamp(dt, 0.0f, 0.1f) : 0.0f;
  const bool decides = Decides();
  const uint32_t prey = decides ? Prey(player) : 0u;
  Pad pad;
  bool end = false, move = false;
  Point there{F32(player + kFeet), F32(player + kFeet + 4u)}, to{};
  {
    std::lock_guard lock(g_mutex);
    auto& s = g_stage;
    end = s.duel.phase() == Phase::kFallen;
    if (s.duel.phase() == Phase::kHere && !s.hidden) {
      if (decides) {
        if (prey) pad = s.brain.Step({F32(prey + kFeet) - there.x, F32(prey + kFeet + 4u) - there.y, there.x - s.last_x}, dt);
        s.presses.Count(pad.pressed);
        s.held = pad.held;
        s.x = there.x, s.y = there.y;
      } else {
        pad.pressed = s.presses.Since(s.done);
        s.done = s.presses;
        pad.held = s.held | pad.pressed;
        const float dx = s.x - there.x, dy = s.y - there.y;
        if (std::fabs(dx) > 110.0f || std::fabs(dy) > 130.0f) move = true, to = {s.x, s.y};
        else if (std::fabs(dx) > 10.0f) move = std::fabs(dy) < 4.0f, to = {there.x + dx * std::min(1.0f, 6.0f * dt), there.y};
      }
    }
    s.last_x = there.x;
  }
  if (move) {
    if (std::fabs(to.x - there.x) > 100.0f || to.y != there.y) PutAt(player, to);
    else if (const uint32_t module = U32(player + kModule), physics = module ? U32(module + kPhysics) : 0u; physics) SetF32(physics + kPhysicsX, to.x);
  }
  if (end && run_stats::ReadPlayerHp(ctx, base, player) > 0.0f) SetGameHp(ctx, base, player, 0.0f);  // a friend's hit, or the host said so
  SetHittable(player, true);
  SetU32(player + kHeld, pad.held);
  SetU32(player + kPressed, pad.pressed);
  g_press.fetch_or(pad.pressed);
  for (uint32_t hand = 0; hand < 2u; ++hand) SetF32(player + kHandPower + 4u * hand, std::max(1.0f, HandPower(ctx, base, player, hand)));  // 0 would never count as a hit
  if (pad.pressed && testbot::Active()) REXLOG_INFO("[test] rival presses {:#x} at ({:.0f}, {:.0f})", pad.pressed, there.x, there.y);
  t_control = U32(player + kControl);
  SetU32(player + kControl, kOwn);
  return true;
}

void EndInput(uint32_t player) { SetU32(player + kControl, t_control); }

void BeginAttack(uint32_t player) {
  if (!Is(player)) return;
  t_attacker = player;
  t_attacker_control = U32(player + kControl);
  const uint32_t press = g_press.exchange(0u);
  SetU32(player + kControl, kOwn);
  SetU32(player + kHeld, press);
  SetU32(player + kPressed, press);
}

void EndAttack(uint32_t player) {
  if (!player || t_attacker != player) return;
  t_attacker = 0u;
  SetU32(player + kControl, t_attacker_control);
  SetU32(player + kHeld, 0u);
  SetU32(player + kPressed, 0u);
}

void OnWorldStep(PPCContext& ctx, uint8_t* base, float dt) {
  const uint32_t player = g_player.load(), handle = g_handle.load();
  if (!player) return;
  if (ObjectOf(handle) != player) {
    REXLOG_WARN("[mod] Rival: its object is gone");
    Forget();
    return;
  }
  dt = std::isfinite(dt) ? std::clamp(dt, 0.0f, 0.1f) : 0.0f;
  const bool decides = Decides(), in_stage = stage_flow::IsInStage();
  const bool boss_fight = boss_hud::Fighting();
  const float boss_hp = boss_hud::FullHp();
  Phase before = Phase::kWaiting, now = Phase::kWaiting;
  bool hide = false, show = false, leaves_list = false, beaten = false;
  Point spot{};
  int character = 0;
  {
    std::lock_guard lock(g_mutex);
    auto& s = g_stage;
    character = s.character;
    before = s.duel.phase();
    // It has to be stepped a few times before it is a whole character; the screen is still dark then.
    if (!s.hidden && before == Phase::kWaiting) {
      if (g_steps.load() < 3) return;
      hide = s.hidden = true;
      s.off_list_in = 0.0f;
    }
    bool have_spot = false;
    for (uint32_t slot = 0; in_stage && slot < guest::kPlayerSlots; ++slot) {
      const uint32_t p = guest::PlayerInSlot(slot), module = p ? U32(p + kModule) : 0u, state = module ? U32(module + kState) : 0u;
      if (!p || guest::LooksLikeSkeleton(p)) continue;
      const Point at{F32(p + kFeet), F32(p + kFeet + 4u)};
      if (state >= 1u && state <= 4u) s.trails[slot].Add(at);  // on their feet
      if (!have_spot) have_spot = s.trails[slot].Find(at, &spot);
    }
    if (decides) {
      const float hp = g_test_hp.exchange(-1.0f);
      if (hp > 0.0f && before == Phase::kHere) s.duel.Follow(before, hp, s.duel.max_hp());
      if (in_stage) s.duel.Step(dt, boss_fight, have_spot, boss_hp);
    } else {
      spot = {s.x, s.y + kLift};
      have_spot = s.heard;
    }
    now = s.duel.phase();
    if (now == Phase::kHere && have_spot && (s.hidden || (decides && s.brain.Lost()))) {
      show = true;
      s.brain.Found();
    }
    // Its weapon is an object of its own, which only goes when the swing is over.
    if (now == Phase::kGone && !s.hidden) s.gone_for += dt;
    if (now == Phase::kGone && !s.hidden && (U32(player + kAttackHand) == kNoHand || s.gone_for > 1.5f)) {
      hide = s.hidden = true;
      s.off_list_in = kLinger;
    }
    if (s.hidden && s.on_list) {
      s.off_list_in -= dt;
      leaves_list = s.off_list_in <= 0.0f;
      s.on_list = !leaves_list;
    }
    if (s.duel.beaten() && !s.said_beaten) beaten = s.said_beaten = true;
  }
  if (hide) Hide(player);
  if (leaves_list) TakeOffList(handle);
  if (show && Show(ctx, base, player, spot)) {
    bool first = false;
    {
      std::lock_guard lock(g_mutex);
      first = g_stage.hidden;
      g_stage.hidden = false;
      g_stage.on_list = true;
      g_stage.last_x = spot.x;
      if (decides) g_stage.x = spot.x, g_stage.y = spot.y - kLift;  // the guests may hear of it before its next step
      g_stage.done = g_stage.presses;
    }
    REXLOG_INFO("[mod] Rival: {} {} at ({:.0f}, {:.0f})", Name(character), first ? "steps in" : "catches up", spot.x, spot.y);
    if (first) notice::Post(std::string(Name(character)) + " is hunting you!", 5.0);
  }
  if (beaten) {
    REXLOG_INFO("[mod] Rival: {} is beaten", Name(character));
    notice::Post(std::string(Name(character)) + " is beaten! The boss chest holds one more item for you.", 6.0);
  } else if (hide && before != Phase::kWaiting && now == Phase::kGone) {
    bool won = false;
    {
      std::lock_guard lock(g_mutex);
      won = g_stage.duel.beaten();
    }
    REXLOG_INFO("[mod] Rival: {} goes, {}", Name(character), won ? "beaten" : "the boss fight has begun");
    if (!won) notice::Post(std::string(Name(character)) + " leaves you to the boss.", 5.0);
  }
  if (in_stage) Send();
}

bool TakeReward() {
  if (mod_tiers::EffectiveGodMode() && !testbot::Active()) return false;
  std::lock_guard lock(g_mutex);
  if (!g_stage.duel.beaten() || g_stage.reward_taken) return false;
  return g_stage.reward_taken = true;
}

uint16_t SharedCastNow() { return g_shared_cast.load(std::memory_order_relaxed); }

void OnMainLoopTick() {
  // Every guest repeats its answer, so a lost packet or a new host doesn't matter. An answer counts long enough for a slow load.
  constexpr auto kEvery = std::chrono::seconds(2), kKept = std::chrono::seconds(20);
  static Clock::time_point last{};
  const auto now = Clock::now();
  if (now - last < std::chrono::milliseconds(500)) return;
  const uint64_t session = netplay::sessions::CurrentSessionId();
  const bool hosting = netplay::sessions::IsHosting();
  if (session != 0u && !hosting) {
    if (now - last < kEvery) return;
    last = now;
    CastPacket pkt{};
    extras_packet::Stamp(pkt, extras_packet::kPktCast);
    pkt.cast = Installed();
    pkt.session_id = session;
    if (pkt.cast != 0u) extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
    return;
  }
  last = now;
  const int guests = netplay::sessions::HostedMemberCount() - 1;
  const bool in_stage = stage_flow::IsInStage();
  uint16_t cast = kNoDlcCast;
  {
    std::lock_guard lock(g_mutex);
    if (g_answers_of != session) {
      g_answers.clear();
      g_answers_of = session;
    } else if (in_stage) {
      return;  // a stage keeps the one it began with
    }
    if (session != 0u) {
      std::erase_if(g_answers, [&](const auto& a) { return now - a.second.at > kKept; });
      std::vector<uint16_t> answers;
      for (const auto& [vip, a] : g_answers) answers.push_back(a.cast);
      cast = SharedCast(Installed(), answers, guests);
    }
  }
  if (g_shared_cast.exchange(cast) != cast) REXLOG_INFO("[mod] Rival: characters everybody here has: {:03X} ({} guests)", cast, guests);
}

void OnCastPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(CastPacket)) return;
  CastPacket pkt{};
  std::memcpy(&pkt, data, sizeof(pkt));
  if (pkt.session_id == 0u || pkt.session_id != netplay::sessions::CurrentSessionId() || !netplay::sessions::IsHosting()) return;
  std::lock_guard lock(g_mutex);
  g_answers[from_vip] = {static_cast<uint16_t>(pkt.cast & kWholeCast), Clock::now()};
}

void OnNetPacket(uint32_t from_vip, bool from_host, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(RivalPacket)) return;
  RivalPacket pkt{};
  std::memcpy(&pkt, data, sizeof(pkt));
  const uint64_t session = netplay::sessions::CurrentSessionId();
  if (session == 0u || pkt.session_id != session || pkt.phase > static_cast<uint8_t>(Phase::kGone)) return;
  for (const float v : {pkt.x, pkt.y, pkt.hp, pkt.max_hp, pkt.dealt}) {
    if (!std::isfinite(v)) return;
  }
  const bool hosting = netplay::sessions::IsHosting();
  std::lock_guard lock(g_mutex);
  auto& s = g_stage;
  if (s.character == 0 || pkt.stage != StageId(s.seed, s.character)) return;
  if (hosting && pkt.from_host == 0u) {
    float& known = s.dealt_by[from_vip];
    if (pkt.dealt > known) {
      s.duel.Hurt(pkt.dealt - known);
      known = pkt.dealt;
    }
  } else if (!hosting && pkt.from_host != 0u && from_host && (!s.heard || static_cast<int32_t>(pkt.seq - s.heard_seq) > 0)) {
    if (!s.heard) s.done = pkt.presses;
    s.heard = true;
    s.heard_seq = pkt.seq;
    s.duel.Follow(static_cast<Phase>(pkt.phase), pkt.hp, pkt.max_hp);
    s.x = pkt.x, s.y = pkt.y;
    s.held = pkt.held;
    s.presses = pkt.presses;
  }
}

void Draw(ImGuiIO& io) {
  if (!Wanted()) return;
  boss_hud::Bar bar;
  {
    std::lock_guard lock(g_mutex);
    auto& s = g_stage;
    if (s.duel.phase() != Phase::kHere || s.hidden || s.duel.max_hp() <= 0.0f) return;
    s.ghost = std::max(s.duel.hp() / s.duel.max_hp(), s.ghost - 0.4f * std::min(io.DeltaTime, 0.1f));
    bar = {Name(s.character), s.duel.hp(), s.duel.max_hp(), s.ghost};
  }
  boss_hud::DrawBar(io, "##hrmod_rival", bar);
}

void TestArm(int character, float wait) {
  g_test_character.store(character);
  g_test_wait.store(wait);
}
void TestWithout(uint16_t cast) { g_test_without.store(cast); }
void TestSetHp(float hp) { g_test_hp.store(hp); }
bool TestHere() {
  std::lock_guard lock(g_mutex);
  return Wanted() && g_stage.duel.phase() == Phase::kHere && !g_stage.hidden;
}

bool TestPos(float* x, float* y) {
  const uint32_t player = g_player.load();
  if (!player) return false;
  *x = F32(player + kFeet);
  *y = F32(player + kFeet + 4u);
  return true;
}

std::string TestDescribe() {
  const uint32_t player = g_player.load();
  if (!player) return "none";
  const uint32_t module = U32(player + kModule), own = OwnPlayer();
  std::lock_guard lock(g_mutex);
  return fmt::format("char={} phase={} hidden={} slot={} steps={} state={} pos=({:.0f},{:.0f}) own=({:.0f},{:.0f}) hp={:.0f}/{:.0f} dealt={:.0f} beaten={}",
                     U32(player + kCharacter), static_cast<int>(g_stage.duel.phase()), g_stage.hidden, SlotOf(g_handle.load()), g_steps.load(),
                     module ? U32(module + kState) : 0u, F32(player + kFeet), F32(player + kFeet + 4u), own ? F32(own + kFeet) : 0.0f,
                     own ? F32(own + kFeet + 4u) : 0.0f, g_stage.duel.hp(), g_stage.duel.max_hp(), g_stage.dealt, g_stage.duel.beaten());
}

}  // namespace harmony::rival

// Once per stage, alone and in a room: the scene has just made its players.
REX_HOOK_RAW(sub_8245C808) {
  using namespace harmony::rival;
  Forget();
  Make(ctx, base);
  __imp__sub_8245C808(ctx, base);
}

REX_HOOK_RAW(sub_8244B258) {
  using namespace harmony::rival;
  const uint32_t before = t_box_owner, hit = Wanted() ? ctx.r5.u32 : 0u, box = hit ? U32(hit) : 0u;
  t_box_owner = box ? U32(box + kBoxOwner) : 0u;
  __imp__sub_8244B258(ctx, base);
  t_box_owner = before;
}

REX_HOOK_RAW(sub_82440E68) {
  ctx.r3.u64 = harmony::rival::StandsFor(ctx.r3.u32);
  __imp__sub_82440E68(ctx, base);
}

REX_HOOK_RAW(sub_8244F0E8) {
  if (!harmony::rival::Is(ctx.r3.u32)) __imp__sub_8244F0E8(ctx, base);
}

REX_HOOK_RAW(sub_82448A58) {
  const uint32_t player = ctx.r3.u32;
  __imp__sub_82448A58(ctx, base);
  harmony::rival::BeginAttack(player);
}

// The rival wears what this PC's save has for that character.
REX_HOOK_RAW(sub_82459E30) {
  using namespace harmony::rival;
  const uint32_t gear = ctx.r3.u32;
  const uint32_t owner = Wanted() ? ObjectOf(U32(gear + kGearOwner)) : 0u;
  if (!Is(owner)) {
    __imp__sub_82459E30(ctx, base);
    return;
  }
  const uint32_t control = U32(owner + kControl);
  SetU32(owner + kControl, kOwn);
  __imp__sub_82459E30(ctx, base);
  SetU32(owner + kControl, control);
}

REX_HOOK_RAW(sub_8245CF08) {
  using namespace harmony::rival;
  const uint32_t handle = g_handle.load();
  const int slot = handle ? SlotOf(handle) : -1;
  if (slot >= 0) SetU32(Place(static_cast<uint32_t>(slot)), 0u);
  __imp__sub_8245CF08(ctx, base);
  if (slot >= 0) SetU32(Place(static_cast<uint32_t>(slot)), handle);
}

// The scene ends: the rival goes first, while its object is still there.
REX_HOOK_RAW(sub_8247C4E0) {
  using namespace harmony::rival;
  const uint32_t player = g_player.load(), handle = g_handle.load();
  if (player && ObjectOf(handle) == player && PutOnList(handle)) {
    const KeepRegisters keep(ctx);
    ctx.r3.u64 = handle;
    sub_8245CBF0(ctx, base);  // off the list, and its object goes
    REXLOG_INFO("[mod] Rival: left with the stage");
  }
  Forget();
  __imp__sub_8247C4E0(ctx, base);
}
