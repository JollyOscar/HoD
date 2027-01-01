# Draft release notes: v3.3.10

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.9 is the live release; this lists what comes on top of it.

## Changes

- On Legend, the two Final Guards on the outer sides of the pyramid in Chapter 7 are gone. The Skeletons of the original game stand there again. The two Final Guards inside the pyramid stay.

## Known issues

- Not tested: play over the real internet, and more than two players.

## At the release

- The netplay build tag is `2.04-ExMod3.3.10`: friends on an older version can't join. The enemies of a stage must be the same for everybody in a room.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
