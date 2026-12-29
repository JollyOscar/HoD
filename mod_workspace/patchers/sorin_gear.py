#!/usr/bin/env python3
"""Sorin Valcrest (character 12): stats, starting equipment, text, his own gear and its drops.

Off unless mod_config.json has "sorin": {"enabled": true} (env HOD_SORIN=1/0 overrides it for a
test build). With it off the build writes nothing from this file.

What it adds when on
  * weapons 165..194 at the end of the Fuma DLC weapon table (weaponset_dlc16.dat) and armour /
    accessories 282..292 at the end of the Ch11 DLC guard table (guardset_dlc07.dat), right after
    patchers/gear.py's items, with their text in all six languages (English, like the other
    custom gear). IDs are save data: append only, never renumber;
  * his full name, bio and short name in textres16 (categories 6/7/8, next to Fuma's), which the
    character record points at (TEXT_IDS);
  * drops. Nobody else can use any of these items, and the game leaves unusable entries out of a
    character's roll, so every other character's chests stay exactly as they were:
      - the base line joins the game's own random chest pools (pool id + switch on the record), on
        every difficulty. The Normal and Hard stage files stay byte-identical to vanilla;
      - the +1 / +2 versions follow the mod's tier rule: Hard+ / Legend boss chests only, appended
        after every other drop step so nothing else is rescaled.

Who can use what: each item's character mask is SORIN_BIT only. Vanilla records have no bit for a
12th character, so sorin_can_use() is the rule for the rest, and src/sorin_gear.cpp applies the
same rule in the game's own check (sub_823C98B0):
  * weapons: his own, plus the one-handed swords, katanas and maces of Soma and Alucard (BORROWED_SWORDS),
    which he swings like his own (src/sorin_gear.cpp);
  * armour: his own, plus anything both Alucard and Jonathan can wear;
  * consumables and gold: like everyone. Subweapons, spells, souls, glyphs...: none.
"""

from __future__ import annotations

import os
import struct
from pathlib import Path
from typing import Dict, Iterable, List, Tuple

from .gear import (
    CUSTOM_GUARDS,
    CUSTOM_WEAPONS,
    DLC07_HASH,
    DLC16_HASH,
    LANGS,
    _load_all_guard_records,
    _load_all_weapon_records,
)
from .ssd_editor import ChestDrop, SsdFile
from txrc_tool import TxrcFile  # tools/ is on sys.path (patchers/gear.py adds it)

Key = Tuple[int, int]

SORIN_ID = 12
SORIN_BIT = 1 << (SORIN_ID - 1)  # 0x800
SHARED_ARMOUR_MASK = 0x2 | 0x4   # Alucard and Jonathan

FIRST_WEAPON = 165
# The game's own swords and maces he can hold (same list as kBorrowedSwords in src/sorin_gear_core.h; verify_mod
# checks both against is_borrowed_sword()).
BORROWED_SWORDS = frozenset((*range(6, 15), 16, *range(18, 34), *range(35, 50), *range(60, 66), 135, 141, 142, 147, 149, 161, 162, 163))
BARE_KNUCKLES = 121  # what an empty hand holds: "Unequip" equips it; in no chest pool
FIRST_GUARD = 282
SOMA_ONLY_SLOT = 13
Y_HAND_SLOT = 1    # the second hand (Y): his skills took that button in #64, so a sword there never swings
WEAPON_GID = 51   # global item id = base + id
GUARD_GID = 551

GFX_OFF = 80            # weapon record: 16 per-character graphic slots x 4 bytes
GFX_FIRST = 0xB0         # his swords' own picture files p_wpb0..be.opd, ids 165..179 (tools/build_sorin_swords.py); bf = maces he borrows
GFX_UPGRADES = 0xC2      # and ids 180..194: c2..d0
FIRST_ICON = 141         # his swords' menu icons: cells 141..170 of the icon sheet, drawn by the exe (src/sorin_sword_icons.h)
ICON_OFF = 44            # u16 in the weapon record
GFX_LATE = 0xC1         # and those of weapons outside his id range (the Yamato; 0xC0 is Soma's and Alucard's)
GFX_SOURCE_SLOT = 0     # Soma's slot: the base records are katanas he can hold

# ---- the character record (patchers/sorin.py writes it into player_default.def) ---------------

STATS = {"str": 7, "int": 4, "con": 4, "mnd": 4, "lck": 8}  # total 27, like Simon and Fuma
BASE_HP, BASE_MP = 300, 100                                 # the same for every character

FULL_NAME = "Sorin Valcrest"
SHORT_NAME = "Sorin"
BIO = (
    "Last heir of the Valcrests, a \n"
    "hunter family whose hall burned \n"
    "in a single night. He took the \n"
    "sword, left the portraits, and \n"
    "has not discussed it since.\n"
    "Sorin fights with the sword \n"
    "alone. He draws once, expects it \n"
    "to be enough, and is insulted \n"
    "when it is not."
)
# Text id = package << 26 | category << 16 | index. Package 16 (Fuma) holds one entry in each of
# the name / bio / short name categories, so his are index 1 (asserted when they are written).
TEXT_CATS = (6, 7, 8)
TEXT_INDEX = 1
TEXT_IDS = tuple((16 << 26) | (c << 16) | TEXT_INDEX for c in TEXT_CATS)

# 15 equipment slots of the .def: [0] weapon, [3] body armour (Leather Plate, as Simon starts).
STARTING_GIDS = (WEAPON_GID + 165, 0, 0, GUARD_GID + 163) + (0,) * 11


# ---- items ------------------------------------------------------------------------------------
# base_id: the vanilla record copied (katana moves and sprite; armour icon). pool: random chest
# pool (10 = lowest ... 0 = highest; no stage's chests use the 404..411 boss pool ids), None =
# never. On Normal, chapters 1-6 reach pools 10..6, the rest comes with Hard and the DLC chapters.
# drops: (stage stem, per-mille weight) boss chest entries for Hard+ (min_tier 1) / Legend.

SORIN_WEAPONS: List[dict] = [
    {"id": 165, "base_id": 12, "name": "Threadbare Edge", "rarity": 1, "atk": 12,
     "desc": "The last blade in a looted hall.\nIt will do. It has to.",
     "pool": None},
    {"id": 166, "base_id": 11, "name": "Ashen Reed", "rarity": 2, "atk": 18, "stats": {"lck": 1},
     "desc": "Thin, grey and underestimated.\nSorin approves of the disguise.",
     "pool": 8},
    {"id": 167, "base_id": 10, "name": "Widow's Hour", "rarity": 3, "atk": 27, "stats": {"str": 1},
     "desc": "Drawn once an hour, they say.\nSorin never had the patience.",
     "pool": 6},
    {"id": 168, "base_id": 8, "name": "Cold Courtesy", "rarity": 3, "atk": 38,
     "stats": {"str": 1, "lck": 1},
     "desc": "A bow, a draw, a body.\nManners cost nothing.",
     "pool": 4},
    {"id": 169, "base_id": 7, "name": "Last Argument", "rarity": 4, "atk": 58, "stats": {"str": 2},
     "desc": "Every debate needs a closing line.\nThis one is three feet long.",
     "pool": 2},
    {"id": 170, "base_id": 7, "name": "Valcrest Unbowed", "rarity": 5, "atk": 73,
     "stats": {"str": 2, "lck": 2},
     "desc": "The heirloom the fire left alone.\nIt knew who was coming back.",
     "pool": 0},
    # Hard+ / Legend. Stars: 5 is for his heirloom (Valcrest Unbowed) and his signature sword (Starless Meridian),
    # his strongest two families; every other sword has at most 4. An upgrade never has fewer stars than its base.
    {"id": 171, "base_id": 8, "name": "Cold Courtesy +1", "rarity": 4, "atk": 48,
     "stats": {"str": 3, "lck": 3},
     "desc": "Reforged. The courtesy is colder,\nthe apology still absent.",
     "min_tier": 1, "drops": [("stage00_01_set_hard", 36), ("stage00_03_set_hard", 34)]},
    {"id": 172, "base_id": 7, "name": "Last Argument +1", "rarity": 4, "atk": 64,
     "stats": {"str": 5},
     "desc": "Rehoned for louder opponents.\nIt still gets the final word.",
     "min_tier": 1, "drops": [("stage00_07_set_hard", 34), ("stage00_09_set_hard", 34)]},
    {"id": 173, "base_id": 7, "name": "Valcrest Unbowed +1", "rarity": 5, "atk": 75,
     "stats": {"str": 4, "lck": 4},
     "desc": "The family seal, cut anew.\nA house of one is still a house.",
     "min_tier": 1, "drops": [("stage00_08_set_hard", 32), ("stage00_10_set_hard", 32)]},
    {"id": 174, "base_id": 7, "name": "Valcrest Unbowed +2", "rarity": 5, "atk": 76,
     "stats": {"str": 6, "lck": 6},
     "desc": "Nobody is left to impress.\nIt is perfect anyway.",
     "min_tier": 2, "drops": [("stage00_11_set_hard", 32)]},
    # Legendary blades (public legend and folklore) and his signature katana. element: see ELEMENTS.
    {"id": 175, "base_id": 8, "name": "Murasame", "rarity": 3, "atk": 32, "element": "ice",
     "stats": {"mnd": 2, "lck": 1},
     "desc": "The blade weeps cold dew as it\ncuts. Sorin does not join in.",
     "pool": 5},
    {"id": 176, "base_id": 8, "name": "Onimaru", "rarity": 3, "atk": 49, "element": "holy",
     "stats": {"con": 2},
     "desc": "It once fell on a demon by itself.\nSorin respects the initiative.",
     "pool": 3},
    {"id": 177, "base_id": 7, "name": "Dojigiri", "rarity": 4, "atk": 62, "stats": {"str": 4},
     "desc": "Took the head of an ogre king.\nIt is not here to negotiate.",
     "pool": 1},
    {"id": 178, "base_id": 7, "name": "Kusanagi", "rarity": 4, "atk": 60, "element": "lightning",
     "stats": {"str": 1, "lck": 3},
     "desc": "The storm serpent carried it.\nThe grass still bows to it.",
     "pool": 1},
    {"id": 179, "base_id": 7, "name": "Starless Meridian", "rarity": 5, "atk": 69, "element": "dark",
     "stats": {"str": 3, "mnd": 3},
     "desc": "Long, slim, and black as midnight.\nThe air parts, then the enemy.",
     "pool": 0},
    # +1 / +2 of the legendary blades: same slash colours and draw traits as the blade (OwnLook in src/sorin_gear_core.h), Hard+ / Legend boss chests.
    {"id": 180, "base_id": 8, "name": "Murasame +1", "rarity": 4, "atk": 48, "element": "ice",
     "stats": {"str": 2, "mnd": 4, "lck": 3},
     "desc": "Folded again under cold water.\nThe dew now falls as frost.",
     "min_tier": 1, "drops": [("stage00_00_set_hard", 36), ("stage00_04_set_hard", 34)]},
    {"id": 181, "base_id": 8, "name": "Onimaru +1", "rarity": 4, "atk": 58, "element": "holy",
     "stats": {"str": 2, "con": 5},
     "desc": "Rededicated after a long sleep.\nDemons have asked it to go back.",
     "min_tier": 1, "drops": [("stage00_02_set_hard", 34), ("stage00_10_set_hard", 32)]},
    {"id": 182, "base_id": 7, "name": "Dojigiri +1", "rarity": 4, "atk": 68,
     "stats": {"str": 8},
     "desc": "Six bodies in one cut, on record.\nSorin has asked for a recount.",
     "min_tier": 1, "drops": [("stage00_05_set_hard", 34), ("stage00_07_set_hard", 34)]},
    {"id": 183, "base_id": 7, "name": "Kusanagi +1", "rarity": 4, "atk": 67, "element": "lightning",
     "stats": {"str": 3, "lck": 7},
     "desc": "The storm remembers its owner.\nIt has been told he moved.",
     "min_tier": 1, "drops": [("stage00_03_set_hard", 34), ("stage00_09_set_hard", 34)]},
    {"id": 184, "base_id": 7, "name": "Starless Meridian +1", "rarity": 5, "atk": 74, "element": "dark",
     "stats": {"str": 6, "mnd": 6},
     "desc": "The line it draws stays drawn.\nThings on either side drift apart.",
     "min_tier": 1, "drops": [("stage00_08_set_hard", 32), ("stage00_11_set_hard", 32)]},
    {"id": 185, "base_id": 8, "name": "Murasame +2", "rarity": 4, "atk": 59, "element": "ice",
     "stats": {"str": 4, "mnd": 7, "lck": 5},
     "desc": "Winter, with a handle.\nSorin finds the weather pleasant.",
     "min_tier": 2, "drops": [("stage00_01_set_hard", 32), ("stage00_04_set_hard", 32)]},
    {"id": 186, "base_id": 8, "name": "Onimaru +2", "rarity": 4, "atk": 65, "element": "holy",
     "stats": {"str": 4, "con": 8, "mnd": 3},
     "desc": "It no longer waits to be drawn.\nThey argue about who is in charge.",
     "min_tier": 2, "drops": [("stage00_00_set_hard", 32), ("stage00_02_set_hard", 32)]},
    {"id": 187, "base_id": 7, "name": "Dojigiri +2", "rarity": 4, "atk": 67,
     "stats": {"str": 12},
     "desc": "The ogre king had brothers.\nHad.",
     "min_tier": 2, "drops": [("stage00_07_set_hard", 32), ("stage00_10_set_hard", 32)]},
    {"id": 188, "base_id": 7, "name": "Kusanagi +2", "rarity": 4, "atk": 70, "element": "lightning",
     "stats": {"str": 5, "lck": 10},
     "desc": "One cut and the field lies flat.\nSo does whoever stood in it.",
     "min_tier": 2, "drops": [("stage00_05_set_hard", 32), ("stage00_09_set_hard", 32)]},
    {"id": 189, "base_id": 7, "name": "Starless Meridian +2", "rarity": 5, "atk": 77, "element": "dark",
     "stats": {"str": 9, "mnd": 9},
     "desc": "Where it passes, distance gives up.\nSorin was never far away anyway.",
     "min_tier": 2, "drops": [("stage00_08_set_hard", 30), ("stage00_11_set_hard", 30)]},
    # Blunt: strike damage instead of slash, for what shrugs off a blade (Ashtarte takes 25% of a slash
    # and 150% of a strike; most skeletons take 150%). Unsharpened iron, slow and heavy.
    {"id": 190, "base_id": 12, "name": "Ironwood Bokken", "rarity": 2, "atk": 17, "blunt": True,
     "stats": {"con": 1},
     "desc": "A practice sword, for practice.\nBones take it personally.",
     "pool": 8},
    {"id": 191, "base_id": 7, "name": "Ironbound Sheath", "rarity": 3, "atk": 43, "blunt": True,
     "stats": {"str": 1, "con": 2},
     "desc": "Some guests are not worth the draw.\nSorin leaves the sword inside.",
     "pool": 4},
    {"id": 192, "base_id": 7, "name": "Kabutowari", "rarity": 4, "atk": 59, "blunt": True,
     "stats": {"str": 2, "con": 2},
     "desc": "The helmet-splitter. No edge at all.\nIt has never once been missed.",
     "pool": 1},
    {"id": 193, "base_id": 7, "name": "Kabutowari +1", "rarity": 4, "atk": 65, "blunt": True,
     "stats": {"str": 5, "con": 4},
     "desc": "Heavier iron, same manners.\nHelmets are now a courtesy.",
     "min_tier": 1, "drops": [("stage00_04_set_hard", 34), ("stage00_07_set_hard", 34)]},
    {"id": 194, "base_id": 7, "name": "Kabutowari +2", "rarity": 4, "atk": 66, "blunt": True,
     "stats": {"str": 8, "con": 7},
     "desc": "It opens armor, walls and idols.\nSorin calls that a conversation.",
     "min_tier": 2, "drops": [("stage00_05_set_hard", 32), ("stage00_10_set_hard", 32)]},
]

# Attack element bits of a weapon record (u16 at +10), as on Laevatain, Ice Brand, Indra's Light,
# Holy Sword and Mormegil.
ELEMENTS = {"fire": 0x08, "ice": 0x10, "lightning": 0x20, "holy": 0x40, "dark": 0x80}

# Effects used (read from the vanilla items that carry them): 6 = MP recovery (Sage Ring 1),
# 36 = back dash (Moonwalkers 20, +1 version 40), 0 = none.
SORIN_GUARDS: List[dict] = [
    {"id": 282, "base_id": 189, "name": "Valcrest Greatcoat", "rarity": 4,
     "desc": "Black, dark green, gold at the hem.\nTailored for funerals. Not his.",
     "effect": (0, 0), "stats": {"str": 4, "lck": 4, "hp": 10, "mp": 10, "def": 22}, "pool": 1},
    {"id": 283, "base_id": 59, "name": "Silver Hair Cord", "rarity": 3,
     "desc": "Keeps his hair out of his eyes\nand everyone else out of reach.",
     "effect": (0, 0), "stats": {"mnd": 2, "lck": 4, "mp": 5, "def": 5}, "pool": 3},
    {"id": 284, "base_id": 218, "name": "Mourning Half-Cape", "rarity": 3,
     "desc": "Half a cape for half a household.\nHe wears it on the good side.",
     "effect": (0, 0), "stats": {"str": 1, "mnd": 1, "hp": 6, "mp": 6, "def": 4}, "pool": 4},
    {"id": 285, "base_id": 26, "name": "Measured Steps", "rarity": 3,
     "desc": "Boots that lengthen the back dash.\nRetreating is for other people.",
     "effect": (36, 30), "stats": {"lck": 1, "def": 5}, "pool": 6},
    {"id": 286, "base_id": 101, "name": "Valcrest Signet", "rarity": 4,
     "desc": "The seal of a house of ashes.\nIt still opens a few doors.",
     "effect": (0, 0), "stats": {"str": 3, "lck": 5, "def": 1}, "pool": 2},
    {"id": 287, "base_id": 84, "name": "Broken Sheath", "rarity": 3,
     "desc": "Split by one draw too fast.\nHolding it slowly restores MP.",
     "effect": (6, 1), "stats": {"lck": 2, "def": 1}, "pool": 5},
    # Hard+ / Legend. Stars: one above the item each comes from (see the swords).
    {"id": 288, "base_id": 189, "name": "Valcrest Greatcoat +1", "rarity": 5,
     "desc": "Restitched in gold. The mourning\nis over; the tailoring is not.",
     "effect": (0, 0),
     "stats": {"str": 10, "int": 4, "con": 4, "mnd": 6, "lck": 9, "hp": 30, "mp": 30, "def": 34},
     "min_tier": 1, "drops": [("stage00_08_set_hard", 32), ("stage00_09_set_hard", 34)]},
    {"id": 289, "base_id": 59, "name": "Silver Hair Cord +1", "rarity": 4,
     "desc": "Spun from better silver.\nThe hair was always this good.",
     "effect": (0, 0),
     "stats": {"str": 4, "mnd": 6, "lck": 9, "hp": 15, "mp": 25, "def": 15},
     "min_tier": 1, "drops": [("stage00_02_set_hard", 35), ("stage00_05_set_hard", 34)]},
    {"id": 290, "base_id": 218, "name": "Mourning Half-Cape +1", "rarity": 4,
     "desc": "Grief, relined.\nIt hangs better than it used to.",
     "effect": (0, 0),
     "stats": {"str": 5, "con": 3, "mnd": 4, "lck": 3, "hp": 25, "mp": 25, "def": 12},
     "min_tier": 1, "drops": [("stage00_05_set_hard", 34), ("stage00_03_set_hard", 34)]},
    {"id": 291, "base_id": 26, "name": "Measured Steps +1", "rarity": 4,
     "desc": "An even longer back dash.\nThe exit was always part of it.",
     "effect": (36, 45), "stats": {"str": 4, "lck": 6, "hp": 10, "mp": 10, "def": 13},
     "min_tier": 1, "drops": [("stage00_00_set_hard", 38), ("stage00_10_set_hard", 32)]},
    {"id": 292, "base_id": 101, "name": "Valcrest Signet +1", "rarity": 5,
     "desc": "Recut with a single name.\nThe seal now answers to one man.",
     "effect": (0, 0), "stats": {"str": 7, "lck": 10, "def": 4},
     "min_tier": 1, "drops": [("stage00_04_set_hard", 34), ("stage00_11_set_hard", 32)]},
]


def enabled(cfg: dict) -> bool:
    env = os.environ.get("HOD_SORIN", "").strip()
    if env in ("0", "1"):
        return env == "1"
    # His items continue the custom gear's ids, so they need it.
    return bool(cfg.get("sorin", {}).get("enabled", False)
                and cfg.get("custom_gear", {}).get("enabled", True))


def item_keys() -> set:
    return {(3, w["id"]) for w in SORIN_WEAPONS} | {(4, g["id"]) for g in SORIN_GUARDS}


def tier_gear() -> Dict[Key, int]:
    """{item: lowest tier it drops on} for the +1 / +2 versions (1 = Hard+, 2 = Legend)."""
    return {(t, s["id"]): s["min_tier"] for t, lst in ((3, SORIN_WEAPONS), (4, SORIN_GUARDS))
            for s in lst if "min_tier" in s}


def is_borrowed_sword(rec: bytes) -> bool:
    """The rule behind BORROWED_SWORDS: a one-handed sword (class 4), katana (8) or mace (11) of Soma or Alucard."""
    cls, flags = struct.unpack_from(">I", rec, 4)[0], struct.unpack_from(">H", rec, 10)[0]
    return (cls == 11 or cls in (4, 8) and bool(flags & 0x4000)) and bool(struct.unpack_from(">I", rec, 52)[0] & 0x3)


def sorin_can_use(key: Key, raw_mask: int) -> bool:
    """The rule src/sorin_gear.cpp applies in the game. raw_mask: the item's full character mask."""
    itype, iid = key
    if itype in (1, 13):
        return key != (13, 62)  # Philosopher's Stone: Yoko and Maria only
    if itype == 3:
        if iid == BARE_KNUCKLES or iid in BORROWED_SWORDS:
            return True
        return iid >= FIRST_WEAPON and bool(raw_mask & SORIN_BIT)
    if itype == 4:
        return bool(raw_mask & SORIN_BIT) or (raw_mask & SHARED_ARMOUR_MASK) == SHARED_ARMOUR_MASK
    return False


# ---- records ----------------------------------------------------------------------------------

def _pool_fields(spec: dict) -> Tuple[int, int]:
    """(chest pool id, pool switch). +1 / +2 and the starting sword stay out of the pools."""
    pool = spec.get("pool")
    return (99, 0) if pool is None else (pool, 1)


def graphic_byte(weapon_id: int) -> int:
    n = weapon_id - FIRST_WEAPON
    return GFX_FIRST + n if n < 15 else GFX_UPGRADES + n - 15


def build_weapon(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    rec = bytearray(base_rec)
    assert len(rec) == 150
    struct.pack_into(">hH", rec, 0, *_pool_fields(spec))
    stats = spec.get("stats", {})
    assert set(stats) <= {"str", "int", "con", "mnd", "lck"}
    for k, off in (("str", 14), ("int", 16), ("con", 18), ("mnd", 20), ("lck", 22)):
        struct.pack_into(">h", rec, off, stats.get(k, 0))
    struct.pack_into(">HH", rec, 28, spec["atk"], spec["atk"])
    if "element" in spec:
        struct.pack_into(">H", rec, 10, struct.unpack_from(">H", rec, 10)[0] | ELEMENTS[spec["element"]])
    if spec.get("blunt"):
        kind = struct.unpack_from(">H", rec, 10)[0]
        assert kind & 3 == 1, "the base record is no slashing weapon"
        struct.pack_into(">H", rec, 10, kind ^ 3)  # strike instead of slash
    struct.pack_into(">I", rec, 48, 0)
    struct.pack_into(">H", rec, 146, 0)         # shop stock: never sold (1 always, 2 once Chapter 6 is beaten)
    struct.pack_into(">I", rec, 52, SORIN_BIT)  # only he can hold it
    struct.pack_into(">II", rec, 56, tx_idx, tx_idx)
    struct.pack_into(">3H", rec, 66, 0, 0, 0)   # no command special: his skills are the mod's own
    src = GFX_OFF + 4 * GFX_SOURCE_SLOT
    rec[GFX_OFF + 4 * (SORIN_ID - 1): GFX_OFF + 4 * SORIN_ID] = rec[src: src + 3] + bytes([graphic_byte(spec["id"])])
    struct.pack_into(">H", rec, ICON_OFF, FIRST_ICON + spec["id"] - FIRST_WEAPON)
    struct.pack_into(">H", rec, 144, spec["rarity"])
    struct.pack_into(">H", rec, 148, 0)
    return bytes(rec)


def build_guard(base_rec: bytes, spec: dict, tx_idx: int, mask: int = SORIN_BIT) -> bytes:
    rec = bytearray(base_rec)
    assert len(rec) == 78
    struct.pack_into(">II", rec, 0, tx_idx, tx_idx)
    struct.pack_into(">hH", rec, 8, *_pool_fields(spec))
    struct.pack_into(">H", rec, 14, spec["effect"][0])
    struct.pack_into(">I", rec, 16, mask)
    struct.pack_into(">h", rec, 44, spec["effect"][1])
    stats = spec["stats"]
    names = ("str", "int", "con", "mnd", "lck", "hp", "mp", "def")
    assert set(stats) <= set(names)
    for n, k in enumerate(names):
        struct.pack_into(">h", rec, 46 + 2 * n, stats.get(k, 0))
    struct.pack_into(">I", rec, 66, 0)
    struct.pack_into(">H", rec, 74, 0)  # shop stock: never sold
    struct.pack_into(">H", rec, 72, spec["rarity"])
    struct.pack_into(">H", rec, 76, 0)
    return bytes(rec)


def _append(table: Path, magic: bytes, rec_size: int, first_id: int, recs: Iterable[bytes]) -> None:
    buf = bytearray(table.read_bytes())
    m, _ver, cnt, sid, _res = struct.unpack(">4s4I", buf[:20])
    assert m == magic and sid + cnt == first_id and len(buf) == 20 + cnt * rec_size, (
        f"{table.name}: ends at id {sid + cnt - 1}, expected {first_id - 1}")
    recs = list(recs)
    for r in recs:
        buf += r
    struct.pack_into(">I", buf, 8, cnt + len(recs))
    table.write_bytes(buf)


def _append_text(pkg: Path, num: str, cats: Tuple[int, int], specs: List[dict],
                 names: Tuple[str, str, str] | None = None) -> int:
    """Append name + description pairs to a package's six text files; returns the first index."""
    first = set()
    for lang in LANGS:
        path = pkg / "data" / "text" / f"textres{num}_{lang}.txrc"
        tx = TxrcFile.load(path)
        idx = [tx.append_pair(cats[0], cats[1], s["name"], s["desc"]) for s in specs]
        assert idx == list(range(idx[0], idx[0] + len(specs)))
        first.add(idx[0])
        for cat, text in zip(TEXT_CATS, names or ()):
            assert tx.append(cat, text) == TEXT_INDEX, f"{path.name} category {cat}: unexpected size"
        tx.save(path)
    assert len(first) == 1, f"text index differs between languages: {first}"
    return first.pop()


def apply_tables(vb_root: Path, user_dlc: Path, cfg: dict) -> dict:
    """Run after apply_custom_gear_tables: appends to the tables and text files it wrote."""
    if not enabled(cfg):
        return {"enabled": False}
    assert [w["id"] for w in SORIN_WEAPONS] == list(range(FIRST_WEAPON, FIRST_WEAPON + len(SORIN_WEAPONS)))
    assert [g["id"] for g in SORIN_GUARDS] == list(range(FIRST_GUARD, FIRST_GUARD + len(SORIN_GUARDS)))
    assert FIRST_WEAPON == CUSTOM_WEAPONS[-1]["id"] + 1 and FIRST_GUARD == CUSTOM_GUARDS[-1]["id"] + 1

    weps, grds = _load_all_weapon_records(vb_root), _load_all_guard_records(vb_root)
    p16, p07 = user_dlc / DLC16_HASH, user_dlc / DLC07_HASH
    w0 = _append_text(p16, "16", (0, 1), SORIN_WEAPONS, (FULL_NAME, BIO, SHORT_NAME))
    _append(p16 / "data" / "item" / "weaponset_dlc16.dat", b"WEPN", 150, FIRST_WEAPON,
            (build_weapon(weps[s["base_id"]], s, w0 + n) for n, s in enumerate(SORIN_WEAPONS)))
    g0 = _append_text(p07, "07", (2, 3), SORIN_GUARDS)
    _append(p07 / "data" / "item" / "guardset_dlc07.dat", b"GURD", 78, FIRST_GUARD,
            (build_guard(grds[s["base_id"]], s, g0 + n) for n, s in enumerate(SORIN_GUARDS)))
    return {"enabled": True, "weapons_added": len(SORIN_WEAPONS), "guards_added": len(SORIN_GUARDS),
            "text_ids": [f"{t:#010x}" for t in TEXT_IDS], "starting_gids": list(STARTING_GIDS)}


# ---- Hard+ / Legend boss chests ---------------------------------------------------------------

def wire_drops(ssd: SsdFile, stage_stem: str, cfg: dict, tier_level: int) -> int:
    """Append his +1 / +2 gear to the boss chest. Run last: only he can roll these entries, so
    they need no room in the other characters' budgets and must not rescale anything."""
    if tier_level < 1 or not enabled(cfg):
        return 0
    scale = float(cfg.get("custom_gear", {}).get("drop_weight_scale", 1.0))
    scale *= {1: 1.08, 2: 1.15}[tier_level]  # same lift as wire_custom_gear_drops
    adds = [ChestDrop(t, s["id"], max(10, int(round(w * scale))))
            for t, lst in ((3, SORIN_WEAPONS), (4, SORIN_GUARDS)) for s in lst
            if s.get("min_tier", 99) <= tier_level
            for stem, w in s["drops"] if stem == stage_stem]
    if not adds:
        return 0
    chest = ssd.boss_chest(stage_stem)
    assert chest is not None, f"no boss chest on {stage_stem}"
    chest.set_chest_drops(chest.get_chest_drops() + adds)
    return len(adds)


CARD_ANIM = 144      # card_walk in tools/sorin_art/poses.py


def patch_character_record(rec: bytes) -> bytes:
    """Fill name / bio, stats and starting equipment of his player_default.def record."""
    out = bytearray(rec)
    assert struct.unpack_from(">I", out, 0)[0] == SORIN_ID
    struct.pack_into(">3I", out, 4, *TEXT_IDS)
    # +26: the animation on the party cards in the lobby (+24: the still picture beside a teammate's HP bar). Everybody else has
    # 1, the run, but he runs bent low, which looks like a crouch there
    struct.pack_into(">H", out, 26, CARD_ANIM)
    struct.pack_into(">HH", out, 28, BASE_HP, BASE_MP)
    out[34:39] = bytes(STATS[k] for k in ("str", "int", "con", "mnd", "lck"))
    # +40: which of the 15 gear slots the equipment menu lets the cursor stop on. Slot 13 (Soma's ability soul) is
    # drawn for Soma alone, so on his page it was an empty row. Slot 1 (the Y hand) does nothing for him: Y is his
    # distant cut (sorin_moves.cpp hides the button from the game), so a sword put there never swings;
    # the exe takes one out that is still there (EmptyYHand in sorin_gear_core.h).
    slots = struct.unpack_from(">H", out, 40)[0]
    struct.pack_into(">H", out, 40, slots & ~(1 << SOMA_ONLY_SLOT | 1 << Y_HAND_SLOT))
    struct.pack_into(">15I", out, 44, *STARTING_GIDS)
    return bytes(out)
