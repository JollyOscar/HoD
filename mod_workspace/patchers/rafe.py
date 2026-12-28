#!/usr/bin/env python3
"""Rafe Harrow, the mod's own whip hunter (character 13): roster record, module placeholder, menu pictures.

Off unless mod_config.json says "rafe": {"enabled": true}, or HOD_RAFE=1 for a test build (HOD_RAFE=0 = off).
Same way in as Sorin's (patchers/sorin.py); src/rafe.cpp gives him Jonathan's code. His sprites and whips are our own drawings
(tools/build_rafe_art.py), timed by the player's own files. His menu pictures are still Jonathan's, copied here. His stats, whips, clothes and story: patchers/rafe_gear.py.
"""

from __future__ import annotations

import os
import shutil
import struct
from fnmatch import fnmatch
from pathlib import Path

from patchers.sorin import record_id, split_records
from patchers import rafe_gear

RAFE_ID = 13
BASE_ID = 3  # Jonathan
NAME_TAG = b"Rafe"
SPRITE = b"rafe/p_rafe"   # data/opd/player/<this>.opd
MODULE_FILE = "dllRafe.dll"
PORTRAIT, BASE_PORTRAIT = 12, 2
MENU_NAMES = ("chara_SEL", "ui_chara", "ui_face", "g_face")
PLACEHOLDER = b"Rafe Harrow: placeholder, the mod provides this character's code.\n"


def enabled(cfg: dict) -> bool:
    if not cfg.get("custom_gear", {}).get("enabled", True):
        return False  # his whips sit in the custom gear's table
    forced = os.environ.get("HOD_RAFE", "").strip()
    return forced == "1" if forced in ("0", "1") else bool(cfg.get("rafe", {}).get("enabled", False))


def own_files() -> set[str]:
    """Files below data/ that exist only because of him (patterns)."""
    return {f"player_dll/{MODULE_FILE}", "opd/player/rafe/*", "opd/weapon/wp/?_wpd[2-6]*"} | {f"menu/{n}{PORTRAIT:02d}.dds" for n in MENU_NAMES}


def is_own_file(rel: str) -> bool:
    return any(fnmatch(rel, pat) for pat in own_files())


def add_record(data: bytes) -> bytes:
    """The .def with his record at the end (after Sorin's), replacing an earlier one."""
    records = [r for r in split_records(data) if record_id(r) != RAFE_ID]
    rec = bytearray(next(r for r in records if record_id(r) == BASE_ID))
    struct.pack_into(">I", rec, 0, RAFE_ID)
    rec[104:120] = NAME_TAG.ljust(16, b"\0")
    rec[120:136] = SPRITE.ljust(16, b"\0")
    records.append(rafe_gear.patch_character_record(rec))
    return struct.pack(">I", len(records)) + b"".join(records)


def remove(target_data: Path) -> None:
    for pat in own_files():
        for f in target_data.glob(pat):
            if f.is_file():
                f.unlink()


def apply(target_data: Path, cfg: dict) -> dict:
    """Call after patchers.sorin.apply, which writes the .def anew. Writes nothing when he is off."""
    remove(target_data)
    if not enabled(cfg):
        return {"enabled": False}
    import build_rafe_art  # needs numpy / PIL: only when he is built

    weapons = target_data / "opd" / "weapon" / "wp"
    info = build_rafe_art.build(target_data / "opd" / "player" / "tpm" / "P_TPM.OPD", target_data / "opd" / "player" / "rafe")
    whips = build_rafe_art.build_whips(weapons, weapons)
    missing = {f"wp{b:02x}" for b in {rafe_gear.VAMPIRE_KILLER_GFX, *(w["gfx"] for w in rafe_gear.RAFE_WEAPONS)}} - set(whips)
    if missing:
        raise ValueError(f"no whip picture for {sorted(missing)}")
    path = target_data / "player" / "player_default.def"
    path.write_bytes(add_record(path.read_bytes()))
    (target_data / "player_dll" / MODULE_FILE).write_bytes(PLACEHOLDER)
    for name in MENU_NAMES:
        shutil.copyfile(target_data / "menu" / f"{name}{BASE_PORTRAIT:02d}.dds", target_data / "menu" / f"{name}{PORTRAIT:02d}.dds")
    return {"enabled": True, "frames": info["frames"], "sheets": info["sheets"], "whips": len(whips), "portrait": "stand-in"}
