# Draft release notes: next version (v3.2.12 or later)

**This is a working draft, not a release.** It lists what the open pull requests of 2026-12-25 would bring to players, so the
owner can trim it at release time. Nothing here has shipped. Each line says which PR it comes from and where that PR stands, and a
line only belongs in the published notes once its PR has merged. Balance numbers are Dennis's; where a line quotes one, it is the
number in that PR today.

`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`, and the in-game patch notes (F9) come from the
`changelog` in `mod_config.json`. This file changes neither: when the release is cut, its lines go into the changelog with the release
version, the way every release is made.

**Status words used below**
- **ready:** finished and tested; waiting for review and merge.
- **PC check:** code is written, but it still needs a build and a look on the owner's PC before it can merge.
- **draft:** part of the work is still to do on the PC. The wording describes the finished feature as its PR plans it.
- **test only:** off by default, not for players. Not part of this release.

Co-op: everyone in a room needs the same version, as always. #145 also changes what the game sends between players, so the release
that ships it needs a new netplay build tag.

## New

### Sorin
- **New:** Sorin's Moves, a page in F6 > Character (only where Sorin is installed): every input with its cost and effect, his focus rules, and what each sword changes about his draw. A line at the top says whether you are playing him. It reads the same numbers his moves use, so it stays right after a balance change. `#150 · draft, PC check`
- **New:** Sorin has three achievements of his own, under SORIN VALCREST in the Achievements list (main menu and F6), shown only where Sorin is installed: One Draw (finish a boss with a perfect draw), Unbroken (5 perfect draws in a row without being hit) and Nothing to Discuss (clear a chapter on Hard+ or Legend without a single normal sword swing). Their points, the 5 and the lowest tier are proposals for Dennis. `#154 · draft, PC check`

### Enemy cards, loadouts and voices (Dennis)
- **New:** Blue enemy cards give rewards by how many you own, for all your characters, and every step stays active: 10 = +10 max HP, 20 = +25% skill experience, 30 = 25% better chance for souls, spells and glyphs from regular enemies, 40 = 10% less damage from regular enemies, 50 = +15 max HP, 60 = +10% damage to regular enemies, all 73 = +5% damage to all enemies, bosses too. Cards you already own count. The empty page of the Monster Compendium lists the steps and your count. `#148 · ready, tested on a PC`
- **New:** Put on a saved loadout at a grimoire in the middle of a stage: press X on its first page, pick one and press A. Loadouts are still saved in F6 > Character. `#148 · ready, tested on a PC`
- **New:** The voice language you pick stays. Hold RT while you confirm your character to change it (English or Japanese), or use F6 > HUD > Voice language. Before, it went back after every stage. `#148 · ready, tested on a PC`
- **New:** Online, everyone is heard in the voice language they picked, also when two of you play the same character in different languages. `#148 · ready, tested on a PC`

### Boss Rush and Endless
- **New:** Skip the lobby between bosses (F6 > Boss Rush, off by default). After a boss's Results screen, which still saves your loot, the whole party goes straight into the next stage; the host leads and guests follow. If a skip can't happen, everyone goes through the lobby as before. `#145 · draft: the step that starts the next stage is still to be built on the PC`

### Controller and screens
- **New:** Type in text boxes with a controller. Move to a box (player name, server, room code, palette and preset names, searches, randomizer seed) and press A (or Y); the game's own name box opens ready, so any button brings the keyboard up there. On the on-screen keyboard, the D-pad picks a key, A types it, X deletes, Y adds a space, LB and RB move the cursor, Back is Shift (twice for caps lock), Start is Done, and B closes it and keeps the text. Keyboard players see no change. Turn it off in F6 > Controls > Controller, for example to use Steam's keyboard. `#156 · draft, PC build and one look with a controller` `A on a box: #162 · draft, stacked on #156, same look`
- **Change:** With F6 > Graphics > Aspect ratio set to 16:10, 21:9 or 32:9, or a 16:9 picture on an ultrawide screen, ping and teammate arrows, Sorin's move effects, his dual crush's screen break and card auras follow the game's picture instead of the window, so they no longer sit in the black bars or off target. Nothing moves at 16:9 on a 16:9 screen. The tier badge, loot feed, Boss Rush timer and other corner overlays stay where they are for now. `#155 · draft, PC checks; part of it waits for #148`

## Fixes

- **Fix:** Boss Rush: Chapter 3 starts the whole party on the hammer instead of on Menace's side of the bone blocks behind him. The F3 and F6 warps to Menace use the same spot. `#144 · draft: the spot itself is found on the PC`
- **Fix:** Above 60 FPS, Ectoplasm's and Frozen Shade's shots move at their normal speed. `#151 · draft: the fix itself is still to be made on the PC`
- **Fix:** Sorin: the color palette previews (F6 > Character > Color Palettes, Customization in the main menu, and the aura preview) show his body instead of only a white sword slash. `#143 · PC check`
- **Fix:** Sorin: the cursor no longer stops on his Y hand row on the Offensive Gear page. Y is his distant cut, so a sword there never swung. His saved loadouts no longer read "/ (Empty)" for that hand. `#152 · draft, PC check (does a sword in that hand add hidden stats?)`

## Not in this release: test only

- **Test only, off by default:** Sorin's distant cut as an item in his B slots that levels up with use. It needs a special data build and a settings file to switch on, and every number in it is a placeholder. It is a test for Alex and Dennis to decide on whether his skills should level, and it must not be listed in the published notes. `#159 · draft, stays a draft`
- **Test only, off by default:** Sorin's counter draw: crouch + B holds the hilt for a moment, and a hit in it does him no harm and is answered by a free perfect draw. It needs a settings file to switch on, and every number in it is a placeholder for Dennis. Not for the published notes. `#161 · draft, stays a draft`

## Behind the scenes (no change in play)

These change nothing players see. They can be left out of the published notes or kept as one line ("More automatic tests").
- Every pull request now runs all offline tests on GitHub. `#149 · ready`
- 8 more offline tests (randomizer, data files, loot tables, release pack). The randomizer's code moved into its own file unchanged; the loot it gives is the same bit for bit. `#157 · ready; one normal build on the PC`
- `balance_lab.py --check` no longer crashes; three unused imports removed. `#158 · ready`
- Developer docs: Sorin kit design doc `#146`, CLAUDE.md status `#147`, PC test checklist `#153` (all ready).

## Known issues to publish with it

Only the lines whose PR ships go in.
- Controller keyboard (#156): the left stick doesn't move the keys; use the D-pad. If #162 hasn't merged, add: in F6, Y opens a text box, not A. If a text box doesn't bring the keyboard up, please report where it was.
- Card rewards (#148): a teammate's screen shows your damage numbers without your card bonus. The damage itself is right.
- Other aspect ratios (#155): still experimental. The HUD, menus and corner overlays keep their 16:9 shape in the middle, and the title picture is cut at the top and bottom on ultrawide screens.
- Above 60 FPS (#151): other enemies may still count frames instead of time. Please report them with their name.

## For the owner at release

- Every line here is worded for players already; it can go into the changelog as `NEW (v3.2.12): ...` / `FIX (v3.2.12): ...` without the PR tag.
- #143 and #148 already add their own changelog lines; the rest added none to avoid clashes, and their wording is here.
- Merge this PR after the feature PRs it describes, or remove the lines of any that didn't merge before it does. The same goes for the
  player guide (`P2P_SETUP_GUIDE.md`, written by `build_mod.py`), which this PR updates for #145, #148, #150, #154, #156 and #162.
  Its controller line says A opens a box; if #156 ships without #162, change that to Y.
