#!/usr/bin/env python3
"""Offline test of `balance_lab.py --check` (Sorin's recorded loops against the model).
Its Play(...) call missed the `space` field, so every --check run stopped with a TypeError before printing a row.
No game files needed: the kit comes from the C++ headers, the recording is made up here.
  python mod_workspace/tools/tests/balance_lab_check_test.py"""
import contextlib
import io
import json
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import balance_lab as L  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    if not ok:
        fails += 1
        print(f"FAIL  {what}")


# A made-up recording in balance_probe.json's shape: one plain swing for the ATK, then both draw loops.
swing = {"id": 1, "t": 0.0, "dmg": 100}
draws = [{"id": 2, "t": 0.5 * k, "dmg": 100} for k in range(8)]
recording = {
    "Sorin#170": {"mash_X": {"attacks": [swing]},
                  "mash_perfect": {"secs": 6.0, "attacks": draws},
                  "mash_draw": {"secs": 6.0, "attacks": draws}},
    "Soma#1": {"mash_X": {"attacks": [swing]}},  # not Sorin: skipped
}
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "balance_probe.json"
    path.write_text(json.dumps(recording), encoding="utf-8")
    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out):
            bad = L.check(L.read_kit(), path)
    except TypeError as e:
        check(False, f"check() stopped: {e}")
        bad = None
    rows = [line for line in out.getvalue().splitlines() if line.startswith("Sorin#170")]
    check(isinstance(bad, int) and bad >= 0, f"check() returns a count of loops off by too much (got {bad!r})")
    check(len(rows) == 2, f"one row per recorded loop (got {len(rows)}: {rows})")
    check(not any("Soma" in line for line in out.getvalue().splitlines()), "only Sorin's loops are compared")

# The recording's boss stands still: in check() every hit connects, whatever the share.
check(L.connects(0.37, L.Play(1, 1, 1, 1e9, 1.0, 0.03, 0.30, space=0.0)) == 1.0, "space 0 = every hit connects")

print("balance_lab_check_test:", "PASS" if not fails else f"{fails} FAIL")
sys.exit(1 if fails else 0)
