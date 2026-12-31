# Draft release notes: v3.3.8

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.7 is the live release; this lists what comes on top of it: #238.

## Changes

- The X of Start countdown looks like the game's own button. So do the buttons on the Curses and Practice pages.

## Fixes

- Your player card and your friends' cards in the lobby stay on while a chapter loads. They used to turn back into plain paper cards.

## Known issues

- Not tested: play over the real internet, and more than two players.

## At the release

- The netplay build tag is `2.04-ExMod3.3.8`: friends on an older version can't join.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
