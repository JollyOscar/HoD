#!/usr/bin/env python3
"""
Castlevania: Harmony of Despair (HarmonyRecomp) Binary Data Inspector.
Reads base and DLC big-endian Xbox 360 data tables (.dat) and TXRC English text
from E:\\Games\\HoD_Modded\\vanilla_backup without modifying anything.

Writes:
  - mod_workspace/specs/vanilla_catalog.json       (core binary catalog)
  - mod_workspace/specs/vanilla_catalog_named.json (full TXRC-resolved catalog with stats & placements)
"""

from __future__ import annotations

import json
import struct
from pathlib import Path
from typing import Dict, List, Tuple

from txrc_tool import TxrcFile

MOD_ROOT = Path(__file__).resolve().parents[2]
BASE_DATA = MOD_ROOT / "vanilla_backup" / "base_data"
DLC_DATA = MOD_ROOT / "vanilla_backup" / "dlc_data"
OUT_JSON = MOD_ROOT / "mod_workspace" / "specs" / "vanilla_catalog.json"
OUT_NAMED_JSON = MOD_ROOT / "mod_workspace" / "specs" / "vanilla_catalog_named.json"

ITEM_TYPES = {
    1: "Gold",
    3: "Weapon",
    4: "Guard/Armor",
    5: "Subweapon",
    6: "Soul",
    7: "DarkMagic",
    8: "Spell/Learning",
    9: "Glyph",
    10: "Spirit",
    11: "Beast4",
    12: "MartialArt",
    13: "Use/Consumable",
}

GUARD_SLOTS = {
    1: "Head",
    2: "Body",
    3: "Back",
    4: "Legs",
    5: "Accessory",
}

DLC_NAMES = {
    "36DA9EF296B35F21C2470D71D9A21F5F8DFC6DDE58": "package01_Ch07_BeautyDesire",
    "9CF520072EB8FA1F1BFFAE7F2C4CC375043CDA9658": "package02_Ch08_OneWhoIsMany",
    "8DB70085912C5829AC27A086CB48D8B39E2744FA58": "package03_Ch09_LordOfFlies",
    "B7ED140B15B0633AF9A9CDC03BA3FCDCAE40188D58": "package04_Ch10_Origins",
    "E939382FFF0128B6E9FBA68C8F1BDB186EA8ABA758": "package07_Ch11_LegendOfFuma",
    "6B3288174B104C3F6DAB3745EFD926FAE1633C9158": "package11_Char_Julius",
    "7BCC4D1584357909C3590FD2CF556CB5C461841758": "package12_Char_Maria",
    "790C6B622EF79C9F915DE7B07A9689061C04592858": "package13_Char_Richter",
    "8DCC2DA228A8A90B6779B50577552677467E899A58": "package14_Char_Yoko",
    "2DFBA40020122B64483033DAAF9ABDCA3D88E1CB58": "package15_Char_Simon",
    "4409D8560E8F59DEDB448006A29C59A848CD5EE358": "package16_Char_Fuma",
    "F8DC444EBF6B95EF7B512EBEF08166CF19BE00C058": "package28_MusicPack1",
    "EFF0D697C13160626B286CDB8845F984F0E3A8C558": "package29_MusicPack2",
}

MAGIC_TO_ITEM_TYPE = {
    "WEPN": 3,
    "GURD": 4,
    "SWPN": 5,
    "SOUL": 6,
    "DKMG": 7,
    "LERN": 8,
    "GLYP": 9,
    "SPRT": 10,
    "BST4": 11,
    "MART": 12,
    "USEI": 13,
}


def load_txrc_map() -> Dict[str, TxrcFile]:
    tx_map: Dict[str, TxrcFile] = {
        "BASE": TxrcFile.load(BASE_DATA / "text" / "textres_en.txrc"),
    }
    for pkg_dir in sorted(DLC_DATA.iterdir()):
        if not pkg_dir.is_dir():
            continue
        en_files = list(pkg_dir.rglob("*_en.txrc"))
        if en_files:
            tx_map[pkg_dir.name] = TxrcFile.load(en_files[0])
    return tx_map


def _safe_tx(tx: TxrcFile | None, cat: int, idx: int) -> str:
    if tx is None or cat >= len(tx.categories) or idx >= len(tx.categories[cat]):
        return ""
    return tx.categories[cat][idx]


def parse_item_table(path: Path, tx: TxrcFile | None = None):
    data = path.read_bytes()
    magic = data[:4].decode("ascii", errors="replace")
    ver, count, start_id, reserved = struct.unpack(">IIII", data[4:20])
    rec_size = (len(data) - 20) // count if count else 0
    assert 20 + rec_size * count == len(data), f"Unexpected size for {path}"
    records = []
    for i in range(count):
        rec = data[20 + i * rec_size : 20 + (i + 1) * rec_size]
        u16s = struct.unpack(f">{rec_size // 2}H", rec)
        i16s = struct.unpack(f">{rec_size // 2}h", rec)
        entry = {
            "id": start_id + i,
            "offset": 20 + i * rec_size,
        }
        if magic == "WEPN":
            name_id, desc_id = struct.unpack(">II", rec[56:64])
            price = struct.unpack(">I", rec[48:52])[0]
            entry.update({
                "name": _safe_tx(tx, 0, name_id),
                "desc": _safe_tx(tx, 1, desc_id),
                "tx_name_id": name_id,
                "tx_desc_id": desc_id,
                "origin_tag": u16s[0],
                "atk": u16s[14],
                "atk2": u16s[15],
                "str": i16s[7],
                "int": i16s[8],
                "con": i16s[9],
                "mnd": i16s[10],
                "lck": i16s[11],
                "hp": i16s[12],
                "mp": i16s[13],
                "def": i16s[16],
                "hit_flags": hex(u16s[19]),
                "attr_flags": hex(u16s[20]),
                "char_mask": hex(u16s[27]),
                "price": price,
                "rarity": u16s[72],
                "sort_order": u16s[74],
            })
        elif magic == "GURD":
            name_id, desc_id = struct.unpack(">II", rec[0:8])
            price = struct.unpack(">I", rec[66:70])[0]
            entry.update({
                "name": _safe_tx(tx, 2, name_id),
                "desc": _safe_tx(tx, 3, desc_id),
                "tx_name_id": name_id,
                "tx_desc_id": desc_id,
                "origin_tag": u16s[4],
                "slot": u16s[6],
                "slot_name": GUARD_SLOTS.get(u16s[6], f"Slot_{u16s[6]}"),
                "effect_id": u16s[7],
                "effect_val": i16s[22],
                "char_mask": hex(u16s[9]),
                "str": i16s[23],
                "int": i16s[24],
                "con": i16s[25],
                "mnd": i16s[26],
                "lck": i16s[27],
                "hp": i16s[28],
                "mp": i16s[29],
                "def": i16s[30],
                "icon_id": u16s[32],
                "price": price,
                "rarity": u16s[36],
                "sort_order": u16s[38],
            })
        elif magic == "USEI":
            name_id, desc_id = struct.unpack(">II", rec[0:8])
            entry.update({
                "name": _safe_tx(tx, 4, name_id),
                "desc": _safe_tx(tx, 5, desc_id),
                "tx_name_id": name_id,
                "tx_desc_id": desc_id,
            })
        elif magic == "SWPN":
            name_id = struct.unpack(">I", rec[34:38])[0]
            desc_id = struct.unpack(">I", rec[38:42])[0]
            entry.update({
                "name": _safe_tx(tx, 13, name_id),
                "desc": _safe_tx(tx, 14, desc_id),
                "tx_name_id": name_id,
                "tx_desc_id": desc_id,
            })
        elif magic in ("SOUL", "GLYP", "SPCL", "LERN", "MART", "DKMG", "SPRT", "UNON", "BST4"):
            name_id, desc_id = struct.unpack(">II", rec[0:8])
            entry.update({
                "name": _safe_tx(tx, 13, name_id),
                "desc": _safe_tx(tx, 14, desc_id),
                "tx_name_id": name_id,
                "tx_desc_id": desc_id,
            })
        records.append(entry)
    return {
        "file": str(path.relative_to(MOD_ROOT)),
        "magic": magic,
        "version": ver,
        "count": count,
        "start_id": start_id,
        "end_id": start_id + count - 1,
        "record_size": rec_size,
        "records": records,
    }


def parse_enemy_param(path: Path, tx: TxrcFile | None = None, base_tx: TxrcFile | None = None):
    data = path.read_bytes()
    magic = data[:4].decode("ascii", errors="replace")
    assert magic == "ENEM"
    ver, count = struct.unpack(">II", data[4:12])
    assert 12 + 96 * count == len(data), f"Unexpected ENEM size {path}"
    enemies = []
    for i in range(count):
        off = 12 + i * 96
        rec = data[off : off + 96]
        u16s = struct.unpack(">48H", rec)
        codename = rec[80:96].split(b"\x00")[0].decode("ascii", errors="replace")
        tx_nid = u16s[21]
        ename = _safe_tx(tx, 9, tx_nid) or _safe_tx(base_tx, 9, tx_nid) or codename
        enemies.append({
            "index": i,
            "offset": off,
            "enemy_id": u16s[1],
            "codename": codename,
            "name": ename,
            "hp": u16s[3],
            "atk": u16s[7],
            "def": u16s[9],
            "mdef": u16s[11],
            "score": u16s[13],
            "drop1": {"type": u16s[14], "id": u16s[15], "rate": u16s[35]},
            "drop2": {"type": u16s[16], "id": u16s[17], "rate": u16s[36]},
            "soul_drop": {"type": u16s[18], "id": u16s[19], "rate": u16s[22]},
        })
    return {
        "file": str(path.relative_to(MOD_ROOT)),
        "count": count,
        "enemies": enemies,
    }


def parse_stage_set(path: Path, item_names: Dict[Tuple[int, int], str]):
    data = path.read_bytes()
    magic = data[:4]
    assert magic == b"SSD*", f"Not SSD*: {path}"
    off0, off1, off2, off3, off4 = struct.unpack(">5I", data[4:24])
    num_spawns, num_sec1, num_sec2 = struct.unpack(">3H", data[24:30])

    mult_off = off0 + num_spawns * 4
    multipliers = list(struct.unpack(">6f", data[mult_off : mult_off + 24]))

    # Section 2: Enemy placements (32 bytes per record)
    enemy_placements: List[dict] = []
    for k in range(num_sec2):
        eoff = off2 + k * 32
        flags, ex, ey = struct.unpack(">IHH", data[eoff : eoff + 8])
        codename = data[eoff + 8 : eoff + 32].split(b"\x00")[0].decode("ascii", errors="replace")
        enemy_placements.append({
            "index": k,
            "offset": eoff,
            "flags": flags,
            "x": ex,
            "y": ey,
            "codename": codename,
        })

    # Section 3: treasureBox records
    chests = []
    pos = off3
    while True:
        idx = data.find(b"treasureBox\x00", pos)
        if idx == -1:
            break
        payload_sz, x, y = struct.unpack(">HHH", data[idx - 6 : idx])
        chest_flags = struct.unpack(">H", data[idx + 32 : idx + 34])[0]
        pool_a, pool_b = struct.unpack(">ii", data[idx + 34 : idx + 42])
        num_drops = max(0, (payload_sz - 16) // 8)
        drops = []
        for k in range(num_drops):
            doff = idx + 42 + k * 8
            itype, iid, weight = struct.unpack(">HHI", data[doff : doff + 8])
            drops.append({
                "offset": doff,
                "type": itype,
                "type_name": ITEM_TYPES.get(itype, f"Type_{itype}"),
                "item_id": iid,
                "item_name": item_names.get((itype, iid), f"{ITEM_TYPES.get(itype, f'Type_{itype}')}#{iid}"),
                "weight": weight,
            })
        chests.append({
            "name_offset": idx,
            "payload_size": payload_sz,
            "x": x,
            "y": y,
            "chest_flags": chest_flags,
            "pool_a": pool_a,
            "pool_b": pool_b,
            "drops": drops,
        })
        pos = idx + 32

    return {
        "file": str(path.relative_to(MOD_ROOT)),
        "size": len(data),
        "offsets": {"off0": off0, "off1": off1, "off2": off2, "off3": off3, "off4": off4},
        "num_spawns": num_spawns,
        "num_enemies": num_sec2,
        "mult_offset": mult_off,
        "multipliers": [round(m, 4) for m in multipliers],
        "enemy_placements": enemy_placements,
        "chest_count": len(chests),
        "chests": chests,
    }


def main():
    tx_map = load_txrc_map()
    base_tx = tx_map["BASE"]

    item_tables = []
    item_names: Dict[Tuple[int, int], str] = {}

    def register_table(t):
        item_tables.append(t)
        itype = MAGIC_TO_ITEM_TYPE.get(t["magic"])
        if itype is not None:
            for r in t["records"]:
                if r.get("name"):
                    item_names[(itype, r["id"])] = r["name"]

    # Base item tables
    for fn in [
        "weaponset.dat", "guardset.dat", "soulset.dat", "useset.dat",
        "subweaponset.dat", "glyphset.dat", "specialset.dat", "learningset.dat",
        "martialartsset.dat", "darkmagicset.dat", "spiritset.dat", "unionset.dat", "beast4set.dat",
    ]:
        p = BASE_DATA / "player" / fn
        if p.exists():
            register_table(parse_item_table(p, base_tx))

    # DLC item tables
    for pkg_dir in sorted(DLC_DATA.iterdir()):
        if not pkg_dir.is_dir():
            continue
        pkg_label = DLC_NAMES.get(pkg_dir.name, pkg_dir.name)
        pkg_tx = tx_map.get(pkg_dir.name)
        for p in sorted(pkg_dir.rglob("*.dat")):
            name = p.name
            if any(name.startswith(x) for x in [
                "weaponset", "guardset", "soulset", "useset",
                "subweaponset", "glyphset", "specialset", "learningset",
                "martialartsset", "darkmagicset",
            ]):
                t = parse_item_table(p, pkg_tx)
                t["dlc"] = pkg_label
                t["dlc_hash"] = pkg_dir.name
                register_table(t)

    # Enemy tables
    enemy_tables = []
    ep = BASE_DATA / "enemy" / "EnemyParam.dat"
    if ep.exists():
        et = parse_enemy_param(ep, base_tx, base_tx)
        for e in et["enemies"]:
            for k in ("drop1", "drop2", "soul_drop"):
                d = e[k]
                if d["type"]:
                    d["name"] = item_names.get((d["type"], d["id"]), f"Type{d['type']}#{d['id']}")
        enemy_tables.append(et)

    for pkg_dir in sorted(DLC_DATA.iterdir()):
        if not pkg_dir.is_dir():
            continue
        pkg_label = DLC_NAMES.get(pkg_dir.name, pkg_dir.name)
        pkg_tx = tx_map.get(pkg_dir.name)
        for p in sorted(pkg_dir.rglob("EnemyParam*.dat")):
            et = parse_enemy_param(p, pkg_tx, base_tx)
            et["dlc"] = pkg_label
            et["dlc_hash"] = pkg_dir.name
            for e in et["enemies"]:
                for k in ("drop1", "drop2", "soul_drop"):
                    d = e[k]
                    if d["type"]:
                        d["name"] = item_names.get((d["type"], d["id"]), f"Type{d['type']}#{d['id']}")
            enemy_tables.append(et)

    # Stage sets
    stages = []
    for p in sorted((BASE_DATA / "stage").glob("*_set*.dat")):
        stages.append(parse_stage_set(p, item_names))

    for pkg_dir in sorted(DLC_DATA.iterdir()):
        if not pkg_dir.is_dir():
            continue
        pkg_label = DLC_NAMES.get(pkg_dir.name, pkg_dir.name)
        for p in sorted(pkg_dir.rglob("*_set*.dat")):
            s = parse_stage_set(p, item_names)
            s["dlc"] = pkg_label
            s["dlc_hash"] = pkg_dir.name
            stages.append(s)

    catalog = {
        "item_tables": item_tables,
        "enemy_tables": enemy_tables,
        "stages": stages,
    }

    OUT_NAMED_JSON.parent.mkdir(parents=True, exist_ok=True)
    OUT_NAMED_JSON.write_text(json.dumps(catalog, indent=2, ensure_ascii=False), encoding="utf-8")

    print(f"Wrote {OUT_NAMED_JSON}")
    print(f"Item tables : {len(item_tables)} (resolved item names: {len(item_names)})")
    print(f"Enemy tables: {len(enemy_tables)} (total enemies: {sum(e['count'] for e in enemy_tables)})")
    print(f"Stages      : {len(stages)}")


if __name__ == "__main__":
    main()
