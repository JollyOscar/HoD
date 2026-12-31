# Draft release notes: v3.3.6

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.5 is the live release; this lists what comes on top of it: #228 and #229.

## New

- Lobby countdown: in an online lobby, press X when you are ready to start a 10 second countdown that everybody sees. X again starts at once, B cancels. At 0 the stage starts, and players who are still in the shop or the equipment menu are brought back. Move and resize it in F6 > HUD.
- The music player has a new look in three themes: Brass (the default), Parchment and Modern. The small player shows just the song and its time while you play, and opens to all its buttons when the mouse is on it, when you press one of its keys, or while F6 is open. Theme: F6 > Jukebox > Player. When the small player shows: F6 > HUD.

## Changes

- Skill experience is always 10x the original game's, for everybody. It was 5x with a slider in F6 > Expansion; the slider is gone and an old value in `mod_progress.toml` is ignored.
- F6 has 6 tabs instead of 12: Settings, HUD, Gameplay, Character, Collection and Jukebox. God Mode, Infinite Mana, Free Play and Boss Warp are together under Gameplay > Practice, and each on-screen display has its switch only in HUD.
- The difficulty picker is gone from F6: pick Normal, Hard, Hard+ or Legend with LB / RB on chapter select.

## Fixes

- The letters in the in-game database were missing their bottom and right edge.

## Known issues

- Not tested: play over the real internet, F6 clicked through with a real mouse or controller, the music player with a real controller or during a stage, and the skill experience of characters other than Richter.

## At the release

- The netplay build tag is `2.04-ExMod3.3.6`: friends on an older version can't join. #228 needs this, because the skill experience rate is the host's rule for the room; #229 changes nothing online.
- The exe is new (#228 and #229): build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
