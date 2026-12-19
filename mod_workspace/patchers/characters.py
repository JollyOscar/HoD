#!/usr/bin/env python3
"""
All-Character QoL & Endgame Scaling Patcher for HarmonyRecomp (Expansion v2.3).

OFF since v3.0.10: character stats stay vanilla (only dive kicks and mastery XP change).
With character_tlc.enabled false it writes vanilla copies of the tables it used to change.

Complements charlotte.py (Book of Binding + 26 LERN spells) by giving every other
playable character balanced Hard+/Legend TLC on fixed weapons, shields, and
character-specific skill/spell/subweapon/martial-art/soul tables that were not
previously touched by global +1/+2 gear or mastery XP buffs:

  - Soma Cruz      : 14 iconic underused/high-MP souls (soulset.dat)
  - Alucard        : All 5 Dark Magic spells (darkmagicset.dat) + Alucard Shield stats
  - Jonathan/Julius/Richter : Fixed Vampire Killer (weaponset.dat ID 123), all shared
                     & Jonathan subweapons (subweaponset*.dat), all combat/mobility
                     Martial Arts (martialartsset.dat)
  - Simon Belmont  : Fixed 8-bit Vampire Killer (weaponset_dlc15.dat ID 143) + subweapons
  - Getsu Fuma     : Fixed Pulse Blade (weaponset_dlc16.dat ID 144) + all 3 Fuma subweapons
  - Yoko Belnades  : Fixed Belnades Staff (weaponset.dat ID 113) + all 3 Spirit spells
  - Maria Renard   : Fixed Doves (weaponset.dat ID 77) + 4 Beast spells + Guardian Knuckle
  - Shanoa         : Starter Confodere (weaponset.dat ID 15) + all 7 combat Glyphs

Every record asserts exact pristine vanilla values before writing so offsets and
idempotency are 100% self-verified on every build.
"""

from __future__ import annotations

import struct
from pathlib import Path
from typing import Dict, Tuple

from .gear import DLC02_HASH, DLC03_HASH, DLC04_HASH, DLC07_HASH, DLC15_HASH, DLC16_HASH


# ---------------------------------------------------------------------------
# Fixed Character Weapons & Alucard Shield (WEPN 150B)
#   stats (i16): str=+14, int=+16, con=+18, mnd=+20, lck=+22, def=+24
#   atk   (u16): atk1=+28, atk2=+30
# ---------------------------------------------------------------------------
WEAPON_STAT_OFFSETS = {"str": 14, "int": 16, "con": 18, "mnd": 20, "lck": 22, "def": 24}

BASE_WEAPON_TLC: Dict[int, dict] = {
    15: {
        "name": "Confodere",
        "expected_atk": (2, 40),
        "atk1": 6, "atk2": 54,
        "stats": {"int": 3, "mnd": 3},
    },
    77: {
        "name": "Doves",
        "expected_atk": (1, 38),
        "atk1": 6, "atk2": 64,
        "stats": {"int": 5, "lck": 5},
    },
    92: {
        "name": "Alucard Shield",
        "expected_atk": (0, 0),
        "atk1": 0, "atk2": 0,
        "stats": {"str": 3, "int": 3, "mnd": 3, "def": 10},
    },
    113: {
        "name": "Belnades Staff",
        "expected_atk": (1, 60),
        "atk1": 8, "atk2": 84,
        "stats": {"int": 6, "mnd": 6},
    },
    123: {
        "name": "Vampire Killer (Jon/Jul/Ric)",
        "expected_atk": (3, 60),
        "atk1": 8, "atk2": 86,
        "stats": {"str": 5, "mnd": 3},
    },
}

DLC15_WEAPON_TLC: Dict[int, dict] = {
    143: {
        "name": "Vampire Killer (Simon)",
        "expected_atk": (10, 60),
        "atk1": 14, "atk2": 88,
        "stats": {"str": 5, "con": 3},
    },
}

DLC16_WEAPON_TLC: Dict[int, dict] = {
    144: {
        "name": "Pulse Blade (Fuma)",
        "expected_atk": (8, 44),
        "atk1": 12, "atk2": 72,
        "stats": {"str": 6, "int": 4},
    },
}

# ---------------------------------------------------------------------------
# 62-byte Spell Tables (DKMG, SPRT, BST4, GLYP):
#   atk1 = i16 @ +28, atk2 = i16 @ +30, mp = i16 @ +36
# ---------------------------------------------------------------------------
DARK_MAGIC_TUNING: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]] = {
    0: ("Dark Metamorphosis", (0,  0, 10), ( 0,  0,  6)),
    1: ("Summon Spirit",      (5, 40, 10), ( 8, 60,  8)),
    2: ("Hellfire",           (8, 48, 10), (12, 72, 10)),
    3: ("Tetra Spirit",       (5, 40, 30), ( 8, 62, 20)),
    4: ("Soul Steal",         (9, 54, 30), (14, 78, 22)),
}

YOKO_SPIRIT_TUNING: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]] = {
    0: ("Holy Flames",    (10, 80,  8), (14, 102,  7)),
    1: ("Blue Splash",    ( 9, 72, 12), (13,  94, 10)),
    2: ("Holy Lightning", ( 8, 64, 15), (12,  84, 12)),
}

MARIA_BEAST_TUNING: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]] = {
    0: ("Qing Long", (10, 80, 10), (14, 102, 9)),
    1: ("Zhu Que",   (11, 88, 10), (15, 112, 9)),
    2: ("Bai Hu",    ( 9, 72, 10), (13,  94, 9)),
    # ID 3 Xuan Wu is defensive shell (0, 0, 0) - preserved untouched
    4: ("Hymn",      ( 8, 64, 10), (12,  84, 8)),
}

SHANOA_GLYPH_TUNING: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]] = {
    0: ("Ignis",     ( 6, 48, 15), ( 9,  62, 12)),
    1: ("Grando",    (12, 96, 15), (16, 116, 13)),
    2: ("Fulgur",    ( 5, 40, 15), ( 8,  54, 12)),
    3: ("Nitesco",   ( 8, 48, 15), (11,  64, 13)),
    # ID 4 Magnes is magnet grapple (0, 0, 0) - preserved untouched
    5: ("Globus",    ( 6, 48, 12), ( 9,  62, 10)),
    6: ("Acerbatus", (10, 80, 20), (14, 100, 16)),
    7: ("Luminatio", ( 9, 72, 15), (12,  90, 13)),
}

# ---------------------------------------------------------------------------
# Subweapons (SWPN 70B):
#   atk1 = i16 @ +10, atk2 = i16 @ +12, mp = i16 @ +16
# ---------------------------------------------------------------------------
SUBWEAPON_TUNING: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]] = {
    # Base subweaponset.dat (IDs 0..11)
    0:  ("Knife",          ( 4, 24,  6), ( 6,  36,  5)),
    1:  ("Axe",            ( 8, 64, 12), (11,  80, 10)),
    2:  ("Holy Water",     (10, 60, 15), (13,  76, 13)),
    3:  ("Cross",          (10, 60, 15), (13,  76, 13)),
    4:  ("Ricochet Rock",  ( 6, 48, 12), ( 9,  64, 10)),
    5:  ("Bible",          ( 8, 48, 15), (11,  64, 12)),
    6:  ("Boomerang",      ( 6, 48, 10), (10,  68,  9)),
    7:  ("Shuriken",       ( 5, 30, 10), ( 8,  46,  8)),
    8:  ("Kunai",          ( 5, 30, 10), ( 8,  46,  8)),
    9:  ("Paper Airplane", ( 4, 32,  5), ( 7,  48,  4)),
    10: ("Wrecking Ball",  ( 9, 72, 12), (13,  94, 10)),
    11: ("Grenade",        (10, 60, 12), (14,  82, 10)),
    # DLC02 subweaponset_dlc02.dat (ID 12)
    12: ("Javelin",        (12, 72, 10), (15,  90,  9)),
    # DLC04 subweaponset_dlc04.dat (IDs 13..16)
    13: ("R. Boomerang",   (12, 72, 12), (15,  90, 11)),
    14: ("R. Fire Bomb",   (12, 72, 12), (15,  90, 11)),
    15: ("R. Axe",         (10, 60, 10), (13,  78,  9)),
    16: ("R. Dagger",      ( 6, 36,  4), ( 9,  50,  4)),
    # DLC16 subweaponset_dlc16.dat (IDs 17..19 - Getsu Fuma)
    17: ("War Drum",       (11, 88, 10), (15, 112,  9)),
    18: ("Hexplosives",    (12, 72, 10), (16,  96,  9)),
    19: ("Throwing Star",  ( 8, 32, 10), (12,  48,  7)),
}

# ---------------------------------------------------------------------------
# Martial Arts (MART 60B):
#   dmg_pct = i16 @ +28, mp = i16 @ +34
# ---------------------------------------------------------------------------
MARTIAL_ART_TUNING: Dict[int, Tuple[str, Tuple[int, int], Tuple[int, int]]] = {
    0: ("Uppercut",         (200,  5), (235,  4)),
    1: ("Tackle",           (175, 15), (215, 10)),
    2: ("Spin Kick",        (125,  0), (165,  0)),
    3: ("Guardian Knuckle", (175, 10), (215,  7)),
    4: ("Danger Knee",      (150,  5), (185,  4)),
    5: ("Sonic Strike",     (150, 15), (190, 10)),
    7: ("Omnia Vanitas",    (  0,  5), (  0,  2)),
    8: ("Forward Roll",     (  0, 10), (  0,  5)),
    9: ("Sliding Kick",     (125,  0), (160,  0)),
}

# ---------------------------------------------------------------------------
# Soma Cruz Iconic Underused / High-MP Souls (SOUL 60B):
#   atk1 = i16 @ +34, atk2 = i16 @ +36, mp = i16 @ +42
# ---------------------------------------------------------------------------
SOMA_SOUL_TUNING: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]] = {
    0:  ("Astarte",       ( 9,  54, 15), (12,  72, 13)),
    1:  ("Gergoth",       ( 7,  42, 50), (11,  66, 32)),
    2:  ("Death",         ( 6,  36,  3), ( 8,  48,  3)),
    3:  ("Dracula",       (12,  72, 15), (16,  96, 14)),
    4:  ("Puppet Master", ( 0,   0, 10), ( 0,   0,  6)),
    5:  ("Brauner",       ( 5,  30,  2), ( 7,  42,  2)),
    6:  ("Legion",        (13, 104, 20), (16, 124, 16)),
    15: ("Malachi",       (12,  72, 20), (15,  90, 15)),
    21: ("Thunder Demon", ( 8,  48, 15), (11,  66, 12)),
    25: ("Nova Skeleton", ( 8,  48, 15), (11,  66, 12)),
    29: ("Disc Armor",    ( 7,  49, 15), (10,  66, 12)),
    36: ("Final Guard",   ( 0,   0, 20), ( 0,   0, 14)),
    39: ("Fire Demon",    (16,  96, 15), (19, 114, 13)),
    40: ("Frozen Shade",  ( 6,  24, 15), ( 9,  40, 11)),
}


def _patch_wepn_records(raw_bytes: bytes, patches: Dict[int, dict]) -> Tuple[bytes, int]:
    magic, ver, cnt, sid, _ = struct.unpack(">4s4I", raw_bytes[:20])
    assert magic == b"WEPN", f"Unexpected WEPN magic: {magic!r}"
    assert len(raw_bytes) == 20 + cnt * 150, f"Unexpected WEPN size: {len(raw_bytes)}"
    buf = bytearray(raw_bytes)
    patched = 0
    for wid, spec in patches.items():
        idx = wid - sid
        assert 0 <= idx < cnt, f"Weapon ID {wid} out of range ({sid}..{sid + cnt - 1})"
        off = 20 + idx * 150
        cur_atk = struct.unpack_from(">HH", buf, off + 28)
        assert cur_atk == spec["expected_atk"], (
            f"Unexpected vanilla WEPN[{wid}] ({spec['name']}): got {cur_atk}, expected {spec['expected_atk']}"
        )
        struct.pack_into(">HH", buf, off + 28, int(spec["atk1"]), int(spec["atk2"]))
        for st_key, st_val in spec.get("stats", {}).items():
            struct.pack_into(">h", buf, off + WEAPON_STAT_OFFSETS[st_key], int(st_val))
        patched += 1
    return bytes(buf), patched


def _patch_skill_table(
    raw_bytes: bytes,
    expected_magic: bytes,
    rec_size: int,
    atk1_off: int,
    atk2_off: int,
    mp_off: int,
    tuning: Dict[int, Tuple[str, Tuple[int, int, int], Tuple[int, int, int]]],
) -> Tuple[bytes, int]:
    magic, ver, cnt, sid, _ = struct.unpack(">4s4I", raw_bytes[:20])
    assert magic == expected_magic, f"Unexpected magic {magic!r} != {expected_magic!r}"
    assert len(raw_bytes) == 20 + cnt * rec_size, f"Unexpected {expected_magic!r} size: {len(raw_bytes)}"
    buf = bytearray(raw_bytes)
    patched = 0
    for i in range(cnt):
        rid = sid + i
        if rid not in tuning:
            continue
        name, (exp_a1, exp_a2, exp_mp), (new_a1, new_a2, new_mp) = tuning[rid]
        off = 20 + i * rec_size
        cur_a1 = struct.unpack_from(">h", buf, off + atk1_off)[0]
        cur_a2 = struct.unpack_from(">h", buf, off + atk2_off)[0]
        cur_mp = struct.unpack_from(">h", buf, off + mp_off)[0]
        assert (cur_a1, cur_a2, cur_mp) == (exp_a1, exp_a2, exp_mp), (
            f"Unexpected vanilla {expected_magic.decode()}[{rid}] ({name}): "
            f"got {(cur_a1, cur_a2, cur_mp)}, expected {(exp_a1, exp_a2, exp_mp)}"
        )
        struct.pack_into(">h", buf, off + atk1_off, new_a1)
        struct.pack_into(">h", buf, off + atk2_off, new_a2)
        struct.pack_into(">h", buf, off + mp_off, new_mp)
        patched += 1
    return bytes(buf), patched


def _patch_mart_table(raw_bytes: bytes) -> Tuple[bytes, int]:
    magic, ver, cnt, sid, _ = struct.unpack(">4s4I", raw_bytes[:20])
    assert magic == b"MART" and len(raw_bytes) == 20 + cnt * 60
    buf = bytearray(raw_bytes)
    patched = 0
    for i in range(cnt):
        rid = sid + i
        if rid not in MARTIAL_ART_TUNING:
            continue
        name, (exp_pct, exp_mp), (new_pct, new_mp) = MARTIAL_ART_TUNING[rid]
        off = 20 + i * 60
        cur_pct = struct.unpack_from(">h", buf, off + 28)[0]
        cur_mp = struct.unpack_from(">h", buf, off + 34)[0]
        assert (cur_pct, cur_mp) == (exp_pct, exp_mp), (
            f"Unexpected vanilla MART[{rid}] ({name}): got {(cur_pct, cur_mp)}, expected {(exp_pct, exp_mp)}"
        )
        struct.pack_into(">h", buf, off + 28, new_pct)
        struct.pack_into(">h", buf, off + 34, new_mp)
        patched += 1
    return bytes(buf), patched


# Tables this patcher used to change (relative to vanilla_backup/). The base weaponset.dat is
# written by charlotte.py and weaponset_dlc16.dat by gear.py (custom weapons), so they're not here.
CHARACTER_TABLE_FILES = [
    "base_data/player/darkmagicset.dat",
    "base_data/player/spiritset.dat",
    "base_data/player/beast4set.dat",
    "base_data/player/glyphset.dat",
    "base_data/player/subweaponset.dat",
    "base_data/player/martialartsset.dat",
    "base_data/player/soulset.dat",
    f"dlc_data/{DLC15_HASH}/data/item/weaponset_dlc15.dat",
    f"dlc_data/{DLC02_HASH}/data/item/glyphset_dlc02.dat",
    f"dlc_data/{DLC03_HASH}/data/item/glyphset_dlc03.dat",
    f"dlc_data/{DLC07_HASH}/data/item/glyphset_dlc07.dat",
    f"dlc_data/{DLC02_HASH}/data/item/subweaponset_dlc02.dat",
    f"dlc_data/{DLC04_HASH}/data/item/subweaponset_dlc04.dat",
    f"dlc_data/{DLC16_HASH}/data/item/subweaponset_dlc16.dat",
]


def _character_table_targets(vb_root: Path, game_base_root: Path, user_dlc_root: Path):
    for rel in CHARACTER_TABLE_FILES:
        if rel.startswith("base_data/"):
            yield rel, game_base_root / rel[len("base_data/"):]
        else:
            yield rel, user_dlc_root / rel[len("dlc_data/"):]


def apply_character_buffs(
    vb_root: Path, game_base_root: Path, user_dlc_root: Path, cfg: dict
) -> dict:
    """
    Apply balanced Hard+/Legend QoL TLC across all remaining playable characters.
    MUST run AFTER apply_custom_gear_tables() and apply_charlotte_buffs() so in-place
    updates to weaponset.dat (keeping Book of Binding) and weaponset_dlc16.dat
    (keeping custom weapons 145..164) compose cleanly.
    """
    if not cfg.get("character_tlc", {}).get("enabled", False):
        # Character stats stay vanilla. Still write vanilla copies of every table this patcher used
        # to change, so updates overwrite the buffed copies friends got from older releases.
        n = 0
        for src_rel, dst in _character_table_targets(vb_root, game_base_root, user_dlc_root):
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes((vb_root / src_rel).read_bytes())
            n += 1
        return {"enabled": False, "vanilla_tables_written": n}

    # 1. Fixed weapons & Alucard Shield (base weaponset.dat - compose on top of charlotte.py!)
    w_base_dst = game_base_root / "player" / "weaponset.dat"
    w_base_in = w_base_dst.read_bytes() if w_base_dst.exists() else (vb_root / "base_data" / "player" / "weaponset.dat").read_bytes()
    w_base_out, n_w_base = _patch_wepn_records(w_base_in, BASE_WEAPON_TLC)
    w_base_dst.parent.mkdir(parents=True, exist_ok=True)
    w_base_dst.write_bytes(w_base_out)

    # 1b. Simon's 8-bit Vampire Killer (DLC15)
    w15_src = vb_root / "dlc_data" / DLC15_HASH / "data" / "item" / "weaponset_dlc15.dat"
    w15_dst = user_dlc_root / DLC15_HASH / "data" / "item" / "weaponset_dlc15.dat"
    w15_out, n_w15 = _patch_wepn_records(w15_src.read_bytes(), DLC15_WEAPON_TLC)
    w15_dst.parent.mkdir(parents=True, exist_ok=True)
    w15_dst.write_bytes(w15_out)

    # 1c. Getsu Fuma's Pulse Blade (DLC16 - compose on top of gear.py's custom weapons 145..164!)
    w16_dst = user_dlc_root / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat"
    w16_in = w16_dst.read_bytes() if w16_dst.exists() else (vb_root / "dlc_data" / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat").read_bytes()
    w16_out, n_w16 = _patch_wepn_records(w16_in, DLC16_WEAPON_TLC)
    w16_dst.parent.mkdir(parents=True, exist_ok=True)
    w16_dst.write_bytes(w16_out)

    # 2. Alucard Dark Magic (darkmagicset.dat)
    dk_src = vb_root / "base_data" / "player" / "darkmagicset.dat"
    dk_dst = game_base_root / "player" / "darkmagicset.dat"
    dk_out, n_dk = _patch_skill_table(dk_src.read_bytes(), b"DKMG", 62, 28, 30, 36, DARK_MAGIC_TUNING)
    dk_dst.write_bytes(dk_out)

    # 3. Yoko Belnades Spirits (spiritset.dat)
    sp_src = vb_root / "base_data" / "player" / "spiritset.dat"
    sp_dst = game_base_root / "player" / "spiritset.dat"
    sp_out, n_sp = _patch_skill_table(sp_src.read_bytes(), b"SPRT", 62, 28, 30, 36, YOKO_SPIRIT_TUNING)
    sp_dst.write_bytes(sp_out)

    # 4. Maria Renard Four Beasts (beast4set.dat)
    b4_src = vb_root / "base_data" / "player" / "beast4set.dat"
    b4_dst = game_base_root / "player" / "beast4set.dat"
    b4_out, n_b4 = _patch_skill_table(b4_src.read_bytes(), b"BST4", 62, 28, 30, 36, MARIA_BEAST_TUNING)
    b4_dst.write_bytes(b4_out)

    # 5. Shanoa Glyphs (base + DLC02/03/07)
    glyph_pairs = [
        (vb_root / "base_data" / "player" / "glyphset.dat", game_base_root / "player" / "glyphset.dat"),
        (vb_root / "dlc_data" / DLC02_HASH / "data" / "item" / "glyphset_dlc02.dat", user_dlc_root / DLC02_HASH / "data" / "item" / "glyphset_dlc02.dat"),
        (vb_root / "dlc_data" / DLC03_HASH / "data" / "item" / "glyphset_dlc03.dat", user_dlc_root / DLC03_HASH / "data" / "item" / "glyphset_dlc03.dat"),
        (vb_root / "dlc_data" / DLC07_HASH / "data" / "item" / "glyphset_dlc07.dat", user_dlc_root / DLC07_HASH / "data" / "item" / "glyphset_dlc07.dat"),
    ]
    n_glyp = 0
    for src, dst in glyph_pairs:
        out_b, n = _patch_skill_table(src.read_bytes(), b"GLYP", 62, 28, 30, 36, SHANOA_GLYPH_TUNING)
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(out_b)
        n_glyp += n

    # 6. Whip Users & Fuma Subweapons (base + DLC02/04/16)
    swpn_pairs = [
        (vb_root / "base_data" / "player" / "subweaponset.dat", game_base_root / "player" / "subweaponset.dat"),
        (vb_root / "dlc_data" / DLC02_HASH / "data" / "item" / "subweaponset_dlc02.dat", user_dlc_root / DLC02_HASH / "data" / "item" / "subweaponset_dlc02.dat"),
        (vb_root / "dlc_data" / DLC04_HASH / "data" / "item" / "subweaponset_dlc04.dat", user_dlc_root / DLC04_HASH / "data" / "item" / "subweaponset_dlc04.dat"),
        (vb_root / "dlc_data" / DLC16_HASH / "data" / "item" / "subweaponset_dlc16.dat", user_dlc_root / DLC16_HASH / "data" / "item" / "subweaponset_dlc16.dat"),
    ]
    n_swpn = 0
    for src, dst in swpn_pairs:
        out_b, n = _patch_skill_table(src.read_bytes(), b"SWPN", 70, 10, 12, 16, SUBWEAPON_TUNING)
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(out_b)
        n_swpn += n

    # 7. Martial Arts (martialartsset.dat)
    ma_src = vb_root / "base_data" / "player" / "martialartsset.dat"
    ma_dst = game_base_root / "player" / "martialartsset.dat"
    ma_out, n_ma = _patch_mart_table(ma_src.read_bytes())
    ma_dst.write_bytes(ma_out)

    # 8. Soma Cruz Classic Underused/High-MP Souls (soulset.dat)
    so_src = vb_root / "base_data" / "player" / "soulset.dat"
    so_dst = game_base_root / "player" / "soulset.dat"
    so_out, n_so = _patch_skill_table(so_src.read_bytes(), b"SOUL", 60, 34, 36, 42, SOMA_SOUL_TUNING)
    so_dst.write_bytes(so_out)

    return {
        "enabled": True,
        "fixed_weapons_patched": n_w_base + n_w15 + n_w16,
        "dark_magic_patched": n_dk,
        "yoko_spirits_patched": n_sp,
        "maria_beasts_patched": n_b4,
        "shanoa_glyphs_patched": n_glyp,
        "subweapons_patched": n_swpn,
        "martial_arts_patched": n_ma,
        "soma_souls_patched": n_so,
    }
