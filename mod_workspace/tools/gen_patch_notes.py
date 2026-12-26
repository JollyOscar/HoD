"""Write PATCH_NOTES.md (repo root): every published release, newest first.

Notes come only from what was published on GitHub. Each release body holds the whole changelog
as it stood then, so a release's notes are:
  * the changelog lines tagged "(vX.Y.Z)" with its own version, or, for older untagged releases,
  * the lines that weren't in the previous release, minus boilerplate and re-worded repeats.

    python mod_workspace/tools/gen_patch_notes.py            # fetch releases with gh, write the file
    python mod_workspace/tools/gen_patch_notes.py --check    # exit 1 if the file is out of date
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = "JollyOscar/HoD"
ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "PATCH_NOTES.md"

# Release-page boilerplate, not changes.
BOILERPLATE = re.compile(
    r"^\*\*(Co-op Sync Hash|Delta Data Patch|One-Time Friend Installer|Existing Friends)"
    r"|^Netplay build tag bumped"
    r"|^Includes ",
)

# Untagged lines in old releases that only re-word an earlier release's note (matched by prefix).
REWORDED = (
    "Co-op Blue Chest Dupe Consistency: Classic 200ms / Generous 350ms / Always Share modes (F6",
    "High-FPS Tech Consistency (90-240+ FPS): BDC/Ledge-Cancel buffer",
    "Smart F7 30-FPS Glitch Toggle + auto-hiding launcher CMD",
    "Charlotte Dive Kick (Down+Jump after Double Jump): active foot attack hitbox",
    "Co-op Blue Chest Dupe Consistency (200ms / 350ms / Always Share) with full register-safe",
    "NEW: Modular F6 Settings Menu ([X] close button",
    "FIXED: Unicode song filename & install-path crashes",
    "NEW: Room-Tied Precision Jukebox Sync (exact native",
    "NEW: Mid-Stage Restart Current Stage, Mid-Stage Return Everyone to Lobby, and Post-Boss",
)

KIND = re.compile(r"^(NEW|FIX|FIXED|HOTFIX|BALANCE|CHANGE|HARDENED)\b(?:\s*\([^)]*\))?\s*(?:\(#\d+\))?\s*:\s*")
KIND_LABEL = {
    "NEW": "New", "FIX": "Fix", "FIXED": "Fix", "HOTFIX": "Hotfix",
    "BALANCE": "Balance", "CHANGE": "Change", "HARDENED": "Fix",
}


def fetch_releases() -> list[dict]:
    gh = shutil.which("gh") or "gh"
    out = subprocess.run(
        [gh, "api", f"repos/{REPO}/releases", "--paginate"],
        check=True, capture_output=True, text=True, encoding="utf-8",
    ).stdout
    rels = [r for r in parse_pages(out) if not r.get("draft")]
    return sorted(rels, key=lambda r: r["published_at"])


def parse_pages(out: str) -> list[dict]:
    """`gh api --paginate` prints one JSON array per page, back to back ("][").
    Decoded one array after the other: splitting the text on "][" would also split a release
    body that holds "] [" or "][" (key names like [F5] [F6], Markdown links) and crash."""
    dec = json.JSONDecoder()
    rels: list[dict] = []
    pos = 0
    while True:
        while pos < len(out) and out[pos].isspace():
            pos += 1
        if pos >= len(out):
            return rels
        page, pos = dec.raw_decode(out, pos)
        rels.extend(page)


def whats_new(body: str) -> list[str]:
    if "### What's New" not in body:
        return []
    part = body.split("### What's New", 1)[1]
    return [ln[2:].strip() for ln in part.splitlines() if ln.startswith("- ")]


def sync_hash(body: str) -> str:
    m = re.search(r"Co-op Sync Hash:\*\*\s*`([0-9A-F]+)`", body)
    return m.group(1) if m else ""


def version_of(tag: str) -> str:
    return tag[1:] if tag.startswith("v") else tag


def release_notes(rel: dict, prev_lines: set[str]) -> list[str]:
    lines = whats_new(rel.get("body") or "")
    ver = version_of(rel["tag_name"])
    tagged = [ln for ln in lines if f"(v{ver})" in ln]
    if tagged:
        return tagged
    out = []
    for ln in lines:
        if ln in prev_lines or BOILERPLATE.search(ln) or ln.startswith(REWORDED):
            continue
        out.append(ln)
    return out


def format_line(ln: str) -> str:
    m = KIND.match(ln)
    if m:
        label = KIND_LABEL.get(m.group(1), m.group(1).title())
        return f"- **{label}:** {ln[m.end():].strip()}"
    return f"- {ln}"


def render(rels: list[dict]) -> str:
    sections = []
    prev: set[str] = set()
    for rel in rels:
        notes = release_notes(rel, prev)
        prev = set(whats_new(rel.get("body") or ""))
        sections.append((rel, notes))

    latest = rels[-1]["tag_name"] if rels else "?"
    out = [
        "# Patch Notes: Castlevania HoD Expansion Mod",
        "",
        f"Latest: **{latest}**. Newest release first. Every note is the text published with that release on GitHub.",
        "",
        "**Updating:** open `launch_modded.bat` as usual; it updates before the game starts. Everyone in a co-op room needs",
        "the same version: different versions can't join each other.",
        "",
        f"New install: download [HoD_ModPack.zip](https://github.com/{REPO}/releases/latest/download/HoD_ModPack.zip),"
        " extract it and run `install_mod.bat`.",
        "",
    ]
    for rel, notes in reversed(sections):
        date = rel["published_at"][:10]
        h = sync_hash(rel.get("body") or "")
        out.append(f"## {rel['tag_name']} ({date})")
        out.append("")
        if notes:
            out.extend(format_line(n) for n in notes)
        else:
            out.append("- No patch notes were published for this release.")
        out.append("")
        meta = f"[Release page]({rel['html_url']})"
        if h:
            meta = f"Sync hash `{h}` · " + meta
        out.append(meta)
        out.append("")
    return "\n".join(out).rstrip() + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="exit 1 if PATCH_NOTES.md is out of date")
    args = ap.parse_args()
    text = render(fetch_releases())
    if args.check:
        same = OUT.exists() and OUT.read_text(encoding="utf-8") == text
        print("PATCH_NOTES.md is up to date" if same else "PATCH_NOTES.md is out of date")
        return 0 if same else 1
    with OUT.open("w", encoding="utf-8", newline="\n") as f:  # write_text(newline=) is 3.10+
        f.write(text)
    print(f"Wrote {OUT} ({text.count(chr(10) + '## ')} releases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
