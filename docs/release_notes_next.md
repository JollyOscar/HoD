# Draft release notes: v3.3.12

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.11 is the live release; this lists what comes on top of it.

## Changes

- 12 more auras, each unlocked by an achievement or all by the 92 enemy cards: Split soul, Ablaze, Grand cross, Butterflies, Spell pages, 8-bit hearts, Phantom swords, Chaos rift, Thunder drums, Great glyph, Crimson gaze (a dark figure with a glowing red eye that leaves a trail) and Afterimage (the trail that Soma, Alucard and Sorin always have, for everybody else). Pick yours in Customization in the main menu, or in F6 > Character > Aura, which also shows how to get each one.
- 10 more player cards for the lobby, each unlocked by an achievement: White tiger, Lighthouse, Haunted gallery, Oni mask, Alchemist's shelf, Empty throne, Bone dragon, Spider's web, Sunken cathedral and Frozen hourglass.
- Alucard's Soul Steal and Dark Metamorphosis go up to level 15 too, like his other spells. Soul Steal hits harder with each level, and from level 10 on both heal more: twice as much at level 15.

## Known issues

- Not tested: play over the real internet, and more than two players.

## At the release

- The netplay build tag is `2.04-ExMod3.3.12`: friends on an older version can't join. Nothing host-synced changed: auras and cards are only drawn, and each player's own PC works out their heals.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
