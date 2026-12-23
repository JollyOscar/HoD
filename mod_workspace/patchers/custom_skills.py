#!/usr/bin/env python3
"""+1 / +2 subweapons and spells for the three characters without mod weapons or weapon growth of
their own: Getsu Fuma (subweapons), Charlotte (spells) and Yoko (spirits).

Each is a copy of a vanilla skill with more attack. MP cost, element and who can use it stay; cast and
shot are those of the skill it is made from; the level is its own and raises no stat (src/custom_skills.cpp, ids and bases in
src/custom_skills_core.h). Fuma's and Yoko's drop from boss chests: +1 on Hard+ and
Legend, +2 on Legend only. Charlotte learns hers like the vanilla spells, by absorbing the same enemy attacks: the
+1 on Hard+, the +2 on Legend (sub_8244B838 in src/custom_skills.cpp).

Item ids are save data: only ever add at the end of a table.
"""

from __future__ import annotations

import struct
from pathlib import Path
from typing import Dict, List, Set, Tuple

from .gear import DLC04_HASH, DLC16_HASH, LANGS
from .ssd_editor import ChestDrop, SsdFile
from txrc_tool import TxrcFile  # tools/ is on sys.path (patchers/gear.py adds it)

SKILL_TEXT = (13, 14)  # text categories: skill names, skill descriptions
RARITY = 5             # stars in F6 > Loot (these tables have no star field)

# Attack compared with the vanilla skill: (+1, +2). Charlotte's spells start from more power per MP and
# she has 26 of them, so hers go up less.
SCALE = {"SWPN": (1.35, 1.70), "SPRT": (1.35, 1.70), "LERN": (1.25, 1.60)}

# magic -> item type, record size, offset of atk1 / atk2 (i16 each), offset of the name / description index (u32 each)
LAYOUT = {"SWPN": (5, 70, 10, 34), "LERN": (8, 58, 28, 0), "SPRT": (10, 62, 28, 0)}

# Where each table's last ids live: (root, table, text files). The game has no DLC tables for spirits.
FILES = {
    "SWPN": ("dlc", f"{DLC16_HASH}/data/item/subweaponset_dlc16.dat", f"{DLC16_HASH}/data/text/textres16_{{lang}}.txrc"),
    "LERN": ("dlc", f"{DLC04_HASH}/data/item/learningset_dlc04.dat", f"{DLC04_HASH}/data/text/textres04_{{lang}}.txrc"),
    "SPRT": ("base", "player/spiritset.dat", "text/textres_{lang}.txrc"),
}

CH = {1: "stage00_00", 2: "stage00_01", 3: "stage00_02", 4: "stage00_05", 5: "stage00_07", 6: "stage00_08",
      7: "stage00_04", 8: "stage00_03", 9: "stage00_09", 10: "stage00_10", 11: "stage00_11"}

# (first new id, [(vanilla id, vanilla atk1, atk2, name, chapter of the +1, chapter of the +2, +1 text, +2 text)])
# None = in no chest
_SOURCE = {
    "SWPN": (20, [
        (17, 11, 88, "War Drum", 6, 9,
         "A war drum strung anew. Its\nbeat hits harder.", "The Getsu clan's own war drum.\nIts beat shatters demons."),
        (18, 12, 72, "Hexplosives", 4, 8,
         "Hexed bombs with a stronger\ncharge.", "Hexed bombs packed with the\nwrath of the Getsu clan."),
        (19, 8, 32, "Throwing Star", 2, 7,
         "A throwing star with a keener\nedge.", "A throwing star that cuts\nthrough demon hide."),
    ]),
    "LERN": (26, [
        (11, 16, 96, "Flame Shot", None, None,
         "Flame Shot, rewritten to burn\nhotter.", "Flame Shot at its peak, hot\nenough to melt armor."),
        (12, 16, 96, "Ice Fang", None, None,
         "Ice Fang, rewritten to bite\ndeeper.", "Ice Fang at its peak, colder\nthan the grave."),
        (13, 8, 48, "Thunderbolt", None, None,
         "Thunderbolt, rewritten to\nstrike harder.", "Thunderbolt at its peak, the\nfull fury of the storm."),
        (20, 12, 72, "Energy Flow", None, None,
         "Energy Flow, rewritten to\nsurge higher.", "Energy Flow at its peak, a\nflood of holy power."),
        (19, 12, 72, "Dark Inferno", None, None,
         "Dark Inferno, rewritten to\nburn blacker.", "Dark Inferno at its peak, the\nDark Lord's own fire."),
        (22, 11, 88, "Sickle Moon", None, None,
         "Sickle Moon, rewritten to cut\ndeeper.", "Sickle Moon at its peak, as\nsharp as the crescent."),
    ]),
    "SPRT": (3, [
        (0, 10, 80, "Holy Flames", 1, 8,
         "Holy Flames strengthened by\nBelnades prayer.", "The purest Holy Flames of the\nBelnades clan."),
        (1, 9, 72, "Blue Splash", 2, 9,
         "Blue Splash strengthened by\nBelnades prayer.", "The purest Blue Splash of the\nBelnades clan."),
        (2, 8, 64, "Holy Lightning", 4, 11,
         "Holy Lightning strengthened\nby Belnades prayer.", "The purest Holy Lightning of\nthe Belnades clan."),
    ]),
}
# Boss chest weight (per mille) by tier: {tier: {plus: weight}}. Less where the character's random pool has
# no room for it (drops.max_pool_loss), never under MIN_WEIGHT.
DROP_WEIGHT = {1: {1: 35}, 2: {1: 20, 2: 35}}
MIN_WEIGHT = 12


def _specs() -> Dict[str, List[dict]]:
    out: Dict[str, List[dict]] = {}
    for magic, (first, source) in _SOURCE.items():
        rows = []
        for plus in (1, 2):
            for base_id, atk1, atk2, name, ch1, ch2, text1, text2 in source:
                scale = SCALE[magic][plus - 1]
                rows.append({
                    "id": first + len(rows), "base_id": base_id, "type": LAYOUT[magic][0],
                    "name": f"{name} +{plus}", "desc": (text1, text2)[plus - 1],
                    "vanilla_atk": (atk1, atk2), "atk": (round(atk1 * scale), round(atk2 * scale)),
                    "min_tier": plus, "stage": CH[ch1 if plus == 1 else ch2] + "_set_hard" if ch1 else None,
                })
        out[magic] = rows
    return out


CUSTOM_SKILLS: Dict[str, List[dict]] = _specs()
ALL_SKILLS: List[dict] = [s for rows in CUSTOM_SKILLS.values() for s in rows]


def enabled(cfg: dict) -> bool:
    return bool(cfg.get("custom_gear", {}).get("enabled", True))


def chest_skills() -> List[dict]:
    """The ones boss chests hold. Charlotte's are learned from enemy attacks instead."""
    return [s for s in ALL_SKILLS if s["stage"]]


def item_keys() -> Set[Tuple[int, int]]:
    return {(s["type"], s["id"]) for s in ALL_SKILLS}


def _paths(magic: str, game_base: Path, user_dlc: Path) -> Tuple[Path, str, Path]:
    root_name, table, text = FILES[magic]
    root = Path(game_base) if root_name == "base" else Path(user_dlc)
    return root / table, text, root


def _source(magic: str, vb_root: Path) -> Path:
    root_name, table, _text = FILES[magic]
    return Path(vb_root) / ("base_data" if root_name == "base" else "dlc_data") / table


def appended_count(rel: str) -> int:
    """Records this module adds to a table, by its archive key (base_data/... or dlc_data/...)."""
    for magic, (root_name, table, _text) in FILES.items():
        if rel == f"{'base_data' if root_name == 'base' else 'dlc_data'}/{table}":
            return len(CUSTOM_SKILLS[magic])
    return 0


def build_record(base_rec: bytes, magic: str, spec: dict, tx_idx: int) -> bytes:
    _type, size, atk_off, text_off = LAYOUT[magic]
    rec = bytearray(base_rec)
    assert len(rec) == size
    cur = struct.unpack_from(">hh", rec, atk_off)
    assert cur == spec["vanilla_atk"], f"{spec['name']}: vanilla attack is {cur}, expected {spec['vanilla_atk']}"
    struct.pack_into(">hh", rec, atk_off, *spec["atk"])
    struct.pack_into(">II", rec, text_off, tx_idx, tx_idx)
    return bytes(rec)


def _vanilla_records(vb_root: Path, magic: str) -> Dict[int, bytes]:
    size = LAYOUT[magic][1]
    out: Dict[int, bytes] = {}
    for path in [*(vb_root / "base_data" / "player").glob("*.dat"), *(vb_root / "dlc_data").glob("*/data/item/*.dat")]:
        raw = path.read_bytes()
        if raw[:4] != magic.encode():
            continue
        count, start = struct.unpack_from(">II", raw, 8)
        assert len(raw) == 20 + count * size
        out.update({start + i: raw[20 + i * size: 20 + (i + 1) * size] for i in range(count)})
    return out


def apply(vb_root: Path, game_base: Path, user_dlc: Path, cfg: dict) -> dict:
    """Run after every other patcher that writes these tables or text files."""
    if not enabled(cfg):
        return {"enabled": False}
    for magic, specs in CUSTOM_SKILLS.items():
        size = LAYOUT[magic][1]
        table, text, root = _paths(magic, game_base, user_dlc)
        first_text = set()
        for lang in LANGS:
            path = root / text.format(lang=lang)
            tx = TxrcFile.load(path)
            idx = [tx.append_pair(*SKILL_TEXT, s["name"], s["desc"]) for s in specs]
            assert idx == list(range(idx[0], idx[0] + len(specs)))
            first_text.add(idx[0])
            tx.save(path)
        assert len(first_text) == 1, f"{magic}: text index differs between languages: {first_text}"
        text0 = first_text.pop()

        vanilla = _vanilla_records(vb_root, magic)
        buf = bytearray(table.read_bytes())
        count, start = struct.unpack_from(">II", buf, 8)
        assert buf[:4] == magic.encode() and start + count == specs[0]["id"], (
            f"{table.name} ends at id {start + count - 1}, expected {specs[0]['id'] - 1}")
        for n, spec in enumerate(specs):
            assert spec["id"] == specs[0]["id"] + n
            buf += build_record(vanilla[spec["base_id"]], magic, spec, text0 + n)
        struct.pack_into(">I", buf, 8, count + len(specs))
        assert len(buf) == 20 + (count + len(specs)) * size
        table.write_bytes(buf)
    return {"enabled": True, "added": {m: len(s) for m, s in CUSTOM_SKILLS.items()}}


def wire_drops(ssd: SsdFile, vanilla: SsdFile, stage_stem: str, cfg: dict, tier_level: int, model,
               max_pool_loss: float) -> int:
    """Append this chapter's +1 / +2 skills to the boss chest. Run last: only one character can roll each
    entry, so they stay outside the shared budgets and change no other entry. They only take the room that
    character's random pool has left: no pool item gets more than max_pool_loss rarer than on Hard."""
    if tier_level < 1 or not enabled(cfg):
        return 0
    adds = [ChestDrop(s["type"], s["id"], DROP_WEIGHT[tier_level][s["min_tier"]])
            for s in chest_skills() if s["min_tier"] <= tier_level and s["stage"] == stage_stem]
    if not adds:
        return 0
    chest, vchest = ssd.boss_chest(stage_stem), vanilla.boss_chest(stage_stem)
    drops = chest.get_chest_drops()
    _, _, pool_a, pool_b = vchest.get_chest_header()
    for cid in (8, 11):
        mine = [d for d in adds if model.usable((d.item_type, d.item_id), cid)]
        before, n = model.pool_share(vchest.get_chest_drops(), pool_a, pool_b, cid)
        now, _ = model.pool_share(drops, pool_a, pool_b, cid)
        want = sum(d.weight for d in mine)
        room = int(now - (1.0 - max_pool_loss) * before) if n else 1000
        for d in mine:
            if want > room:
                d.weight = d.weight * room // want
            assert d.weight >= MIN_WEIGHT, f"{stage_stem} tier {tier_level}: no room for ({d.item_type}, {d.item_id})"
    chest.set_chest_drops(drops + adds)  # refuses a list over 1000
    return len(adds)
