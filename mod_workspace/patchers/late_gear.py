#!/usr/bin/env python3
"""Gear added after Sorin's item ids were reserved: the Yamato, and the +1 versions of 3 and 4-star gear.

Weapon ids are save data and the Fuma DLC weapon table has to stay contiguous. 165..239 are
kept for the mod's own characters (165..224 Sorin, patchers/sorin_gear.py; 225..239 Rafe, patchers/rafe_gear.py), so these
weapons start at 240. The ids nobody uses (all of a character's while he is off) hold blank records: no name, no character can
use them, in no chest and in no shop.

Armor and accessories (LATE_GUARDS) likewise start after Sorin's 282..292, at 293, in the Ch11 DLC table. Rafe's
clothes come last, from 400, with blank records before them: only while he is on.

A weapon without "gfx" keeps the pictures, the icon and the characters of the weapon it is made from. "gfx" (the graphic byte that names a held weapon's sprite files, for each character in "char_mask") and
"icon" (the number of its menu icon) belong to pictures the game does not have: the exe makes them from
the player's own files as the game reads them (src/asset_patch.cpp, src/yamato_look_core.h). Nothing here reads or
writes a picture file.
"""

from __future__ import annotations

import struct
from pathlib import Path

from .gear import (
    CUSTOM_WEAPONS,
    DLC07_HASH,
    DLC16_HASH,
    LANGS,
    LATE_GUARDS,
    LATE_WEAPONS,
    _build_guard_record,
    _build_weapon_record,
    _load_all_guard_records,
    _load_all_weapon_records,
)
from . import rafe_gear
from .sorin_gear import FIRST_WEAPON, GFX_OFF, SORIN_BIT, SORIN_GUARDS, SORIN_ID, SORIN_WEAPONS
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


def _blank_guard(tx_idx: int) -> bytes:
    rec = bytearray(78)
    struct.pack_into(">II", rec, 0, tx_idx, tx_idx)
    struct.pack_into(">hHH", rec, 8, 99, 0, 5)  # no chest pool, an accessory nobody can wear
    return bytes(rec)


def build_record(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    rec = bytearray(_build_weapon_record(base_rec, spec, tx_idx))
    if "gfx" not in spec:
        return bytes(rec)
    struct.pack_into(">I", rec, 52, spec["char_mask"])
    for char in range(16):
        if spec["char_mask"] >> char & 1:
            rec[GFX_OFF + 4 * char + 3] = spec["gfx"]
    if spec["char_mask"] & SORIN_BIT:  # his slot is empty in the base record: Soma's, with his picture
        rec[GFX_OFF + 4 * (SORIN_ID - 1): GFX_OFF + 4 * SORIN_ID] = rec[GFX_OFF: GFX_OFF + 3] + bytes([spec["sorin_gfx"]])
    struct.pack_into(">H", rec, ICON_OFF, spec["icon"])
    return bytes(rec)


def apply(vb_root: Path, user_dlc: Path, cfg: dict) -> dict:
    """Run after sorin_gear.apply_tables: appends to the tables and text it left."""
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

    whips = {w["id"]: w for w in rafe_gear.RAFE_WEAPONS} if rafe_gear.enabled(cfg) else {}
    ids = range(start + count, first)
    assert set(whips) <= set(ids), f"{table.name}: Rafe's ids are taken"
    texts = [(whips[i]["name"], whips[i]["desc"]) if i in whips else (" ", " ") for i in ids]
    texts += [(w["name"], w["desc"]) for w in LATE_WEAPONS]
    for lang in LANGS:
        path = pkg / "text" / f"textres16_{lang}.txrc"
        tx = TxrcFile.load(path)
        idx = [tx.append_pair(0, 1, name, desc) for name, desc in texts]
        assert idx == list(range(count, count + len(texts))), f"{path.name}: text index {idx}"
        tx.save(path)

    for n, i in enumerate(ids):
        buf += rafe_gear.build_whip(vanilla[rafe_gear.BASE_WHIP], whips[i], count + n) if i in whips else _blank_record(count + n)
    for n, spec in enumerate(LATE_WEAPONS):
        buf += build_record(vanilla[spec["base_id"]], spec, count + blanks + n)
    struct.pack_into(">I", buf, 8, count + len(texts))
    table.write_bytes(buf)
    return {"enabled": True, "weapons_added": len(LATE_WEAPONS), "blank_records": blanks - len(whips),
            "guards_added": len(LATE_GUARDS), "blank_guards": _apply_guards(vb_root, user_dlc, rafe_gear.enabled(cfg))}


def _apply_guards(vb_root: Path, user_dlc: Path, rafe_on: bool) -> int:
    first = LATE_GUARDS[0]["id"]
    assert [g["id"] for g in LATE_GUARDS] == list(range(first, first + len(LATE_GUARDS)))
    assert first == SORIN_GUARDS[-1]["id"] + 1
    vanilla = _load_all_guard_records(vb_root)
    pkg = user_dlc / DLC07_HASH / "data"
    table = pkg / "item" / "guardset_dlc07.dat"
    buf = bytearray(table.read_bytes())
    _magic, _ver, count, start, _res = struct.unpack(">4s4I", buf[:20])
    blanks = first - (start + count)
    assert blanks in (0, len(SORIN_GUARDS)), f"{table.name} ends at id {start + count - 1}"

    texts = [(" ", " ")] * blanks + [(g["name"], g["desc"]) for g in LATE_GUARDS]
    clothes = rafe_gear.RAFE_GUARDS if rafe_on else []
    gap = rafe_gear.FIRST_GUARD - (LATE_GUARDS[-1]["id"] + 1)
    assert gap >= 0 and [g["id"] for g in rafe_gear.RAFE_GUARDS] == list(range(rafe_gear.FIRST_GUARD, rafe_gear.FIRST_GUARD + len(rafe_gear.RAFE_GUARDS)))
    if clothes:
        texts += [(" ", " ")] * gap + [(g["name"], g["desc"]) for g in clothes]
    for lang in LANGS:
        path = pkg / "text" / f"textres07_{lang}.txrc"
        tx = TxrcFile.load(path)
        idx = [tx.append_pair(2, 3, name, desc) for name, desc in texts]
        assert idx == list(range(count, count + len(texts))), f"{path.name}: text index {idx}"
        tx.save(path)

    for n in range(blanks):
        buf += _blank_guard(count + n)
    for n, spec in enumerate(LATE_GUARDS):
        buf += _build_guard_record(vanilla[spec["base_id"]], spec, count + blanks + n)
    if clothes:
        at = count + blanks + len(LATE_GUARDS)
        for n in range(gap):
            buf += _blank_guard(at + n)
        for n, spec in enumerate(clothes):
            buf += rafe_gear.build_clothes(vanilla[spec["base_id"]], spec, at + gap + n)
    struct.pack_into(">I", buf, 8, count + len(texts))
    table.write_bytes(buf)
    return blanks
