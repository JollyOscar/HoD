# Draft release notes: v3.3.7

**This is a draft, not a release.** Everything below has its line in the `changelog` of `mod_config.json` (the in-game F9 notes).
`PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.6 is the live release; this lists what comes on top of it: #231 to #236.

## New

- Prestige: beat all eleven chapters on Legend and start over from Normal for a permanent bonus, up to ten times, with an orb by your name and ten animated player cards. In the main menu and in online lobbies.
- Lobby countdown: in an online lobby, X when you are ready starts a 10 second countdown that everybody sees. X again starts at once, B cancels. F6 > HUD moves and resizes it.
- Player cards: 30 styles for your card in the lobby, unlocked by achievements. Customization in the main menu, or F6 > Character > Player Cards.

## Fixes

- The whole game could freeze for good while a page of the mod was open with a controller connected.
- The Database label no longer stays on the screen after its menu is gone.
- The hue slider of the palette editor stays put while you move the circle.
- The pen, the skull and the ticks in the in-game book were drawn with every two dots swapped.

## Known issues

- Not tested: play over the real internet, more than two players, Prestige and F6 with a real controller, and all eleven Legend seals earned by playing.
- Prestige makes attacks stronger but hardly lowers damage taken: defence is gear + CON / 2.

## At the release

- The netplay build tag is `2.04-ExMod3.3.7`: friends on an older version can't join. #232, #234 and #236 send new things between the players' games.
- The exe is new: build it before the data build with `--exe`.

Check on the release build before publishing: `verify_mod.py`, and the start of the exact build that gets published.
