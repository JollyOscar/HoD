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

// ---- Generic hooks (frame_step_core.h has the math and its offline test).
// Each goes in harmonyrecomp_config_tu2.toml as a [[midasm_hook]] right before the instruction that
// uses the fixed amount, with the registers in the order of the parameters. They change nothing at 60 FPS and below.
// Find the place with tools/fps_probe.py (which field counts frames) and tools/re/ppcgrep.py (where).

namespace {
harmony::frame_step::FrameShare g_share;
double Share() { return g_share.Get(); }
}  // namespace

namespace harmony::frame_step {
void OnFrame(double dt) { g_share.OnFrame(dt); }
}  // namespace harmony::frame_step

// An amount per frame in a register, used right after: registers = ["f<amount>"]. The register keeps
// the scaled value, so it must not be read for anything else later.
void HarmonyFrameScale(PPCRegister& amount) { amount.f64 *= Share(); }
void HarmonyFrameScale2(PPCRegister& a, PPCRegister& b) {
  a.f64 *= Share();
  b.f64 *= Share();
}

// "fadds x,acc,step" / "fsubs x,acc,step": registers = ["f<acc>", "f<step>"]
void HarmonyFrameAdd(PPCRegister& acc, PPCRegister& step) {
  acc.f64 += harmony::frame_step::Extra(step.f64, Share());
}
void HarmonyFrameSub(PPCRegister& acc, PPCRegister& step) {
  acc.f64 -= harmony::frame_step::Extra(step.f64, Share());
}

// "fmuls v,v,factor", a speed that dies down: registers = ["f<factor>"]
void HarmonyFrameDecay(PPCRegister& factor) { factor.f64 = harmony::frame_step::Decay(factor.f64, Share()); }

// Whole counters, "addi c,c,1" (or -1): each place keeps its own rests, so each gets its own function,
// made with this macro (one line per place), and registers = ["r<c>", "r<object>"] (object = the
// register with the object's address). The counter never skips a value.
#define HARMONY_FRAME_COUNTER(Name, Dir)                    \
  void Name(PPCRegister& counter, PPCRegister& obj) {       \
    static harmony::frame_step::GateTable<512> gates;       \
    counter.s64 += (Dir) * gates.Extra(obj.u32, Share());   \
  }

// ---- Ectoplasm (sub_822CFF10): its wind-up after a hit, 48 frames.
HARMONY_FRAME_COUNTER(HarmonyEctoplasmWindUp, 1)

// Ectoplasm's charge turns towards the player: 87% old direction, 13% new, every frame. x and y of the new one.
void HarmonyEctoplasmTurn(PPCRegister& x, PPCRegister& y) {
  const double scale = harmony::frame_step::BlendScale(0.87, Share());
  x.f64 *= scale;
  y.f64 *= scale;
}

// Frozen Shade's icicle (sub_824D0388) after a hit knocked it away: the fall speed already has this
// frame's +9.8 in it.
void HarmonyIcicleFall(PPCRegister& fall) { fall.f64 += harmony::frame_step::Extra(9.8, Share()); }
