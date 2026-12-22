#!/usr/bin/env python3
"""
One-Click GitHub Release Publisher for Castlevania: Harmony of Despair Expansion Mod.

Ships ONLY what was tested in the sandbox:
  1. Requires the sandbox to hold this version (files match its manifest) and to have been launched
     since its exe was installed; requires committed source, and pushes it.
  2. Snapshots stable (restore point), then promotes the sandbox build into stable byte for byte,
     packages it and runs verify_mod.py.
  3. Creates or updates the GitHub Release `v<mod_version>`, tagged at the exact source commit:
       - manifest_sha256.json   (~7 KB, checked on every launch)
       - HoD_DataPatch.zip      (~159 KB, fast data-only delta updates)
       - harmonyrecomp.exe      (~48 MB, downloaded ONLY when exe changes)
       - HoD_ModPack.zip        (~12 MB, one-time installer for brand-new friends)
  4. Snapshots the new stable as the release's restore point.

  --rollback vX.Y.Z makes an older release the latest, so friends' updaters move back to it.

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
if str(WORKSPACE) not in sys.path:
    sys.path.insert(0, str(WORKSPACE))
import hod_paths  # noqa: E402
import installs  # noqa: E402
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


def git(*cmd: str) -> str:
    return subprocess.run(["git", "-C", str(MOD_ROOT), *cmd], check=True, capture_output=True, text=True).stdout.strip()


def require_clean_pushed_source() -> str:
    """The release tag must point at the exact source that built it."""
    dirty = git("status", "--porcelain")
    if dirty:
        raise SystemExit("[ERROR] Uncommitted changes in the repo. Commit them first:\n" + dirty)
    git("push", "origin", "HEAD:main")
    return git("rev-parse", "HEAD")


def require_sandbox_tested(version: str) -> None:
    """Only a build that is installed in the sandbox AND was launched there can ship."""
    sb = installs.read_manifest("sandbox")
    if not sb:
        raise SystemExit("[ERROR] No sandbox build. Build and test it first:  build_mod.py --build --exe")
    if str(sb.get("mod_version")) != version:
        raise SystemExit(f"[ERROR] Sandbox holds v{sb.get('mod_version')}, but mod_config.json says v{version}. "
                         "Rebuild the sandbox (build_mod.py --build --exe) and test it.")
    installs.verify_install("sandbox")
    exe = hod_paths.game_dir("sandbox") / "harmonyrecomp.exe"
    logs = sorted((hod_paths.game_dir("sandbox") / "logs").glob("harmonyrecomp_*.log"),
                  key=lambda p: p.stat().st_mtime)
    ran = [p for p in logs if p.stat().st_mtime > exe.stat().st_mtime
           and f"Expansion v{version} active" in p.read_text(encoding="utf-8", errors="replace")]
    if not ran:
        raise SystemExit(f"[ERROR] The sandbox build of v{version} was never launched (no sandbox log since the "
                         "exe was installed). Play-test it with launch_sandbox.bat first.")
    print(f"[OK] Sandbox v{version} ({sb['pack_hash_short']}) verified and was run ({ran[-1].name}).")


def refresh_patch_notes(version: str) -> None:
    """Regenerate PATCH_NOTES.md from the published releases and push it (only that file)."""
    gen = Path(__file__).resolve().parent / "tools" / "gen_patch_notes.py"
    res = subprocess.run([sys.executable, str(gen)], capture_output=True, text=True)
    if res.returncode != 0:
        print(f"[WARN] Patch notes not refreshed: {res.stderr or res.stdout}")
        return
    if not git("status", "--porcelain", "--", "PATCH_NOTES.md"):
        print("[OK] PATCH_NOTES.md already up to date")
        return
    git("add", "--", "PATCH_NOTES.md")
    git("commit", "-m", f"Patch notes for v{version}", "--", "PATCH_NOTES.md")
    git("push", "origin", "HEAD:main")
    print("[OK] PATCH_NOTES.md updated and pushed")


def rollback(gh: str, repo: str, tag: str) -> None:
    """Emergency lever: make an older release 'latest' so friends' auto-updaters move back to it."""
    run_cmd([gh, "release", "view", tag, "--repo", repo])
    run_cmd([gh, "release", "edit", tag, "--repo", repo, "--latest"])
    print(f"[OK] {tag} is now the latest release; friends get it on their next launch_modded.bat.")
    print("     Your own stable install:  installs.bat restore " + tag + "   (fetch it first: installs.bat fetch " + tag + ")")


def main() -> None:
    ap = argparse.ArgumentParser(description="Promote the tested sandbox build to stable and publish it")
    ap.add_argument("--repo", default="", help="Override GitHub repo (Owner/Repo)")
    ap.add_argument("--tag", default="", help="Override release tag (default: v<mod_version>)")
    ap.add_argument("--skip-sandbox-check", action="store_true",
                    help="DANGEROUS: publish even if this build wasn't installed and run in the sandbox")
    ap.add_argument("--rollback", default="", metavar="TAG",
                    help="Make an older release (e.g. v2.9.1) the latest so friends roll back to it")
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

    if args.rollback:
        rollback(gh, repo, args.rollback)
        return

    print(f"=== Step 1/4: Checking the sandbox build of v{version} ===")
    if args.skip_sandbox_check:
        print("[WARN] --skip-sandbox-check: publishing without proof this build was tested!")
        installs.verify_install("sandbox")
    else:
        require_sandbox_tested(version)
    head = require_clean_pushed_source()

    print(f"\n=== Step 2/4: Promoting sandbox -> stable, packaging & verifying v{version} ===")
    installs.promote()  # snapshots stable first, then copies the exact tested bytes
    run_cmd([sys.executable, str(WORKSPACE / "build_mod.py"), "--target", "stable", "--allow-stable", "--package"])
    run_cmd([sys.executable, str(WORKSPACE / "tools" / "verify_mod.py"), "--target", "stable"])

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

    ensure_readme(gh, repo, version, pack_hash)  # only creates one if the repo has none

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
        f"- **All patch notes:** https://github.com/{repo}/blob/main/PATCH_NOTES.md\n"
    )

    # Through a file: the whole changelog is longer than a Windows command line may be (32,767 characters).
    notes_file = DIST_DIR / "release_notes.md"
    notes_file.write_text(notes, encoding="utf-8")

    print(f"\n=== Step 3/4: Publishing GitHub Release {tag} to {repo} (source {head[:10]}) ===")
    exists = subprocess.run(
        [gh, "release", "view", tag, "--repo", repo],
        capture_output=True,
        text=True,
    )
    if exists.returncode == 0:
        print(f"Release {tag} already exists -> uploading/replacing assets (--clobber)...")
        print(f"[NOTE] The existing tag {tag} is not moved; bump mod_version for a new release instead.")
        run_cmd(
            [gh, "release", "upload", tag, "--repo", repo, "--clobber", *[str(a) for a in assets]]
        )
        run_cmd(
            [
                gh, "release", "edit", tag, "--repo", repo,
                "--title", f"Expansion Mod v{version} ({pack_hash})",
                "--notes-file", str(notes_file),
                "--latest",
            ]
        )
    else:
        run_cmd(
            [
                gh, "release", "create", tag,
                "--repo", repo,
                "--target", head,
                "--title", f"Expansion Mod v{version} ({pack_hash})",
                "--notes-file", str(notes_file),
                "--latest",
                *[str(a) for a in assets],
            ]
        )

    refresh_patch_notes(version)

    print(f"\n=== Step 4/4: Restore point for {tag} ===")
    installs.snapshot("stable", label="release", release=tag)
    installs.cmd_unpin(None)  # stable follows the latest release (this one)

    print("\n============================================================================")
    print(f" PUBLISHED v{version} (Sync Hash: {pack_hash}) TO https://github.com/{repo}")
    print(f" One-time friend download : https://github.com/{repo}/releases/latest/download/HoD_ModPack.zip")
    print(f" Auto-updater feed URL    : https://github.com/{repo}/releases/latest/download")
    print("============================================================================")


if __name__ == "__main__":
    main()
