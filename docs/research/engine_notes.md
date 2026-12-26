# Engine notes: skill levels, item caps, soul odds, dual crushes

Read in the recompiled TU2 2.04 code between 2026-12-20 and 2026-12-23. **Nothing here was measured in the game unless it says so.**
`savedata` = SaveManager + 4120 (`sub_82223348` returns the SaveManager). Offsets are decimal.

## Skill levels stop at 9

- **Two kinds of skill.** Subweapons (SWPN), Shanoa's glyphs (GLYP), Yoko's spirits (SPRT) and Maria's beasts (BST4) level by use.
  Souls (SOUL), Alucard's dark magic (DKMG) and Charlotte's spells (LERN) level by copies owned, so casting Charlotte's spells doesn't level them.
- **By use:** `sub_8245D008` adds the XP. It is a u32 at `savedata + (2446 + character * 50 + slot) * 4` (character 1..16, slot 0..49), at most 99,999.
- **Level:** `sub_823CA6D8` counts how many of eight u32 thresholds (+72..+103 of the shared table at 0x821D4878) the XP has passed, giving 1..9.
- **By copies:** the count is the high nibble of the byte at `savedata + 1000 + gid`, so the save can't hold more than 15. `sub_823CACE0` turns
  copies into a soul's stage and `sub_823E4E58` interpolates its stats.
- **Going past 9** needs an engine hook: `sub_823E5050` reads a nine-entry table and checks `level <= 9`. It would change damage, so it is host-synced.
- **Weapon growth** (`sub_8245D320` -> `sub_8245D178`): attack = atk1 + (atk2 - atk1) * sum of levels / (9 * number of listed skills). The list is at the
  end of each character's `player_*.def`. Only weapon attack grows. The mod's additions are in `mastery_growth_core.h`.

## Equipment and skill pages

Read in the code, not seen in the game. All of them take the character from SaveManager + 4033 (u8, from 1) and an equipped item from
`savedata + (character * 15 + slot - 5) * 4`. Slots 8..11 are B, Up + B, Forward + B, Down + B; 12 is RB.

- **Defensive gear page** (rows = slots 2, 3, 5, 4, 6, 7, 14; selected row at page + 192, step `sub_823E56E8`): `sub_823E60C8` writes the names, `sub_823E6340` the selected item's details, `sub_823E5950` draws (icon).
- **Offensive Gear page, with the skills** (rows = slots 0, 1, 12, 13, 8, 9, 10, 11; selected row at page + 200, step `sub_823F3498`): `sub_823F3E70` names, `sub_823F4090` details, `sub_823F36F8` draws and calls `sub_823F48E8` for the level bars.
- On both, A (button 13 of `sub_82445228`) in the step opens the list of items for the slot.
- **Shop:** `sub_823ED0A0` lists what the character wears.
- None of them checks who can use an item (`sub_823C98B0`) or how many are owned.
- **What a page asks about an item:** `sub_823C8D50` name text id, `sub_823C90C0` description text id, `sub_823C9448` icon cell, `sub_823E4AB0` numbers
  (for skills the level from `sub_823CA6D8` and the MP from `sub_823CA298`), `sub_823E5050` how far the bar is filled.
- **Text ids** are package << 26 | category << 16 | index. An id of a package that isn't there gives no text and no crash.
- Icons of categories 5..12 are cells of `gimmick/icon/icon00_sub.dds` (256x128, 16 a row); cells 37..127 are empty.

## Owned items stop at 9

- `sub_823C9800(gid)` returns the most you can own: 0, 1 or a hardcoded 9, by item category.
- Adding: `sub_82459050` -> `sub_82459868` (runtime count, u32) and `sub_82224B48` (save, the same high nibble as above). Removing: `sub_82459188`.
- **A cap above 15 would wrap the nibble and corrupt the count.** 10 to 15 only needs a hook on `sub_823C9800`. More needs the save to stay at 9 or
  less and the rest kept in a file of the mod's own.
- Consumables carried into a stage are a u8 per character at SaveManager + 17104 + (character - 1).
- Open: whether the game's menus have room for two digits.

## Soul drop odds

- `sub_82243248`: the soul's per-mille rate + LCK, then for each stack of Soul Eater `x = (x + A) * B`.
- A is at 0x821D8700 and B at 0x821C67C8. Neither was read. B of about 1.5 is a guess from player measurements of the Thief Ring; a memory dump
  (`HRMOD_DUMP_IMAGE`) would settle it.

## Dual crushes

- **Which crush:** a 9x9 u32 matrix at 0x821C9FB8, row = lead player's character id, column = partner's, ids 1..9. Any pair with a higher id gets
  crush 8. `sub_82488880` creates it.
- **Power:** `sub_82533878` with type 9. S = the crush's power from `player/unionset.dat` (doubled on Hard), INT = the average of both players,
  result = S + INT * (S / 64 + 0.25). STR, weapon and mastery play no part.
- **`unionset.dat`:** 20-byte header, then nine 36-byte records. In a record: +12 element mask, +14 power, +20 MP cost, +24 hit gap (unit unconfirmed), +26 duration in ticks.
- **Element bits:** 1 slash, 2 strike, 4 pierce, 8 fire, 0x10 ice, 0x20 lightning, 0x40 holy, 0x80 dark (worked out from spell and subweapon names).
- The hit then goes through the normal enemy damage path, `sub_82246DF0` -> `sub_82227B70`. Both players' DEF-pierce (41) and damage (43) effects apply, multiplied.
- How the mod scales crushes on Hard+ and Legend: `crush_scale_core.h`.

## Player palettes

`.COL` files are read once at boot, before any lobby, so a teammate's palette arrives too late unless the texture is filled again. The fix and
its functions are in `CLAUDE.md` under `skin_fx.h`.
