#!/usr/bin/env python3
"""Per-character chest loot report: what each character can actually get, per difficulty.

A chest only rolls the entries the opener's character can use (the game filters the stage list
with `sub_823C98B0` at chest setup), so loot balance has to be judged per character. This
reads the FINAL built stage files of an install (Normal / Hard / Hard+ / Legend, Ch1-11) and
every item table's character equip mask, then reports for each character and difficulty:

  * the chance per chest (boss, purple) of a custom +1/+2 item and of a unique drop
    (subweapon, soul, dark magic, spell, glyph, spirit, guardian, martial art) they can use,
    averaged over the chapters that have that chest colour,
  * how many distinct custom and unique items they can find at all,
  * the chapters where a boss chest holds nothing for them beyond gold, food and potions.

Weights are the per-mille stage-file weights (250 = 25%), before LCK. Blue chests are left
out: online every blue chest is a Water of Life chest (see docs/HOD_MECHANICS_AND_TECH.md).

Character bit b of an equip mask = character id b+1 (1 Soma, 2 Alucard, 3 Jonathan, 4 Julius,
5 Richter, 6 Shanoa, 7 Charlotte, 8 Yoko, 9 Maria, 10 Simon, 11 Getsu Fuma), checked against
the single-character tables (DKMG = Alucard, GLYP = Shanoa, LERN = Charlotte, SPRT = Yoko,
BST4 = Maria, SOUL = Soma).

Usage:
  python mod_workspace/tools/loot_by_character.py [--target sandbox|stable] [--items] [--out FILE]
The report is derived from game data: print it or write it outside git (e.g. the scratchpad).
"""
from __future__ import annotations

import argparse
import os
import struct
import sys
from collections import defaultdict
from pathlib import Path
from typing import Dict, List, Set, Tuple

TOOLS = Path(__file__).resolve().parent
WORKSPACE = TOOLS.parent

CHARACTERS = ["Soma", "Alucard", "Jonathan", "Julius", "Richter", "Shanoa", "Charlotte",
              "Yoko", "Maria", "Simon", "Getsu Fuma"]
ALL_CHARS = (1 << len(CHARACTERS)) - 1

# Item type -> u16 index of the character equip mask in that table's records (None: everyone).
MASK_WORD = {"WEPN": 27, "GURD": 9, "SWPN": 16, "SOUL": 5, "DKMG": 22, "LERN": 22, "GLYP": 22,
             "SPRT": 22, "BST4": 22, "MART": 21, "USEI": None}
UNIQUE_TYPES = {5: "subweapon", 6: "soul", 7: "dark magic", 8: "spell", 9: "glyph",
                10: "spirit", 11: "guardian", 12: "martial art"}
TIERS = ["Normal", "Hard", "Hard+", "Legend"]
CLASSES = ["boss", "purple"]
FIRST_CUSTOM = {3: 145, 4: 250}  # custom +1/+2 weapons / guards start here


def is_custom(itype: int, iid: int) -> bool:
    return itype in FIRST_CUSTOM and iid >= FIRST_CUSTOM[itype]


def load_masks(game_base: Path, user_dlc: Path, magic_to_type: Dict[str, int]) -> Dict[Tuple[int, int], int]:
    masks: Dict[Tuple[int, int], int] = {}
    paths = sorted((game_base / "player").glob("*.dat"))
    if user_dlc.exists():
        paths += sorted(user_dlc.rglob("data/item/*.dat"))
    for p in paths:
        data = p.read_bytes()
        magic = data[:4].decode("ascii", errors="replace")
        if magic not in MASK_WORD or magic not in magic_to_type:
            continue
        _ver, count, start, _res = struct.unpack(">IIII", data[4:20])
        if not count:
            continue
        rs = (len(data) - 20) // count
        word = MASK_WORD[magic]
        for i in range(count):
            m = ALL_CHARS
            if word is not None and (word + 1) * 2 <= rs:
                m = struct.unpack_from(">H", data, 20 + i * rs + word * 2)[0] & ALL_CHARS
            masks[(magic_to_type[magic], start + i)] = m
    return masks


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--target", default=os.environ.get("HOD_TARGET", "sandbox"))
    ap.add_argument("--items", action="store_true", help="also list every custom/unique item per character")
    ap.add_argument("--out", help="write the report here instead of printing it")
    args = ap.parse_args()
    os.environ["HOD_TARGET"] = args.target
    sys.path.insert(0, str(WORKSPACE))
    sys.path.insert(0, str(TOOLS))
    import gen_loot_catalog as cat  # reads HOD_TARGET at import
    from hod_inspector import MAGIC_TO_ITEM_TYPE
    from patchers.drops import classify_chest
    from patchers.ssd_editor import SsdFile

    names = {k: v[1] for k, v in cat.load_item_meta().items()}
    masks = load_masks(cat.GAME_BASE, cat.USER_DLC, MAGIC_TO_ITEM_TYPE)

    def mask_of(itype: int, iid: int) -> int:
        if itype in (1, 13):
            return ALL_CHARS
        return masks.get((itype, iid), 0)

    # chests[tier][class] = list of (chapter, {(type,id): weight})
    chests: Dict[int, Dict[str, List[Tuple[int, Dict[Tuple[int, int], int]]]]] = defaultdict(lambda: defaultdict(list))
    missing_mask: Set[Tuple[int, int]] = set()
    for path, stem, chapter, mode in cat.stage_files():
        ssd = SsdFile.load(path)
        boss = ssd.boss_chest(stem)
        for c in ssd.chests():
            kind = classify_chest(stem, c, boss)
            if kind not in CLASSES:
                continue
            agg: Dict[Tuple[int, int], int] = defaultdict(int)
            for d in c.get_chest_drops():
                agg[(d.item_type, d.item_id)] += d.weight
                if d.item_type not in (1, 13) and (d.item_type, d.item_id) not in masks:
                    missing_mask.add((d.item_type, d.item_id))
            chests[mode][kind].append((chapter, dict(agg)))

    lines: List[str] = []
    out = lines.append
    out(f"# Chest loot per character ({args.target} install)")
    out("")
    out("Chance per chest, averaged over the chapters with that chest colour: custom +1/+2 gear | "
        "unique drops (subweapons, souls, magic, spells, glyphs, spirits, guardians, martial arts). "
        "Distinct items findable in brackets.")
    for kind in CLASSES:
        out("")
        out(f"## {kind.capitalize()} chests")
        out("")
        out("| Character | " + " | ".join(TIERS) + " |")
        out("|---|" + "---|" * len(TIERS))
        for b, ch in enumerate(CHARACTERS):
            bit = 1 << b
            cells = []
            for mode in range(len(TIERS)):
                lst = chests[mode][kind]
                if not lst:
                    cells.append("-")
                    continue
                cust = uniq = 0.0
                cust_set: Set[Tuple[int, int]] = set()
                uniq_set: Set[Tuple[int, int]] = set()
                for _chapter, agg in lst:
                    for (t, i), w in agg.items():
                        if not mask_of(t, i) & bit:
                            continue
                        if is_custom(t, i):
                            cust += w
                            cust_set.add((t, i))
                        elif t in UNIQUE_TYPES:
                            uniq += w
                            uniq_set.add((t, i))
                n = len(lst)
                cells.append(f"{cust / n / 10:.1f}% [{len(cust_set)}] / {uniq / n / 10:.1f}% [{len(uniq_set)}]")
            out(f"| {ch} | " + " | ".join(cells) + " |")

    out("")
    out("## Boss chests with nothing for a character but gold, food and potions")
    out("")
    for mode in range(len(TIERS)):
        empty: Dict[str, List[int]] = defaultdict(list)
        for chapter, agg in sorted(chests[mode]["boss"]):
            for b, ch in enumerate(CHARACTERS):
                if not any(mask_of(t, i) & (1 << b) for (t, i) in agg if t not in (1, 13)):
                    empty[ch].append(chapter)
        txt = "; ".join(f"{ch} Ch{','.join(map(str, chs))}" for ch, chs in empty.items()) or "none"
        out(f"- {TIERS[mode]}: {txt}")

    if args.items:
        for b, ch in enumerate(CHARACTERS):
            out("")
            out(f"## {ch}: custom and unique items by difficulty")
            for mode in range(len(TIERS)):
                found: Dict[Tuple[int, int], Set[str]] = defaultdict(set)
                for kind in CLASSES:
                    for chapter, agg in chests[mode][kind]:
                        for (t, i) in agg:
                            if mask_of(t, i) & (1 << b) and (is_custom(t, i) or t in UNIQUE_TYPES):
                                found[(t, i)].add(f"Ch{chapter} {kind}")
                items = ", ".join(sorted(names.get(k, f"{k[0]}:{k[1]}") for k in found))
                out(f"- {TIERS[mode]} ({len(found)}): {items or '-'}")

    if missing_mask:
        out("")
        out(f"Note: {len(missing_mask)} chest item(s) have no item-table record: "
            + ", ".join(f"{t}:{i}" for t, i in sorted(missing_mask)))

    text = "\n".join(lines) + "\n"
    if args.out:
        Path(args.out).write_text(text, encoding="utf-8")
        print(f"Wrote {args.out}")
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        print(text, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
