# Draft release notes: v3.2.14

**This is a draft, not a release.** Everything below is in `main` and has its line in the `changelog` of `mod_config.json`
(the in-game F9 notes). `PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.

## New

- Boss Rush and Endless can go straight from a boss's Results screen into the next stage, without the lobby in between. Turn it on in F6 > Boss Rush: "Skip the lobby between bosses" (off by default). In co-op the host's setting counts for everyone. Leave it off if you want to change gear or characters between bosses.
- You can type with a controller. Press A on a text box, in F6 or in Customization, and an on-screen keyboard opens: D-pad moves, A types, X deletes, Y is space, Start is done, B closes it and keeps the text. Off switch: F6 > Controls > Controller.
- Sorin has a counter: Down + B. He holds the hilt for a moment, and a hit in that moment does him no harm and is answered by a free perfect draw. If nothing hits him, he has to wait a second before the next one. His dash cut stays on B while standing.
- Sorin has three achievements of his own, under SORIN VALCREST in the Achievements list: One Draw (finish a boss with a perfect draw), Unbroken (land 5 perfect draws in a row without being hit) and Nothing to Discuss (clear a chapter on Hard+ or Legend without a single normal sword swing).

## Changes

- Sorin: his Y hand is gone from the Offensive Gear page, because Y is his distant cut. A sword that was still in it comes off by itself and no longer adds its stats; you still own it.
- Sorin: Cold Courtesy +1, Silver Hair Cord +1, Mourning Half-Cape +1 and Measured Steps +1 show 4 stars instead of 5. Their stats and drops stay the same.

## Fixes

- Above 60 FPS, Ectoplasm's charge and the ice shards of Frozen Shade are no longer faster than at 60. At 144 FPS they were more than twice as fast.
- Boss Rush: Chapter 3 now starts the whole party on the hammer instead of behind Menace. The Endless and F3 boss warps use the same spot.
- Sorin: only a hit that takes HP stops his quickdraw or costs a focus pip. A hit the game turned away (no HP lost) used to do both.
- Auras: the previews in F6 > Character > Aura and in Color Palettes show Alucard, Shanoa, Maria, Simon and Fuma as one standing figure in the middle. An aura fades out with a dying character, no longer blinks after a short stutter, and lies under the darkness and the breaking glass of Sorin's dual crush, not over them.
- Sorin stands in the middle of his aura in the aura preview, with his idle animation playing.
- With an aspect ratio other than 16:9, ping and teammate arrows, Sorin's effects and card auras follow the game's picture and no longer sit in the black bars or off target. Other aspect ratios are still experimental.

## Known issues

- Controller keyboard: the left stick doesn't move the keys; use the D-pad.
- Lobby skip: tested with up to 3 players on one PC, not over real internet.
- Other aspect ratios are still experimental: the HUD, menus and corner overlays keep their 16:9 shape in the middle.
- Above 60 FPS, enemies other than the Amalaric Sniper, Ectoplasm and Frozen Shade may still be too fast. Please report them by name.

## At the release

- The netplay build tag must change: the lobby skip adds a message between host and guests.
- `harmonyrecomp_config_tu2.toml` changed (Ectoplasm and Frozen Shade): build with `scripts/build.py` (codegen), not only `build_exe.ps1`.
- Still open: #159 (Sorin's skill-level test), waiting for a decision. It is not part of this release.
