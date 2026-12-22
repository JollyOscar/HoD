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
from pathlib import Path
from typing import List

SORIN_ID = 12
NAME_TAG = b"Sorin"
MODULE_FILE = "dllSorin.dll"
BASE_ID = 1            # record the first version starts from (module base: dllSoma)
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


def apply(vanilla_data: Path, target_data: Path, sprite: bytes | None = None) -> None:
    src = (vanilla_data / "player" / "player_default.def").read_bytes()
    (target_data / "player" / "player_default.def").write_bytes(add_sorin(src, sprite))
    (target_data / "player_dll" / MODULE_FILE).write_bytes(PLACEHOLDER)


if __name__ == "__main__":
    import sys

    apply(Path(sys.argv[1]), Path(sys.argv[2]))
    print("Sorin's roster record written to", sys.argv[2])
