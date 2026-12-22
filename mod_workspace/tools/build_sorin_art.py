"""Build Sorin's sprite files: animation file (p_sorin.opd), sheets (.csr) and palette (.col).

The pixels come only from tools/sorin_art (original art). The animation numbering, timings, body boxes
and file headers are read at build time from the base character in the local install, so the output is
game-derived: it is generated on the PC and must never be committed.

Usage (from the repo root):
  python mod_workspace/tools/build_sorin_art.py --out <folder> [--base <p_soma.opd>] [--preview p.png]
"""
from __future__ import annotations

import argparse
import colorsys
import json
import struct
import sys
from dataclasses import replace
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent), str(HERE / "sorin_art")]
import hod_paths  # noqa: E402
import opd_tool as opd  # noqa: E402
import poses  # noqa: E402
import rig  # noqa: E402

SHEET = "f_sorin%02x.csr"
COL = "c_sorin.col"
BODY = (-6, -38, 12, 36)          # hurt box of his own moves
AWAKE_ROW = 16                    # palette rows 16..23 = awakened look of outfits 0..7

# outfits: coat ramp (3 dark -> light + shadow), lining, gold pair, cloth pair, hair pair
P = rig.PALETTE
OUTFITS = [
    dict(),
    dict(coat=((30, 18, 22), (62, 26, 34), (104, 40, 46), (158, 78, 74)), lin=(52, 54, 70), hair=((44, 40, 52), (112, 106, 128))),
    dict(coat=((18, 20, 36), (32, 38, 74), (56, 68, 116), (108, 126, 172)), lin=(124, 92, 44), hair=((132, 100, 52), (232, 200, 120))),
    dict(coat=((16, 16, 20), (34, 34, 42), (62, 62, 74), (112, 112, 128)), lin=(118, 30, 40), hair=((122, 52, 32), (216, 120, 60))),
    dict(coat=((84, 74, 64), (146, 132, 112), (200, 188, 164), (242, 234, 214)), lin=(34, 74, 62), hair=((74, 42, 30), (140, 86, 54))),
    dict(coat=((34, 20, 44), (60, 36, 78), (98, 64, 118), (150, 114, 168)), lin=(40, 84, 86), hair=((60, 56, 72), (170, 164, 184))),
    dict(coat=((38, 28, 18), (76, 54, 32), (122, 92, 54), (176, 144, 96)), lin=(44, 60, 40), hair=((30, 26, 30), (86, 72, 72))),
    dict(coat=((14, 34, 46), (22, 66, 84), (40, 110, 128), (104, 172, 180)), lin=(92, 40, 74), hair=((122, 40, 58), (226, 118, 118))),
]


def outfit(i: int) -> list[tuple]:
    o, p = OUTFITS[i], list(P)
    if "coat" in o:
        p[rig.C1:rig.C4 + 1] = o["coat"]
        p[rig.LIN] = o["lin"]
        p[rig.R1], p[rig.R2] = o["hair"]
    return p


def awakened(p: list[tuple]) -> list[tuple]:
    """Coat goes near black, its light tone and the gold burn bright, hair turns to pale flame."""
    q = list(p)
    h, _, s = colorsys.rgb_to_hls(*(v / 255 for v in p[rig.C3]))
    glow = lambda l, k: tuple(int(255 * v) for v in colorsys.hls_to_rgb(h, l, max(s, 0.3) * k))
    q[rig.C1], q[rig.C2], q[rig.C3], q[rig.C4] = glow(0.05, 1), glow(0.10, 1.1), glow(0.19, 1.4), glow(0.62, 2.2)
    q[rig.LIN] = (206, 60, 70)
    q[rig.G1], q[rig.G2] = (232, 190, 96), (255, 246, 200)
    q[rig.R1], q[rig.R2] = (214, 132, 70), (255, 226, 158)
    return q


def build_col(vanilla: bytes) -> bytes:
    out = bytearray(vanilla)

    def row(i, pal):
        for k, (r, g, b) in enumerate(pal):
            out[32 + i * 64 + k * 4: 36 + i * 64 + k * 4] = bytes((b >> 3, g >> 3, r >> 3, 0))
    for i in range(8):
        row(i, outfit(i))
        row(240 + i, outfit(i))
        row(AWAKE_ROW + i, awakened(outfit(i)))
    return bytes(out)


class Packer:
    """Best-short-side maximal rectangles over as many 128x128 sheets as needed (4-pixel grid)."""

    def __init__(self):
        self.free: list[list[tuple]] = []
        self.sheets: list[np.ndarray] = []

    def add(self, img: np.ndarray) -> tuple[int, int, int]:
        h, w = img.shape
        best = None
        for s, rects in enumerate(self.free):
            for r in rects:
                if w <= r[2] and h <= r[3]:
                    k = (min(r[2] - w, r[3] - h), s, r)
                    if best is None or k < best:
                        best = k
            if best is not None and best[0] == 0:
                break
        if best is None:
            self.free.append([(0, 0, 128, 128)])
            self.sheets.append(np.zeros((128, 128), np.uint8))
            best = (0, len(self.free) - 1, (0, 0, 128, 128))
        _, s, (x, y, _, _) = best
        new = []
        for rx, ry, rw, rh in self.free[s]:
            if x >= rx + rw or x + w <= rx or y >= ry + rh or y + h <= ry:
                new.append((rx, ry, rw, rh))
                continue
            for c in ((rx, ry, x - rx, rh), (x + w, ry, rx + rw - x - w, rh), (rx, ry, rw, y - ry), (rx, y + h, rw, ry + rh - y - h)):
                if c[2] >= 8 and c[3] >= 8:
                    new.append(c)
        self.free[s] = [a for i, a in enumerate(new) if not any(
            j != i and b[0] <= a[0] and b[1] <= a[1] and b[0] + b[2] >= a[0] + a[2] and b[1] + b[3] >= a[1] + a[3] and (a != b or j < i)
            for j, b in enumerate(new))]
        self.sheets[s][y:y + h, x:x + w] = img
        return s, x, y


def tiles(img: np.ndarray):
    """Trim to content plus a one-pixel gap, sizes in multiples of 4, at most 124 per piece."""
    ys, xs = np.nonzero(img)
    if not len(ys):
        return
    y0, y1, x0, x1 = ys.min() - 1, ys.max() + 2, xs.min() - 1, xs.max() + 2
    pad = np.pad(img, 8)
    for ty in range(y0, y1, 122):
        for tx in range(x0, x1, 122):
            h = min(124, -(-(min(y1, ty + 124) - ty) // 4) * 4)
            w = min(124, -(-(min(x1, tx + 124) - tx) // 4) * 4)
            piece = pad[ty + 8:ty + 8 + h, tx + 8:tx + 8 + w]
            piece = np.pad(piece, ((0, h - piece.shape[0]), (0, w - piece.shape[1])))
            if piece.any():
                yield tx - rig.OX, ty - rig.OY, piece


def build(base_path: Path, out: Path) -> dict:
    base = opd.Opd.parse(base_path.read_bytes())
    missing = [i for i in range(len(base.frames)) if i not in poses.BASE]
    if missing:
        raise SystemExit(f"[ERROR] no pose for base frames {missing}")
    hdr = base.frames[1].header
    todo: list[tuple[rig.Pose, list]] = [(poses.BASE[i], base.frames[i].hits) for i in range(len(base.frames))]
    anims = [replace(a) for a in base.anims]
    listing = []
    for name, loop, steps in poses.MOVES + poses.EFFECTS:
        st = []
        for pose, time, hit in steps:
            hits = [] if name.startswith("fx_") else [BODY]
            if hit:
                hits = hits + [hit] if hits else [(0, 0, 0, 0), hit]
            st.append(opd.Step(len(todo), time))
            todo.append((pose, hits))
        h = bytearray(opd.ANIM_HDR)
        h[0:28] = bytes([len(name)]) + name.encode()[:26].ljust(27, b"\0")
        anims.append(opd.Anim(st, bytes(h)))
        listing.append(dict(anim=len(anims) - 1, name=name, loop=loop, ticks=[s.time for s in st], frames=[s.frame for s in st],
                            hit_steps=[k for k, s in enumerate(steps) if s[2]]))
    frames, pieces = [], []
    for i, (pose, hits) in enumerate(todo):
        frames.append(opd.Frame([], [tuple(map(int, b)) for b in hits], hdr))
        pieces += [(i, x, y, p) for x, y, p in tiles(rig.draw(pose))]
    pk, seen = Packer(), {}                           # frame 1 (standing) goes first: sheet 0, top left
    for i, x, y, p in sorted(pieces, key=lambda t: (t[0] != 1, -max(t[3].shape), -t[3].size, t[0])):
        key = (p.shape, p.tobytes())
        if key not in seen:
            seen[key] = pk.add(p)
        s, u, v = seen[key]
        frames[i].parts.append(opd.Part(int(x), int(y), s, u, v, p.shape[1], p.shape[0]))
    if len(pk.sheets) > 256:
        raise SystemExit("[ERROR] too many sheets")
    e0 = base.sheets[0]
    entries = []
    for i in range(len(pk.sheets)):
        n = (SHEET % i).encode()
        entries.append((bytes([len(n)]) + n).ljust(34, b"\0") + e0[34:])
    pre = bytearray(base.prefix)
    room = 14                                        # longest vanilla name uses 12, the loader reads the length
    pre[0x119] = len(COL)
    pre[0x11A:0x11A + room] = COL.encode().ljust(room, b"\0")
    res = opd.Opd(bytes(pre), base.sheet_hdr, entries, base.frame_hdr, frames, base.anim_hdr, anims)
    raw = res.build()
    assert opd.Opd.parse(raw).build() == raw
    d = base_path.parent
    csr_hdr = opd.find_ci(d, base.sheet_name(0)).read_bytes()
    n = base.prefix[0x119]
    col = opd.find_ci(d, base.prefix[0x11A:0x11A + n].decode()).read_bytes()
    out.mkdir(parents=True, exist_ok=True)
    for f in out.glob("f_sor*.csr"):
        f.unlink()
    (out / "p_sorin.opd").write_bytes(raw)
    (out / COL).write_bytes(build_col(col))
    for i, s in enumerate(pk.sheets):
        (out / (SHEET % i)).write_bytes(opd.pack_sheet(csr_hdr, s))
    # read back what was written and compare every frame with the drawing it came from
    r = opd.Renderer(out / "p_sorin.opd")
    box = (-rig.OX, -rig.OY, rig.W - rig.OX, rig.H - rig.OY)
    q = np.array([(*((c >> 3) * 255 // 31 for c in k), 255) for k in P], np.uint8)
    q[0] = 0
    bad = [i for i, (pose, _) in enumerate(todo) if not np.array_equal(r.frame(i, box), q[rig.draw(pose)])]
    if bad:
        raise SystemExit(f"[ERROR] frames differ after packing: {bad[:20]}")
    return dict(base_anims=len(base.anims), frames=len(frames), sheets=len(pk.sheets), opd_bytes=len(raw), awakened_palette_row=AWAKE_ROW, moves=listing)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--base", type=Path)
    a = ap.parse_args()
    base = a.base or hod_paths.game_base() / "opd" / "player" / "soma" / "p_soma.opd"
    info = build(base, a.out)
    (a.out / "sorin_anims.json").write_text(json.dumps(info, indent=1))
    print(f"[sorin-art] {info['frames']} frames, {info['sheets']} sheets, {info['base_anims']} + {len(info['moves'])} animations -> {a.out}")
    for m in info["moves"]:
        print(f"  {m['anim']:3d} {m['name']:16s} {'loop' if m['loop'] else 'once'} {m['ticks']} hit steps {m['hit_steps']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
