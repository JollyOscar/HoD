# Adding new castle maps

- **Date:** 2026-12-25. **Mod code:** commit `a8f126f` (v3.2.9). **Runtime:** HarmonyRecomp v0.6.0.
- **How sure:** each finding is marked.
  - **[read]** = read in the recompiled game code, the mod's source or the game's files.
  - **[checked]** = we ran an offline script on the game's files and compared the result.
  - **[others]** = reported by another project, not repeated by us.
  - **[guess]** = our estimate.
  - **[played]** = a bot played it in our build.
- **Step 1 of the plan is done, and it passed** (same day, see "First test map"). Everything else here was not run by us.

## Answer

**Yes, new playable maps are possible, and no engine wall stands in the way.** The old "out of scope" note was wrong for
maps. The game reads a chapter from files, and it lists the chapters of every installed DLC package. A new map can be its own
DLC-style package that appears as chapter 12 or later, with the original eleven left alone.

**A level editor for this already exists**: [HoD Tools](https://github.com/diabloterrorgf/Castlevania-Harmony-of-Despair-Tools),
made for the same HarmonyRecomp v0.6.0 our mod is built from. Its makers report rebuilding Chapter 1 cell for cell with it and
playing that in the game [others].

**Recommendation:** make maps in that editor, and spend our own work on making the Expansion mod accept, sync and ship them.
Don't write our own editor, and don't start with all-new art.

| Route | What you get | Effort for a first playable map [guess] | Verdict |
| --- | --- | --- | --- |
| A. Remix: new layout from the game's own tiles, rooms, enemies and traps, in HoD Tools | A real new chapter that looks like HoD | Hours for a small test, days to a few weeks for a good castle | **Start here** |
| B. Edit an existing chapter in place | Changed enemies, chests, doors or walls in a known castle | Hours to days | Good for variants. It replaces a chapter, so everyone in the room must have it |
| C. New art | A map that looks like nothing in HoD | Weeks to months, nearly all of it painting | Later, using route A's pipeline |
| D. Our own editor | Full control | Months | No. It exists already |

## How the game loads a chapter

- A chapter is one fixed-size record (file names, chapter number, title text, map screen position, music) plus a handful of
  files. Six records are in the exe. `sub_82594168` then reads `stage\stageNN_def.dat` from each installed DLC package. The number
  of records comes from the file size, so one package can hold several chapters [read].
- `sub_82592B18` loads the files named by the record [read]:

| File | Holds | Notes |
| --- | --- | --- |
| `_bg.arc`, `_fg.arc` | Background and foreground | One big picture each, compressed. There are no tiles, so any picture works |
| `_far.dds` | Distant backdrop | Optional |
| `_hit.hit2` | Walls, slopes, one-way floors, spikes, water, and the room of every cell | Cells are 16 x 16 pixels, at most 255 rooms |
| `_set.dat`, `_set_hard.dat` | Player starts, enemies, spawners, chests, doors, switches, traps | Hard+ and Legend are extra copies the mod redirects to |
| `map00_NN.dds` | Pause map | |

- Enemies and objects are placed **by name**. The base game registers 64 object types (chests, moving floors, switches, boss
  doors, warp mirrors, elevators and so on), and any stage may use any of them [read].
- Finishing a stage is generic: the boss dies, its chest appears, and opening that chest ends the stage. Only two chapter
  number checks turned up in this path: a water and gimmick test for Chapter 1, and the credits after Chapter 6 [read].
- The save and the menus have room for 32 chapters, and 11 are used [read]. Leaderboards keep only the low 4 bits of the chapter
  number, so chapters above 15 would share boards [read].

**Our own check of the map format:** one DLC still contains the developers' own colour pictures of its walls and rooms.
We turned those two pictures back into a `hit2` grid. All 44,240 cells matched the shipped file, both for collision and for
rooms, and 49 of 51 room neighbour lists matched a simple "rooms that touch" rule [checked]. So we understand the format, and a "paint
a picture, get a map" converter is realistic if we ever want one for route C.

## What HoD Tools already does [others]

- Painting tiles, collision and rooms, and copying whole pieces from any chapter, including owned DLC.
- Enemies, spawners, chests, doors, and switch links, with checks for common mistakes.
- **Test here** starts the game at a chosen spot in about 11 to 13 seconds.
- Exporting a `.hodchapter` file that installs as an extra chapter. Unless it has custom enemies, it carries no code.
- Music import and an example castle.
- Two kinds of file, and the difference matters to us [read in its code]. The **level project** refers to the game's tiles by number.
  The **`.hodchapter`** holds the finished pictures, so for a remixed map it contains game art.

All its features, what it writes when run, and common mistakes are in [hod_tools.md](hod_tools.md).

It calls itself SUPERALPHA (latest listed version 0.10.1, 2026-12-14) and changes quickly, so pin one version.

**Limits it reports:**

- At least 120 x 68 cells. Online, keep a map narrower than about 6,550 pixels (409 cells): wider maps need the editor's extra
  `dxgi.dll` for player and enemy positions to arrive correctly.
- About 18 MB of memory for enemies, at 63 to 92 KB each. Going over crashes the game while loading.
- 201 enemies per stage, counting every spawner's whole pool.
- Enemies notice players only in their own room, and drops belong to the enemy type, not to the map.

**Bosses are the main design limit:**

| Boss | In a new map |
| --- | --- |
| Astarte | Works in any room, tested by the editor's makers |
| Dracula | Works, all three forms tested, but his attacks only happen at the map's left edge (x 64 to 576), so his room must be there |
| Legion | Works, tested. Needs a room he can float in |
| Beelzebub | Loads; the full fight is not reported |
| Death, R. The Count | Likely |
| Puppet Master | Needs his iron maidens placed too |
| Ryukotsuki | Only in a narrow band of the map |
| Gergoth | Needs his tower at Chapter 1's exact position, or he can't be beaten past half HP |
| Menace, Brauner | Only at their original positions |

Origins' Dracula, Beelzebub, Legion and Ryukotsuki also can't share a stage. **Use Astarte for the first
map**: she is the least picky, and she comes with the base game, so no friend needs a DLC for her.

## What our mod has to change [read]

1. **Stop deleting the package.** `InstallDlcPackages` in `dlc.cpp` removes every installed package that is not in `dlc_packages.txt`.
   HoD Tools works around this by adding its own names to the list, but a mod update can rewrite the list. We should allow named
   data-only packages ourselves, and only when they contain no code modules.
2. **Accept chapters above 11.** Chapter names, restart, return to lobby, boss warp, Boss Rush, records, run stats and the loot tab
   assume 1 to 11 (`stage_flow.cpp`, `mod_tiers.cpp`, `mod_extras.cpp`, `tier_records_core.h` and others). Boss Rush and Endless
   should simply skip custom maps at first.
3. **Difficulty tiers.** `MaybeRedirectHardStage` only knows the eleven stock file names. On a custom map, Hard+ and Legend would load
   the plain Hard file and leave the mod's note of the current chapter and tier at its old value. Either make the two extra
   files, or limit custom maps to Normal and Hard at first and say so in the menu.
4. **Online.** The host sends a chapter number, not the map. The game identifies enemies by their place in the list, so two players with
   different versions of a map can hit or kill the wrong enemy [others]. The lobby only mentions missing packages. We need a check of
   map name and file hash that stops the start with a clear message. This is host-synced, so the build tag must change.
5. **Shipping.** `update_mod.ps1` must install the package and its header file. The pictures are the catch: a `.hodchapter` made
   from HoD tiles contains game art, so it can't go in our releases or on GitHub. Two ways round it: ship only the level project and
   let each player's PC draw the pictures from their own files (we write that small step ourselves), or have friends import the
   level project into HoD Tools. All-new art (route C) doesn't have this problem.
6. **Loot.** Chests use the game's own pools, so a map can give existing items at once. The loot tab, randomizer and drop checks
   need an entry for the new chapter.

## First test map [played]

A muted bot played one small map from chapter select to the results: solo, Normal, God Mode on, on a build based on v3.2.9 in its own sandbox copy.

- **The map:** 128 x 72 cells, package 20, chapter 12. Three rooms cut from the pyramid stage (start, corridor with three enemies and a chest, boss
  room), and Astarte. A script wrote the level project, and HoD Tools' own source code built the package. No extra DLL.
- **Works:** listed as chapter 12 with its name and small map, loads, enemies present, Astarte wakes and dies, her chest opens, results screen, no crash.
  Our exe kept the package, because `dlc_packages.txt` had a line for it (`HoDEditor_20`, a tab, `package20`).
- **Wrong in our mod:** results card, run log and replay prompt say "Ch. 11 - Ryukotsuki", with 0 boss damage and no boss time.
  `ReadCurrentChapter` in `stage_flow.cpp` accepts only 1 to 11, then falls back to the save's last chapter. So "play again" would probably start
  Chapter 11 [read]. The boss HP bar and the bots' `launch` and boss HP cheats stop at 11 too.
- **Not tested:** co-op, Hard, Hard+, Legend, a normal character without God Mode, and the editor's own Play button.
- **HoD Tools in that copy:** the editor started and answered, and nothing changed in any other install. With the tools folder placed inside the copy's
  `game` folder, they found that copy even without `paths.json`.

## Risks

- **Mixing the two mods.** Their loader can add its own `dxgi.dll`, which changes the running game. It is written for the stock exe,
  and nobody has reported trying it with ours. Plain maps with stock enemies shouldn't need it. Custom enemies and some extras do.
- **Licence.** HoD Tools is GPL version 3 or later. Using the program and shipping levels made with it is fine by its README. Copying its code
  into our mod would put GPL terms on what we distribute, so write our own small loader changes instead.
- **Online play of custom maps** has been tested by its makers with two copies of the game, mostly on one PC. One report of a real
  two-player session had lag and a missing boss, which they traced to a scripted custom enemy. Stick to stock enemies.
- **Design time.** The technical part is small next to making a castle that is fun with six players.

## Suggested order

| Step | Done when | Effort [guess] |
| --- | --- | --- |
| 1. **Done, passed.** Copy the sandbox and install the editor's example castle or a one-screen test map in it | Our exe lists and starts chapter 12, and opening the boss chest ends the stage | Half a day |
| 2. Two bots in that map | Both load it, enemies and chests agree, and the stage ends for both | Half a day |
| 3. Mod support: items 1 to 4 above, Normal and Hard only | A guest with a missing or different map gets a clear message, and nothing breaks in the F6 tabs | 2 to 4 days |
| 4. First real map from existing tiles, one boss, base-game content only | It is fun in a co-op session | 1 to 3 weeks, mostly design |
| 5. Shipping through the updater (pictures drawn on each PC), then Hard+ and Legend, records, loot tab | Friends get it with a normal update | 4 to 8 days |
| 6. Optional: new art, custom enemies, Boss Rush entry | | Open-ended |

**Stop rule:** if step 1 fails for a reason inside our exe, fix that before anyone designs a map.

## Not known yet

- How a `.hodchapter` installed by their Mod Loader runs in our exe. Our test map was built and installed by script.
- How Endless, Hard+ and Legend behave in a chapter numbered 12 or higher.
- Whether chapter numbers above 15 cause trouble with leaderboards.
- How a custom map plays online over a real connection with our build.

## Sources

- [HoD Tools](https://github.com/diabloterrorgf/Castlevania-Harmony-of-Despair-Tools) (README, `docs/README_DETAILS.md`, `CHANGELOG.md`, and in `docs/research/`:
  `BOSS_STAGE_DEPENDENCIES`, `CH1_RECREATION`, `WREXXIAL_DLC_CLEANUP`, `ONLINE_SYNC_AND_DESYNC`, `ONLINE_COOP_REPORT_2026-12-04`, `TEST_STATUS_INDEX`).
- [CVHDmods](https://github.com/DanaCrysalis/CVHDmods) (MIT): adds a fourteenth chapter, "The Moonlight Within", with its own enemies on HarmonyRecomp v0.6.0.
- [CastlevaniaHD-Research](https://github.com/godotvaniahd/CastlevaniaHD-Research) (CC BY 4.0): `STAGES.md` gives the meaning of each collision value, including spikes and water.
- [DSVEdit](https://gamebrew.org/wiki/DSVEdit): the same idea for the DS and GBA Castlevanias, where rebuilt castles are an established kind of mod.
- Ours: `dlc.cpp`, `mod_tiers.cpp`, `stage_flow.cpp`, `mod_workspace/tools/stage_map.py`, `MODDING_CONTEXT.md` section 4b.
