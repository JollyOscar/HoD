#!/usr/bin/env python3
"""Does a new character of the mod change anything for the others? Compares two built installs, one without him, one with him.

    HOD_RAFE=0 python mod_workspace/build_mod.py --build    then copy the sandbox somewhere
    HOD_RAFE=1 python mod_workspace/build_mod.py --build
    python mod_workspace/tools/check_new_character.py <install without him> <install with him> --id 13

An install = a folder with game/ and user_data/. Checked, for every item, chest and character that exists without him:
item records, texts and the roster are the same bytes; every chest's own list, and what every character rolls from it with the random pools,
is the same; who can use what is the same; the loot catalog and the randomizer's classes keep every line. What only he can use is listed."""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(WORKSPACE), str(WORKSPACE / "tools")]
from chest_model import MAGIC_TYPE, ItemModel  # noqa: E402
from patchers.sorin import record_id, split_records  # noqa: E402
from patchers.ssd_editor import SsdFile  # noqa: E402
from txrc_tool import TxrcFile  # noqa: E402

DLC = Path("user_data/0000000000000000/58410A7A/00000002")
NEW_FILES = ("player_dll/", "menu/", "opd/", "hrmod/")


def files(root: Path) -> dict:
    out = {}
    for top in (root / "game/assets/data", root / DLC):
        out |= {str(p.relative_to(root)).replace("\\", "/"): p for p in top.rglob("*") if p.is_file()}
    return out


def is_set(name: str) -> bool:
    """The stage files that are compared chest by chest."""
    return "/stage/" in name and "_set" in name and "stage00" in name


def records(raw: bytes) -> dict:
    count, first = struct.unpack_from(">II", raw, 8)
    size = (len(raw) - 20) // max(count, 1)
    return {first + i: raw[20 + i * size: 20 + (i + 1) * size] for i in range(count)}


def blank(rec: bytes, magic: bytes) -> bool:
    return rec[52:56] == bytes(4) if magic == b"WEPN" else rec[16:20] == bytes(4)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("without", type=Path)
    ap.add_argument("with_him", type=Path)
    ap.add_argument("--id", type=int, default=13)
    a = ap.parse_args()
    off, on = files(a.without), files(a.with_him)
    for root, found in ((a.without, off), (a.with_him, on)):
        if not any(n.endswith("player_default.def") for n in found) or not any(is_set(n) for n in found) or not any(n.startswith(DLC.as_posix()) for n in found):
            raise SystemExit(f"[ERROR] {root} is no built install: an install is a folder with game/ and user_data/")
    models = [ItemModel.from_install(r / "game/assets/data", r / DLC) for r in (a.without, a.with_him)]
    others = [c for c in range(1, 13) if c != a.id]
    his, bad = [], []
    rolls = 0

    def check(ok: bool, what: str) -> None:
        if not ok:
            bad.append(what)

    check(not set(off) - set(on), f"files gone: {sorted(set(off) - set(on))}")
    extra = sorted(set(on) - set(off))
    check(all(any(n in f for n in NEW_FILES) for f in extra), f"unexpected new files: {extra}")
    for name in sorted(set(off) & set(on)):
        x, y = off[name].read_bytes(), on[name].read_bytes()
        if x == y:
            continue
        magic = x[:4]
        if name.endswith("player_default.def"):
            check([r for r in split_records(y) if record_id(r) != a.id] == split_records(x), f"{name}: another character's record")
        elif magic.decode("latin-1") in MAGIC_TYPE:
            old, new = records(x), records(y)
            for i, rec in new.items():
                if old.get(i) == rec:
                    continue
                key = (MAGIC_TYPE[magic.decode()], i)
                check(i not in old or blank(old[i], magic), f"{name}: record {i} changed")
                check(not any(models[1].usable(key, c) for c in others), f"{name}: others can use {i}")
                if not blank(rec, magic):
                    his.append(key)
            check(set(old) <= set(new), f"{name}: records gone")
        elif name.endswith(".txrc"):
            old, new = TxrcFile.load(off[name]).categories, TxrcFile.load(on[name]).categories
            check(len(old) == len(new) and all(len(n) >= len(o) and all(p == q or not p.strip() for p, q in zip(o, n)) for o, n in zip(old, new)),
                  f"{name}: a text changed")
        elif is_set(name):
            pass  # below, chest by chest
        elif name.endswith("loot_catalog.tsv"):
            old, new = (set(t.decode("utf-8").splitlines()) for t in (x, y))
            check(not old - new, f"{name}: lines gone: {sorted(old - new)[:3]}")
        elif name.endswith("rando_classes.tsv"):
            old, new = (t.decode("utf-8").splitlines()[1:] for t in (x, y))
            check(not set(old) - set(new), f"{name}: an item's class changed: {sorted(set(old) - set(new))[:3]}")
        else:
            check(False, f"{name} differs")
    own = set(his)
    for name in sorted(n for n in set(off) & set(on) if is_set(n)):
        s, t = SsdFile.load(off[name]), SsdFile.load(on[name])
        cs, ct = s.chests(), t.chests()
        check(len(cs) == len(ct), f"{name}: chest count")
        for c, d in zip(cs, ct):
            check(c.get_chest_header() == d.get_chest_header(), f"{name}: chest header")
            _, _, pa, pb = c.get_chest_header()
            check(c.get_chest_drops() == [e for e in d.get_chest_drops() if (e.item_type, e.item_id) not in own], f"{name}: a chest's list")
            for cid in others:
                rolls += 1
                check(models[0].roll(c.get_chest_drops(), pa, pb, cid) == models[1].roll(d.get_chest_drops(), pa, pb, cid),
                      f"{name}: what character {cid} gets")
        if s.to_bytes() != t.to_bytes():  # nothing but the chests' lists may differ
            for d, c in zip(ct, cs):
                d.set_chest_drops(c.get_chest_drops())
            check(s.to_bytes() == t.to_bytes(), f"{name}: more than chest lists")
    for key in models[0].raw_mask:
        for cid in others:
            check(models[0].usable(key, cid) == models[1].usable(key, cid), f"item {key}: character {cid}")
    for b in sorted(set(bad)):
        print("[FAIL]", b)
    if not bad:
        print(f"[PASS] nothing changes for the others: {len(off)} files, {rolls} chest rolls, {len(models[0].raw_mask)} items. "
              f"New: {len(own)} items of character {a.id}, {len(extra)} files.")
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
