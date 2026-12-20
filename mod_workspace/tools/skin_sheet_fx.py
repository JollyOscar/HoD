"""Reference for the palette skins' sprite sheet retouches (skin_fx.h) + preview images.

The exe applies these while the game reads a sheet; this script does the same in Python so a
skin can be previewed (and checked against the C++ with --hash) without launching the game.

  python mod_workspace/tools/skin_sheet_fx.py soma-green-hair --png out.png [--target sandbox]
  python mod_workspace/tools/skin_sheet_fx.py soma-green-hair --hash      # per-sheet FNV-1a
The C++ side: tools/tests/skin_fx_test.cpp prints the same hashes. Output is game art: never commit.
"""
from __future__ import annotations

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hod_paths  # noqa: E402
import skin_tool  # noqa: E402

DIM = 128
# fx name -> (char id, palette entries 1..15 as 5-bit RGB, same as kSkinPresets in mod_extras.cpp)
DIO_GREEN = [(0, 0, 0), (3, 3, 3), (31, 25, 8), (29, 19, 4), (23, 13, 2), (11, 10, 10), (8, 7, 8),
             (5, 5, 6), (3, 3, 4), (30, 27, 24), (9, 6, 3), (7, 16, 5), (14, 25, 9), (22, 17, 15),
             (6, 4, 2), (7, 7, 8)]
FX = {"soma-green-hair": (1, DIO_GREEN)}


def components(idx, pred):
    seen = bytearray(DIM * DIM)
    out = []
    for s in range(DIM * DIM):
        if pred(idx[s]) and not seen[s]:
            stack = [s]
            seen[s] = 1
            comp = []
            while stack:
                p = stack.pop()
                comp.append(p)
                x, y = p % DIM, p // DIM
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        nx, ny = x + dx, y + dy
                        if 0 <= nx < DIM and 0 <= ny < DIM:
                            q = ny * DIM + nx
                            if not seen[q] and pred(idx[q]):
                                seen[q] = 1
                                stack.append(q)
            out.append(comp)
    return out


def soma_green_hair(idx):
    skin = {9, 11, 13}
    ramp = {2, 3, 4, 5, 6, 7, 8, 12}
    figs = [c for c in components(idx, lambda v: v != 0) if len(c) >= 150]
    fig_of = {}
    for f, c in enumerate(figs):
        for p in c:
            fig_of[p] = f
    skins = components(idx, lambda v: v in skin)
    hair = set()
    for f, fig in enumerate(figs):
        face, face_cy = None, 0.0
        for c in skins:
            if fig_of.get(c[0]) != f:
                continue
            cy = sum(p // DIM for p in c) / len(c)
            if face is None or cy < face_cy:
                face, face_cy = c, cy
        if face is None:
            continue
        cx = sum(p % DIM for p in face) / len(face)
        for p in fig:
            x, y = p % DIM, p // DIM
            if idx[p] in ramp and (x - cx) ** 2 + (y - face_cy) ** 2 <= 30.0 and y <= face_cy + 1.0:
                hair.add(p)
    out = bytearray(idx)
    for i, v in enumerate(idx):
        if i in hair:
            if v in (2, 3, 12):
                out[i] = 12
            elif v in (4, 5, 6):
                out[i] = 11
        elif v == 11:
            out[i] = 9
        elif v == 12:
            out[i] = 2
    return out


def fnv1a(data: bytes) -> int:
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("fx", choices=sorted(FX))
    ap.add_argument("--target", choices=hod_paths.TARGETS, default="sandbox")
    ap.add_argument("--dir", help="sheet folder (default: the character's folder in the install)")
    ap.add_argument("--png", help="write a preview atlas of every retouched sheet")
    ap.add_argument("--hash", action="store_true", help="print FNV-1a of each retouched sheet")
    args = ap.parse_args()
    hod_paths.set_target(args.target)
    cid, pal5 = FX[args.fx]
    from pathlib import Path
    d = Path(args.dir) if args.dir else skin_tool.char_dir(cid)
    if not d or not d.is_dir():
        raise SystemExit(f"[ERROR] sheet folder not found: {d}")
    sheets = skin_tool.sheets(d)
    results = []
    for s in sheets:
        raw = s.read_bytes()
        new = soma_green_hair(skin_tool.csr_to_idx(raw))
        data = skin_tool.idx_to_csr(raw, new)
        results.append((s.name, new))
        if args.hash:
            print(f"{s.name} {fnv1a(data):016x}")
    if args.png:
        pal = [(r * 255 // 31, g * 255 // 31, b * 255 // 31) for r, g, b in pal5]
        pal[0] = skin_tool.KEY_RGB
        cols = 8
        w, h = cols * DIM, ((len(results) + cols - 1) // cols) * DIM
        atlas = bytearray(w * h)
        for k, (_n, idx) in enumerate(results):
            ox, oy = (k % cols) * DIM, (k // cols) * DIM
            for y in range(DIM):
                atlas[(oy + y) * w + ox:(oy + y) * w + ox + DIM] = idx[y * DIM:(y + 1) * DIM]
        skin_tool.write_indexed_png(Path(args.png), w, h, atlas, pal)
        print(f"wrote {args.png} ({len(results)} sheets)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
