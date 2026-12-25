#!/usr/bin/env python3
"""Offline test of patchers/sorin_techniques.py on a made-up soulset.dat (no game files):
python mod_workspace/tools/tests/sorin_techniques_test.py"""
import os
import struct
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace"))
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
from patchers import sorin_techniques as T  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    if not ok:
        fails += 1
        print(f"FAIL  {what}")


def table(count: int = 90, kind_of_base: int = 1) -> bytes:
    """A SOUL table of `count` records: each holds its id in its text ids and an attack, MP and pool of its own."""
    out = bytearray(struct.pack(">4s4I", b"SOUL", 1, count, 0, 0))
    for i in range(count):
        rec = bytearray(T.REC_SIZE)
        struct.pack_into(">II", rec, 0, i, 1000 + i)
        struct.pack_into(">H", rec, T.KIND_OFF, kind_of_base if i == T.BASE_SOUL else 2)
        struct.pack_into(">hh", rec, T.ATK1_OFF, 6, 36)
        struct.pack_into(">h", rec, T.MP_OFF, 3)
        struct.pack_into(">hH", rec, T.POOL_OFF, 5, 1)
        rec[58] = 0xAB  # a byte nobody touches
        out += rec
    return bytes(out)


def run(env: str, cfg: dict, raw: bytes) -> tuple[dict, bytes]:
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "player" / "soulset.dat"
        path.parent.mkdir()
        path.write_bytes(raw)
        old = os.environ.get("HOD_SORIN_TECH")
        os.environ["HOD_SORIN_TECH"] = env
        try:
            report = T.apply(Path(tmp), cfg)
        finally:
            if old is None:
                os.environ.pop("HOD_SORIN_TECH", None)
            else:
                os.environ["HOD_SORIN_TECH"] = old
        return report, path.read_bytes()


CFG_ON = {"sorin": {"enabled": True, "techniques_test": True}, "custom_gear": {"enabled": True}}
CFG_OFF = {"sorin": {"enabled": True}, "custom_gear": {"enabled": True}}
os.environ.pop("HOD_SORIN", None)

# Off: nothing written, also when Sorin himself is off.
raw = table()
report, out = run("", CFG_OFF, raw)
check(report == {"enabled": False} and out == raw, "off by default")
report, out = run("0", CFG_ON, raw)
check(report == {"enabled": False} and out == raw, "HOD_SORIN_TECH=0 turns it off")
report, out = run("1", {"sorin": {"enabled": False}}, raw)
check(report == {"enabled": False} and out == raw, "needs Sorin")

# On: one inert record per technique at the end.
report, out = run("", CFG_ON, raw)
check(report.get("enabled") is True and report.get("gids") == [1741], f"report {report}")
cnt, sid = struct.unpack_from(">II", out, 8)
check((cnt, sid) == (91, 0), f"count {cnt} start {sid}")
check(out[:8] == raw[:8] and out[12:20 + 90 * T.REC_SIZE] == raw[12:], "the game's souls stay as they were")
rec = out[20 + 90 * T.REC_SIZE:]
base = raw[20 + T.BASE_SOUL * T.REC_SIZE: 20 + (T.BASE_SOUL + 1) * T.REC_SIZE]
check(len(rec) == T.REC_SIZE, "one record")
first = T.text_index()
check(first == 0xF000, f"text index {first:#x} read from the header")
check(struct.unpack_from(">II", rec, 0) == (first, first + 1), "name and description point at the exe's texts")
check(struct.unpack_from(">hh", rec, T.ATK1_OFF) == (0, 0) and struct.unpack_from(">h", rec, T.MP_OFF)[0] == 0, "no attack, no MP")
check(struct.unpack_from(">hH", rec, T.POOL_OFF) == (T.NO_POOL, 0), "in no chest pool")
check(rec[T.KIND_OFF:T.KIND_OFF + 2] == base[T.KIND_OFF:T.KIND_OFF + 2] and rec[58] == 0xAB, "the rest is the base soul's")
check(T.strip(out) == raw and T.strip(raw) == raw, "strip gives the table back")

# Refusals: a passive base soul, a table that isn't where it should end.
try:
    run("1", CFG_ON, table(kind_of_base=2))
    check(False, "passive base soul accepted")
except AssertionError:
    pass
try:
    run("1", CFG_ON, out)  # already has it
    check(False, "appended twice")
except AssertionError:
    pass

print("sorin_techniques: all passed" if not fails else f"{fails} failure(s)")
sys.exit(1 if fails else 0)
