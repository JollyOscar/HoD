#!/usr/bin/env python3
"""Offline test of the Loot Randomizer's reference shuffle (patchers/randomizer.py).
No game files needed:  python mod_workspace/tools/tests/randomizer_test.py

The engine has its own copy of the shuffle (recomp_build/.../randomizer_core.h). Both copies are
checked against the same fixture in tools/tests/data/: rando_classes_sample.tsv (a made-up class
table, no game data) and rando_expected.tsv (the fingerprint of every mode and seed below). This
test rebuilds both files from the recipe here; randomizer_core_test.cpp reads them and must get
the same fingerprints. If the shuffle changes on purpose, rewrite the fixture with
    python mod_workspace/tools/tests/randomizer_test.py --write
and say so in the pull request: every seed's map changes for everyone at once."""
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace"))
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import patchers.randomizer as R  # noqa: E402

DATA = Path(__file__).resolve().parent / "data"
SAMPLE = DATA / "rando_classes_sample.tsv"
EXPECTED = DATA / "rando_expected.tsv"
SEEDS = (0, 1, 2, 7, 123456, 999999, 0x7FFFFFFF, 0xFFFFFFFF)

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    print(f"{'PASS' if ok else 'FAIL'}  {what}")
    if not ok:
        fails += 1


class Model:
    """A made-up item model: who can use what, as patchers/randomizer.py reads it."""

    def __init__(self):
        self.mask = {}
        self.raw_mask = {}


def sample_table() -> R.ClassTable:
    """Classes of different sizes (1 to 40 members), all shuffled categories, every rarity band,
    Sorin-only items (mask 0 for vanilla characters, his own bit in raw_mask), plus items that
    must stay out: gold, a consumable, the mod's own +1/+2 gear, an item with no record."""
    model = Model()
    items, rar = [], {}

    def add(t, i, mask, rarity=0, raw=None):
        model.mask[(t, i)] = mask
        if raw is not None:
            model.raw_mask[(t, i)] = raw
        items.append((t, i))
        if rarity:
            rar[(t, i)] = rarity

    for i in range(40):  # weapons: two masks, three bands
        add(3, i, 0x001 if i < 25 else 0x3FF, rarity=(1, 2, 3, 4, 5)[i % 5])
    for i in range(12):  # armour
        add(4, i, 0x7FF, rarity=(2, 3, 5)[i % 3])
    for t, n, mask in ((5, 9, 0x010), (6, 17, 0x001), (7, 4, 0x002), (8, 6, 0x040),
                       (9, 11, 0x020), (10, 3, 0x080), (11, 2, 0x100), (12, 5, 0x400)):
        for i in range(n):
            add(t, i, mask)
    add(6, 500, 0x004)  # a class of one (no other soul has this mask)
    for i in range(3):  # Sorin's own weapons: no vanilla character, his bit as stored
        add(3, 400 + i, 0, rarity=5, raw=R.SORIN_ONLY_MASK)
    custom = sorted(R.custom_gear_keys())[0]
    add(*custom, 0x7FF, rarity=5)  # the mod's own tier gear: never shuffled
    add(1, 0, 0x7FF)  # gold
    add(13, 0, 0x7FF)  # High Potion
    items.append((3, 999))  # no record in the model
    return R.ClassTable.build(items, model, rar)


def expected_text(table: R.ClassTable) -> str:
    lines = ["# mode\tseed\tfingerprint (patchers/randomizer.py build_map + fingerprint)"]
    for mode in (R.MODE_OFF, R.MODE_BALANCED, R.MODE_CHAOS):
        for seed in SEEDS:
            lines.append(f"{mode}\t{seed}\t{R.fingerprint(R.build_map(table, seed, mode))}")
    return "\n".join(lines) + "\n"


table = sample_table()
if "--write" in sys.argv:
    DATA.mkdir(exist_ok=True)
    SAMPLE.write_text(table.to_tsv(), encoding="utf-8", newline="\n")
    EXPECTED.write_text(expected_text(table), encoding="utf-8", newline="\n")
    print(f"wrote {SAMPLE.name} and {EXPECTED.name}")

# ---- the module's own data-free self-test (known splitmix64 outputs etc.)
try:
    R.selftest()
    check(True, "patchers/randomizer.py selftest")
except AssertionError as e:
    check(False, f"patchers/randomizer.py selftest: {e}")

# ---- the fixture the C++ test reads is this recipe's output
check(SAMPLE.read_text(encoding="utf-8") == table.to_tsv(), "rando_classes_sample.tsv matches the recipe (else run with --write)")
check(EXPECTED.read_text(encoding="utf-8") == expected_text(table), "rando_expected.tsv matches the recipe (else run with --write)")

# ---- what goes into the table
keys = set(table.keys)
check(all(k[0] in R.SHUFFLE_TYPES for k in keys), "only shuffled categories")
check((1, 0) not in keys and (13, 0) not in keys, "gold and consumables stay vanilla")
check(not (keys & R.custom_gear_keys()), "the mod's +1/+2 gear stays out")
check((3, 999) not in keys, "an item with no table record stays out")
check(all((3, 400 + i) in keys for i in range(3)), "Sorin's own items are shuffled")
R.check_table(table)
check(True, "check_table: every class holds one category, mask and band")
check(R.ClassTable.from_tsv(table.to_tsv()).rows == table.rows, "TSV round trip")

# ---- classes
cls_b, cls_c = table.cls[R.MODE_BALANCED], table.cls[R.MODE_CHAOS]
check(cls_c[(3, 0)] == cls_c[(3, 4)] and cls_b[(3, 0)] != cls_b[(3, 4)], "Balanced splits rarity bands, Chaos does not")
check(cls_b[(3, 0)] == cls_b[(3, 1)], "1 and 2 stars share a band")
check(cls_b[(3, 3)] == cls_b[(3, 4)], "4 and 5 stars share a band")
check(cls_c[(3, 0)] != cls_c[(3, 30)], "a different character mask is a different class")
for m in (R.MODE_BALANCED, R.MODE_CHAOS):
    sorin_ids = {table.cls[m][k] for k in keys if table.mask[k] == R.SORIN_ONLY_MASK}
    other_ids = {table.cls[m][k] for k in keys if table.mask[k] != R.SORIN_ONLY_MASK}
    check(min(sorin_ids) > max(other_ids), f"Sorin-only classes are numbered last ({R.MODE_NAMES[m]})")
check(all(table.mask[(3, 400 + i)] == R.SORIN_ONLY_MASK for i in range(3)), "Sorin-only items keep his bit as their mask")
check(R.rarity_band(0) == 0 and R.rarity_band(2) == 0 and R.rarity_band(3) == 1 and R.rarity_band(4) == 2
      and R.rarity_band(5) == 2, "rarity bands")

# Adding Sorin must not renumber anybody else's classes (class ids seed the shuffle).
without = R.ClassTable([r for r in table.rows if r[4] != R.SORIN_ONLY_MASK])
without = R.ClassTable.build(without.keys, type("M", (), {"mask": table.mask, "raw_mask": {}})(), table.rarity)
same = all(without.cls[m][k] == table.cls[m][k] for m in (1, 2) for k in without.keys)
check(same, "removing Sorin's items leaves every other class id as it is")
check(all(R.build_map(without, s, R.MODE_BALANCED)[k] == R.build_map(table, s, R.MODE_BALANCED)[k]
          for s in (1, 99) for k in without.keys), "...and so every other item's shuffle")

# ---- the shuffle
for mode in (R.MODE_BALANCED, R.MODE_CHAOS):
    for seed in SEEDS:
        m = R.build_map(table, seed, mode)
        R.check_map(table, m, mode)
check(True, "every map is a permutation inside its classes")
check(all(k == v for k, v in R.build_map(table, 5, R.MODE_OFF).items()), "Off is the identity")
check(R.build_map(table, 0x1_0000_0001, R.MODE_CHAOS) == R.build_map(table, 1, R.MODE_CHAOS), "the seed is 32 bits, as in the engine")
fps = {R.fingerprint(R.build_map(table, s, m)) for m in (1, 2) for s in SEEDS}
check(len(fps) == 2 * len(SEEDS), "every seed and mode gives its own map")
moved = sum(k != v for k, v in R.build_map(table, 1, R.MODE_CHAOS).items())
check(moved > len(keys) // 2, f"a shuffle moves most items ({moved} of {len(keys)})")
one = R.build_map(table, 1, R.MODE_BALANCED)
check(one[(6, 500)] == (6, 500), "a class of one keeps its item")

# Fisher-Yates is fair: over many seeds every member of a 3-item class lands everywhere about
# equally often (2000 seeds, each of the 9 slots expected 667 times).
cls3 = [k for k in table.keys if cls_b[k] == cls_b[(3, 400)]]
counts = {}
for seed in range(2000):
    m = R.build_map(table, seed, R.MODE_BALANCED)
    for k in cls3:
        counts[(k, m[k])] = counts.get((k, m[k]), 0) + 1
check(len(counts) == 9 and all(560 < c < 780 for c in counts.values()), f"uniform over seeds ({sorted(counts.values())})")

# fingerprint covers type and id big-endian, in (type, id) order
fp_manual = 0xCBF29CE484222325
for k in sorted(one):
    for b in struct.pack(">BHBH", *k, *one[k]):
        fp_manual = ((fp_manual ^ b) * 0x100000001B3) & ((1 << 64) - 1)
check(R.fingerprint(one) == f"{fp_manual:016X}", "fingerprint = FNV-1a 64 of the map")

# ---- enemy drops parser (EnemyParam layout: 96-byte records, 48 big-endian u16)
def enemy(fields: dict) -> bytes:
    u16 = [0] * 48
    for i, v in fields.items():
        u16[i] = v
    return struct.pack(">48H", *u16)

enem = b"ENEM" + struct.pack(">II", 1, 4) + b"".join([
    enemy({14: 3, 15: 10, 35: 20, 16: 4, 17: 7, 36: 0, 18: 6, 19: 33, 22: 15}),  # drop 2 rate 0
    enemy({14: 0, 15: 5, 35: 50, 18: 6, 19: 1, 22: 0}),  # no item type, soul rate 0 (a boss)
    enemy({14: 0xFFFF, 15: 1, 35: 10, 16: 13, 17: 2, 36: 30}),  # 0xFFFF = none
    enemy({}),
])
check(R.enemy_drops(enem) == [(3, 10), (6, 33), (13, 2)], f"enemy drops with a non-zero rate ({R.enemy_drops(enem)})")

# ---- rarities read from WEPN / GURD records (u16 72 / 36), later tables win
import tempfile  # noqa: E402

with tempfile.TemporaryDirectory() as tmp:
    def table_file(name: str, magic: bytes, start: int, rarities: list, field: int, words: int) -> Path:
        recs = b""
        for r in rarities:
            u16 = [0] * words
            u16[field] = r
            recs += struct.pack(f">{words}H", *u16)
        p = Path(tmp) / name
        p.write_bytes(magic + struct.pack(">IIII", 1, len(rarities), start, 0) + recs)
        return p

    paths = [table_file("a_wepn.dat", b"WEPN", 0, [1, 3, 5], 72, 80),
             table_file("b_wepn.dat", b"WEPN", 2, [4], 72, 80),  # overrides id 2
             table_file("gurd.dat", b"GURD", 10, [2, 5], 36, 40),
             table_file("soul.dat", b"SOUL", 0, [9], 3, 8)]  # no rarity field: ignored
    got = R.read_rarities(paths)
    check(got == {(3, 0): 1, (3, 1): 3, (3, 2): 4, (4, 10): 2, (4, 11): 5}, f"read_rarities ({got})")

print(f"\n{fails} failed" if fails else "\nall randomizer checks passed")
sys.exit(1 if fails else 0)
