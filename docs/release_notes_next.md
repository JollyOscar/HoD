# Draft release notes: v3.3.0

**This is a draft, not a release.** Everything below is in `main` and has its line in the `changelog` of `mod_config.json`
(the in-game F9 notes). `PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.2.14 is the live release; this lists what `main` has on top of it (#173 to #182, #184, #185, #187, #189, #191 to #196 to #198).

## New

- Sorin has an ultimate, Final Draw. In his awakened form, perfect draws earn bright diamonds (a hit that takes HP costs one). With five of them, press B without a direction on the ground: he draws again and again, everything goes quiet, and all the cuts open at once on everything round him. Nothing can hurt him while it lasts, and it ends the awakened form. If something else, like a cutscene, cuts it off before the cuts open, he keeps his diamonds and the form.
- Sorin: Y can be charged. Hold it until his sheath glints, then let go: a bigger distant cut with seven hits instead of four, for 18 MP. A quick press is the same cut as before and now leaves when you let go of Y. Without the MP for the big one, the normal one comes.
- Sorin can charge in the middle of any of his moves. Hold X or Y during a dash cut, rising cut, counter, jump or fall: the move plays on while he charges, and the draw or distant cut follows as soon as you let go and the move allows it. A charge you already hold also survives these moves now. Friends see the glint of his full charge.
- Sorin's skills level up with use, like the other hunters' subweapons: Awakened Form, Dash Cut, Rising Cut, Counter Draw, Distant Cut and Orbiting Blades. A skill starts at 80% of its damage, passes 100% at level 7 and reaches 128% at level 15. Levels 10 to 12 need Hard+ unlocked, 13 to 15 Legend. At level 9 each one gains something, like the other hunters' subweapons do: one more light hit for Dash Cut, Rising Cut, Counter Draw and both Distant Cuts, a fifth orbiting blade, and one bright diamond at the start of the Awakened Form. The reach stays the same.
- Sorin has a rising cut: press Up + B on the ground and he slides in low and swings his sword straight up, up to three hits. Enemies that are not bosses, huge or fixed to their place go up with him, and he can act right after the last hit, so he can follow up in the air. 7 MP.
- Every character has three achievements of their own now, 45 points each, under their name in the Achievements list. 32 are new, and Soul Keeper moved to Soma. Chapters you cleared before count where the stage log has them.
- When the game closes itself because the graphics card stopped responding, it now leaves a crash file in `game/logs`. Send that file and the newest `.log` next to it when you report a crash.

## Changes

- Sorin's buttons: B with no direction, on the ground, starts the awakened form (was Up + B), and in it the ultimate. Press B twice quickly to leave the form early. The dash cut needs left or right + B on the ground; in the air B alone still does it. Down + B is still the counter. Up + B is his new rising cut. RB sends out the orbiting blades too, like Up + Y.
- Sorin's awakened form costs all five diamonds instead of three and makes him 20% stronger instead of 5%. It uses 6 MP a second instead of 9, and perfect draws give half their usual MP back in it (before: none).
- Sorin's skills cost less MP: distant cut 10.5 (was 14), dash cut 7 (was 10), orbiting blades 16 (was 22).
- Sorin's attack effects are redrawn. The perfect draw tears a ragged rift open, the distant cut is one big stroke, the dash is a single cut instead of three claw marks, and the counter is two big slashes with a move of its own instead of a perfect draw. The colours still follow his sword.
- Sorin is as tall as the rest of the cast, with shorter legs, a leaner stance, a smaller run and a shorter sheath.
- Sorin reaches less far, closer to the other characters: quickdraw 110 px (was 170), perfect draw and counter 145 (was 230), dash cut 190 (was 289), distant cut on enemies up to 260 away (was 760). The distant cut can now also hit an enemy right in front of him.
- Sorin's voice is a little higher (still lower than Soma's). He awakens with a powerful "hmph" instead of a roar, and he has a long death cry.
- Sorin's slashes, skills and fire are a little quieter, and other players hear him by distance: normal near them, silent about three screens away. His dual crush is still heard by everyone.

## Fixes

- Sorin no longer stops when you start a charge. Hold X while you walk, turn or land and he keeps going. Press X standing still and then push the stick, and he breaks off the swing and walks on while he charges. Quarter circle + X works as before.
- In a dual crush with Sorin nobody shouts "Aura Blast" anymore, which is another attack. The partner gives a battle cry, and Sorin shouts on the last cut before the glass breaks.
- Sorin's moves no longer go off while a grimoire is open.
- Achievements and Customization in the main menu can be opened again if they once failed to open.
- Loot viewer: the "Missing (<9)" filter is now "Missing (not full)", and counts skills that level by copies up to 15.

## Known issues

- None of this has been played over real internet.

## At the release

- The netplay build tag is `2.04-ExMod3.3.0`: friends on an older version can't join.
- New files the build copies into `hrmod`: `sorin_fx.bin` (his effect pictures), `sorin_ultimate.wav` and `sorin_ult_ready.wav`. Without `sorin_fx.bin` his skills show only lines and sparks, and the log says so at startup.
- Dennis can still change Sorin's numbers (#141, #172). They are in `kTune` (`sorin_moves_core.h`, `sorin_ultimate_core.h`).
