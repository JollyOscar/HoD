# Draft release notes: v3.3.0

**This is a draft, not a release.** Everything below is in `main` and has its line in the `changelog` of `mod_config.json`
(the in-game F9 notes). `PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.2.14 is the live release; this lists what `main` has on top of it (#173, #174 to #181, #189, #191, #192, and Dennis's clean-up rounds #182, #184 and #185, which change nothing in play but the two small fixes at the end of Fixes).

## New

- Sorin has an ultimate, Final Draw. In his awakened form, perfect draws earn bright diamonds (a hit that takes HP costs one). With five of them, press B without a direction on the ground: he draws again and again, everything goes quiet, and all the cuts open at once on everything round him. Nothing can hurt him while it lasts, and it ends the awakened form.
- Sorin: Y can be charged. Hold it until his sheath glints, then let go: a bigger distant cut with seven hits instead of four, for 18 MP. A quick press is the same cut as before and now leaves when you let go of Y. Without the MP for the big one, the normal one comes.
- Sorin has a new move, the rising cut: Up + B on the ground. He leaps up swinging his sword from below like an uppercut, hits up to three times, catches flyers and tall bosses, and spins once around on the way down. It reaches only right in front of him. Nothing can hurt him as he starts, and from the top he can go on with any of his air moves. 7 MP (#189).
- Sorin's skills level up with use, like the other hunters' subweapons: Awakened Form (B), Rising Cut (Up + B), Dash Cut (left or right + B), Counter Draw (Down + B), Distant Cut (Y) and Orbiting Blades (Up + Y, and now RB too). They have names, icons and level bars on his Offensive Gear page, and F6 > Character > Sorin's Moves shows every level. A skill starts at 80% of its damage and reaches 128% at level 15; the Awakened Form drains 2% less MP a level. Levels 10 to 12 need Hard+ unlocked, 13 to 15 Legend (#173).
- When the game closes itself because the graphics card stopped responding, it now leaves a crash file in `game/logs`. Send that file and the newest `.log` next to it when you report a crash.

## Changes

- Sorin's buttons: B with no direction, on the ground, starts the awakened form (was Up + B), and in it the ultimate. Press B twice quickly to leave the form early. The dash cut needs left or right + B on the ground; in the air B alone still does it. Down + B is still the counter. Up + B is the new rising cut.
- Sorin's awakened form costs all five diamonds instead of three and makes him 20% stronger instead of 5%. It uses 6 MP a second instead of 9, and perfect draws give half their usual MP back in it (before: none).
- Sorin's skills cost less MP: distant cut 10.5 (was 14), dash cut 7 (was 10), orbiting blades 16 (was 22).
- Sorin's attack effects are redrawn. The perfect draw tears a ragged rift open, the distant cut is one big stroke, the dash is a single cut instead of three claw marks, and the counter is two big slashes with a move of its own instead of a perfect draw. The colours still follow his sword.
- Sorin reaches less far, closer to the other characters: quickdraw 110 px (was 170), perfect draw and counter 145 (was 230), dash cut 190 (was 289), distant cut on enemies up to 260 away (was 760). Damage, MP and timing are the same. The distant cut can now also hit an enemy right in front of him (#192).
- Sorin is as tall as the rest of the cast, with shorter legs, a leaner stance, a smaller run and a shorter sheath. His attacks reach as far as before.
- Sorin's voice is a little higher (still lower than Soma's). He awakens with a powerful "hmph" instead of a roar, and he has a long death cry.
- Sorin's slashes, skills and fire are a little quieter, and other players hear him by distance: normal near them, silent about three screens away. His dual crush is still heard by everyone.

## Fixes

- Sorin no longer stops when you start a charge. Hold X while you walk, turn or land and he keeps going. Press X standing still and then push the stick, and he breaks off the swing and walks on while he charges. Quarter circle + X works as before.
- In a dual crush with Sorin nobody shouts "Aura Blast" anymore, which is another attack. The partner gives a battle cry, and Sorin shouts on the last cut before the glass breaks.
- Sorin no longer dashes, slashes or spends MP behind the pages when you press his buttons in a grimoire during a stage (#191).
- A mod page over the main menu (Achievements, Customization) can be opened again if it once failed to open (#182).
- Loot viewer: the "Missing (<9)" filter is now "Missing (not full)", and counts skills that level by copies up to 15 (#182).

## Known issues

- None of this has been played over real internet. The ultimate, the chargeable Y and the new buttons were tested with two bots on one PC, each before all eight changes were in one build.

## At the release

- **The netplay build tag must change:** the charged distant cut (#179) is host-synced, because an older build draws a friend's big cut as the small one. The version bump to 3.3.0 changes the tag (`2.04-ExMod<version>`).
- **Compile first:** `build_exe.ps1`, then `build_mod.py --build --exe`. `main` as a whole has not been compiled or bot-tested yet: each PR was built with only some of the others. A cloud type check against the real SDK found no error in any of its C++ files (#188), but that is not a build. The PC runbook's v3.3.0 round covers this.
- New files the build copies into `hrmod`: `sorin_fx.bin` (his effect pictures), `sorin_ultimate.wav` and `sorin_ult_ready.wav`. Without `sorin_fx.bin` his skills show only lines and sparks, and the log says so at startup.
- **Numbers for Dennis** (#141; Alex didn't hold the merges for them): the rising cut at 7 MP, 1.35 x ATK over three cuts, 0.17 s safe, 0.65 s cooldown; #173's skills from 80% to 128%; Final Draw 7.5 x ATK over its hits (then x1.20 for the form), 2 s of no damage taken, 230 px to both sides; the awakened form at x1.20, 6 MP a second and half MP back; the MP cuts above; the charged distant cut at 18 MP, 1.7 x ATK, 0.8 s hold. All in `kTune` (`sorin_moves_core.h`, `sorin_ultimate_core.h`).
- Still open, not part of this release unless merged first: #187 (a partner's dual crush no longer costs Sorin his Final Draw: the diamonds come back before the burst; its changelog line is ready) and #188 (the cloud type-check tool, no change in the game). #187 needs the PC round before it merges.
