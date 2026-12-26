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
PIECES = ["line", "rift", "burst", "wave", "wave_small", "crescent", "dash", "hit", "parry", "counter", "cut", "rise"]
SOURCE = {"cut": "line"}  # the crossing cuts of a perfect draw: the same stroke, shorter
# As long as the box they fill in the game, so that one pixel of the picture stays one pixel there.
WIDTH = {"rift": 104, "burst": 104, "dash": 214, "cut": 131}
MIRRORED = {"line", "rift", "burst", "cut"}  # the same on both sides of their middle
PALETTE = np.array([(10, 2, 8), (90, 8, 24), (170, 14, 44), (238, 52, 74), (255, 206, 206), (255, 255, 255)])


def shorten(s: np.ndarray, width: int) -> np.ndarray:
    """Each new pixel takes the shade that fills most of its place (of two equals the brighter one), so nothing blurs."""
    edges = np.linspace(0, s.shape[1], width + 1)
    x = np.arange(s.shape[1])
    part = np.clip(np.minimum(edges[1:, None], x + 1) - np.maximum(edges[:-1, None], x), 0, None)
    share = np.stack([(s == v).astype(float) @ part.T for v in range(-1, len(PALETTE))])
    return len(PALETTE) - 1 - (share[::-1] + 1e-9 * np.arange(len(share), 0, -1)[:, None, None]).argmax(0)


def shades(name: str) -> np.ndarray:
    """-1 = empty, else 0..5, cropped to what is drawn."""
    a = np.asarray(Image.open(HERE / "sorin_art" / "fx" / f"{SOURCE.get(name, name)}.png").convert("RGBA")).astype(int)
    near = np.abs(a[..., None, :3] - PALETTE).sum(-1).argmin(-1)
    s = np.where(a[..., 3] >= 128, near, -1)
    ys, xs = np.nonzero(s >= 0)
    s = s[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    if name in WIDTH and name != "rift":
        s = shorten(s, WIDTH[name])
    if name in MIRRORED:
        half = s[:, :s.shape[1] // 2]
        s = np.concatenate([half, half[:, ::-1]], axis=1)
    if name == "rift":  # only the lens itself, without the hairs that stand off it
        h, w = s.shape
        u = np.abs(np.arange(w) - (w - 1) / 2) / (w / 2)
        lens = 1.5 + (np.abs(np.nonzero((s == 0).sum(1) > w * 0.12)[0] - h / 2).max() + 2) * (1 - u ** 2)
        rows = np.abs(np.arange(h) - (h - 1) / 2)[:, None]
        s = np.where(rows <= lens[None, :], s, -1)
        s = shorten(s[(s >= 0).any(1)], WIDTH[name])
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
