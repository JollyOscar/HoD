#!/usr/bin/env python3
"""Offline test of tools/gen_patch_notes.py (PATCH_NOTES.md from the published releases) on
made-up releases. No network, no gh:  python mod_workspace/tools/tests/patch_notes_test.py"""
import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import gen_patch_notes as G  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    print(f"{'PASS' if ok else 'FAIL'}  {what}")
    if not ok:
        fails += 1


def rel(tag: str, date: str, lines, sync: str = "", draft: bool = False) -> dict:
    body = "Intro text\n\n### What's New\n" + "".join(f"- {ln}\n" for ln in lines)
    if sync:
        body += f"\n**Co-op Sync Hash:** `{sync}`\n"
    return {"tag_name": tag, "published_at": f"{date}T12:00:00Z", "body": body, "draft": draft,
            "html_url": f"https://github.com/{G.REPO}/releases/tag/{tag}"}


# ---- gh api --paginate output: arrays back to back, bodies that hold "] [" and "]["
pages = [[rel("v3.0.1", "2026-10-01", ["NEW: keys [F5] [F6] and [link][ref]"])],
         [rel("v3.0.2", "2026-10-05", ["FIX: x"]), rel("v3.0.3", "2026-10-09", ["FIX: y"], draft=True)]]
out = "".join(json.dumps(p) for p in pages)
check([r["tag_name"] for r in G.parse_pages(out)] == ["v3.0.1", "v3.0.2", "v3.0.3"], "pages read one after the other")
check([r["tag_name"] for r in G.parse_pages("\n".join(json.dumps(p, indent=1) for p in pages) + "\n")]
      == ["v3.0.1", "v3.0.2", "v3.0.3"], "...with whitespace between pages")
check(G.parse_pages("") == [] and G.parse_pages("[]") == [], "no releases")

# ---- one release's notes
check(G.whats_new("### What's New\n- a\n-b\n  - c\n- d \n") == ["a", "d"], "only top-level '- ' lines of What's New")
check(G.whats_new("no section\n- a") == [], "no What's New section, no notes")
check(G.sync_hash("**Co-op Sync Hash:** `ABC123`") == "ABC123" and G.sync_hash("none") == "", "sync hash")
check(G.version_of("v3.2.11") == "3.2.11" and G.version_of("3.2.11") == "3.2.11", "version of a tag")

whole = rel("v3.2.11", "2026-12-20", ["NEW (v3.2.11): wide screen", "NEW (v3.2.1): old", "FIX (v3.2.110): not this"])
check(G.release_notes(whole, set()) == ["NEW (v3.2.11): wide screen"], "tagged lines: only this version's (v3.2.1 and v3.2.110 are others)")
old = rel("v2.0", "2026-01-01", ["NEW: a", "NEW: b", "**Co-op Sync Hash:** x", "Netplay build tag bumped", "Includes exe",
                                 G.REWORDED[0] + " more words"])
check(G.release_notes(old, {"NEW: a"}) == ["NEW: b"], "untagged: new lines only, boilerplate and re-wordings left out")

check(G.format_line("NEW (v3.2.11): wide screen") == "- **New:** wide screen", "NEW (vX) label")
check(G.format_line("FIXED (#145): lobby") == "- **Fix:** lobby", "FIXED (#PR) label")
check(G.format_line("HARDENED: saves") == "- **Fix:** saves", "HARDENED counts as a fix")
check(G.format_line("BALANCE (v3.1) (#12): Legend") == "- **Balance:** Legend", "version and PR both")
check(G.format_line("Plain line") == "- Plain line", "no label")
check(G.format_line("NEWS: not a label") == "- NEWS: not a label", "a word that only starts like a label")

# ---- the whole file
rels = [rel("v3.0.1", "2026-10-01", ["NEW: first"], sync="AAA111"),
        rel("v3.0.2", "2026-10-05", ["NEW: first", "FIX: second"]),
        rel("v3.0.3", "2026-10-09", ["NEW: first", "FIX: second"])]
md = G.render(rels)
check(md.startswith("# Patch Notes") and "Latest: **v3.0.3**" in md, "title and latest release")
check(md.index("## v3.0.3") < md.index("## v3.0.2") < md.index("## v3.0.1"), "newest release first")
sec2 = md[md.index("## v3.0.2"):md.index("## v3.0.1")]
check("- **Fix:** second" in sec2 and "first" not in sec2, "a release shows what it added")
sec3 = md[md.index("## v3.0.3"):md.index("## v3.0.2")]
check("No patch notes were published" in sec3, "a release that added nothing says so")
check("Sync hash `AAA111`" in md and md.count("Sync hash") == 1, "sync hash when published")
check(md.endswith("\n") and not md.endswith("\n\n"), "one newline at the end")
check(G.render([]).count("## ") == 0 and "Latest: **?**" in G.render([]), "no releases")

print(f"\n{fails} failed" if fails else "\nall patch notes checks passed")
sys.exit(1 if fails else 0)
