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
import motion  # noqa: E402
import poses  # noqa: E402
import rig  # noqa: E402

SHEET = "f_sorin%02x.csr"
COL = "c_sorin.col"
BODY = (-4, -40, 8, 39)           # hurt box of his own moves: the one the game uses while he stands or falls
BODY_LOW = (-4, -16, 8, 15)       # and while he crouches
LOW_MOVES = (113, 114, 137, 138, 140, 142)  # charge and draws crouching, and the counter, which starts there (the game code makes him
# as high as he stands while it catches: StandsToCounter)
AWAKE_ROW = 16                    # palette rows 16..23 = awakened look of outfits 0..7

# outfits: coat ramp (3, dark to light), sheath, trim pair; hair, steel and leather stay the same in all of them
P = rig.PALETTE
OUTFITS = [
    dict(),                                                                                                      # dark grey
    dict(coat=((92, 96, 112), (126, 132, 152), (226, 229, 238))),                                                # white
    dict(coat=((44, 14, 20), (72, 22, 30), (124, 42, 48)), sheath=(44, 46, 58)),                                 # oxblood
    dict(coat=((16, 22, 44), (26, 36, 70), (58, 76, 122)), trim=((112, 116, 128), (170, 174, 184))),             # navy, silver trim
    dict(coat=((16, 34, 30), (24, 50, 43), (52, 92, 78))),                                                       # deep green
    dict(coat=((34, 22, 44), (52, 34, 66), (96, 70, 116)), sheath=(38, 34, 48)),                                 # violet
    dict(coat=((46, 34, 24), (72, 54, 38), (122, 96, 68)), sheath=(58, 70, 48)),                                 # brown leather
    dict(coat=((20, 40, 48), (30, 60, 70), (70, 112, 122)), trim=((112, 116, 128), (170, 174, 184))),            # slate teal
]


def outfit(i: int) -> list[tuple]:
    o, p = OUTFITS[i], list(P)
    if "coat" in o:
        p[rig.C1:rig.C3 + 1] = o["coat"]
    p[rig.LIN] = o.get("sheath", p[rig.LIN])
    p[rig.G1], p[rig.G2] = o.get("trim", (p[rig.G1], p[rig.G2]))
    return p


def awakened(p: list[tuple]) -> list[tuple]:
    """Coat goes near black, the trim burns bright, hair and steel turn icy blue-white."""
    q = list(p)
    h, _, s = colorsys.rgb_to_hls(*(v / 255 for v in p[rig.C3]))
    glow = lambda l, k: tuple(int(255 * v) for v in colorsys.hls_to_rgb(h, l, min(1.0, max(s, 0.3) * k)))
    q[rig.C1], q[rig.C2], q[rig.C3] = glow(0.05, 1), glow(0.10, 1.1), glow(0.19, 1.4)
    q[rig.LIN] = (206, 60, 70)
    q[rig.G1], q[rig.G2] = (150, 176, 214), (214, 236, 255)
    q[rig.D2], q[rig.C4] = (92, 136, 206), (166, 212, 250)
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


def _cost(m: np.ndarray, y0, y1, x0, x1):
    """Trimmed box (with a one-pixel gap) of the content inside a window, and its area on the 4-pixel grid."""
    w = m[y0:y1, x0:x1]
    ys, xs = np.nonzero(w.any(1))[0], np.nonzero(w.any(0))[0]
    if not len(ys):
        return None, 0
    b = (y0 + int(ys[0]) - 1, y0 + int(ys[-1]) + 2, x0 + int(xs[0]) - 1, x0 + int(xs[-1]) + 2)
    return b, (-(-(b[1] - b[0]) // 4) * 4) * (-(-(b[3] - b[2]) // 4) * 4)


def _cut_up(m: np.ndarray, win, depth: int) -> list[tuple]:
    """Boxes that cover the content: a window is halved where that saves the most empty sheet space."""
    b, area = _cost(m, *win)
    if b is None:
        return []
    y0, y1, x0, x1 = win
    big = b[1] - b[0] > 124 or b[3] - b[2] > 124
    best = None
    if depth or big:
        for axis in (0, 1):
            lo, hi = (b[0] + 1, b[1] - 1) if axis == 0 else (b[2] + 1, b[3] - 1)
            for c in range(lo + 4, hi - 3, 2):
                w = ((y0, c, x0, x1), (c, y1, x0, x1)) if axis == 0 else ((y0, y1, x0, c), (y0, y1, c, x1))
                k = _cost(m, *w[0])[1] + _cost(m, *w[1])[1]
                if best is None or k < best[0]:
                    best = (k, w)
    if best and (big or best[0] + 220 < area):
        return _cut_up(m, best[1][0], depth - 1 if depth else 0) + _cut_up(m, best[1][1], depth - 1 if depth else 0)
    return [(b, win)]


def tiles(img: np.ndarray, depth: int = 0):
    """Trim to content plus a one-pixel gap, sizes in multiples of 4, at most 124 per piece."""
    pad = np.pad(img, 8)
    for (y0, y1, x0, x1), win in _cut_up(pad > 0, (0, pad.shape[0], 0, pad.shape[1]), depth):
        h, w = -(-(y1 - y0) // 4) * 4, -(-(x1 - x0) // 4) * 4
        piece = np.zeros((h, w), np.uint8)
        # one pixel of the neighbour at a cut, so smooth scaling shows no seam there
        a, b, c, d = max(y0, win[0] - 1), min(y1, win[1] + 1), max(x0, win[2] - 1), min(x1, win[3] + 1)
        piece[a - y0:b - y0, c - x0:d - x0] = pad[a:b, c:d]
        yield x0 - 8 - rig.OX, y0 - 8 - rig.OY, piece


def build(base_path: Path, out: Path) -> dict:
    base = opd.Opd.parse(base_path.read_bytes())
    missing = [i for i in range(len(base.frames)) if i not in poses.BASE]
    if missing:
        raise SystemExit(f"[ERROR] no pose for base frames {missing}")
    hdr = base.frames[1].header
    todo: list[tuple[rig.Pose, list]] = [(poses.BASE[i], base.frames[i].hits) for i in range(len(base.frames))]
    seen_pose: dict[tuple, int] = {}
    anims = []
    for n, a in enumerate(base.anims):               # same length and boxes as the base, more pictures in between
        old = [(s.frame, s.time) for s in a.steps]
        if n in poses.KATANA:
            parts = motion.lay_over(old, poses.KATANA[n], lambda f: base.frames[f].hits, poses.BASE)
        else:
            parts = motion.split(old, poses.BASE, lambda f: base.frames[f].hits, n in poses.LOOPS, n in poses.ARMED)
        st = []
        for f, p, t, box in parts:
            if f is None:
                key = (repr(replace(p, fx=[])), tuple(id(x) for x in p.fx), box)
                if key not in seen_pose:
                    seen_pose[key] = len(todo)
                    todo.append((p, base.frames[box].hits))
                f = seen_pose[key]
            st.append(opd.Step(f, t, a.steps[0].tail))
        assert sum(s.time for s in st) == max(sum(t for _, t in old), sum(t for _, t, _ in poses.KATANA.get(n, []))), n
        anims.append(opd.Anim(st, a.header))
    listing = []
    for name, loop, steps in poses.MOVES + poses.EFFECTS + poses.MORE:
        st = []
        for pose, time, hit in steps:
            if hit == "slash":                       # the drawn slash is the attack box
                hit = motion.slash_box(rig.draw(replace(pose, fx=[poses._blank, *(f for f in pose.fx if hasattr(f, "slash"))])))
            hits = [] if name.startswith("fx_") else [BODY_LOW if len(anims) in LOW_MOVES else BODY]
            if hit:
                hits = hits + [hit] if hits else [(0, 0, 0, 0), hit]
            st.append(opd.Step(len(todo), time))
            todo.append((pose, hits))
        h = bytearray(opd.ANIM_HDR)
        h[0:28] = bytes([len(name)]) + name.encode()[:26].ljust(27, b"\0")
        anims.append(opd.Anim(st, bytes(h)))
        listing.append(dict(anim=len(anims) - 1, name=name, loop=loop, ticks=[s.time for s in st], frames=[s.frame for s in st],
                            hit_steps=[k for k, s in enumerate(steps) if s[2]],
                            hit_boxes=[list(map(int, todo[s.frame][1][1])) for s, q in zip(st, steps) if q[2]]))
    frames, pieces, drawn = [], [], []
    for i, (pose, hits) in enumerate(todo):
        frames.append(opd.Frame([], [tuple(map(int, b)) for b in hits], hdr))
        drawn.append(rig.draw(pose))
        pieces += [(i, x, y, p) for x, y, p in tiles(drawn[-1], 0 if i == 1 else 3)]
    pk, seen = Packer(), {}                           # frame 1 (standing) goes first: sheet 0, top left
    for i, x, y, p in sorted(pieces, key=lambda t: (t[0] != 1, -max(t[3].shape), -t[3].size, t[0])):
        key = (p.shape, p.tobytes())
        if key not in seen:
            seen[key] = pk.add(p)
        s, u, v = seen[key]
        frames[i].parts.append(opd.Part(int(x), int(y), s, u, v, p.shape[1], p.shape[0]))
    if len(pk.sheets) > 256:
        raise SystemExit(f"[ERROR] too many sheets: {len(pk.sheets)} for {len(todo)} pictures, {sum(p.size for *_, p in pieces) // 16384} by area, {sum(int((p > 0).sum()) for *_, p in pieces) // 16384} by content")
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
    bad = [i for i, img in enumerate(drawn) if not np.array_equal(r.frame(i, box), q[img])]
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
