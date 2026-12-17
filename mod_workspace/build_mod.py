#!/usr/bin/env python3
"""
Unified 4-Tier Build & P2P Package Orchestrator for Castlevania: Harmony of Despair
(HarmonyRecomp v0.6.0 Custom Expansion Mod).

Builds ALL FOUR difficulty tiers side-by-side in a SINGLE unified game build:
  - Normal  (*_set.dat)          : Vanilla Normal stats + boosted leveling drops/souls
  - Hard    (*_set_hard.dat)     : Vanilla Hard stats + Moderate QOL + Tier 1 (+1 starter) gear
  - Hard+   (*_set_hardplus.dat) : 1.6x-1.9x Hard HP, ~1.35x ATK + Tier 2 (+1 endgame/Shanoa) gear
  - Legend  (*_set_legend.dat)   : 2.65x-3.4x Hard HP, ~1.8x ATK + 124 elite remixes + Tier 3 (+2) gear

The modded harmonyrecomp.exe intercepts Hard stage loads live based on your active F6 > Expansion
tier (or host's live P2P tier in co-op) and tracks natural unlocks:
  Normal Ch6 -> Hard (native) -> Hard Ch6 -> Hard+ -> Hard+ Ch6/Ch11 -> Legend

Golden Safety Rules:
  - NEVER mutates vanilla_backup/, E:\\Games\\HoD, or OneDrive\\Documents\\harmonyrecomp.
  - Always reads pristine inputs from vanilla_backup/ (idempotent builds; zero double-patching).
  - Writes patched base files into <target>/game/assets/data/
  - Writes patched DLC files into <target>/user_data/0000000000000000/58410A7A/00000002/

Targets (see hod_paths.py):
  - sandbox (default): sandbox/game + sandbox/user_data. Every test build goes here.
  - stable: game/ + user_data/ (what you play with friends). Only publish_release.py writes it
    (it passes --target stable --allow-stable).

Usage:
  python mod_workspace/build_mod.py --build --exe            # data + freshly compiled exe -> sandbox
  python mod_workspace/build_mod.py --reset                  # sandbox back to vanilla data
  python mod_workspace/build_mod.py --target stable --allow-stable --build --exe --package
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import sys
import zipfile
from datetime import datetime, timezone
from pathlib import Path
from typing import Dict, List, Tuple

MOD_ROOT = Path(__file__).resolve().parent.parent
WORKSPACE = MOD_ROOT / "mod_workspace"
if str(WORKSPACE) not in sys.path:
    sys.path.insert(0, str(WORKSPACE))

from patchers.characters import apply_character_buffs
from patchers.charlotte import apply_charlotte_buffs
from patchers.difficulty import DIFFICULTY_PRESETS, patch_stage_difficulty
from patchers.drops import STAGE_CHAPTER, patch_enemy_params, patch_stage_drops
from patchers.gear import CUSTOM_GUARDS, CUSTOM_WEAPONS, apply_custom_gear_tables, wire_custom_gear_drops
from patchers.ssd_editor import SsdFile
import hod_paths

VANILLA_ROOT = MOD_ROOT / "vanilla_backup"
VANILLA_BASE = VANILLA_ROOT / "base_data"
VANILLA_DLC = VANILLA_ROOT / "dlc_data"
# Bound to the active install target by bind_target() (module globals, read at call time).
TARGET = hod_paths.current_target()
GAME_DIR = hod_paths.game_dir()
GAME_BASE = hod_paths.game_base()
USER_DLC = hod_paths.user_dlc()
DIST_DIR = MOD_ROOT / "dist"
BUILT_EXE_DIR = WORKSPACE / "recomp_build" / "pkg" / "src" / "out" / "build" / "win-amd64-release"
EXE_ARC = "game_bin/harmonyrecomp.exe"


def bind_target(name: str) -> None:
    """Point every path in this module (and tools imported later) at one install."""
    global TARGET, GAME_DIR, GAME_BASE, USER_DLC
    hod_paths.set_target(name)
    TARGET = name
    GAME_DIR = hod_paths.game_dir(name)
    GAME_BASE = hod_paths.game_base(name)
    USER_DLC = hod_paths.user_dlc(name)
CONFIG_PATH = WORKSPACE / "mod_config.json"
REPORT_PATH = WORKSPACE / "specs" / "mod_build_report.json"
UPDATER_PS1_PATH = WORKSPACE / "updater" / "update_mod.ps1"
UPDATE_FEED_DIR = DIST_DIR / "update_feed"

# (tier_level, preset_name, file_suffix_replacing__set_hard)
HARD_TIERS: List[Tuple[int, str, str]] = [
    (0, "vanilla_hard", "_set_hard"),
    (1, "hard_plus", "_set_hardplus"),
    (2, "legend", "_set_legend"),
]


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def load_config() -> dict:
    if CONFIG_PATH.exists():
        return json.loads(CONFIG_PATH.read_text(encoding="utf-8"))
    return {}


def reset_to_vanilla(quiet: bool = False) -> int:
    # Remove any previously generated extra-tier stage files
    removed_extra = 0
    for root in (GAME_BASE, USER_DLC):
        if not root.exists():
            continue
        for pat in ("*_set_hardplus.dat", "*_set_legend.dat"):
            for extra in root.rglob(pat):
                if extra.is_file():
                    extra.unlink()
                    removed_extra += 1

    restored = 0
    for src in VANILLA_BASE.rglob("*"):
        if src.is_file():
            rel = src.relative_to(VANILLA_BASE)
            dst = GAME_BASE / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            restored += 1
    for src in VANILLA_DLC.rglob("*"):
        if src.is_file():
            rel = src.relative_to(VANILLA_DLC)
            dst = USER_DLC / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            restored += 1
    if not quiet:
        print(
            f"Restored {restored} pristine files into game/ and user_data/ "
            f"(removed {removed_extra} extra-tier stage files)."
        )
    return restored


def build_mod(cfg: dict) -> dict:
    # Always reset to pristine vanilla first so builds are 100% deterministic & idempotent
    reset_to_vanilla(quiet=True)

    report: dict = {
        "mod_name": cfg.get("mod_name", "HoD Custom Expansion Mod"),
        "mod_version": cfg.get("mod_version", "2.0.0"),
        "mode": "unified_4_tier",
        "tiers": ["Normal", "Hard", "Hard+", "Legend"],
        "built_utc": datetime.now(timezone.utc).isoformat(),
        "custom_gear": {},
        "charlotte_buffs": {},
        "character_tlc": {},
        "enemy_tables": {},
        "stages": {},
    }

    # 1. Custom +1 / +2 Gear tables + 6-language TXRC text
    report["custom_gear"] = apply_custom_gear_tables(VANILLA_ROOT, USER_DLC, cfg)

    # 1b. Charlotte Book of Binding + 26 Learning Spells (base + DLC04)
    report["charlotte_buffs"] = apply_charlotte_buffs(VANILLA_ROOT, GAME_BASE, USER_DLC, cfg)

    # 1c. All-character QoL TLC (fixed weapons, Dark Magic, Spirits, Beasts, Glyphs, Subweapons, Martial Arts, Souls)
    # Runs AFTER gear.py and charlotte.py so weaponset.dat and weaponset_dlc16.dat compose cleanly.
    report["character_tlc"] = apply_character_buffs(VANILLA_ROOT, GAME_BASE, USER_DLC, cfg)

    # 2. EnemyParam*.dat (Base + DLC) soul & rare item drop rate boosts
    enemy_sources: List[Tuple[Path, Path]] = [
        (VANILLA_BASE / "enemy" / "EnemyParam.dat", GAME_BASE / "enemy" / "EnemyParam.dat")
    ]
    for ep in sorted(VANILLA_DLC.rglob("EnemyParam*.dat")):
        rel = ep.relative_to(VANILLA_DLC)
        enemy_sources.append((ep, USER_DLC / rel))

    for src, dst in enemy_sources:
        out_bytes, stats = patch_enemy_params(src.read_bytes(), cfg)
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(out_bytes)
        report["enemy_tables"][src.name] = stats

    # 3. Stage files (Chapters 1-11):
    #    - Normal (*_set.dat): Moderate QOL leveling drops, vanilla Normal stats
    #    - Hard   (*_set_hard.dat):     Tier 0 (Hard)     -> vanilla Hard stats + Tier 1 (+1) gear
    #    - Hard+  (*_set_hardplus.dat): Tier 1 (Hard+)    -> 1.5x-1.65x HP + Tier 1..2 (+1) gear
    #    - Legend (*_set_legend.dat):   Tier 2 (Legend)   -> 2.35x-2.7x HP + 124 remixes + all 46 (+1/+2) gear
    stage_sources: List[Tuple[Path, Path]] = []
    for p in sorted((VANILLA_BASE / "stage").glob("stage00_*_set*.dat")):
        rel = p.relative_to(VANILLA_BASE)
        stage_sources.append((p, GAME_BASE / rel))
    for p in sorted(VANILLA_DLC.rglob("stage00_*_set*.dat")):
        rel = p.relative_to(VANILLA_DLC)
        stage_sources.append((p, USER_DLC / rel))

    total_stage_files = 0
    for src, dst in stage_sources:
        stem = src.stem
        if stem not in STAGE_CHAPTER:
            continue
        chapter, is_hard = STAGE_CHAPTER[stem]

        if not is_hard:
            # Normal mode: vanilla stats + Moderate QOL Normal drops
            ssd = SsdFile.load(src)
            drop_res = patch_stage_drops(ssd, stem, cfg)
            out_bytes = ssd.to_bytes()
            verify_ssd = SsdFile.from_bytes(out_bytes)
            bc = verify_ssd.boss_chest(stem)
            assert bc is not None, f"Missing boss chest on {stem}"
            boss_sum = sum(d.weight for d in bc.get_chest_drops())
            assert boss_sum <= 950, f"Boss chest weight overflow on {stem}: {boss_sum}"

            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(out_bytes)
            total_stage_files += 1
            report["stages"][src.name] = {
                "chapter": chapter,
                "tier": "Normal",
                "drops": drop_res,
                "custom_gear_entries_added": 0,
                "boss_drop_count": len(bc.get_chest_drops()),
                "boss_weight_sum": boss_sum,
            }
        else:
            # Hard mode source -> emit all 3 tiers side-by-side!
            assert stem.endswith("_set_hard"), f"Unexpected hard stage stem: {stem}"
            prefix = stem[: -len("_set_hard")]

            for tier_level, preset_name, out_suffix in HARD_TIERS:
                out_name = f"{prefix}{out_suffix}.dat"
                out_dst = dst.parent / out_name

                ssd = SsdFile.load(src)
                drop_res = patch_stage_drops(ssd, stem, cfg)
                gear_added = wire_custom_gear_drops(ssd, stem, cfg, tier_level=tier_level)
                diff_res = patch_stage_difficulty(ssd, stem, preset_name, cfg)

                out_bytes = ssd.to_bytes()
                verify_ssd = SsdFile.from_bytes(out_bytes)
                bc = verify_ssd.boss_chest(stem)
                assert bc is not None, f"Missing boss chest on {out_name}"
                boss_sum = sum(d.weight for d in bc.get_chest_drops())
                assert boss_sum <= 950, f"Boss chest weight overflow on {out_name}: {boss_sum}"

                out_dst.parent.mkdir(parents=True, exist_ok=True)
                out_dst.write_bytes(out_bytes)
                total_stage_files += 1
                report["stages"][out_name] = {
                    "chapter": chapter,
                    "tier": DIFFICULTY_PRESETS[preset_name]["ui_label"],
                    "preset": preset_name,
                    "drops": drop_res,
                    "custom_gear_entries_added": gear_added,
                    "boss_drop_count": len(bc.get_chest_drops()),
                    "boss_weight_sum": boss_sum,
                    "difficulty": diff_res,
                }

    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")

    # 4. v3 in-game Drop Table Viewer catalog (game/assets/data/hrmod/loot_catalog.tsv),
    #    generated from the FINAL stage files + item text so it always matches this build.
    try:
        from tools.gen_loot_catalog import main as gen_loot_catalog

        gen_loot_catalog()
    except Exception as exc:  # never block a data build on the viewer catalog
        print(f"[WARN] Loot catalog generation failed: {exc}")

    ct = report.get("character_tlc", {})
    print(
        f"Built unified 4-tier expansion mod v{report['mod_version']}: "
        f"+{report['custom_gear'].get('weapons_added', 0)} weapons, "
        f"+{report['custom_gear'].get('guards_added', 0)} armor/accessories, "
        f"Charlotte book+{report['charlotte_buffs'].get('spells_patched', 0)} spells, "
        f"All-Char TLC ({ct.get('fixed_weapons_patched', 0)} weapons/shield, "
        f"{ct.get('dark_magic_patched', 0)} DKMG, {ct.get('yoko_spirits_patched', 0)} SPRT, "
        f"{ct.get('maria_beasts_patched', 0)} BST4, {ct.get('shanoa_glyphs_patched', 0)} GLYP, "
        f"{ct.get('subweapons_patched', 0)} SWPN, {ct.get('martial_arts_patched', 0)} MART, "
        f"{ct.get('soma_souls_patched', 0)} SOUL), "
        f"{total_stage_files} stage files (11 Normal + 11 Hard + 11 Hard+ + 11 Legend), "
        f"{len(report['enemy_tables'])} enemy tables."
    )
    return report


def _render_install_bat(pack_hash_short: str, has_exe: bool) -> str:
    exe_backup_block = (
        '  if exist "%GAME_DIR%\\harmonyrecomp.exe" (\r\n'
        '    copy /Y "%GAME_DIR%\\harmonyrecomp.exe" "%BACKUP_DIR%\\harmonyrecomp.exe" >nul\r\n'
        "  )\r\n"
        if has_exe
        else ""
    )
    exe_install_block = (
        'if exist "%MODPACK_DIR%\\game_bin\\harmonyrecomp.exe" (\r\n'
        "  echo Installing 4-tier progression harmonyrecomp.exe ...\r\n"
        '  copy /Y "%MODPACK_DIR%\\game_bin\\harmonyrecomp.exe" "%GAME_DIR%\\harmonyrecomp.exe" >nul\r\n'
        ")\r\n"
        if has_exe
        else ""
    )
    exe_guard_block = (
        'if not exist "%MODPACK_DIR%\\game_bin\\harmonyrecomp.exe" (\r\n'
        "  echo [ERROR] Missing game_bin\\harmonyrecomp.exe next to install_mod.bat^!\r\n"
        "  echo         Make sure you EXTRACTED the entire HoD_ModPack.zip folder first\r\n"
        "  echo         instead of running install_mod.bat from inside the zip preview.\r\n"
        "  pause\r\n"
        "  exit /b 1\r\n"
        ")\r\n"
        if has_exe
        else ""
    )
    tpl = r"""@echo off
setlocal EnableDelayedExpansion
title Castlevania HoD 4-Tier Expansion Mod Installer [__PACK_HASH__]

echo ============================================================================
echo  Castlevania: Harmony of Despair (HarmonyRecomp v0.6.0)
echo  Unified 4-Tier Expansion Mod Installer
echo  Tiers    : Normal -^> Hard -^> Hard+ -^> Legend (all in one game^!)
echo  Sync Hash: __PACK_HASH__  ^(ALL P2P players MUST match this hash^!^)
echo ============================================================================
echo.
echo IMPORTANT: Never install mods into your vanilla public-play folder^!
echo            Recommended: Make a separate copy of your HarmonyRecomp v0.6.0
echo            folder ^(e.g. C:\Games\HoD_Modded\^) and point this installer to it.
echo.

set "MODPACK_DIR=%~dp0"
if "%MODPACK_DIR:~-1%"=="\" set "MODPACK_DIR=%MODPACK_DIR:~0,-1%"

if not exist "%MODPACK_DIR%\manifest_sha256.json" (
  echo [ERROR] Missing manifest_sha256.json next to install_mod.bat^!
  echo         Extract the ENTIRE HoD_ModPack.zip to a folder first before running it.
  pause
  exit /b 1
)
__EXE_GUARD_BLOCK__

set /p "TARGET_DIR=Enter path to your MODDED HarmonyRecomp folder (containing harmonyrecomp.exe OR game\harmonyrecomp.exe): "
set "TARGET_DIR=%TARGET_DIR:"=%"
if "%TARGET_DIR:~-1%"=="\" set "TARGET_DIR=%TARGET_DIR:~0,-1%"

if not exist "%TARGET_DIR%" (
  echo [ERROR] Folder not found: "%TARGET_DIR%"
  pause
  exit /b 1
)

rem Support BOTH compartmentalized layout (TARGET\game\harmonyrecomp.exe + TARGET\user_data)
rem and flat HarmonyRecomp layout (TARGET\harmonyrecomp.exe + TARGET\assets)
if exist "%TARGET_DIR%\game\harmonyrecomp.exe" (
  set "LAYOUT=COMPARTMENTALIZED"
  set "GAME_DIR=%TARGET_DIR%\game"
  set "BASE_DST=%TARGET_DIR%\game\assets\data"
  set "USER_ROOT=%TARGET_DIR%\user_data"
) else if exist "%TARGET_DIR%\harmonyrecomp.exe" (
  set "LAYOUT=FLAT"
  set "GAME_DIR=%TARGET_DIR%"
  set "BASE_DST=%TARGET_DIR%\assets\data"
  set "USER_ROOT=%TARGET_DIR%\user_data"
) else (
  echo [ERROR] Could not find harmonyrecomp.exe in "%TARGET_DIR%" or "%TARGET_DIR%\game".
  pause
  exit /b 1
)

set "DLC_DST=%USER_ROOT%\0000000000000000\58410A7A\00000002"
set "BACKUP_DIR=%TARGET_DIR%\vanilla_backup_before_mod"

echo.
echo Detected layout : %LAYOUT%
echo Game executable : %GAME_DIR%\harmonyrecomp.exe
echo Base data target: %BASE_DST%
echo User data root  : %USER_ROOT%
echo DLC data target : %DLC_DST%
echo.

if not exist "%BASE_DST%" (
  echo [ERROR] Base assets folder missing: "%BASE_DST%"
  pause
  exit /b 1
)

if not exist "%DLC_DST%" (
  echo [Notice] Unpacked DLC folder does not exist yet inside "%USER_ROOT%".
  echo          Checking Documents\harmonyrecomp to clone unpacked DLCs + save
  echo          so your modded copy stays 100%% isolated from vanilla^!
  set "VANILLA_DOCS=%USERPROFILE%\Documents\harmonyrecomp"
  if not exist "!VANILLA_DOCS!\0000000000000000\58410A7A\00000002" (
    if exist "%USERPROFILE%\OneDrive\Documents\harmonyrecomp\0000000000000000\58410A7A\00000002" (
      set "VANILLA_DOCS=%USERPROFILE%\OneDrive\Documents\harmonyrecomp"
    )
  )
  if exist "!VANILLA_DOCS!\0000000000000000\58410A7A\00000002" (
    echo Cloning unpacked DLCs and save ^(read-only copy^) from "!VANILLA_DOCS!" into "%USER_ROOT%" ...
    xcopy /E /I /Y "!VANILLA_DOCS!\0000000000000000" "%USER_ROOT%\0000000000000000" >nul
    if exist "!VANILLA_DOCS!\B13EBABEBABEBABE" (
      xcopy /E /I /Y "!VANILLA_DOCS!\B13EBABEBABEBABE" "%USER_ROOT%\B13EBABEBABEBABE" >nul
    )
  ) else (
    echo [WARNING] Could not find already-unpacked DLCs in Documents\harmonyrecomp.
    echo           Run harmonyrecomp.exe once first so it unpacks your DLCs, then re-run install_mod.bat^!
    pause
    exit /b 1
  )
)

rem Create one-time backup of overwritten files (never overwrites an existing pristine backup)
if not exist "%BACKUP_DIR%" (
  echo Creating pristine pre-mod backup in "%BACKUP_DIR%" ...
  mkdir "%BACKUP_DIR%\base_data" >nul 2>&1
  mkdir "%BACKUP_DIR%\dlc_data" >nul 2>&1
__EXE_BACKUP_BLOCK__  powershell -NoProfile -Command ^
    "$m = Get-Content '%MODPACK_DIR%\manifest_sha256.json' | ConvertFrom-Json; " ^
    "foreach ($f in $m.files.PSObject.Properties.Name) { " ^
    "  if ($f.StartsWith('base_data/')) { $rel = $f.Substring(10); $src = Join-Path '%BASE_DST%' $rel; $dst = Join-Path '%BACKUP_DIR%\base_data' $rel } " ^
    "  elseif ($f.StartsWith('dlc_data/')) { $rel = $f.Substring(9); $src = Join-Path '%DLC_DST%' $rel; $dst = Join-Path '%BACKUP_DIR%\dlc_data' $rel } " ^
    "  else { continue }; " ^
    "  if (Test-Path $src) { New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null; Copy-Item -Force $src $dst } " ^
    "}"
)

__EXE_INSTALL_BLOCK__echo Applying modded base_data files ...
xcopy /E /I /Y "%MODPACK_DIR%\base_data\*" "%BASE_DST%\" >nul

echo Applying modded dlc_data files ...
xcopy /E /I /Y "%MODPACK_DIR%\dlc_data\*" "%DLC_DST%\" >nul

rem Sanitize any stale vanilla absolute paths copied into modded harmonyrecomp.toml
if exist "%GAME_DIR%\harmonyrecomp.toml" (
  powershell -NoProfile -Command ^
    "$p = '%GAME_DIR%\harmonyrecomp.toml'; " ^
    "$lines = Get-Content $p | Where-Object { $_ -notmatch '^\s*(game_data_root|user_data_root|cache_path)\s*=' }; " ^
    "Set-Content -Path $p -Value $lines -Encoding UTF8"
)

rem Install Cloud Auto-Updater (update_mod.ps1, update_mod.bat, installed_manifest.json, updater_config.json)
if exist "%MODPACK_DIR%\update_mod.ps1" (
  echo Installing Cloud Auto-Updater ^(update_mod.ps1 + update_mod.bat^)...
  copy /Y "%MODPACK_DIR%\update_mod.ps1" "%TARGET_DIR%\update_mod.ps1" >nul
)
if exist "%MODPACK_DIR%\update_mod.bat" (
  copy /Y "%MODPACK_DIR%\update_mod.bat" "%TARGET_DIR%\update_mod.bat" >nul
)
if exist "%MODPACK_DIR%\manifest_sha256.json" (
  copy /Y "%MODPACK_DIR%\manifest_sha256.json" "%TARGET_DIR%\installed_manifest.json" >nul
)
if exist "%MODPACK_DIR%\updater_config.json" (
  if not exist "%TARGET_DIR%\updater_config.json" (
    copy /Y "%MODPACK_DIR%\updater_config.json" "%TARGET_DIR%\updater_config.json" >nul
  ) else (
    powershell -NoProfile -Command ^
      "$src = Get-Content '%MODPACK_DIR%\updater_config.json' -Raw | ConvertFrom-Json; " ^
      "$dst = Get-Content '%TARGET_DIR%\updater_config.json' -Raw | ConvertFrom-Json; " ^
      "if ((-not $dst.feed_url) -and $src.feed_url) { $dst.feed_url = $src.feed_url; Set-Content -Path '%TARGET_DIR%\updater_config.json' -Value ($dst | ConvertTo-Json -Depth 4) -Encoding UTF8 }"
  )
)

rem Create/refresh isolated auto-updating launch_modded.bat (closes CMD automatically after game spawns!)
echo Creating isolated auto-updating launch_modded.bat ...
(
  echo @echo off
  echo setlocal
  echo title Castlevania HoD Expansion Mod Launcher
  echo set "ROOT=%%~dp0"
  echo if "%%ROOT:~-1%%"=="\" set "ROOT=%%ROOT:~0,-1%%"
  echo set "SKIP_UPD=0"
  echo if /I "%%~1"=="--no-update" ^(
  echo   set "SKIP_UPD=1"
  echo   shift
  echo ^)
  echo if "%%SKIP_UPD%%"=="0" ^(
  echo   if exist "%%ROOT%%\update_mod.ps1" ^(
  echo     powershell -NoProfile -ExecutionPolicy Bypass -File "%%ROOT%%\update_mod.ps1" -AutoLaunch
  echo   ^)
  echo ^)
  if "%LAYOUT%"=="COMPARTMENTALIZED" (
    echo start "" /D "%%ROOT%%\game" "%%ROOT%%\game\harmonyrecomp.exe" --game_data_root="%%ROOT%%\game\assets" --user_data_root="%%ROOT%%\user_data" --cache_path="%%ROOT%%\user_data\cache" %%*
  ) else (
    echo start "" /D "%%ROOT%%" "%%ROOT%%\harmonyrecomp.exe" --game_data_root="%%ROOT%%\assets" --user_data_root="%%ROOT%%\user_data" --cache_path="%%ROOT%%\user_data\cache" %%*
  )
  echo endlocal
  echo exit /b 0
) > "%TARGET_DIR%\launch_modded.bat"

echo.
echo Verifying SHA-256 sync checksums against manifest_sha256.json ...
powershell -NoProfile -Command ^
  "$m = Get-Content '%MODPACK_DIR%\manifest_sha256.json' | ConvertFrom-Json; " ^
  "$ok = 0; $bad = 0; " ^
  "foreach ($p in $m.files.PSObject.Properties) { " ^
  "  $k = $p.Name; $exp = $p.Value; " ^
  "  if ($k.StartsWith('base_data/')) { $fp = Join-Path '%BASE_DST%' $k.Substring(10) } " ^
  "  elseif ($k.StartsWith('dlc_data/')) { $fp = Join-Path '%DLC_DST%' $k.Substring(9) } " ^
  "  elseif ($k.StartsWith('game_bin/')) { $fp = Join-Path '%GAME_DIR%' $k.Substring(9) } " ^
  "  else { continue }; " ^
  "  if (-not (Test-Path $fp)) { Write-Host ('[MISSING] ' + $k) -ForegroundColor Red; $bad++; continue } " ^
  "  $act = (Get-FileHash -Algorithm SHA256 -Path $fp).Hash.ToLower(); " ^
  "  if ($act -ne $exp) { Write-Host ('[MISMATCH] ' + $k) -ForegroundColor Red; $bad++ } else { $ok++ } " ^
  "}; " ^
  "if ($bad -eq 0) { Write-Host ('[OK] All ' + $ok + ' modded files verified! Sync Hash: ' + $m.pack_hash_short) -ForegroundColor Green } " ^
  "else { Write-Host ('[ERROR] ' + $bad + ' file(s) failed verification!') -ForegroundColor Red; exit 1 }"

if errorlevel 1 (
  echo.
  echo Installation verification failed^! Close harmonyrecomp.exe if running and try again.
  pause
  exit /b 1
)

echo.
echo ============================================================================
echo  SUCCESS^! Always launch the mod using: "%TARGET_DIR%\launch_modded.bat"
echo  Press F6 in-game -^> Expansion tab to choose Hard / Hard+ / Legend^!
echo  Check P2P_SETUP_GUIDE.md for harmonyrecomp.toml multiplayer instructions.
echo ============================================================================
pause
endlocal
"""
    return (
        tpl.replace("__PACK_HASH__", pack_hash_short)
        .replace("__EXE_GUARD_BLOCK__", exe_guard_block)
        .replace("__EXE_BACKUP_BLOCK__", exe_backup_block)
        .replace("__EXE_INSTALL_BLOCK__", exe_install_block)
    )


def _render_update_bat() -> str:
    return """@echo off
setlocal
title Castlevania HoD Expansion Mod Auto-Updater
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\\" set "ROOT=%ROOT:~0,-1%"

if not exist "%ROOT%\\update_mod.ps1" (
  echo [ERROR] Missing "%ROOT%\\update_mod.ps1". Re-run install_mod.bat once to restore it.
  pause
  exit /b 1
)

if /I "%~1"=="--set-url" (
  if "%~2"=="" (
    echo Usage: update_mod.bat --set-url https://your-feed-url
    pause
    exit /b 1
  )
  powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\\update_mod.ps1" -SetUrl "%~2" -Force
) else (
  powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\\update_mod.ps1" -Force
)

echo.
pause
endlocal
"""


def _render_how_to_publish(pack_hash_short: str, mod_version: str, data_patch_kb: int, exe_mb: float) -> str:
    return f"""# Publishing Cloud Delta Updates (v{mod_version} | Sync Hash `{pack_hash_short}`)

Once your friends install `HoD_ModPack.zip` **one time**, you never have to forward full zips again!
Their `launch_modded.bat` checks `manifest_sha256.json` (~7 KB) in `< 0.5s` on startup and downloads **only what changed**:
- **Data / Balance / Drop tweaks only:** Downloads `HoD_DataPatch.zip` (**~{data_patch_kb:,} KB**) — skips the {exe_mb:.1f} MB `.exe`!
- **C++ / Slider / Hook updates:** Also downloads `harmonyrecomp.exe` (**{exe_mb:.1f} MB**).
- **Offline / Server down:** Times out cleanly in 5s and launches their installed version normally.

---

## Option A — GitHub Releases (Free, 24/7, Drag-and-Drop 3 Files!)
1. Create a GitHub repository (e.g. `https://github.com/YourName/HoD-ExMod-Updates`).
2. Put that release base URL into `mod_workspace/mod_config.json` once:
   ```json
   "updater": {{
     "feed_url": "https://github.com/YourName/HoD-ExMod-Updates/releases/latest/download",
     "auto_check_on_launch": true,
     "timeout_seconds": 5
   }}
   ```
   *(Any existing friend can also set it once by running `update_mod.bat --set-url https://github.com/YourName/HoD-ExMod-Updates/releases/latest/download` or pasting it into `updater_config.json`.)*
3. Whenever you build a new version (`python mod_workspace/build_mod.py --build --package`), create a new Release on GitHub (e.g. tag `v{mod_version}`) and drag-and-drop these **3 files** from `dist/update_feed/`:
   - `manifest_sha256.json`
   - `HoD_DataPatch.zip`
   - `harmonyrecomp.exe` *(optional if the `.exe` did not change, though keeping it attached lets older versions jump straight to latest!)*
4. Done! Next time friends click `launch_modded.bat`, they auto-update before the game opens.

---

## Option B — Cloudflare R2 / Cloudflare Pages / Static Bucket (Free, True File-by-File Delta!)
1. Upload the contents of `dist/update_feed/` (`manifest_sha256.json`, `HoD_DataPatch.zip`, `harmonyrecomp.exe`, and the `files/` folder) to your public R2 bucket or static host.
2. Set `updater.feed_url` to your bucket's public base URL (e.g. `https://pub-xxxx.r2.dev/hod-mod`).
3. If `<= 12` data files changed, `update_mod.ps1` downloads **only those exact individual files** from `files/...` (often `< 50 KB` total!).

---

## Option C — Dropbox / Google Drive (Direct Links)
1. Upload `HoD_DataPatch.zip`, `harmonyrecomp.exe` (or `HoD_ModPack.zip`), and `manifest_sha256.json`.
2. Add an `"assets"` block inside `manifest_sha256.json` pointing to your direct download links (`?dl=1` for Dropbox):
   ```json
   "assets": {{
     "data_patch_url": "https://www.dropbox.com/scl/fi/.../HoD_DataPatch.zip?dl=1",
     "exe_url": "https://www.dropbox.com/scl/fi/.../harmonyrecomp.exe?dl=1"
   }}
   ```
3. Set `updater.feed_url` to your direct link for `manifest_sha256.json`.
"""


def _render_uninstall_bat() -> str:
    return """@echo off
setlocal
title Castlevania HoD Expansion Mod Uninstaller

set /p "TARGET_DIR=Enter path to your MODDED HarmonyRecomp folder to restore vanilla files: "
set "TARGET_DIR=%TARGET_DIR:"=%"
if "%TARGET_DIR:~-1%"=="\\" set "TARGET_DIR=%TARGET_DIR:~0,-1%"

set "BACKUP_DIR=%TARGET_DIR%\\vanilla_backup_before_mod"
if not exist "%BACKUP_DIR%" (
  echo [ERROR] No pre-mod backup found at "%BACKUP_DIR%".
  pause
  exit /b 1
)

if exist "%TARGET_DIR%\\game\\harmonyrecomp.exe" (
  set "GAME_DIR=%TARGET_DIR%\\game"
  set "BASE_DST=%TARGET_DIR%\\game\\assets\\data"
) else (
  set "GAME_DIR=%TARGET_DIR%"
  set "BASE_DST=%TARGET_DIR%\\assets\\data"
)
set "DLC_DST=%TARGET_DIR%\\user_data\\0000000000000000\\58410A7A\\00000002"

if exist "%BACKUP_DIR%\\harmonyrecomp.exe" (
  echo Restoring vanilla harmonyrecomp.exe ...
  copy /Y "%BACKUP_DIR%\\harmonyrecomp.exe" "%GAME_DIR%\\harmonyrecomp.exe" >nul
)
echo Removing extra-tier stage files ...
powershell -NoProfile -Command ^
  "foreach ($r in @('%BASE_DST%', '%DLC_DST%')) { if (Test-Path $r) { Get-ChildItem -Recurse -Path $r -Include '*_set_hardplus.dat','*_set_legend.dat' | Remove-Item -Force } }"
echo Restoring backed-up base_data ...
if exist "%BACKUP_DIR%\\base_data" xcopy /E /I /Y "%BACKUP_DIR%\\base_data\\*" "%BASE_DST%\\" >nul
echo Restoring backed-up dlc_data ...
if exist "%BACKUP_DIR%\\dlc_data" xcopy /E /I /Y "%BACKUP_DIR%\\dlc_data\\*" "%DLC_DST%\\" >nul

echo Done! Vanilla files restored.
pause
endlocal
"""


def _render_p2p_guide(pack_hash_short: str, report: dict) -> str:
    stage_labels = {
        "stage00_00_set_hard": "Ch1",
        "stage00_01_set_hard": "Ch2",
        "stage00_02_set_hard": "Ch3",
        "stage00_05_set_hard": "Ch4",
        "stage00_07_set_hard": "Ch5",
        "stage00_08_set_hard": "Ch6",
        "stage00_04_set_hard": "Ch7",
        "stage00_03_set_hard": "Ch8",
        "stage00_09_set_hard": "Ch9",
        "stage00_10_set_hard": "Ch10",
        "stage00_11_set_hard": "Ch11",
    }
    tier_names = {0: "Hard+", 1: "Hard+", 2: "Legend"}
    tier_display = {0: "Hard (Tier 1+)", 1: "Hard+ (Tier 2+)", 2: "Legend (Tier 3)"}

    def fmt_drops(spec):
        parts = []
        for s, kind, w in spec["drops"]:
            lbl = stage_labels.get(s, s)
            parts.append(f"{lbl} {kind.title()} ({w / 10:.1f}%)")
        return ", ".join(parts)

    wep_lines = "\n".join(
        f"| `{w['id']}` | **{w['name']}** | `{tier_display[w.get('min_tier', 0)]}` | ATK `{w['atk']}` | {fmt_drops(w)} |"
        for w in CUSTOM_WEAPONS
    )
    grd_lines = "\n".join(
        f"| `{g['id']}` | **{g['name']}** | `{tier_display[g.get('min_tier', 0)]}` | {fmt_drops(g)} |"
        for g in CUSTOM_GUARDS
    )

    t0_cnt = sum(1 for x in CUSTOM_WEAPONS + CUSTOM_GUARDS if x.get("min_tier", 0) == 0)
    t1_cnt = sum(1 for x in CUSTOM_WEAPONS + CUSTOM_GUARDS if x.get("min_tier", 0) == 1)
    t2_wep_cnt = sum(1 for x in CUSTOM_WEAPONS if x.get("min_tier", 0) == 2)
    t2_grd_cnt = sum(1 for x in CUSTOM_GUARDS if x.get("min_tier", 0) == 2)

    return f"""# Castlevania: Harmony of Despair (HarmonyRecomp v0.6.0) — Unified 4-Tier Expansion Mod (v2.4)

- **Mode:** All 4 Difficulty Tiers in ONE Build (**Normal → Hard → Hard+ → Legend**)
- **P2P Sync Hash:** `{pack_hash_short}` *(every player in your lobby MUST match this exact hash!)*
- **Build Isolation:** Modded `harmonyrecomp.exe` identifies itself as `2.04-ExMod2.4.4` so you can play over HarmonyRecomp's built-in Online Room Codes with friends while staying 100% isolated from public vanilla lobbies!

---

## 1. Natural 4-Tier Progression & Organized Host QoL Sliders (In-Game — No Restarts!)

Open **F6 → Expansion** anytime (or press **F8** to toggle the HUD badge) to choose your Hard tier and tune organized Host QoL sliders:

| Tier | How to Unlock | Enemy Scaling | Exclusive Loot Pool |
|---|---|---|---|
| **Normal** | Available from start | 100% Vanilla Normal stats | Boosted Normal leveling drops, `5%–16%` soul rates & character-filtered spell/skill chest drops |
| **Hard** *(Tier 1)* | Clear **Ch6 Normal** *(native)* | Vanilla Hard stats | Moderate QOL vanilla 5★ (`2.5%–5.5%`) + **{t0_cnt} Starter `+1` Items** (incl. `Sage Ring +1` & `Master Ring +1`) |
| **Hard+** *(Tier 2)* | Clear **Ch6 Hard** *(auto-detected from save!)* | `1.60×–1.90×` Hard HP, `1.30×–1.35×` ATK | All Tier 1 drops + **{t1_cnt} Mid-Endgame `+1` Gear** (incl. Shanoa Glyphs, `Witch's Hat +1`, `Soul Eater Ring +1`, `Alucard Mail +1`) |
| **Legend** *(Tier 3)* | Clear **Ch6 Hard+** or **Ch11 Hard+** | `2.65×–3.40×` Hard HP, `1.70×–1.85×` ATK + **124 stage-native elite remixes** | All Tier 1–2 drops + **{t2_wep_cnt} Ultimate `+2` Weapons & {t2_grd_cnt} Mythic `+1` Items** (incl. `Astral Ring +1`) |

### Organized Host QoL Sliders (**F6 → Expansion**, automatically synced to all Guests!)
- **Progression & Economy (Host):**
  - **Skill / Spell Mastery XP (`1×–10×`, default `7×`):** Jonathan, Julius, Richter, Simon, Maria, Yoko, Shanoa & Getsu Fuma.
  - **Gold Earned Multiplier (`1×–10×`, default `2×`):** Multiplies in-stage coin/gold bag/chest gold drops (helps shop buys & `Miser Ring` 10M cap without altering shop prices).
  - **Bonus Luck (`+0` to `+50`, default `Off`):** Global flat Luck boost for all 11 characters (chests, enemy drops, absorb & crits).
- **Spell, Glyph & Soul Farming (Host):**
  - **Charlotte Absorb Chance (`1×–10×`, default `5×` + `100%` toggle)** & **Charlotte Copies / Absorb (`+1..+9`, default `+1`)**.
  - **Shanoa Glyph Absorb (`1×–5×`, default `2×` + `100%` toggle):** Multiplies Shanoa's enemy glyph absorb rate on top of vanilla.
  - **Soma Mob Soul Boost (`+0..+3`, default `Off`):** Virtual Soul Eater Ring stacks on enemy kills (stacks on top of the mod's 5–10% base mob soul rates).
- **Combat & Mobility QoL (Host):**
  - **Bonus MP Recovery (`+0..+5` tiers, default `+1`):** Built-in MP recovery boost for all 11 characters (`+1` = Sage Ring, `+2` = Chaos Ring, `+3` = Bishamon Raiment).
  - **Bonus Move Speed (`+0%..+35%`, default `Off`):** Smooth movement boost for all 11 characters (stacks with boots up to `+85%` cap).
  - **Charlotte Dive Kick (`ON` by default):** Enables Charlotte's native Jump Kick (`Down + Jump` after Double Jump) with straight-down & diagonal dive kicks, enemy/teammate bounce combos, Corner Boosts, and Acceleration Glitch!
- **Tech & Glitch Consistency (Host):**
  - **Co-op Blue Chest Dupe (`Off / Classic 200ms [Default] / Generous 350ms / Always Share`):** Restores consistent Xbox-360-era simultaneous Blue Chest duping (Water of Life / Potions / Food) even on low-ping P2P/LAN!
  - **High-FPS Tech Consistency (`Off / Classic 60 FPS Feel [Default] / Generous Tech`):** Keeps BDC, Ledge Cancels, Landing Cancels, Corner Boosts, Acceleration Glitch, and Jump Apex height consistent at 90/120/144/240+ FPS.
  - **Smart `F7` 30-FPS Glitch Toggle:** Toggles 30 FPS for console frame-drop skips and remembers/restores your previous FPS limit (`90/120/144/Unlocked/60`) when pressed again.
- **All-11-Character Endgame TLC:**
  - **Fixed Weapons & Shields:** `Book of Binding` (`8→86`), `Vampire Killer` (Jon/Jul/Ric `8→86`, Simon `14→88`), `Belnades Staff` (`8→84`), `Doves` (`6→64`), `Pulse Blade` (`12→72`), `Confodere` (`6→54`), plus `Alucard Shield` (`+10 DEF / +3 STR/INT/MND`).
  - **Character Skill & Spell Tables:** All 26 Charlotte `LERN` spells (incl. buffed `Heal`), all 5 Alucard Dark Magic spells, all 3 Yoko Spirits, all 4 Maria Attacking Beasts, all 7 Shanoa Combat Glyphs, all 20 Whip/Fuma Subweapons, 9 Martial Arts, and 14 iconic underused/high-MP Soma Souls rebalanced for Hard+/Legend, plus character-filtered chest drops across Chapters 1–11!
- **Free Play Toggle:** Check **"Free Play (Unlock Hard Mode, All Chapters & All Tiers)"** to unlock Hard Mode + Chapters 1–11 immediately without modifying your save.

---

## 2. Automatic Online / P2P Host-to-Guest Sync

- The **Host** sets Difficulty Tier (`Hard`, `Hard+`, or `Legend`) and all **QoL Sliders** in **F6 → Expansion** (can adjust between chapters without restarting!).
- When friends join the lobby and load a chapter, their game automatically queries the host and syncs **both the Difficulty Tier and all Host QoL sliders** before loading — zero desyncs, zero manual toggling for guests!

---

## 3. One-Click Friend Installation (Safe & Isolated)

1. **Make a separate copy** of your working HarmonyRecomp v0.6.0 folder (e.g. `C:\\Games\\HoD_Modded\\`) so your vanilla installation and public-play save remain 100% untouched.
2. Extract this zip anywhere and double-click **`install_mod.bat`**.
3. Paste the path to your copied modded folder when prompted.
   - Backs up your original `harmonyrecomp.exe` and modified data files into `vanilla_backup_before_mod\\`.
   - Clones unpacked DLCs + save into an isolated `user_data\\` folder if needed.
   - Installs the 4-tier `harmonyrecomp.exe`, all 44 stage files, custom gear/TXRCs, all-character TLC tables, and `EnemyParam*.dat`.
   - Clears any stale vanilla paths from the copied `harmonyrecomp.toml`, creates **`launch_modded.bat`**, and verifies every file's SHA-256 checksum!
4. Confirm the installer prints **`Sync Hash: {pack_hash_short}`**.
5. **Always launch modded play with `launch_modded.bat`!**
   - **Automatic Cloud Updates:** Every time you open `launch_modded.bat`, it checks your host's configured `updater_config.json` URL (~7 KB manifest, `<0.5s`) and automatically downloads **only changed files** (`~500 KB` data patches vs full `.exe`) before starting the game. Run `update_mod.bat` anytime to force a full check/repair or set the update URL (`update_mod.bat --set-url <URL>`), or launch with `launch_modded.bat --no-update` to skip checking once.

---

## 4. Playing Online With Friends (Easiest: Room Codes — No VPN!)

### Option A — Built-in Online Room Codes (Recommended — Zero VPN / Port Forwarding!)
HarmonyRecomp's built-in online server automatically isolates rooms by build tag (`2.04-ExMod2.4.4`), punches direct UDP connections, and falls back to relay if a router blocks direct traffic:
1. Both you and your friends launch via **`launch_modded.bat`**.
2. Press **F6 → Online**:
   - Check **Online co-op**
   - Enter a unique **Player name**
   - Leave **Online server** at the default (`87.106.10.23`)
   - Click **Save** and restart the game once.
3. **Host:** Go to the game's Multiplayer menu and create a room → open **F6 → Online** and click **Copy** next to your 6-letter **Room code**.
4. **Friends:** Open **F6 → Online**, paste the Room code into **Join a room**, click **Join a room**, then search for a match in the game's Multiplayer menu!

### Option B — LAN / Radmin VPN / ZeroTier / Tailscale (Offline / Direct Fallback)
Clear **Online server** in **F6 → Online** (or edit `harmonyrecomp.toml`) and use your VPN IPs:
```toml
license_mask = 1
netplay_enabled = true
netplay_name = "YourUniqueName"
netplay_server = ""
# For Tailscale (broadcasts blocked), list friends' IPs:
# netplay_ip = "100.64.0.10"
# netplay_peers = "100.64.0.11,100.64.0.12"
netplay_port = 47658
```

---

## 5. Complete Tiered `+1` / `+2` Expansion Gear Reference

### Weapons (`IDs 145–{144 + len(CUSTOM_WEAPONS)}`)
| ID | Name | Minimum Tier | Base ATK | Drop Location |
|---:|---|---|---:|---|
{wep_lines}

### Armor, Boots, Cloaks & Accessories (`IDs 250–{249 + len(CUSTOM_GUARDS)}`)
| ID | Name | Minimum Tier | Drop Location |
|---:|---|---|---|
{grd_lines}
"""


def package_mod(
    report: dict,
    cfg: dict | None = None,
    include_exe: bool = True,
    zip_name: str = "HoD_ModPack.zip",
) -> Path:
    DIST_DIR.mkdir(parents=True, exist_ok=True)
    out_zip = DIST_DIR / zip_name
    cfg = cfg or {}
    upd_cfg = cfg.get("updater", {})
    updater_config_obj = {
        "feed_url": str(upd_cfg.get("feed_url", "")).strip(),
        "auto_check_on_launch": bool(upd_cfg.get("auto_check_on_launch", True)),
        "timeout_seconds": int(upd_cfg.get("timeout_seconds", 5)),
    }
    updater_config_json = json.dumps(updater_config_obj, indent=2) + "\n"
    update_ps1_text = UPDATER_PS1_PATH.read_text(encoding="utf-8") if UPDATER_PS1_PATH.exists() else ""
    update_bat_text = _render_update_bat()

    pack_files = collect_pack_files(include_exe)
    manifest = make_manifest(pack_files, report, cfg)
    manifest_json = json.dumps(manifest, indent=2)
    pack_hash_short = manifest["pack_hash_short"]
    has_exe = manifest["includes_exe"]
    exe_path = GAME_DIR / "harmonyrecomp.exe"

    # 1. Full one-time installer pack: dist/HoD_ModPack.zip
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for cur_path, arc, _ in pack_files:
            zf.write(cur_path, arc)
        zf.writestr("manifest_sha256.json", manifest_json)
        zf.writestr("install_mod.bat", _render_install_bat(pack_hash_short, has_exe))
        zf.writestr("uninstall_mod.bat", _render_uninstall_bat())
        zf.writestr("P2P_SETUP_GUIDE.md", _render_p2p_guide(pack_hash_short, report))
        if update_ps1_text:
            zf.writestr("update_mod.ps1", update_ps1_text)
        zf.writestr("update_mod.bat", update_bat_text)
        zf.writestr("updater_config.json", updater_config_json)

    return _write_update_feed(pack_files, manifest_json, report, out_zip, update_ps1_text)


def collect_pack_files(include_exe: bool = True) -> List[Tuple[Path, str, str]]:
    """Every file the mod changes or adds in the bound target, as (path, archive key, sha256)."""
    pack_files: List[Tuple[Path, str, str]] = []

    for cur in sorted(GAME_BASE.rglob("*")):
        if not cur.is_file():
            continue
        rel = cur.relative_to(GAME_BASE)
        van = VANILLA_BASE / rel
        is_new_tier = cur.name.endswith("_set_hardplus.dat") or cur.name.endswith("_set_legend.dat")
        is_mod_asset = bool(rel.parts) and rel.parts[0] == "hrmod"  # v3 loot catalog etc.
        if is_new_tier or is_mod_asset:
            cur_b = cur.read_bytes()
            arc = (Path("base_data") / rel).as_posix()
            pack_files.append((cur, arc, _sha256_bytes(cur_b)))
        elif van.exists():
            cur_b = cur.read_bytes()
            if cur_b != van.read_bytes():
                arc = (Path("base_data") / rel).as_posix()
                pack_files.append((cur, arc, _sha256_bytes(cur_b)))

    for cur in sorted(USER_DLC.rglob("*")):
        if not cur.is_file():
            continue
        rel = cur.relative_to(USER_DLC)
        van = VANILLA_DLC / rel
        is_new_tier = cur.name.endswith("_set_hardplus.dat") or cur.name.endswith("_set_legend.dat")
        if is_new_tier:
            cur_b = cur.read_bytes()
            arc = (Path("dlc_data") / rel).as_posix()
            pack_files.append((cur, arc, _sha256_bytes(cur_b)))
        elif van.exists():
            cur_b = cur.read_bytes()
            if cur_b != van.read_bytes():
                arc = (Path("dlc_data") / rel).as_posix()
                pack_files.append((cur, arc, _sha256_bytes(cur_b)))

    exe_path = GAME_DIR / "harmonyrecomp.exe"
    if include_exe and exe_path.exists():
        pack_files.append((exe_path, EXE_ARC, _sha256_bytes(exe_path.read_bytes())))
    return pack_files


def make_manifest(pack_files: List[Tuple[Path, str, str]], report: dict, cfg: dict) -> dict:
    """Deterministic manifest: combined sync hash over all packaged files (+ data-only hash)."""
    hasher = hashlib.sha256()
    data_hasher = hashlib.sha256()
    files_manifest: Dict[str, str] = {}
    exe_sha256 = ""
    for _, arc, h in sorted(pack_files, key=lambda x: x[1]):
        files_manifest[arc] = h
        hasher.update(f"{arc}:{h}\n".encode("utf-8"))
        if arc == EXE_ARC:
            exe_sha256 = h
        else:
            data_hasher.update(f"{arc}:{h}\n".encode("utf-8"))
    pack_hash = hasher.hexdigest()
    patch_notes = [str(x).strip() for x in cfg.get("changelog", []) if str(x).strip()]
    return {
        "mod_name": report.get("mod_name", cfg.get("mod_name", "HoD Custom Expansion Mod")),
        "mod_version": report.get("mod_version", cfg.get("mod_version", "0.0.0")),
        "mode": "unified_4_tier",
        "tiers": ["Normal", "Hard", "Hard+", "Legend"],
        "includes_exe": bool(exe_sha256),
        "pack_hash": pack_hash,
        "pack_hash_short": pack_hash[:12].upper(),
        "data_hash_short": data_hasher.hexdigest()[:12].upper(),
        "exe_sha256": exe_sha256,
        "file_count": len(files_manifest),
        "patch_notes": patch_notes,
        "files": files_manifest,
    }


def install_built_exe() -> str:
    """Copy the freshly compiled harmonyrecomp.exe (+ .map for crash reports) into the bound target."""
    built = BUILT_EXE_DIR / "harmonyrecomp.exe"
    if not built.exists():
        raise SystemExit(f"[ERROR] No compiled exe at {built}. Build it first (mod_workspace/tools/re/build_exe.ps1).")
    dst = GAME_DIR / "harmonyrecomp.exe"
    try:
        shutil.copy2(built, dst)
        mp = BUILT_EXE_DIR / "harmonyrecomp.map"
        if mp.exists():
            shutil.copy2(mp, GAME_DIR / "harmonyrecomp.map")
    except PermissionError:
        raise SystemExit(f"[ERROR] {dst} is in use. Close the {TARGET} game first.")
    sha = _sha256_bytes(dst.read_bytes())
    print(f"Installed compiled exe -> {dst} (sha256 {sha[:12]})")
    return sha


def write_installed_manifest(report: dict, cfg: dict) -> dict:
    """Record exactly what is installed in the bound target (<install root>/installed_manifest.json)."""
    manifest = make_manifest(collect_pack_files(True), report, cfg)
    out = hod_paths.install_root(TARGET) / "installed_manifest.json"
    out.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"[{TARGET}] installed_manifest.json -> v{manifest['mod_version']} "
          f"(Sync Hash {manifest['pack_hash_short']}, {manifest['file_count']} files)")
    return manifest


def _write_update_feed(pack_files, manifest_json: str, report: dict, out_zip: Path, update_ps1_text: str) -> Path:
    pack_hash_short = json.loads(manifest_json)["pack_hash_short"]
    has_exe = any(arc == EXE_ARC for _, arc, _ in pack_files)
    exe_path = next((p for p, arc, _ in pack_files if arc == EXE_ARC), None)

    # 2. Cloud Delta Update Feed: dist/update_feed/
    if UPDATE_FEED_DIR.exists():
        shutil.rmtree(UPDATE_FEED_DIR)
    feed_files_dir = UPDATE_FEED_DIR / "files"
    feed_files_dir.mkdir(parents=True, exist_ok=True)

    (UPDATE_FEED_DIR / "manifest_sha256.json").write_text(manifest_json, encoding="utf-8")

    # Split data-only patch zip (~500 KB, NO exe!) for fast GitHub Releases / R2 updates
    data_patch_zip = UPDATE_FEED_DIR / "HoD_DataPatch.zip"
    with zipfile.ZipFile(data_patch_zip, "w", compression=zipfile.ZIP_DEFLATED) as dzf:
        for cur_path, arc, _ in pack_files:
            if arc == "game_bin/harmonyrecomp.exe":
                continue
            dzf.write(cur_path, arc)
        dzf.writestr("manifest_sha256.json", manifest_json)
        if update_ps1_text:
            dzf.writestr("update_mod.ps1", update_ps1_text)

    # Mirror individual files under dist/update_feed/files/ for static bucket delta pulls
    for cur_path, arc, _ in pack_files:
        dst_f = feed_files_dir / Path(*arc.split("/"))
        dst_f.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(cur_path, dst_f)

    exe_mb = 0.0
    if has_exe:
        shutil.copy2(exe_path, UPDATE_FEED_DIR / "harmonyrecomp.exe")
        exe_mb = exe_path.stat().st_size / (1024 * 1024)

    data_patch_kb = max(1, int(round(data_patch_zip.stat().st_size / 1024)))
    (UPDATE_FEED_DIR / "HOW_TO_PUBLISH.md").write_text(
        _render_how_to_publish(pack_hash_short, str(report.get("mod_version", "2.4.0")), data_patch_kb, exe_mb),
        encoding="utf-8",
    )

    print(
        f"Packaged {len(pack_files)} file(s) (exe={'yes' if has_exe else 'no'}) -> {out_zip.name} "
        f"({out_zip.stat().st_size:,} bytes, Sync Hash: {pack_hash_short}) + "
        f"update_feed/ (HoD_DataPatch.zip={data_patch_kb:,} KB)"
    )
    return out_zip


def main() -> None:
    cfg = load_config()
    ap = argparse.ArgumentParser(description="Build & package Unified 4-Tier HarmonyRecomp Expansion Mod")
    ap.add_argument("--target", choices=hod_paths.TARGETS, default="sandbox",
                    help="Install to build into (default: sandbox). stable needs --allow-stable.")
    ap.add_argument("--allow-stable", action="store_true",
                    help="Permit writing the stable install (publish_release.py passes this)")
    ap.add_argument("--reset", action="store_true", help="Restore the target's data back to pristine vanilla")
    ap.add_argument("--build", action="store_true", help="Build unified 4-tier mod data from vanilla_backup/")
    ap.add_argument("--exe", action="store_true", help="Install the freshly compiled harmonyrecomp.exe into the target")
    ap.add_argument("--package", action="store_true", help="Package unified mod + exe into dist/HoD_ModPack.zip (stable only)")
    ap.add_argument("--no-exe", action="store_true", help="Omit harmonyrecomp.exe when packaging (data-only zip)")
    args = ap.parse_args()

    if not any((args.reset, args.build, args.exe, args.package)):
        ap.print_help()
        return
    if args.target == "stable" and not args.allow_stable:
        raise SystemExit(
            "[ERROR] Refusing to write the stable install. Test builds go to the sandbox (the default).\n"
            "        Stable is only written by publish_release.py, or by 'installs.bat restore'."
        )
    if args.package and args.target != "stable":
        raise SystemExit("[ERROR] --package only packages the stable install (dist/ is what friends download).")
    bind_target(args.target)
    hod_paths.require_install(args.target)
    print(f"=== Target: {args.target} ({hod_paths.install_root(args.target)}) ===")

    if args.reset:
        reset_to_vanilla()
        write_installed_manifest({}, cfg)
        return

    report = {}
    if args.build:
        report = build_mod(cfg)
    if args.exe:
        install_built_exe()
    if not report and REPORT_PATH.exists():
        report = json.loads(REPORT_PATH.read_text(encoding="utf-8"))
    write_installed_manifest(report, cfg)
    if args.package:
        package_mod(report, cfg=cfg, include_exe=not args.no_exe)


if __name__ == "__main__":
    main()
