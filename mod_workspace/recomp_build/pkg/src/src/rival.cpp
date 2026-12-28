// Rival (in work, a probe): see rival.h.
//
// What the game does (read from its code, docs in the plan):
//   sub_8247B9D0  makes one player while the stage loads: r4 network id, r5 control (1 = this PC's player, 2 = another PC's),
//                 r6 place in the roster, r7 slot, r8 outfit, r10 character. It is called once per lobby player, so a second
//                 call right after the own player's adds one in the next slot.
//   +2352         the control. 2: TakeDamage does nothing (the owner's PC does it) and the pad isn't read. 1: it also gets what
//                 belongs to this PC's player. The rival is a 2, and a 1 only inside the few calls that need it.
//   +2364 / +2365 scripted input. A player with the first set and the second clear can be hit by players in every mode
//                 (sub_8244BF10), and its hurt box is of the kind their attacks touch (sub_8244B018). Always so for the rival;
//                 for the player only inside those two calls.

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

extern "C" REX_FUNC(__imp__sub_8247B9D0);  // makes one player of the stage
extern "C" REX_FUNC(__imp__sub_8244B018);  // puts a player's hurt boxes into the room
extern "C" REX_FUNC(__imp__sub_8244E268);  // ModifyHP

namespace harmony::rival {
namespace {

using guest::At;
using guest::F32;
using guest::PlayerInSlot;
using guest::SetU32;
using guest::U32;

constexpr uint32_t kFeet = 2260u, kCharacter = 2328u, kModule = 2340u, kControl = 2352u, kScripted = 2364u, kScriptedOff = 2365u,
                   kHeld = 2368u, kPressed = 2372u, kState = 572u;
constexpr uint32_t kOwn = 1u, kRemote = 2u;
constexpr uint32_t kSave = 0x82933588u, kSaveMode = 4024u, kSaveUnhurt = 19404u;  // mode 0 = solo; the byte = nothing has hurt the player yet
constexpr uint32_t kStagePtr = 0x8291D9C8u, kStageDeaths = 84u;

std::atomic<int> g_character{0};
std::atomic<bool> g_as_own{true}, g_whole_step{false}, g_fight{false};
std::atomic<float> g_set_hp{-1.0f};
std::atomic<uint32_t> g_player{0u}, g_slot{0u};
std::atomic<int> g_steps{0};
Brain g_brain;  // the rival's own step only
thread_local uint32_t t_control = kRemote;  // from BeginInput to EndInput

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

// `own` = the call that made this PC's player, as it was before the game ran it.
void MakeBeside(const PPCContext& own, uint8_t* base) {
  const int character = g_character.load();
  g_player.store(0u);
  g_steps.store(0);
  g_brain = {};
  if (character <= 0 || !testbot::Active()) return;
  const uint32_t slot = own.r7.u32 + 1u;
  if (U32(kSave + kSaveMode) != 0u || slot >= guest::kPlayerSlots || PlayerInSlot(slot)) {
    REXLOG_INFO("[test] rival: not made (mode {}, slot {})", U32(kSave + kSaveMode), slot);
    return;
  }
  PPCContext call = own;
  call.r3.u64 = static_cast<uint32_t>(character);
  sub_8245C6E8(call, base);  // character -> place in the roster
  const uint32_t place = call.r3.u32;
  if (place == 0xFFFFFFFFu) {
    REXLOG_INFO("[test] rival: no character {}", character);
    return;
  }
  const uint32_t control = g_as_own.load() ? kOwn : kRemote;
  REXLOG_INFO("[test] rival: making character {} (roster {}) in slot {} as {}", character, place, slot, control);
  call = own;
  call.r4.u64 = (own.r4.u32 + 1u) & 0xFFu;  // nobody's network id
  call.r5.u64 = control;
  call.r6.u64 = place;
  call.r7.u64 = slot;
  call.r8.u64 = 0u;
  call.r9.u64 = 0u;
  call.r10.u64 = static_cast<uint32_t>(character);
  __imp__sub_8247B9D0(call, base);
  const uint32_t player = PlayerInSlot(slot);
  if (!player) {
    REXLOG_INFO("[test] rival: the game made none");
    return;
  }
  SetU32(player + kControl, kRemote);
  SetHittable(player, true);
  g_slot.store(slot);
  g_player.store(player);
  REXLOG_INFO("[test] rival: made {:#x}, module {:#x}", player, U32(player + kModule));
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
    scripted_ = Byte(victim + kScripted);
    scripted_off_ = Byte(victim + kScriptedOff);
    SetHittable(victim, true);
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
  } else {
    SetByte(victim_ + kScripted, scripted_);
    SetByte(victim_ + kScriptedOff, scripted_off_);
  }
  static std::atomic<int> turned_away{0};
  if (hp < hp_ || turned_away.fetch_add(1) < 10) {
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
  t_control = U32(player + kControl);
  SetU32(player + kControl, kOwn);
  return true;
}

void EndInput(uint32_t player) {
  SetU32(player + kControl, t_control);
}

void TestArm(int character, bool as_own, bool whole_step) {
  g_as_own.store(as_own);
  g_whole_step.store(whole_step);
  g_fight.store(false);
  g_character.store(character);
}
void TestFight(bool on) { g_fight.store(on); }
void TestWholeStep(bool on) { g_whole_step.store(on); }
void TestSetHp(float hp) { g_set_hp.store(hp); }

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
  return fmt::format("char={} control={} steps={} state={} pos=({:.0f},{:.0f}) own=({:.0f},{:.0f}) skeleton={} deaths={}", U32(player + kCharacter),
                     U32(player + kControl), g_steps.load(), module ? U32(module + kState) : 0u, F32(player + kFeet), F32(player + kFeet + 4u),
                     own ? F32(own + kFeet) : 0.0f, own ? F32(own + kFeet + 4u) : 0.0f, guest::LooksLikeSkeleton(player),
                     U32(kStagePtr) ? U32(U32(kStagePtr) + kStageDeaths) : 0u);
}

}  // namespace harmony::rival

REX_HOOK_RAW(sub_8247B9D0) {
  const PPCContext before = ctx;
  __imp__sub_8247B9D0(ctx, base);
  if (before.r5.u32 == harmony::rival::kOwn) harmony::rival::MakeBeside(before, base);
}

// The player's hurt boxes: with a rival in the stage they are of the kind a player's attack touches.
REX_HOOK_RAW(sub_8244B018) {
  using namespace harmony::rival;
  const uint32_t player = ctx.r3.u32;
  if (!g_player.load(std::memory_order_relaxed) || !Is(g_player.load()) || !player || Is(player)) {
    __imp__sub_8244B018(ctx, base);
    return;
  }
  const uint8_t scripted = Byte(player + kScripted), off = Byte(player + kScriptedOff);
  SetHittable(player, true);
  __imp__sub_8244B018(ctx, base);
  SetByte(player + kScripted, scripted);
  SetByte(player + kScriptedOff, off);
}
