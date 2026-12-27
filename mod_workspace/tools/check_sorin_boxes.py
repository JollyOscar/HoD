"""Does what Sorin's cuts show match what they hit? Reads the built files, not the drawing code.

  python mod_workspace/tools/check_sorin_boxes.py --opd <folder of p_sorin.opd> --weapons <folder of p_wpb0.opd ...> [--png out.png]
For every tick with an attack box: the light-coloured slash and blade pixels against the box. Fails when a box
reaches more than TOL pixels past the drawing in front, above or below, when an own cut's slash leaves its box
by more than TOL, or when an own cut hurts without a slash. The picture shows body, sword and boxes together.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "sorin_art")]
import opd_tool as opd  # noqa: E402
import rig  # noqa: E402

BOX = (-72, -90, 88, 30)
TOL = 8
CUTS = {107: "draw", 108: "return cut", 109: "perfect draw", 112: "air draw", 114: "crouch draw", 130: "overhead cut",
        136: "perfect air draw", 137: "perfect crouch draw"}


def bright(r: opd.Renderer, frame: int) -> np.ndarray:
    """Slash and blade colours of a frame (D2, C4, WHT)."""
    a = r.frame(frame, BOX)
    m = np.zeros(a.shape[:2], bool)
    for k in (rig.D2, rig.C4, rig.WHT):
        m |= (a[..., 3] > 0) & (a[..., :3] == r.pals[0][k][:3]).all(-1)
    return m


def extent(m):
    ys, xs = np.nonzero(m)
    return xs.min() + BOX[0], ys.min() + BOX[1], xs.max() + BOX[0] + 1, ys.max() + BOX[1] + 1


def swords(folder: Path) -> list[Path]:
    """His sword files: wpb0..bf, wpc1 (the Yamato), wpc2..d0. wpc0 is the Yamato in other hands."""
    return sorted(p for p in folder.glob("p_wp??.opd") if 0xB0 <= int(p.stem[4:], 16) <= 0xD0 and p.stem[4:] != "c0")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--opd", type=Path, required=True)
    ap.add_argument("--weapons", type=Path)
    ap.add_argument("--png", type=Path)
    n = ap.parse_args()
    body = opd.Renderer(n.opd / "p_sorin.opd")
    bad, shots = [], []

    def ticks(o, a):
        return [s.frame for s in o.anims[a].steps for _ in range(s.time)]
    for a, name in CUTS.items():
        for t, f in enumerate(ticks(body.opd, a)):
            hits = body.opd.frames[f].hits[1:]
            shots.append((a, t, [body.frame(f, BOX)], hits))
            if not hits:
                continue
            m = bright(body, f)
            m[:, :max(0, 18 - BOX[0])] = False                # his own hair and buckles; the slash is in front of him
            if m.sum() < 12:
                bad.append(f"{name} tick {t}: hurts without a slash")
                continue
            x0, y0, x1, y1 = extent(m)
            bx1, by0, by1 = max(x + w for x, _, w, _ in hits), min(y for _, y, _, _ in hits), max(y + h for _, y, _, h in hits)
            for what, d in (("front", bx1 - x1), ("top", y0 - by0), ("bottom", by1 - y1)):
                if d > TOL:
                    bad.append(f"{name} tick {t}: box reaches {d} px past the slash at the {what}")
            if x1 - bx1 > TOL:
                bad.append(f"{name} tick {t}: slash leaves the box by {x1 - bx1} px in front")
    if n.weapons:
        if not swords(n.weapons):
            bad.append(f"no sword files in {n.weapons}")
        for p in swords(n.weapons):
            r = opd.Renderer(p)
            for a in range(len(r.opd.anims)):
                live = None
                for t, f in enumerate(ticks(r.opd, a)[:19]):
                    hits = r.opd.frames[f].hits
                    sw = r.frame(f, BOX)
                    if p.stem == "p_wpb5":
                        base = ticks(body.opd, 62)[t]
                        shots.append((f"62 sword {a}", t, [body.frame(base, BOX), sw], hits))
                    if hits:                                   # the whole sweep against the whole box
                        m = sw[..., 3] > 0
                        live = m if live is None else live | m
                boxes = [b for f in ticks(r.opd, a) for b in r.opd.frames[f].hits]
                x0, y0, x1, y1 = extent(live)
                bx1, by0, by1 = max(b[0] + b[2] for b in boxes), min(b[1] for b in boxes), max(b[1] + b[3] for b in boxes)
                for what, d in (("front", abs(bx1 - x1)), ("top", max(0, y0 - by0)), ("bottom", max(0, by1 - y1))):
                    if d > TOL:
                        bad.append(f"{p.stem} swing {a}: {d} px off at the {what}")
    if n.png:
        from PIL import Image, ImageDraw
        w, h, cols = BOX[2] - BOX[0], BOX[3] - BOX[1], 10
        rows, key = [], None
        for s in shots:
            if s[0] != key or len(rows[-1]) == cols:
                if s[0] != key or s[1] < 20:
                    rows.append([])
                key = s[0]
            if len(rows[-1]) < cols:
                rows[-1].append(s)
        im = Image.new("RGB", (cols * w * 2, len(rows) * h * 2), (70, 74, 90))
        dr = ImageDraw.Draw(im)
        for y, row in enumerate(rows):
            for x, (a, t, layers, hits) in enumerate(row):
                for q in layers:
                    q = Image.fromarray(q).resize((w * 2, h * 2), 0)
                    im.paste(q, (x * w * 2, y * h * 2), q)
                ox, oy = (x * w - BOX[0]) * 2, (y * h - BOX[1]) * 2
                for bx, by, bw, bh in hits:
                    dr.rectangle((ox + bx * 2, oy + by * 2, ox + (bx + bw) * 2, oy + (by + bh) * 2), outline=(255, 70, 70))
                dr.text((x * w * 2 + 4, y * h * 2 + 4), f"{a} t{t}", fill=(255, 255, 0))
        im.save(n.png)
    for b in bad:
        print("  FAIL", b)
    print(f"[sorin-boxes] {'FAIL' if bad else 'PASS'}: {len(CUTS)} cuts" + (f", {len(swords(n.weapons))} swords" if n.weapons else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
