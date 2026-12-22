"""Sorin Valcrest: original pixel art drawn from poses. No game art is read or used here.

A Pose is a handful of numbers in sprite pixels (origin = ground point under him, x forward,
y down, so up is negative). Every body part is drawn 4x larger, reduced to one palette index per
pixel, given its own hard edge, and stacked; the head is hand-drawn (HEADS). He faces right.

Palette (15 colours + transparent), see PALETTE.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field, replace

import numpy as np

S = 4                      # supersampling
W, H = 160, 144            # canvas in sprite pixels
OX, OY = 72, 108           # origin (feet) on the canvas

OUT, C1, C2, C3, C4, LIN, WHT, G1, G2, D1, D2, K1, K2, R1, R2 = range(1, 16)
PALETTE = [
    (0, 0, 0),
    (14, 14, 20),                                                # outline
    (16, 38, 36), (26, 62, 52), (44, 94, 74), (92, 146, 112),    # coat
    (112, 38, 52),                                               # wine lining
    (240, 248, 244),                                             # steel / glint
    (156, 116, 58), (242, 220, 152),                             # pale gold
    (42, 38, 52), (88, 84, 104),                                 # charcoal
    (180, 116, 94), (248, 212, 182),                             # skin
    (122, 52, 32), (216, 120, 60),                               # copper hair
]

# hand-drawn heads, neck joint at the marked column/row (see HEAD_PIVOT); '.' = transparent
_KEY = {".": 0, "k": OUT, "1": C1, "2": C2, "3": C3, "4": C4, "l": LIN, "w": WHT, "g": G1, "G": G2,
        "d": D1, "D": D2, "s": K1, "S": K2, "r": R1, "R": R2}
HEADS = {
    "side": """
...rRRRr..
..rRRRRRr.
.rRRrRRRRr
.rRrrRRSrR
.rrrRrSSSr
.rrrrskSk.
.rrrssSSSS
..rrssSSS.
..rrrsSss.
....sss...""",
    "down": """
..........
...rRRRr..
..rRRRRRr.
.rRRRRRRRr
.rRrrRRRrR
.rrrrRrSSr
.rrrrsssk.
..rrrsSSSS
...rrssSs.
....sss...""",
    "up": """
...rRRr...
..rRRRRRr.
.rRRrRRSRr
.rRrrRSSk.
.rrrrsSSSS
.rrrrskSS.
..rrssSSs.
..rrrsSs..
....sss...
....sss...""",
    "hurt": """
...rRRRr..
..rRRRRRr.
.rRRrRRRRr
.rRrrRSSRr
.rrrRSSSS.
.rrrrkkSk.
.rrrssSSSS
..rrssSkS.
..rrrsSss.
....sss...""",
    "back": """
...rRRRr..
..rRRRRRr.
.rRRRRRRRr
.rRRrRRRRr
.rRrrRRrRr
.rrrRRrrrr
.rrrrRrrr.
..rrrrrrr.
..rrrrrr..
...rrrr...""",
}
HEAD_PIVOT = (4.5, 9.5)


def _head(name: str) -> np.ndarray:
    rows = HEADS[name].strip("\n").split("\n")
    return np.array([[_KEY[c] for c in r] for r in rows], np.uint8)


@dataclass
class Pose:
    hip: tuple = (0.0, -21.0)
    lean: float = 2.0                     # torso, degrees, + = forward
    turn: float = 0.55                    # how much chest shows: 0 = pure side, 1 = front, <0 = back
    footf: tuple = (4.0, 0.0, 0.0)        # near leg: ankle x, y (0 = on the ground), toe angle
    footb: tuple = (-3.0, 0.0, 0.0)       # far leg
    handf: tuple = (2.0, 13.0)            # near hand, from the near shoulder
    handb: tuple = (4.0, 12.5)            # far hand, from the far shoulder
    elbowf: int = -1                      # -1 = elbow behind, 1 = in front
    elbowb: int = -1
    head: str = "side"
    head_tilt: float = 0.0
    head_dx: float = 0.0
    coat: tuple = (-10.0, 4.0)            # back / front edge direction, degrees, - = trails behind
    curl: float = -4.0                    # extra bend per segment of the tails
    coat_len: float = 17.0
    far_coat: float = 5.0                 # far panel shows this many degrees beyond the near one
    hair: float = -12.0                   # ponytail direction
    hair_curl: float = -6.0
    wave: float = 0.0                     # phase of cloth ripples
    sheath: tuple | None = (-3.0, -1.0, -62.0)   # grip point from the hip, direction the tip points
    hilt: bool = True                     # sword in the sheath
    blade: float | None = None            # blade direction from the near hand (sword drawn)
    blade_b: float | None = None          # blade in the far hand
    blade_len: float = 27.0
    roll: float = 0.0                     # rotate the whole picture (somersaults), degrees
    fx: list = field(default_factory=list)


def lerp(a: Pose, b: Pose, t: float, **kw) -> Pose:
    """In-between of two poses (names, flags and optional props come from the nearer one)."""
    near = a if t < 0.5 else b
    out = {}
    for k in Pose.__dataclass_fields__:
        va, vb = getattr(a, k), getattr(b, k)
        if isinstance(va, tuple) and isinstance(vb, tuple):
            out[k] = tuple(x + (y - x) * t for x, y in zip(va, vb))
        elif isinstance(va, float) and isinstance(vb, float):
            out[k] = va + (vb - va) * t
        else:
            out[k] = getattr(near, k)
    return replace(Pose(**out), **kw)


def vec(deg: float) -> np.ndarray:
    a = math.radians(deg)
    return np.array([math.sin(a), math.cos(a)])


def ik(a, b, l1: float, l2: float, side: int):
    """Middle joint between a and b; b is pulled in when out of reach."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = b - a
    n = max(1e-3, float(np.hypot(*d)))
    r = min(n, l1 + l2 - 0.05)
    r = max(r, abs(l1 - l2) + 0.05)
    b = a + d / n * r
    c = (l1 * l1 + r * r - l2 * l2) / (2 * l1)
    h = math.sqrt(max(0.0, l1 * l1 - (c * l1 / l1) ** 2)) if False else None
    along = (l1 * l1 - l2 * l2 + r * r) / (2 * r)
    h = math.sqrt(max(0.0, l1 * l1 - along * along))
    u = d / n
    perp = np.array([-u[1], u[0]]) * -side
    return a + u * along + perp * h, b


_yy, _xx = np.mgrid[0:H * S, 0:W * S]
GX = (_xx + 0.5) / S - OX
GY = (_yy + 0.5) / S - OY
LIGHT = np.array([0.55, -0.83])


class Layer:
    """One body part: drawn at 4x, reduced, then finished with single-pixel strokes."""

    def __init__(self):
        self.big = np.zeros((H * S, W * S), np.uint8)
        self.px = None

    def capsule(self, a, b, ra, rb, ramp, bias=0.0):
        a, b = np.asarray(a, float), np.asarray(b, float)
        d = b - a
        L2 = max(1e-6, float(d @ d))
        t = np.clip(((GX - a[0]) * d[0] + (GY - a[1]) * d[1]) / L2, 0, 1)
        dx, dy = GX - (a[0] + t * d[0]), GY - (a[1] + t * d[1])
        r = ra + (rb - ra) * t
        m = dx * dx + dy * dy <= r * r
        shade = (dx * LIGHT[0] + dy * LIGHT[1]) / r + bias
        self._ramp(m, shade, ramp)
        return self

    def _ramp(self, m, shade, ramp):
        n = len(ramp)
        cuts = {1: [], 2: [0.0], 3: [-0.35, 0.4], 4: [-0.55, 0.0, 0.62]}[n]
        lv = np.zeros(shade.shape, np.int8)
        for c in cuts:
            lv += shade > c
        self.big[m] = np.asarray(ramp, np.uint8)[lv][m]

    def poly(self, pts, shade_fn, ramp):
        pts = np.asarray(pts, float)
        m = np.zeros(GX.shape, bool)
        j = len(pts) - 1
        for i in range(len(pts)):
            xi, yi = pts[i]
            xj, yj = pts[j]
            if yi != yj:
                c = ((yi > GY) != (yj > GY)) & (GX < (xj - xi) * (GY - yi) / (yj - yi) + xi)
                m ^= c
            j = i
        sh = shade_fn(GX, GY) if callable(shade_fn) else np.full(GX.shape, float(shade_fn))
        self._ramp(m, sh, ramp)
        return self

    def reduce(self):
        b = self.big.reshape(H, S, W, S).transpose(0, 2, 1, 3).reshape(H, W, S * S)
        cnt = np.stack([(b == k).sum(-1) for k in range(16)], -1)
        solid = cnt[..., 1:].sum(-1) >= S * S * 0.45
        self.px = np.where(solid, cnt[..., 1:].argmax(-1) + 1, 0).astype(np.uint8)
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


COAT = (C1, C2, C3, C4)
CLOTH = (D1, D1, D2)
BOOT = (OUT, D1, D2)


def _chain(p0, ang, curl, n, seg, wave, amp):
    pts = [np.asarray(p0, float)]
    for i in range(n):
        a = ang + curl * i + amp * math.sin(wave + i * 1.5) * (i + 1) / n
        pts.append(pts[-1] + vec(a) * seg)
    return pts


def _leg(hip, foot, far: bool) -> Layer:
    toe = foot[2]
    knee, ank = ik(hip, (foot[0], foot[1] - 2.0), 10.2, 10.0, -1)
    L = Layer()
    b = -0.45 if far else 0.0
    L.capsule(hip, knee, 3.0, 2.3, CLOTH, b)
    mid = knee + (ank - knee) * 0.12
    L.capsule(mid, ank, 2.3, 1.6, BOOT, b + 0.1)
    d = np.array([math.cos(math.radians(toe)), math.sin(math.radians(toe))])
    L.capsule(ank + np.array([0.1, 0.7]), ank + d * 3.6 + np.array([0.0, 0.9]), 1.45, 1.0, BOOT, b)
    L.reduce().edge(OUT if far else D1)
    if not far:                              # gold boot cuff
        n = np.array([(ank - knee)[1], -(ank - knee)[0]])
        n = n / max(1e-3, np.hypot(*n))
        L.line([mid - n * 1.8, mid + n * 1.8], G1, True)
    return L


def _arm(sh, hand, elbow_side, far: bool):
    el, wr = ik(sh, sh + np.asarray(hand, float), 7.0, 6.6, elbow_side)
    L = Layer()
    b = -0.5 if far else 0.12
    L.capsule(sh, el, 2.6, 2.1, COAT, b)
    cuff = el + (wr - el) * 0.72
    L.capsule(el, cuff, 2.1, 2.3, COAT, b)
    L.capsule(cuff + (wr - el) * 0.16, wr + (wr - el) * 0.10, 1.35, 1.3, (K1, K2), b + 0.2)
    L.reduce().edge(C1)
    u = (wr - el) / max(1e-3, np.hypot(*(wr - el)))
    n = np.array([u[1], -u[0]])
    L.line([cuff - n * 1.9, cuff + n * 1.9], G1 if far else G2, True)
    return L, wr + u * 0.8


def _blade(p, deg, length) -> Layer:
    """Sorin's sword: long, nearly straight single edge, crescent guard, short wrapped grip."""
    L = Layer()
    L.reduce()
    u = vec(deg)
    n = np.array([u[1], -u[0]])
    L.line([p - u * 4.0, p + u * 1.0], G1)
    base = p + u * 1.8
    pts = [base + u * (length * t) + n * (1.3 * t * t) for t in np.linspace(0, 1, 9)]
    L.line([q - n * 0.8 for q in pts[:-1]], D2)
    L.line(pts, WHT)
    L.line([base - n * 2.2 - u * 0.8, base, base + n * 2.2 - u * 0.8], G2)
    return L


def _sheath(p, deg, hilt: bool) -> Layer:
    L = Layer()
    L.reduce()
    u = vec(deg)
    n = np.array([u[1], -u[0]])
    end = p + u * 21
    L.line([p - n * 0.5, end - n * 0.5], OUT)
    L.line([p + n * 0.5, end + n * 0.5], LIN)
    L.line([end - n * 0.5 - u * 2, end - n * 0.5], G1)
    L.line([end + n * 0.5 - u * 2, end + n * 0.5], G2)
    L.line([p - n * 0.9, p + n * 0.9], G2)
    if hilt:
        L.line([p - u * 1.5 - n * 2, p - u * 0.6, p - u * 1.5 + n * 2], G2)
        L.line([p - u * 6.5, p - u * 1.8], G1)
        L.dot(p - u * 7.2, G2)
    return L


def _coat_skirt(P: Pose, waist, near: bool) -> Layer:
    ang_b, ang_f = P.coat
    tw = max(0.0, P.turn)
    if not near:
        ang_b, ang_f = ang_b - P.far_coat, ang_f + P.far_coat * 0.8
    seg = P.coat_len / 4
    back0 = waist + np.array([-3.6, -1.0])
    front0 = waist + np.array([1.2 + 1.2 * (1 - tw) if near else 3.2, -1.0])
    B = _chain(back0, ang_b, P.curl, 4, seg * (1.04 if near else 0.98), P.wave, 9.0)
    F = _chain(front0, ang_f, P.curl * 0.7, 4, seg * 0.96, P.wave + 0.9, 7.0)
    mid_u = 0.52
    notch = (B[4] * (1 - mid_u) + F[4] * mid_u) * 0.45 + (B[3] * (1 - mid_u) + F[3] * mid_u) * 0.55
    pts = B + [notch] + F[::-1]
    L = Layer()
    axis = (B[4] + F[4]) / 2 - (back0 + front0) / 2
    axis = axis / max(1e-3, np.hypot(*axis))
    nrm = np.array([axis[1], -axis[0]])
    wid = max(3.0, abs(float((F[3] - B[3]) @ nrm)))
    c0 = (back0 + front0) / 2

    def folds(x, y):
        u = ((x - c0[0]) * nrm[0] + (y - c0[1]) * nrm[1]) / wid
        v = ((x - c0[0]) * axis[0] + (y - c0[1]) * axis[1]) / P.coat_len
        return 0.62 * np.sin(u * 7.5 + P.wave * 0.6 + v * 0.9) + 0.35 * u - 0.28 * v
    if near:
        L.poly(pts, folds, COAT).reduce().edge(C1)
        L.line(F[0:1] + F[1:], G1, True)
        L.line([B[4], notch, F[4]], G2, True)
    else:
        L.poly(pts, folds, (C1, LIN, LIN)).reduce()
        L.line([B[4], notch, F[4]], G1, True)
    return L


def _torso(P: Pose, waist, neck) -> Layer:
    L = Layer()
    u = (neck - waist) / np.hypot(*(neck - waist))
    n = np.array([-u[1], u[0]])                    # points forward for an upright torso
    L.capsule(waist, waist + u * 5.0, 3.5, 3.9, COAT)
    L.capsule(waist + u * 5.0, neck - u * 2.4, 3.9, 4.5, COAT, 0.05)
    L.reduce().edge(C1)
    if P.turn >= 0:                                # open front: dark vest, gold lapel
        w = 1.1 + 2.0 * P.turn
        for k in np.linspace(0.02, 0.93, 26):
            p = waist + (neck - waist) * k
            e = 3.9 if k > 0.3 else 3.4
            L.line([p + n * (e - w), p + n * (e + 1.2)], D1 if int(k * 9) % 3 else D2, True)
            L.dot(p + n * (e - w - 0.6), G2 if k > 0.45 else G1, True)
        L.line([neck - u * 1.2 + n * 1.4, neck - u * 2.6 + n * 2.3], WHT, True)   # cravat
    else:                                          # back seam
        L.line([waist + u * 1, neck - u * 2], C1, True)
        L.line([waist - n * 3 + u * 1.6, waist + n * 3 + u * 1.6], G1, True)
    L.line([waist - n * 3.6 - u * 0.4, waist + n * 3.8 - u * 0.4], R1, True)      # belt
    L.dot(waist + n * 2.0 - u * 0.4, G2, True)
    return L


def _rot_sprite(img: np.ndarray, pivot, at, deg: float) -> np.ndarray:
    out = np.zeros((H, W), np.uint8)
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    yy, xx = np.mgrid[0:H, 0:W]
    dx, dy = xx + 0.5 - OX - at[0], yy + 0.5 - OY - at[1]
    sx = np.floor(dx * ca + dy * sa + pivot[0]).astype(int)
    sy = np.floor(-dx * sa + dy * ca + pivot[1]).astype(int)
    ok = (sx >= 0) & (sy >= 0) & (sx < img.shape[1]) & (sy < img.shape[0])
    out[ok] = img[sy[ok], sx[ok]]
    return out


def _tail(p, P: Pose) -> Layer:
    L = Layer()
    c = _chain(p, P.hair, P.hair_curl, 4, 3.6, P.wave + 0.5, 14.0)
    for i, (a, b) in enumerate(zip(c[:-1], c[1:])):
        L.capsule(a, b, 1.7 - i * 0.28, 1.45 - i * 0.3, (R1, R2), 0.1)
    L.reduce()
    L.dot(p + (c[1] - p) * 0.25, G2)
    return L


def draw(P: Pose, outline: bool = True) -> np.ndarray:
    """Palette-index picture (H x W) of one pose."""
    hip = np.array(P.hip, float)
    up = -vec(-P.lean)                              # torso direction
    waist = hip + up * 2.0
    neck = hip + up * 14.5
    sh_n = neck - up * 2.6 + np.array([-2.0 * max(0.3, abs(P.turn)), 0.4])
    sh_f = neck - up * 2.6 + np.array([2.6 * max(0.3, abs(P.turn)), 0.0])
    hf, hb = hip + np.array([0.9, 0]), hip + np.array([-0.3, 0])
    layers: list[np.ndarray] = []

    armb, wb = _arm(sh_f, P.handb, P.elbowb, True)
    armf, wf = _arm(sh_n, P.handf, P.elbowf, False)
    headp = neck + up * 1.6 + np.array([P.head_dx, 0.0])
    himg = _head(P.head)
    head = _rot_sprite(himg, HEAD_PIVOT, headp, P.head_tilt + P.lean * 0.35)
    a = math.radians(P.head_tilt + P.lean * 0.35)
    off = np.array([-3.4, -4.6])
    tail_p = headp + np.array([off[0] * math.cos(a) - off[1] * math.sin(a),
                               off[0] * math.sin(a) + off[1] * math.cos(a)])

    if P.sheath is not None:
        layers.append(_sheath(hip + np.array(P.sheath[:2]), P.sheath[2], P.hilt).px)
    if P.blade_b is not None:
        layers.append(_blade(wb, P.blade_b, P.blade_len).px)
    layers.append(armb.px)
    layers.append(_coat_skirt(P, waist, False).px)
    layers.append(_leg(hb, P.footb, True).px)
    layers.append(_leg(hf, P.footf, False).px)
    layers.append(_torso(P, waist, neck).px)
    layers.append(_coat_skirt(P, waist, True).px)
    if P.head != "back":
        layers.append(_tail(tail_p, P).px)
    collar = Layer()                               # tall collar behind the jaw
    collar.capsule(neck - up * 0.8 + np.array([-2.0, 0]), neck + up * 2.6 + np.array([-3.0, 0]), 1.9, 1.2, COAT, 0.1)
    collar.reduce().edge(C1)
    collar.line([neck + up * 3.4 + np.array([-2.4, 0]), neck - up * 0.6 + np.array([0.4, 0])], G2, True)
    layers.append(head)
    if P.head == "back":
        layers.append(_tail(headp + np.array([-0.5, -2.5]), P).px)
    layers.append(collar.px)
    if P.blade is not None:
        layers.append(_blade(wf, P.blade, P.blade_len).px)
    layers.append(armf.px)

    img = np.zeros((H, W), np.uint8)
    for px in layers:
        img = np.where(px > 0, px, img)
    if P.roll:
        img = _rot_sprite(img, (OX + P.hip[0], OY + P.hip[1] - 4), (P.hip[0], P.hip[1] - 4), P.roll)
    if outline:
        m = img > 0
        n = np.zeros_like(m)
        n[1:] |= m[:-1]
        n[:-1] |= m[1:]
        n[:, 1:] |= m[:, :-1]
        n[:, :-1] |= m[:, 1:]
        img[n & ~m] = OUT
    for f in P.fx:
        img = f(img, P, wf, wb)
    return img


def to_rgba(img: np.ndarray, palette=PALETTE) -> np.ndarray:
    pal = np.array([(*c, 255) for c in palette], np.uint8)
    pal[0] = 0
    return pal[img]
