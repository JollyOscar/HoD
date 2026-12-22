#!/usr/bin/env python3
"""Weapons added after Sorin's item ids were reserved, with their own colours (the Yamato).

Weapon ids are save data and the Fuma DLC weapon table has to stay contiguous. 165..239 are
kept for Sorin's swords (patchers/sorin_gear.py), so these weapons start at 240. The ids he does not
use (all of them while he is off) hold blank records: no name, no character can use them, in no chest
and in no shop.

Recoloured weapons ("gfx" in the spec): the game builds the file name of a held weapon's sprite from
the graphic byte in its record, one per character (see src/custom_gear_gfx.cpp). The new byte names
a copy of the base weapon's .opd that points at a recoloured copy of its palette (.col). The
animation, hitboxes and sprite sheet stay the base weapon's own. Both files are generated from the
local install at build time: never commit them.

Menu icons ("icon" in the spec): one 256x256 sheet of 16x16 cells, picked by the icon number in the
weapon record (sub_823C9448; column = number % 16, row = number / 16). The vanilla icons fill cells
0..139; a new icon (drawn in the spec) goes into an empty one. The sheet is a vanilla file, so --reset restores it and
packaging ships it like any other changed file.

Wave colours ("wave" in the spec): the crescents a Muramasa throws after its slash are drawn with the
shared palette opd/common/c_com00.col. A blank row of it gets the new colours; src/yamato_wave.cpp
throws the wave and picks that row. A second blank row ("special") holds the dark half of the blades
of the command special (src/weapon_special.cpp). Also a vanilla file, handled like the icon sheet.
"""

from __future__ import annotations

import struct
from fnmatch import fnmatch
from pathlib import Path
from typing import Dict, List, Tuple

from .gear import (
    CUSTOM_WEAPONS,
    DLC16_HASH,
    LANGS,
    LATE_WEAPONS,
    _build_weapon_record,
    _load_all_weapon_records,
)
from .sorin_gear import FIRST_WEAPON, GFX_OFF, SORIN_WEAPONS
from txrc_tool import TxrcFile  # tools/ is on sys.path (patchers/gear.py adds it)

WEAPON_DIR = "opd/weapon"
# Character (1 = Soma, 2 = Alucard) -> folder, .opd name, vanilla palette (.col) name
NAMES = {
    1: ("wp", "p_wp{:02x}.opd", "c_wp{:02x}.col"),
    2: ("ar", "P_ARSW{:02X}.OPD", "C_ARSW{:02X}.COL"),
}
OWN_FILES = [f"{WEAPON_DIR}/wp/?_wpc[0-9a-f].*", f"{WEAPON_DIR}/ar/?_arswc[0-9a-f].*"]

ICON_SHEET = "gimmick/icon/icon00_weapon.dds"
ICON_OFF = 44            # u16 in the weapon record
ICON_FIRST_FREE = 140
DDS_HEADER, ICON_SIZE, ICON_COLUMNS = 128, 16, 16

WAVE_COL = "opd/common/c_com00.col"
WAVE_COL_MODE = 1        # u32 at 28 of its header: 6 bits per colour channel
WAVE_BLANK = bytes((0, 63, 0, 0)) * 16  # what a row nobody uses holds

OPD_COL_NAME = 0x119      # length byte, then the palette's file name
COL_HEADER, COL_ROW = 32, 64
ALUCARD_ROW = 66         # u16 in the weapon record: first palette row of Alucard's swing
ALUCARD_ROWS = 7         # each sprite part adds 0..6 to it (byte 14 of the part): the slash fading out
BLADE = (14, 15)         # Alucard: palette entries of the blade itself
INVISIBLE = 15           # 4th byte of a palette entry: 0 = solid .. 15 = not drawn
COL_ROWS = (*range(8), *range(240, 248))  # the rows a player's sprites are drawn with

Rgb = Tuple[int, int, int]


def enabled(cfg: dict) -> bool:
    return bool(cfg.get("custom_gear", {}).get("enabled", True))


def is_own_file(rel: str) -> bool:
    """rel: path below the game's data folder, with forward slashes."""
    return any(fnmatch(rel.lower(), pat) for pat in OWN_FILES)


def remove(target_data: Path) -> None:
    for sub in ("wp", "ar"):
        folder = target_data / WEAPON_DIR / sub
        for f in list(folder.iterdir()) if folder.exists() else []:
            if is_own_file(f"{WEAPON_DIR}/{sub}/{f.name}"):
                f.unlink()


def _find(folder: Path, name: str) -> Path:
    return next(f for f in folder.iterdir() if f.name.lower() == name.lower())


def recolour_opd(opd: bytes, col_name: str) -> bytes:
    """The same animation file, pointing at another palette file (same name length)."""
    out = bytearray(opd)
    n = out[OPD_COL_NAME]
    if n != len(col_name):
        raise ValueError(f"palette name {col_name!r}: the .opd has room for exactly {n} characters")
    out[OPD_COL_NAME + 1: OPD_COL_NAME + 1 + n] = col_name.encode("ascii")
    return bytes(out)


def recolour_col(col: bytes, colours: Dict[int, Rgb]) -> bytes:
    """Row 0 with the given entries replaced, written to every row a player can be drawn with."""
    row = bytearray(col[COL_HEADER: COL_HEADER + COL_ROW])
    for entry, (r, g, b) in colours.items():
        if not 1 <= entry <= 15:  # 0 = transparent
            raise ValueError(f"palette entry {entry}")
        row[4 * entry: 4 * entry + 3] = bytes((b >> 3, g >> 3, r >> 3))
    out = bytearray(col)
    for i in COL_ROWS:
        out[COL_HEADER + i * COL_ROW: COL_HEADER + (i + 1) * COL_ROW] = row
    return bytes(out)


def alucard_rows(col: bytes, first: int) -> List[int]:
    """The rows of his swing, and the palette's other copies of the same rows."""
    def row(i: int) -> bytes:
        return col[COL_HEADER + i * COL_ROW: COL_HEADER + (i + 1) * COL_ROW]
    used = {row(first + k) for k in range(ALUCARD_ROWS)}
    return [i for i in range(256) if row(i) in used]


def recolour_alucard(col: bytes, first: int, dark: Rgb, light: Rgb) -> bytes:
    """The blade white, everything else drawn in his swing between dark and light by its old
    brightness. Transparency stays, so the slash fades out like the base weapon's."""
    out = bytearray(col)
    for i in alucard_rows(col, first):
        at = [COL_HEADER + i * COL_ROW + 4 * e for e in range(16)]
        slash = [e for e in range(1, 16) if e not in BLADE and col[at[e] + 3] < INVISIBLE]
        top = max([sum(col[at[e]: at[e] + 3]) for e in slash] + [1])
        for e in (*slash, *BLADE):
            t = sum(col[at[e]: at[e] + 3]) / top
            r, g, b = (255, 255, 255) if e in BLADE else (
                round(d + (c - d) * t) for d, c in zip(dark, light))
            out[at[e]: at[e] + 3] = bytes((b >> 3, g >> 3, r >> 3))
    return bytes(out)


def _write_graphics(vanilla_data: Path, target_data: Path, base_rec: bytes, gfx: dict) -> None:
    for char, colours in gfx["colours"].items():
        folder, opd_name, col_name = NAMES[char]
        src, dst = vanilla_data / WEAPON_DIR / folder, target_data / WEAPON_DIR / folder
        opd = _find(src, opd_name.format(base_rec[GFX_OFF + 4 * (char - 1) + 3])).read_bytes()
        n = opd[OPD_COL_NAME]
        col = _find(src, opd[OPD_COL_NAME + 1: OPD_COL_NAME + 1 + n].decode("ascii")).read_bytes()
        new_col = col_name.format(gfx["id"])
        dst.mkdir(parents=True, exist_ok=True)
        (dst / opd_name.format(gfx["id"])).write_bytes(recolour_opd(opd, new_col))
        if char == 2:
            new = recolour_alucard(col, struct.unpack_from(">H", base_rec, ALUCARD_ROW)[0], *colours)
        else:
            new = recolour_col(col, colours)
        (dst / new_col).write_bytes(new)


def icon_offsets(cell: int) -> List[int]:
    """File offsets of a cell's pixels (big-endian A1R5G5B5), row by row."""
    width = ICON_COLUMNS * ICON_SIZE
    x0, y0 = cell % ICON_COLUMNS * ICON_SIZE, cell // ICON_COLUMNS * ICON_SIZE
    return [DDS_HEADER + 2 * ((y0 + y) * width + x0 + x) for y in range(ICON_SIZE) for x in range(ICON_SIZE)]


def _pixel(rgb: Rgb) -> int:
    r, g, b = (c >> 3 for c in rgb)
    return 0x8000 | r << 10 | g << 5 | b


def icon_pixels(icon: dict) -> List[int]:
    """The drawing row by row; 0 = transparent."""
    art = icon["art"]
    if len(art) != ICON_SIZE or any(len(row) != ICON_SIZE for row in art):
        raise ValueError(f"the drawing for icon cell {icon['cell']} is not {ICON_SIZE}x{ICON_SIZE}")
    return [0 if c == "." else _pixel(icon["colours"][c]) for row in art for c in row]


def add_icon(sheet: bytearray, icon: dict) -> None:
    """Transparent pixels keep the sheet's own value."""
    if not ICON_FIRST_FREE <= icon["cell"] < 256:
        raise ValueError(f"icon cell {icon['cell']} belongs to a vanilla icon")
    for off, px in zip(icon_offsets(icon["cell"]), icon_pixels(icon)):
        if struct.unpack_from(">H", sheet, off)[0] & 0x8000:
            raise ValueError(f"icon cell {icon['cell']} is not empty")
        if px:
            struct.pack_into(">H", sheet, off, px)


def add_palette_row(col: bytearray, wave: dict) -> None:
    if struct.unpack_from(">I", col, COL_HEADER - 4)[0] != WAVE_COL_MODE:
        raise ValueError(f"{WAVE_COL}: unexpected colour depth")
    at = COL_HEADER + wave["row"] * COL_ROW
    if col[at: at + COL_ROW] != WAVE_BLANK:
        raise ValueError(f"palette row {wave['row']} is not empty")
    stops = sorted(wave["colours"].items())
    for (e0, c0), (e1, c1) in zip(stops, stops[1:]):
        for e in range(e0, e1 + 1):
            r, g, b = (round(x + (y - x) * (e - e0) / (e1 - e0)) for x, y in zip(c0, c1))
            col[at + 4 * e: at + 4 * e + 4] = bytes((b >> 2, g >> 2, r >> 2, 0))


def _blank_record(tx_idx: int) -> bytes:
    rec = bytearray(150)
    struct.pack_into(">h", rec, 0, 99)  # a chest pool nobody uses, switched off
    struct.pack_into(">II", rec, 56, tx_idx, tx_idx)
    rec[GFX_OFF: GFX_OFF + 64] = b"\xff" * 64
    return bytes(rec)


def build_record(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    rec = bytearray(_build_weapon_record(base_rec, spec, tx_idx))
    struct.pack_into(">I", rec, 52, spec["char_mask"])
    for char in spec["gfx"]["colours"]:
        rec[GFX_OFF + 4 * (char - 1) + 3] = spec["gfx"]["id"]
    struct.pack_into(">H", rec, ICON_OFF, spec["icon"]["cell"])
    return bytes(rec)


def apply(vb_root: Path, target_data: Path, user_dlc: Path, cfg: dict) -> dict:
    """Run after sorin_gear.apply_tables: appends to the weapon table and text it left."""
    if not enabled(cfg):
        return {"enabled": False}
    first = LATE_WEAPONS[0]["id"]
    assert [w["id"] for w in LATE_WEAPONS] == list(range(first, first + len(LATE_WEAPONS)))
    assert SORIN_WEAPONS[-1]["id"] < first and LATE_WEAPONS[-1]["id"] <= 255
    assert FIRST_WEAPON == CUSTOM_WEAPONS[-1]["id"] + 1

    vanilla = _load_all_weapon_records(vb_root)
    pkg = user_dlc / DLC16_HASH / "data"
    table = pkg / "item" / "weaponset_dlc16.dat"
    buf = bytearray(table.read_bytes())
    _magic, _ver, count, start, _res = struct.unpack(">4s4I", buf[:20])
    blanks = first - (start + count)
    assert blanks >= 0, f"{table.name} ends at id {start + count - 1}"

    texts = [(" ", " ")] * blanks + [(w["name"], w["desc"]) for w in LATE_WEAPONS]
    for lang in LANGS:
        path = pkg / "text" / f"textres16_{lang}.txrc"
        tx = TxrcFile.load(path)
        idx = [tx.append_pair(0, 1, name, desc) for name, desc in texts]
        assert idx == list(range(count, count + len(texts))), f"{path.name}: text index {idx}"
        tx.save(path)

    for n in range(blanks):
        buf += _blank_record(count + n)
    sheet = bytearray((vb_root / "base_data" / ICON_SHEET).read_bytes())
    wave_col = bytearray((vb_root / "base_data" / WAVE_COL).read_bytes())
    for n, spec in enumerate(LATE_WEAPONS):
        base_rec = vanilla[spec["base_id"]]
        buf += build_record(base_rec, spec, count + blanks + n)
        _write_graphics(vb_root / "base_data", target_data, base_rec, spec["gfx"])
        add_icon(sheet, spec["icon"])
        for key in ("wave", "special"):
            add_palette_row(wave_col, spec[key])
    (target_data / WAVE_COL).write_bytes(wave_col)
    (target_data / ICON_SHEET).write_bytes(sheet)
    struct.pack_into(">I", buf, 8, count + len(texts))
    table.write_bytes(buf)
    return {"enabled": True, "weapons_added": len(LATE_WEAPONS), "blank_records": blanks}
