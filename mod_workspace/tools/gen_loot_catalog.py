#!/usr/bin/env python3
"""Generate the in-game Drop Table Viewer catalog (v3 Expansion).

Reads the FINAL built stage files (Normal / Hard / Hard+ / Legend for Ch1-11) plus the
final item tables + English TXRC text, classifies every treasureBox with the exact same
classifier the drop patcher uses (patchers.drops.classify_chest), and writes a compact
TSV that harmonyrecomp.exe loads at runtime:

    game/assets/data/hrmod/loot_catalog.tsv

Line formats (tab separated, UTF-8):
    V  <catalog_version>  <mod_version>
    N  <item_type>  <item_id>  <rarity>  <name>
    D  <chapter>  <mode>  <class>  <chest_count>  <item_type>  <item_id>  <w_min>  <w_max>  <chests_with_item>
    C  <chapter>  <mode>  <class>  <char_id>  <chest_count>  <item_type>  <item_id>  <min>  <max>
       <chests_with_item>  <source>

mode: 0 = Normal, 1 = Hard, 2 = Hard+, 3 = Legend
class: boss | purple | green | blue | brown | red (colour from the chest type byte)
D rows: the base per-mille roll weights stored in the stage file (before LCK scaling).
C rows (catalog v3): what a chest really gives each character (char_id 1..11, 12 when the
build has Sorin's gear, 13 when it has Rafe's), the stage file's
list plus the random pool the game adds for that character (tools/chest_model.py), as the chance
per chest in hundredths of a percent (base luck, solo). source: L listed, P pool, LP both.
"""
from __future__ import annotations

import json
import sys
from collections import defaultdict
from pathlib import Path
from typing import Dict, List, Tuple

WORKSPACE = Path(__file__).resolve().parent.parent
MOD_ROOT = WORKSPACE.parent
if str(WORKSPACE) not in sys.path:
    sys.path.insert(0, str(WORKSPACE))
if str(WORKSPACE / "tools") not in sys.path:
    sys.path.insert(0, str(WORKSPACE / "tools"))

from patchers.drops import STAGE_CHAPTER, classify_chest  # noqa: E402
from patchers.ssd_editor import SsdFile  # noqa: E402
from txrc_tool import TxrcFile  # noqa: E402
from hod_inspector import MAGIC_TO_ITEM_TYPE, parse_item_table  # noqa: E402
from chest_model import CHAR_IDS, RAFE_ID, SORIN_ID, ItemModel  # noqa: E402
from patchers import rafe_gear, sorin_gear  # noqa: E402

import hod_paths  # noqa: E402  (HOD_TARGET picks stable or sandbox)

GAME_BASE = hod_paths.game_base()
USER_DLC = hod_paths.user_dlc()
OUT_PATH = GAME_BASE / "hrmod" / "loot_catalog.tsv"
CATALOG_VERSION = 3

TIER_FILES: List[Tuple[str, int]] = [
    ("_set", 0),
    ("_set_hard", 1),
    ("_set_hardplus", 2),
    ("_set_legend", 3),
]
CLASS_ORDER = ["boss", "purple", "green", "blue", "brown", "red"]


def _clean(s: str) -> str:
    return " ".join(str(s).replace("\t", " ").split())


def load_item_meta() -> Dict[Tuple[int, int], Tuple[int, str]]:
    meta: Dict[Tuple[int, int], Tuple[int, str]] = {}
    # Gold bags (type 1). Values from sub_823C9C98 (GetItemGoldValue): a compare chain on the
    # global id, 1..7 -> 1, 10, 50, 100, 500, 1000, 2000 G; gold id N is global id 1 + N.
    gold_labels = {
        0: "Gold (1G)",
        1: "Gold (10G)",
        2: "Gold (50G)",
        3: "Gold (100G)",
        4: "Gold (500G)",
        5: "Gold (1000G)",
        6: "Gold (2000G)",
    }
    for gid, lbl in gold_labels.items():
        meta[(1, gid)] = (1, lbl)
    # Base tables + base English text
    base_tx_path = GAME_BASE / "text" / "textres_en.txrc"
    base_tx = TxrcFile.load(base_tx_path) if base_tx_path.exists() else None
    for p in sorted((GAME_BASE / "player").glob("*.dat")):
        _add_table(p, base_tx, meta)
    # DLC tables + that package's English text (custom +1/+2 gear lives in DLC tables)
    if USER_DLC.exists():
        for pkg in sorted(USER_DLC.iterdir()):
            if not pkg.is_dir():
                continue
            en = sorted(pkg.rglob("*_en.txrc"))
            tx = TxrcFile.load(en[0]) if en else None
            for p in sorted(pkg.rglob("data/item/*.dat")):
                _add_table(p, tx or base_tx, meta)
    return meta


def _add_table(path: Path, tx, meta: Dict[Tuple[int, int], Tuple[int, str]]) -> None:
    try:
        magic = path.read_bytes()[:4].decode("ascii", errors="replace")
    except OSError:
        return
    itype = MAGIC_TO_ITEM_TYPE.get(magic)
    if itype is None:
        return
    try:
        tbl = parse_item_table(path, tx)
    except Exception as exc:  # pragma: no cover - diagnostic only
        print(f"[WARN] skip {path.name}: {exc}")
        return
    for r in tbl["records"]:
        nm = _clean(r.get("name", ""))
        if nm:
            rarity = int(r.get("rarity", 0) or 0)
            if rarity <= 0:
                # Default sensible rarities for skills/souls/consumables without explicit stars
                rarity = 4 if itype in (6, 8, 9) else (3 if itype in (5, 7, 10, 11) else 2)
            meta[(itype, int(r["id"]))] = (rarity, nm)


def stage_files() -> List[Tuple[Path, str, int, int]]:
    """(path, classify_stem, chapter, mode) for every final stage file present."""
    out: List[Tuple[Path, str, int, int]] = []
    normal_stems = sorted(s for s, (_, hard) in STAGE_CHAPTER.items() if not hard)
    for stem in normal_stems:
        chapter, _ = STAGE_CHAPTER[stem]
        prefix = stem[: -len("_set")]
        for suffix, mode in TIER_FILES:
            fname = f"{prefix}{suffix}.dat"
            hits = list((GAME_BASE / "stage").glob(fname))
            if not hits and USER_DLC.exists():
                hits = list(USER_DLC.rglob(f"data/stage/{fname}"))
            if not hits:
                continue
            classify_stem = f"{prefix}_set" if mode == 0 else f"{prefix}_set_hard"
            out.append((hits[0], classify_stem, chapter, mode))
    return out


def main() -> int:
    meta = load_item_meta()
    cfg_path = WORKSPACE / "mod_config.json"
    mod_version = "?"
    if cfg_path.exists():
        mod_version = json.loads(cfg_path.read_text(encoding="utf-8")).get("mod_version", "?")

    rows: List[str] = [f"V\t{CATALOG_VERSION}\t{mod_version}"]
    char_rows: List[str] = []
    used: set = set()
    n_tables = 0
    model = ItemModel.from_install(GAME_BASE, USER_DLC)
    has_sorin = bool(model.raw_mask.get((3, sorin_gear.FIRST_WEAPON), 0) & sorin_gear.SORIN_BIT)
    has_rafe = bool(model.raw_mask.get((3, rafe_gear.FIRST_WEAPON), 0) & rafe_gear.RAFE_BIT)
    char_ids = list(CHAR_IDS) + ([SORIN_ID] if has_sorin else []) + ([RAFE_ID] if has_rafe else [])
    for path, stem, chapter, mode in stage_files():
        ssd = SsdFile.load(path)
        boss = ssd.boss_chest(stem)
        per_class: Dict[str, List] = defaultdict(list)
        per_class_pools: Dict[str, List] = defaultdict(list)
        for chest in ssd.chests():
            kind = classify_chest(stem, chest, boss)
            per_class[kind].append(chest.get_chest_drops())
            _, _, pool_a, pool_b = chest.get_chest_header()
            per_class_pools[kind].append((chest.get_chest_drops(), pool_a, pool_b))
        for kind in CLASS_ORDER:
            chests = per_class_pools.get(kind)
            if not chests:
                continue
            for cid in char_ids:
                agg_c: Dict[Tuple[int, int], List] = defaultdict(list)
                for drops, pool_a, pool_b in chests:
                    for key, (chance, src) in model.roll(drops, pool_a, pool_b, cid).items():
                        agg_c[key].append((chance, src))
                ordered_c = sorted(agg_c.items(), key=lambda kv: (-max(c for c, _ in kv[1]), kv[0]))
                for (itype, iid), hits in ordered_c:
                    used.add((itype, iid))
                    lo = int(round(min(c for c, _ in hits) * 10))
                    hi = int(round(max(c for c, _ in hits) * 10))
                    srcs = {s for _, s in hits}
                    src = "L" if srcs == {"L"} else ("P" if srcs == {"P"} else "LP")
                    char_rows.append(
                        f"C\t{chapter}\t{mode}\t{kind}\t{cid}\t{len(chests)}\t{itype}\t{iid}\t"
                        f"{lo}\t{hi}\t{len(hits)}\t{src}"
                    )
        for kind in CLASS_ORDER:
            chests = per_class.get(kind)
            if not chests:
                continue
            agg: Dict[Tuple[int, int], List[int]] = defaultdict(list)
            for drops in chests:
                seen: Dict[Tuple[int, int], int] = {}
                for d in drops:
                    key = (d.item_type, d.item_id)
                    seen[key] = seen.get(key, 0) + d.weight
                for key, w in seen.items():
                    agg[key].append(w)
            if not agg:
                continue
            n_tables += 1
            ordered = sorted(agg.items(), key=lambda kv: (-max(kv[1]), kv[0]))
            for (itype, iid), ws in ordered:
                used.add((itype, iid))
                rows.append(
                    f"D\t{chapter}\t{mode}\t{kind}\t{len(chests)}\t{itype}\t{iid}\t"
                    f"{min(ws)}\t{max(ws)}\t{len(ws)}"
                )

    # Emit ALL known item names + rarities (powers Drop Table Viewer, Loot Feed, AND Loadout Presets!)
    all_keys = sorted(set(meta.keys()) | used)
    name_rows = []
    missing = 0
    for key in all_keys:
        entry = meta.get(key)
        if entry:
            rarity, nm = entry
            name_rows.append(f"N\t{key[0]}\t{key[1]}\t{rarity}\t{nm}")
        elif key in used:
            missing += 1
    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    OUT_PATH.write_text("\n".join(rows[:1] + name_rows + rows[1:] + char_rows) + "\n", encoding="utf-8")
    print(
        f"Loot catalog: {n_tables} chest tables, {len(char_rows)} per-character rows, "
        f"{len(name_rows)} named items, "
        f"{len(used)} drop items ({missing} unnamed) -> {OUT_PATH.relative_to(MOD_ROOT)}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
