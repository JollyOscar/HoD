# Command specials of weapons: which weapon has which, and their numbers

Status: **read in the recompiled code and the tables on 2026-12-27** (title update 2). Only the Muramasa family's was seen in the game (3 hits,
0.167 s apart, see `weapon_special.cpp`). The tables' values are not repeated here; the in-game database shows them from the player's own files.

- **Which weapon**: `sub_82451CB0`, asked when the motion was made (command 5 = first hand, 6 = second). It reads the halfword at **+42** of the
  weapon's record (150 bytes, `weaponset*.dat`): 0 = no special, else the number of the special + 1. (+66, which also differs between weapons, is
  something else.)
- **Who**: then it asks the character's method +380 with that number. Soma's (`sub_830A1410`): 0 to 5 and 18. Alucard's (`sub_830118B0`): 6 to 24.
  Simon's (`sub_835B1320`): 25. No other player module has such a list. Sorin runs on Soma's module.
- **Both hands**: number 19 only starts with the same weapon in both hands.
- **Numbers**: `player/weaponskillset.dat`, magic `WSKL`, 20-byte header, 25 records of 54 bytes: +10 weapon group, +12 damage kinds and status
  bits (as in the weapon table), +28 power, +34 MP, +36 hits, +38 time between two hits in 1/60 s.
- **Power** is a percentage of the equipped weapon's attack: `sub_824516B8` multiplies the value at +28 by the weapon's attack
  (`sub_824519C8`) and by a constant.
- Number 25 (Vampire Killer, Simon) has no record, so its numbers are unknown.
