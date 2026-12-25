# HoD Tools: what it does, for map work

- **Date:** 2026-12-25. **Version read:** 0.10.1-SUPERALPHA (tag commit `078d83a`), by diabloterrorgf, GPL version 3 or later.
- **How sure:** read from its 65-page guide, its docs, change log and parts of its source. We started only
  the editor, once, and used its source to build one test map ([new_maps.md](new_maps.md), "First test map"). "Tried in game" below is the makers' own statement.
- Companion to [new_maps.md](new_maps.md), which says why and how we would use it.
- Get it: [releases](https://github.com/diabloterrorgf/Castlevania-Harmony-of-Despair-Tools/releases), file `HoD-Editor-0.10.1-SUPERALPHA.zip`
  (100 MB, SHA-256 `d0e470c9305538764a2e5048622c37b1f62ac3554adf8037f09530353205ddd1`). The guide PDF inside is the best manual.

## Before anyone runs it

- **It picks the game by itself:** first a `harmonyrecomp.exe` in its own folder or up to two folders above. DLC and saves then come from
  launch scripts near that exe, from `user_data_root` in `harmonyrecomp.toml`, and **otherwise from `Documents\harmonyrecomp`, which holds the
  vanilla saves**. So give it a separate copy of the sandbox and fix the two absolute paths in that copy's `harmonyrecomp.toml` first. An unedited copy
  still points at the original sandbox.
- `paths.json` next to the tools (`exe`, `game_data`, `content_root`) overrides the search. Fill it in rather than trusting the search.
- **What it writes:**
  - a library made from the game's art, in its own folder, at the first start (a few minutes). Never commit it.
  - packages named `HoDMod_NN`, `HoDEditor_NN`, `HoDMusic_NN`, `HoDGameMod_NN` or `HoDTitles_NN` in the DLC folder.
  - lines in `dlc_packages.txt`.
  - `dxgi.dll` (its "HoD proxy") and a `hodmods` folder next to the exe. **Play** and **Test here** always place these. **Install** does it only for features that need them.
  - the save, when chapter records are cleared or music choices are changed. It makes a backup first.
- Play and Test here close a running game without saving. Chapter 32 and package 31 are reserved for them.
- Install and Play need one official DLC, because a package header is copied from it.
- Our exe should be taken for a stock HarmonyRecomp build, since it holds the marker text the tools look for. Its hash is unknown to them, so game mods
  would show "may not work", and proxy features check the code and switch off where it differs.
- Its hitbox overlay uses F1, F5, F8 and F9. Our mod already uses F1, F5 and F9. The keys can be changed in the overlay's options.
- Its library is read from the installed files, so on our build the item lists should include our own gear. A map that hands out such an item
  works only with our mod.

## The parts

| Part | What it is for |
| --- | --- |
| Level Editor | Make and test chapters |
| Enemy Maker | New enemies: recoloured, repainted, with their own stats and AI, or from scratch |
| Mod Loader | Install chapters (`.hodchapter`) and game mods (`.hodmod`), set the order, start the game, compare setups |
| Music Packs | Import tracks and make packs (`.hodmusic`) |
| HoD Mods | Look inside a game mod, or edit a copy |
| Art & Sounds | Pull sprites, sounds and icons from the player's own ROMs, discs and Steam games |
| `hodtools` (command line) | Start a stage directly, check and pack mods, list items, `hodsense` (reads the running game and gives PASS or FAIL) |

## Level Editor

**Layers:** parallax, background tiles, foreground tiles, collision, rooms, enemies, gimmicks, player starts, music zones, patrol paths, and a Survival layout.

**Building the map**
- Start empty or from a copy of any stage. "Copy from stage" takes any rectangle with tiles, collision, rooms, enemies and links.
- Over 300 ready rooms from chapters 1 to 6, and about 250 more from the official DLC. A map using DLC tiles doesn't need that DLC to play, but editing it does.
- Prefabs, saved areas, own pictures as tilesets, and tiles from a player's own Aria or Dawn of Sorrow ROM or Order of Shadows file.
- Collision: solid, platforms, 45 degree and shallow slopes with a slope line tool, spikes, water, half blocks.
- "Auto rooms" makes one camera room per screen. Enemies notice players only in their own room.

**Filling it**
- Enemies, spawner areas, and about 60 kinds of gimmick: doors, levers, floor plates, moving floors, lifts, warp mirrors, traps, chests, candles.
- Switches are linked to doors by drawing a line. Each object can be always, co-op only or solo only.
- Normal and Hard have separate enemies and objects but share the map. A compare button copies differences across.
- Chests: the game's two item pools are fixed, but a chest can have its own list, or share a named "level pool".
- Title in six languages, stage and boss music, own music. About 30 s at CD quality or 160 s at the lowest, because all game sound shares 16 MB.

**Checking and playing**
- The level check lists errors with a jump to each. "Reach" shows where players can get to. Both are approximate.
- Play starts the level in about 11 to 13 seconds, and Test here starts at a clicked spot.

**Files:** the level project is JSON, shared as `.hodlevel.zip`. A `.hodchapter` is the finished chapter plus the project.

## Which features need its proxy

For maps we ship with our mod, stay in the left column. The right column would need their `dxgi.dll` beside our exe, or our own version of the feature.

| Plain chapter data | Needs the proxy or a game mod |
| --- | --- |
| Tiles, rooms, normal collision, water, spikes, slopes, bottom half blocks | Side half blocks, quarter blocks, one-way walls and stairs, custom shapes |
| All stock enemies, spawners, gimmicks, links | Patrol paths, doors that open when a group of enemies is beaten |
| One stock boss with its boss chest | Several bosses that must all be beaten, decoy or secret bosses, "Stage boss" on any enemy (the last not checked in game by them) |
| Chest lists, titles, one stage track and one boss track | Music zones, own time limit, bigger sound or enemy memory |
| Recoloured DLC enemies with their own stats (packages 9, 10 and 17 up) | Enemies made from base-game ones, cloned enemies, enemies from scratch, own AI |
| | Maps wider than 409 cells online, chapters 33 to 99 (single player only), a custom Survival arena |

## Rules that catch people out

- Size: at least 120 x 68 cells, or the camera jumps. At most 512 a side, and 352 x 352 is already too big in area.
- Keep the top-left 34 x 12 cells empty: the player's HUD covers them.
- Every difficulty needs player starts for solo and for co-op.
- A stage needs a boss chest (chest style 4), or it can't be finished.
- Moving floors work only in the room where their path starts. `moveFloor2` works across rooms. A moving floor with one stop, or stops on one spot, can freeze the game.
- `sluice`, `drawBridge` and `elevator` act at fixed places in Chapter 1 or 5, wherever they are placed.
- A warp painting works only when linked under a light.
- Fuma's three generals never act outside their own stage. The tools offer fixed copies.
- For the other bosses see the table in [new_maps.md](new_maps.md).

## Playing together

Everyone needs the same chapters at the same numbers and the same game mods. The Mod Loader shows a short **set code** to compare, and exports a
list with file hashes that sets up another PC the same way. It also has an online panel that connects players through Steam. Our mod
could borrow the idea of the set code for its own "do we have the same map" check.

## Making maps without the mouse

The project file is plain JSON: size, tile layers, one collision and room layer, and lists of enemies and objects. `tools/make_test_level.py` (source
download only) writes a small arena level from code, and `tools/hodlib/build_package.py` turns a project into an installed package. So a script,
or a Claude session, can draft a layout that a person then opens and finishes in the editor. Our first test map was made this way. These scripts are GPL: use them as tools,
don't copy them into our mod.

## Enemy Maker and game mods in short

- **Enemy Maker:** 40 DLC and 43 base-game enemies as a starting point, or from scratch. Stats, drops, resistances, colours, repainted sprite pages and sounds.
  AI as rules, a state machine or a small script language, with a preview. Clones are native code built on the player's PC, and need a separate setup download
  (about 170 MB, plus 300 to 500 MB without Visual Studio).
- **Game mods:** Lua or WebAssembly scripts, file changes made from the player's own copy, new items and characters. Built in: hitbox overlay, practice mode,
  Enhanced Level Editor Features, Survival arena, bigger sound memory, voice language, and small movement mods for Charlotte and Yoko.
