// harmonyrecomp - game logic that counts frames instead of time.
//
// The game measures the time of every frame and hands it to the objects
// (seconds; they mostly scale it by 60 to get "frames at 60 FPS"). A few
// places still add 1 per frame, written for the Xbox's fixed 60 FPS; above
// 60 FPS (frame rate limit 90/120/144/unlocked) those run faster. Each is
// patched with a mid-asm hook (harmonyrecomp_config_tu2.toml) right before
// the "fadds f0,f0,f27" (f27 = 1.0) that adds the frame: the hook adds the
// frame's time in 60 FPS frames instead (f28 = the frame time in seconds).

#include <rex/ppc/context.h>

#include "frame_step.h"
#include "frame_step_core.h"

// Amalaric Sniper (enemy "amala", update sub_822EE1F8): the counter at
// +0xF7F8 counts how long the player has been in its sight before it draws
// the bow (0x822EE824), and then turns the bow towards the player
// (0x822EFCE8, 0x822F0384: 5 degrees per frame). At 144 FPS it reacted and
// aimed 2.4 times as fast.
void HarmonyFrameStep(PPCRegister& f0, PPCRegister& f28) {
  f0.f64 += f28.f64 * 60.0 - 1.0;
}

// ---- Generic hooks for the next fixes (frame_step_core.h has the math and its offline test).
// Each goes in harmonyrecomp_config_tu2.toml as a [[midasm_hook]] right before the game's own add,
// with the registers listed in the order of the parameters. Find the place with
// tools/fps_probe.py (which field counts frames) and tools/re/ppcgrep.py (where it is added).

namespace {
thread_local double g_loop_dt = 0.0;
}

namespace harmony::frame_step {
void SetLoopDt(double dt) { g_loop_dt = dt; }
double LoopDt() { return g_loop_dt; }
}  // namespace harmony::frame_step

// "fadds acc,acc,step" with the frame time in a register (like f28 above):
//   registers = ["f<acc>", "f<step>", "f<dt>"]
void HarmonyFrameStepBy(PPCRegister& acc, PPCRegister& step, PPCRegister& dt) {
  acc.f64 += harmony::frame_step::FloatExtra(step.f64, dt.f64);
}

// The same where no register holds the frame time: the update loop's dt for this object.
//   registers = ["f<acc>", "f<step>"]
void HarmonyFrameStepLoop(PPCRegister& acc, PPCRegister& step) {
  acc.f64 += harmony::frame_step::FloatExtra(step.f64, harmony::frame_step::LoopDt());
}

// "fsubs acc,acc,step" (a timer counting down): registers = ["f<acc>", "f<step>", "f<dt>"]
void HarmonyFrameStepDownBy(PPCRegister& acc, PPCRegister& step, PPCRegister& dt) {
  acc.f64 -= harmony::frame_step::FloatExtra(step.f64, dt.f64);
}
void HarmonyFrameStepDownLoop(PPCRegister& acc, PPCRegister& step) {
  acc.f64 -= harmony::frame_step::FloatExtra(step.f64, harmony::frame_step::LoopDt());
}

// Whole counters, "addi c,c,1" (or "addi c,c,-1"): each place needs its own gates, so each gets its
// own function, made with this macro (one line per place, below), and the toml entry
//   name = "<Name>", registers = ["r<c>", "r<object>"]   (object = the register with the object's address)
// The counter never moves by more than one in a frame, so equality checks still see every value.
#define HARMONY_FRAME_COUNTER(Name, Dir)                                                    \
  void Name(PPCRegister& counter, PPCRegister& obj) {                                     \
    static harmony::frame_step::GateTable<512> gates;                                     \
    counter.s64 += (Dir) * gates.Extra(obj.u32, harmony::frame_step::LoopDt());           \
  }

// HARMONY_FRAME_COUNTER(HarmonyEctoplasmShotTimer, 1)   // example: one line per patched place
