# Draft release notes: v3.3.1

**This is a draft, not a release.** Everything below is in `main` and has its line in the `changelog` of `mod_config.json`
(the in-game F9 notes). `PATCH_NOTES.md` is written from published releases by `tools/gen_patch_notes.py`.
v3.3.0 is the live release; this lists what `main` has on top of it (#200, #201; #188 and #199 are tools only).

## Fixes

- Sorin can use every skill in the air: Rising Cut (Up + B, once per jump), Counter Draw (Down + B), the awakened form and Final Draw (B alone with the diamonds for it), Orbiting Blades and Distant Cut. With no diamonds to spend, B alone in the air is still the dash cut.
- Sorin's B moves no longer get lost or come out as a dash when you press them in another move, just before landing or in the instant a hit lands on him. The game remembers the press and the direction for about a third of a second.
- Sorin's Counter Draw is more reliable: he catches attacks as high as he stands, you can let go of Down, and he turns to an attacker behind him. Once it catches a hit, nothing can hurt him until the answer is over and a moment longer.
- Sorin's rising cut: an enemy that is in the air when the game stands still for a few seconds comes down to its place again.

## Known issues

- None of this has been played over real internet.
- In the air, the counter's answer uses his standing picture.
- An attacker further away than the counter reaches (about 145 px) is blocked but not hit back. Poison does not trigger it.

## At the release

- The netplay build tag is `2.04-ExMod3.3.1`: friends on an older version can't join.
- Damage, MP costs, cooldowns and reach are the same as in v3.3.0.
