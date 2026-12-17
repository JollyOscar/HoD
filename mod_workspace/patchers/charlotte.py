#!/usr/bin/env python3
"""
Charlotte Aulin Spellbook & Book of Binding Patcher for HarmonyRecomp.

Applies balanced Hard+ / Legend scaling buffs (all read from pristine vanilla_backup/):
  1. Book of Binding (base weaponset.dat, ID 122):
       - Base ATK 3 -> 8, Max ATK (at full spell mastery) 60 -> 86
       - Adds +5 INT and +5 MND bonus stats on the Book itself
  2. Learning Spells (base learningset.dat IDs 0..22 & DLC04 learningset_dlc04.dat IDs 23..25):
       - Boosts Heal efficiency (-30..-40 @ 50 MP -> -42..-62 @ 38 MP) for Hard+/Legend survival
       - Lifts underperforming / niche spells (Summons, Acidic Bubbles, Ice Needle, Splash Needle,
         Demonseed, Deathscythe, Delta Spark, Thunderbolt, etc.) and gives core nukes a ~20-25%
         endgame scaling bump with tuned MP costs.
"""

from __future__ import annotations

import struct
from pathlib import Path
from typing import Dict, Tuple

from .gear import DLC04_HASH

BOOK_OF_BINDING_ID = 122
BOOK_OF_BINDING_PATCH = {
    "expected_atk": (3, 60),
    "atk1": 8,
    "atk2": 86,
    "int": 5,
    "mnd": 5,
}

# spell_id -> (name, (van_atk1, van_atk2, van_mp), (new_atk1, new_atk2, new_mp))
CHARLOTTE_SPELL_TUNING: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]] = {
    # Base learningset.dat (IDs 0..22)
    0:  ("Nightmare",          (12,  72, 20), (16,  92, 17)),
    1:  ("Summon Gunman",      ( 9,  54, 12), (14,  78, 10)),
    2:  ("Heal",               (-30, -40, 50), (-42, -62, 38)),
    3:  ("Summon Skeleton",    ( 8,  64, 12), (14,  86, 10)),
    4:  ("Raging Fire",        ( 6,  48, 15), ( 9,  60, 14)),
    5:  ("Acidic Bubbles",     ( 4,  16, 15), ( 6,  26, 12)),
    6:  ("Piercing Beam",      ( 8,  48, 15), (12,  68, 13)),
    7:  ("Ice Needle",         ( 6,  24, 15), ( 9,  36, 12)),
    8:  ("Fireball",           ( 7,  56,  8), (10,  70,  8)),
    9:  ("Splash Needle",      ( 4,  32, 15), ( 8,  52, 11)),
    10: ("Demonseed",          ( 5,  20, 15), ( 8,  32, 12)),
    11: ("Flame Shot",         (16,  96, 15), (20, 118, 14)),
    12: ("Ice Fang",           (16,  96, 12), (20, 118, 12)),
    13: ("Thunderbolt",        ( 8,  48, 15), (12,  68, 13)),
    14: ("Featherblades",      ( 9,  54, 10), (13,  72,  9)),
    15: ("Poison Spores",      ( 7,  56, 12), (11,  76, 10)),
    16: ("Deathscythe",        ( 6,  18, 25), ( 9,  30, 18)),
    17: ("Delta Spark",        ( 9,  54, 15), (14,  78, 13)),
    18: ("Hellfire",           ( 8,  48, 12), (11,  62, 11)),
    19: ("Dark Inferno",       (12,  72, 15), (16,  92, 14)),
    20: ("Energy Flow",        (12,  72, 12), (16,  94, 11)),
    21: ("Ghost Chaser",       (12,  72, 15), (16,  92, 12)),
    22: ("Sickle Moon",        (11,  88, 10), (15, 108,  9)),
    # DLC04 learningset_dlc04.dat (IDs 23..25)
    23: ("R. Fireball",        ( 6,  48, 12), (10,  68, 10)),
    24: ("R. Summon Skeleton", (10,  80, 10), (14, 102,  9)),
    25: ("R. Deathscythe",     ( 9,  27, 20), (13,  42, 15)),
}


def _patch_lern_table(raw_bytes: bytes) -> Tuple[bytes, int]:
    magic, ver, cnt, sid, res = struct.unpack(">4s4I", raw_bytes[:20])
    assert magic == b"LERN", f"Unexpected LERN magic: {magic!r}"
    assert len(raw_bytes) == 20 + cnt * 58, f"Unexpected LERN size: {len(raw_bytes)}"
    buf = bytearray(raw_bytes)
    patched = 0
    for i in range(cnt):
        spell_id = sid + i
        if spell_id not in CHARLOTTE_SPELL_TUNING:
            continue
        name, (exp_a1, exp_a2, exp_mp), (new_a1, new_a2, new_mp) = CHARLOTTE_SPELL_TUNING[spell_id]
        off = 20 + i * 58
        cur_a1, cur_a2 = struct.unpack_from(">hh", buf, off + 28)
        cur_mp = struct.unpack_from(">h", buf, off + 36)[0]
        assert (cur_a1, cur_a2, cur_mp) == (exp_a1, exp_a2, exp_mp), (
            f"Unexpected vanilla LERN[{spell_id}] ({name}): "
            f"got {(cur_a1, cur_a2, cur_mp)}, expected {(exp_a1, exp_a2, exp_mp)}"
        )
        struct.pack_into(">hh", buf, off + 28, new_a1, new_a2)
        struct.pack_into(">h", buf, off + 36, new_mp)
        patched += 1
    return bytes(buf), patched


def apply_charlotte_buffs(vb_root: Path, game_base_root: Path, user_dlc_root: Path, cfg: dict) -> dict:
    """
    Patch Charlotte's Book of Binding (weaponset.dat ID 122) and all 26 learning spells
    (learningset.dat + learningset_dlc04.dat) cleanly from pristine vanilla_backup/.
    """
    if not cfg.get("charlotte_buffs", {}).get("enabled", True):
        return {"enabled": False, "book_patched": False, "spells_patched": 0}

    # 1. Book of Binding (base weaponset.dat, ID 122)
    w_src = vb_root / "base_data" / "player" / "weaponset.dat"
    w_dst = game_base_root / "player" / "weaponset.dat"
    w_buf = bytearray(w_src.read_bytes())
    magic, ver, cnt, sid, _ = struct.unpack(">4s4I", w_buf[:20])
    assert magic == b"WEPN" and sid == 0 and BOOK_OF_BINDING_ID < cnt
    assert len(w_buf) == 20 + cnt * 150
    rec_off = 20 + BOOK_OF_BINDING_ID * 150
    cur_atk = struct.unpack_from(">HH", w_buf, rec_off + 28)
    assert cur_atk == BOOK_OF_BINDING_PATCH["expected_atk"], (
        f"Unexpected Book of Binding ATK: {cur_atk}"
    )
    struct.pack_into(">h", w_buf, rec_off + 16, BOOK_OF_BINDING_PATCH["int"])
    struct.pack_into(">h", w_buf, rec_off + 20, BOOK_OF_BINDING_PATCH["mnd"])
    struct.pack_into(">HH", w_buf, rec_off + 28, BOOK_OF_BINDING_PATCH["atk1"], BOOK_OF_BINDING_PATCH["atk2"])
    w_dst.parent.mkdir(parents=True, exist_ok=True)
    w_dst.write_bytes(w_buf)

    # 2. Base learningset.dat (IDs 0..22)
    l_base_src = vb_root / "base_data" / "player" / "learningset.dat"
    l_base_dst = game_base_root / "player" / "learningset.dat"
    l_base_out, n_base = _patch_lern_table(l_base_src.read_bytes())
    l_base_dst.parent.mkdir(parents=True, exist_ok=True)
    l_base_dst.write_bytes(l_base_out)

    # 3. DLC04 learningset_dlc04.dat (IDs 23..25)
    l_dlc_src = vb_root / "dlc_data" / DLC04_HASH / "data" / "item" / "learningset_dlc04.dat"
    l_dlc_dst = user_dlc_root / DLC04_HASH / "data" / "item" / "learningset_dlc04.dat"
    l_dlc_out, n_dlc = _patch_lern_table(l_dlc_src.read_bytes())
    l_dlc_dst.parent.mkdir(parents=True, exist_ok=True)
    l_dlc_dst.write_bytes(l_dlc_out)

    return {
        "enabled": True,
        "book_patched": True,
        "book_atk": [BOOK_OF_BINDING_PATCH["atk1"], BOOK_OF_BINDING_PATCH["atk2"]],
        "book_bonus": {"int": BOOK_OF_BINDING_PATCH["int"], "mnd": BOOK_OF_BINDING_PATCH["mnd"]},
        "spells_patched": n_base + n_dlc,
    }
