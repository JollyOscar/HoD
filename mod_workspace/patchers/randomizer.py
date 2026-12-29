#!/usr/bin/env python3
"""Seeded loot randomizer (v3.1): the class table the engine shuffles, and the reference shuffle.

The engine (src/randomizer.cpp) remaps every item a chest or an enemy hands out through one
seeded permutation of the game's items. Same seed + mode = same permutation on every PC, so a
co-op party (the host's seed is synced) or friends racing the same seed get the same game.

What this module does at data-build time:
  * collects every item the built game can actually give: listed chest drops of every stage file
    (Normal, Hard, Hard+, Legend, base + DLC), every member of a pool any chest uses, and enemy
    item / soul drops with a non-zero rate (EnemyParam*.dat);
  * keeps only the shuffled categories (SHUFFLE_TYPES): weapons, armour, subweapons, souls, dark
    magic, spells, glyphs, spirits, beasts, martial arts. Gold, consumables (potions, Water of
    Life, Philosopher's Stone...) and anything else stay vanilla. The mod's +1 / +2 custom gear
    (patchers/gear.py) is left out too: it stays where its tier puts it (Hard+ / Legend);
  * groups them into classes. An item is only ever swapped with another item of its class:
      chaos    = same category and the same character mask (who can use it)
      balanced = chaos + the same rarity band for weapons / armour (1-2, 3, 4-5 stars)
    so the opener's character can always use what they get (the game already filtered the roll
    by character) and every obtainable item stays obtainable (a permutation of the set);
  * writes game/assets/data/hrmod/rando_classes.tsv, which the engine reads at startup.

The shuffle itself (build_map) is the specification the C++ code mirrors bit for bit; the build,
verify_mod and tools/rando_spoiler.py use it, and the engine logs fingerprint() of its own map so
a smoke test can compare the two.

rando_classes.tsv (tab separated):
    V  <format_version>  <item_count>
    I  <item_type>  <item_id>  <balanced_class>  <chaos_class>  <mask hex>  <rarity>
Class ids are small integers, numbered in sorted order of their keys.
"""

from __future__ import annotations

import struct
from collections import defaultdict
from pathlib import Path
from typing import Dict, Iterable, List, Set, Tuple

Key = Tuple[int, int]

FORMAT_VERSION = 1
MODE_OFF, MODE_BALANCED, MODE_CHAOS = 0, 1, 2
MODE_NAMES = {MODE_OFF: "off", MODE_BALANCED: "balanced", MODE_CHAOS: "chaos"}

# 3 WEPN, 4 GURD, 5 SWPN, 6 SOUL, 7 DKMG, 8 LERN, 9 GLYP, 10 SPRT, 11 BST4, 12 MART.
# Not shuffled: 1 gold, 13 USEI consumables (Water of Life and other stage items live there).
SHUFFLE_TYPES = (3, 4, 5, 6, 7, 8, 9, 10, 11, 12)
SORIN_ONLY_MASK = 0x800  # patchers/sorin_gear.py SORIN_BIT
RAFE_ONLY_MASK = 0x1000  # patchers/rafe_gear.py RAFE_BIT
RARITY_U16 = {"WEPN": 72, "GURD": 36}  # same fields tools/hod_inspector.py reads

MASK64 = (1 << 64) - 1
GOLDEN = 0x9E3779B97F4A7C15


def custom_gear_keys() -> Set[Key]:
    """The mod's tier-gated +1 / +2 gear (never shuffled in or out)."""
    from patchers.gear import ALL_GUARDS, ALL_WEAPONS
    from patchers import rafe_gear, sorin_gear

    return ({(3, w["id"]) for w in ALL_WEAPONS} | {(4, g["id"]) for g in ALL_GUARDS}
            | set(sorin_gear.tier_gear()) | set(rafe_gear.tier_gear()))


def _class_order(key: tuple) -> tuple:
    """Classes sort by (category, mask, band), Sorin-only items after everything else and Rafe-only ones after those: class ids
    seed the shuffle, so adding either must not renumber (and reshuffle) anybody else's items."""
    return ((SORIN_ONLY_MASK, RAFE_ONLY_MASK).index(key[1]) + 1 if key[1] in (SORIN_ONLY_MASK, RAFE_ONLY_MASK) else 0, key)


def rarity_band(rarity: int) -> int:
    """0 = 1-2 stars (or unset), 1 = 3 stars, 2 = 4-5 stars."""
    if rarity >= 4:
        return 2
    if rarity == 3:
        return 1
    return 0


# ---- item tables --------------------------------------------------------------------------

def read_rarities(table_paths: Iterable[Path]) -> Dict[Key, int]:
    """Star rarity of every weapon / armour record (later tables override, like ItemModel)."""
    from chest_model import MAGIC_TYPE  # tools/ is on sys.path

    out: Dict[Key, int] = {}
    for path in sorted((Path(p) for p in table_paths), key=str):
        raw = path.read_bytes()
        magic = raw[:4].decode("ascii", "replace")
        if magic not in RARITY_U16:
            continue
        _ver, count, start_id, _res = struct.unpack(">IIII", raw[4:20])
        if not count:
            continue
        rs = (len(raw) - 20) // count
        for i in range(count):
            rec = raw[20 + i * rs: 20 + (i + 1) * rs]
            u16 = struct.unpack(f">{rs // 2}H", rec)
            out[(MAGIC_TYPE[magic], start_id + i)] = u16[RARITY_U16[magic]]
    return out


def install_table_paths(game_base: Path, user_dlc: Path) -> List[Path]:
    """The same item tables ItemModel.from_install reads."""
    paths = list((Path(game_base) / "player").glob("*.dat"))
    if Path(user_dlc).exists():
        paths += list(Path(user_dlc).glob("*/data/item/*.dat"))
    return paths


# ---- what the game can give -----------------------------------------------------------------

def stage_files(game_base: Path, user_dlc: Path) -> List[Path]:
    files = sorted((Path(game_base) / "stage").glob("stage00_*_set*.dat"))
    if Path(user_dlc).exists():
        files += sorted(Path(user_dlc).rglob("stage00_*_set*.dat"))
    return files


def enemy_param_files(game_base: Path, user_dlc: Path) -> List[Path]:
    files = [Path(game_base) / "enemy" / "EnemyParam.dat"]
    if Path(user_dlc).exists():
        files += sorted(Path(user_dlc).rglob("EnemyParam*.dat"))
    return [f for f in files if f.exists()]


def enemy_drops(raw: bytes) -> List[Key]:
    """Item drop 1 / 2 and soul of every enemy with a non-zero rate (layout: patchers/drops.py,
    roll code: sub_82242F18 items, sub_82243248 souls)."""
    assert raw[:4] == b"ENEM"
    _ver, count = struct.unpack(">II", raw[4:12])
    out: List[Key] = []
    for i in range(count):
        u16 = struct.unpack(">48H", raw[12 + i * 96: 12 + (i + 1) * 96])
        for t_idx, i_idx, rate_idx in ((14, 15, 35), (16, 17, 36), (18, 19, 22)):
            if u16[rate_idx] > 0 and 0 < u16[t_idx] < 0xFFFF:
                out.append((u16[t_idx], u16[i_idx]))
    return out


def obtainable_items(game_base: Path, user_dlc: Path, model) -> Tuple[Set[Key], dict]:
    from patchers.ssd_editor import SsdFile

    items: Set[Key] = set()
    pools: Set[int] = set()
    n_stage = n_enemy_tables = 0
    for f in stage_files(game_base, user_dlc):
        ssd = SsdFile.load(f)
        n_stage += 1
        for chest in ssd.chests():
            _, _, pool_a, pool_b = chest.get_chest_header()
            for p in (pool_a, pool_b):
                if p >= 0:
                    pools.add(p)
            for d in chest.get_chest_drops():
                if d.weight > 0:
                    items.add((d.item_type, d.item_id))
    for p in pools:
        items.update(model.pools.get(p, []))
    for f in enemy_param_files(game_base, user_dlc):
        n_enemy_tables += 1
        items.update(enemy_drops(f.read_bytes()))
    return items, {"stage_files": n_stage, "enemy_tables": n_enemy_tables, "pools": len(pools)}


# ---- classes --------------------------------------------------------------------------------

class ClassTable:
    """Shuffled items with their balanced / chaos class ids."""

    def __init__(self, rows: List[Tuple[int, int, int, int, int, int]]):
        # rows: (type, id, balanced_class, chaos_class, mask, rarity), sorted by (type, id)
        self.rows = sorted(rows)
        self.cls = {MODE_BALANCED: {}, MODE_CHAOS: {}}
        self.mask: Dict[Key, int] = {}
        self.rarity: Dict[Key, int] = {}
        for t, i, b, c, m, r in self.rows:
            self.cls[MODE_BALANCED][(t, i)] = b
            self.cls[MODE_CHAOS][(t, i)] = c
            self.mask[(t, i)] = m
            self.rarity[(t, i)] = r

    @property
    def keys(self) -> List[Key]:
        return [(t, i) for t, i, *_ in self.rows]

    @classmethod
    def build(cls, items: Iterable[Key], model, rarities: Dict[Key, int]) -> "ClassTable":
        custom = custom_gear_keys()
        picked = sorted({k for k in items
                         if k[0] in SHUFFLE_TYPES and k in model.mask and k not in custom})
        bkeys = {}
        ckeys = {}
        for k in picked:
            # Items no vanilla character can use are Sorin's or Rafe's: they keep that bit as their mask.
            m = model.mask[k] or getattr(model, "raw_mask", {}).get(k, 0)
            band = rarity_band(rarities.get(k, 0)) if k[0] in (3, 4) else 0
            bkeys[k] = (k[0], m, band)
            ckeys[k] = (k[0], m)
        bid = {key: n for n, key in enumerate(sorted(set(bkeys.values()), key=_class_order))}
        cid = {key: n for n, key in enumerate(sorted(set(ckeys.values()), key=_class_order))}
        rows = [(k[0], k[1], bid[bkeys[k]], cid[ckeys[k]], ckeys[k][1], rarities.get(k, 0))
                for k in picked]
        return cls(rows)

    def to_tsv(self) -> str:
        lines = [f"V\t{FORMAT_VERSION}\t{len(self.rows)}"]
        for t, i, b, c, m, r in self.rows:
            lines.append(f"I\t{t}\t{i}\t{b}\t{c}\t{m:#05x}\t{r}")
        return "\n".join(lines) + "\n"

    @classmethod
    def from_tsv(cls, text: str) -> "ClassTable":
        rows = []
        version = None
        for line in text.splitlines():
            f = line.split("\t")
            if f[0] == "V":
                version = int(f[1])
            elif f[0] == "I":
                rows.append((int(f[1]), int(f[2]), int(f[3]), int(f[4]), int(f[5], 16), int(f[6])))
        assert version == FORMAT_VERSION, f"rando_classes.tsv format {version}, expected {FORMAT_VERSION}"
        return cls(rows)


# ---- the shuffle (mirrored by src/randomizer.cpp) --------------------------------------------

def _splitmix64(state: int) -> Tuple[int, int]:
    state = (state + GOLDEN) & MASK64
    z = state
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK64
    return state, z ^ (z >> 31)


def class_stream_seed(seed: int, mode: int, class_id: int) -> int:
    return ((seed & 0xFFFFFFFF) ^ (mode << 32) ^ ((class_id * GOLDEN) & MASK64)) & MASK64


def build_map(table: ClassTable, seed: int, mode: int) -> Dict[Key, Key]:
    """{original item: item handed out instead}. Off = identity.

    For each class in ascending id: members sorted by (type, id), one splitmix64 stream seeded
    with class_stream_seed, Fisher-Yates from the last index down (j = next % (i + 1)); member k
    maps to the shuffled list's entry k."""
    if mode == MODE_OFF:
        return {k: k for k in table.keys}
    members: Dict[int, List[Key]] = defaultdict(list)
    for k in table.keys:  # already sorted by (type, id)
        members[table.cls[mode][k]].append(k)
    out: Dict[Key, Key] = {}
    for class_id in sorted(members):
        src = members[class_id]
        dst = list(src)
        state = class_stream_seed(seed, mode, class_id)
        for i in range(len(dst) - 1, 0, -1):
            state, r = _splitmix64(state)
            j = r % (i + 1)
            dst[i], dst[j] = dst[j], dst[i]
        out.update(zip(src, dst))
    return out


def fingerprint(mapping: Dict[Key, Key]) -> str:
    """FNV-1a 64 over (type u8, id u16 BE, new type u8, new id u16 BE) in (type, id) order."""
    h = 0xCBF29CE484222325
    for k in sorted(mapping):
        v = mapping[k]
        for b in struct.pack(">BHBH", k[0], k[1], v[0], v[1]):
            h ^= b
            h = (h * 0x100000001B3) & MASK64
    return f"{h:016X}"


# ---- build step -----------------------------------------------------------------------------

def write_class_table(game_base: Path, user_dlc: Path, model) -> dict:
    """Called by build_mod.py after every table and stage file is written."""
    items, stats = obtainable_items(game_base, user_dlc, model)
    rarities = read_rarities(install_table_paths(game_base, user_dlc))
    table = ClassTable.build(items, model, rarities)
    out = Path(game_base) / "hrmod" / "rando_classes.tsv"
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("w", encoding="utf-8", newline="\n") as f:  # write_text(newline=) is 3.10+
        f.write(table.to_tsv())
    by_type = defaultdict(int)
    for t, *_ in table.rows:
        by_type[t] += 1
    return {**stats, "items": len(table.rows), "by_type": dict(sorted(by_type.items())),
            "balanced_classes": len(set(table.cls[MODE_BALANCED].values())),
            "chaos_classes": len(set(table.cls[MODE_CHAOS].values())),
            "fingerprint_seed1_balanced": fingerprint(build_map(table, 1, MODE_BALANCED))}


# ---- checks (verify_mod.py and `python -m patchers.randomizer --selftest`) -------------------

def check_map(table: ClassTable, mapping: Dict[Key, Key], mode: int) -> None:
    """Permutation of the table's items that never leaves an item's class."""
    keys = set(table.keys)
    assert set(mapping) == keys, "map does not cover exactly the shuffled items"
    assert sorted(mapping.values()) == sorted(keys), "map is not a permutation"
    if mode != MODE_OFF:
        for k, v in mapping.items():
            assert table.cls[mode][k] == table.cls[mode][v], f"{k} -> {v} crosses classes"
            assert table.mask[k] == table.mask[v], f"{k} -> {v} changes who can use it"
            assert k[0] == v[0], f"{k} -> {v} changes category"


def check_table(table: ClassTable) -> None:
    custom = custom_gear_keys()
    bkey: Dict[int, tuple] = {}
    ckey: Dict[int, tuple] = {}
    for t, i, b, c, m, r in table.rows:
        assert t in SHUFFLE_TYPES, f"({t}, {i}) is not a shuffled category"
        assert (t, i) not in custom, f"custom gear ({t}, {i}) is in the shuffle"
        band = rarity_band(r) if t in (3, 4) else 0
        assert bkey.setdefault(b, (t, m, band)) == (t, m, band), f"balanced class {b} is mixed"
        assert ckey.setdefault(c, (t, m)) == (t, m), f"chaos class {c} is mixed"


def selftest() -> None:
    """Data-free checks of the shuffle spec (known answers the C++ port must also give)."""
    st, r = _splitmix64(0)
    assert r == 0xE220A8397B1DCDAF, hex(r)  # splitmix64 reference output for seed 0
    st, r = _splitmix64(st)
    assert r == 0x6E789E6AA1B965F4, hex(r)

    class _M:  # tiny item model: 3 classes of different sizes
        mask = {}
    model = _M()
    items = []
    for i in range(20):
        model.mask[(3, i)] = 0x1 if i < 12 else 0x2
        items.append((3, i))
    for i in range(5):
        model.mask[(6, i)] = 0x1
        items.append((6, i))
    model.mask[(13, 0)] = 0x7FF
    items.append((13, 0))  # consumable: must be left out
    rar = {(3, i): (5 if i % 3 == 0 else 2) for i in range(20)}
    table = ClassTable.build(items, model, rar)
    assert (13, 0) not in table.keys
    check_table(table)
    assert ClassTable.from_tsv(table.to_tsv()).rows == table.rows
    fps = set()
    for mode in (MODE_BALANCED, MODE_CHAOS):
        for seed in (1, 2, 123456, 0xFFFFFFFF):
            m1, m2 = build_map(table, seed, mode), build_map(table, seed, mode)
            assert m1 == m2, "not deterministic"
            check_map(table, m1, mode)
            fps.add(fingerprint(m1))
    assert len(fps) == 8, "seeds / modes collide"
    off = build_map(table, 77, MODE_OFF)
    assert all(k == v for k, v in off.items())
    print(f"[PASS] randomizer selftest (balanced seed 1 on the synthetic table: "
          f"{fingerprint(build_map(table, 1, MODE_BALANCED))})")


if __name__ == "__main__":
    import sys

    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
    selftest()
