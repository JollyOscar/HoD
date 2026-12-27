"""Sorin Valcrest: his pictures, sword and palette. No game art is read or used here.

A Pose names a picture of the art sheet (look.png, places and anchors in look.json) and says where the sword
is. The body in the sheet has no weapon: sheath and blade are drawn here, so any picture can be swapped by
replacing it in the sheet. Sprite pixels, origin = ground point under him, x forward, y down. He faces right.

Palette (15 colours + transparent), see PALETTE.
"""
from __future__ import annotations

import json
import math
from dataclasses import dataclass, field, replace
from pathlib import Path

import numpy as np
from PIL import Image

S = 4                      # supersampling
W, H = 160, 144            # canvas in sprite pixels
OX, OY = 72, 108           # origin (feet) on the canvas

OUT, C1, C2, C3, C4, LIN, WHT, G1, G2, D1, D2, K1, K2, R1, R2 = range(1, 16)
PALETTE = [  # default outfit: dark grey coat, dull gold, red sheath, white hair
    (0, 0, 0), (13, 12, 16), (26, 28, 34), (37, 40, 48), (78, 83, 94), (194, 196, 206), (142, 30, 42), (253, 255, 255),
    (120, 94, 50), (170, 142, 80), (72, 68, 82), (124, 123, 144), (160, 104, 62), (217, 174, 133), (78, 34, 26), (146, 78, 40),
]

@dataclass
class Pose:
    pic: tuple = ("idle", 0.0)            # picture of the art sheet: set, number (in-betweens round to the nearest)
    hilt: bool = True                     # sword in the sheath
    blade: float | None = None            # blade direction from the grip hand (sword drawn)
    blade_len: float = 27.0
    sheath: bool = True
    roll: float = 0.0                     # turn the whole picture (somersaults), degrees, drawn in quarter turns
    fx: list = field(default_factory=list)


def lerp(a: Pose, b: Pose, t: float) -> Pose:
    """In-between of two poses: the same set of pictures plays through, another set cuts over half way."""
    near = a if t < 0.5 else b
    mix = lambda x, y: x + (y - x) * t
    return replace(near, pic=(a.pic[0], mix(a.pic[1], b.pic[1])) if a.pic[0] == b.pic[0] else near.pic,
                   blade_len=mix(a.blade_len, b.blade_len), roll=mix(a.roll, b.roll),
                   blade=mix(a.blade, b.blade) if None not in (a.blade, b.blade) and max(a.blade, b.blade) < 1000 else near.blade)


def vec(deg: float) -> np.ndarray:
    a = math.radians(deg)
    return np.array([math.sin(a), math.cos(a)])


_yy, _xx = np.mgrid[0:H * S, 0:W * S]
GX = (_xx + 0.5) / S - OX
GY = (_yy + 0.5) / S - OY
LIGHT = np.array([0.55, -0.83])


def _box(lo, hi):
    x0, x1 = (int(np.clip((v + OX) * S, 0, W * S)) for v in (lo[0] - 0.5, hi[0] + 1.0))
    y0, y1 = (int(np.clip((v + OY) * S, 0, H * S)) for v in (lo[1] - 0.5, hi[1] + 1.0))
    return slice(y0, max(y1, y0 + 1)), slice(x0, max(x1, x0 + 1))


class Layer:
    """One body part: drawn at 4x, reduced, then finished with single-pixel strokes."""

    def __init__(self):
        self.big = np.zeros((H * S, W * S), np.uint8)
        self.px = None

    def capsule(self, a, b, ra, rb, ramp, bias=0.0):
        a, b = np.asarray(a, float), np.asarray(b, float)
        d = b - a
        L2 = max(1e-6, float(d @ d))
        box = _box(np.minimum(a, b) - max(ra, rb), np.maximum(a, b) + max(ra, rb))
        gx, gy = GX[box], GY[box]
        t = np.clip(((gx - a[0]) * d[0] + (gy - a[1]) * d[1]) / L2, 0, 1)
        dx, dy = gx - (a[0] + t * d[0]), gy - (a[1] + t * d[1])
        r = ra + (rb - ra) * t
        m = dx * dx + dy * dy <= r * r
        shade = (dx * LIGHT[0] + dy * LIGHT[1]) / r + bias
        self._ramp(box, m, shade, ramp)
        return self

    def _ramp(self, box, m, shade, ramp):
        n = len(ramp)
        cuts = {1: [], 2: [0.0], 3: [-0.35, 0.4], 4: [-0.55, 0.0, 0.62]}[n]
        lv = np.zeros(shade.shape, np.int8)
        for c in cuts:
            lv += shade > c
        self.big[box][m] = np.asarray(ramp, np.uint8)[lv][m]

    def poly(self, pts, shade_fn, ramp):
        pts = np.asarray(pts, float)
        box = _box(pts.min(0), pts.max(0))
        gx, gy = GX[box], GY[box]
        m = np.zeros(gx.shape, bool)
        j = len(pts) - 1
        for i in range(len(pts)):
            xi, yi = pts[i]
            xj, yj = pts[j]
            if yi != yj:
                c = ((yi > gy) != (yj > gy)) & (gx < (xj - xi) * (gy - yi) / (yj - yi) + xi)
                m ^= c
            j = i
        sh = shade_fn(gx, gy) if callable(shade_fn) else np.full(gx.shape, float(shade_fn))
        self._ramp(box, m, sh, ramp)
        return self

    def reduce(self):
        self.px = np.zeros((H, W), np.uint8)
        rows, cols = np.nonzero(self.big.any(1))[0], np.nonzero(self.big.any(0))[0]
        if not len(rows):
            return self
        y0, y1, x0, x1 = rows[0] // S, rows[-1] // S + 1, cols[0] // S, cols[-1] // S + 1
        b = self.big[y0 * S:y1 * S, x0 * S:x1 * S].reshape(y1 - y0, S, x1 - x0, S).transpose(0, 2, 1, 3).reshape(y1 - y0, x1 - x0, S * S)
        cnt = np.stack([(b == k).sum(-1) for k in range(1, 16)], -1)
        solid = cnt.sum(-1) >= S * S * 0.45
        self.px[y0:y1, x0:x1] = np.where(solid, cnt.argmax(-1) + 1, 0)
        return self

    def edge(self, dark):
        """Darken the lower/back rim so parts read apart where they overlap."""
        if self.px is None:
            self.reduce()
        p = self.px
        m = p > 0
        below = np.zeros_like(m)
        below[:-1] = m[1:]
        left = np.zeros_like(m)
        left[:, 1:] = m[:, :-1]
        p[m & ~(below & left)] = dark
        return self

    def line(self, pts, col, only_on=False):
        if self.px is None:
            self.reduce()
        for a, b in zip(pts[:-1], pts[1:]):
            n = int(max(abs(b[0] - a[0]), abs(b[1] - a[1])) * 2) + 1
            for i in range(n + 1):
                x = int(math.floor(a[0] + (b[0] - a[0]) * i / n + OX))
                y = int(math.floor(a[1] + (b[1] - a[1]) * i / n + OY))
                if 0 <= x < W and 0 <= y < H and (not only_on or self.px[y, x]):
                    self.px[y, x] = col
        return self

    def dot(self, p, col, only_on=False):
        return self.line([p, p], col, only_on)


def _blade(p, deg, length, grip: float = 5.0) -> Layer:
    """Sorin's katana out of its sheath: slightly curved, bright edge, small gold guard, pale grip."""
    L = Layer()
    L.reduce()
    u = vec(deg)
    n = np.array([u[1], -u[0]])
    if n[1] > 0:
        n = -n
    base = p + u * 2.6
    pts = [base + u * (length * t) + n * (1.2 - 2.4 * (t - 0.4) ** 2) for t in np.linspace(0, 1, 12)]
    L.line([q - n * 1.0 for q in pts[:-2]], C4)
    L.line(pts, WHT)
    L.line([p - u * grip, p + u * 1.6], C4)
    L.line([base - n * 2.0, base + n * 2.0], G2)
    return _outlined(L)


def _sheath(p, deg, hilt: bool, length: float = 23.0) -> Layer:
    """Dark red sheath hung outside the coat; p = its mouth."""
    L = Layer()
    L.reduce()
    u = vec(deg)
    n = np.array([u[1], -u[0]])
    if n[1] > 0:
        n = -n
    bow = [p + u * (length * t) + n * (3.0 * t * (1 - t)) for t in np.linspace(0, 1, 9)]
    L.line([q - n for q in bow], R1)
    L.line(bow, LIN)
    L.line([bow[-1] - u * 2.4 - n, bow[-1] - n], G1)
    L.line([bow[-1] - u * 2.4, bow[-1]], G1)
    if hilt:
        L.line([p - u * 7.0 - n, p - u * 1.5 - n], D2)
        L.line([p - u * 7.0, p - u * 1.5], WHT)
        L.line([p - u * 0.8 - n * 2.0, p - u * 0.8 + n * 1.6], G2)
    return _outlined(L)


def _outlined(L: Layer) -> Layer:
    m = L.px > 0
    n = np.zeros_like(m)
    n[1:] |= m[:-1]
    n[:-1] |= m[1:]
    n[:, 1:] |= m[:, :-1]
    n[:, :-1] |= m[:, 1:]
    L.px[n & ~m] = OUT
    return L


LOOK = json.loads((Path(__file__).with_name("look.json")).read_text(encoding="utf-8"))
_SHEET = np.asarray(Image.open(Path(__file__).with_name("look.png")))


# finished pictures (body, sword and slash in one), made with takes_build: they replace a set of the same name
TAKES = json.loads((Path(__file__).with_name("takes.json")).read_text(encoding="utf-8"))
_TAKES = np.asarray(Image.open(Path(__file__).with_name("takes.png")))
# the walk on the lobby cards (animation 144) and the small bust beside a teammate's HP bar (frame 424) in files of their own
_CARD = json.loads((Path(__file__).with_name("card.json")).read_text(encoding="utf-8"))
_CARD_SHEET = np.asarray(Image.open(Path(__file__).with_name("card.png")))
TAKES["pictures"].update(_CARD["pictures"])
TAKES["moves"].update(_CARD["moves"])


def take(P: Pose) -> dict | None:
    """The finished picture for this pose, None when it is put together from the art sheet and a sword."""
    s = TAKES["pictures"].get(P.pic[0])
    if s is None or not P.sheath or P.blade is not None or not P.hilt:
        return None
    return s[min(s, key=lambda k: (abs(int(k) - P.pic[1]), int(k)))]


HOME, GRIP = 1001.0, 1002.0                        # blade "angles": back in the sheath, held in both hands


def entry(P: Pose) -> dict:
    """The picture nearest to P.pic: box in the sheet, place on the origin, grip hand, mouth of the sheath."""
    s = LOOK[P.pic[0]]
    return s[min(s, key=lambda k: (abs(int(k) - P.pic[1]), int(k)))]


def hand(P: Pose) -> np.ndarray:
    """The hand that holds the sword; at the hilt when it is not stretched out."""
    e = entry(P)
    return np.array(e["hand"] or e["hilt"], float)


def draw(P: Pose, outline: bool = True) -> np.ndarray:
    """Palette-index picture (H x W) of one pose."""
    e = take(P)
    if e:
        x, y, w, h = e["box"]
        img = np.zeros((H, W), np.uint8)
        img[OY + e["at"][1]:OY + e["at"][1] + h, OX + e["at"][0]:OX + e["at"][0] + w] = (_CARD_SHEET if P.pic[0] in _CARD["pictures"] else _TAKES)[y:y + h, x:x + w]
        for f in P.fx:
            img = f(img, P, np.zeros(2), np.zeros(2))
        return img
    e = entry(P)
    x, y, w, h = e["box"]
    img = np.zeros((H, W), np.uint8)
    img[OY + e["at"][1]:OY + e["at"][1] + h, OX + e["at"][0]:OX + e["at"][0] + w] = _SHEET[y:y + h, x:x + w]
    hd = hand(P)
    layers = []
    if P.sheath:
        layers.append(_sheath(np.array(e["hilt"], float), e["sheath"], P.hilt).px)
    if P.blade is not None:
        at, deg = hd, P.blade
        if deg == HOME:                            # going back in: along the sheath, hand on the grip
            deg = e["sheath"]
            at = np.array(e["hilt"], float) - vec(deg) * (P.blade_len + 3.0)
        elif deg == GRIP:                          # both hands on it: the line through the hands
            deg = e["grip"]
        layers.append(_blade(at, deg, P.blade_len, 10.0 if P.pic[0] == "over" and P.pic[1] < 4 else 5.0).px)
    skin = np.isin(img, (K1, K2))                  # fingers stay in front of grip and sheath
    for px in layers:
        img = np.where((px > 0) & ~skin, px, img)
    turns = round(P.roll / 90.0) % 4               # quarter turns keep every pixel
    if turns:
        c = 22                                     # about the middle of the tucked body
        cy, cx = OY - (12 if P.pic[0] == "crouch" else 26), OX
        r = max(c, 34)
        img2 = np.zeros_like(img)
        img2[cy - r:cy + r, cx - r:cx + r] = np.rot90(img[cy - r:cy + r, cx - r:cx + r], -turns)
        img = img2 if P.pic[0] != "crouch" else np.roll(img2, -10, 0)
    for f in P.fx:
        img = f(img, P, hd, hd)
    return img


def to_rgba(img: np.ndarray, palette=PALETTE) -> np.ndarray:
    pal = np.array([(*c, 255) for c in palette], np.uint8)
    pal[0] = 0
    return pal[img]
