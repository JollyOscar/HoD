# Castlevania: Harmony of Despair — 4-Tier Expansion Mod

Cloud auto-update feed & release host for the HarmonyRecomp v0.6.0 Unified 4-Tier Expansion Mod (**Normal → Hard → Hard+ → Legend**).

- **Patch notes (every release, newest first):** [PATCH_NOTES.md](PATCH_NOTES.md)
- **Latest release + sync hash:** [Releases](https://github.com/JollyOscar/HoD/releases/latest)
- **One-Time Friend Installer:** [Download HoD_ModPack.zip](https://github.com/JollyOscar/HoD/releases/latest/download/HoD_ModPack.zip)
- **Auto-Updater Feed URL:** `https://github.com/JollyOscar/HoD/releases/latest/download`

### First-Time Friend Install
1. Copy your working HarmonyRecomp v0.6.0 folder into a separate modded folder (keep vanilla untouched!).
2. Download and extract **`HoD_ModPack.zip`** from the latest release and run **`install_mod.bat`**.
3. Always launch via **`launch_modded.bat`** — future updates automatically delta-download before the game starts!

---

## Source code (for contributors)
This repo now holds the full mod source. **No game code or data is included**: you need your own copy of the game.

- `mod_workspace/recomp_build/pkg/src/` — modded [HarmonyRecomp](https://github.com/Wrexxial/HarmonyRecomp) (based on tag `v0.6.0`, BSD-3). Mod systems: `src/mod_tiers.*`, `src/mod_extras.*`, `src/stage_flow.*`, `src/jukebox.*`.
- `mod_workspace/` — Python data patchers (`patchers/`), build/package (`build_mod.py`), release publisher, and tools (`tools/`, `tools/re/`).
- Root scripts — `launch_modded.bat`, `update_mod.ps1` (auto-updater), `sync_save_from_vanilla.bat`.

See `CLAUDE.md` for the build/test workflow and `MODDING_CONTEXT.md` for the reverse-engineered file formats.

### Contributing
- Everyone (owner included) works on a branch (`<name>/<feature>`) and opens a pull request; `main` is protected. Full workflow: `CLAUDE.md` → "Workflow".
- Test only in the sandbox (`launch_sandbox.bat`). Only the owner runs `publish_update.bat` and edits version/changelog/build tag.
- A clone has no game data. You need your own copy of the game, a pristine `vanilla_backup/`, and the local build toolchain
  (`mod_workspace/recomp_build/{toolchain,msvc}` + `pkg/{sdk,python}`, ask the owner for `HoD_build_toolchain.zip`) to build the exe. Never commit any of it.

### Safe testing: sandbox & restore points
- `launch_modded.bat` = **stable** (what you play with friends; auto-updates from the latest release).
- `launch_sandbox.bat` = **sandbox**: a separate copy with its own saves for test builds; never auto-updates.
- `installs.bat list` / `installs.bat restore <name-or-tag>`: roll stable (or the sandbox) back to any restore point.
  Every publish makes one, and `installs.bat fetch v2.9.1` turns any old GitHub release into one.
- `publish_update.bat` only ships a build that's installed in the sandbox and has been launched there.
- `publish_update.bat --rollback v2.9.1`: emergency rollback for friends (their updater moves back on next launch).
