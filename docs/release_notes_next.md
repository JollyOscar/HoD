# Draft release notes: v3.3.13

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.12 is the live release; this lists what comes on top of it.

## Changes

- Each Prestige level gives you 10% more gold, found or from selling. At level 10 you get twice as much.
- The Prestige pages are sharper, with the game's own A and B buttons, and the list of what you keep also names Skills and Martial arts.
- The red eye of the Crimson gaze aura stays on in many more poses, such as sword swings, whip attacks and jumps. It still goes out when the face is covered or turned away.

## Known issues

- Not tested: play over the real internet, and more than two players.

## At the release

- The netplay build tag is `2.04-ExMod3.3.13`: friends on an older version can't join. Nothing host-synced changed: each player's own PC works out their gold, and auras are only drawn.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
