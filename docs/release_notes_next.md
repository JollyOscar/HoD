# Draft release notes: v3.3.14

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.13 is the live release; this lists what comes on top of it.

## Changes

- Demon's Mail +1 and Dracula's Tunic +1 now fit the same roles as their normal versions. Demon's Mail +1 is the sturdy one: more DEF (44), but less STR (11) and no INT or MND. Dracula's Tunic +1 is the all-round one: more STR, INT, CON and MND (13 each) and more MP (24).

## Known issues

- Not tested: play over the real internet, and more than two players.

## At the release

- The netplay build tag is `2.04-ExMod3.3.14`: friends on an older version can't join. The item tables changed, so everyone in a room needs this version.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
