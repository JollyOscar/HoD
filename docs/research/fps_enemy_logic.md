# Enemies and shots that run faster above 60 FPS

Status: **Ectoplasm and Frozen Shade fixed and measured on the PC, 2026-12-26**, on main `1d779d6` (after v3.2.13), branch
`claude/fps-projectiles`. The Amalaric Sniper was fixed before, by upstream. Other enemies have not been looked at.

## How the game keeps time (read in the code)

- `sub_825BEF78(world, dt)` is the update loop: it walks the world's object list and calls `obj->vtable[4](obj, dt)` for every
  actor (players, enemies, shots, chests, gimmicks). `dt` is the frame's real time in seconds (`enemy_speed.cpp`, which hooks the loop).
- Objects mostly multiply `dt` by 60 to get "frames at 60 FPS", and move with `x += vx * dt`. That is why a higher frame rate limit is
  smoother, not faster (`pkg/src/README.md`, technical notes).
- The mod already changes `dt` in that loop: an enemy gets `dt x` the tier's enemy speed (Hard+ / Legend), the Endless wave speed and
  the Sorin crush slow-down. Shots and everything else get the real `dt`.
- Right after it the main loop runs a second one, `sub_825BF068(world, dt)`, over the same objects (`vtable[5]`). **The enemies' and
  shots' own logic (state machines, moving a shot) runs there**, with the real `dt`; the mod does not hook it.
- A few places still add a fixed step every frame (`+1` to a counter, `+1.0` to a float timer), written for the Xbox's fixed 60 FPS.
  At 144 FPS those run 2.4 times as fast.

## What was wrong

**Amalaric Sniper** (enemy `amala`, update `sub_822EE1F8`), fixed by upstream HarmonyRecomp: `HarmonyFrameStep(f0, f28)` at
0x822EE824 (how long the player is in sight before it draws), 0x822EFCE8 and 0x822F0384 (turning the bow, 5 degrees a frame).

**Frozen Shade** (`oferia`, class 0x821E4AE0, own logic `sub_82340EC8`) has two shots:

- The **ice shards** (class 0x821EC690, `sub_824DC668`) have a move function of their own, `sub_824DCFA0`. It is given the frame time
  but takes a fixed step from the game's table for the TV's refresh rate (1/59.94 s): 2 px every frame, at any frame rate. Their fade
  counts frames too.
- The **icicles** (class 0x821EC030, `sub_824D0388`) fly by time (800 px/s at every rate), but one that a hit knocked away falls
  faster by 9.8 every frame.
- Its own speeding up and slowing down, and how it breaks apart, count frames. How often it fires does not: that runs by time.

**Ectoplasm** (`fu_he`, class 0x821E2FF8, own logic `sub_822CFF10`) throws nothing. Its "projectile" is **its own charge** after a
hit, with the trail behind it (`sub_822D18F8`): it adds direction x speed to its place every frame, and the speed, the turn towards
the player (87% old direction, 13% new) and the 48 frames of wind-up are per frame as well.

### Before and after

Chapter 8, Normal, one solo bot, limits of 60 and 144 FPS (the game reached 131 to 144). px/s is the path over the frame times.

| | 60 FPS before | 144 before | 60 after | 144 after |
| --- | --- | --- | --- | --- |
| Ice shard: speed, px/s | 116 to 120 | 273 | 116 to 117 | 114 to 119 |
| Ice shard: life, s | about 0.64 | 0.28 | 0.65 | 0.64 to 0.66 |
| Ice shard: one every, ms | 33 | 35 | 35 | 35 |
| Icicle: flight, px/s | 800 | 800 | 800 | 800 |
| Icicle: one every, ms | 267 | 262 | 267 | 264 |
| Icicle knocked away: fall speed after 0.85 s, px/s | 510 | 1078 to 1098 | 500 | 500 |
| Ectoplasm's charge, its three phases, px/s | 171 / 247 / 162 | 403 / 544 / 336 | 199 / 237 / 139 | 173 / 245 / 163 |
| Ectoplasm's charge, length of the phases, s | 5.1 / 1.6 / 2.5 | 2.2 / 0.8 / 1.2 | 5.7 / 1.0 / 1.3 | 5.1 / 1.6 / 2.5 |

Ectoplasm's phases depend on where the player stands, so two runs at one rate differ too. At 60 FPS and below the hooks add exactly
nothing (offline test). Hard+ keeps its enemy speed: drifting and state times follow it, the charge does not, as before the fix.
After the fix at 144 FPS the shards, the icicles and the charge still hit the player, shots still vanish, and both death animations
take as long as at 60 (2.1 s and 1.7 s).

Left as they are: puffs of smoke in Ectoplasm's death (one every few frames) and flicker rolled every frame. They change no speed.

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

5. No such field, but it still looks fast? Add `--fps-motion` (and `--fps-hurt-ms 3000` for an enemy that only acts after a hit) and
   read the CSVs with `fps_probe.py motion`: speed, life and fire rate of every class, per rate. That is what found the shards: their
   step comes from a table, not from a counter.
6. **The field list covers the first loop only** (it compares an object before and after `vtable[4]`). What an enemy's own logic does in
   the second loop is not in it, so "no frame-counting fields" is not proof: neither the shards nor Ectoplasm's charge showed up. The
   motion numbers at 60 and 144 FPS are the proof.

## How to fix it (generic hooks)

A hook goes right before the instruction that uses the fixed amount and scales it by the frame's **share** of a 60 FPS frame (0.42 at
144 FPS). Math and offline test: `src/frame_step_core.h`, `tools/tests/frame_step_core_test.cpp`.

| The game does | Hook (`framerate_fixes.cpp`) | toml `registers` |
| --- | --- | --- |
| loads an amount per frame and uses it (a distance, an angle) | `HarmonyFrameScale` | `["f<amount>"]` |
| `fadds x,a,s` / `fsubs x,a,s` | `HarmonyFrameAdd` / `HarmonyFrameSub` | `["f<a>", "f<s>"]` |
| `fmuls v,v,k` (a speed dying down) | `HarmonyFrameDecay` | `["f<k>"]` |
| direction = old x keep + new x (1 - keep) | `BlendScale`, as in `HarmonyEctoplasmTurn` | the new direction |
| `addi c,c,1` / `addi c,c,-1` (whole counter) | one `HARMONY_FRAME_COUNTER(Name, 1)` / `(Name, -1)` line per place | `["r<c>", "r<object>"]` |
| `fadds f0,f0,f27` with `f27` = 1.0, `f28` = dt (the Sniper's shape) | `HarmonyFrameStep` (upstream) | `["f0", "f28"]` |

- **At 60 FPS and below the share is exactly 1.** Single frames are uneven (at 60 FPS one in ten is shorter than 15 ms), so a running
  average decides whether the game runs faster than 60 at all. So 30 FPS stays slow in these places, as it always was.
- The share comes from the frame's real time, set once a frame by the hook of `sub_825BEF78`. It works in both loops, and it leaves out
  the tier's enemy speed, which these places never followed.
- Whole counters keep the part of a frame not counted yet per object and never skip a value (a check like `== 48` still fires).
- `HarmonyFrameScale` changes the register: check that nothing later still reads the old value.
- The toml is codegen input: after a change `scripts/build.py` must run (it notices the changed toml and reruns codegen);
  `build_exe.ps1` alone does not apply a hook.

## Co-op

Each client runs its own copy of the enemies and shots with its own frame time, so a guest without the fix at 144 FPS still sees fast
shots. With the fix, clients at different rates see the same speed. Not tested with two players. Nothing is sent; no setting. Whether the build tag must
change at the release is the owner's call.
