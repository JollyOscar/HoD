#!/usr/bin/env python3
"""Offline test of the Hard+ / Legend chest tables (patchers/drops.py, the custom gear wiring in
patchers/gear.py) and of the chest roll model they are checked with (tools/chest_model.py).
No game files: every stage gets made-up chests of each colour, the build's own chain runs on them
with the real mod_config.json, and the promises in drops.py are checked on the result.
    python mod_workspace/tools/tests/loot_tables_test.py
On the real files, verify_mod.py checks the built stages (needs the game)."""
import copy
import json
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace"))
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import chest_model as CM  # noqa: E402
import patchers.drops as D  # noqa: E402
from patchers.gear import ALL_GUARDS, ALL_WEAPONS, wire_custom_gear_drops  # noqa: E402
from patchers.ssd_editor import ChestDrop, SsdFile  # noqa: E402

CFG = json.loads((REPO / "mod_workspace" / "mod_config.json").read_text(encoding="utf-8"))
MAX_POOL_LOSS = float(CFG.get("drops", {}).get("max_pool_loss", 0.10))
fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    print(f"{'PASS' if ok else 'FAIL'}  {what}")
    if not ok:
        fails += 1


# ================================================================ made-up stages

def name26(s: str) -> bytes:
    return s.encode("ascii") + b"\x00" * (26 - len(s))


def chest(kind: int, pool_a: int, pool_b: int, drops) -> bytes:
    payload = bytes([0, 0, 0, kind, 0, 0]) + struct.pack(">Hii", 0, pool_a, pool_b)
    payload += b"".join(struct.pack(">HHI", *d) for d in drops)
    return struct.pack(">HHH", len(payload), 0, 0) + name26("treasureBox") + payload


# Weights like the real tables: boss chests with souls, gear chases at 0.5%-5%, Ch1's doubled
# Summon Spirit, purple chests with rare gear, green / blue with consumables.
BOSS_DROPS = [(6, 40, 100), (3, 0, 5), (3, 6, 8), (4, 240, 10), (4, 243, 15), (3, 72, 30), (4, 238, 40),
              (9, 1, 30), (7, 1, 100), (7, 1, 100), (5, 4, 60), (12, 2, 40)]
BROWN = [(13, 0, 300), (3, 1, 20)]
GREEN = [(13, 34, 100), (4, 70, 30)]
RED = [(4, 80, 1000)]
BLUE = [(13, 0, 200), (13, 37, 100)]
PURPLE = [(4, 237, 5), (3, 137, 10), (4, 249, 30), (9, 2, 15), (8, 6, 40), (13, 62, 20)]
BOSS_FIRST = ("stage00_03_", "stage00_09_", "stage00_10_", "stage00_11_")


def stage(stem: str) -> SsdFile:
    others = [chest(0, 3, -1, BROWN), chest(1, 3, 4, GREEN), chest(5, 3, -1, PURPLE), chest(2, -1, -1, RED),
              chest(3, 4, -1, BLUE), chest(6, 3, -1, BROWN)]
    boss = chest(4, 3, 4, BOSS_DROPS)
    sec3 = b"".join([boss] + others if stem.startswith(BOSS_FIRST) else others + [boss])
    sec0 = struct.pack(">6f", 1, 1, 1, 1, 1, 1)
    off1 = 0x40 + len(sec0)
    head = b"SSD*" + struct.pack(">5I", 0x40, off1, off1, off1, len(sec3)) + struct.pack(">3H", 0, 0, 0)
    raw = head + bytes(0x40 - len(head)) + sec0 + sec3
    return SsdFile.from_bytes(raw + bytes((-len(raw)) % 16))


def model() -> CM.ItemModel:
    """Pools 3 and 4 with items of different owners, so pool shares differ per character."""
    m = CM.ItemModel()
    for i in range(30):
        key = (3, 300 + i)
        m.mask[key] = m.raw_mask[key] = (1 << (i % 11))
        m.pools[3].append(key)
    for i in range(8):
        key = (13, 100 + i)
        m.mask[key] = m.raw_mask[key] = CM.ALL_MASK
        m.pools[4].append(key)
    m.mask[(8, 6)] = m.raw_mask[(8, 6)] = 1 << 6  # a Charlotte spell
    m.mask[(5, 4)] = m.raw_mask[(5, 4)] = 1 << 4  # a Richter subweapon
    m.mask[(13, 62)] = m.raw_mask[(13, 62)] = (1 << 7) | (1 << 8)  # Philosopher's Stone
    return m


def build(stem: str, tier: int, item_model) -> SsdFile:
    """build_mod.py's order for one tier stage file."""
    ssd = stage(stem)
    D.patch_stage_drops(ssd, stem, CFG, tier_level=tier)
    wire_custom_gear_drops(ssd, stem, CFG, tier_level=tier) if tier >= 1 else 0
    if tier >= 1:
        D.keep_vanilla_floors(ssd, stage(stem), stem, item_model, MAX_POOL_LOSS)
    return ssd


def totals(drops) -> dict:
    out = {}
    for d in drops:
        out[(d.item_type, d.item_id)] = out.get((d.item_type, d.item_id), 0) + d.weight
    return out


M = model()
custom_tiers = {(3, w["id"]): (w.get("min_tier", 0), w.get("max_tier", 2)) for w in ALL_WEAPONS}  # tiers it may drop on
custom_tiers.update({(4, g["id"]): (g.get("min_tier", 0), g.get("max_tier", 2)) for g in ALL_GUARDS})
custom_found = {k: set() for k in custom_tiers}
hard_stems = [s for s, (_, hard) in D.STAGE_CHAPTER.items() if hard]
problems = {k: [] for k in ("untouched", "floors", "over", "budget", "pool", "tier_gear", "zero", "kinds", "normal")}
custom_seen = 0

for stem in sorted(D.STAGE_CHAPTER):
    vanilla = stage(stem)
    plain = build(stem, 0, M)
    if plain.to_bytes() != vanilla.to_bytes():
        problems["normal"].append(stem)
    if stem not in hard_stems:
        continue
    for tier in (1, 2):
        ssd = build(stem, tier, M)
        boss_m, boss_v = ssd.boss_chest(stem), vanilla.boss_chest(stem)
        kinds = [D.classify_chest(stem, c, boss_m) for c in ssd.chests()]
        if sorted(kinds) != sorted(["boss", "brown", "brown", "green", "purple", "red", "blue"]):
            problems["kinds"].append((stem, kinds))
        for c, v in zip(ssd.chests(), vanilla.chests()):
            kind = D.classify_chest(stem, c, boss_m)
            got, want = c.get_chest_drops(), v.get_chest_drops()
            if kind in ("brown", "red"):
                if c.to_bytes() != v.to_bytes():
                    problems["untouched"].append((stem, tier, kind))
                continue
            g, w = totals(got), totals(want)
            low = [(k, g.get(k, 0), wv) for k, wv in w.items() if g.get(k, 0) < wv]
            if low:
                problems["floors"].append((stem, tier, kind, low))
            if M.fullest_list(got)[0] > 1000:
                problems["over"].append((stem, tier, kind, M.fullest_list(got)))
            # A chest whose vanilla entries alone fill the budget still keeps each addition at 5
            # (0.5%), so it does not vanish (keep_vanilla_floors).
            budget = max(D.TIER_BUDGETS[kind], sum(w.values()) + 5 * len(set(g) - set(w)))
            if sum(g.values()) > budget:
                problems["budget"].append((stem, tier, kind, sum(g.values()), budget))
            _, _, pa, pb = v.get_chest_header()
            for cid in CM.CHAR_IDS:
                vs, n = M.pool_share(want, pa, pb, cid)
                if n and vs > 0 and M.pool_share(got, pa, pb, cid)[0] < vs * (1 - MAX_POOL_LOSS) - 1e-6:
                    problems["pool"].append((stem, tier, kind, cid))
            for k in g:
                if k in custom_tiers:
                    custom_seen += 1
                    custom_found[k].add(tier)
                    lo, hi = custom_tiers[k]
                    if not lo <= tier <= hi:
                        problems["tier_gear"].append((stem, tier, k))
            if any(d.weight == 0 for d in got):
                problems["zero"].append((stem, tier, kind))

for key, what in (("normal", "Normal and plain Hard stay byte for byte vanilla"),
                  ("kinds", "chest colours read back as built"),
                  ("untouched", "brown and red chests are never touched on Hard+ / Legend"),
                  ("floors", "no vanilla entry ends below its vanilla Hard weight (duplicates counted together)"),
                  ("over", "no character's own list in a chest is over 1000 (the roll is per mille)"),
                  ("budget", "every chest stays inside its colour's budget (drops.TIER_BUDGETS, or vanilla + 0.5% per addition)"),
                  ("pool", f"no character loses more than {MAX_POOL_LOSS:.0%} of a chest's random pool share"),
                  ("tier_gear", "custom gear only on the tiers its min_tier and max_tier allow"),
                  ("zero", "no entry is left at weight 0")):
    bad = problems[key]
    check(not bad, what + (f": {bad[:3]}" if bad else ""))
check(custom_seen > 0, f"custom gear was wired in at all ({custom_seen} entries over all stages and tiers)")
# Every placed item drops on each tier from its min_tier (Hard+ at the lowest) to its max_tier, none missing.
# ("chest_pool" gear needs a chest with that pool, which the made-up chests may not have.)
specs = [((3, w["id"]), w) for w in ALL_WEAPONS] + [((4, g["id"]), g) for g in ALL_GUARDS]
missing = [(s["name"], sorted(custom_found[k])) for k, s in specs if s["drops"] and "chest_pool" not in s
           and custom_found[k] != set(range(max(1, s.get("min_tier", 0)), s.get("max_tier", 2) + 1))]
check(not missing, "every placed item drops on all of its tiers, Hard+ only gear on Hard+ alone"
      + (f": {missing[:3]}" if missing else ""))

legend_more = 0
for stem in hard_stems:
    h1, h2 = build(stem, 1, M), build(stem, 2, M)
    c1, c2 = h1.boss_chest(stem), h2.boss_chest(stem)
    k1, k2 = totals(c1.get_chest_drops()), totals(c2.get_chest_drops())
    hardplus_only = {k for k in k1 if custom_tiers.get(k, (0, 2))[1] < 2}
    legend_more += len(k2) >= len(k1) - len(hardplus_only)
check(legend_more == len(hard_stems), "Legend's boss chest lists at least what Hard+'s does, but for the Hard+ only gear")

# ================================================================ the helpers on their own

def upsert(drops, adds, cap):
    return [(d.item_type, d.item_id, d.weight) for d in D._upsert_drops([ChestDrop(*d) for d in drops], adds, cap)]


check(upsert([(3, 1, 10), (13, 0, 50)], [((3, 1), 40), ((4, 2), 20)], 1000) == [(3, 1, 40), (13, 0, 50), (4, 2, 20)],
      "_upsert_drops raises a listed item to the extra's weight, appends new ones")
check(upsert([(3, 1, 60)], [((3, 1), 40)], 1000) == [(3, 1, 60)], "...and never lowers a listed item")
check(upsert([(3, 1, 10), (3, 1, 10)], [((3, 1), 30)], 1000) == [(3, 1, 30), (3, 1, 10)],
      "...keeps a vanilla duplicate as its own entry")
scaled = upsert([(13, 0, 300), (3, 1, 100)], [((4, 2), 100)], 250)
check(sum(w for *_, w in scaled) <= 250 + 5 and all(w >= 5 for *_, w in scaled), f"...scales to its cap, 5 at least ({scaled})")

never_lower = True
for t in (3, 4, 5, 6, 7, 8, 9, 12, 13):
    for hard in (False, True):
        for scale in (0.5, 1.0, 1.25):
            for w in range(0, 400, 3):
                if D._boost_boss_drop_weight(ChestDrop(t, 0, w), hard, {"chase_scale": scale}) < w:
                    never_lower = False
check(never_lower, "a boss chest boost never lowers a weight, whatever chase_scale")
check(D._boost_boss_drop_weight(ChestDrop(6, 1, 50), True, CFG["drops"]) == CFG["drops"]["hard_boss_soul_weight"],
      "boss souls go to hard_boss_soul_weight")
check(D._boost_boss_drop_weight(ChestDrop(5, 1, 33), True, CFG["drops"]) == 33, "subweapons keep their weight")
check([D._boost_boss_drop_weight(ChestDrop(3, 0, w), True, {}) for w in (5, 8, 10, 20, 30, 40, 60, 100)]
      == [35, 40, 45, 50, 55, 56, 70, 100], "Hard gear chase steps (0.5% -> 3.5% ... capped at 7%, never lower)")
check([D._boost_boss_drop_weight(ChestDrop(4, 0, w), False, {}) for w in (5, 20, 40, 50, 60, 100)]
      == [50, 50, 65, 70, 80, 100], "Normal gear chase steps (up to 8%)")

cfg_on = copy.deepcopy(CFG)
cfg_on["enemy_drops"]["enabled"] = True


def enemies(*rows) -> bytes:
    out = b"ENEM" + struct.pack(">II", 1, len(rows))
    for fields in rows:
        u16 = [0] * 48
        for i, v in fields.items():
            u16[i] = v
        out += struct.pack(">48H", *u16)
    return out


raw = enemies({18: 6, 22: 8, 14: 3, 35: 10}, {18: 6, 22: 0}, {18: 6, 22: 30, 16: 4, 36: 60}, {14: 3, 35: 0})
same, info = D.patch_enemy_params(raw, CFG)
check(same == raw and info.get("vanilla"), "EnemyParam stays vanilla while enemy_drops is off (the shipped setting)")
out, info = D.patch_enemy_params(raw, cfg_on)
u = [struct.unpack(">48H", out[12 + i * 96: 108 + i * 96]) for i in range(4)]
check(u[0][22] == CFG["enemy_drops"]["soul_rare"] and u[0][35] == CFG["enemy_drops"]["item_rare"], "enabled: rare souls and items lifted")
check(u[1][22] == 0, "enabled: a soul rate of 0 (bosses) stays 0")
check(u[2][22] == CFG["enemy_drops"]["soul_high"] and u[2][36] == 90, "enabled: mid rates lifted")
check(u[3][35] == 0 and len(out) == len(raw), "enabled: a rate of 0 stays 0, size unchanged")
check(info == {"souls_patched": 2, "items_patched": 2}, f"enabled: counts ({info})")
# Known, not fixed (enemy_drops is off in mod_config.json): an item rate above 150 comes out as 150,
# lower than vanilla, although the docstring says these are boosts. Reported in the pull request.
hi, _ = D.patch_enemy_params(enemies({14: 3, 35: 200}), cfg_on)
print(f"NOTE  enabled: an item rate of 200 becomes {struct.unpack('>48H', hi[12:108])[35]} (lower; see the pull request)")

# ================================================================ chest_model.ItemModel.roll

m = model()
drops = [ChestDrop(3, 300, 100), ChestDrop(8, 6, 50), ChestDrop(13, 0, 150)]
for cid in CM.CHAR_IDS:
    r = m.roll(drops, 3, 4, cid)
    if abs(sum(p for p, _ in r.values()) - 1000) > 1e-6:
        check(False, f"character {cid}: chances add up to 1000")
        break
else:
    check(True, "every character's chances add up to 1000 per mille")
soma, charlotte = m.roll(drops, 3, 4, 1), m.roll(drops, 3, 4, 7)
check((8, 6) in charlotte and (8, 6) not in soma, "a listed item only rolls for who can use it")
check(soma[(3, 300)][1] == "LP" and soma[(13, 100)][1] == "P" and soma[(13, 0)][1] == "L", "L / P / LP marks")
pool_soma = [k for k in m.pool_items(3, 4, 1)]
check(abs(soma[(13, 100)][0] - (1000 - 250) / len(pool_soma)) < 1e-9, "what the list leaves is split evenly over the pool")
check(m.roll([ChestDrop(13, 0, 300)], -1, -1, 1) == {(13, 0): (300.0, "L"), CM.EMPTY_POOL_FALLBACK: (700.0, "P")},
      "no pool: the rest is the 2000G gold bag")
over = m.roll([ChestDrop(13, 0, 1500), ChestDrop(13, 1, 500)], 3, -1, 1)
check(over == {(13, 0): (750.0, "L"), (13, 1): (250.0, "L")}, "a list over 1000 rolls in 0..sum, the pool gets nothing")
# fullest_list: the limit of 1000 counts what one character can use, never the whole chest
m.mask[(3, 172)], m.raw_mask[(3, 172)] = 0, 1 << 11  # one of Sorin's own swords
crowded = [ChestDrop(13, 0, 600), ChestDrop(8, 6, 300), ChestDrop(5, 4, 200), ChestDrop(3, 172, 350)]
check(sum(d.weight for d in crowded) == 1450 and m.fullest_list(crowded) == (950, CM.SORIN_ID),
      f"a chest over 1000 in all is fine while every character stays under it, Sorin counted too ({m.fullest_list(crowded)})")
check(m.fullest_list(crowded + [ChestDrop(8, 6, 101)]) == (1001, 7), "...one character over 1000 is found")
check(m.roll(crowded, -1, -1, 7)[(8, 6)] == (300.0, "L") and m.roll(crowded, -1, -1, 5)[(5, 4)] == (200.0, "L"),
      "...and up to it every item's chance is its own weight")
share, n = m.pool_share(drops, 3, 4, 1)
check(n == len(pool_soma) and abs(share - 750) < 1e-9, "pool_share agrees with roll")
check(m.pool_share(drops, -1, -1, 1) == (0.0, 0), "pool_share of no pool")
check(m.usable((1, 5), 3) and not m.usable((8, 6), 1) and m.usable((99, 1), 5), "gold for all, spells by mask, unknown items for all")
check(m.usable((13, 62), 8) and m.usable((13, 62), 9) and not m.usable((13, 62), 1), "Philosopher's Stone: Yoko and Maria")

# misplaced_five_stars: a 5-star item belongs where vanilla Hard gives it
five = {(3, 0), (3, 145)}
van = {"s": [([ChestDrop(3, 0, 5)], -1, -1), ([ChestDrop(13, 0, 5)], -1, -1)]}
ok_tiers = {"s": [([ChestDrop(3, 0, 50), ChestDrop(3, 145, 10)], -1, -1), ([ChestDrop(13, 0, 5)], -1, -1)]}
bad_tiers = {"s": [([ChestDrop(3, 0, 50)], -1, -1), ([ChestDrop(3, 0, 5), ChestDrop(3, 145, 5)], -1, -1)]}
check(CM.misplaced_five_stars(m, van, ok_tiers, five, {(3, 145): (3, 0)}) == [], "5-star gear (and its +1) where vanilla has it")
check(CM.misplaced_five_stars(m, van, bad_tiers, five, {(3, 145): (3, 0)}) == [("s", 1, (3, 0)), ("s", 1, (3, 145))],
      "5-star gear (and its +1) in another chest is reported")
check(CM.misplaced_five_stars(m, van, bad_tiers, five, {(3, 145): (3, 0)}, allowed=[("s", (3, 0)), ("s", (3, 145))]) == [],
      "...unless allowed")

print(f"\n{fails} failed" if fails else "\nall loot table checks passed")
sys.exit(1 if fails else 0)
