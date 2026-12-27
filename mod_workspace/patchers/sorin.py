#!/usr/bin/env python3
"""Sorin Valcrest, the mod's own playable character (ID 12): roster record.

Appends one record to a copy of the game's data/player/player_default.def and writes the
placeholder data/player_dll/dllSorin.dll. The game lists that folder and binds each file to the
record whose name tag is part of the file name; src/sorin_slot.cpp redirects the module load.
Nothing derived from the game is stored in the repo: the record is built from the user's own file.

Record layout (big endian, parser sub_8245D4A8):
  +0 id  +4/+8/+12 text ids  +16.. stats  +40 slot mask  +44 15 x u32 starting equipment
  +104 name tag [16]  +120 sprite path [16]  +136 mastery type u8  +137 mastery count u8
  +140 count x u32 item ids
"""

from __future__ import annotations

import struct
from fnmatch import fnmatch
from pathlib import Path
from typing import List

from patchers import sorin_gear
from patchers.gear import LATE_WEAPONS

SORIN_ID = 12
NAME_TAG = b"Sorin"
MODULE_FILE = "dllSorin.dll"
BASE_ID = 1            # record the first version starts from (module base: dllSoma)
SPRITE = b"sorin/p_sorin"   # data/opd/player/<this>.opd
MENU_FILES = ("chara_SEL11.dds", "ui_chara11.dds", "ui_face11.dds", "g_face11.dds")
FIXED = 140            # bytes before the mastery list
PLACEHOLDER = b"Sorin Valcrest: placeholder, the mod provides this character's code.\n"


def split_records(data: bytes) -> List[bytes]:
    count = struct.unpack_from(">I", data, 0)[0]
    out, pos = [], 4
    for _ in range(count):
        size = FIXED + 4 * data[pos + 137]
        out.append(data[pos:pos + size])
        pos += size
    if pos != len(data) or any(len(r) < FIXED for r in out):
        raise ValueError(f"player_default.def: parsed {pos} of {len(data)} bytes")
    return out


def record_id(rec: bytes) -> int:
    return struct.unpack_from(">I", rec, 0)[0]


def add_sorin(data: bytes, sprite: bytes | None = None) -> bytes:
    """Return the .def with Sorin's record appended (replacing an earlier one)."""
    records = [r for r in split_records(data) if record_id(r) != SORIN_ID]
    rec = bytearray(next(r for r in records if record_id(r) == BASE_ID))
    struct.pack_into(">I", rec, 0, SORIN_ID)
    rec[104:120] = NAME_TAG.ljust(16, b"\0")
    if sprite is not None:
        if len(sprite) > 15:
            raise ValueError("sprite path is limited to 15 characters")
        rec[120:136] = sprite.ljust(16, b"\0")
    records.append(bytes(rec))
    return struct.pack(">I", len(records)) + b"".join(records)


def pack_files() -> List[str]:
    """Glob patterns (below data/) of the files that exist only because of him."""
    return ["player_dll/" + MODULE_FILE, "opd/player/sorin/*", "opd/weapon/wp/?_wpb[0-9a-f]*", "opd/weapon/wp/?_wpc[1-9a-f]*", "opd/weapon/wp/?_wpd[01]*"] + ["menu/" + n for n in MENU_FILES]


def is_own_file(rel: str) -> bool:
    return any(fnmatch(rel, pat) for pat in pack_files())


def remove(target_data: Path) -> None:
    """Delete his added files. The .def itself is restored by the build's reset to vanilla."""
    for pat in pack_files():
        for f in target_data.glob(pat):
            if f.is_file():
                f.unlink()


def apply(vanilla_data: Path, target_data: Path, cfg: dict) -> dict:
    """Roster record, module placeholder, sprites and menu pictures. Writes nothing when he is off."""
    remove(target_data)
    if not sorin_gear.enabled(cfg):
        return {"enabled": False}
    # these need numpy / PIL: only when he is built
    import build_sorin_art
    import build_sorin_menu
    import build_sorin_swords

    sprites = target_data / "opd" / "player" / "sorin"
    info = build_sorin_art.build(target_data / "opd" / "player" / "soma" / "p_soma.opd", sprites)
    build_sorin_menu.build(target_data / "menu", target_data / "menu")
    weapons = target_data / "opd" / "weapon" / "wp"
    swords = build_sorin_swords.build(weapons, weapons)
    wanted = {sorin_gear.graphic_byte(w["id"]) for w in sorin_gear.SORIN_WEAPONS} | {w["sorin_gfx"] for w in LATE_WEAPONS if "sorin_gfx" in w}
    wanted |= {0xBF, 0xD1}  # maces and plain swords he borrows (BorrowedPicture in src/sorin_gear_core.h)
    missing = {f"wp{b:02x}" for b in wanted} - set(swords)
    if missing:
        raise ValueError(f"no sword picture for {sorted(missing)}")

    src = (vanilla_data / "player" / "player_default.def").read_bytes()
    records = split_records(add_sorin(src, SPRITE))
    records[-1] = sorin_gear.patch_character_record(records[-1])
    (target_data / "player" / "player_default.def").write_bytes(
        struct.pack(">I", len(records)) + b"".join(records))
    (target_data / "player_dll" / MODULE_FILE).write_bytes(PLACEHOLDER)
    return {"enabled": True, "frames": info["frames"], "sheets": info["sheets"], "menu_pictures": len(MENU_FILES), "swords": len(swords)}
