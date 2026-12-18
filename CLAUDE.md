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
  all host-synced QoL sliders (`ModSettings`), lobby property `'TIER'` wire payload (v7), Expansion tab, tier HUD, patch-notes card (F9).
- `mod_extras.{h,cpp}` — v3: Loot viewer + loot feed, Loadout presets, Color palettes (.COL patch in `NtReadFile`), Skeleton revive,
  Boss Rush / boss warp (F3). P2P sideband UDP port **47662**.
- `stage_flow.{h,cpp}` — mid-stage restart, return to lobby, post-boss quick farm (F5). Port **47661**.
- `jukebox.{h,cpp}` — BGM switching + custom music (miniaudio/stb_vorbis), P2P sync/streaming. Port **47659**.
- Modified upstream files: `graphics_menu.*` (F6 tabs), `harmonyrecomp_app.h` (hooks/hotkeys/build tag), `netplay/{lobby,netplay,sessions}.*`,
  `notice.cpp`, `saves.cpp`, `CMakeLists.txt`, `scripts/build.py` (pre-applied TU in `assets/default.xexp`).
- Netplay build tag `2.04-ExMod<ver>` must change whenever host-synced behavior changes so mismatched builds can't join.
- Hooks are written against recompiled function names (`sub_82xxxxxx`) in `generated/default/*.cpp`. Use `ppcgrep.py`.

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
(v3.0.8 = `E77829B97384`). `hrmod/mod_version.txt` changes every release so updaters always fetch the data patch,
which carries the newest `update_mod.ps1`.
A smoke test only proves startup. In-game behavior needs real play (computer-use screenshots of the running game, or the user).
Logs: `<install>/game/logs/harmonyrecomp_NNN.log` (line 4 shows which `User data:` root is in use).

## Status (as of 2026-12-17)
- Live release **v3.0.8** (pack hash `E77829B97384`; chest texts name the real open button RT/R2, before that v3.0.7: uniHoD-style chest dupe: everyone who presses open within window + 0.4 s ping counts and the whole party gets one drop per in-time presser, blue chests shared in Classic/Generous; F1 cycles the loot feed player; lobby Party Loot panel; before that v3.0.6: Boss warps inside every boss room (checked with tools/stage_map.py) + post-warp check, guests apply the host's Boss Rush chapter/Hard, capped auto-ready, Loot History + all pulls shared; before that v3.0.5: host-synced Free Play (TIER wire v8), Charlotte back to vanilla damage/Heal, lower soul rates, 0.5/1 s chest windows; .COL colors are B,G,R (palette fix); palette editor follows the outfit in your save + Part row; before that v3.0.1 installer/DLC repair + missing-DLC-package recovery + reworked Color Palettes with live sprite preview, extras wire v2). v3 features were built from static analysis and passed only 9-second
  launch smoke tests; the last real play session in the logs is v2.7.0. **Treat all v3 features as untested in-game.**
- Past bugs friends hit (fixed in 2.x, regressions possible): Charlotte dive kick not damaging / crashing / removing everyone's
  double jump, broken enemy animations, jukebox crash when a friend adds custom music, freeze opening the music folder,
  UI stretching on "Loading" at press-start.
- Backlog ideas not yet built (from the v3 ballot): bad-luck pity protection, boss HP bar / party DPS / MVP screen,
  shared heals + friendly fire, solo dual crushes / party boss scaling, map pings, endless escalation mode,
  host-seeded randomizer, turbo/challenge mutators, JP voices toggle, Ch7 trap-switch helper.
- Out of scope (engine walls): new characters, new castle maps, split-screen.

## Working agreements with the user
- Push every completed batch of changes to `origin main`; cut a release with `publish_update.bat` when friends should get it.
- The user's friends play online co-op (host-synced settings); online correctness matters most.
- Bump `mod_config.json` version + changelog for every release; patch notes appear in-game.
