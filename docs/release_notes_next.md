# Draft release notes: v3.3.3

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.2 is the live release; this lists what comes on top of it: #205, #206, #208, #209 and #211 to #215, all in `main`.

## New

- The game has its own database, an open book in the game's own look: Database in the main menu, under the compendiums in the lobby's menu and at the grimoires, or F6 > Database. Look up every character, weapon, armor, skill, food, enemy and chapter: what it does, who can use it, hidden effects, and where it drops with the chance on every difficulty. All numbers come from the player's own game files.
- Every one of Sorin's 30 swords has its own icon in the menus and its own blade and guard in his hand.
- Sorin's Counter Draw has a stance of its own, for exactly as long as a hit sets off the counter. That moment is longer: 0.5 seconds instead of 0.3.

## Changes

- Sorin has new hair in every move, in his taunt and on its ghost.
- Sorin stands upright in the small picture beside his HP bar on a teammate's screen, and walks upright on the party cards in the lobby.
- Sorin has a new painted portrait in the outfit he wears in the game: on character select, on his status and gear pages, and as the small face beside your HP bar.
- Sorin's slide and dive kick are redrawn. Damage, reach and hit boxes are the same.
- Sorin's taunt is a facepalm with a long, silent sigh. His ghost and its music are the same.
- Fewer of Sorin's swords have 5 stars: six keep them, 14 have 4 now, three have 3 instead of 4. Stats and drop places are the same. Rare drop protection only counts 5-star items, so it no longer covers those 14.

## Fixes

- Plain swords and maces that Sorin borrows have a clean steel blade or a plain iron one in his hand, not the look of his own swords.
- Sorin's draws in the air cut across and down. Only the Rising Cut swings upwards.
- The flame of Sorin's awakened form, his orbiting blades and his other effects stay on him when the camera moves.

## Known issues

- None of this has been played over real internet.
- Database: on the page of Dracula's second form the Strength table breaks across the two pages.

## At the release

- The netplay build tag is `2.04-ExMod3.3.3`: friends on an older version can't join.
- Damage, MP costs, reach and drop places are the same as in v3.3.2. The longer counter and the star ratings are not.

Check on the release build before publishing:

- Done on the PC check of #205 with `main` b2e4427: a teammate's Sorin with the new hair in two outfits, awakened, with the taunt's ghost; a teammate's blades 177 and 184; a borrowed Muramasa.
- `bot_test.py run sorin_counter` once.
- A look at the counter stance, rising cut, ultimate, dive kick, death and the crouching swing; a few of the 23 new blades nobody has seen in the game.
- 2-player co-op: a teammate's Sorin with a borrowed plain sword; the picture beside his HP bar and his walk on the lobby card, in one of the outfits nobody has seen in the game.
- Sorin's new slide and dive kick: the slide down a slope, another outfit, the awakened colours, and what a teammate sees.
- Sorin's taunt: get hit in the middle of it, once with the hand going up and once while he stays slumped.
- Sorin's figure in Color Palettes and in the database.
- Sorin's new portrait: character select, and the small face in a chapter.
- The database opens and searches on this build. Its PC check ran without #213 and #215.
