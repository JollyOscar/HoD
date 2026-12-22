#!/usr/bin/env python3
"""Pack the frames of Sorin's taunt ghost (our own drawings) into mod_assets/sorin_ghost.bin.

Usage: python build_sorin_ghost.py [FRAMES_DIR]   (ghost_NN.png + taunt.json: {"feet": [x, y], "ghost": [[file, ticks], ...]})

The ghost is drawn as pale see-through pixels (GhostArt in sorin_ghost_core.h), so a pixel only keeps how
bright it is. File: "SGH1", u8 frames, then per frame u8 ticks (1/60 s), u16 runs (little endian) and per run
i8 x, i8 y (from his feet, facing right, y down), u8 length, u8 brightness 0..255.
"""
import json
import struct
import sys
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parents[1] / "mod_assets" / "sorin_ghost.bin"
STEPS = 7  # shades: fewer means longer runs


def main(folder: Path) -> None:
    info = json.loads((folder / "taunt.json").read_text())
    fx, fy = info["feet"]
    out, most = bytearray(b"SGH1" + bytes([len(info["ghost"])])), 0
    for name, ticks in info["ghost"]:
        im = Image.open(folder / name).convert("RGBA")
        runs = []
        for y in range(im.height):
            last = None
            for x in range(im.width):
                r, g, b, a = im.getpixel((x, y))
                if a < 128:
                    last = None
                    continue
                light = 0.3 * r + 0.59 * g + 0.11 * b
                shade = round(round((light / 255) ** 0.6 * STEPS) / STEPS * 255)  # his coat is dark: lift it
                if shade == last:
                    runs[-1][2] += 1
                else:
                    runs.append([x - fx, y - fy, 1, shade])
                last = shade
        most = max(most, len(runs))
        out += struct.pack("<BH", ticks, len(runs))
        for run in runs:
            out += struct.pack("<bbBB", *run)
    OUT.write_bytes(out)
    print(f"{OUT.name}: {len(info['ghost'])} frames, {sum(t for _, t in info['ghost'])} ticks, "
          f"at most {most} runs, {len(out)} bytes")


if __name__ == "__main__":
    main(Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent / "sorin_art" / "taunt_frames")
