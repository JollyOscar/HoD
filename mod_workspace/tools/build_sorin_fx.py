#!/usr/bin/env python3
"""Pack the pictures of Sorin's attack effects (tools/sorin_art/fx, our own, drawn with PixelLab) into mod_assets/sorin_fx.bin.

Every pixel keeps only its shade, 0 = ink .. 5 = white-hot; the game colours it like the sword in his hand
(sorin_fx_art.h). File: "SFX1", u8 pictures, then per picture u16 width, u16 height, u16 runs (little endian)
and per run u16 x, u8 y, u8 length, u8 shade. The order is Piece in sorin_fx_art.h.
"""
import struct
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "mod_assets" / "sorin_fx.bin"
PIECES = ["line", "rift", "burst", "wave", "wave_small", "crescent", "dash", "hit", "parry", "counter", "rise"]
MIRRORED = {"line", "rift", "burst"}  # the same on both sides of their middle
PALETTE = np.array([(10, 2, 8), (90, 8, 24), (170, 14, 44), (238, 52, 74), (255, 206, 206), (255, 255, 255)])


def shades(name: str) -> np.ndarray:
    """-1 = empty, else 0..5, cropped to what is drawn."""
    a = np.asarray(Image.open(HERE / "sorin_art" / "fx" / f"{name}.png").convert("RGBA")).astype(int)
    near = np.abs(a[..., None, :3] - PALETTE).sum(-1).argmin(-1)
    s = np.where(a[..., 3] >= 128, near, -1)
    ys, xs = np.nonzero(s >= 0)
    s = s[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    if name in MIRRORED:
        half = s[:, :s.shape[1] // 2]
        s = np.concatenate([half, half[:, ::-1]], axis=1)
    if name == "rift":  # only the lens itself, without the hairs that stand off it
        h, w = s.shape
        u = np.abs(np.arange(w) - (w - 1) / 2) / (w / 2)
        lens = 1.5 + (np.abs(np.nonzero((s == 0).sum(1) > w * 0.12)[0] - h / 2).max() + 2) * (1 - u ** 2)
        rows = np.abs(np.arange(h) - (h - 1) / 2)[:, None]
        s = np.where(rows <= lens[None, :], s, -1)
        s = s[(s >= 0).any(1)]
    return s


def main() -> None:
    out = bytearray(b"SFX1" + bytes([len(PIECES)]))
    for name in PIECES:
        s = shades(name)
        runs = []
        for y, row in enumerate(s):
            x = 0
            while x < len(row):
                n = x + 1
                while n < len(row) and row[n] == row[x] and n - x < 255:
                    n += 1
                if row[x] >= 0:
                    runs.append((x, y, n - x, int(row[x])))
                x = n
        out += struct.pack("<HHH", s.shape[1], s.shape[0], len(runs))
        for r in runs:
            out += struct.pack("<HBBB", *r)
        print(f"{name}: {s.shape[1]}x{s.shape[0]}, {len(runs)} runs")
    OUT.write_bytes(out)
    print(f"{OUT.name}: {len(out)} bytes")


if __name__ == "__main__":
    main()
