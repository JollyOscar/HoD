# Hidden effects of gear, damage, status effects and enemy drop rolls

Status: **read in the recompiled code on 2026-12-27** (main `ada7ec8`, title update 2, with constants from a guest memory image). Nothing here was
measured in the game unless it says so. The numbers of single items are in the players' own files and not in this report. The in-game database
(`database_text.h`, `Effect`) is built on it.

## Armor and accessory effects

A guard record has an effect number (byte 14) and a value `v` (byte 44). `sub_8245E2B0` collects them over what is worn. Effects 20, 21, 22, 27
and 30 count only when `v` is below 0, all others only when it is above 0. Effects 1, 2 and 36 take the largest value, 30 the lowest, the rest add up.
Everything is off while the player is a skeleton.

| Effect | What it does |
| --- | --- |
| 1 / 30 | Run speed x (1 + (v1 + v30) / 100) |
| 2 / 36 | Slide / back-dash: speed and distance +v% |
| 3 / 4 | Kick damage +v% / +v% per dive kick in a row without landing |
| 5 | Drop chances shown in the Monster Compendium |
| 6 / 7 | v / 5 MP / HP per second |
| 8 / 9 | v / 3 MP / HP per second while walking |
| 10 / 14 | Souls / items: per copy, chance x = (x + 5) x 1.5, in thousandths |
| 11 | More gold; size not worked out |
| 12 | Skill experience x (1 + copies) |
| 13 | +1 attack per million gold, 10 at most per ring |
| 15 | Skills cost HP instead of MP, down to 1 HP |
| 17 | Each hit taken gives v MP |
| 18 | More hearts; size not worked out |
| 19 | No knockback until the third hit in a row |
| 20 / 21 | Always poisoned / cursed |
| 23 | Stun after a hit 0.2 s x (1 + total / 100): the game's own positive value makes it **longer** |
| 24 / 25 | +v to all five stats 6:00 to 18:00 / 18:00 to 6:00, by the PC's clock |
| 26 / 33 | Cross and R. Boomerang / all subweapons: power +v% |
| 27 | Always knocked back, damage taken -v% |
| 28 | (v x 10 + LCK x 10) of 10,000 to block a hit completely |
| 29 | Each hit also costs v% of max HP |
| 31 / 37 | Hearts / healing items give +v% |
| 32 | Contact damage to enemies |
| 34 | DEF +v% for 10 s after a hit |
| 35 | The player's picture fades. No effect on enemies found |
| 38 / 39 / 40 | Immune to poison / curse / petrify |
| 41 | Enemy DEF -v% |
| 42 | Healing from blood +v%, rounded up |
| 43 | Damage dealt and taken +v% |

## Damage

- Weapon ATK = W + STR x (W / 64 + 0.25), skill power = S + INT x (S / 64 + 0.25). Player DEF = gear + CON / 2.
- max(ATK - DEF / 2, 1) x (256 - DEF) / 256 x (1 - average resistance over the attack's kinds), and with a fire, ice, lightning, holy or dark
  part also x (256 - MND) / 256. At least 1. (`sub_82227B70`)
- Poison: 3 HP a second for 30 s. Curse: 10 s, max MP a second. Chance on a player = 100 - resistance.

## Enemy drops (`sub_82242F18`)

- The rare slot is rolled first, then the usual one; LCK adds one thousandth per point, then effect 14 per copy. Items the player's character can't use don't
  drop. Souls: `sub_82239560`, the same with effect 10.
- The roll is (a + b) x c mod 1000 of three random bytes, which is not even: a listed 1% comes out at 1.8%, 2% at 2.7%, 5% at 5.7%, 10% at 10.5%
  (counted over all byte values, `RealChance` in `database_core.h`; not measured by farming).

## Not settled

- Size of effects 11 and 18; whether 35 does anything to enemies.
- The order curse / poison / petrify in the enemy table (last three resistances) is assumed to be the armor table's.
- The number at byte 14 of a consumable: probably how many can be taken into a chapter.
- Weapon records: bytes 32-33 are the DEF the player gets (shields have it).
