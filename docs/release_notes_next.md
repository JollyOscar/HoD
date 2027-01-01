# Draft release notes: v3.3.11

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.10 is the live release; this lists what comes on top of it.

## Changes

- In co-op, a player could start a stage dead and turn into a skeleton right away, most likely after a failed run. Everybody now starts alive with full HP.
- The sound of a critical hit is a little quieter.

## Known issues

- The dead start was only reproduced in a test that forces it. If it still happens, the log of the player who started dead helps (`[mod] Spawn:`).
- Not tested: play over the real internet, and more than two players.

## At the release

- The netplay build tag is `2.04-ExMod3.3.11`: friends on an older version can't join. Nothing host-synced changed; the fix works on each player's own PC, so everybody needs it.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
