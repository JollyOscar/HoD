# Draft release notes: v3.3.0

**This is a draft, not a release.** Everything below is in `main` and has its line in the `changelog` of `mod_config.json`
(the in-game F9 notes). `PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.2.14 is the live release; this lists what `main` has on top of it (#174 to #181, and Dennis's clean-up rounds #182, #184 and #185, which change nothing in play but the two small fixes at the end of Fixes).

## New

- Sorin has an ultimate, Final Draw. In his awakened form, perfect draws earn bright diamonds (a hit that takes HP costs one). With five of them, press B without a direction on the ground: he draws again and again, everything goes quiet, and all the cuts open at once on everything round him. Nothing can hurt him while it lasts, and it ends the awakened form.
- Sorin: Y can be charged. Hold it until his sheath glints, then let go: a bigger distant cut with seven hits instead of four, for 18 MP. A quick press is the same cut as before and now leaves when you let go of Y. Without the MP for the big one, the normal one comes.
- When the game closes itself because the graphics card stopped responding, it now leaves a crash file in `game/logs`. Send that file and the newest `.log` next to it when you report a crash.

## Changes

- Sorin's buttons: B with no direction, on the ground, starts the awakened form (was Up + B), and in it the ultimate. Press B twice quickly to leave the form early. The dash cut needs left or right + B on the ground; in the air B alone still does it. Down + B is still the counter. Up + B does nothing for now.
- Sorin's awakened form costs all five diamonds instead of three and makes him 20% stronger instead of 5%. It uses 6 MP a second instead of 9, and perfect draws give half their usual MP back in it (before: none).
- Sorin's skills cost less MP: distant cut 10.5 (was 14), dash cut 7 (was 10), orbiting blades 16 (was 22).
- Sorin's attack effects are redrawn. The perfect draw tears a ragged rift open, the distant cut is one big stroke, the dash is a single cut instead of three claw marks, and the counter has its own effect. The colours still follow his sword.
- Sorin is as tall as the rest of the cast, with shorter legs, a leaner stance, a smaller run and a shorter sheath. His attacks reach as far as before.
- Sorin's voice is a little higher (still lower than Soma's). He awakens with a powerful "hmph" instead of a roar, and he has a long death cry.
- Sorin's slashes, skills and fire are a little quieter, and other players hear him by distance: normal near them, silent about three screens away. His dual crush is still heard by everyone.

## Fixes

- Sorin no longer stops when you start a charge. Hold X while you walk, turn or land and he keeps going. Press X standing still and then push the stick, and he breaks off the swing and walks on while he charges. Quarter circle + X works as before.
- In a dual crush with Sorin nobody shouts "Aura Blast" anymore, which is another attack. The partner gives a battle cry, and Sorin shouts on the last cut before the glass breaks.
- A mod page over the main menu (Achievements, Customization) can be opened again if it once failed to open (#182).
- Loot viewer: the "Missing (<9)" filter is now "Missing (not full)", and counts skills that level by copies up to 15 (#182).

## Known issues

- None of this has been played over real internet. The ultimate, the chargeable Y and the new buttons were tested with two bots on one PC, each before all eight changes were in one build.

## At the release

- **The netplay build tag must change:** the charged distant cut (#179) is host-synced, because an older build draws a friend's big cut as the small one. The version bump to 3.3.0 changes the tag (`2.04-ExMod<version>`).
- **Compile first:** `build_exe.ps1`, then `build_mod.py --build --exe`. `main` as a whole has not been compiled or bot-tested yet: each PR was built with only some of the others. A cloud type check against the real SDK found no error in any of its C++ files (#188), but that is not a build. The PC runbook's v3.3.0 round covers this.
- New files the build copies into `hrmod`: `sorin_fx.bin` (his effect pictures), `sorin_ultimate.wav` and `sorin_ult_ready.wav`. Without `sorin_fx.bin` his skills show only lines and sparks, and the log says so at startup.
- **Numbers for Dennis** (#141; Alex didn't hold the merges for them): Final Draw 7.5 x ATK over its hits (then x1.20 for the form), 2 s of no damage taken, 230 px to both sides; the awakened form at x1.20, 6 MP a second and half MP back; the MP cuts above; the charged distant cut at 18 MP, 1.7 x ATK, 0.8 s hold. All in `kTune` (`sorin_moves_core.h`, `sorin_ultimate_core.h`).
- Still open, not part of this release unless merged first (each has its changelog line ready; add its notes here when it merges):
  - #173: Sorin's skills level up with use (on today's `main`).
  - #186: Sorin's rising cut on Up + B (stacked on #173, merge that first). Then the Changes line about Up + B no longer says "does nothing for now".
  - #187: a partner's dual crush no longer costs Sorin his Final Draw (the diamonds come back before the burst).
  - #188: the cloud type-check tool (no change in the game).
  Each needs the PC round (compile, bots, a look) before it merges.
