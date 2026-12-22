# Castlevania: Harmony of Despair (HarmonyRecomp v0.6.0) — Modding Workspace Context

This folder (`E:\Games\HoD_Modded`) is a **completely compartmentalized modding & testing copy** of HarmonyRecomp v0.6.0.

## Golden Safety Rules
1. **NEVER modify `E:\Games\HoD`** — that is the pristine vanilla installation for public online play.
2. **NEVER modify `C:\Users\Gamble\OneDrive\Documents\harmonyrecomp`** — that is the vanilla user-data/save directory.
3. **NEVER modify `E:\Games\HoD_Modded\vanilla_backup\`** — it stores pristine snapshots of the user's original `savedata.dat`, base `.dat`/`.def`/`.txrc` files, and unpacked DLC `.dat`/`.def`/`.txrc` files.
4. Always launch modded tests via [`launch_modded.bat`](launch_modded.bat), which passes `--game_data_root`, `--user_data_root`, and `--cache_path` pointing inside `E:\Games\HoD_Modded\`.
   - **First-launch verification:** After launching `launch_modded.bat` once, inspect `game\logs\harmonyrecomp_001.log` line 4 and confirm `User data: E:\Games\HoD_Modded\user_data` (NOT `OneDrive\Documents\harmonyrecomp`). If HarmonyRecomp v0.6.0 ignores `--user_data_root`, fall back to a save-swapping launcher before testing any new item IDs.

---

## Directory Layout
```text
E:\Games\HoD_Modded\
├── game\                           # Isolated copy of HarmonyRecomp v0.6.0 (exe, DLLs, assets, dlc, toml)
│   ├── harmonyrecomp.exe
│   ├── harmonyrecomp.toml          # Edit netplay_enabled / netplay_name / netplay_peers here for P2P
│   ├── assets\data\                # Base-game loose data files (patch target)
│   └── dlc\                        # Original Xbox 360 STFS DLC containers
├── user_data\                      # Isolated ReXGlue user_data_root
│   ├── B13EBABEBABEBABE\58410A7A\00000001\dchd_savedata\savedata.dat   # Cloned from vanilla save
│   ├── 0000000000000000\58410A7A\00000002\<DLC_HASH>\                  # Loose unpacked DLC files (patch target!)
│   └── cache\                      # Shader cache copy
├── vanilla_backup\                 # READ-ONLY pristine backups
│   ├── savedata_original\          # Untouched backup of user's OneDrive save
│   ├── base_data\                  # Pristine base .dat / .def / .txrc
│   └── dlc_data\                   # Pristine DLC .dat / .def / .txrc
├── mod_workspace\
│   ├── tools\hod_inspector.py      # Working binary parser for all base + DLC tables & stages
│   ├── specs\vanilla_catalog.json  # Pre-parsed dump of all 32 item tables, 97 enemies, 24 stages & chests
│   └── build_mod.py                # Reset (--reset) & P2P diff packager (--package -> dist/HoD_ModPack.zip)
├── dist\                           # Shareable lightweight P2P mod-pack zips for friends
├── launch_modded.bat               # Isolated modded launcher
├── sync_save_from_vanilla.bat      # One-way Vanilla -> Modded save sync (auto-backups modded save first)
└── MODDING_CONTEXT.md              # This file
```

---

## Verified Binary Formats (All Big-Endian Xbox 360)

Already parsed and verified in `mod_workspace\specs\vanilla_catalog.json` via `mod_workspace\tools\hod_inspector.py`:

### 1. Stage Layouts, Difficulty Multipliers & Chest Drop Tables (`SSD*`)
- **Base stages (`game\assets\data\stage\`):**
  - Ch1: `stage00_00_set.dat` / `_hard.dat`
  - Ch2: `stage00_01_set.dat` / `_hard.dat`
  - Ch3: `stage00_02_set.dat` / `_hard.dat`
  - Ch4: `stage00_05_set.dat` / `_hard.dat`
  - Ch5: `stage00_07_set.dat` / `_hard.dat`
  - Ch6: `stage00_08_set.dat` / `_hard.dat`
  - Survival: `survival_set.dat` / `_hard.dat`
- **DLC stages (`user_data\0000000000000000\58410A7A\00000002\<HASH>\data\stage\`):**
  - Ch7 (`36DA9EF2...`, `package01`): `stage00_04_set.dat` / `_hard.dat`
  - Ch8 (`9CF52007...`, `package02`): `stage00_03_set.dat` / `_hard.dat`
  - Ch9 (`8DB70085...`, `package03`): `stage00_09_set.dat` / `_hard.dat`
  - Ch10 (`B7ED140B...`, `package04`): `stage00_10_set.dat` / `_hard.dat`
  - Ch11 (`E939382F...`, `package07`): `stage00_11_set.dat` / `_hard.dat`
- **Difficulty Multipliers (6 × `>f` floats):**
  - Located at `off0 + num_spawns * 4` (where `off0 = u32 @ 0x04`, `num_spawns = u16 @ 0x18`).
  - Example: Ch1 Normal = `[1.0, 1.0, 1.0, 1.0, 1.0, 1.0]`; Ch1 Hard = `[4.0, 4.0, 1.0, 2.75, 4.0, 2.0]`; Ch9 Hard = `[5.5, 4.5, 1.25, 2.0, 2.0, 2.0]`.
  - Editing these floats + `EnemyParam*.dat` gives instant **Legend / Hard+** difficulty scaling (and can even be toggled via presets in `build_mod.py`!).
- **Chest Drop Tables (`treasureBox` records in sections 3 & 4):**
  - Prefix at `[name_off - 6 : name_off]`: `u16 payload_size, u16 x, u16 y`
  - Name at `[name_off : name_off + 32]`: `"treasureBox\0..."`
  - Fixed chest header at `[name_off + 32 : name_off + 42]`: `u16 chest_flags, i32 pool_a, i32 pool_b`
  - Explicit drops start at `name_off + 42`, count = `(payload_size - 16) // 8`, each 8 bytes:
    `>HHI` = `(u16 item_type, u16 item_id, u32 weight)`
  - Chest colour = byte 3 of the 6 lead bytes (type): 0/6 brown, 1 green, 2 red (one fixed gold bag), 3 blue, 4 boss, 5 purple. Weights are per-mille (the game multiplies by 10 and rolls 0..10000; a roll past the list falls to the pool).
  - Verified on Ch11 Hard Boss Chest (`stage00_11_set_hard.dat`):
    - `(9, 7, 60)` = Luminatio (6.0%)
    - `(6, 87, 40)` = Ryukotsuki Soul (4.0%)
    - `(4, 245..247, 8)` = Fuma Helm/Armor/Greaves (0.8% each)
    - `(3, 141..142, 5)` = Yasutsuna +1 / Muramasa +1 (0.5% each!)
  - Increasing `weight` on rare boss/purple/blue chest drops directly **lessens the grind** while staying 100% save-safe!
  - Item type ids (TU2 `sub_823C98B0` / `0x821D4878`, confirmed by the vanilla data reference): `1`=Gold, `3`=Weapon (WEPN), `4`=Armor/Accessory (GURD), `5`=Subweapon (SWPN), `6`=Soul (SOUL), `7`=Dark Magic (DKMG, Alucard), `8`=Spell (LERN, Charlotte), `9`=Glyph (GLYP, Shanoa), `10`=Spirit (SPRT, Yoko), `11`=Beast (BST4, Maria), `12`=Martial Art (MART), `13`=Consumable (USEI).
  - **Chest pools:** `pool_a`/`pool_b` name pool ids. At chest setup (`sub_823A9CD0`) the game adds every WEPN/GURD/SWPN/SOUL/DKMG/MART/USEI record whose s16 pool-id field equals one of them and whose next field (the pool switch) is non-zero, if the opener's character can use it. Fields: WEPN u16[0]/[1], GURD u16[4]/[5], SWPN u16[30]/[31], SOUL u16[27]/[28], DKMG u16[26]/[27], MART u16[25]/[26], USEI u16[4]/[5]. One roll: listed entries the character can use at their weight, the rest of 1000 split evenly over that pool (empty pool: gid 7, a 2000G bag). `tools/chest_model.py` models it per character.

### 2. Item Tables (`WEPN`, `GURD`, `SOUL`, `USEI`, `SWPN`, `GLYP`, `SPCL`, `LERN`)
- Common 20-byte header: `>4sIIII` = `(magic, version, count, start_id, reserved)`.
- Contiguous ID ranges across Base + DLCs:
  - **Weapons (`WEPN`, 150 B/record):** Base `0..134` + DLC03 `135..136` + DLC04 `137..140` + DLC07 `141..142` + DLC15 `143` + DLC16 `144` (**145 total**)
    - Verified fields in 150B record: `u16[14..15]` = ATK, `u16[20]` = attribute flags (low byte 0xFF on nearly every weapon), `u16[27]` = character equip bitmask (0x1 Soma, 0x2 Alucard, 0x3 both, 0x20 Shanoa; custom +1/+2 gear copies its base item's mask), `u32 @ byte 48` = shop price, `u16[72]` = rarity stars (1..5), `u16[73]` = shop stock (0 never sold, 1 always, 2 once Chapter 6 is beaten; the shop ignores a price of 0, so new items must clear it), `u16[74]` = sort order.
    - Bytes 80..143 = weapon graphic per character slot (16 x u32, slot = char-1: 0 Soma, 1 Alucard, 9 Simon, 10 Fuma; each byte a graphic number, 0xFF none). `sub_8246CA28` turns it into `data/opd/weapon/wp/p_wp%.2x.opd` (Alucard `ar/P_ARSW%.2X.OPD`, shields `ar/P_ARSH`, slot 6 `wp/p_rap`). Ids 137..138 and >142 that sit in a DLC table get that DLC package's root in front, so a new weapon appended to a DLC table needs its sprites in that package, or the mod's `custom_gear_gfx.cpp` hook (ids 145+ use base data).
  - **Armor/Accessories (`GURD`, 78 B/record):** Base `0..230` + DLC02 `231..235` + DLC03 `236..239` + DLC04 `240..244` + DLC07 `245..249` (**250 total**)
    - Verified fields in 78B record: `u16[6]` = slot/category, `u16[9]` = equip bitmask, `u32 @ byte 66` = shop price, `u16[36]` = rarity stars, `u16[37]` = shop stock (same values), `u16[38]` = sort order.
  - **Souls (`SOUL`, 60 B/record):** `0..89` (90 total)
  - **Consumables (`USEI`, 58 B/record):** `0..63` (64 total)
- **Important check before adding brand-new item IDs (`145+` weapons / `250+` armor) for Extra `+1` / `+2` Gear:**
  - Verify whether `harmonyrecomp.exe` (and `savedata.dat`) has fixed array caps for `WEPN`/`GURD` counts or dynamically allocates based on header `count` + `start_id`!
  - If dynamic (or with headroom in `savedata.dat`), we can append new `+1` / `+2` gear entries into `weaponset_dlc16.dat` / `guardset_dlc07.dat` (or base tables) and wire them into Boss Chests + `textres*_en.txrc`.
  - If capped in code/save struct, we can either repurpose unused/weak slots, upgrade underused gear into `+1` variants, or inspect/build from the open-source C++ repo (`https://github.com/Wrexxial/HarmonyRecomp`).

### 3. Enemy Parameters (`ENEM`)
- 12-byte header (`>4sII`: `ENEM`, `ver=1`, `count`) + `96` bytes per enemy (**97 enemies** across Base `EnemyParam.dat` + DLC `EnemyParam01/02/03/04/07.dat`).
- Tail bytes `[80:96]` contain the null-terminated ASCII enemy codename (e.g., `zombi`, `axe_am`, `ya_skl`).
- `u16[14..15]` = drop 1 `(type, id)`, `u16[16..17]` = drop 2 `(type, id)`, `u16[18..19]` = soul drop `(6, soul_id)`, `u16[22]` = soul drop rate, `u16[35]` / `u16[36]` = drop 1 / drop 2 rate (all per mille).

### 4. Text Resources (`TXRC`)
- `textres_en.txrc` (base) and `textresXX_en.txrc` (DLCs) use Konami's obfuscated `TXRC` format (reference open-source decoder: `piratesephiroth/txrcconv` on GitHub).
- Implement a clean Python TXRC reader/writer in `mod_workspace/tools/` (matching `txrcconv`) so we can inspect exact item names by ID and add custom `+1` / `+2` item names and descriptions.

### 4b. Room / Collision Maps (`stage00_XX_hit.hit2`) and Map Images (`map00_XX.dds`)
- `hit2`: `'*HT*'`, `u16 width`, `u16 height` (cells), `u32 grid_offset` (288), `u32 room_count`, then a room
  adjacency table, then `width*height` big-endian `u16` cells, row-major. **One cell = 32 x 16 world px**
  (verified: every enemy/chest placement in `_set.dat` lands in an air cell of a room).
  - High byte = room id (0 = outside the castle). Low byte = collision: `0` air, `3` solid, other = slope /
    one-way platform shapes. Breakable or moving floors (e.g. Gergoth's `fafniFloor`) are gimmick objects in
    `_set.dat`, not cells.
- `map00_XX.dds`: uncompressed 16-bit A1R5G5B5 stored **big-endian**; the boss room is drawn red.
- `tools/stage_map.py` prints each chapter's boss room, its doorways, where the Boss Rush warp targets land
  and a standable in-room landing spot (`--png DIR` writes overlays).
- Object types are registered in a name/factory table at `0x821D7xxx` (pairs of `name()`/`create()`
  functions); e.g. `bossDoor` = `sub_823800C8`/`sub_823800D8` (update `sub_823805C8`, state at +228,
  closed amount at +252), `footSwitch` = `sub_82392480`.

### 5. DLC Loose-File Behavior
- HarmonyRecomp installs STFS DLCs from `game\dlc\` into `user_data\0000000000000000\58410A7A\00000002\<HASH>\`.
- In `harmonyrecomp.exe`, if `<HASH>` already exists (`[dlc] {} is installed`), it skips re-extracting the STFS container — meaning **loose edits to DLC `.dat`/`.txrc` files inside `user_data\0000000000000000\58410A7A\00000002\` load directly** without repacking STFS! (Verify on first modded test run.)

---

## Local Environment & Online Co-op (P2P) Notes
- **Installed tools:** `python` (`C:\Program Files\Python310\python.exe`), `git` (`C:\Program Files\Git\cmd\git.exe`). No C++ compiler (`cl`/`clang`/`cmake`) is currently installed locally, so **data-driven modding** works immediately; C++ source rebuilds of `Wrexxial/HarmonyRecomp` (e.g., for a true 3rd difficulty menu option or new character code) would require installing Visual Studio Build Tools + CMake first.
- **P2P Co-op Sync:**
  - All players in a modded lobby must run the **exact same patched files** from `dist\HoD_ModPack.zip`.
  - In `game\harmonyrecomp.toml`, set `netplay_enabled = true`, a unique `netplay_name`, and connect over Radmin VPN / ZeroTier / Tailscale (`netplay_peers`) on UDP port `47658`.
  - Never join public vanilla lobbies using `launch_modded.bat`; use untouched `E:\Games\HoD\harmonyrecomp.exe` for vanilla online play.
