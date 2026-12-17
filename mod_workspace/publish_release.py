#!/usr/bin/env python3
"""
One-Click GitHub Release Publisher for Castlevania: Harmony of Despair Expansion Mod.

Automatically:
  1. Rebuilds & verifies the mod pack + delta update feed (unless --skip-build).
  2. Ensures the target GitHub repository has an initial README.md commit on main.
  3. Creates or updates the GitHub Release `v<mod_version>` with:
       - manifest_sha256.json   (~7 KB, checked on every launch)
       - HoD_DataPatch.zip      (~159 KB, fast data-only delta updates)
       - harmonyrecomp.exe      (~11 MB, downloaded ONLY when exe changes)
       - HoD_ModPack.zip        (~11.7 MB, one-time installer for brand-new friends)

Friends never need a new zip forwarded again — their launch_modded.bat automatically
pulls the latest delta update from:
  https://github.com/<owner>/<repo>/releases/latest/download
"""

from __future__ import annotations

import argparse
import base64
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

MOD_ROOT = Path(__file__).resolve().parent.parent
WORKSPACE = MOD_ROOT / "mod_workspace"
CONFIG_PATH = WORKSPACE / "mod_config.json"
DIST_DIR = MOD_ROOT / "dist"
FEED_DIR = DIST_DIR / "update_feed"


def find_gh() -> str:
    found = shutil.which("gh")
    if found:
        return found
    for cand in (
        Path(r"C:\Program Files\GitHub CLI\gh.exe"),
        Path.home() / r"AppData\Local\Programs\GitHub CLI\bin\gh.exe",
        Path.home() / r"AppData\Local\Programs\GitHub CLI\gh.exe",
    ):
        if cand.exists():
            return str(cand)
    raise SystemExit(
        "[ERROR] GitHub CLI (gh) not found. Install it with: winget install --id GitHub.cli"
    )


def parse_repo(feed_url: str, override: str) -> str:
    if override:
        return override.strip()
    m = re.search(r"github\.com/([^/]+/[^/]+)/", feed_url)
    if m:
        return m.group(1)
    raise SystemExit(
        "[ERROR] Could not determine GitHub owner/repo from updater.feed_url in mod_config.json.\n"
        "        Pass --repo Owner/Repo or set updater.feed_url to https://github.com/Owner/Repo/releases/latest/download"
    )


def run_cmd(cmd: list[str], check: bool = True) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, check=check)


def ensure_readme(gh: str, repo: str, version: str, pack_hash: str) -> None:
    """Create or refresh a minimal README.md on main so GitHub Releases can tag cleanly."""
    readme = f"""# Castlevania: Harmony of Despair — 4-Tier Expansion Mod

Cloud auto-update feed & release host for the HarmonyRecomp v0.6.0 Unified 4-Tier Expansion Mod (**Normal → Hard → Hard+ → Legend**).

- **Latest Version:** `v{version}`
- **Co-op Sync Hash:** `{pack_hash}`
- **One-Time Friend Installer:** [Download HoD_ModPack.zip](https://github.com/{repo}/releases/latest/download/HoD_ModPack.zip)
- **Auto-Updater Feed URL:** `https://github.com/{repo}/releases/latest/download`

### First-Time Friend Install
1. Copy your working HarmonyRecomp v0.6.0 folder into a separate modded folder (keep vanilla untouched!).
2. Download and extract **`HoD_ModPack.zip`** from the latest release and run **`install_mod.bat`**.
3. Always launch via **`launch_modded.bat`** — future updates automatically delta-download before the game starts!
"""
    # Check if README.md already exists (to grab its sha for update or skip)
    probe = subprocess.run(
        [gh, "api", f"repos/{repo}/contents/README.md"],
        capture_output=True,
        text=True,
    )
    if probe.returncode == 0:
        # main now holds the mod's source (pushed with git), so README.md is maintained in the repo.
        # Rewriting it through the API would put origin/main ahead of the local checkout.
        return
    b64 = base64.b64encode(readme.encode("utf-8")).decode("ascii")
    payload = {
        "message": f"Update README for v{version} ({pack_hash})",
        "content": b64,
        "branch": "main",
    }
    if probe.returncode == 0:
        try:
            info = json.loads(probe.stdout)
            if info.get("sha"):
                payload["sha"] = info["sha"]
        except json.JSONDecodeError:
            pass
    else:
        payload["message"] = f"Initialize release host repo for v{version}"

    res = subprocess.run(
        [gh, "api", "--method", "PUT", f"repos/{repo}/contents/README.md", "--input", "-"],
        input=json.dumps(payload),
        capture_output=True,
        text=True,
    )
    if res.returncode != 0:
        raise SystemExit(f"[ERROR] Failed to update README.md on {repo}:\n{res.stderr or res.stdout}")


def main() -> None:
    ap = argparse.ArgumentParser(description="Build, verify, and publish Expansion Mod to GitHub Releases")
    ap.add_argument("--repo", default="", help="Override GitHub repo (Owner/Repo)")
    ap.add_argument("--tag", default="", help="Override release tag (default: v<mod_version>)")
    ap.add_argument("--skip-build", action="store_true", help="Publish existing dist/ artifacts without rebuilding")
    args = ap.parse_args()

    cfg = json.loads(CONFIG_PATH.read_text(encoding="utf-8"))
    version = str(cfg.get("mod_version", "2.3.0"))
    feed_url = str(cfg.get("updater", {}).get("feed_url", ""))
    repo = parse_repo(feed_url, args.repo)
    tag = args.tag or f"v{version}"

    gh = find_gh()

    # Check GitHub auth first
    auth = subprocess.run([gh, "auth", "status"], capture_output=True, text=True)
    if auth.returncode != 0:
        raise SystemExit(
            "[ERROR] GitHub CLI is not signed in yet.\n"
            "        Run:  gh auth login --web -h github.com -p https\n"
            "        Then re-run publish_update.bat!"
        )

    if not args.skip_build:
        print(f"=== Step 1/3: Building & verifying v{version} ===")
        run_cmd([sys.executable, str(WORKSPACE / "build_mod.py"), "--build", "--package"])
        run_cmd([sys.executable, str(WORKSPACE / "tools" / "verify_mod.py")])

    manifest = json.loads((FEED_DIR / "manifest_sha256.json").read_text(encoding="utf-8"))
    pack_hash = manifest["pack_hash_short"]
    data_kb = max(1, round((FEED_DIR / "HoD_DataPatch.zip").stat().st_size / 1024))
    assets = [
        FEED_DIR / "manifest_sha256.json",
        FEED_DIR / "HoD_DataPatch.zip",
        FEED_DIR / "harmonyrecomp.exe",
        DIST_DIR / "HoD_ModPack.zip",
    ]
    for a in assets:
        if not a.exists():
            raise SystemExit(f"[ERROR] Missing release artifact: {a}")

    print(f"\n=== Step 2/3: Updating {repo} README ===")
    ensure_readme(gh, repo, version, pack_hash)

    changelog = [str(x).strip() for x in cfg.get("changelog", []) if str(x).strip()]
    changelog_md = ""
    if changelog:
        changelog_md = "\n### What's New\n" + "\n".join(f"- {line}" for line in changelog) + "\n"

    notes = (
        f"## Castlevania HoD 4-Tier Expansion Mod `v{version}`\n"
        f"{changelog_md}\n"
        f"- **Co-op Sync Hash:** `{pack_hash}`\n"
        f"- **Delta Data Patch (`HoD_DataPatch.zip`):** `{data_kb:,} KB` *(auto-downloaded by `launch_modded.bat`)*\n"
        f"- **One-Time Friend Installer:** Download **`HoD_ModPack.zip`**, extract, and run `install_mod.bat`.\n"
        f"- **Existing Friends:** Just open **`launch_modded.bat`** (or `update_mod.bat`) — it updates automatically!\n"
    )

    print(f"\n=== Step 3/3: Publishing GitHub Release {tag} to {repo} ===")
    exists = subprocess.run(
        [gh, "release", "view", tag, "--repo", repo],
        capture_output=True,
        text=True,
    )
    if exists.returncode == 0:
        print(f"Release {tag} already exists -> uploading/replacing assets (--clobber)...")
        run_cmd(
            [gh, "release", "upload", tag, "--repo", repo, "--clobber", *[str(a) for a in assets]]
        )
        run_cmd(
            [
                gh, "release", "edit", tag, "--repo", repo,
                "--title", f"Expansion Mod v{version} ({pack_hash})",
                "--notes", notes,
                "--latest",
            ]
        )
    else:
        run_cmd(
            [
                gh, "release", "create", tag,
                "--repo", repo,
                "--target", "main",
                "--title", f"Expansion Mod v{version} ({pack_hash})",
                "--notes", notes,
                "--latest",
                *[str(a) for a in assets],
            ]
        )

    print("\n============================================================================")
    print(f" PUBLISHED v{version} (Sync Hash: {pack_hash}) TO https://github.com/{repo}")
    print(f" One-time friend download : https://github.com/{repo}/releases/latest/download/HoD_ModPack.zip")
    print(f" Auto-updater feed URL    : https://github.com/{repo}/releases/latest/download")
    print("============================================================================")


if __name__ == "__main__":
    main()
