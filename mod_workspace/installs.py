#!/usr/bin/env python3
"""Sandbox install, restore points and promotion for the HoD Expansion Mod.

Two installs live under the mod root (see hod_paths.py):
  stable   game/ + user_data/                  what you play with friends
  sandbox  sandbox/game + sandbox/user_data    where every test build goes; never auto-updates

Commands (run from anywhere; the .bat wrappers in the mod root call this):
  status                          both installs: version, sync hash, exe, running?, updater pin
  sandbox-create [--force]        fresh sandbox copied from stable (game, DLC data, saves, settings, music)
  sandbox-sync-save               copy stable's saves + mod settings into the sandbox
  launch [--target sandbox]       start an install's game directly (no auto-update)
  snapshot [--target stable] [--label TEXT] [--release vX.Y.Z]
                                  restore point: every mod file + exe + saves/settings of that install
  list                            list restore points
  restore NAME [--target stable] [--with-save]
                                  put an install back exactly as captured (current state is
                                  snapshotted first, so a restore can itself be undone)
  fetch vX.Y.Z                    turn a published GitHub release into a restore point
  promote                         copy the tested sandbox build into stable, byte for byte
                                  (publish_release.py does this; stable is snapshotted first)
  unpin                           stable's auto-updater follows the latest release again
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from datetime import datetime, timezone
from pathlib import Path
from typing import Callable, Dict, List, Optional

WORKSPACE = Path(__file__).resolve().parent
if str(WORKSPACE) not in sys.path:
    sys.path.insert(0, str(WORKSPACE))
import hod_paths  # noqa: E402

ROOT = hod_paths.MOD_ROOT
POINTS = ROOT / "restore_points"
VANILLA = ROOT / "vanilla_backup"
SANDBOX = ROOT / "sandbox"
MOD_CONFIG = WORKSPACE / "mod_config.json"
UPDATER_CONFIG = ROOT / "updater_config.json"
EXE_ARC = "game_bin/harmonyrecomp.exe"
SETTINGS_FILES = ("mod_progress.toml", "mod_extras.toml", "mod_loadouts.toml", "stage_flow.toml", "jukebox.toml", "mod_ui_layout.toml",
                  "mod_cards.toml", "mod_aura.toml", "mod_pity.toml", "mod_saved_palettes.toml", "mod_records.toml",
                  "mod_achievements.toml", "mod_daily.toml", "mod_player_cards.toml", "mod_prestige.toml", "mod_rafe.toml")
PROFILE_DIR_RE = re.compile(r"^[0-9A-F]{16}$")
DLC_CONTENT_DIR = "0000000000000000"


# ---------------------------------------------------------------------------- helpers

def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def arc_path(target: str, arc: str) -> Path:
    if arc.startswith("base_data/"):
        return hod_paths.game_base(target) / Path(*arc[len("base_data/"):].split("/"))
    if arc.startswith("dlc_data/"):
        return hod_paths.user_dlc(target) / Path(*arc[len("dlc_data/"):].split("/"))
    if arc.startswith("game_bin/"):
        return hod_paths.game_dir(target) / Path(*arc[len("game_bin/"):].split("/"))
    raise ValueError(f"unknown archive key {arc!r}")


def vanilla_path(arc: str) -> Optional[Path]:
    for prefix, sub in (("base_data/", "base_data"), ("dlc_data/", "dlc_data")):
        if arc.startswith(prefix):
            p = VANILLA / sub / Path(*arc[len(prefix):].split("/"))
            return p if p.exists() else None
    return None


def read_manifest(target: str) -> Optional[dict]:
    p = hod_paths.install_root(target) / "installed_manifest.json"
    if not p.exists():
        return None
    return json.loads(p.read_text(encoding="utf-8-sig"))


def write_manifest(target: str, manifest: dict) -> None:
    p = hod_paths.install_root(target) / "installed_manifest.json"
    p.write_text(json.dumps(manifest, indent=2), encoding="utf-8")


def running_exes() -> List[str]:
    try:
        out = subprocess.run(
            ["powershell", "-NoProfile", "-Command",
             "Get-Process harmonyrecomp -ErrorAction SilentlyContinue | ForEach-Object { $_.Path }"],
            capture_output=True, text=True, timeout=20,
        ).stdout
    except Exception:
        return []
    return [line.strip().lower() for line in out.splitlines() if line.strip()]


def is_running(target: str) -> bool:
    exe = str(hod_paths.game_dir(target) / "harmonyrecomp.exe").lower()
    return exe in running_exes()


def require_closed(target: str) -> None:
    if is_running(target):
        raise SystemExit(f"[ERROR] The {target} game is running. Close it first.")


def robocopy_mirror(src: Path, dst: Path, exclude_dirs: List[Path] = ()) -> None:
    cmd = ["robocopy", str(src), str(dst), "/MIR", "/R:2", "/W:1", "/NFL", "/NDL", "/NJH", "/NJS", "/NP"]
    if exclude_dirs:
        cmd += ["/XD", *[str(d) for d in exclude_dirs]]
    rc = subprocess.run(cmd).returncode
    if rc >= 8:  # robocopy: 0-7 are success codes
        raise SystemExit(f"[ERROR] robocopy {src} -> {dst} failed (exit {rc})")


def slug(text: str) -> str:
    return re.sub(r"[^A-Za-z0-9._-]+", "-", text).strip("-")[:40]


def load_json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8-sig"))


def release_repo() -> str:
    cfg = load_json(MOD_CONFIG) if MOD_CONFIG.exists() else {}
    feed = str(cfg.get("updater", {}).get("feed_url", ""))
    m = re.search(r"github\.com/([^/]+/[^/]+)/", feed)
    if not m:
        raise SystemExit("[ERROR] mod_config.json updater.feed_url is not a GitHub releases URL")
    return m.group(1)


def copy_user_state(src_root: Path, dst_root: Path) -> List[str]:
    """Saves (profile folders) and the mod's own settings files."""
    copied: List[str] = []
    if not src_root.exists():
        return copied
    for name in SETTINGS_FILES:
        s = src_root / name
        if s.is_file():
            dst_root.mkdir(parents=True, exist_ok=True)
            shutil.copy2(s, dst_root / name)
            copied.append(name)
    for d in src_root.iterdir():
        if d.is_dir() and PROFILE_DIR_RE.match(d.name) and d.name != DLC_CONTENT_DIR:
            if (dst_root / d.name).exists():
                shutil.rmtree(dst_root / d.name)
            shutil.copytree(d, dst_root / d.name)
            copied.append(d.name + "/")
    return copied


# ---------------------------------------------------------------------------- updater pin

def _updater_cfg() -> dict:
    if UPDATER_CONFIG.exists():
        return load_json(UPDATER_CONFIG)
    return {"feed_url": "", "auto_check_on_launch": True, "timeout_seconds": 5}


def _save_updater_cfg(cfg: dict) -> None:
    # utf-8-sig matches what update_mod.ps1 (PowerShell 5.1) writes and reads
    UPDATER_CONFIG.write_text(json.dumps(cfg, indent=2) + "\n", encoding="utf-8-sig")


def latest_feed_url() -> str:
    return f"https://github.com/{release_repo()}/releases/latest/download"


def pin_stable(release: Optional[str]) -> str:
    cfg = _updater_cfg()
    if release:
        cfg["feed_url"] = f"https://github.com/{release_repo()}/releases/download/{release}"
        cfg["auto_check_on_launch"] = True
        msg = f"stable auto-updater pinned to release {release} (it won't upgrade past it)"
    else:
        cfg["auto_check_on_launch"] = False
        msg = "stable auto-updater paused (this state isn't a published release)"
    _save_updater_cfg(cfg)
    return msg


def cmd_unpin(_args) -> None:
    cfg = _updater_cfg()
    cfg["feed_url"] = latest_feed_url()
    cfg["auto_check_on_launch"] = True
    _save_updater_cfg(cfg)
    print(f"[OK] stable auto-updater follows the latest release again ({cfg['feed_url']})")


def pin_status() -> str:
    cfg = _updater_cfg()
    if not cfg.get("auto_check_on_launch", True):
        return "paused (no auto-update)"
    feed = str(cfg.get("feed_url", ""))
    m = re.search(r"/releases/download/([^/]+)$", feed.rstrip("/"))
    return f"pinned to {m.group(1)}" if m else "follows latest release"


# ---------------------------------------------------------------------------- core: apply a file set

def apply_fileset(target: str, files: Dict[str, str], source: Callable[[str], Path], new_manifest: dict) -> None:
    """Make the target's mod files exactly `files` (arc -> sha256), copying each from source(arc).

    Files the current install has but the new set doesn't go back to vanilla, or are removed
    when the mod added them (extra difficulty tiers, loot catalog, ...).
    """
    current = (read_manifest(target) or {}).get("files", {})
    for arc in sorted(set(current) - set(files)):
        dst = arc_path(target, arc)
        van = vanilla_path(arc)
        if van is not None:
            shutil.copy2(van, dst)
            print(f"  vanilla  {arc}")
        elif dst.exists() and arc != EXE_ARC:
            dst.unlink()
            print(f"  removed  {arc}")
    for arc, sha in sorted(files.items()):
        src = source(arc)
        dst = arc_path(target, arc)
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        got = sha256_file(dst)
        if got != sha:
            raise SystemExit(f"[ERROR] {arc}: hash mismatch after copy ({got[:12]} != {sha[:12]}). Install is incomplete!")
    write_manifest(target, new_manifest)


# ---------------------------------------------------------------------------- snapshot / list / restore / fetch

def snapshot(target: str, label: str = "", release: str = "", include_user: bool = True) -> Path:
    hod_paths.require_install(target)
    man = read_manifest(target)
    if not man:
        raise SystemExit(f"[ERROR] {target} has no installed_manifest.json; nothing to snapshot.")
    ts = datetime.now().strftime("%Y%m%d-%H%M%S")
    name = f"{target}_v{man.get('mod_version', '0')}_{ts}" + (f"_{slug(label)}" if label else "")
    d = POINTS / name
    files_dir = d / "files"
    actual: Dict[str, str] = {}
    drift: List[str] = []
    for arc, sha in man["files"].items():
        src = arc_path(target, arc)
        if not src.exists():
            drift.append(f"missing:{arc}")
            continue
        dst = files_dir / Path(*arc.split("/"))
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        actual[arc] = sha256_file(dst)
        if actual[arc] != sha:
            drift.append(arc)
    point_man = dict(man)
    point_man["files"] = actual
    user = copy_user_state(hod_paths.user_root(target), d / "user") if include_user else []
    info = {
        "name": name,
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "source": target,
        "version": man.get("mod_version"),
        "pack_hash_short": man.get("pack_hash_short"),
        "release": release or None,
        "label": label or None,
        "files": len(actual),
        "drift": drift,
        "user_state": user,
    }
    (d / "manifest.json").write_text(json.dumps(point_man, indent=2), encoding="utf-8")
    (d / "info.json").write_text(json.dumps(info, indent=2), encoding="utf-8")
    note = f" ({len(drift)} file(s) differed from the manifest; captured as found)" if drift else ""
    print(f"[OK] Restore point {name}: {len(actual)} files, saves/settings: {len(user)} item(s){note}")
    return d


def cmd_snapshot(args) -> None:
    snapshot(args.target, args.label, args.release)


def all_points() -> List[dict]:
    out = []
    if POINTS.exists():
        for d in sorted(POINTS.iterdir()):
            if (d / "info.json").exists():
                info = load_json(d / "info.json")
                info["_dir"] = d
                out.append(info)
    return out


def cmd_list(_args) -> None:
    pts = all_points()
    if not pts:
        print("No restore points yet. Create one with:  installs.bat snapshot --target stable")
        return
    print(f"{'NAME':58} {'VERSION':9} {'SYNC HASH':13} {'RELEASE':9} SAVES")
    for p in pts:
        print(f"{p['name']:58} {str(p.get('version')):9} {str(p.get('pack_hash_short')):13} "
              f"{str(p.get('release') or '-'):9} {'yes' if p.get('user_state') else 'no'}")


def find_point(name: str) -> Path:
    exact = POINTS / name
    if (exact / "info.json").exists():
        return exact
    hits = [p["_dir"] for p in all_points() if p["name"].startswith(name) or p.get("release") == name]
    if len(hits) == 1:
        return hits[0]
    if not hits:
        raise SystemExit(f"[ERROR] No restore point matches {name!r}. See:  installs.bat list")
    raise SystemExit(f"[ERROR] {name!r} matches {len(hits)} restore points; use the full name.")


def cmd_restore(args) -> None:
    d = find_point(args.name)
    info = load_json(d / "info.json")
    man = load_json(d / "manifest.json")
    target = args.target
    hod_paths.require_install(target)
    require_closed(target)
    print(f"Restoring {target} to {info['name']} (v{info.get('version')}, {info.get('pack_hash_short')})")
    if read_manifest(target):
        snapshot(target, label="auto-before-restore")
    apply_fileset(target, man["files"], lambda arc: d / "files" / Path(*arc.split("/")), man)
    if args.with_save:
        restored = copy_user_state(d / "user", hod_paths.user_root(target))
        print(f"  saves/settings restored: {', '.join(restored) or 'none captured'}")
    if target == "stable":
        print("  " + pin_stable(info.get("release")))
        print("  Undo the pin later with:  installs.bat unpin")
    print(f"[OK] {target} is now v{info.get('version')} ({info.get('pack_hash_short')}).")


def cmd_fetch(args) -> None:
    tag = args.tag if args.tag.startswith("v") else "v" + args.tag
    d = POINTS / f"release_{tag}"
    if (d / "info.json").exists():
        print(f"[OK] Already have {d.name}")
        return
    repo = release_repo()
    with tempfile.TemporaryDirectory() as tmp:
        zpath = Path(tmp) / "HoD_ModPack.zip"
        gh = shutil.which("gh")
        if gh:
            subprocess.run([gh, "release", "download", tag, "-R", repo, "-p", "HoD_ModPack.zip", "-D", tmp],
                           check=True)
        else:
            urllib.request.urlretrieve(f"https://github.com/{repo}/releases/download/{tag}/HoD_ModPack.zip", zpath)
        with zipfile.ZipFile(zpath) as zf:
            man = json.loads(zf.read("manifest_sha256.json").decode("utf-8-sig"))
            for arc, sha in man["files"].items():
                data = zf.read(arc)
                if hashlib.sha256(data).hexdigest() != sha:
                    raise SystemExit(f"[ERROR] {tag} pack is corrupt: {arc}")
                out = d / "files" / Path(*arc.split("/"))
                out.parent.mkdir(parents=True, exist_ok=True)
                out.write_bytes(data)
    (d / "manifest.json").write_text(json.dumps(man, indent=2), encoding="utf-8")
    info = {
        "name": d.name, "created_utc": datetime.now(timezone.utc).isoformat(), "source": "release",
        "version": man.get("mod_version"), "pack_hash_short": man.get("pack_hash_short"), "release": tag,
        "label": "fetched from GitHub", "files": len(man["files"]), "drift": [], "user_state": [],
    }
    (d / "info.json").write_text(json.dumps(info, indent=2), encoding="utf-8")
    print(f"[OK] Restore point {d.name}: {len(man['files'])} files from {repo} release {tag}")


# ---------------------------------------------------------------------------- promote (sandbox -> stable)

def verify_install(target: str) -> dict:
    man = read_manifest(target)
    if not man:
        raise SystemExit(f"[ERROR] {target} has no installed_manifest.json")
    bad = [arc for arc, sha in man["files"].items()
           if not arc_path(target, arc).exists() or sha256_file(arc_path(target, arc)) != sha]
    if bad:
        raise SystemExit(f"[ERROR] {target} files don't match its manifest: {', '.join(bad[:5])}"
                         + (" ..." if len(bad) > 5 else "") + "  (rebuild it with build_mod.py)")
    return man


def promote() -> dict:
    hod_paths.require_install("sandbox")
    man = verify_install("sandbox")
    require_closed("stable")
    if read_manifest("stable"):
        snapshot("stable", label="before-promote")
    print(f"Promoting sandbox v{man['mod_version']} ({man['pack_hash_short']}) -> stable")
    apply_fileset("stable", man["files"], lambda arc: arc_path("sandbox", arc), man)
    print(f"[OK] stable now holds the exact sandbox build ({man['file_count']} files).")
    return man


def cmd_promote(_args) -> None:
    promote()


# ---------------------------------------------------------------------------- sandbox management

def _rewrite_sandbox_toml() -> None:
    toml = hod_paths.game_dir("sandbox") / "harmonyrecomp.toml"
    lines = toml.read_text(encoding="utf-8").splitlines() if toml.exists() else []
    want = {
        "game_data_root": hod_paths.game_dir("sandbox") / "assets",
        "user_data_root": hod_paths.user_root("sandbox"),
        "cache_path": hod_paths.user_root("sandbox") / "cache",
    }
    seen = set()
    out = []
    for line in lines:
        key = line.split("=", 1)[0].strip()
        if key in want:
            out.append(f"{key} = '{want[key]}'")  # TOML literal string: backslashes kept as-is
            seen.add(key)
        elif key == "netplay_name":
            m = re.match(r"""netplay_name\s*=\s*["'](.*)["']""", line)
            name = (m.group(1) if m else "") or "Player"
            if not name.endswith("-TEST"):
                name = name[:10] + "-TEST"
            out.append(f'netplay_name = "{name}"')
        else:
            out.append(line)
    for key, val in want.items():
        if key not in seen:
            out.append(f"{key} = '{val}'")
    toml.write_text("\n".join(out) + "\n", encoding="utf-8")


def cmd_sandbox_create(args) -> None:
    hod_paths.require_install("stable")
    if (SANDBOX / "game").exists() and not args.force:
        raise SystemExit("[ERROR] A sandbox already exists. Add --force to replace it with a fresh copy of stable.")
    require_closed("sandbox")
    print("Copying stable -> sandbox (game, DLC data, saves, settings, music) ...")
    robocopy_mirror(ROOT / "game", SANDBOX / "game", [ROOT / "game" / "logs"])
    robocopy_mirror(ROOT / "user_data", SANDBOX / "user_data")
    if (ROOT / "music").exists():
        robocopy_mirror(ROOT / "music", SANDBOX / "music")
    man = read_manifest("stable")
    if man:
        write_manifest("sandbox", man)
    _rewrite_sandbox_toml()
    print(f"[OK] Sandbox ready at {SANDBOX} (copy of stable v{(man or {}).get('mod_version', '?')}).")
    print("     Launch it with launch_sandbox.bat; build into it with build_mod.py (sandbox is the default).")


def cmd_sandbox_sync_save(_args) -> None:
    hod_paths.require_install("sandbox")
    require_closed("sandbox")
    copied = copy_user_state(hod_paths.user_root("stable"), hod_paths.user_root("sandbox"))
    print(f"[OK] Copied stable saves/settings into the sandbox: {', '.join(copied) or 'nothing found'}")


def cmd_launch(args) -> None:
    target = args.target
    hod_paths.require_install(target)
    gd = hod_paths.game_dir(target)
    ur = hod_paths.user_root(target)
    cmd = [str(gd / "harmonyrecomp.exe"), f"--game_data_root={gd / 'assets'}", f"--user_data_root={ur}",
           f"--cache_path={ur / 'cache'}", *args.game_args]
    flags = getattr(subprocess, "DETACHED_PROCESS", 0) | getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0)
    subprocess.Popen(cmd, cwd=str(gd), creationflags=flags, close_fds=True)
    print(f"[OK] Launched {target}: {gd / 'harmonyrecomp.exe'}")


def cmd_status(args) -> None:
    running = running_exes()
    for target in hod_paths.TARGETS:
        root = hod_paths.install_root(target)
        exe = hod_paths.game_dir(target) / "harmonyrecomp.exe"
        if not exe.exists():
            print(f"{target:8} not installed ({root})")
            continue
        man = read_manifest(target) or {}
        state = "RUNNING" if str(exe).lower() in running else "closed"
        print(f"{target:8} v{man.get('mod_version', '?'):8} sync {man.get('pack_hash_short', '?'):12} "
              f"exe {sha256_file(exe)[:12]}  {state}  ({root})")
        if args.verify and man:
            try:
                verify_install(target)
                print(f"{'':8} files match manifest")
            except SystemExit as e:
                print(f"{'':8} {e}")
    print(f"updater  stable {pin_status()}")
    print(f"points   {len(all_points())} restore point(s) in {POINTS}")


# ---------------------------------------------------------------------------- CLI

def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("status")
    p.add_argument("--verify", action="store_true", help="re-hash every mod file against the manifest")
    p.set_defaults(fn=cmd_status)

    p = sub.add_parser("sandbox-create")
    p.add_argument("--force", action="store_true")
    p.set_defaults(fn=cmd_sandbox_create)

    sub.add_parser("sandbox-sync-save").set_defaults(fn=cmd_sandbox_sync_save)

    p = sub.add_parser("launch")
    p.add_argument("--target", choices=hod_paths.TARGETS, default="sandbox")
    p.add_argument("game_args", nargs="*")
    p.set_defaults(fn=cmd_launch)

    p = sub.add_parser("snapshot")
    p.add_argument("--target", choices=hod_paths.TARGETS, default="stable")
    p.add_argument("--label", default="")
    p.add_argument("--release", default="", help="GitHub release tag this state was published as")
    p.set_defaults(fn=cmd_snapshot)

    sub.add_parser("list").set_defaults(fn=cmd_list)

    p = sub.add_parser("restore")
    p.add_argument("name", help="restore point name, unique prefix, or release tag")
    p.add_argument("--target", choices=hod_paths.TARGETS, default="stable")
    p.add_argument("--with-save", action="store_true", help="also put back the saves + mod settings captured")
    p.set_defaults(fn=cmd_restore)

    p = sub.add_parser("fetch")
    p.add_argument("tag")
    p.set_defaults(fn=cmd_fetch)

    sub.add_parser("promote").set_defaults(fn=cmd_promote)
    sub.add_parser("unpin").set_defaults(fn=cmd_unpin)

    args = ap.parse_args()
    args.fn(args)


if __name__ == "__main__":
    main()
