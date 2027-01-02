"""Cut Rafe's painted portrait out of its paper: writes portrait.png (what build_rafe_menu.py uses).

  python mod_workspace/tools/rafe_art/cut_portrait.py <painting.png>

The numbers belong to that painting (928 x 1312). The figure gets a soft edge without paper in it, the light round the
card stays as a see-through glow, and the whip's tip is taken off the handle: a piece of the painting's own chain
hangs from the ring there instead (the tip belongs at the far end, which is out of the picture).
"""
from __future__ import annotations

import sys
from pathlib import Path

import cv2
import numpy as np

OUT = Path(__file__).resolve().parent / "portrait.png"
SIZE = 928, 1312
CHAIN = 105, 1025, 312, 1312                                       # paper shows through between the links
HOLES = (175, 440, 240, 535), (715, 500, 745, 570), (283, 890, 310, 918), (72, 1054, 92, 1082)   # and inside the raised hand, under the scarf, at the elbow, in the ring
PALE = (130, 320, 245, 700), (135, 640, 235, 730), (330, 915, 390, 1020)   # light things of his: card, cuffs
TROUSERS = 294, 1085, 330, 1312
TIP = (73, 1079), (90, 1079), (99, 1076), (113, 1074), (110, 1100), (110, 1140), (82, 1198), (36, 1131)   # the diamond at the handle, with room to spare
NECK = 75, 1066, 87, 1080                                          # its loop inside the handle's ring
STRAND = (119, 1103), (119, 1122), (120, 1145), (122, 1170), (129, 1194), (136, 1216), (146, 1239), (160, 1269), (174, 1290), (190, 1307)   # a chain with free paper on its left ...
SWAG = (81, 1068), (80, 1097), (83, 1119), (90, 1143), (101, 1166), (116, 1186), (134, 1200)         # ... and where its copy hangs
WIDE = 13                                                          # half the width taken along with it
GLOW = np.array((205, 232, 120), np.float32)                       # B G R of the card's light


def blur_fill(img: np.ndarray, known: np.ndarray, steps) -> np.ndarray:
    """img where it is known, spread smoothly into the rest."""
    k = known.astype(np.float32)
    num, den = np.zeros_like(img), np.zeros(k.shape, np.float32)
    for sigma, w in steps:
        num += w * cv2.GaussianBlur(img * k[..., None], (0, 0), sigma)
        den += w * cv2.GaussianBlur(k, (0, 0), sigma)
    return num / np.maximum(den, 1e-12)[..., None]


def far(lab: np.ndarray, paper: np.ndarray) -> np.ndarray:
    return np.sqrt((((lab - paper) * (0.6, 1.4, 1.4)) ** 2).sum(-1)).astype(np.float32)


def curve(points, n: int) -> np.ndarray:
    """n points at equal steps along a smooth line through the points."""
    p = np.array(points, float)
    t = np.linspace(0, len(p) - 1, 2000)
    i = np.clip(t.astype(int), 0, len(p) - 2)
    q = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    a, b, c, d = q[i], q[i + 1], q[i + 2], q[i + 3]
    u = (t - i)[:, None]
    line = 0.5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u ** 2 + (3 * b - a - 3 * c + d) * u ** 3)
    s = np.r_[0, np.cumsum(np.hypot(*np.diff(line, axis=0).T))]
    at = np.linspace(0, s[-1], n)
    return np.c_[np.interp(at, s, line[:, 0]), np.interp(at, s, line[:, 1])]


def chain(rgba: np.ndarray) -> np.ndarray:
    """STRAND (its free left half, mirrored) bent along SWAG, premultiplied, on an empty picture."""
    length = lambda pts: np.hypot(*np.diff(curve(pts, 500), axis=0).T).sum()
    n = int(length(SWAG) * 2)
    src = curve(STRAND, int(length(STRAND) * 2))[:n]
    dst = curve(SWAG, n)
    side = lambda c: np.gradient(c, axis=0)[:, ::-1] * (1, -1) / np.hypot(*np.gradient(c, axis=0).T)[:, None]
    h, w = rgba.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    ys, xs = slice(1040, 1240), slice(50, 180)
    p = np.stack([xx[ys, xs], yy[ys, xs]], -1)[:, :, None]
    d2 = ((p - dst) ** 2).sum(-1)
    i = d2.argmin(-1)
    off = ((p[:, :, 0] - dst[i]) * side(dst)[i]).sum(-1)
    at = (src[i] - np.abs(off)[..., None] * side(src)[i]).astype(np.float32)
    ends = (i > 0) & (i < n - 1)
    got = cv2.remap(rgba, at[..., 0], at[..., 1], cv2.INTER_CUBIC, borderValue=0)
    got = np.clip(got, 0, 255) * (np.clip(WIDE - np.abs(off), 0, 1) * ends)[..., None]
    out = np.zeros_like(rgba)
    out[ys, xs] = got
    return out


def cut(bgr: np.ndarray) -> np.ndarray:
    h, w = bgr.shape[:2]
    if (w, h) != SIZE:
        sys.exit(f"this painting is {w} x {h}, the numbers in here are for {SIZE[0]} x {SIZE[1]}")
    s = bgr.astype(np.float32)
    lab = cv2.cvtColor(bgr, cv2.COLOR_BGR2LAB).astype(np.float32)
    box = lambda b: (slice(b[1], b[3]), slice(b[0], b[2]))
    tip = np.zeros((h, w), np.uint8)
    cv2.fillPoly(tip, [np.array(TIP)], 1)
    tip[box(NECK)] = 1
    pale = np.zeros((h, w), bool)
    for b in PALE:
        pale[box(b)] = True
    links = np.zeros((h, w), bool)
    links[box(CHAIN)] = True
    links[box(TROUSERS)] = False
    between = links & (lab[..., 0] > 150) & (lab[..., 2] > 132.5)      # paper in the shade of the chain; the metal is grey

    # the figure: what is not paper and hangs together, first roughly, then against the paper close by
    margin = np.r_[lab[:, :40].reshape(-1, 3), lab[:80].reshape(-1, 3)]
    fig = (lab[..., 0] < margin[:, 0].mean() - 45).astype(np.uint8)
    for _ in range(2):
        free = cv2.dilate(fig | tip, np.ones((9, 9), np.uint8)) == 0
        paper = blur_fill(lab, free, ((4, 1), (12, 1e-3), (40, 1e-6)))
        d = far(lab, paper)
        near = cv2.GaussianBlur(d, (0, 0), 0.8)
        n, lbl, st, _ = cv2.connectedComponentsWithStats((near < 9).astype(np.uint8), connectivity=4)
        bare = np.zeros((h, w), bool)
        for i in range(1, n):
            bare |= (lbl == i) if st[i, 4] > 3000 and lab[..., 0][lbl == i].mean() > 180 else False
        light = (lab[..., 0] > 172) & (d < 34)
        for b in HOLES:
            bare[box(b)] |= light[box(b)]
        grown = ((bare | ((lab[..., 0] > 182) & (d < 26) & ~pale)) & (tip == 0)).astype(np.uint8)   # brighter strokes at the edge
        n, lbl = cv2.connectedComponents(grown, connectivity=4)
        bare |= np.isin(lbl, np.setdiff1d(np.unique(lbl[bare]), 0)) | between
        bare |= tip > 0
        _, lbl, st, _ = cv2.connectedComponentsWithStats((~bare).astype(np.uint8), connectivity=8)
        fig = (lbl == 1 + st[1:, 4].argmax()).astype(np.uint8)

    # how solid the edge is: where its colour lies between the paper and the figure just inside
    disc = lambda n: cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (n, n))
    inside = np.where(pale, cv2.erode(fig, disc(5)), cv2.erode(fig, disc(13)))
    core = (inside > 0) | ((fig > 0) & (d > 62) & (lab[..., 0] < 150))
    behind = cv2.cvtColor(np.clip(paper, 0, 255).astype(np.uint8), cv2.COLOR_LAB2BGR).astype(np.float32)
    ink = blur_fill(s, core, ((1.5, 1), (4, 1e-3), (12, 1e-6)))
    v = ink - behind
    a = np.clip(((s - behind) * v).sum(-1) / np.maximum((v * v).sum(-1), 400), 0, 1)
    a = np.clip((a - 0.12) / 0.76, 0, 1)
    reach = cv2.dilate(fig, np.ones((3, 3), np.uint8)) > 0
    a = np.where(core, 1, np.where(reach & (tip == 0), a, 0)).astype(np.float32)
    k = np.maximum(a, 0.3)[..., None]
    col = np.where(core[..., None], s, np.minimum(np.clip((s - behind * (1 - k)) / k, 0, 255), np.maximum(ink * 1.12, 30)))
    pre = np.dstack([col * a[..., None], a * 255])

    # the chain that hangs from the ring now, behind handle and coil
    lay = lambda top, under: top + under * (1 - top[..., 3:] / 255)
    pre = lay(pre, chain(pre))

    # the light round the card: how much greener than plain paper, smooth, behind everything
    yy, xx = np.mgrid[0:h, 0:w]
    plain = np.median(lab[:80].reshape(-1, 3), 0)[1]
    g = cv2.GaussianBlur(np.clip(plain - paper[..., 1] - 1.5, 0, None), (0, 0), 3) / 26
    g *= np.clip((190 - np.hypot(xx - 187, (yy - 400) * 0.95)) / 70, 0, 1)
    g = np.clip(g, 0, 0.8).astype(np.float32)
    pre = lay(pre, np.dstack([g[..., None] * GLOW, g * 255]))

    out = np.dstack([pre[..., :3] / np.maximum(pre[..., 3:] / 255, 1e-3), pre[..., 3]]).clip(0, 255).round().astype(np.uint8)
    out[out[..., 3] < 3] = 0
    return out


if __name__ == "__main__":
    pic = cv2.imread(sys.argv[1])
    if pic is None:
        sys.exit(f"cannot read {sys.argv[1]}")
    cv2.imwrite(str(OUT), cut(pic), [cv2.IMWRITE_PNG_COMPRESSION, 9])
    print(f"[rafe-art] {OUT}")
