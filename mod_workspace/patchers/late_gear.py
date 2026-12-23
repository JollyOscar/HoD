#!/usr/bin/env python3
"""Weapons added after Sorin's item ids were reserved (the Yamato).

Weapon ids are save data and the Fuma DLC weapon table has to stay contiguous. 165..239 are
kept for Sorin's swords (patchers/sorin_gear.py), so these weapons start at 240. The ids he does not
use (all of them while he is off) hold blank records: no name, no character can use them, in no chest
and in no shop.

"gfx" (the graphic byte that names a held weapon's sprite files, for each character in "char_mask") and
"icon" (the number of its menu icon) belong to pictures the game does not have: the exe makes them from
the player's own files as the game reads them (src/asset_patch.cpp, src/yamato_look_core.h). Nothing here reads or
writes a picture file.
"""

from __future__ import annotations

import struct
from pathlib import Path

from .gear import (
    CUSTOM_WEAPONS,
    DLC16_HASH,
    LANGS,
    LATE_WEAPONS,
    _build_weapon_record,
    _load_all_weapon_records,
)
from .sorin_gear import FIRST_WEAPON, GFX_OFF, SORIN_BIT, SORIN_ID, SORIN_WEAPONS
from txrc_tool import TxrcFile  # tools/ is on sys.path (patchers/gear.py adds it)

ICON_OFF = 44            # u16 in the weapon record


def enabled(cfg: dict) -> bool:
    return bool(cfg.get("custom_gear", {}).get("enabled", True))


def _blank_record(tx_idx: int) -> bytes:
    rec = bytearray(150)
    struct.pack_into(">h", rec, 0, 99)  # a chest pool nobody uses, switched off
    struct.pack_into(">II", rec, 56, tx_idx, tx_idx)
    rec[GFX_OFF: GFX_OFF + 64] = b"\xff" * 64
    return bytes(rec)


def build_record(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    rec = bytearray(_build_weapon_record(base_rec, spec, tx_idx))
    struct.pack_into(">I", rec, 52, spec["char_mask"])
    for char in range(16):
        if spec["char_mask"] >> char & 1:
            rec[GFX_OFF + 4 * char + 3] = spec["gfx"]
    if spec["char_mask"] & SORIN_BIT:  # his slot is empty in the base record: Soma's, with his picture
        rec[GFX_OFF + 4 * (SORIN_ID - 1): GFX_OFF + 4 * SORIN_ID] = rec[GFX_OFF: GFX_OFF + 3] + bytes([spec["sorin_gfx"]])
    struct.pack_into(">H", rec, ICON_OFF, spec["icon"])
    return bytes(rec)


def apply(vb_root: Path, user_dlc: Path, cfg: dict) -> dict:
    """Run after sorin_gear.apply_tables: appends to the weapon table and text it left."""
    if not enabled(cfg):
        return {"enabled": False}
    first = LATE_WEAPONS[0]["id"]
    assert [w["id"] for w in LATE_WEAPONS] == list(range(first, first + len(LATE_WEAPONS)))
    assert SORIN_WEAPONS[-1]["id"] < first and LATE_WEAPONS[-1]["id"] <= 255
    assert FIRST_WEAPON == CUSTOM_WEAPONS[-1]["id"] + 1

    vanilla = _load_all_weapon_records(vb_root)
    pkg = user_dlc / DLC16_HASH / "data"
    table = pkg / "item" / "weaponset_dlc16.dat"
    buf = bytearray(table.read_bytes())
    _magic, _ver, count, start, _res = struct.unpack(">4s4I", buf[:20])
    blanks = first - (start + count)
    assert blanks >= 0, f"{table.name} ends at id {start + count - 1}"

    texts = [(" ", " ")] * blanks + [(w["name"], w["desc"]) for w in LATE_WEAPONS]
    for lang in LANGS:
        path = pkg / "text" / f"textres16_{lang}.txrc"
        tx = TxrcFile.load(path)
        idx = [tx.append_pair(0, 1, name, desc) for name, desc in texts]
        assert idx == list(range(count, count + len(texts))), f"{path.name}: text index {idx}"
        tx.save(path)

    for n in range(blanks):
        buf += _blank_record(count + n)
    for n, spec in enumerate(LATE_WEAPONS):
        buf += build_record(vanilla[spec["base_id"]], spec, count + blanks + n)
    struct.pack_into(">I", buf, 8, count + len(texts))
    table.write_bytes(buf)
    return {"enabled": True, "weapons_added": len(LATE_WEAPONS), "blank_records": blanks}
