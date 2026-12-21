"""Reference for the palette skins' sprite sheet retouches (skin_fx.h) + preview images.

The exe applies these while the game reads a sheet; this script does the same in Python so a
skin can be previewed (and checked against the C++ with --hash) without launching the game.

  python mod_workspace/tools/skin_sheet_fx.py soma-green-hair --png out.png [--target sandbox]
  python mod_workspace/tools/skin_sheet_fx.py soma-green-hair --hash      # per-sheet FNV-1a
  python mod_workspace/tools/skin_sheet_fx.py jonathan-hair --hash        # also richter-hair, shanoa-hair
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
# Hair splits (skin_fx.h kHairSplits): fx name -> (char id, fx id). Previews show the hair magenta.
HAIR_SPLITS = {
    "jonathan-hair": dict(cid=3, fx=2, face={11}, src={8, 9, 10}, excl_hair={10}, excl_other={11}, anchor=1,
                          score={10}, r2=144, below=99, hair_to={8: 7, 9: 14}, other_to={7: 6, 14: 13},
                          piece_px=300, piece_score=2, small_fig=0, extra_dx=0, extra_dy=0),
    "richter-hair": dict(cid=5, fx=3, face={9, 10, 11, 12}, src={6, 7, 14}, excl_hair=None, excl_other=None,
                         anchor=0, score=set(), r2=64, below=1, hair_to={6: 4, 7: 15, 14: 4},
                         other_to={4: 3, 15: 13}, piece_px=0, piece_score=0, small_fig=0, extra_dx=0, extra_dy=0),
    "shanoa-hair": dict(name="shanoa-hair", cid=6, fx=4, face={14, 15}, src={11, 12, 13}, excl_hair=None, excl_other=None,
                        anchor=0, score=set(), r2=400, below=6, hair_to={11: 10, 12: 8, 13: 8},
                        other_to={10: 9, 8: 7}, piece_px=0, piece_score=0, small_fig=100, extra_dx=20, extra_dy=3),
}
# Hand-mapped hair (skin_fx.h kHairRects): fx name -> [(FNV-1a of the vanilla sheet's 16384 pixel
# indices, x0, y0, x1, y1[, False])]. Hair-source pixels inside a rect are hair, on top of the anchor
# rule; a rect ending in False is never hair (it wins over every other rule).
# Only Shanoa's swept-hair slashes need it: a raised hand or the blade is her topmost face-coloured
# piece, the hair streams 20-30 px from her face, or a frame is drawn touching the one above.
HAIR_RECTS = {
    "shanoa-hair": [
        # f_rplay0a: slash start (hand over the head), the low swept-hair frame + its hair tip, two head
        # pieces, the swept tips of the other slash frames (past the 20 px reach), a stacked crown
        (0x9D214E260C4CA4BE, 4, 5, 30, 21), (0x9D214E260C4CA4BE, 21, 48, 47, 61),
        (0x9D214E260C4CA4BE, 35, 62, 41, 64), (0x9D214E260C4CA4BE, 100, 116, 127, 127),
        (0x9D214E260C4CA4BE, 64, 3, 76, 17), (0x9D214E260C4CA4BE, 103, 2, 116, 16),
        (0x9D214E260C4CA4BE, 76, 55, 79, 57), (0x9D214E260C4CA4BE, 115, 59, 118, 61),
        (0x9D214E260C4CA4BE, 102, 49, 109, 49),
        # f_rplay0d: the same slash start, the low swept-hair frame + its hair tip, a kneeling frame's
        # hanging hair, two head pieces, swept tips
        (0x44F043E91CEA8D70, 4, 5, 30, 21), (0x44F043E91CEA8D70, 5, 64, 31, 77),
        (0x44F043E91CEA8D70, 20, 78, 25, 80), (0x44F043E91CEA8D70, 105, 79, 119, 82),
        (0x44F043E91CEA8D70, 100, 116, 127, 127),
        (0x44F043E91CEA8D70, 64, 3, 76, 17), (0x44F043E91CEA8D70, 103, 2, 116, 16),
        (0x44F043E91CEA8D70, 68, 39, 71, 41), (0x44F043E91CEA8D70, 106, 43, 109, 45),
        # f_rplay0d: the top row of a frame's hair (drawn touching the feet above it); in the unused
        # lower half (no frame of p_rplay.opd draws rows 64-100) two loose strands, and the lying-down
        # frame whose legs the anchor rule took for hair
        (0x44F043E91CEA8D70, 95, 33, 100, 33), (0x44F043E91CEA8D70, 70, 71, 70, 72),
        (0x44F043E91CEA8D70, 95, 75, 95, 78), (0x44F043E91CEA8D70, 44, 83, 75, 95, False),
        # f_rplay10: two head pieces at the bottom edge (arms raised)
        (0xFD01FDAF8CD4E643, 86, 110, 96, 124), (0xFD01FDAF8CD4E643, 104, 110, 127, 124),
        # f_rplay10: the first frame's hair below the anchor's reach (the mass falling down her back, the
        # inner loop's strand down her spine, the outer loops), two swept tips
        (0xFD01FDAF8CD4E643, 10, 21, 18, 29), (0xFD01FDAF8CD4E643, 26, 21, 27, 23),
        (0xFD01FDAF8CD4E643, 21, 24, 24, 29), (0xFD01FDAF8CD4E643, 31, 21, 32, 26),
        (0xFD01FDAF8CD4E643, 86, 12, 86, 12), (0xFD01FDAF8CD4E643, 124, 7, 124, 7),
        # f_rplay12: hair swept straight up (under the feet of the frame above), a front-facing frame
        # under hair, two arms-up frames with the hair hanging beside the face
        (0xF5A9D4E01F6A3DFC, 40, 40, 60, 63), (0xF5A9D4E01F6A3DFC, 60, 63, 65, 65),
        (0xF5A9D4E01F6A3DFC, 80, 40, 98, 56), (0xF5A9D4E01F6A3DFC, 80, 57, 87, 59),
        (0xF5A9D4E01F6A3DFC, 44, 86, 69, 102), (0xF5A9D4E01F6A3DFC, 78, 86, 101, 102),
        # f_rplay12: a swept tip, a strand beside a face down to the neck, the hair over the shoulder of
        # the front-facing standing frame, the top of a frame's hair (under the feet of the one above)
        (0xF5A9D4E01F6A3DFC, 23, 1, 24, 1), (0xF5A9D4E01F6A3DFC, 88, 22, 91, 23),
        (0xF5A9D4E01F6A3DFC, 109, 57, 117, 61), (0xF5A9D4E01F6A3DFC, 8, 85, 20, 88),
    ],
}
FX = {"soma-green-hair": (1, DIO_GREEN), **{k: (v["cid"], None) for k, v in HAIR_SPLITS.items()}}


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


def nearest_label(idx, a, b, shared):
    """Shared pixels take the label (1 = a, 2 = b) of the nearest a/b pixel (8-neighbour BFS)."""
    from collections import deque
    lab = [0] * (DIM * DIM)
    dist = [1 << 30] * (DIM * DIM)
    q = deque()
    for i, v in enumerate(idx):
        if v in a:
            lab[i], dist[i] = 1, 0
            q.append(i)
        elif v in b:
            lab[i], dist[i] = 2, 0
            q.append(i)
    while q:
        p = q.popleft()
        x, y = p % DIM, p // DIM
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                nx, ny = x + dx, y + dy
                if 0 <= nx < DIM and 0 <= ny < DIM:
                    r = ny * DIM + nx
                    if idx[r] in shared and dist[r] > dist[p] + 1:
                        dist[r] = dist[p] + 1
                        lab[r] = lab[p]
                        q.append(r)
    return lab


def hair_split_mask(idx, h):
    figs = components(idx, lambda v: v != 0)
    fig_of = [-1] * (DIM * DIM)
    fig_any = [-1] * (DIM * DIM)  # every blob, also the small ones
    min_fig = h["small_fig"] or 150
    for f, c in enumerate(figs):
        for p in c:
            fig_any[p] = f
            if len(c) >= min_fig:
                fig_of[p] = f
    score_px = [i for i, v in enumerate(idx) if v in h["score"]] if h["anchor"] == 1 else []
    anchor = {}  # fig -> (x, y, key)
    extra = {}  # anchor 0 + extra_dx: fig -> [(x, y, top row)] further heads in the same blob
    tried = set()  # small_fig blobs whose topmost face was looked at
    first_shape = {}  # fig -> pixel offsets of its topmost face (extra_dx twins)

    def face_window(f, p0):  # face pixels of the blob in a 13x11 window under p0, relative to p0
        x0, y0 = p0 % DIM, p0 // DIM
        return {(p % DIM - x0, p // DIM - y0) for p in figs[f]
                if idx[p] in h["face"] and abs(p % DIM - x0) <= 6 and 0 <= p // DIM - y0 <= 10}

    def same_face(a, b):  # >= 80% of the face pixels around both tops line up
        return 5 * len(a & b) >= 4 * len(a | b)

    def hair_over(f, cx, my):  # a hair shade >= 2 rows over the face's top row, within 4 columns
        return any(idx[p] in h["src"] and p // DIM <= my - 2 and abs(p % DIM - cx) <= 4 for p in figs[f])
    # Anchor 1 + piece_px: a blob under piece_px pixels is a loose body part (frames like the
    # double-jump somersault draw the head as its own piece, sometimes two heads in one blob), so
    # every face cluster in it with >= piece_score score pixels within sqrt(r2) anchors hair too.
    # A piece under 150 px with no face pixel, >= piece_score score pixels and at least half its
    # pixels in hair shades is the back of the head: all its hair-side shades are hair.
    pieces = {}  # fig -> [(x, y)]
    for c in components(idx, lambda v: v in h["face"]):
        if h["anchor"] == 1 and h["piece_px"] and len(figs[fig_any[c[0]]]) < h["piece_px"]:
            fa = fig_any[c[0]]
            cx = sum(p % DIM for p in c) / len(c)
            cy = sum(p // DIM for p in c) / len(c)
            sc = sum(1 for i in score_px if fig_any[i] == fa and (i % DIM - cx) ** 2 + (i // DIM - cy) ** 2 <= h["r2"])
            if sc >= h["piece_score"]:
                pieces.setdefault(fa, []).append((cx, cy))
        f = fig_of[c[0]]
        if f < 0:
            continue
        if h["anchor"] == 0:
            if len(c) < 3:
                continue
            my = min(p // DIM for p in c)
            xs = [p % DIM for p in c if p // DIM <= my + 3]
            cx = sum(xs) / len(xs)
            if len(figs[f]) < 150 and f not in anchor:
                # small_fig: a loose head piece anchors only if its topmost face is 5+ px under hair.
                if f in tried or len(c) < 5 or not hair_over(f, cx, my):
                    tried.add(f)
                    continue
            shape = face_window(f, c[0])
            if f in anchor:
                # Frames drawn touching make one blob. A face under hair is another head if it starts
                # within extra_dy rows of the topmost face and extra_dx+ columns from every head so
                # far (frames side by side), or if it is the same shape as the topmost face and
                # extra_dx+ columns or 8+ rows from every head so far (the same pose again, also
                # one frame stacked under another).
                pts = [anchor[f][:2]] + [e[:2] for e in extra.get(f, [])]
                side = my <= anchor[f][2] + h["extra_dy"] and all(abs(cx - px) >= h["extra_dx"] for px, _ in pts)
                twin = same_face(shape, first_shape[f]) and all(
                    abs(cx - px) >= h["extra_dx"] or abs(my + 2 - py) >= 8 for px, py in pts)
                if h["extra_dx"] and (side or twin) and hair_over(f, cx, my):
                    # Its hair rises no higher over its face than the topmost head's does over its own
                    # (keeps a stacked frame's head off the feet of the frame above it).
                    fig_top = min(q // DIM for q in figs[f])
                    extra.setdefault(f, []).append((cx, my + 2, my - (anchor[f][2] - fig_top)))
                continue
            anchor[f] = (cx, my + 2, my)
            first_shape[f] = shape
        else:
            cx = sum(p % DIM for p in c) / len(c)
            cy = sum(p // DIM for p in c) / len(c)
            sc = sum(1 for i in score_px if fig_of[i] == f and (i % DIM - cx) ** 2 + (i // DIM - cy) ** 2 <= h["r2"])
            if f in anchor and sc <= anchor[f][2]:
                continue
            anchor[f] = (cx, cy, sc)
    base = nearest_label(idx, h["excl_hair"], h["excl_other"], h["src"]) if h["excl_hair"] else None
    back = set()
    if h["anchor"] == 1 and h["piece_px"] and base is not None:
        for f, c in enumerate(figs):
            if (len(c) < 150 and not any(idx[p] in h["face"] for p in c)
                    and sum(1 for p in c if idx[p] in h["score"]) >= h["piece_score"]
                    and 2 * sum(1 for p in c if idx[p] in h["src"]) >= len(c)):
                back.add(f)
    mask = [0] * (DIM * DIM)
    sheet = fnv1a(bytes(idx))
    rects = [r[1:5] for r in HAIR_RECTS.get(h.get("name"), []) if r[0] == sheet and r[5:] != (False,)]
    no_hair = [r[1:5] for r in HAIR_RECTS.get(h.get("name"), []) if r[0] == sheet and r[5:] == (False,)]
    for i, v in enumerate(idx):
        if v not in h["src"]:
            continue
        if base is not None and base[i] != 1:
            continue
        if any(x0 <= i % DIM <= x1 and y0 <= i // DIM <= y1 for x0, y0, x1, y1 in no_hair):
            continue
        if fig_any[i] in back or any(x0 <= i % DIM <= x1 and y0 <= i // DIM <= y1 for x0, y0, x1, y1 in rects):
            mask[i] = 1
            continue
        f = fig_of[i]
        pts = [(x, y, -1) for x, y in pieces.get(fig_any[i], [])]
        if f >= 0 and f in anchor:
            pts.append((anchor[f][0], anchor[f][1], -1))
            pts += extra.get(f, [])
        if any((i % DIM - ax) ** 2 + (i // DIM - ay) ** 2 <= h["r2"] and top <= i // DIM <= ay + h["below"]
               for ax, ay, top in pts):
            mask[i] = 1
    return mask


def hair_split(idx, h):
    mask = hair_split_mask(idx, h)
    return bytearray((h["hair_to"].get(v, v) if mask[i] else h["other_to"].get(v, v)) for i, v in enumerate(idx))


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
        idx = skin_tool.csr_to_idx(raw)
        new = hair_split(idx, HAIR_SPLITS[args.fx]) if args.fx in HAIR_SPLITS else soma_green_hair(idx)
        data = skin_tool.idx_to_csr(raw, new)
        results.append((s.name, new))
        if args.hash:
            print(f"{s.name} {fnv1a(data):016x}")
    if args.png:
        if pal5 is None:  # hair split: grey by index, the hair's entries green
            h = HAIR_SPLITS[args.fx]
            pal = [(40 + i * 12,) * 3 for i in range(16)]
            for e in set(h["hair_to"].values()) | (h["excl_hair"] or set()):
                pal[e] = (0, 255, 0)
        else:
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
