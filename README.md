# Castlevania: Harmony of Despair — 4-Tier Expansion Mod

Cloud auto-update feed & release host for the HarmonyRecomp v0.6.0 Unified 4-Tier Expansion Mod (**Normal → Hard → Hard+ → Legend**).

- **Latest Version:** `v3.0.0`
- **Co-op Sync Hash:** `974EB7ECC122`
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
