// Rival (in work, a probe): see rival.h.
//
// What the game does (read from its code, docs in the plan):
//   sub_8245C990  makes a player: r3 place in the roster, r4 slot; returns its handle. It loads the character's module and pictures.
//   sub_82479998  (the stage scene) calls it in solo for slot 0 and then sets the player up itself (address 0x8247A244 on): what
//                 SetUp does here, right after it. (In co-op sub_8247B9D0 does that per lobby player. A rival made that way, or set up
//                 as another PC's player, never moves: its module then waits for that PC.)
//   sub_82459E30  gives a player the gear of their character in this PC's save when they first step, but only the PC's own player.
//   sub_8247C4E0  (the scene ends) takes the players off the list, but the list closes up after each one, so in solo a second
//                 player stays on it when its object is gone, and the next stage end crashes. The rival leaves first here.
//   +2352         the control. 2: TakeDamage does nothing (the owner's PC does it) and the pad isn't read. 1: it also gets what
//                 belongs to this PC's player. The rival is a 2, and a 1 only inside the few calls that need it.
//   +2364 / +2365 scripted input. A player with the first set and the second clear counts as an enemy: players can hit it in every
//                 mode (sub_8244BF10, sub_8244B018), and its weapon hits like an enemy's (sub_8246C408: attack group 0x40000000),
//                 so it hurts the player and no enemy. Always so for the rival.
//   sub_824470B8  the second half of a player's step. Only here a press of the attack button starts the weapon, only for a control of 1,
//                 and the first half has cleared the scripted masks by then. sub_82448A58 is called right before that part and
//                 sub_82447D40 right after it (nobody else calls them), so BeginAttack and EndAttack sit there.
//   +2644 / +2648 the power of the weapon in each hand, for a control of 2 (sub_824519C8). The owner's PC sends it; here we fill it in.

#include "generated/default/harmonyrecomp_init.h"

#include "rival.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include <rex/hook.h>
#include <rex/logging.h>

#include "damage_meter.h"
#include "guest_mem.h"
#include "rival_core.h"
#include "run_stats.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8245C990);  // makes a player object
extern "C" REX_FUNC(__imp__sub_82459E30);  // a player's gear when they first step
extern "C" REX_FUNC(__imp__sub_8247C4E0);  // the stage scene lets go of its players
extern "C" REX_FUNC(__imp__sub_82448A58);  // the last call before the game looks at the attack buttons
extern "C" REX_FUNC(__imp__sub_8244E268);  // ModifyHP

namespace harmony::rival {
namespace {

using guest::At;
using guest::F32;
using guest::PlayerInSlot;
using guest::SetU32;
using guest::U32;

constexpr uint32_t kFeet = 2260u, kCharacter = 2328u, kModule = 2340u, kControl = 2352u, kScripted = 2364u, kScriptedOff = 2365u,
                   kHeld = 2368u, kPressed = 2372u, kState = 572u, kAttackHand = 2476u;  // which hand attacks, 6 = none
constexpr uint32_t kOutfit = 88u, kPad = 2356u, kNetId = 2360u, kReadsPad = 2380u, kSince = 2388u, kSinceSeconds = 2396u;  // as the scene fills them
constexpr uint32_t kSetUpMethod = 24u, kSinceStart = 0x82931880u, kSecondsStart = 0x82102FDCu;
constexpr uint32_t kOwn = 1u, kRemote = 2u;
constexpr uint32_t kSave = 0x82933588u, kSaveIsSolo = 4038u, kSaveUnhurt = 19404u;  // bytes; the second = nothing has hurt the player yet
constexpr uint32_t kStagePtr = 0x8291D9C8u, kStageDeaths = 84u;
constexpr uint32_t kHandle = 4u, kGear = 2504u, kGearOwner = 104u, kHandPower = 2644u;
constexpr int kMaxLines = 60;  // per stage and kind
constexpr uint32_t kRosterPtr = 0x8291D968u;  // the list of characters and players

std::atomic<int> g_character{0};
std::atomic<bool> g_whole_step{false}, g_fight{false}, g_making{false};
std::atomic<int> g_lines_state{0}, g_lines_box{0}, g_lines_miss{0}, g_lines_attack{0};
std::atomic<float> g_set_hp{-1.0f};
std::atomic<uint32_t> g_player{0u}, g_slot{0u};
std::atomic<int> g_steps{0};
Brain g_brain;  // the rival's own step only
uint32_t g_last_state = 0;  // the same
thread_local uint32_t t_control = kRemote;  // from BeginInput to EndInput
std::atomic<uint32_t> g_press{0u};          // pressed in the first half of the step, for the second
thread_local uint32_t t_attacker = 0u, t_attacker_control = kRemote, t_press = 0u, t_hand = 0u;  // from BeginAttack to EndAttack

uint32_t ObjectOf(uint32_t handle) {  // any object of the game, not only one on the list of players
  const uint32_t objects = U32(guest::kObjectsPtr), table = objects ? U32(objects + 172u) : 0u;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  return handle && table && U32(entry) == handle ? U32(entry + 4u) : 0u;
}

uint32_t OwnPlayer() {
  for (uint32_t slot = 0; slot < guest::kPlayerSlots; ++slot) {
    const uint32_t p = PlayerInSlot(slot);
    if (p && !Is(p) && U32(p + kControl) == kOwn) return p;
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

// What the scene does with the solo player it has just made.
void SetUp(PPCContext& ctx, uint8_t* base, uint32_t player) {
  const uint32_t module = U32(player + kModule);
  SetU32(player + kControl, kOwn);  // else its module takes no input
  REXLOG_INFO("[test] rival: setting up {:#x}, module {:#x}", player, module);
  if (module) {
    const KeepRegisters keep(ctx);
    ctx.r3.u64 = module;
    ctx.r4.u64 = kOwn;
    REX_CALL_INDIRECT_FUNC(U32(U32(module) + kSetUpMethod));
  }
  SetU32(player + kNetId, 1u);
  SetU32(player + kPad, 0u);
  SetU32(player + kReadsPad, 1u);
  SetU32(player + kSince, U32(kSinceStart));
  SetU32(player + kSince + 4u, U32(kSinceStart + 4u));
  SetU32(player + kSinceSeconds, U32(kSecondsStart));
  SetByte(player + kOutfit, 0u);
  SetByte(player + kOutfit + 1u, 0u);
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

// `ctx` = the registers at a place where the scene itself makes players (kept).
void Make(PPCContext& ctx, uint8_t* base) {
  constexpr uint32_t kSlot = 1u;
  const int character = g_character.load();
  if (PlayerInSlot(kSlot)) {
    REXLOG_INFO("[test] rival: slot {} is taken", kSlot);
    return;
  }
  const KeepRegisters keep(ctx);
  ctx.r3.u64 = static_cast<uint32_t>(character);
  sub_8245C6E8(ctx, base);  // character -> place in the roster
  const uint32_t place = ctx.r3.u32;
  REXLOG_INFO("[test] rival: character {} (roster {}), slot {}", character, static_cast<int32_t>(place), kSlot);
  if (place == 0xFFFFFFFFu) return;
  const uint32_t roster = U32(kRosterPtr), r28 = ctx.r28.u32;
  ctx.r3.u64 = place;
  ctx.r4.u64 = kSlot;
  __imp__sub_8245C990(ctx, base);
  REXLOG_INFO("[test] rival: the game made handle {:#x}", ctx.r3.u32);
  REXLOG_INFO("[test] rival: roster {:#x} -> {:#x}, r28 {:#x} -> {:#x} (both must be unchanged)", roster, U32(kRosterPtr), r28, ctx.r28.u32);
  const uint32_t player = PlayerInSlot(kSlot);
  if (!player) {
    REXLOG_INFO("[test] rival: nobody in slot {}", kSlot);
    return;
  }
  g_slot.store(kSlot);
  g_player.store(player);
  SetUp(ctx, base, player);
  SetU32(player + kControl, kRemote);
  SetHittable(player, true);
  REXLOG_INFO("[test] rival: made {}", TestDescribe());
}

}  // namespace

bool Is(uint32_t player) { return player != 0u && player == g_player.load(std::memory_order_relaxed) && player == PlayerInSlot(g_slot.load()); }

StepScope::StepScope(uint32_t player) {
  if (!g_whole_step.load(std::memory_order_relaxed) || !Is(player)) return;
  player_ = player;
  control_ = U32(player + kControl);
  SetU32(player + kControl, kOwn);
}
StepScope::~StepScope() {
  if (player_) SetU32(player_ + kControl, control_);
}

HitScope::HitScope(PPCContext& ctx, uint8_t* base, uint32_t victim, uint32_t attack_handle, double damage)
    : ctx_(ctx), base_(base), victim_(victim), damage_(damage) {
  if (!g_player.load(std::memory_order_relaxed)) return;
  if (Is(victim)) {
    kind_ = Kind::kOnRival;
    control_ = U32(victim + kControl);
    unhurt_ = Byte(kSave + kSaveUnhurt);
    if (const uint32_t stage = U32(kStagePtr)) deaths_ = U32(stage + kStageDeaths);
    SetU32(victim + kControl, kOwn);
    SetHittable(victim, true);
  } else if (Is(damage_meter::AttackOwner(base, attack_handle))) {
    kind_ = Kind::kOnPlayer;
  } else {
    return;
  }
  hp_ = run_stats::ReadPlayerHp(ctx, base, victim);
}

HitScope::~HitScope() {
  if (kind_ == Kind::kNone) return;
  const float hp = run_stats::ReadPlayerHp(ctx_, base_, victim_);  // leaves the registers as they are
  if (kind_ == Kind::kOnRival) {
    SetU32(victim_ + kControl, control_);
    SetByte(kSave + kSaveUnhurt, unhurt_);  // the player's own record, not the rival's
    if (const uint32_t stage = U32(kStagePtr); stage && U32(stage + kStageDeaths) != deaths_) {
      REXLOG_INFO("[test] rival: its death was counted as a player's ({} -> {}), taken back", deaths_, U32(stage + kStageDeaths));
      SetU32(stage + kStageDeaths, deaths_);
    }
  }
  if (hp < hp_ || g_lines_miss.fetch_add(1) < 10) {
    REXLOG_INFO("[test] rival hit: {} power {:.0f} hp {:.0f} -> {:.0f} result {}", kind_ == Kind::kOnRival ? "on rival" : "on player",
                damage_, hp_, hp, static_cast<int32_t>(ctx_.r3.u32));
  }
}

bool BeginInput(PPCContext& ctx, uint8_t* base, uint32_t player, float dt) {
  if (!Is(player)) return false;
  g_steps.fetch_add(1);
  if (const float want = g_set_hp.exchange(-1.0f); want >= 0.0f) {
    const float hp = run_stats::ReadPlayerHp(ctx, base, player);
    PPCContext call = ctx;
    call.r3.u64 = player;
    call.f1.f64 = static_cast<double>(want - hp);
    const uint32_t control = U32(player + kControl);
    const uint8_t unhurt = Byte(kSave + kSaveUnhurt);
    SetU32(player + kControl, kOwn);
    __imp__sub_8244E268(call, base);
    SetU32(player + kControl, control);
    SetByte(kSave + kSaveUnhurt, unhurt);
    REXLOG_INFO("[test] rival: hp set {:.0f} -> {:.0f}", hp, run_stats::ReadPlayerHp(ctx, base, player));
  }
  Pad pad;
  const uint32_t own = OwnPlayer();
  if (g_fight.load() && own) {
    pad = g_brain.Step(F32(own + kFeet) - F32(player + kFeet), std::isfinite(dt) ? std::clamp(dt, 0.0f, 0.1f) : 0.0f);
  }
  SetHittable(player, true);
  SetU32(player + kHeld, pad.held);
  SetU32(player + kPressed, pad.pressed);
  g_press.fetch_or(pad.pressed);
  for (uint32_t hand = 0; hand < 2u; ++hand) {
    if (uint8_t* p = At(player + kHandPower + 4u * hand)) rex::memory::store_and_swap<float>(p, HandPower(ctx, base, player, hand));
  }
  const uint32_t module = U32(player + kModule), state = module ? U32(module + kState) : 0u;
  if ((state != g_last_state || pad.pressed) && g_fight.load() && g_lines_state.fetch_add(1) < kMaxLines) {
    REXLOG_INFO("[test] rival does: state {} -> {}{}, player {:.0f} away", g_last_state, state, pad.pressed ? ", presses attack" : "",
                own ? F32(own + kFeet) - F32(player + kFeet) : 0.0f);
  }
  g_last_state = state;
  t_control = U32(player + kControl);
  SetU32(player + kControl, kOwn);
  return true;
}

void EndInput(uint32_t player) {
  SetU32(player + kControl, t_control);
}

void BeginAttack(uint32_t player) {
  if (!Is(player)) return;
  t_attacker = player;
  t_attacker_control = U32(player + kControl);
  t_press = g_press.exchange(0u);
  t_hand = U32(player + kAttackHand);
  SetU32(player + kControl, kOwn);
  SetU32(player + kHeld, t_press);
  SetU32(player + kPressed, t_press);
}

void EndAttack(uint32_t player) {
  if (!player || t_attacker != player) return;
  t_attacker = 0u;
  SetU32(player + kControl, t_attacker_control);
  SetU32(player + kHeld, 0u);
  SetU32(player + kPressed, 0u);
  if (t_press && g_lines_attack.fetch_add(1) < kMaxLines) {
    const uint32_t module = U32(player + kModule), gear = U32(player + kGear);
    REXLOG_INFO("[test] rival attack: hand {} -> {}, state {} (next {}), weapon object {:#x}", t_hand, U32(player + kAttackHand),
                module ? U32(module + kState) : 0u, module ? U32(module + kState + 8u) : 0u, gear ? U32(gear + 80u) : 0u);
  }
}

void OnAttackBox(uint8_t* base, uint32_t shape, uint32_t flags, uint32_t owner, int32_t damage) {
  const uint32_t player = g_player.load(std::memory_order_relaxed);
  if (!player || damage <= 0 || !g_fight.load() || !Is(player) || g_lines_box.load() >= kMaxLines) return;
  if (ObjectOf(owner) != player && damage_meter::AttackOwner(base, owner) != player) return;
  if (g_lines_box.fetch_add(1) >= kMaxLines) return;
  REXLOG_INFO("[test] rival attack box: flags {:#x} damage {} at {:.0f} {:.0f} {:.0f} {:.0f}", flags, damage, F32(shape + 8u), F32(shape + 12u),
              F32(shape + 16u), F32(shape + 20u));
}

void TestArm(int character) {
  g_whole_step.store(false);
  g_fight.store(false);
  g_character.store(character);
}
void TestFight(bool on) { g_fight.store(on); }
void TestWholeStep(bool on) { g_whole_step.store(on); }
void TestSetHp(float hp) { g_set_hp.store(hp); }
bool TestThere() { return Is(g_player.load()); }

bool TestPos(float* x, float* y) {
  const uint32_t player = g_player.load();
  if (!Is(player)) return false;
  *x = F32(player + kFeet);
  *y = F32(player + kFeet + 4u);
  return true;
}

std::string TestDescribe() {
  const uint32_t player = g_player.load();
  if (!Is(player)) return "none";
  const uint32_t module = U32(player + kModule), own = OwnPlayer();
  const uint32_t gear = U32(player + kGear);
  return fmt::format("char={} control={} steps={} state={} pos=({:.0f},{:.0f}) own=({:.0f},{:.0f}) skeleton={} deaths={} weapons={}/{} power={:.0f}/{:.0f}", U32(player + kCharacter),
                     U32(player + kControl), g_steps.load(), module ? U32(module + kState) : 0u, F32(player + kFeet), F32(player + kFeet + 4u),
                     own ? F32(own + kFeet) : 0.0f, own ? F32(own + kFeet + 4u) : 0.0f, guest::LooksLikeSkeleton(player),
                     U32(kStagePtr) ? U32(U32(kStagePtr) + kStageDeaths) : 0u, gear ? U32(gear) : 0u, gear ? U32(gear + 4u) : 0u,
                     F32(player + kHandPower), F32(player + kHandPower + 4u));
}

}  // namespace harmony::rival

// Slot 0 = this PC's player, made while a solo stage loads.
REX_HOOK_RAW(sub_8245C990) {
  using namespace harmony::rival;
  const uint32_t slot = ctx.r4.u32;
  __imp__sub_8245C990(ctx, base);
  if (slot != 0u) return;
  g_player.store(0u);
  g_steps.store(0);
  g_brain = {};
  g_last_state = 0;
  for (auto* lines : {&g_lines_state, &g_lines_box, &g_lines_miss, &g_lines_attack}) lines->store(0);
  g_press.store(0u);
  if (g_character.load() <= 0 || !harmony::testbot::Active()) return;
  if (Byte(kSave + kSaveIsSolo) == 0u) {
    REXLOG_INFO("[test] rival: not a solo stage");
    return;
  }
  g_making.store(true);
  Make(ctx, base);
  g_making.store(false);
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
  const uint32_t owner = g_making.load() || g_player.load() ? ObjectOf(U32(gear + kGearOwner)) : 0u;
  if (!owner || !(g_making.load() ? owner != OwnPlayer() : Is(owner))) {
    __imp__sub_82459E30(ctx, base);
    return;
  }
  const uint32_t control = U32(owner + kControl);
  SetU32(owner + kControl, kOwn);
  __imp__sub_82459E30(ctx, base);
  SetU32(owner + kControl, control);
  REXLOG_INFO("[test] rival: gear from the save, weapons {}/{}", U32(gear), U32(gear + 4u));
}

// The scene ends: the rival goes first, while its object is still there.
REX_HOOK_RAW(sub_8247C4E0) {
  using namespace harmony::rival;
  if (const uint32_t player = g_player.exchange(0u); player && player == PlayerInSlot(g_slot.load())) {
    const KeepRegisters keep(ctx);
    ctx.r3.u64 = U32(player + kHandle);
    sub_8245CBF0(ctx, base);  // off the list, and its object goes
    REXLOG_INFO("[test] rival: left with the stage, slot {} {}", g_slot.load(), PlayerInSlot(g_slot.load()) ? "still taken" : "is free");
  }
  __imp__sub_8247C4E0(ctx, base);
}
