#!/usr/bin/env python3
"""Rafe Harrow (character 13): stats, starting equipment, text, his whips, a few clothes, and their drops.

Off unless he is on (patchers/rafe.py: "rafe" in mod_config.json, HOD_RAFE=1/0). With him off the build writes nothing
from this file. BALANCE: every number here is a proposal for Dennis.

What it adds when on
  * weapons 225..229 in the Fuma DLC weapon table (weaponset_dlc16.dat), in ids that hold blank records otherwise
    (patchers/late_gear.py writes that part of the table, 195..224 stay free for Sorin), and armour 400..404 at the end of the
    Ch11 DLC guard table (346..399 stay free for other gear). IDs are save data: append only, never renumber;
  * his full name, story and short name in textres16, categories 6/7/8, index 2 (1 = Sorin's, blank while Sorin is off);
  * drops, as Sorin's: nobody else can use any of it, so no other character's chests change. The base line is in the game's own
    random chest pools, the +1 / +2 in Hard+ / Legend boss chests, appended after every other drop step.

Who can use what (rafe_can_use here, CanUse in src/rafe_core.h): his own whips and the Vampire Killer they are made from; armour of
his own and everything Jonathan can wear; Jonathan's subweapons, as every whip user has them (he throws them with Up + X);
consumables. No martial arts: his other skills are his cards, which are no items of any table (src/rafe_cards_core.h).
"""

from __future__ import annotations

import struct
from pathlib import Path
from typing import Dict, List, Tuple

from .gear import DLC16_HASH, LANGS
from .sorin_gear import GFX_OFF, GUARD_GID, SHARED_ARMOUR_MASK, TEXT_CATS, WEAPON_GID, build_guard
from .ssd_editor import ChestDrop, SsdFile
from txrc_tool import TxrcFile  # tools/ is on sys.path (patchers/gear.py adds it)

Key = Tuple[int, int]

RAFE_ID = 13
RAFE_BIT = 1 << (RAFE_ID - 1)  # 0x1000
JONATHAN_ID, JONATHAN_BIT = 3, 0x4
assert SHARED_ARMOUR_MASK & JONATHAN_BIT

BASE_WHIP = 123        # the Vampire Killer: his whips move, reach and look like it. No element: the Suit in his hand brings it
VAMPIRE_KILLER_GFX = 0xD2  # the Vampire Killer in his hand; whip pictures: tools/build_rafe_art.py (WHIPS), given to the record by src/rafe.cpp
FIRST_WEAPON, FIRST_GUARD = 225, 400

# ---- the character record (patchers/rafe.py writes it into player_default.def) ---------------------------------------

STATS = {"str": 6, "int": 6, "con": 4, "mnd": 6, "lck": 5}  # 27 in all, like Simon, Fuma and Sorin
BASE_HP, BASE_MP = 300, 100                                 # the same for every character

FULL_NAME = "Rafe Harrow"
SHORT_NAME = "Rafe"
BIO = (
    "Son of a travelling card reader. \n"
    "The cards he inherited do what \n"
    "they show, but only in pairs: one \n"
    "says what happens, the other says \n"
    "with what.\n"
    "Rafe learned the whip to keep \n"
    "monsters away long enough to turn \n"
    "the second card."
)
TEXT_INDEX = 2
TEXT_IDS = tuple((16 << 26) | (c << 16) | TEXT_INDEX for c in TEXT_CATS)

# 15 equipment slots of the .def: [0] weapon, [3] body armour (Leather Plate, as Simon and Sorin start).
STARTING_GIDS = (WEAPON_GID + FIRST_WEAPON, 0, 0, GUARD_GID + 163) + (0,) * 11

# Record +40: the slots the equipment menu lets the cursor stop on. Jonathan's are 2..11 and 14. Rafe can also change his whip (0)
# and the Suit in his hand (12, RB), and his subweapon in the row under it (13, Soma's ability soul; src/rafe_menu_core.h).
# Slot 1 stays off: Y takes the previous Suit.
WHIP_SLOT, SUIT_SLOT, SUBWEAPON_ROW = 0, 12, 13

# ---- items ------------------------------------------------------------------------------------------------------------
# pool: random chest pool (10 = lowest ... 0 = highest), None = never. drops: (stage stem, per-mille weight) boss chest entries
# for Hard+ (min_tier 1) / Legend (2). Stars: 5 only for Last Trump, the last of his line.
# Only a few whips of his own, and they look like the Vampire Killer, as every whip user's does (Alex, 2026-12-28): the pictures are its.

RAFE_WEAPONS: List[dict] = [
    {"id": 225, "gfx": 0xD2, "name": "Hunter's Whip", "rarity": 1, "atk": 14, "pool": None,
     "desc": "A plain whip, no blessing on it.\nThe cards bring the rest."},
    {"id": 226, "gfx": 0xD5, "name": "Crossroads", "rarity": 3, "atk": 40, "stats": {"str": 1, "int": 1, "mnd": 1}, "pool": 5,
     "desc": "Four cords, one from each road.\nIt always knows the way back."},
    {"id": 227, "gfx": 0xD6, "name": "Last Trump", "rarity": 5, "atk": 62, "stats": {"str": 2, "int": 2, "mnd": 2}, "pool": 0,
     "desc": "The card a reader never shows.\nRafe wears it on his belt."},
    {"id": 228, "gfx": 0xD6, "name": "Last Trump +1", "rarity": 5, "atk": 76, "stats": {"str": 4, "int": 4, "mnd": 4}, "min_tier": 1,
     "drops": [("stage00_08_set_hard", 32), ("stage00_10_set_hard", 32)],
     "desc": "Turned over a second time.\nIt was the same card."},
    {"id": 229, "gfx": 0xD6, "name": "Last Trump +2", "rarity": 5, "atk": 82, "stats": {"str": 6, "int": 6, "mnd": 6}, "min_tier": 2,
     "drops": [("stage00_11_set_hard", 32)],
     "desc": "Nothing in the deck beats it.\nHe has looked."},
]

# base_id: the vanilla record copied (kind, icon and resistances).
RAFE_GUARDS: List[dict] = [
    {"id": 400, "base_id": 47, "name": "Wide Black Hat", "rarity": 3, "effect": (0, 0),
     "stats": {"int": 2, "mnd": 3, "mp": 5, "def": 5}, "pool": 5,
     "desc": "Keeps off rain, sun and most\nquestions."},
    {"id": 401, "base_id": 189, "name": "Reader's Navy Coat", "rarity": 4, "effect": (0, 0),
     "stats": {"str": 2, "int": 3, "mnd": 3, "hp": 10, "mp": 10, "def": 20}, "pool": 2,
     "desc": "Silver buttons, deep pockets.\nThere is a card in every one."},
    {"id": 402, "base_id": 91, "name": "Mustard Scarf", "rarity": 3, "effect": (0, 0),
     "stats": {"con": 1, "mnd": 2, "lck": 2, "hp": 5, "mp": 5, "def": 3}, "pool": 4,
     "desc": "His mother knitted it too long.\nHe has never said so."},
    {"id": 403, "base_id": 47, "name": "Wide Black Hat +1", "rarity": 4, "effect": (0, 0),
     "stats": {"str": 2, "int": 6, "mnd": 7, "hp": 15, "mp": 25, "def": 14}, "min_tier": 1,
     "drops": [("stage00_01_set_hard", 34), ("stage00_03_set_hard", 34)],
     "desc": "A little wider. It now keeps off\nfalling masonry as well."},
    {"id": 404, "base_id": 189, "name": "Reader's Navy Coat +1", "rarity": 4, "effect": (0, 0),
     "stats": {"str": 6, "int": 7, "con": 4, "mnd": 7, "hp": 30, "mp": 30, "def": 32}, "min_tier": 1,
     "drops": [("stage00_05_set_hard", 34), ("stage00_09_set_hard", 34)],
     "desc": "Relined with old playing cards.\nThe house still wins."},
]


def enabled(cfg: dict) -> bool:
    from . import rafe  # patchers/rafe.py needs this file

    return rafe.enabled(cfg)


def item_keys() -> set:
    return {(3, w["id"]) for w in RAFE_WEAPONS} | {(4, g["id"]) for g in RAFE_GUARDS}


def tier_gear() -> Dict[Key, int]:
    """{item: lowest tier it drops on} for the +1 / +2 versions (1 = Hard+, 2 = Legend)."""
    return {(t, s["id"]): s["min_tier"] for t, lst in ((3, RAFE_WEAPONS), (4, RAFE_GUARDS)) for s in lst if "min_tier" in s}


def rafe_can_use(key: Key, raw_mask: int) -> bool:
    """The rule src/rafe_core.h applies in the game. raw_mask: the item's full character mask."""
    itype, iid = key
    if itype in (1, 13):
        return key != (13, 62)  # Philosopher's Stone: Yoko and Maria only
    if itype == 3:
        return bool(raw_mask & RAFE_BIT) or iid == BASE_WHIP
    if itype == 4:
        return bool(raw_mask & (RAFE_BIT | JONATHAN_BIT))
    if itype == 5:
        return bool(raw_mask & JONATHAN_BIT)
    return False


# ---- records ----------------------------------------------------------------------------------------------------------

def build_whip(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    rec = bytearray(base_rec)
    assert len(rec) == 150
    pool = spec.get("pool")
    struct.pack_into(">hH", rec, 0, *((99, 0) if pool is None else (pool, 1)))
    stats = spec.get("stats", {})
    assert set(stats) <= {"str", "int", "con", "mnd", "lck"}
    for k, off in (("str", 14), ("int", 16), ("con", 18), ("mnd", 20), ("lck", 22)):
        struct.pack_into(">h", rec, off, stats.get(k, 0))
    # The Vampire Killer grows with subweapon levels, which he doesn't have: both ends of the range are the same.
    struct.pack_into(">HH", rec, 28, spec["atk"], spec["atk"])
    struct.pack_into(">I", rec, 48, 0)
    struct.pack_into(">I", rec, 52, RAFE_BIT)
    struct.pack_into(">II", rec, 56, tx_idx, tx_idx)
    his, src = GFX_OFF + 4 * (RAFE_ID - 1), GFX_OFF + 4 * (JONATHAN_ID - 1)
    rec[his: his + 4] = rec[src: src + 3] + bytes([spec["gfx"]])  # his own drawing of it
    struct.pack_into(">3H", rec, 144, spec["rarity"], 0, 0)  # stars, shop stock (never sold), sort place
    return bytes(rec)


def build_clothes(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    return build_guard(base_rec, spec, tx_idx, RAFE_BIT)


def apply_names(user_dlc: Path, cfg: dict) -> dict:
    """Name, story and short name. Run after sorin_gear.apply_tables; his items are written by late_gear.apply."""
    if not enabled(cfg):
        return {"enabled": False}
    for lang in LANGS:
        path = user_dlc / DLC16_HASH / "data" / "text" / f"textres16_{lang}.txrc"
        tx = TxrcFile.load(path)
        for cat, text in zip(TEXT_CATS, (FULL_NAME, BIO, SHORT_NAME)):
            while len(tx.categories[cat]) < TEXT_INDEX:
                tx.append(cat, " ")  # Sorin's, while he is off
            assert tx.append(cat, text) == TEXT_INDEX, f"{path.name} category {cat}: unexpected size"
        tx.save(path)
    return {"enabled": True, "weapons_added": len(RAFE_WEAPONS), "guards_added": len(RAFE_GUARDS)}


# ---- Hard+ / Legend boss chests -----------------------------------------------------------------------------------------

def wire_drops(ssd: SsdFile, stage_stem: str, cfg: dict, tier_level: int) -> int:
    """Append his +1 / +2 gear to the boss chest. Run last, as Sorin's: only he can roll these entries."""
    if tier_level < 1 or not enabled(cfg):
        return 0
    scale = float(cfg.get("custom_gear", {}).get("drop_weight_scale", 1.0))
    scale *= {1: 1.08, 2: 1.15}[tier_level]  # same lift as wire_custom_gear_drops
    adds = [ChestDrop(t, s["id"], max(10, int(round(w * scale))))
            for t, lst in ((3, RAFE_WEAPONS), (4, RAFE_GUARDS)) for s in lst
            if s.get("min_tier", 99) <= tier_level
            for stem, w in s["drops"] if stem == stage_stem]
    if adds:
        chest = ssd.boss_chest(stage_stem)
        assert chest is not None, f"no boss chest on {stage_stem}"
        chest.set_chest_drops(chest.get_chest_drops() + adds)
    return len(adds)


def patch_character_record(rec: bytes) -> bytes:
    """Fill name / story, stats, slots and starting equipment of his player_default.def record."""
    out = bytearray(rec)
    assert struct.unpack_from(">I", out, 0)[0] == RAFE_ID
    struct.pack_into(">3I", out, 4, *TEXT_IDS)
    struct.pack_into(">HH", out, 28, BASE_HP, BASE_MP)
    out[34:39] = bytes(STATS[k] for k in ("str", "int", "con", "mnd", "lck"))
    slots = struct.unpack_from(">H", out, 40)[0]
    struct.pack_into(">H", out, 40, slots | 1 << WHIP_SLOT | 1 << SUIT_SLOT | 1 << SUBWEAPON_ROW)
    struct.pack_into(">15I", out, 44, *STARTING_GIDS)
    return bytes(out)
