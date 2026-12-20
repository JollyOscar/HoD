#!/usr/bin/env python3
"""Loot Randomizer spoiler log: what every item turns into for one seed, and what each chest of a
chapter now lists. Reads the built install (hrmod/rando_classes.tsv, item names from
hrmod/loot_catalog.tsv, stage files), so it shows exactly what the engine does.

    python mod_workspace\\tools\\rando_spoiler.py --seed 123456                 # whole item map
    python mod_workspace\\tools\\rando_spoiler.py --seed 123456 --mode chaos --chapter 1 --difficulty hard
    python mod_workspace\\tools\\rando_spoiler.py --seed 123456 --fingerprint   # map code only

The map code printed first is what F6 > Expansion > Loot Randomizer shows (first 8 hex digits).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
for p in (WORKSPACE, WORKSPACE / "tools"):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import hod_paths  # noqa: E402
from patchers import randomizer as R  # noqa: E402
from patchers.drops import STAGE_CHAPTER, classify_chest  # noqa: E402
from patchers.ssd_editor import SsdFile  # noqa: E402

TYPE_NAMES = {3: "Weapon", 4: "Armour", 5: "Subweapon", 6: "Soul", 7: "Dark Magic", 8: "Spell",
              9: "Glyph", 10: "Spirit", 11: "Beast", 12: "Martial Art", 13: "Consumable", 1: "Gold"}
SUFFIX = {"normal": "_set", "hard": "_set_hard", "hardplus": "_set_hardplus", "legend": "_set_legend"}


def load_names(game_base: Path) -> dict:
    names = {}
    cat = game_base / "hrmod" / "loot_catalog.tsv"
    if cat.exists():
        for line in cat.read_text(encoding="utf-8").splitlines():
            f = line.split("\t")
            if f[0] == "N" and len(f) >= 5:
                names[(int(f[1]), int(f[2]))] = f[4]
    return names


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seed", type=int, required=True)
    ap.add_argument("--mode", choices=["balanced", "chaos"], default="balanced")
    ap.add_argument("--target", choices=["stable", "sandbox"], default="sandbox")
    ap.add_argument("--chapter", type=int, help="list this chapter's chests (1-11)")
    ap.add_argument("--difficulty", choices=list(SUFFIX), default="normal")
    ap.add_argument("--fingerprint", action="store_true", help="print the map code only")
    args = ap.parse_args()

    hod_paths.set_target(args.target)
    game_base, user_dlc = hod_paths.game_base(), hod_paths.user_dlc()
    table = R.ClassTable.from_tsv((game_base / "hrmod" / "rando_classes.tsv").read_text(encoding="utf-8"))
    mode = R.MODE_BALANCED if args.mode == "balanced" else R.MODE_CHAOS
    mapping = R.build_map(table, args.seed & 0xFFFFFFFF, mode)
    fp = R.fingerprint(mapping)
    print(f"Loot Randomizer {args.mode} seed {args.seed}: map code {fp[:8]} (fingerprint {fp}), "
          f"{len(mapping)} items, {sum(k != v for k, v in mapping.items())} moved")
    if args.fingerprint:
        return 0
    names = load_names(game_base)

    def nm(k):
        return f"{names.get(k, '?')} [{k[0]}:{k[1]}]"

    if args.chapter:
        stem = next((s for s, (ch, hard) in STAGE_CHAPTER.items() if ch == args.chapter and not hard), None)
        assert stem, f"no chapter {args.chapter}"
        fname = stem.replace("_set", SUFFIX[args.difficulty]) + ".dat"
        files = list((game_base / "stage").glob(fname)) + list(Path(user_dlc).rglob(fname))
        assert files, f"{fname} not found"
        ssd = SsdFile.load(files[0])
        boss = ssd.boss_chest(stem + ("_hard" if args.difficulty != "normal" else ""))
        for n, chest in enumerate(ssd.chests()):
            kind = classify_chest(stem, chest, boss)
            _, _, pa, pb = chest.get_chest_header()
            print(f"\nChest {n} ({kind}, x {chest.x}, y {chest.y}, pools {pa}/{pb}):")
            for d in chest.get_chest_drops():
                k = (d.item_type, d.item_id)
                v = mapping.get(k, k)
                arrow = "->" if v != k else "=="
                print(f"  {d.weight / 10:5.1f}%  {nm(k)} {arrow} {nm(v)}")
            pool = [k for p in (pa, pb) if p >= 0 for k in R_pool(p)]
            if pool:
                print(f"  pool items ({len(pool)}) roll through the same map")
        return 0

    for t in sorted({k[0] for k in mapping}):
        print(f"\n== {TYPE_NAMES.get(t, t)} ==")
        for k in sorted(k for k in mapping if k[0] == t):
            if mapping[k] != k:
                print(f"  {nm(k)} -> {nm(mapping[k])}")
    return 0


def R_pool(pool_id: int):
    from chest_model import ItemModel

    if not hasattr(R_pool, "model"):
        R_pool.model = ItemModel.from_install(hod_paths.game_base(), hod_paths.user_dlc())
    return R_pool.model.pools.get(pool_id, [])


if __name__ == "__main__":
    sys.exit(main())
