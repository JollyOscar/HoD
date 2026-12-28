// Rival (in work, a probe): see rival.h.
//
// What the game does (read from its code, docs in the plan):
//   sub_8245C990  makes a player: r3 place in the roster, r4 slot; returns its handle. It loads the character's module and pictures.
//   sub_82479998  (the stage scene) calls it in solo for slot 0 and then sets the player up itself (address 0x8247A244 on): what
//                 SetUp does here. In co-op it calls sub_8247B9D0 per lobby player, which does both and enters it into the party.
// So there are several ways to make a second one; the probe tries them one after the other (Way), a stage each.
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

extern "C" REX_FUNC(__imp__sub_8245C990);  // makes a player object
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
constexpr uint32_t kOutfit = 88u, kPad = 2356u, kNetId = 2360u, kReadsPad = 2380u, kSince = 2388u, kSinceSeconds = 2396u;  // as the scene fills them
constexpr uint32_t kSetUpMethod = 24u, kSinceStart = 0x82931880u, kSecondsStart = 0x82102FDCu;
constexpr uint32_t kOwn = 1u, kRemote = 2u;
constexpr uint32_t kSave = 0x82933588u, kSaveIsSolo = 4038u, kSaveUnhurt = 19404u;  // bytes; the second = nothing has hurt the player yet
constexpr uint32_t kStagePtr = 0x8291D9C8u, kStageDeaths = 84u;
constexpr uint32_t kRosterPtr = 0x8291D968u;  // the list of characters and players

std::atomic<int> g_character{0};
std::atomic<int> g_way{0};
std::atomic<bool> g_whole_step{false}, g_fight{false}, g_waiting{false};
std::atomic<bool> g_was_hit{false}, g_has_hit{false};  // what the probe has to show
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
void SetUp(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t control) {
  const uint32_t module = U32(player + kModule);
  SetU32(player + kControl, control);
  REXLOG_INFO("[test] rival: setting up {:#x}, module {:#x}, control {}", player, module, control);
  if (module) {
    const KeepRegisters keep(ctx);
    ctx.r3.u64 = module;
    ctx.r4.u64 = control;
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

// `ctx` = the registers at a place where the scene itself makes players (kept); `scene` = the scene.
void Make(PPCContext& ctx, uint8_t* base, uint32_t scene) {
  constexpr uint32_t kSlot = 1u;
  const int character = g_character.load();
  const auto way = static_cast<Way>(g_way.load());
  if (PlayerInSlot(kSlot)) {
    REXLOG_INFO("[test] rival: slot {} is taken", kSlot);
    return;
  }
  const KeepRegisters keep(ctx);
  ctx.r3.u64 = static_cast<uint32_t>(character);
  sub_8245C6E8(ctx, base);  // character -> place in the roster
  const uint32_t place = ctx.r3.u32;
  REXLOG_INFO("[test] rival: way {}, character {} (roster {}), slot {}, scene {:#x}", static_cast<int>(way), character,
              static_cast<int32_t>(place), kSlot, scene);
  if (place == 0xFFFFFFFFu) return;
  const uint32_t roster = U32(kRosterPtr), r28 = ctx.r28.u32;
  if (way == Way::kLobbyCall) {
    ctx.r3.u64 = scene;
    ctx.r4.u64 = 1u;  // network id
    ctx.r5.u64 = kRemote;
    ctx.r6.u64 = place;
    ctx.r7.u64 = kSlot;
    ctx.r8.u64 = 0u;
    ctx.r9.u64 = 0u;
    ctx.r10.u64 = static_cast<uint32_t>(character);
    sub_8247B9D0(ctx, base);
    REXLOG_INFO("[test] rival: the party's call came back");
  } else {
    ctx.r3.u64 = place;
    ctx.r4.u64 = kSlot;
    __imp__sub_8245C990(ctx, base);
    REXLOG_INFO("[test] rival: the game made handle {:#x}", ctx.r3.u32);
  }
  REXLOG_INFO("[test] rival: roster {:#x} -> {:#x}, r28 {:#x} -> {:#x} (both must be unchanged)", roster, U32(kRosterPtr), r28, ctx.r28.u32);
  const uint32_t player = PlayerInSlot(kSlot);
  if (!player) {
    REXLOG_INFO("[test] rival: nobody in slot {}", kSlot);
    return;
  }
  if (way != Way::kLobbyCall) SetUp(ctx, base, player, way == Way::kInsideRemote ? kRemote : kOwn);
  SetU32(player + kControl, kRemote);
  SetHittable(player, true);
  g_slot.store(kSlot);
  g_player.store(player);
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
  if (hp < hp_) (kind_ == Kind::kOnRival ? g_was_hit : g_has_hit).store(true);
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

void AfterSceneStep(PPCContext& ctx, uint8_t* base, uint32_t scene) {
  if (g_waiting.exchange(false)) Make(ctx, base, scene);
}

void TestArm(int character, Way way) {
  g_way.store(static_cast<int>(way));
  g_whole_step.store(false);
  g_was_hit.store(false);
  g_has_hit.store(false);
  g_fight.store(false);
  g_character.store(character);
}
void TestFight(bool on) { g_fight.store(on); }
void TestWholeStep(bool on) { g_whole_step.store(on); }
void TestSetHp(float hp) { g_set_hp.store(hp); }
bool TestThere() { return Is(g_player.load()); }
bool TestProven() { return g_was_hit.load() && g_has_hit.load(); }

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

// Slot 0 = this PC's player, made while a solo stage loads.
REX_HOOK_RAW(sub_8245C990) {
  using namespace harmony::rival;
  const uint32_t slot = ctx.r4.u32, scene = ctx.r21.u32;  // the scene keeps itself in r21
  __imp__sub_8245C990(ctx, base);
  if (slot != 0u) return;
  g_player.store(0u);
  g_waiting.store(false);
  g_steps.store(0);
  g_brain = {};
  if (g_character.load() <= 0 || !harmony::testbot::Active()) return;
  if (Byte(kSave + kSaveIsSolo) == 0u) {
    REXLOG_INFO("[test] rival: not a solo stage");
    return;
  }
  const auto way = static_cast<Way>(g_way.load());
  if (way == Way::kInside || way == Way::kInsideRemote) {
    Make(ctx, base, scene);
  } else {
    g_waiting.store(true);
  }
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
