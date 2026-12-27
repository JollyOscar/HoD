# What the game's own skills gain at level 5 and level 9

Status: **read in the recompiled code on 2026-12-27** (main `085c8ce`, title update 2). Not measured in the game level by level. A fan
wiki lists the same steps for many more skills ([inventory page](https://castlevania.fandom.com/wiki/Harmony_of_Despair_Inventory)).

## How a shot knows its level

`sub_8244CE88` asks `sub_823CA6D8` for the level (9 at most) when a skill is used and hands it to `sub_8244CA98`. The shot keeps **level - 1**
in a byte: +158 in the base game's shots, +516 in the shots of the DLC modules. Skills that change compare that byte with 4 (level 5) and 8
(level 9). Because the lookup stops at 9, the mod's levels 10 to 15 add power only.

## What was found

| Skill | Level 1 | Level 5 | Level 9 | Where |
| --- | --- | --- | --- | --- |
| Knife | 1 knife | 2 | 3 | `sub_8252B578` |
| Kunai | 3 kunai | 4 | 5 | `sub_8252C1B8` |
| Axe | plain | another effect | a different one again | `sub_824990F0` |
| R. Dagger | 1 | 2 | 3 | `dllshotsubfcknife` `sub_84711AD8` |
| R. Axe | 1 | 2 | 3 | `dllshotsubfcaxe` `sub_84691AD8` |
| Javelin | animation 17 | the same in this function | animation 18 | `dllshotsubjavelin` `sub_84A91AB8` |
| Soma's DLC souls: bat, crow, ghost, Medusa modules | 1 | 2 | 3 | `dllshotsoulfcbat`, `...fccrow`, `...fcghost`, `...fcmedusa` |

- The copies are made by the first shot with the same level, and no smaller damage per copy was seen. So a step is worth +50% (2 to 3) or
  +25% (4 to 5) if everything hits. The smallest step found that adds a hit is the kunai's.
- The shuriken's own code was not read. The wiki gives it the kunai's 4 and 5.
- Not every skill changes. The other modules that compare the byte (altair, bone, fishman, mummy, Dokugan) were seen but not worked out; spells,
  glyphs and dark magic were not looked at one by one.

## Used for

Sorin's level 9 changes (`sorin_level9_core.h`): one more hit per skill in the same time, at most +25% power, never more reach.
