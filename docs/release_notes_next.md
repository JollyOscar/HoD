# Draft release notes: v3.3.4

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.3 is the live release; this lists what comes on top of it: #216 and #217.

## New

- Curses: X on chapter select (alone or as host) picks handicaps for the next stage. Swift Foes, Cruel Foes, No Healing and Hunted; each one gives everybody 5 LCK.
- Hunted brings a rival: 40 to 80 seconds into the stage another character comes after you. Beat them and everybody gets one more item from the boss's chest. In a room everyone fights the same one; DLC characters only come if every player has them.
- Daily challenge, a row under Endless: every day another chapter with two curses, the same for everybody on this version. Your best score and time of the day are kept.
- Practice, the last row in Single Player: a boss that can't be beaten, with a damage readout. Nothing from it is kept.

## Fixes

- The Sell Extras box no longer covers the players' cards on the Make preparations screens.
- Database: short tables no longer break across two pages.

## Known issues

- None of this has been played over real internet, or with three or more players.
- The Practice row shows empty High Score and Best Time lines.
- The mod's info bar lies over the top line of the new pages.
- The numbers of the curses and the rival are proposals for Dennis.

## At the release

- The netplay build tag is `2.04-ExMod3.3.4`: friends on an older version can't join.
- With no curse on, normal stages, Boss Rush and Endless play as in v3.3.3. The format of the save is the same.

Check on the release build before publishing. What already passed on the same code needs no second run:

- #217: `bot_test.py run rival_coop` with the new netplay tag, also with a guest who lacks a DLC character: both see the same rival.
- #217: `bot_test.py run practice`. It ends with a Boss Rush started while Practice is picked: that boss can be beaten.
- #217: `bot_test.py run daily_coop`, and one ordinary co-op stage without curses.
- #217: a screenshot of chapter select with all rows, and of the curses page.
- #216: `bot_test.py run sell_extras`; the lobby with two players on host and guest, and in a 4:3 window: the cards are visible, the box sits between Shop and OK.
- #216: the preparation screen in Single Player, and the database page of Dracula's second form.
- `verify_mod.py`, and the start of the exact build that gets published.
