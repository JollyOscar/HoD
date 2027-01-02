#!/usr/bin/env python3
"""What a chest really gives each character: its own list plus the pool the game adds.

Decoded from the game code by the vanilla data reference (TinkerMans/hod-vanilla-data-reference,
_tools/extract_vanilla.py) and checked with the bot test bed (a Ch1 brown chest rolled exactly
the 21 entries this model predicts):

  * sub_823A9CD0 (chest setup) builds the runtime list: the stage file's listed drops the
    opener's character can use (sub_823C98B0), then for pool_a and pool_b (skipped when < 0)
    every weapon, armour, subweapon, soul, dark magic, martial art and consumable record whose
    s16 pool id equals that pool and whose next field (the pool switch) is non-zero, again only
    if the character can use it. Glyphs, spells, spirits and beasts are never in pools.
  * sub_823AA6D8 makes one roll: listed entries at their per-mille weight, whatever is left of
    1000 split evenly over the pool. An empty pool gives gid 7 (2000G gold bag) instead.
  * LCK raises equipment weights at roll time; this model is base luck, solo.

Everything is read from the item tables of the install being checked, so custom gear and any
pool-field edits are modelled the same way the game sees them.
"""

from __future__ import annotations

import struct
from collections import defaultdict
from pathlib import Path
from typing import Dict, Iterable, List, Tuple

ALL_MASK = 0x7FF
CHAR_IDS = range(1, 12)  # 1 Soma .. 11 Getsu Fuma; equip mask bit = id - 1
CHAR_SHORT = {1: "Soma", 2: "Alucard", 3: "Jonathan", 4: "Julius", 5: "Richter", 6: "Shanoa",
              7: "Charlotte", 8: "Yoko", 9: "Maria", 10: "Simon", 11: "Fuma", 12: "Sorin", 13: "Rafe"}
SORIN_ID = 12  # the mod's own character: who-can-use-what rule in patchers/sorin_gear.py
RAFE_ID = 13   # and his: patchers/rafe_gear.py

MAGIC_TYPE = {"WEPN": 3, "GURD": 4, "SWPN": 5, "SOUL": 6, "DKMG": 7, "LERN": 8, "GLYP": 9,
              "SPRT": 10, "BST4": 11, "MART": 12, "USEI": 13}
# u16 index of the character mask in each record (WEPN/GURD: equip mask).
MASK_U16 = {"WEPN": 27, "GURD": 9, "SWPN": 16, "GLYP": 22, "LERN": 22, "DKMG": 22, "BST4": 22,
            "SPRT": 22, "MART": 21}
# (pool id, pool switch) u16 indexes; tables not listed here are never in pools.
POOL_FIELDS = {"WEPN": (0, 1), "GURD": (4, 5), "SWPN": (30, 31), "SOUL": (27, 28),
               "DKMG": (26, 27), "MART": (25, 26), "USEI": (4, 5)}
EMPTY_POOL_FALLBACK = (1, 6)  # gid 7

Key = Tuple[int, int]


class ItemModel:
    """Character masks and pool membership of every item record in a set of tables."""

    def __init__(self) -> None:
        self.mask: Dict[Key, int] = {}      # vanilla characters (bits 0..10)
        self.raw_mask: Dict[Key, int] = {}  # as stored (bit 11 = Sorin's own items, 12 = Rafe's)
        self.pools: Dict[int, List[Key]] = defaultdict(list)

    def add_table(self, path: Path) -> None:
        raw = Path(path).read_bytes()
        magic = raw[:4].decode("ascii", "replace")
        itype = MAGIC_TYPE.get(magic)
        if itype is None:
            return
        _ver, count, start_id, _res = struct.unpack(">IIII", raw[4:20])
        if not count:
            return
        rs = (len(raw) - 20) // count
        for i in range(count):
            rec = raw[20 + i * rs: 20 + (i + 1) * rs]
            u16 = struct.unpack(f">{rs // 2}H", rec)
            key = (itype, start_id + i)
            if magic in MASK_U16:
                m = u16[MASK_U16[magic]]
            elif magic == "SOUL":
                m = 0x1  # Soma
            else:
                m = ALL_MASK
            if key == (13, 62):
                m = (1 << 7) | (1 << 8)  # sub_823C98B0: Philosopher's Stone only for Yoko / Maria
            self.mask[key] = m & ALL_MASK
            self.raw_mask[key] = m
            if magic in POOL_FIELDS:
                a, b = POOL_FIELDS[magic]
                pool = struct.unpack(">h", struct.pack(">H", u16[a]))[0]
                if u16[b]:
                    self.pools[pool].append(key)

    @classmethod
    def from_tables(cls, paths: Iterable[Path]) -> "ItemModel":
        model = cls()
        for p in sorted(paths, key=str):
            model.add_table(p)
        return model

    @classmethod
    def from_install(cls, game_base: Path, user_dlc: Path) -> "ItemModel":
        """Every item table the game loads: base player/*.dat plus each DLC's data/item/*.dat."""
        paths = list((Path(game_base) / "player").glob("*.dat"))
        if Path(user_dlc).exists():
            paths += list(Path(user_dlc).glob("*/data/item/*.dat"))
        return cls.from_tables(paths)

    def usable(self, key: Key, char_id: int) -> bool:
        if key[0] == 1:
            return True
        if char_id == SORIN_ID:
            from patchers.sorin_gear import sorin_can_use  # mod_workspace is on sys.path

            return sorin_can_use(key, self.raw_mask.get(key, 0))
        if char_id == RAFE_ID:
            from patchers.rafe_gear import rafe_can_use

            return rafe_can_use(key, self.raw_mask.get(key, 0))
        return bool(self.mask.get(key, ALL_MASK) & (1 << (char_id - 1)))

    def pool_items(self, pool_a: int, pool_b: int, char_id: int) -> List[Key]:
        out: List[Key] = []
        for p in (pool_a, pool_b):
            if p >= 0:
                out += [k for k in self.pools.get(p, []) if self.usable(k, char_id)]
        return out

    def roll(self, drops, pool_a: int, pool_b: int, char_id: int) -> Dict[Key, Tuple[float, str]]:
        """{item: (chance per mille, 'L' listed | 'P' pool | 'LP' both)} for one chest."""
        listed: Dict[Key, int] = defaultdict(int)
        for d in drops:
            k = (d.item_type, d.item_id)
            if self.usable(k, char_id):
                listed[k] += d.weight
        total = max(1000, sum(listed.values()))
        out: Dict[Key, List] = {k: [w * 1000.0 / total, "L"] for k, w in listed.items()}
        left = max(0, 1000 - sum(listed.values()))
        if left:
            pool = self.pool_items(pool_a, pool_b, char_id)
            if not pool:
                e = out.setdefault(EMPTY_POOL_FALLBACK, [0.0, "P"])
                e[0] += left
            else:
                share = left / len(pool)
                for k in pool:
                    e = out.setdefault(k, [0.0, "P"])
                    e[0] += share
                    if e[1] == "L":
                        e[1] = "LP"
        return {k: (v[0], v[1]) for k, v in out.items()}

    def pool_share(self, drops, pool_a: int, pool_b: int, char_id: int) -> Tuple[float, int]:
        """(per-mille share of the roll that goes to the pool, pool size) for one character."""
        pool = self.pool_items(pool_a, pool_b, char_id)
        if not pool:
            return 0.0, 0
        listed = sum(d.weight for d in drops if self.usable((d.item_type, d.item_id), char_id))
        total = max(1000, listed)
        return max(0, 1000 - listed) * 1000.0 / total, len(pool)

    def fullest_list(self, drops) -> Tuple[int, int]:
        """(weight sum, character id) of the character, Sorin and Rafe included, who can use the most of a chest's list.
        Up to 1000 every entry's chance is its own weight; past it the game rolls in 0..sum (rarer items, no pool)."""
        return max((sum(d.weight for d in drops if self.usable((d.item_type, d.item_id), cid)), cid)
                   for cid in (*CHAR_IDS, SORIN_ID, RAFE_ID))


def misplaced_five_stars(model: ItemModel, vanilla: Dict[str, list], tiers: Dict[str, list], five: Iterable[Key],
                         base_of: Dict[Key, Key], allowed: Iterable[Tuple[str, Key]] = ()) -> List[Tuple[str, int, Key]]:
    """5-star gear on Hard+ / Legend belongs in the chests that give it on vanilla Hard.

    vanilla / tiers: {vanilla Hard stage stem: its chests in file order, each (listed drops, pool_a, pool_b)};
    five: every 5-star weapon and armour key; base_of: the mod's own gear -> the item it is made from, whose
    vanilla chests count (no chest on vanilla Hard at all = free to sit anywhere); allowed: (stem, item) exceptions.
    Returns (stem, chest index, item) for every listed 5-star item outside its place."""
    five, allowed = set(five), set(allowed)
    gives = {stem: [{k for cid in CHAR_IDS for k in model.roll(drops, a, b, cid)} for drops, a, b in chests]
             for stem, chests in vanilla.items()}
    anywhere = {k for chests in gives.values() for chest in chests for k in chest}
    wrong = []
    for stem, chests in tiers.items():
        assert len(chests) == len(gives[stem]), f"{stem}: chest count differs from vanilla"
        for i, (drops, _a, _b) in enumerate(chests):
            for d in drops:
                key = (d.item_type, d.item_id)
                if key not in five or (stem, key) in allowed:
                    continue
                source = base_of.get(key, key)
                if source in gives[stem][i] or (key in base_of and source not in anywhere):
                    continue
                wrong.append((stem, i, key))
    return wrong
