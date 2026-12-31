# Draft release notes: v3.3.9

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.8 is the live release; this lists what comes on top of it: #240, #241.

## New

- Critical hits, on every difficulty. Each hit with a weapon, subweapon, soul, spell or glyph has a chance to do 1.5 times its damage: 1% for every 4 LCK, up to 25%. The number of a critical hit is larger, gold with a dark red edge, and ends with an exclamation mark, and you hear a sound of its own. Dual crushes never crit.

## Fixes

- The Prestige label of the lobby no longer shows on the next page while the book turns, for example over Status when you choose Preparations. The orb beside it, there and in the main menu, waits until the page lies flat.

## Known issues

- Not tested: play over the real internet, more than two players, and critical hits on Hard+ and Legend.

## At the release

- The netplay build tag is `2.04-ExMod3.3.9`: friends on an older version can't join. Critical hits are host-synced, so everybody in a room needs this version.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
