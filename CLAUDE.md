# HoD Expansion Mod — project guide for AI agents

Castlevania: Harmony of Despair (Xbox 360 XBLA, title ID `58410A7A`), played through **HarmonyRecomp v0.6.0**
(static recompilation: PowerPC → C++ via the ReXGlue SDK, Xenia-derived runtime). The mod has two halves:

1. **Data mod (Python)**: patches the game's big-endian `.dat` tables (drops, gear, enemies, stage difficulty)
   from pristine copies in `vanilla_backup/` → `game/assets/data/` and the loose DLC folders in `user_data/`.
2. **Engine mod (C++)**: a modified HarmonyRecomp build adding F6-menu features, host-synced co-op rules,
   jukebox, stage flow control, and v3 extras. Output: `game/harmonyrecomp.exe`.

Releases ship to `https://github.com/JollyOscar/HoD` (this repo). Friends auto-update through
`launch_modded.bat` → `update_mod.ps1`, which reads `releases/latest/download/manifest_sha256.json`.
Read `MODDING_CONTEXT.md` for the verified binary formats and `docs/HOD_MECHANICS_AND_TECH.md` for game mechanics,
movement tech/glitches, drop/luck rules, and why tech gets harder above 60 FPS (with a review of `tech_fps_mode`).
Finished research is indexed in `docs/research/README.md`: read it before researching a topic, and add every new report there (rule under "Doing the work").

## Workflow — everyone (JollyOscar, Dennis/TinkerMans, and every Claude session) — read first
Two people and their Claude sessions change this repo. GitHub is the only source of truth for its state; this file's
"Status" section is a summary that can be stale. `main` is protected: nobody pushes to it, every change lands by pull request.

**1. Start of every session, before any edit**
```powershell
git fetch origin --prune
git log HEAD..origin/main --oneline          # what landed since your copy; read it (git show --stat <sha>)
gh pr list --state open                      # work in flight: who is changing what
gh pr list --state merged --limit 10         # what recently landed
gh release view --json tagName,publishedAt   # what friends are running (latest release)
git show origin/main:mod_workspace/mod_config.json | Select-String '"mod_version"'
```
Then bring your branch up to date (`git rebase origin/main`, or merge it if the branch is already pushed and shared)
and tell the user in a few lines what changed and which open PRs touch the files you are about to edit.
Never work from a stale copy; fetch again before opening or updating a PR.

**2. Doing the work**
- One branch per change, from fresh `origin/main`: `oscar/<feature>`, `dennis/<feature>`, or the session's `claude/...` branch.
- Before touching a file, check open PRs for it (`gh pr list --search <file>` or `gh pr diff <n> --name-only`). If another open
  PR changes the same C++ file (`mod_tiers.cpp`, `mod_extras.cpp` and `stage_flow.cpp` are the usual ones), keep your edit small
  and say so in your PR, or wait for that PR to merge.
- Test in the sandbox only (`build_mod.py` default, `launch_sandbox.bat`, bot test bed). Never touch a stable or vanilla install.
- Decide what to test before you start anything: see "Testing: only what the change needs" below.
- Run `git status` before every commit; never commit game data, music, exes or dumps (see Hard safety rules).
- **Research goes on GitHub when it is finished**, so the other person's Claude can use it: a report in `docs/research/` plus a row in its
  `README.md`. This repo is public, so reports that quote the game's tables go in the private `TinkerMans/hod-vanilla-data-reference` under
  `research/`, with only topic and path listed here. How to write one: `docs/research/README.md`, "Adding research".

**3. Pull request**
- Push the branch, open a PR into `main`: what changed, how it was tested (bot scenario output, sandbox play), what was not tested,
  and **"host-synced: yes/no"** (yes = the netplay build tag must change at the next release).
- Dennis's PRs need JollyOscar's approval (1 review is required). JollyOscar can merge his own PRs himself (admin bypass).
- After a merge, everyone with an open branch rebases onto the new `origin/main` before continuing.

**4. Releases: JollyOscar only**
- Only the owner bumps `mod_config.json` → `mod_version`, the netplay build tag `2.04-ExMod<ver>`, `hrmod/mod_version.txt` and
  `PATCH_NOTES.md`, and runs `publish_update.bat` / `publish_release.py` / promote / `--rollback` / `--allow-stable`.
- Changelog lines: a PR may add its own entry tagged with the *next* version, e.g. `NEW (v3.0.12): ...`, at the top of
  `changelog`, without bumping the version. The owner edits wording at release time.
- Friends' auto-updater follows the latest GitHub *release*, not `main`: merging a PR ships nothing to friends.

**What a clone does not contain** (all gitignored, you supply them): `game/`, `user_data/`, `vanilla_backup/` (your own legally obtained
game + a pristine copy of its `.dat` files), `mod_workspace/recomp_build/{toolchain,msvc}` + `pkg/{sdk,python}` (ask the owner for
`HoD_build_toolchain.zip` and extract it into `mod_workspace\recomp_build\`) and `generated/default/*.cpp` (recompiled from your own
game files). Without them only Python/data work and reading code is possible. Paths like `E:\Games\HoD` and `C:\Users\Gamble\...`
below are the owner's machine; on yours, apply the same rules to your own vanilla install and saves.
**Build setup** (after extracting the zip): `. mod_workspace\tools\re\env.ps1` puts the portable toolchain on PATH/INCLUDE/LIB for that
PowerShell session. First full build (extract, codegen, compile; 10-30 min, ~10 GB):
`python mod_workspace\recomp_build\pkg\src\scripts\build.py --sdk-dir mod_workspace\recomp_build\pkg\sdk --game <your XBLA package file>`
(add `--dlc-dir <folder with your DLC packages + title update>`). Afterwards use `build_exe.ps1` for incremental builds.

## Hard safety rules
- Never modify `E:\Games\HoD` (vanilla install for public online play), `C:\Users\Gamble\OneDrive\Documents\harmonyrecomp`
  (vanilla saves), or `vanilla_backup/`.
- Never commit game data or anything derived from it: `game/`, `user_data/`, `assets/`, `generated/*/`, `*.dat/.txrc/.xex`,
  the exe, `music/` (copyrighted MP3s), catalog JSON dumps. `.gitignore` enforces this; check `git status` before every commit.
- **Stable vs sandbox.** `game/` + `user_data/` is the *stable* install the user plays with friends. All test builds go
  into the *sandbox* (`sandbox/game`, `sandbox/user_data`, `sandbox/music`), a full isolated copy with its own saves that
  never auto-updates. `build_mod.py` defaults to the sandbox and refuses stable without `--allow-stable`; only
  `publish_release.py` (promote) and `installs.bat restore` write stable.
- **Saves are never written by tooling.** Installer/updater only copy *into* a modded install (vanilla save import only
  when the modded copy has none) and back up `save_backups/` before every update. Never move or delete profile folders.
- **DLC packages**: the recomp treats any folder in `user_data/0000000000000000/58410A7A/00000002/` as installed and never
  unpacks over it. Mod DLC files go only into packages that have `000info`; otherwise they are staged in
  `user_data/hrmod/dlc_overlay/<pkg>/` and `dlc.cpp` (`ApplyStagedModFiles`) copies them in right after unpacking.
- **Restore points** (`restore_points/`, local only): every mod file + exe + saves/settings of an install. Created
  automatically before any promote/restore and after every publish. `installs.bat list|snapshot|restore|fetch`.

## Layout
| Path | What |
| --- | --- |
| `mod_workspace/build_mod.py` | `--reset`, `--build` (apply patchers), `--package` (→ `dist/HoD_ModPack.zip` + `dist/update_feed/`) |
| `mod_workspace/patchers/` | `difficulty.py` (4-tier stage files), `drops.py`, `gear.py` (52 custom gear), `characters.py`, `charlotte.py`, `ssd_editor.py` |
| `mod_workspace/tools/` | `hod_inspector.py` (table/stage parser), `txrc_tool.py` (text), `gen_loot_catalog.py` (→ `data/hrmod/loot_catalog.tsv`), `verify_mod.py`, `stage_map.py` (boss rooms / warp spots from `hit2`) |
| `mod_workspace/tools/re/` | `ppcgrep.py` (grep recompiled PPC C++, find enclosing `sub_XXXXXXXX`, dump a function), `img.py` (guest memory dump reader), `build_exe.ps1`, `smoke_test.ps1` |
| `mod_workspace/hod_paths.py` | stable/sandbox path resolution (`HOD_TARGET`) used by every tool |
| `mod_workspace/installs.py` / `installs.bat` | sandbox create/sync-save/launch, restore points (snapshot/list/restore/fetch), promote, updater pin/unpin, `status --verify` |
| `mod_workspace/publish_release.py` / `publish_update.bat` | gate (sandbox holds this version and was launched) → promote sandbox→stable → package → verify → GitHub release at the source commit → restore point; `--rollback vX` for friends |
| `mod_workspace/mod_config.json` | mod version, changelog, drop weights, feature toggles |
| `mod_workspace/recomp_build/pkg/src/` | HarmonyRecomp source (upstream `Wrexxial/HarmonyRecomp` tag `v0.6.0`, commit `2d977c2`) + mod changes |
| `mod_workspace/recomp_build/{toolchain,msvc}` | portable LLVM/CMake/Ninja + MSVC headers/libs (untracked) |

### C++ mod files (`recomp_build/pkg/src/src/`)
- `mod_tiers.{h,cpp}` — 4-tier difficulty (redirects `*_set_hard.dat` → `_hardplus` / `_legend`), unlocks in `user_data/mod_progress.toml`,
  all host-synced QoL sliders (`ModSettings`), lobby property `'TIER'` wire payload (v8), F6 > Gameplay (`ModTierTab`), tier HUD, patch-notes card (F9).
- `menu_tiers.{h,cpp}` + `menu_tiers_core.h` — Hard+ / Legend in the game's own menus: LB / RB on chapter select (page 32, `sub_82414908`) goes through all
  four, the preparation screens (solo 40, host 12, guest 13) and the title card show the tier. The game's own value stays 0 / 1: never give it 2 or 3.
  The tier is saved on A; guests and Survival keep the game's switch. Offline test `tools/tests/menu_tiers_core_test.cpp`; bot scenarios `menu_tiers`,
  `menu_tiers_coop`, `menu_tiers_locked`. Survival = the byte at +4 of the lobby object (SaveManager +19228) is 0; +4040 is only set in solo and is not it.
  In a stage and on its results use `menu_tiers::SpecialStage` (Survival, or that solo flag). Bot scenario `survival_flow` (a match lasts 3 minutes).
- `menu_modes.{h,cpp}` + `menu_modes_core.h` — Boss Rush / Endless as rows under the last chapter of chapter select (solo and host, not Survival): entries
  29 / 30 of the game's own list (31 = the daily challenge, `daily`; 32 = practice, `practice`; the list's score table ends at 32) with the stage index of the run's first chapter, so the game never stores our numbers. Picking one only marks it; the run
  begins when the game itself starts from the preparation screen (`OnStart`, called by `stage_flow`). Route = the one set in F6. Guests get the name through extras
  type 14 (display only). Offline test `tools/tests/menu_modes_core_test.cpp`; bot scenarios `menu_modes`, `menu_modes_coop`, `menu_survival`.
- `tier_records.{h,cpp}` + `tier_records_core.h` — own High Score / Best Time per chapter for Hard+ and Legend (`user_data/mod_records.toml`, local); the
  game's save keeps Normal and Hard and never gets a value of ours. The only functions that touch the records in the save: `sub_82224608` (first values),
  `sub_82415780` (chapter select rows) and `sub_82479998` (stage end). For its compare-and-store the last one reaches the save through r29, which points at our
  own table meanwhile. The tier is the one the stage was loaded with (`LoadedTier`). Offline test `tools/tests/tier_records_core_test.cpp`;
  bot scenarios `tier_records` (again with `--keep-save` = after a restart), `tier_records_coop`.
- `mod_extras.{h,cpp}` — v3: Loot viewer + loot feed, Loadout presets, Color palettes (.COL patch in `NtReadFile`), Skeleton revive,
  Boss Rush / boss warp (F3), loot feed player switch (F1), lobby Party Loot panel, Loot History. P2P sideband UDP port **47662**.
  F6 > Collection has Loot and Boss Rush Loot (`DrawBossRushLootLocked`: Boss Rush exclusives only). Each display switch exists once, in F6 > HUD (`DrawHudToggles`).
  Boss Rush exclusives (`rush_loot_core.h`, one table for the roll and the tab; offline test `tools/tests/rush_loot_core_test.cpp`): one flat roll per
  player and run when that boss's chest opens, on top of the chest's own item (`RollBossRushExclusive`, given by `RerunChestRoll` in `mod_tiers.cpp`).
  Yamato: Ryukotsuki, Legend, 0.5%, Soma/Alucard/Sorin. They are in no chest list, so pity, luck, the randomizer and the loot catalog don't know them.
  Wishlist & farm planner (F6 > Collection > Loot, Wish column; ranking math in `wishlist_core.h`, offline test `tools/tests/wishlist_core_test.cpp`):
  local only, list in `mod_extras.toml` as `[type, id]` pairs; wished drops always toast in the loot feed (`[test] wishlist drop` in test builds).
  Its packet types and header are in `extras_packet.h` (one list for every module; never reuse a number). The palette data (themes, `PaletteSpec`, skins, hair splits)
  and the color math are in `extras_palette.{h,cpp}`; the editor, the .COL patcher and co-op sync stay in `mod_extras.cpp`.
  A swatch for one of the game's 5-bit colors goes through `Pick5Bit` (`pick_5bit.h`), never a bare `ColorEdit3`, or its hue slider wanders (`tools/imgui_checks/run_palette_pick_harness.py`).
- `guest_mem.h` — the shared guest memory reads (`At`/`U32`/`F32`, unchecked `raw::`), `IsGuestPtr`, the player list (`PlayerInSlot`, `LooksLikeSkeleton`), `IsEnemy` (ask it before reading a hit thing's enemy record: the Yorick's skull has HP too, bot scenario `yorick_skull`).
  `balance_probe.cpp` keeps its own `IsGuestPtr` limit (0xA0000000); `sorin_moves.cpp` and `mod_tiers.cpp` still have their own copies.
- `teammates.{h,cpp}` + `teammate_core.h` — teammate locator arrows: each client sends its own position 4x/s in a stage (extras type 10),
  far teammates in the same chapter get an edge arrow (placement = `map_ping_core.h`), red DOWN when a skeleton. Display only,
  toggle `teammate_arrows` (F6 > HUD). Offline test `tools/tests/teammate_core_test.cpp`; bot action `teammates` logs what a bot sees.
- `voice_language.{h,cpp}` + `voice_language_core.h` — the voice language a player picks stays (`voice_language` in `mod_extras.toml`; RT + A on
  character select changes it, or F6 > HUD), and everyone is heard in their own (extras type 15, display only). The game's global `0x8291CB84`
  (1 = Japanese) is reset at boot, on character select (`sub_82411980`) and at every stage end. Hooks: `sub_824537B8` loads a player's voice bank,
  `sub_825919B0` starts a voice cue; the number in a cue's name (`VX_SOM2_ATK1`) is the speaker's place. Replays are left alone (SaveManager +4040).
  Offline test `tools/tests/voice_language_core_test.cpp`; bot scenario `voice_language` (`--cast 3,1` = two characters).
- `stage_flow.{h,cpp}` — mid-stage restart, return to lobby, post-boss quick farm (F5). Port **47661**.
- `endless.{h,cpp}` + `endless_core.h` — Endless mode (random boss of the Boss Rush route each wave, always auto-warped in; each boss
  = a wave: enemy HP x1.10, damage x1.05 per wave compounding, speed +2%/wave, cap x1.30, on top of the run's start tier = the Boss Rush
  Difficulty pick (wave 1 = that tier's regular game); loot tier climbs one step each time the wave curve doubles boss HP (waves 9, 16, 23: `LootTier`), from the start tier up to Legend, with the
  loaded tier's boss HP/ATK/speed boost over the start tier divided back out, datamine Normal->Hard boss mults per chapter). Wave rides in
  the Boss Rush state packet (extras type 4, former `reserved` field; start tier = byte appended at the end, v3.1.1), each client
  rescales its own enemy copies (HP +152/+156 in the `sub_825BEF78` loop, damage in the TakeDamage hook `sub_8244BF10`).
  Run ends on a failed stage (not a mod restart) or the host's End button; scoreboard card sums the MVP card + run_stats rows.
  Offline test: `g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/endless_core_test.cpp`.
- `party_scale.{h,cpp}` + `party_scale_core.h` — Party-Size Boss HP (v3.2.1, host-synced `party_boss_scaling`, TIER wire v12 byte [28]):
  Off / Light +5% / Standard +10% boss HP per extra player, on top of the game's own co-op HP scaling (vanilla +40% per extra
  player: Ch1 Gergoth 1200 -> 1680 with 2 players, 2160 with 3). Players = filled slots of the game's 6-slot player list (same on every client); bosses = boss_hud's form list.
  Rides the Endless HP tracking (`endless::OnEnemyUpdate(..., extra)`). Offline test `tools/tests/party_scale_core_test.cpp`; bot
  scenario `party_scale` (`--bots 3` also logs the game's own 3-player scaling).
- `curses.{h,cpp}` + `curses_core.h` — curses: handicaps the host sets before a stage, each adds LCK. Host-synced
  (`ModSettings::curses`, TIER wire v13 byte [29], never saved, can't change in a stage). Swift Foes: the `sub_825BEF78` loop; Cruel Foes: the finished damage (after DEF) in damage_meter's `sub_8245F478` hook; No Healing:
  ModifyHP `sub_8244E268`, own player only, a revive still works. Numbers are proposals for Dennis. Offline test `tools/tests/curses_core_test.cpp`; bot scenario `curses`.
- `curses_page.{h,cpp}` + `curses_page_core.h`, `curses_page_view.{h,cpp}` — their page: X on chapter select (solo or host, not Survival), a copy of the game's Shop page drawn over the book (Alex: new pages are 1:1 copies of
  the game's, only the content is new). Read on the game thread with the game's own button calls, so keyboard, pad and bots all work; while it is open the step of chapter select is left out. `book_canvas`'s `Place` puts the
  book where the game's menus have it. Text places and sizes are the Shop page's own (tables in the .cpp). Look without the game: `run_database_view.py ... curses:5:0`. Offline test `tools/tests/curses_page_core_test.cpp`; bot scenarios `curses_page`, `curses_page_coop`.
- `daily.{h,cpp}` + `daily_core.h` — daily challenge: the row under Endless. The UTC date gives a chapter and two curses (`Of`; a change of it changes everybody's day), the player picks the difficulty; best score and time
  per day, difficulty and solo / co-op in `user_data/mod_daily.toml` (local). The row and the run are in `menu_modes`: an ordinary stage of that chapter, which stays picked for the next try. Meanwhile `mod_tiers::SetDailyRules` puts fixed rules
  over the host's own settings (host-synced: they travel as the host's rules; the day goes with extras type 14). The result is read where the game works out its own records (`OnStageRecords`, called from `tier_records`). F3 is refused. A chapter
  the player doesn't have shows "Not unlocked" and A does nothing (`HidesPress`). Offline test `tools/tests/daily_core_test.cpp`; bot scenarios `daily`, `daily_coop` (`daily` action = another day).
- `practice.{h,cpp}` + `practice_core.h` — practice room: the last row of chapter select, solo only, so not host-synced. An ordinary stage that starts at its boss (`extras::WarpToBoss`), who can't be beaten (`KeepsHp`: refilled to 200,000 in
  `boss_hud::OnEnemyUpdate`), with a damage readout. Options page: X on the row (`curses_page`, which draws both pages). Nothing is kept: the save data (0x3B00 bytes at SaveManager +4120) is copied while the stage loads and put back when it ends, on the
  results page before it saves, and in the menu. **Anything new that writes a file of the mod's own during a stage must ask `practice::Active()`.** Offline test `tools/tests/practice_core_test.cpp`; bot scenario `practice`.
- `rival.{h,cpp}` + `rival_core.h` — the curse Hunted (host-synced: yes, it is one of the curses): 40 to 80 s into a stage another character steps in, follows the player and fights with their own weapon and skills. Beaten = one more roll of
  the boss chest for everybody (`TakeReward`, in `sub_823A8F78`). All numbers are proposals in `kRules`. A second player object, made by a second call of `sub_8245C990` right after the scene made its players (hook `sub_8245C808`, alone and in co-op),
  always on the thread's real registers: a call that loads a module must never run on a copied `PPCContext`. Until it comes it is hidden (object +12) and off the game's player list, so a solo stage stays one. The mod's own loops skip it
  (`guest::g_not_a_player` in `PlayerInSlot`): ask `rival::Is` in anything new that takes a player object from the game. It is another PC's player (+2352 = 2) and this PC's only inside the calls that need it (input, the start of an attack
  in `sub_824470B8`, gear from the save, being hit); scripted input (+2364) makes the game treat it as an enemy: players can hit it, and its weapon hits the player but no enemy. Its HP is counted by the mod (`Duel`), the game's is kept full;
  its hits take a share of the player's max HP. It leaves the player list before the scene ends (`sub_8247C4E0`), else the game crashes. Its own kicks and staffs (`BoxGroup`) and the shots of its shots (`Attacker`) need the mod's help to count as its. Co-op: every PC has its own copy, picked by the stage seed (lobby object, SaveManager +19228, at +240); the host sends place, buttons and HP
  (extras type 16; type 17 = which characters a guest's game has: the rival is one everybody has, `ModSettings::shared_cast`), each PC works out the hits of and on its own player, guests send what they dealt. Offline test `tools/tests/rival_core_test.cpp`; bot scenarios `rival` (`--rival 2,3` = a stage for each), `rival_coop`.
- `cards.{h,cpp}` + `cards_core.h` — enemy cards: Hard+ and Legend (`ActiveHardTierLevel() >= 1`, so Endless follows its loot tier), 1% per kill on Hard+ and 3% on Legend (`DropRate`),
  one per compendium enemy, rolled by each client for itself in the kill count hook `sub_82247990`; collection in `user_data/mod_cards.toml`
  (local). Gold (boss) = +1 Luck, green (Ch10/11 mini boss) = +1.25% MP regen, both only for the player's own character. Pickup uses the game's
  item bubble; teammates see it through extras type 12 (display only). `card_icons.{h,cpp}` draws the cards in the Monster Compendium,
  `card_sound.{h,cpp}` plays the three jingles (`mod_assets/card_pickup_*.wav`, made by `tools/gen_card_pickup.py`). Offline test `tools/tests/cards_core_test.cpp`.
- `card_rewards.{h,cpp}` + `card_rewards_core.h` — what blue cards give by how many are owned (10/20/30/40/50/60/73: max HP, skill experience, souls/spells/glyphs, damage taken and dealt).
  Each client works it out for its own player: not host-synced, nothing sent (a teammate's screen shows damage numbers without the bonus). "Regular" = enemies with a blue card.
  Finished damage: `sub_8245F478` hook in damage_meter (enemies and, from TakeDamage, the player); boss parts that skip it: formula hook in crush_scale. Max HP: `sub_8245AD10` and the
  menu totals `sub_8245D9A0`. Steps 20 and 30 do nothing for Alucard and Sorin. Compendium page: `card_icons.cpp`. Offline test `tools/tests/card_rewards_core_test.cpp`; bot scenario `card_rewards`.
- `crits.{h,cpp}` + `crits_core.h` — critical hits (host-synced: yes, the rule must be the same for everybody; nothing is sent): 1% per 4 LCK, 25% at most, x1.5 on the finished damage. The game has none of its own.
  LCK = `sub_822300F0`, so all the mod adds counts. Each client rolls for its own player with its own dice (`OnHit`: `sub_8245F478` hook in damage_meter, boss parts: formula hook in crush_scale), never for a dual crush; a teammate's
  screen shows the hit's normal number. The number: `sub_825A8088` makes it, `Dress` gives a crit's its palette row (202 of `c_com00.col`) and the "!" (drawn into a blank place of `f_com05*.csr`; frame 268 of `p_com00.opd` points at it, both in
  `asset_patch.cpp`), `sub_825A7C80` its size and pop. The game blurs any sprite whose scale is not a whole number (`sub_823D1FE8`, sprite byte 156): `Dress` turns that off, so the larger digits stay as sharp as the normal ones. Sound: `mod_assets/crit.wav` (Frank's, made with ElevenLabs), played through `weapon_sound`, at most once in 80 ms. Look: Frank's pick. Bots never crit unless a script says `crit_luck`. Offline test `tools/tests/crits_core_test.cpp`; bot scenarios `crits`, `crits_coop`.
- `card_aura.{h,cpp}` + `card_aura_core.h` — 36 auras round the player, each unlocked by its achievement, or all by the 92 cards (F6 > Character > Aura; choice and colours in
  `user_data/mod_aura.toml`, local). Drawn by the overlay in a stage only, never in the lobby or menus. `sub_824476B8` draws one player with all they
  hold; the sprites it hands to `sub_823D2648` give the exact picture and place of that frame, and their pixels (read from the loaded sheets) are
  left out of what belongs behind the character. Every client draws everyone's from extras type 13 (display only); "Show teammates' auras" is
  local. A new aura = a drawing function in `art`, an `Id` and a line in `kLooks`. The F6 preview uses the same code on the standing sprite.
  Crimson gaze follows the eye: `card_aura_eyes.h` has its place in every picture of every character (worked out once by matching small pieces round the eye; 0 = face hidden; if Sorin is redrawn his part must be made anew, `verify_mod.py` checks the number of pictures), `FollowEye` keeps
  where it was in the stage for the trail. Afterimage is the game's own trail (effect 1, `sub_82464870`): only Soma, Alucard and Sorin carry its mark (bit 2 of character object +528), `GiveAfterimage`
  (before `sub_82452F48`) sets it on anybody else who wears that aura, on every client. Nothing is drawn by us.
  Offline test `tools/tests/card_aura_core_test.cpp`; bot action `aura`.
- `player_cards.{h,cpp}` + `player_cards_core.h`, `player_cards_view.{h,cpp}` — 40 styles for a player's card in the lobby, each unlocked by one achievement (`kCards`; the numbers are saved and
  sent, never change one; 101 to 110 are kept for animated Prestige cards). The game draws all six cards itself (`sub_82400140`, one paper for everybody), so the mod draws over its picture: a thread
  looks at it (`Presenter::CaptureGuestOutput`, as Sorin's crush does) about 4 times a second while the team panel is up (every lobby page, also before Finalize Team), `Look` finds the face-up paper cards and cuts out their black letters, and
  `DrawOverGame` lays the art on with holes for the portrait and `kThings`, then `Paint`'s layer: the letters again in light colours, and in `kThings` the art wherever `Cover` finds only paper. Online that leaves the signal bars and
  the ready mark; offline the game's lion ornament lies there, and the art covers it, as it does an empty free box. No letter is read from the ornament. Whose card it is (`Whose`): the name the game writes on it
  (read from the team panel each frame it is filled, `OnPanel`: card +120 is a string), else a card alone is the player's own. No match = the
  game's own card stays. The cards stay while a stage loads: what counts is how far the game has slid each one (card +76, `SlideOf`), not the kind of page; the art slides
  with its card, `kPictureLate` frames after the panel, because the picture is that much later on the screen. In a stage the panel is still filled, with every card away. The log line `[cards] player cards: ...` says what was found. Friends' cards come by extras type 19 (display only, not host-synced; an unknown number is the plain card).
  Choice in `user_data/mod_player_cards.toml`, local. Art: `mod_assets/player_cards/*.png` (213 x 84, one pixel a menu unit), our own. Tab: Customization and F6 > Character.
  Offline test `tools/tests/player_cards_core_test.cpp`; pictures and clicks without the game `tools/imgui_checks/run_player_cards_view.py`; bot scenario `player_cards`, bot action `player_card`.
- `lobby_countdown.{h,cpp}` + `lobby_countdown_core.h` — finalized online lobby: X of a **ready** player starts 10 seconds that everybody sees, X again (any ready player) starts at once, B in the lobby (anybody) cancels; in shop and
  equipment menus B only goes back and the time runs on. Not ready: X stays the game's "Search for more members". The host keeps the time (virtual UDP port **47663**, state 4 times a second; a guest's press is sent until the state shows it).
  At 0: `stage_flow::RequestLobbyStart` (`FlowMode::kLobbyCountdown`, packet type 7: ready, wait for the guests' acks, Start); `sub_82417A60` (the step of the page manager) presses B for a player who is in another page, so each menu closes
  the game's own way (turned back by force after 5 s). Rules: Frank's design. Changing the packet needs a new netplay build tag. Art and sounds: `mod_assets/countdown` (`tools/gen_countdown.py`; the Jacquard typefaces are OFL, their licences are installed with them).
  Offline test `tools/tests/lobby_countdown_core_test.cpp`; bot scenario `lobby_countdown`, bot action `countdown`.
- `achievements.{h,cpp}` + `achievements_core.h` — 75 achievements, 1,120 points (72 and 1,075 without Rafe): the game's 12 (caught in `sub_82227480`, where the game unlocks them; its names, texts and
  pictures `x_rslt01..12.png` are read from the player's own files, `png_core.h`) and 63 of the mod's (list, texts, aura pairs: `kInfos`). Every character has three of their own, 45 points together
  (`Info::hero` = the heading in the list; saved by key, so never change a key). `hero_achievements_core.h` holds what must happen in a stage (`rules::kAll`: skills used or not used, last hit on a boss,
  kills with one cast, a boss without losing HP), fed by the cast request `sub_8244CA98`, the experience of a hit `sub_8245D008` (none for souls, dark magic and spells) and the hit handlers; "has cleared
  chapter N as X" is in the record (`cleared_by`, filled once from the stage log). Offline test `tools/tests/hero_achievements_core_test.cpp`; bot scenario `hero_achievements` (`--cast`).
  Sorin's three have rules of their own (`SorinStage`; listed only where the roster has him, `extras::HasSorin`): One Draw (his last hit on a boss, a perfect-draw cut, at most 2 s before
  the kill count hook in `cards.cpp` sees it die, `sorin_moves::LastLocalHitOn`), Unbroken (5 landed perfect draws in a row; a plain draw or a hit that hurts starts over),
  Nothing to Discuss (Hard+ / Legend clear as Sorin, no normal swing (`WatchSwing`), at least one perfect draw landed). Their numbers are proposals for Dennis. Local only, not host-synced, nothing goes to Xbox
  Live. Kept in `user_data/mod_achievements.toml` with a small record of cleared chapters, because the older files also count God Mode; old progress is counted once, on the first start.
  Boned differs from the Xbox rule: the whole rest of the party (2+ players) must be skeletons. Every aura has one achievement that unlocks it (`UnlocksAura`); all 92 cards still unlock all.
  Never call another module while holding its lock. Offline test `tools/tests/achievements_core_test.cpp`; bot scenarios `achievements` (menu pages), `achievements_coop`.
- `menu_pages.{h,cpp}` — the mod's pages over the main menu: the Achievements row opens the list (hook on `sub_826564E8`, the Xbox call that shows nothing here), the Storage Device
  row (6) is "Customization": auras, color palettes and player cards, the same panels as in F6 (`card_aura::DrawPanel`, `extras::DrawPaletteEditor`, `player_cards::DrawPanel`), and the marketplace row (7) is "Database", a page over the whole screen (`Page::kDatabase`), also from F6. A row of ours = a line in `kOurs`. The game stands still under an open page; a stage that starts closes it (`OnStageLoading`).
- `database_row.{h,cpp}` + `database_row_core.h` — the Database row under the Item Compendium in page 17 (preparation screens and grimoires), a real eleventh row: the game's ten are moved closer together in its table of places (0x828F9488), ours has two texts of its own,
  and while the hand is on it the game believes it is on row 4. The page's hooks `sub_823ED5A8` / `sub_823EDAA8` are in `book_loadouts.cpp`. All pages share one draw list, so a text of ours that outlives its page stays on every menu: each page has its own row (`Rows`), and `OnFrame` hides the texts of a page that no longer steps or draws. Offline test `tools/tests/database_row_core_test.cpp`; bot scenario `database_menu` (both menus).
- `database.{h,cpp}` + `database_core.h`, `database_text.h`, `database_pages.h`, `database_view.{h,cpp}`, `book_canvas.{h,cpp}`, `game_art_core.h` — the in-game database, an open book in the game's own look (main menu > Database; under the compendiums; F6 > Collection > Database):
  every character, item, skill, enemy, chapter, plus how the game works. All numbers and names are read on the player's PC from their own files (tables, DLC, stage files, `loot_catalog.tsv`), so new gear, drops and
  tier changes show up by themselves; never put a table's numbers in the repo. By hand, in `database_text.h`: topics, character guides, what each armor effect does (`Effect`). **A change to a rule, option, move or mode
  needs its lines there**; what was neither read in the code nor measured starts with "? " (shown as "Not confirmed"). Chances are without LCK, pity and the randomizer. Display only, not host-synced.
  Every page has a picture (`PictureOf`: its own, or the one named in `database_text.h`), and every number of its table. After a change to pages or tables run `tools/imgui_checks/run_database_view.py --install <install> --out <folder> --audit`: it lists
  each entry without a picture, a number, an explanation or a source. Weapon specials: `docs/research/weapon_specials.md`.
  The book opens on its contents (`Section::kContents`: one entry per section, no tutorial, Alex's wish). `Art::Soon` spreads new pictures over frames (`ms_per_frame`), so lists use it instead of `Get`. The game's
  compendium pictures are cut where its parchment frame lies on them: `MendCuts` closes the gaps. `database.cpp` includes the SDK's `immediate_drawer.h` last (windows.h macros).
  `page_flow_core.h` shares an entry out over the pages: a table of up to 40% of a page is never split. Offline test `tools/tests/page_flow_core_test.cpp`.
  `book_canvas` draws in the game's 1280 x 720 units with its paper, fonts, pen, buttons, icons and portraits, read from the player's files (never commit any). Beside the game's own prompts (`Tight`) A, B, X, Y are its coloured buttons (`menu/ranktex_0.dds`); on the mod's own pages they are printed with its button font. Offline tests `tools/tests/database_core_test.cpp` (made-up tables), `game_art_core_test.cpp`; pictures of every page from an install without the game: `tools/imgui_checks/run_database_view.py`. How the hidden effects were found: `docs/research/hidden_passives.md`.
- `book_loadouts.{h,cpp}` + `book_loadouts_core.h` — saved loadouts at the grimoires in a stage: X on the book's first page (menu page 17, made by `sub_823ED5A8`, step `sub_823EDAA8`) opens the list as a page of
  `menu_pages`, A puts one on through the game's own equip calls (`sub_8245A400` / `sub_8245A7D0`), so nothing new is sent (host-synced: no). The lobby uses the same page 17 and stays as it is:
  only a book in a stage has a player handle in its session. Items the player no longer has keep what is worn. Offline test `tools/tests/book_loadouts_core_test.cpp`; bot scenario `book_loadouts`.
- `asset_patch.{h,cpp}` — changes to the game's own picture files, made in memory as the game reads them (file hooks in `mod_tiers.cpp`), so the build
  needs none of them and no game art is shipped. The bubble's card icons go into empty cells 253..255 of `gimmick/icon/icon00_weapon.dds`
  (`icon_sheet_core.h`, art in `card_icon_art.h`; a cell in use is left alone and the item's normal icon shows). A new icon = one more entry in `Icons()`.
  Offline test `tools/tests/icon_sheet_core_test.cpp`. Never read such files from `vanilla_backup/`: the release PC's copy has only the tables the build patches.
- `crush_scale.{h,cpp}` + `crush_scale_core.h` — dual crushes keep up with Hard+, Legend and Endless (host-synced): each crush hit is worked
  out against the enemy's DEF on the reference difficulty (Hard; Normal for an Endless run started on Normal), then multiplied by how much more
  HP it has. Damage formula hook `sub_82227B70`; the attack is recognised in damage_meter's `sub_8245F3C8` hook. Normal and Hard untouched.
  Offline test `tools/tests/crush_scale_core_test.cpp`; bot scenario `dual_crush --difficulty legend` or `--crush-wave N`.
- `run_stats.{h,cpp}` — stage results + `user_data/hrmod/run_stats.tsv` (one line per stage, damage dealt from the meter included).
  Each client measures only its own player (damage taken = HP lost around ModifyHP `sub_8244E268` via the character's GetHP
  vtable +660; deaths = Skeleton OPD rising edge; heals = slot-14 consumable count drop in `sub_8245B100`; boss time = the damage
  meter's first boss hit -> boss down) and sends it on the extras sideband (type 8) at boss down and at the stage end. The MVP card
  (`damage_meter.cpp`, type 7) shows those columns; run_stats' own card only appears for a failed stage. Display/logging only.
  A dual crush's damage is applied only by the game of the player who started it; the partner's half is worked out from `sub_8245F478` (final
  damage of a hit) and paid from the HP the boss then loses. Bot scenarios `sorin_stats` (dealt) and `sorin_stats_hurt` (taken) check both against real HP.
- `testbot.{h,cpp}` — dev-only scripted test driver for `tools/bot_test.py`. Inert unless `HRMOD_TEST_SCRIPT` is set
  (then it owns pad 1 via hooks on the XInput wrappers `sub_82765818`/`sub_82765810`, ignores real input, and runs timed steps).
- `test_audio.{h,cpp}` — silent or recorded sound of test copies (`HRMOD_TEST_AUDIO=mute|record`): the mod's miniaudio engines run on the null device, the
  game's own sound is muted by the SDK's `--audio_mute`. A new sound engine must start with `test_audio::InitEngine`. Offline test `tools/tests/test_audio_test.cpp`.
- `sorin_moves.{h,cpp}` + `sorin_moves_core.h` — Sorin's skills (ID 12, inert for everyone else): hold X + release = quickdraw (release at the
  glint = perfect, +1 focus), Y distant cut (held 0.8 s = the big one, `FarCharge`; a tap leaves on release), side+B (or B alone in the air without the pips for the form) dash cut, Up+Y orbiting blades (again = fire), B alone awakened form (5 focus, drains MP;
  B twice ends it, `END_FORM` in the bot scripts; `SkillPress` tells the kinds of B apart and gives a late direction 0.10 s; Up+B is the rising cut). All numbers are in `kTune`; per-sword traits in `sorin_gear_core.h`. Only the local Sorin adds hitboxes (`sub_823C4C40`, right after
  `sub_8244A450`); friends get effects and poses on the extras sideband (type 11). The dash uses the engine's pending displacement (player
  +2520) clipped by its wall probes `sub_82456280` / `sub_82456668`; writing the physics x is undone every step. His own animations are 104-143 (perfect draw: 109 standing, 136 air, 137 crouching; boxes and ticks of 136 / 137 are those of the normal 112 / 114). Each cut of the perfect draw has its own sound, played when it hits (`CutSound`, `sorin_cut_hit1..3.wav`; echoes that miss: `sorin_cut_miss.wav`); friends hear it through the hit packet's y1 and `Fx::kMiss`.
  `sorin_moves_fx.h` draws every effect (colours per sword: `kLooks`). Its slashes are pictures (`sorin_fx_art.h`: PixelLab art in `tools/sorin_art/fx`,
  packed by `tools/build_sorin_fx.py` into `mod_assets/sorin_fx.bin`): a pixel keeps only its shade and gets the sword's colours; each is placed on, and scaled to, its damage box.
  The counter's answer is animation 138 (`kCounterCut`): two slashes (`kCounterBeats`, worth a perfect draw together) instead of
  the flying edge and the rift. Damage follows the picture: a draw hits with the attack boxes of the
  sprite frame on screen (read live from the loaded `.opd`), then with the flying edge (`WaveRect`, shared by drawing and damage).
  Offline test `tools/tests/sorin_moves_core_test.cpp`; bot scenario `sorin_moves` (needs a `HOD_SORIN=1` sandbox, else `--sorin none`)
  `--sorin-boxes` outlines the live damage boxes, `--sorin-sword 165..194` or 240, `--sorin-outfit 0..7`).
  Awakened colours: rows 16..23 of his `.COL`. The hook on `sub_82449C30` (copies the player's outfit row, player +88, to his sprite) adds 16
  for an awakened Sorin only, so nobody else in the same colours changes; a player's own custom colours stay.
  Multi-hit skills: `kFarBeats` / `kDashBeats` / `kPerfectBeats` (time and share of the damage per hit; shares sum to a little over 1 because
  each hit pays the enemy's DEF again). Poses follow the game's own animation (`StanceOf`), which runs on underneath his.
  The camera's corner is stored in zoomed pixels: divide by the zoom before drawing anything at a world position.
  Bot scenarios `sorin_awake` (2 bots: who changes colour, leaving a stage and dying awakened; `--sorin-custom`) and `sorin_body`
  (1 bot: every stance and move, animations play to their end, hurt box per stance, effects on screen).
  Awakened aura: a pale blue flame on a column of springs (`Aura` in the core header, `DrawAura` in `sorin_moves_fx.h`), drawing only,
  run by each client from where it sees him. Everything the overlay draws on or round him uses `card_aura::OnScreen()`: camera and place of the
  picture that is on the screen. The game is up to a few pictures ahead of it, so its newest camera or position makes effects slide when the view scrolls.
  Dive kick: Soma's own (state 22, enter `sub_830ADF90` / update `sub_830AE1A8` in his module: 450 px/s down, up to 260 sideways, bounces at 300; sprite
  animations 40 straight, 39 diagonal, 11 bounce), so input, damage and co-op are the game's. A pose of his hides the game's attack boxes, so no pose may
  show in state 22, nor the sheathe pose in state 10 (slide); a draw or dash started in a slide does, and `Under` then lets the slide or swing go on where it was, so it can't hit twice. A hit plays his own back flip (135) over the bounce, unless he is sheathing (the glint must stay readable); his own PC decides it and tells the others (`Fx::kFlip`). His touch is `DiveDraw`: a bounce with a draw ready opens the perfect window again; a draw let go in the kick waits for its end.
  Taunt (Up held 0.35 s, drawing only, silent but for the ghost's music): animation 145 = the hand goes to his face, he sighs into it (you see it, there is no sound), 124 = he stays like that (one picture), 146 = the hand comes down
  (`LowerHand`: from where it was if he lets go early). Friends' games play the same from his state packet (`PoseFriend`). Bot scenario `sorin_taunt` (2 bots).
  Attack pressed with the stick to a side is hidden from the game (`RunHold`), so its swing does not stop him; a tap swings on release. A swing begun standing is broken off when he
  holds on and pushes the stick. A press that completes a motion is never hidden: `MotionWith` asks the game's own comparison (method +1068). His only motion is quarter circle + X. Bot scenario `sorin_charge` (1 bot).
  X and Y charge in the middle of every move of his: X pressed in one is hidden from the game too (`KeepsMove`), and what is let go while the move doesn't allow it waits
  for its end (`KeptDraw`, `Pressed::keeps`). Friends get the glint of a full charge in his state packet. Bot scenario `sorin_follow` (2 bots); through a counter: `sorin_counter`.
  Y works on release: a tap = the distant cut, held for `far_charge` = the big one (`FarCharge`, `kFarBigBeats`); friends tell them apart by the width in the packet (`IsBigFar`).
  Hits: the TakeDamage hook (`sub_8244BF10`, mod_tiers) reads his HP around the game's own call; only a hit that took HP stops the draw and
  costs a pip (`AfterTakeDamage`, `HitLanded`): the game turns some hits away inside that call. A hurt state stops the draw only within
  `kHurtAfterHit` of such a hit. Every stopped draw logs `[sorin] draw stopped: <why>`.
  Flow: `GivesWay` ends a pose from its `free` tick (`kAnims`) when he runs, jumps, crouches, lands or swings; keep `free` past the last attack box of a draw.
  `Pressed` = 0.15 s input buffer for Y; B and the blades wait 0.35 s (`skill_buffer`) with the direction held at the press (`SkillPress`). In the pause of a hit (player +2932)
  the game doesn't read the pad, so the mod reads the buttons itself then (no bot run has shown that pause yet). Bot scenario `sorin_dive` (2 bots); every skill in the air, late presses and the counter against several enemies: `sorin_air` (2 bots).
  Counter draw (#146 idea 5; `sorin_counter.h` + `sorin_counter_core.h`, code in `sorin_moves.cpp`): Down + B (also in the air) holds the sheathed sword up for `window` s (0.5; animation 140 / 141 is as long), with a hurt box as high as he stands: a hit in it
  goes through the dash's "ignore this hit" path (`OnTakeDamage`) and is answered by a free perfect draw. `user_data/mod_sorin_counter.toml` with
  `enabled = false` makes it his dash cut again. The stance has pictures of its own (140 ground, 141 air),
  on screen exactly as long as it catches; 142 / 143 = he lowers the sword when nothing came. Friends get its length once (`Fx::kGuard`) and end it themselves.
  Only the rising cut swings upwards: his draws in the air (112, 136) go across or down.
  Offline test `tools/tests/sorin_counter_core_test.cpp`; bot scenarios `sorin_counter` (`--counter off`), `sorin_stance` (2 bots: stance, air draws, awakened flame while scrolling).
- `sorin_skills.{h,cpp}` + `sorin_skills_core.h` — six of his skills level up with use (dash cut, awakened form, distant cut, blades, counter, rising cut). They are no items: ids 40..45 of the
  spirit category exist only as entries of his row of the save's experience (save data: only append, never renumber) and on the menu pages. While one of the game's page functions runs for him
  (`ShownSlots`), his empty skill slots hold those ids; they are put back before it returns, because the game takes an item it doesn't know out of a slot. Name, text, icon, MP and level are
  answered by hooks. A hit counts for the skill whose box it landed in (`Hit::skill`), through the game's own `sub_8245D008`; past 9 `skill_levels` takes over. What a level gives = `kPowerFirst` .. `kPowerTop` /
  `kDrainPerLevel`, and from level 9 on one more hit, blade or bright diamond (`sorin_level9_core.h`; asked once per use, `Nine` in `sorin_moves.cpp`; friends get it in the packet's `number`; bot scenario
  `sorin_level9`, 2 bots). A new skill: `Skill`, `kInfo`, `kArt`, `MpOf`, `kSlotSkill`, `skill_levels::Has`. Offline test `tools/tests/sorin_skills_core_test.cpp`; bot scenario `sorin_skills`.
- `sorin_ultimate_core.h` + `sorin_ultimate_fx.h` (engine side in `sorin_moves.cpp`: `StartUltimate` / `StepUltimate`) — his ultimate, Final Draw. Awakened, perfect draws fill `Focus::bright`
  instead of the pips; five of them and B alone (also in the air, where he hangs) = 14 cuts, a silence, then all lines open (7 hits, 2 s, `kBeats`), and the form ends at the burst. During it he can't be hurt, his MP
  drain rests and the game reads an empty pad (the scripted-input byte, player +2364, set only around `sub_824495E8`). Display packet `Fx::kUltimate` (host-synced: no); a friend's is drawn with about half the lines,
  weaker, without the dimming, flash and shake. A partner's dual crush doesn't interrupt it: both run to their end (bot scenario `sorin_ult_crush`, one timing). Should something else take him out before the burst (a cutscene: `scripted`), `BreakOff` gives the diamonds back and keeps the form. No art of its own: animations 131, 109, 107, 108, 130, 132. Sounds `tools/gen_sorin_ultimate.py` (times copied from the core header); the game's own
  hit sound (`SE_HIT_...`, a slap) is left out of its hits (`HitSoundIsOurs`). The little air in the ultimate's sound is the game's own
  blade swings, mixed in at startup from the player's sound banks (`sorin_ultimate_sound_core.h`, offline test `tools/tests/sorin_ultimate_sound_core_test.cpp`): never commit them.
  Offline test `tools/tests/sorin_ultimate_core_test.cpp`; bot scenario `sorin_ultimate` (2 bots).
- `sorin_rise_core.h` + `sorin_rise_fx.h` (engine side in `sorin_moves.cpp`: `StartRise` / `StepRise`) — his rising cut, Up + B, also in the air but once until he lands (`L.rose`): a short slide in (`Shove`; up to an enemy, not past it: `SlideTo`), then the game's own jump
  (next state 11), its speed held while he cuts. Three hits, each with its own ticks of animation 139 and that frame's attack box; pose and flight both wait in the pause of a hit. With the last hit the pose ends and the game's own air picture, fall and
  controls take over. `kTip` = the point of the sword per tick, where the slash ends. The drawn slash (`fx/rise.png`) is as wide and high as the boxes: change `front` / `blade` and `takes.json` together. Display packet `Fx::kRise`.
  Offline test `tools/tests/sorin_rise_core_test.cpp`; bot scenario `sorin_rise` (2 bots).
- `sorin_lift.{h,cpp}` + `sorin_lift_core.h` — enemies the rising cut hits go up with him and come down beside him (host-synced: yes, `Fx::kLift`). The game has no launch: its hit handler never reads the push of an attack box. In the `sub_825BEF78` loop a
  caught enemy gets 2% of its time and the mod writes its height (+92), straight up and back to exactly where it stood, so walls don't matter; under a ceiling it goes no higher than he does. Every PC runs its own enemies and names them by the halfword at +552
  (the game's damage packets do too). Bosses (byte +236) and the enemies in `kStays` (fixed, huge, mini bosses) stay. Offline test `tools/tests/sorin_lift_core_test.cpp`.
- `sorin_crush.{h,cpp}` + `sorin_crush_core.h` — Sorin's dual crush with any partner: 3 s like most of the game's (`sub_8244FD40`), sixteen cuts with screen shake (camera hook `sub_82598150`), then every player's screen breaks like glass. The game gives every pair with a
  character above 9 its Aura Blast (crush id 8, object vtable 0x821EDF60); that object, its id and the 60 MP stay, its shockwaves become seventeen hit boxes, one per cut and the big one at the break (540 power in all,
  Sorin counts with STR if that beats his INT). The game's own picture (`Presenter::CaptureGuestOutput`) stands still and breaks for the whole room;
  meanwhile enemies run at 2% speed (`EnemyClock`, in the `sub_825BEF78` loop) and no player can be hurt (`Shielded`, hooks in `mod_tiers.cpp`). `sorin_crush_effect` (F6 > HUD), sounds `mod_assets/sorin_crush_cuts.wav` + `sorin_shatter.wav` (`tools/gen_sorin_crush.py`, times copied from the core header).
  Offline test `tools/tests/sorin_crush_core_test.cpp`; bot scenarios `sorin_crush` (`--sorin host|all`, `--bots 3`) and `sorin_crush_hurt`.
- `sorin_movelist.{h,cpp}` + `sorin_movelist_core.h` — F6 > Character > Sorin's Moves (only where the install has him): every input, MP cost and effect,
  focus, and each sword's draw traits. Display only. The words are built from `kTune`, the beats and `kDrawTraits`, so a balance change updates the page;
  a new move or input needs a row in `Moves()`. Offline test `tools/tests/sorin_movelist_core_test.cpp` (run from the repo root: it checks the sword names against `patchers/sorin_gear.py`).
- `rafe_cards.{h,cpp}` + `rafe_cards_core.h`, `rafe_moves_core.h`, `rafe_found_core.h`, `rafe_net_core.h` — Rafe Harrow's cards (character 13, off by default; his body is `rafe.cpp`).
  RB / Y turn the Suit in hand, B plays an Arcana: alone The Magician (changes the whip for 14 s), with a side The Chariot (rush), Up The Tower, Down The Moon. Four of the twelve pairs exist (`kPairs[..].ready`:
  Magician and Chariot with Flame and Frost); a card that is in no finished pair is never given. A pair, its MP and power = `kPairs`; how the moves run = `kTune`; which boss has which card = `kBossCards`: all proposals for Dennis.
  Card ids 20..26 (category 10) and their places are saved: only append. What he owns is in `user_data/mod_rafe.toml`. A Prestige puts every card he has back to level 1 (`OnPrestige`).
  Up + X = his subweapon: the game's own (Jonathan's, category 5), worn in the real slot 9 and thrown by the game itself, which is shown X as B for that press (`Throw`, `Answer`). Bot scenario `rafe_subweapon`. Only his own PC adds hit boxes; friends get effects and his state with extras type 18 (host-synced: yes).
  His body calls `OnWhip` every step of a lash (else the changed whip does nothing) and plays it at `WhipOf().speed`; `MoveOf` says which pose to show. Effects are plain shapes until they have pictures.
  He must never change anything for others: every call into `rafe_cards` from a shared hook does nothing unless its player is a Rafe (`tools/tests/rafe_guard_test.py` lists them all: a new call needs its line there).
  Offline test `tools/tests/rafe_cards_core_test.cpp`; bot scenarios `rafe_cards`, `rafe_cards_coop` (need a `HOD_RAFE=1` sandbox); bot action `rafe`.
- `rafe_menu.{h,cpp}` + `rafe_menu_core.h` — his cards on the game's own equipment page: B / Up / Side / Down + B show the four Arcana, RB the Suit in hand (A = next Suit). As with Sorin's skills the ids stand in his
  save slots only while one of the page's functions runs (`ShownCards`, beside every `ShownSlots` in `sorin_skills.cpp`). Name, text, MP, level bar (`sub_823E5050`) and icon (cells 112..118 of the subweapon sheet, stand-ins) are answered by
  hooks. The row under RB (slot 13, Soma's) shows his subweapon from slot 9; A opens the game's own list for that slot. An empty hand gets Hunter's Whip back (`OnMainLoopTick`). Offline test `tools/tests/rafe_menu_core_test.cpp`.
- `patchers/rafe_gear.py` + `rafe_text.h` — his stats, story, 3 whips and the +1 / +2 of the best (weapons 225..229, all with the Vampire Killer's pictures: keep them few and alike) and 5 clothes (armour 400..404), their drops: all numbers are proposals for Dennis. He also wears what Jonathan can wear (`rafe_can_use` = `rafe::CanUse`).
  **Nothing may change for the others:** after a change build once with `HOD_RAFE=0` and once with `1` and run `tools/check_new_character.py <without> <with> --id 13` (tables, equip masks, every chest roll); without him the build is byte-identical.
- Rafe's painted portrait: `tools/rafe_art/portrait.png` (Alex's painting, cut out by `cut_portrait.py <painting>`: the whip's tip is taken off the handle there), put into the four menu
  pictures (number 12) by `tools/build_rafe_menu.py` with the helpers of `build_sorin_menu.py`; Sorin's pictures must come out the same after a change to those.
- `rafe_movelist.{h,cpp}` + `rafe_movelist_core.h` — F6 > Character > Rafe's Cards and the words of his database pages (`moves:rafe`, `card:0..6`), built from `kPairs` / `kTune`; only finished pairs are listed. His three achievements
  (`kFullSpread`, `kFinalReading`, `kThirteenthCard`) count a pair as a skill of category `kRafePairs` and need only cards he starts with. Database, F6 tab and achievements show nothing of him where the install doesn't list him.
  He is never a rival (`rival.cpp`, `kWholeCast`). Offline test `tools/tests/rafe_movelist_core_test.cpp`.
- `player_moves.{h,cpp}` — engine calls for a player's own moves (only Rafe's use them so far; Sorin keeps his own copies in `sorin_moves.cpp`): MP, sounds, attack and element flags, a hit box of our own, moving a player up to a wall, the directions held.
- `randomizer.{h,cpp}` — v3.1 Loot Randomizer: one seeded permutation of items (host-synced `rando_mode`/`rando_seed`, wire v10 bytes
  [22..26]) applied to chest rolls (`sub_823AA6D8` return, after pity, hook in mod_tiers), enemy item drops (`sub_82242F18`, enemy+62360) and
  soul drops (`sub_82239560` r6). Classes come from `hrmod/rando_classes.tsv` (`patchers/randomizer.py`, which is the reference
  shuffle; the exe logs `[rando] self-test ... fingerprint` = build report `rando.fingerprint_seed1_balanced`).
  `tools/rando_spoiler.py --seed N [--chapter C]` prints a seed's map.
- `sorin_slot.cpp` + `patchers/sorin.py` - Sorin Valcrest, the mod's own 12th character (on since v3.2.2: `sorin.enabled`; `HOD_SORIN=0` builds without him): the
  patcher appends record 12 to `player_default.def` and generates his sprites, menu pictures and sword pictures from the owner's files;
  the hook loads Soma's module for him and gives his object a private method table (ID 12, own sprite path via a host function thunk).
  Bot scenario `sorin` (`--sorin host|all|none`, `--keep-save`; `HOD_BOT_WINDOW=1600x900` for bigger windows).
  His art is in `tools/sorin_art/`: `look.png` + `look.json` (every body picture; swap art here), `poses.py` (which picture each frame shows),
  `takes.png` + `takes.json` (finished pictures with sword and slash: his own moves 104-124 and 130-143 and the base animations listed in `poses.KATANA` with their ticks and hit boxes, and the sets idle, ready, run, jump, crouch, hurt, which replace the same sets of `look.png`), `rig.py` (sheath and blade on top), `motion.py` (timing, slash shapes), `portrait.png` (made by `cut_portrait.py <painting>`). 1 sprite pixel = 1 world unit. Every box after box 0 of a frame in `p_sorin.opd` is a real attack box: after
  changing a cut run `tools/check_sorin_boxes.py --opd <built sorin folder> --weapons <built wp folder>` (drawn slash vs hitbox, per tick).
- `tools/build_rafe_art.py` + `tools/rafe_art/` — the art of Rafe Harrow, the whip hunter (character 13): `pics.png` / `pics.json` (every body picture, PixelLab), `whip.png` / `whip.json` (his whip, tick by tick, five metals),
  `poses.py` (what he does in each of Jonathan's 83 animations, then his own 83..98: only append). Writes `p_rafe` and the whips `wpd2..d6` (steel, thorn, copper, blue, gold); timings and boxes come from the
  installed game, so never commit its output. While he runs, a swing is animation 83 instead of 34. Crouching, the game draws the whip 16 px lower. The whip's boxes are 3 px lower than Jonathan's, as his fist is.
  Offline test `tools/tests/rafe_art_test.py`; `--preview p.png` shows every animation.
- `custom_gear_gfx.cpp` — custom +1/+2 weapons (145+) load base-game weapon sprites/hitboxes. The game builds a held weapon's
  `.opd` path in `sub_8246CA28` from the record's graphic bytes (+80, 16 per-character slots x 4 bytes) and, for ids >142 in a DLC
  table, prefixes that DLC package's root (only Simon/Fuma ship sprites there). The hook on `sub_8246D800` reports the base table for
  ids >=145. Without it most custom weapons had no sprite or hitbox. Display only.
- `skill_levels.{h,cpp}` + `skill_levels_core.h` — levels 10..15 for everybody's skills (`Has`; Sorin's: `sorin_skills`): 10..12 need Hard+ unlocked, 13..15 Legend (this player's own
  unlocks, Free Play doesn't count). They replaced the +1 / +2 subweapons and spells. Without them: skills that don't hit (18 passive souls, Magnes, Xuan Wu) and Charlotte's Heal. The game heals the same at every level; Soul Steal's souls and Dark Metamorphosis's blood heal a sixth more per level from 10 on (`Heal`).
  The game's level lookup `sub_823CA6D8` still says 9 at most and its other counts stop at nine copies, so weapon growth and the collection share of souls / dark magic / spells don't change. By use (subweapons, glyphs, spirits, beasts):
  experience past 99,999 (where level 9 begins) is added by the mod into the save's own count (`sub_8245D008` hook in mod_tiers). By copies (souls, dark magic, spells): `sub_823C9800` allows 12 / 15 of them; the save has four bits, so never more than 15.
  Power gets the real level (`sub_82533878`, r6 = level - 1; many skills throw another skill's shot: while a cast makes its shots the request `sub_8244CA98` says which skill it is, later ones are mapped back in `kBorrowed`, Tetra Spirit's ghosts by `sub_82547228`), the equipment menu gets its own 14-part bar (`sub_823F48E8`) and item details
  the level (`sub_823E4AB0`). Host-synced: yes. The +1 / +2 skills of v3.2.6 to v3.2.8 (SWPN 20..25, LERN 26..37, SPRT 3..8)
  are taken out of saves, presets and the wishlist by `retired_skills_core.h` (once a frame, a few bytes to look at): the owner gets at least one copy of the normal skill, their levels are lost. Never reuse these ids.
  Offline test `tools/tests/skill_levels_core_test.cpp`; `retired_skills_core_test.cpp`; bot scenarios `skill_levels` (`--cast 1,2,6,7,8,9,11`), `skill_level_steps`, `skill_levels_coop` (old save, co-op damage, chests).
- `mastery_growth.cpp` + `mastery_growth_core.h` — skills missing from the game's weapon growth lists (Javelin, R. Boomerang, R. Fire Bomb, R. Axe,
  R. Dagger: the Vampire Killer tops out at 80; Shanoa's Magnes/Globus/Acerbatus/Luminatio, 25% in total; Charlotte's three R. spells: her book tops out at 68; Maria's Xuan Wu; Magnes and Xuan Wu
  never gain XP, so they count at the average level of the listed skills) also raise weapon attack, past the old maximum (hook on
  `sub_8245D178`). Each client computes its own player's attack. Offline test `tools/tests/mastery_growth_core_test.cpp`; bot scenario `mastery_growth`.
- `fly_xp.{h,cpp}` + `fly_xp_core.h` — Beelzebub's flies (enemy shots of dllshotPsBeelShot) give skill experience, once per cast (`sub_8244CA98`, hooked in
  weapon_special). The seven hit functions of shots only count enemies and bosses (object flags 0x4 / 0x40), so other projectiles still give none. Each client
  adds its own player's; not host-synced. Offline test `tools/tests/fly_xp_core_test.cpp`; bot scenario `fly_xp`.
- `dead_loot.{h,cpp}` — a dead or skeleton player keeps the item or gold of chests a teammate opens (always on, each client for its own player). Hook on
  `sub_82460F40`: the character module gets a copy of its method table whose "dead?" (+156) and "skeleton?" (+168) answer no, only until both are asked (`OnPastDeadCheck`, first thing in the
  `sub_823C8D50` hook). Not food (eaten on the spot), Water of Life, souls or enemy drops. Bot scenario `dead_loot`.
- `clean_spawn.{h,cpp}` — at a co-op spawn the game reads a state packet it never wrote (`sub_8247B9D0` -> `sub_824626F0`, fresh heap memory). If an old packet was still whole there, the player
  started with its action; 31 (dying) survives the set-up that refills the HP, so they were a skeleton before the stage began. The packet is emptied first. Each client for its own player; host-synced: no. Bot scenario `clean_spawn`.
- `miser_ring.cpp` + `miser_ring_core.h` — the Miser Ring +1 (guard 250) gains attack up to 20 million gold (+20), the plain ring keeps the
  game's 10 million (+10; +1 attack per million). Hooks `sub_8245DF78` (marks each +1 in the effect total; with two rings each keeps its own cap) and `sub_8245F188` (the bonus).
  Offline test `tools/tests/miser_ring_core_test.cpp`; bot scenario `miser_ring`.
- `tough_ring.cpp` + `tough_ring_core.h` — the Tough Ring +1 (guard 324, effect 23 value -40) shortens the stun after a hit: 0.2 s x (1 + total / 100), so the game's own +30 ring makes it longer.
  The game leaves out effect values of 0 or less (only 20, 21, 22, 27 and 30 count below 0); hook on `sub_8245E2B0` adds them for effect 23, down to -80 in total (at -100 the stun never ends).
  Offline test `tools/tests/tough_ring_core_test.cpp`.
- `sorin_gear.cpp` + `sorin_gear_core.h` — Sorin Valcrest (character 12): which items he can use (hook on `sub_823C98B0`, the
  game's only character-mask check) and the per-sword quickdraw traits. His swords (weapons 165..194; the +1 / +2 of the five legendary blades reuse their pictures), armour (guards 282..292),
  name/bio, stats and drops are in `patchers/sorin_gear.py`, on with `mod_config.json` → `sorin.enabled` (`HOD_SORIN=0` or `1` overrides it for a
  test build of both `build_mod.py` and `verify_mod.py`). Offline test `tools/tests/sorin_gear_core_test.cpp`.
  His Y hand (slot 1) is off in the equipment menu; `EmptyYHand` takes a sword out of it in the save and in saved loadouts (it would still add its stats).
  Each of his 30 swords has its own icon and its own blade in his hand, all our own drawings in `tools/sorin_art/sword_art.py`: icons are cells 141..170 of the
  icon sheet, drawn by the exe (`src/sorin_sword_icons.h`, made by that script: run it after a change), blades are the files `wpb0..be` (ids 165..179) and `wpc2..d0`
  (180..194; `graphic_byte`), made by `tools/build_sorin_swords.py`. A look (`OwnLook`, 0..16) is only the slash size and colours, the draw traits and the sounds, and
  +1 / +2 swords share it. `wpbf` / `wpd1` are the maces and plain swords he borrows (`MACE`, `STEEL`, `BorrowedPicture`). Offline test `tools/tests/sorin_sword_art_test.py`.
  Stars: 5 only for Valcrest Unbowed and Starless Meridian (and their +1 / +2); an upgrade never has fewer than its base.
  Ids 190..194 are his blunt (strike) weapons, look 15. He can hold the Yamato (240, look 16, its own picture for him `p_wpc1`, graphic byte 0xC1).
  He can also hold the one-handed swords, katanas and maces of Soma and Alucard (`kBorrowedSwords` / `BORROWED_SWORDS`, checked against the tables
  by `verify_mod`): in his hands the class reads as katana (`sub_8246C3E8`) and the record in memory gets one of his own sword pictures
  (`sub_8246E108`, `BorrowedLook`), so swing, timing and boxes are his. `sorin_slot.cpp` undoes the 20 px lift Soma's module gives weapons 16 / 135 (called from `yamato_wave.cpp`, the only wrapper of those three attack functions: never wrap a DLL function twice).
- `sorin_text.h` - Sorin without the Fuma DLC (his texts and swords live in that DLC's files): name and story from the exe (hook on `sub_825B3890`, whose r6 is
  text id >> 22, not the package number) and the base game's katana (gid 63) as his starting sword. Offline test `tools/tests/sorin_text_test.cpp`.
- `custom_gear_moves.cpp` + `custom_gear_core.h` — the game keys special attacks to a weapon's **id** (Nebula homes, RPG rocket,
  Mjollnjr/Gungner/Heaven's Sword/Valmanway slashes, knuckle pose, Shanoa's glyph shots), so a weapon with a new id loses them. The
  held-weapon object (`sub_8246C4B0`) is created with the base weapon's id; stats and damage still use the equipped item (shots ask
  by id: `sub_82533878` / `sub_824519C8` map it back). `kBaseWeapon` must match `base_id` in `gear.py` (verify_mod checks it).
  Offline test `tools/tests/custom_gear_core_test.cpp`; bot scenario `custom_gear` (stat totals of every custom item + each weapon
  against its base weapon). Each client works out its own hits; both need it to see the other's special attack.
- **Where 5-star gear drops**: on Hard+ / Legend only in the chests that give it on vanilla Hard; +1 / +2 gear follows the item it is made from
  (free if vanilla Hard has that item nowhere). `verify_mod` checks it (`misplaced_five_stars` in `tools/chest_model.py`). Lists: `drops.py` extras, `"drops"` in `gear.py`.
- `patchers/late_gear.py` (tables and text) — weapons after the ids kept for Sorin (165..239), from 240 (`YAMATO_ID` = `src/yamato_id.h`; attack packets hold the id in one byte, so 255 is the last; the Yamato: Muramasa +2 x1.1, Soma/Alucard only;
  specs in `gear.py` `LATE_WEAPONS`). Ids Sorin doesn't use are blank records so ids never move. It reads and writes no picture files.
  241..253 (Golden Axe +1 to Alucard Shield +1) keep the pictures of their base weapon and attack as it (`kLateBaseWeapon`). Armour after Sorin's 282..292: `LATE_GUARDS`, 293..345, +1
  of 3 and 4-star pieces (and of the 5-star Feather Boots and Healing Mail); `"max_tier": 1` keeps an item on Hard+ only (`wire_custom_gear_drops`, checked by verify_mod and `loot_tables_test.py`); `"res_scale"` multiplies the base item's resistances. `"chest_pool"` in a spec limits its drops to the chests that have the base item. New gear goes at the end of these two lists.
- `yamato_look_core.h` — the Yamato's pictures, made by `asset_patch.cpp` from the player's own files as the game reads them. Its record has a graphic byte of its own (0xC0): opens of
  `opd/weapon/wp/?_wpc0.*` / `ar/?_arswc0.*`, which don't exist, go to the Muramasa's files and are recoloured in the buffer. The game keeps files by the name it asked for,
  so a real Muramasa in the same room stays red. Menu icon: a 16x16 drawing in cell 140 of the icon sheet (number at byte 44 of the weapon record). Wave and blade colours: rows 200/201 of `c_com00.col`.
  Offline test `tools/tests/yamato_look_core_test.cpp`; `verify_mod` checks its numbers against the weapon records.
- `safe_file.h` — how the mod saves its settings files (temp file, then rename): use `Write` for any new `user_data/*.toml`, and add the file to
  `$ModSettingsFiles` (`update_mod.ps1` and its copy in `mod_workspace/updater/`) and `SETTINGS_FILES` (`installs.py`). Offline test `tools/tests/safe_file_test.cpp`.
- Extras packets without a session id (loot, chest press, revive, boss warp, Boss Rush state) are dropped while we are in no session: a search
  connects to other public rooms. Host commands also need `FromOurHost`.
- `special_items.cpp` — items in `kSpecial` (Yamato) get a pulsing blue outline on their name and their own star rating (6*, crimson in F6 > Collection > Loot only, `LootTabColor`; the item record stays at 5 because the randomizer's table holds it, and the loot packet stays at 1-5), display only: game menus (the font's own outline, switched on per text object), the pickup bubble (blue copies behind the text) and the mod's ImGui lists (`special_items::Name`). Followed by the name's text id, so descriptions and other names stay as they are in every language.
- `yamato_wave.cpp` — the Yamato (`kYamatoWeaponId`) throws the Muramasa's wave after its slash, light blue. The player DLLs ask for the wave by weapon id
  (6/7/10/141/142), so their three attack-start functions are wrapped (Soma, Alucard) and see 142 only while they run; the request, the
  packet to other players and the damage keep the Yamato's id. Colours: row 200 of `opd/common/c_com00.col` (`yamato_look_core.h`).
  For Sorin the wave of a borrowed Muramasa-type sword keeps its hit but draws no blades (they covered his own sword and slash); the Yamato's is still drawn.
- `weapon_special.cpp` — the Yamato's command special (table `kSpecials`): 6 hits 0.10 s apart instead of 3, light and dark blue blades, up to 4 in a row with the
  full motion each time, also in the air (the player hangs there while it is out). Other weapons keep the game's special.
- `sorin_sound.{h,cpp}` + `sorin_sound_core.h`, `sorin_voice_core.h` — everything Sorin is heard with, on every PC and for every Sorin, nothing sent for it: a touch per sword
  over the game's slash (`SlashOf`; files `mod_assets/sorin_*.wav`, made by `tools/gen_sorin_sounds.py`), skills, sheathing, the awakened form with its fire loop, the taunt's
  club loop (one bar = one dance of the ghost, 129 ticks; one loop however many Sorins taunt), and his voice. The voice: he runs on Soma's module, so the game asks for Soma's lines
  (`VX_SOM2_ATK1`); the hook on `sub_82591818` (every cue of the game starts there) plays the same line of the game's Alucard instead, lowered and calmed by `MakeVoice`.
  In a dual crush with him the game has both shout the name of the crush his is built on (`WAZA10`, Aura Blast): the partner's cue becomes their battle cry `ATK4` (`CrushCryFor`), he shouts at the last cut (`CrushShout`).
  A teammate's Sorin (sounds and voice, not the crush) also fades with the distance between the two players (`FriendDecibel`), because the game's own rule keeps everything loud when the map is zoomed out.
  `game_voice.{h,cpp}` reads those clips from the player's own `sound/VXJ_ALUCARD.xwb` (else `VX_ALUCARD.xwb`, else Soma's voice stays) at startup, in memory only: never
  write or commit them. Clips play in `weapon_sound` (`KeepLoop` for loops). Offline test `tools/tests/sorin_voice_core_test.cpp`; test builds log `[test] sorin voice|slash|sound|club`.
  The game's own swing sound stays under every slash: it is the halfword at +46 of the weapon record, and for katanas that is cue 63,
  which the logs show as `SE_EN_HARPIE_4WAY` (swords: 29, `SE_PL_ATK_SWORD`). Players are stepped on several threads: `g_mutex` guards the list.
- `weapon_sound.cpp` — own sound for that special: `data/hrmod/yamato_special.mp3`, copied by `build_mod.py --build` from `mod_workspace/local_assets/yamato_special.mp3`.
  Third-party audio, optional and never committed (gitignored). Without it the build prints a warning and the special plays the game's own opening and sword sounds.
- 6-star drop chime (`card_sound::PlaySixStar`): plays when a 6-star item (`special_items`) drops for the local player (`OnLocalItemObtained`) or a teammate (their loot
  packet). `mod_assets/six_star_drop.wav`, our own, made by `tools/gen_six_star_drop.py` (numpy). Goes before the card and level-up jingles; toggle `six_star_chime`, F6 > HUD.
- `sell_panel_core.h` — where the Sell Extras box goes on the preparation screens (free paper of the book, never the players' cards; places in the game's 1280 x 720 menu units) and how much of its list
  fits there. A box the player moved stays put and shows everything. Offline test `tools/tests/sell_panel_core_test.cpp`; bot scenario `sell_extras`.
- `ui_layout.{h,cpp}` — movable/resizable overlays (F6 > HUD > Unlock layout): every mod overlay opens its window with
  `ui_layout::Begin(id, default_pos, pivot, flags)` instead of SetNextWindowPos + Begin (ids listed in `kOverlays`); drag to
  move, wheel to resize, placeholders for overlays not on screen, Lock in saves `user_data/mod_ui_layout.toml`. Local only.
  Every overlay is kept fully on screen (`ui_layout_core.h` ClampAxis, from its last drawn size; offline test `tools/tests/ui_layout_core_test.cpp`).
- `osk.{h,cpp}` + `osk_core.h` — controller on-screen keyboard for every Dear ImGui text box (F6 boxes, the SDK's XamShowKeyboardUI name box). While a box is
  edited, the invisible `OnScreenKeyboardDialog` (created right after `GameDialogNavDialog`, before any window with a box) owns every gamepad key (`SetKeyOwner`,
  LockUntilRelease, claimed each frame), so Dear ImGui's A (confirm) and B (revert) never reach the box; it reads the raw key state, draws on the foreground list and types
  with `io.AddInputCharacter` / Backspace / arrows / Enter; B = `ClearActiveID` a frame later (keeps the text). A or Y starts editing a box: Dear ImGui's own rule is Y only, so two context hooks
  (after NewFrame, before EndFrame) show a pad A that activates the selected widget as a keyboard press for that one frame (`EditOnA`); only InputText reacts.
  Toggle `onscreen_keyboard` (F6 > Settings > Controls > Controller), local only. Offline test `tools/tests/osk_core_test.cpp`; against the SDK's real Dear ImGui:
  `tools/imgui_checks/run_osk_harness.py` (needs the SDK clone). No bot can test it (bots drive the game's XInput, not the SDK's UI pad): a look with a real pad.
- `ui_pad.{h,cpp}` + `ui_pad_core.h` — how the mod's pages read the controller; replaces the SDK's own source (`SetGamepadSource`, set in `rex_app.cpp`). The SDK's way could freeze the whole
  game for good while a page that takes the mouse is open: a repaint forced by another program (window picture, overlay) is delivered inside SDL's search for controllers, the page then waits for the
  input driver's lock, and the game's rumble call (60 a second) holds that lock and waits for SDL's. So a paint inside a sent message (`InSendMessageEx`) gets the last reading and takes no lock.
  Never ask `InputSystem` for anything from code that draws a page. Offline test `tools/tests/ui_pad_core_test.cpp`; bot scenario `ui_pad` (needs a connected controller, freezes in under a second without the fix).
- `skin_fx.h` — palette skins (F6 > Color Palettes > Skins dropdown, presets in `mod_extras.cpp` `kSkinPresets`): exact 15-colour palettes that sync like
  any palette; a skin can also retouch a character's sprite sheets (`.CSR`: 560-byte header + 128x128 4bpp) as the game reads them
  (`OnPlayerCsrRead`, from the user's own files, nothing shipped), for every client whose party has that skin. Python reference/preview:
  `tools/skin_sheet_fx.py` (same hashes as `tools/tests/skin_fx_test.cpp`); sheet export/import: `tools/skin_tool.py`.
  The game reads every player `.COL` once at boot (before any lobby), so `OnPlayerColRead` remembers each copy (`live_col`) and
  `RefreshLiveColPalettesLocked` rewrites them in place when a peer's or the local palette changes (guarded by a hash of the file).
  Online the game never lets two players of one character wear the same outfit: in a stage the worn one is player +88
  (`party_scale::WornBy`), not the save's, and custom colours follow it (test: `palette_sync --pal-same`).
  A `.COL` holds 256 palettes (0..7 = the 8 outfit colours; 240..247 repeat them). The game turns each `.COL` once into a
  4096-texel A8R8G8B8 texture (`sub_823CBD10`, entry conversion `sub_823CBC30`) and draws from that, so after a rewrite the
  mod converts the file again and re-fills the texture with `sub_826163F0(handle,1,1,{16384,16384,buf})` (handle captured
  from `sub_82615BE8` inside `sub_823CBD10`). `sub_82616180` releases a handle reference: never call it on its own.
  Players can also save their own palettes under a name (Skin list, `user_data/mod_saved_palettes.toml`, local only; the colours sync like any palette).
  The previews draw the standing figure of each character's first sprite sheet (`sprite_preview_core.h`, offline test `tools/tests/sprite_preview_core_test.cpp`):
  Alucard, Shanoa, Maria, Simon, Fuma and Sorin are put together from their standing animation instead (`BuildStanding`, files in `kStandingSources`), because one sheet doesn't hold their figure cleanly (Sorin: his sheath put the box's middle off his feet); the others:
  standing-sized figures for the game's characters. Without Sorin's `.opd`, his figure is the one at the top left, where `build_sorin_art.py` always packs his standing picture.
- `level_up.{h,cpp}` — LEVEL UP pop-up + jingle for use-levelled items. Jingle order: the player's own `user_data/hrmod/level_up.*`,
  then the bundled "What!?" clip `game/assets/data/hrmod/level_up_what.mp3` (toggle `level_up_what`, F6 > HUD), else the game's
  `SE_SYS_LEVELUP`. The clip is Konami audio: never committed; the owner keeps it in `mod_workspace/local_assets/` (gitignored)
  and `build_mod.py --build` copies it into the hrmod assets the release package ships.
- `framerate_fixes.cpp` + `frame_step_core.h` — logic that adds a fixed step every frame instead of time (fast above 60 FPS): mid-asm hooks
  in `harmonyrecomp_config_tu2.toml` that scale the step above 60 FPS (Amalaric Sniper upstream; Ectoplasm, Frozen Shade; which hook fits
  what: `docs/research/fps_enemy_logic.md`). Toml changes need `scripts/build.py` (codegen). Offline test `tools/tests/frame_step_core_test.cpp`.
  Finding the field: bot scenario `fps_probe` (`src/fps_probe.cpp`, test bed) + `tools/fps_probe.py where|report|motion`.
- `jukebox.{h,cpp}` — BGM switching + custom music (miniaudio/stb_vorbis), P2P sync/streaming. Port **47659**.
- `jukebox_view.{h,cpp}` + `jukebox_view_core.h` — how the small music player and F6 > Jukebox look: Brass (default), Parchment, Modern (`player_look` in `jukebox.toml`, local). Dear ImGui only:
  `jukebox.cpp` describes what plays (`DescribeTabLocked`) and does what was pressed (`DoTabPressLocked`). Letters and paper come from the player's own game files (Modern: Windows' Segoe UI), baked at the exact size
  shown; a name with other letters falls back to the overlay's font. The small player shows song and time, and opens for the mouse, its keys, F6 and the layout editor (`ShowsAll`). A new look = a line in `Look`, `kLookNames`, `kColours`
  and `Kit::Back`. Pictures and button presses without the game: `tools/imgui_checks/run_jukebox_view.py`. Offline test `tools/tests/jukebox_view_core_test.cpp`.
- Modified upstream files: `graphics_menu.*` (F6 tabs), `harmonyrecomp_app.h` (hooks/hotkeys/build tag), `netplay/{lobby,netplay,sessions}.*`,
  `notice.cpp`, `saves.cpp`, `CMakeLists.txt`, `scripts/build.py` (pre-applied TU in `assets/default.xexp`).
- Netplay build tag `2.04-ExMod<ver>` must change whenever host-synced behavior changes so mismatched builds can't join.
- Hooks are written against recompiled function names (`sub_82xxxxxx`) in `generated/default/*.cpp`. Use `ppcgrep.py`.

## Testing: only what the change needs (JollyOscar, 2026-12-23)
Every session, both sides. Think first, test once, stop.
1. **Ask what could break, then plan.** `python mod_workspace\tools\test_plan.py` reads your diff and prints the cheapest checks that
   prove it (`--run-offline` runs the offline ones; works in the cloud too). It can say "nothing to test": believe it. A file under
   THINK has no rule: decide, then add one. Say in the PR what each run is meant to prove.
   GitHub runs every offline test on each pull request (`.github/workflows/offline-tests.yml`, the same as
   `python mod_workspace/tools/ci_offline.py` locally) and puts the test plan on the run's summary page. A new
   `tools/tests/*test*.py` or `*test*.cpp` is picked up by its name; one that needs game files goes in `ci_offline.py`'s
   `NEEDS_GAME_FILES` (compiled, not run). Green CI proves the offline part only: bots, builds and play stay on the PC.
   Without the build zip (a cloud session): `python mod_workspace/tools/cloud_typecheck.py [file.cpp ...]` type-checks every C++ file
   against the pinned SDK with build.py's SDK patches (clang -fsyntax-only, a stand-in for the generated header). It catches wrong
   names, types and calls before the PC build; it links nothing and can't see a wrong function address.
2. **Collect first.** Finish every change of the round, build once, then test all of them on that build. Never test a build you are about to change.
3. **Share the run.** Solo scenarios at the same time in rooms of their own; scenarios with compatible settings in one session:
   `bot_test.py run party_scale,mvp_card,stage_flow` (boots, opens the room and passes the menus once).
4. **Cheat your way there.** Never play up to the thing you test. `launch` a chapter, `warp` / `warp_boss` / `warp_enemy`, `god`, `boss_hp_set`,
   `kill_boss`, `give`, `set_char` / `set_equip` / `set_mastery` / `set_gold`, `clear_chapter`, `tier`, `boss_rush ... wave`. No cheat for it yet?
   Add one to `testbot.cpp` instead of a longer script. Use the narrowest options (`--cast`, `--weapons`, `--chapters`).
5. **Stop when it's proven.** The planned lines passed = done, no extra round "to be sure". `bot_test.py` skips a check that already passed on
   the same exe + data. Repeats are only for something random, and then say how many and why before the first one.
6. **After a failure** read the log first (`check` re-reads it without a run), fix, then run the plan again: only what failed or what the fix touched.
7. **Silent.** Tests are never heard (JollyOscar: "mute all tests"): `bot_test.py` and `smoke_test.ps1` start the game muted without touching any
   volume. To judge a sound use `--sound record` (silent, writes `<bot folder>/sound.wav`). Don't open the sandbox to test; use `bot_test.py menu`.
8. A new thing to test = back to step 1, not the last command again.

## Build & test
```powershell
powershell -File mod_workspace\tools\re\build_exe.ps1          # incremental exe build (≈20 s)
python mod_workspace\build_mod.py --build --exe                 # data + compiled exe -> SANDBOX (default target)
python mod_workspace\tools\verify_mod.py --target sandbox
powershell -File mod_workspace\tools\re\smoke_test.ps1 -Seconds 12   # throwaway launch, greps [mod]/[extras]/errors
launch_sandbox.bat                                              # real play-test, sandbox saves/settings
installs.bat status --verify                                    # both installs, hashes, updater pin
publish_update.bat                                              # ship: only works for a launched sandbox build
```
The data build is deterministic: the same source + `mod_config.json` always reproduces the same sync hash
(v3.0.9 = `FBE90EE112A7`). `hrmod/mod_version.txt` changes every release so updaters always fetch the data patch,
which carries the newest `update_mod.ps1`. The build also writes `hrmod/patch_notes.txt` from the changelog; the F9 card shows
the notes tagged `(v<current version>)`, so tag every changelog entry.
A smoke test only proves startup. In-game behavior needs real play (computer-use screenshots of the running game, or the user).
Logs: `<install>/game/logs/harmonyrecomp_NNN.log` (line 4 shows which `User data:` root is in use).
Several prepared PRs waiting for the PC (builds, game-code reads, bots, looks)? Finish them in one session: `docs/pc_test_session.md`.

### Automated co-op test bed (bots)
```powershell
python mod_workspace\tools\bot_test.py list                       # scenarios
python mod_workspace\tools\test_plan.py                             # first: which of these does my change need?
python mod_workspace\tools\bot_test.py run chest_dupe             # 2 bots, PASS/FAIL report, exit code 0/1
python mod_workspace\tools\bot_test.py run party_scale,mvp_card    # several checks in one session
python mod_workspace\tools\bot_test.py run boss_chest --boss-offset 1500   # boss chest dupe + held stage clear
python mod_workspace\tools\bot_test.py run stage_flow --bots 3   # F5 mid-stage restart + return to lobby with the party
python mod_workspace\tools\bot_test.py run hard_plus --tier 2   # host-only tier pick; every bot loads the tier's stage file
python mod_workspace\tools\bot_test.py run boss_rush --rush-tier 1
python mod_workspace\tools\bot_test.py run endless --room endless   # Ch1 from wave 8: boss HP on the 1.1x curve, wave 9 on Hard (loot step), scoreboard
python mod_workspace\tools\bot_test.py run endless_over --room endless   # end of a Legend run in co-op: ENDLESS OVER HUD + scoreboard card gone after 10 s, host's Expansion tier back to its pre-run value
python mod_workspace\tools\bot_test.py run chest_colours --difficulty legend   # blue = Water of Life, brown = its vanilla list
python mod_workspace\tools\bot_test.py run results_card   # God Mode off: hits, guest deaths, boss kill; MVP card + run_stats.tsv carry the party
python mod_workspace\tools\bot_test.py run palette_sync   # guest wears a green Soma palette: host rewrites its .COL copy + re-fills the palette texture (--pal-slot N, --pal-scan)
python mod_workspace\tools\bot_test.py run chest_dupe --delay-ms 120   # +120 ms one-way on every packet
python mod_workspace\tools\bot_test.py menu --keep-open           # one bot to the main menu (menu calibration)
python mod_workspace\tools\bot_test.py stop | clean
python mod_workspace\tools\bot_test.py run stage_flow --room b   # parallel room: bots-b/, own server + lobby ports (auto)
```
- **Parallel rooms**: each `--room NAME` gets its own `bots-NAME/` folder, private server and lobby ports (first free block
  from 47770, or `--server-port` / `--lobby-port-base`), sync barriers, logs and `running.json`, so several threads can run
  scenarios at once (also pass `--room` to `check`, `stop`, `clean`, `menu`). No `--room` = classic `bots/`, 47670, 47700+.
  The sideband ports 47659/47661/47662/47663 are virtual ports inside each room's server tunnel (no OS socket), and the game
  socket falls back to a free port in test mode, so rooms never collide on them. The tool refuses only while the stable
  game or the same room's bots run; sandbox play and other rooms are allowed (CPU is shared).
- **Sessions and speed**: `run a,b,c` goes back to the lobby (solo: main menu) between scenarios, cuts the log into one report each and
  refuses names whose settings contradict. Passed checks are kept in `%TEMP%\hod_bot_rooms\passed.json` (`--again` repeats). The menu script
  waits for what the game does instead of fixed times; bots lost in the menus start over once with the old slow one (`--safe-menus`).
  Offline test of all this: `tools/tests/test_plan_test.py`.
- **Load cap / queue**: every run registers in `%TEMP%\hod_bot_rooms\` (all worktrees share it) and waits until its bots
  fit next to the bot games already running (`--max-instances`, default 4, env `HOD_BOT_MAX_INSTANCES`; a run alone always
  starts). 6 instances at once made timed menu/launch steps miss. With other bots running, button gaps, polls and timeouts
  are stretched x1.5 (`--slow`). Test builds bind every socket to 127.0.0.1 (no Windows Firewall/UAC prompt per new bot
  folder) and give the host lobby auto-relaunch 45 s instead of 15 s.
- Bots are copies of the **sandbox** in `bots/<name>/` (gitignored; game data read from `sandbox/game/assets`, DLC hard-linked,
  user_data copied fresh each run). The exe must contain the test driver: default is the sandbox exe, `--exe` picks another
  (e.g. `mod_workspace\recomp_build\pkg\src\out\build\win-amd64-release\harmonyrecomp.exe`).
- A private copy of the online server (`server/hrnp_server.py`, unchanged, wrapped in `bot_test.py _serve`) runs on
  127.0.0.1:47670, so rooms, search and the sideband ports 47659/47661/47662/47663 work exactly as online. Each bot gets its own
  `netplay_name`, lobby port (47700+2i) and a free game port (`gamesock.cpp` falls back when 49000 is taken, test mode only).
- Scripts are TOML `[[step]]` lists generated per bot; actions are listed in the `bot_test.py` docstring (press/hold buttons,
  `press_until` / `wait_for` a state, `sync` barriers between bots, `warp`, `warp_boss`, `launch` a chapter, `boss_rush`).
  Each bot logs `[test]` lines; the runner parses `[test]`, `[mod] Blue chest opened`, `[stage_flow] Stage started` and writes
  `bots/report_<scenario>.txt`.
- **Balance**: `bot_test.py run balance --room balance --cast 1-11 --gear end` plays each character solo and logs every attack it makes
  (`balance_probe.cpp`, test builds only: damage, swing speed, reach, MP); `--weapons auto` measures the best weapon of every class,
  `--weapons "12:170" --gear end` also runs Sorin's skill loops (`sorin_loops`), and with `--vs-boss` the same loops on a boss held still.
  `--probe-chapter 7 --vs-boss` checks real boss hits. `tools/balance_model.py --timing <room>/balance_timing.json [--draft FILE]`
  scores the cast (and a new character) per tier from your own tables. Its output is derived from game data: never commit it.
  Faster way: `run lab --room lab --cast 1-12 --gear end` plays every weapon and skill of a character once in a single stage, on a boss that never dies
  (`--live` = the boss moves, to see how many hits connect), and writes `lab.json`. `tools/balance_lab.py --root . --timing <lab.json> [more files]`
  combines those moves into whole boss fights per tier for perfect, average and careless play; it reads Sorin's numbers from the C++ headers, and
  `--set draw_power=1.2` / `--atk 174=70` try a change without a build. Martial arts, dive kicks, dual crushes and crits are not in it.
- **Custom gear**: `bot_test.py run custom_gear --room gear --cast 1,2,6` (add `--weapons 146,155` for a few; ids above 255 are armour, stats only): logs the game's own stat
  totals for each custom item (`gear_stats`), then plays each custom weapon and its base weapon: same hitboxes, more damage, boss hits.
  `--cast 12` does the same for Sorin's items (needs a `HOD_SORIN=1` sandbox, ~40 min). `run custom_gear_coop` = two players take turns
  attacking; the probe's `peers` mode checks the friend's game plays the same special attack with the same hitboxes.
- Safety: refuses to start while the stable game or the same room's bots run (other rooms/sandbox allowed), launches windows with
  SW_SHOWNOACTIVATE, never sends input to other windows, stops only its own pids. Friends' builds never set the env vars, the
  build tag is unchanged and nothing host-synced changes.
- Limits: everything runs on one PC over loopback, so real internet latency, loss and NAT traversal are **not** tested;
  `--delay-ms` forces relay and adds a fixed one-way delay (±15 ms timer granularity). Menu navigation from the title to the
  online room is a button script (`BOOT`/`MENU_HOST`/`MENU_GUEST` in `bot_test.py`); recalibrate it with `menu --keep-open`
  and screenshots if it stops reaching the lobby. Bots play the sandbox profile's last character.
- Verified end to end (2026-12-19, v3.0.10 code): `chest_dupe` PASS at 0 ms and `--delay-ms 150` (3 blue + 1 purple Ch1
  chest: opener counts, extra drops, items each bot's own player really receives via `[test] chest item`, loot feed
  packets); `boss_chest` PASS at 0 ms, `--delay-ms 150` and a late guest (`--boss-offset 1500`: 1 opener, guest still
  gets the base drop), with the result logged before `[stage_flow] Stage ended: boss clear` on both bots (the v3.0.9
  bug); `stage_flow` PASS (mid-stage restart, then return to lobby: every bot follows, room stays intact);
  chest_dupe / boss_chest / stage_flow also PASS with `--bots 3`; `hard_plus` PASS for Hard+ and Legend (only the host picks the tier, every bot
  loads `_set_hardplus.dat` and rolls the purple chest from it). **In co-op the game turns every blue chest into a Water of
  Life chest** (see docs/HOD_MECHANICS_AND_TECH.md), so Hard+/Legend blue tables only apply solo; `boss_rush` PASS (guest loads the host's chapter and difficulty). The boss chest drops to the floor after it
  appears (Ch1: y 1744 -> 1968), so the scenario uses `warp_boss_chest` (live position). Ch1 Normal blue chests all give Water of Life
  (a stage item, not inventory), so inventory and loot-feed checks need another chest colour.
  `chest_colours` PASS on Normal and Legend (2026-12-19): every reachable Ch1 blue chest gives Water of Life; brown chests
  roll only their own vanilla list (25% stage-file gold + a character pool of foods and starter armour; the test build
  logs each roll's full list as `[test] chest roll entries`). Bots all play one character, so per-character loot
  coverage is checked from the data, not by bots.

## Status (as of 2026-12-25, v3.2.11)
- Live release **v3.2.11** (sync hash `F3897A9A3D9A`, 2026-12-25). Per-release details are in `PATCH_NOTES.md` and
  `mod_config.json` → `changelog` (also the in-game F9 notes). GitHub (open PRs, releases) is the source of truth; this is a summary.
- Still true from v3.0.10: character stats vanilla; Normal and Hard byte-identical to vanilla (verify_mod checks it); Hard+/Legend
  2x/4x HP, 1.5x/2.25x ATK, 1.15x/1.3x enemy speed (`enemy_speed.cpp`, a port of the actor update loop `sub_825BEF78`), and since
  v3.0.11 no vanilla drop is rarer on Hard+/Legend than on Hard (verify_mod enforces it).
- Sorin Valcrest, the mod's own 12th playable character, shipped in v3.2.2. His balance waits on recorded play (issue #141,
  Dennis decides the numbers).
- **Bot test bed** (merged into main 2026-12-19 from `test/coop-integration`; installs in untracked `bots/`):
  3 local instances in a real co-op lobby, driven by `mod_workspace/tools/bot_test.py` + `testbot.cpp` actions (warp, press, kill_boss, probe, scan...).
  Verified with it on v3.0.10 (later scenarios are listed under Build & test): chest dupe for every colour incl. boss, names of who missed, boss-down revive, Hard+ redirect for guests, Ch2 lever.
  Not verified: enemy speed by eye, custom gear damage math, XP rates, return-to-lobby with squad. No human co-op session since v3.0.4 (as last recorded here on 2026-12-18).
- Past bugs friends hit (fixed in 2.x, regressions possible): Charlotte dive kick not damaging / crashing / removing everyone's
  double jump, broken enemy animations, jukebox crash when a friend adds custom music, freeze opening the music folder,
  UI stretching on "Loading" at press-start.
- Built since the v3 ballot: rare drop pity protection (v3.1.0), boss HP bar (v3.0.12), MVP card (v3.0.13) and stage results
  (v3.1.0), map pings (v3.1.0), Loot Randomizer with a host seed (v3.1.0), Endless mode with escalating waves (v3.1.0; from the picked difficulty since v3.2.0),
  party-size boss HP (`party_scale`, v3.2.1).
- Backlog ideas not yet built (from the v3 ballot): party DPS meter, shared heals + friendly fire, solo dual crushes,
  turbo/challenge mutators, Ch7 trap-switch helper. A JP voices toggle that stays is in PR #148 (`voice_language`).
- Engine known issues (`mod_workspace/recomp_build/pkg/src/README.md`, "Known issues"): text input in system dialogs needs a
  keyboard (on-screen keyboard in PR #156); non-16:9 aspect ratios are experimental (PR #155); above 60 FPS some enemies still act too fast (Ectoplasm, Frozen Shade projectiles; fix in progress, PR #151).
- Out of scope (engine walls): split-screen. New characters are possible (Sorin). New castle maps are possible, not built:
  `docs/research/new_maps.md`.

## Owner notes (JollyOscar)
- The user's friends play online co-op (host-synced settings); online correctness matters most.
- Cut a release with `publish_update.bat` when friends should get what is on `main`; bump version + changelog every release
  (patch notes appear in-game).
