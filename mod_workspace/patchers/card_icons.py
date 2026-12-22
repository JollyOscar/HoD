"""Enemy card icons for the pickup bubble (src/cards.cpp): blue, green and gold on the game's weapon icon sheet.

Three empty 16x16 cells at the end of the sheet. The art is the full
card of src/card_icons.cpp (Monster Compendium), so both places show the same card. Display only.
"""

from __future__ import annotations

import struct
from pathlib import Path

ICON_SHEET = "gimmick/icon/icon00_weapon.dds"  # 256 pixels wide, A1R5G5B5, big-endian
DDS_HEADER, ICON_SIZE, ICON_COLUMNS = 128, 16, 16
FIRST_CELL = 253  # cards_core.h IconCell
ART = (
    ".....aa.....", "....abba....", "...abbbba...", ".abbcaabba..", "abbccaaaba..", "abbcccacaba.",
    ".abcacaaabba", "..abcccaabba", "..abbccabba.", "...abbbba...", "....abba....", ".....aa.....",
)
COLOURS = (  # outline, frame, light half
    ((0x09, 0x0A, 0x1A), (0x5C, 0x76, 0xB0), (0xF0, 0xF7, 0xFC)),
    ((0x08, 0x18, 0x0E), (0x46, 0xA8, 0x5A), (0xEF, 0xFD, 0xEB)),
    ((0x1E, 0x0E, 0x0A), (0xEC, 0xB2, 0x34), (0xFF, 0xF8, 0xCE)),
)


def icon_offsets(cell: int) -> list:
    """File offsets of a cell's pixels, row by row."""
    width = ICON_COLUMNS * ICON_SIZE
    x0, y0 = cell % ICON_COLUMNS * ICON_SIZE, cell // ICON_COLUMNS * ICON_SIZE
    return [DDS_HEADER + 2 * ((y0 + y) * width + x0 + x) for y in range(ICON_SIZE) for x in range(ICON_SIZE)]


def _pixel(rgb: tuple) -> int:
    r, g, b = (c >> 3 for c in rgb)
    return 0x8000 | r << 10 | g << 5 | b


def cells() -> range:
    return range(FIRST_CELL, FIRST_CELL + len(COLOURS))


def pixels(kind: int) -> list:
    """A cell row by row; 0 = transparent."""
    out = [0] * 256
    for y, row in enumerate(ART):
        for x, c in enumerate(row):
            if c != ".":
                out[(y + 2) * 16 + x + 2] = _pixel(COLOURS[kind]["abc".index(c)])
    return out


def apply(vanilla_base: Path, game_base: Path) -> dict:
    vanilla = (vanilla_base / ICON_SHEET).read_bytes()
    path = game_base / ICON_SHEET
    sheet = bytearray(path.read_bytes() if path.is_file() else vanilla)
    for kind, cell in enumerate(cells()):
        for off, px in zip(icon_offsets(cell), pixels(kind)):
            if struct.unpack_from(">H", vanilla, off)[0] & 0x8000:
                raise ValueError(f"icon cell {cell} is not empty")
            struct.pack_into(">H", sheet, off, px)
    path.write_bytes(sheet)
    return {"icons_added": len(COLOURS)}
