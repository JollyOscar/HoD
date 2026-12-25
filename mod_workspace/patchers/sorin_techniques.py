#!/usr/bin/env python3
"""Valcrest Techniques, first test (#146 idea 1a): Sorin's distant cut as an item for his B slots.

Off unless mod_config.json has "sorin": {"techniques_test": true} (env HOD_SORIN_TECH=1/0 overrides it for a test
build) and Sorin himself is on. Off, the build writes nothing from this file and soulset.dat stays as characters.py
wrote it. The exe side is just as off until user_data/mod_sorin_tech.toml says `enabled = true`
(src/sorin_technique.h).

What it adds when on
  * one soul record per technique at the end of data/player/soulset.dat, from id 90 (the game's souls are 0..89;
    kFirstId in src/sorin_technique_core.h). Ids are save data: append only, never renumber;
  * each is a copy of a vanilla attack soul (BASE_SOUL; which one suits best is one of the PC checks) with no
    attack, no MP cost and no chest pool, so it never drops and does nothing by itself. His B button is his
    dash cut, hidden from the game (src/sorin_moves.cpp), so Soma's module never casts it;
  * name and description: the record points at text indexes no text file has (kTextIndex in the header), and the
    exe writes the words (src/sorin_slot.cpp). No text file changes.
Who can hold it is the exe's rule (src/sorin_gear.cpp, sub_823C98B0): souls have no character mask, so the game
would give it to Soma; the hook says Sorin only, and nobody while the test is off.
"""

from __future__ import annotations

import os
import re
import struct
from pathlib import Path
from typing import Dict, List

from patchers import sorin_gear

HEADER = Path(__file__).resolve().parents[1] / "recomp_build/pkg/src/src/sorin_technique_core.h"

FIRST_SOUL = 90          # = skill_levels_core.h kSouls
SOUL_GID = 1651          # global id of soul 0
REC_SIZE = 60
BASE_SOUL = 2            # Death: an attack soul whose record is copied (placeholder, PC check)

# u16 / byte places in a SOUL record (patchers/characters.py, tools/chest_model.py, tools/verify_mod.py)
NAME_OFF, DESC_OFF = 0, 4    # u32 text ids: only the low 16 bits (the index) change
KIND_OFF = 12
ATK1_OFF, ATK2_OFF, MP_OFF = 34, 36, 42
POOL_OFF, SWITCH_OFF = 54, 56  # chest pool id (s16) and its switch: u16[27] / u16[28]
NO_POOL = 99

# In the order of `Move` in the header. Numbers belong in the header's kTune, not here.
TECHNIQUES: List[dict] = [
    {"id": FIRST_SOUL, "move": "far"},
]


def enabled(cfg: dict) -> bool:
    env = os.environ.get("HOD_SORIN_TECH", "").strip()
    if env in ("0", "1"):
        return env == "1" and sorin_gear.enabled(cfg)
    return bool(cfg.get("sorin", {}).get("techniques_test", False)) and sorin_gear.enabled(cfg)


def text_index() -> int:
    """kTextIndex of the header, so the records and the exe always agree."""
    text = HEADER.read_text(encoding="utf-8")
    return int(re.search(r"constexpr uint32_t kTextIndex = (0x[0-9A-Fa-f]+|\d+);", text).group(1), 0)


def gids() -> List[int]:
    return [SOUL_GID + t["id"] for t in TECHNIQUES]


def build_record(base_rec: bytes, n: int, first_text: int) -> bytes:
    rec = bytearray(base_rec)
    assert len(rec) == REC_SIZE
    for off, index in ((NAME_OFF, first_text + 2 * n), (DESC_OFF, first_text + 2 * n + 1)):
        old = struct.unpack_from(">I", rec, off)[0]
        struct.pack_into(">I", rec, off, (old & 0xFFFF0000) | index)
    struct.pack_into(">hh", rec, ATK1_OFF, 0, 0)
    struct.pack_into(">h", rec, MP_OFF, 0)
    struct.pack_into(">hH", rec, POOL_OFF, NO_POOL, 0)
    return bytes(rec)


def apply(game_base: Path, cfg: dict) -> Dict:
    """Run after characters.py, which writes data/player/soulset.dat from the vanilla copy."""
    if not enabled(cfg):
        return {"enabled": False}
    assert [t["id"] for t in TECHNIQUES] == list(range(FIRST_SOUL, FIRST_SOUL + len(TECHNIQUES)))
    path = Path(game_base) / "player" / "soulset.dat"
    buf = bytearray(path.read_bytes())
    magic, _ver, cnt, sid, _res = struct.unpack(">4s4I", buf[:20])
    assert magic == b"SOUL" and len(buf) == 20 + cnt * REC_SIZE, f"{path.name}: unexpected layout"
    assert sid + cnt == FIRST_SOUL, f"{path.name}: ends at id {sid + cnt - 1}, expected {FIRST_SOUL - 1}"
    base = bytes(buf[20 + (BASE_SOUL - sid) * REC_SIZE: 20 + (BASE_SOUL - sid + 1) * REC_SIZE])
    kind = struct.unpack_from(">H", base, KIND_OFF)[0]
    assert kind in (1, 5, 9, 14), f"soul {BASE_SOUL} is no attack soul (kind {kind}): a passive one would act by itself"
    first = text_index()
    for n in range(len(TECHNIQUES)):
        buf += build_record(base, n, first)
    struct.pack_into(">I", buf, 8, cnt + len(TECHNIQUES))
    path.write_bytes(buf)
    return {"enabled": True, "souls_added": len(TECHNIQUES), "gids": gids(), "base_soul": BASE_SOUL,
            "base_kind": kind, "text_index": f"{first:#06x}"}


def strip(raw: bytes) -> bytes:
    """soulset.dat without the technique records (for checks that compare the rest with vanilla)."""
    magic, ver, cnt, sid, res = struct.unpack(">4s4I", raw[:20])
    keep = max(0, min(cnt, FIRST_SOUL - sid))
    if magic != b"SOUL" or keep == cnt:
        return raw
    return struct.pack(">4s4I", magic, ver, keep, sid, res) + raw[20:20 + keep * REC_SIZE]
