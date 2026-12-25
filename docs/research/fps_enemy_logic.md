# Enemies and shots that run faster above 60 FPS

Status: **groundwork, 2026-12-25**, on main `5d3c0e4` (v3.2.11), branch `claude/fps-projectiles`. Read in the code here (no game
code or game files in the cloud). Nothing below was measured in the game yet: the first PC run of `fps_probe` does that.
What is marked *guess* is a guess.

## How the game keeps time (read in the code)

- `sub_825BEF78(world, dt)` is the update loop: it walks the world's object list and calls `obj->vtable[4](obj, dt)` for every
  actor (players, enemies, shots, chests, gimmicks). `dt` is the frame's real time in seconds (`enemy_speed.cpp`, which hooks the loop).
- Objects mostly multiply `dt` by 60 to get "frames at 60 FPS", and move with `x += vx * dt`. That is why a higher frame rate limit is
  smoother, not faster (`pkg/src/README.md`, technical notes).
- The mod already changes `dt` in that loop: an enemy gets `dt x` the tier's enemy speed (Hard+ / Legend), the Endless wave speed and
  the Sorin crush slow-down. Shots and everything else get the real `dt`.
- A few places still add a fixed step every frame (`+1` to a counter, `+1.0` to a float timer), written for the Xbox's fixed 60 FPS.
  At 144 FPS those run 2.4 times as fast.

## What is fixed so far

Only the **Amalaric Sniper** (enemy `amala`, update `sub_822EE1F8`), by upstream HarmonyRecomp, not by the mod:
`src/framerate_fixes.cpp` `HarmonyFrameStep(f0, f28)` adds `f28 x 60 - 1` right before `fadds f0,f0,f27` (`f27` holds 1.0,
`f28` the frame time), so the add becomes "frame time in 60 FPS frames". Three `[[midasm_hook]]` entries in
`harmonyrecomp_config_tu2.toml` (0x822EE824: how long the player is in sight before it draws; 0x822EFCE8 and 0x822F0384: turning the
bow, 5 degrees a frame). The 1.04 config (`harmonyrecomp_config.toml`) has none: the build uses title update 2.

## What is still wrong

`pkg/src/README.md`, known issues: "Above 60 FPS a few enemies may still act faster than intended (logic that counts frames), e.g.
Ectoplasm and Frozen Shade projectiles." Codenames: Frozen Shade = `oferia` (`achievements.cpp`), Ectoplasm: not in the repo
(`tools/fps_probe.py where Ectoplasm` finds it from the player's files). Their chapters are not in the repo either; the same command lists them.

Why their shots are fast is not known yet. Likely shapes, all frame-counted (*guess*): a shot's own timer or lifetime, a speed that grows
by a fixed amount a frame, a homing turn a frame (like the Sniper's bow), or the enemy's fire timer. The probe tells which.

## How to find the place (new tools on the branch)

1. `python mod_workspace/tools/fps_probe.py where oferia` (or a part of the shown name) lists the chapters and spots where it stands.
2. `python mod_workspace/tools/bot_test.py run fps_probe --fps-enemy oferia --chapter N` puts one solo bot (God Mode) next to it and
   probes 8 s at 60 FPS, then 8 s at 144 FPS in the same stage. The probe (`src/fps_probe.cpp`, test bed only) copies the first 4 KB
   of every object (64 KB of the named enemy, the Sniper's counter sits at +0xF7F8) before its update and compares after. Per class
   (vtable) and offset it logs the first 16 changes.
3. `python mod_workspace/tools/fps_probe.py report <bot log>` compares the two probes. A field whose step per update is the same at
   both rates counts frames (**FRAMES**, the bug); one whose step shrinks to 60/144 counts time (**TIME**, fine). Each line gives the
   class's update function and the offset, byte and halfword counters at their own offset.
4. `python mod_workspace/tools/re/ppcgrep.py --func sub_<update> --lines 4000` and look for the store to that offset
   (`+ <offset>)` in the C++, `<offset>(rN)` in the asm comments). Just before it is the add of the constant step. A shot class is a
   class that is not an enemy and whose objects come and go while the enemy fires; its update function is usually near the enemy's.
   An update address from 0x83000000 up is in a DLL module, whose own `harmonyrecomp_dll*.toml` takes the hook.

Check the tool once on what is already fixed: `fps_probe --fps-enemy amala --chapter <its chapter>` should show the Sniper's +0xF7F8 as TIME.

## How to fix it (generic hooks on the branch)

Hooks go right before the game's own add, so after it the total is "step x frames at 60 FPS" (math and offline test:
`src/frame_step_core.h`, `tools/tests/frame_step_core_test.cpp`). At 60 FPS they add nothing.

| The game does | Hook (`framerate_fixes.cpp`) | toml `registers` |
| --- | --- | --- |
| `fadds a,a,s` with the frame time in a register | `HarmonyFrameStepBy` | `["f<a>", "f<s>", "f<dt>"]` |
| `fadds a,a,s`, no frame time at hand | `HarmonyFrameStepLoop` (the loop's `dt` for this object) | `["f<a>", "f<s>"]` |
| `fsubs a,a,s` (a timer counting down) | `HarmonyFrameStepDownBy` / `HarmonyFrameStepDownLoop` | the same |
| `addi c,c,1` / `addi c,c,-1` (whole counter) | one `HARMONY_FRAME_COUNTER(Name, 1)` / `(Name, -1)` line per place | `["r<c>", "r<object>"]` |
| `fadds f0,f0,f27` with `f27` = 1.0, `f28` = dt (the Sniper's shape) | `HarmonyFrameStep` (upstream) | `["f0", "f28"]` |

- The loop's `dt` is the one this object was given, so an enemy's counters follow the tier's enemy speed like the rest of it.
- Whole counters keep the part of a frame not counted yet per object, never move by more than one in a frame (a check like `== 40`
  still fires) and so run slow below 60 FPS, as today. Floats keep time at every rate, 30 FPS included.
- The toml is codegen input: after a change `scripts/build.py` must run (it notices the changed toml and reruns codegen);
  `build_exe.ps1` alone does not apply a hook.
- A hook outside the update loop (drawing, a menu) sees no `dt` and changes nothing, so the `Loop` hooks are safe there but don't fix it.

## Co-op

Each client runs its own copy of the enemies and shots with its own frame time, so a guest without the fix at 144 FPS still sees fast
shots, and two clients at different rates see them at different speeds today. Nothing is sent; no setting. Whether the build tag must
change at the release is the owner's call.
