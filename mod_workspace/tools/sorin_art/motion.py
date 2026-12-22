"""Motion between Sorin's key poses: in-betweens for the base animations, tick-by-tick films for his own.

Nothing here changes how long an animation lasts or when it hurts: a step of the base character is only
divided into shorter steps that keep its boxes. His own cuts get their attack box from the slash that is
drawn in the same frame, so what is seen is what hits.
"""
from __future__ import annotations

import math
from dataclasses import replace

import numpy as np

import rig
from rig import Pose, lerp

CLOTH = ("coat", "curl", "coat_len", "far_coat", "hair", "hair_curl", "wave")


def cloth_only(a: Pose, b: Pose) -> Pose:
    """a's body with b's coat and hair."""
    return replace(a, **{k: getattr(b, k) for k in CLOTH})


def same(a: Pose, b: Pose) -> bool:
    return all(getattr(a, k) == getattr(b, k) for k in Pose.__dataclass_fields__)


def between(a: Pose, b: Pose, t: float, cloth: bool) -> Pose | None:
    """Pose at t between two neighbouring base frames, None when they cannot be blended."""
    if len(a.fx) != len(b.fx):
        return None
    fx = []
    for f, g in zip(a.fx, b.fx):
        if hasattr(f, "blend") and hasattr(g, "blend"):
            fx.append(f.blend(g, t))
        elif f is g:
            fx.append(f)
        else:
            return None
    if abs(a.roll - b.roll) > 100 or (a.head == "back") != (b.head == "back"):
        return None
    p = lerp(a, cloth_only(a, b) if cloth else b, t)
    return replace(p, fx=fx)


def split(steps: list[tuple[int, int]], poses: dict[int, Pose], hits, loop: bool, cloth: bool, limit: int = 230):
    """[(frame, ticks)] -> [(frame or None, pose, ticks, boxes frame)]; the first part of a step is its own frame."""
    out = []
    for i, (f, n) in enumerate(steps):
        a = poses[f]
        q = steps[i + 1][0] if i + 1 < len(steps) else (steps[0][0] if loop else f)
        parts = min(5, n // 2) if n >= 3 else 1
        if n >= 3 and parts < 2:
            parts = 2
        only_cloth = cloth or len(hits(f)) > 1
        new = []
        for j in range(1, parts):
            if q == f:                                     # held pose: the coat and hair stay alive
                p = None if n < 10 else replace(a, wave=a.wave + 0.9 * math.sin(math.pi * j / parts),
                                                hair=a.hair - 3.0 * math.sin(math.pi * j / parts))
            else:
                p = between(a, poses[q], j / parts, only_cloth)
            new.append(p)
        if parts < 2 or any(p is None or same(p, a) for p in new):
            out.append((f, a, n, f))
            continue
        base, extra = divmod(n, parts)
        for j in range(parts):
            ticks = base + (1 if j < extra else 0)
            out.append((f, a, ticks, f) if j == 0 else (None, new[j - 1], ticks, f))
    return out if len(out) <= limit else [(f, poses[f], n, f) for f, n in steps]


# ---------------------------------------------------------------- films: his own animations, sampled tick by tick
def ease(t: float) -> float:
    return t * t * (3 - 2 * t)


def at(keys, t: float) -> Pose:
    """keys = [(tick, pose)] or [(tick, pose, 'out')] (fast start, soft landing)."""
    if t <= keys[0][0]:
        return keys[0][1]
    for k0, k1 in zip(keys[:-1], keys[1:]):
        if t < k1[0]:
            u = (t - k0[0]) / (k1[0] - k0[0])
            return lerp(k0[1], k1[1], 1 - (1 - u) ** 2.4 if len(k1) > 2 else ease(u))
    return keys[-1][1]


def film(keys, marks, fx=None, live=(), loop=False, stiff=0.16, damp=0.42):
    """Sample a key-framed move. marks = ticks where a new picture starts, plus the total length.

    Coat and hair do not follow the keys directly: they hang on springs, so they lag behind a fast move
    and swing past its end. fx(tick, pose) -> pose adds the slash. live = [first, end) ticks that hurt.
    """
    total = marks[-1]
    cur = np.array([*keys[0][1].coat, keys[0][1].hair], float)
    vel = np.zeros(3)
    cloth = {}
    for lap in range(3 if loop else 1):
        for t in range(total):
            p = at(keys, t)
            vel += stiff * (np.array([*p.coat, p.hair]) - cur) - damp * vel
            cur = cur + vel
            cloth[t] = cur.copy()
    steps = []
    for t, end in zip(marks[:-1], marks[1:]):
        c = cloth[t]
        p = replace(at(keys, t), coat=(float(c[0]), float(c[1])), hair=float(c[2]),
                    wave=2 * math.pi * t / total if loop else 0.35 * t)
        if fx:
            p = fx(t, p)
        steps.append((p, end - t, "slash" if live and live[0] <= t < live[1] else None))
    return steps


def shoulder(P: Pose) -> np.ndarray:
    up = -rig.vec(-P.lean)
    return np.array(P.hip, float) + up * 12.0 + np.array([-1.0 - 4.4 * abs(P.turn), 0.4])


def hold_at(P: Pose, target, **kw) -> Pose:
    """Put the near hand on a point of the picture."""
    P = replace(P, **kw)
    d = np.asarray(target, float) - shoulder(P)
    n = max(1e-3, float(np.hypot(*d)))
    return replace(P, handf=tuple(float(v) for v in d * (1 - 0.8 / n)))


class Slash:
    """A cut that opens along a flat ellipse; the blade points at its leading edge.

    a0 -> a1: angles (rig.vec degrees: 0 down, 90 ahead, 180 up); open: leading edge per tick, 0..1;
    fade: how much of the trail is already gone per tick.
    """

    def __init__(self, c, r, squash, thick, a0, a1, start, opening, fade):
        self.c, self.r, self.squash, self.thick = c, r, squash, thick
        self.a0, self.a1, self.start, self.opening, self.fade = a0, a1, start, opening, fade

    def state(self, t):
        """(leading angle, fade) at a tick, or None when nothing is drawn."""
        i = t - self.start
        n = max(len(self.opening), len(self.fade))
        if i < 0 or i >= n:
            return None
        o = self.opening[min(i, len(self.opening) - 1)]
        return self.a0 + (self.a1 - self.a0) * o, self.fade[min(i, len(self.fade) - 1)]

    def edge(self, ang):
        u = rig.vec(ang)
        return np.array([self.c[0] + self.r * u[0], self.c[1] + self.r * self.squash * u[1]])

    def aim(self, hand, ang, length):
        """Blade direction and drawn length from the hand to the leading edge."""
        d = self.edge(ang) - np.asarray(hand, float)
        return math.degrees(math.atan2(d[0], d[1])), float(min(length, max(9.0, np.hypot(*d) - 5.0)))


def slash_box(mask: np.ndarray, body_x: int = 2) -> tuple[int, int, int, int] | None:
    """Attack box around drawn slash pixels, reaching back to his body so nothing hides inside the cut."""
    ys, xs = np.nonzero(mask)
    if not len(ys):
        return None
    # single stray pixels at the thin ends of the crescent do not count
    y0, y1 = (int(round(v)) for v in np.percentile(ys, (2, 98)))
    x0, x1 = min(int(np.percentile(xs, 2)) - rig.OX, body_x), int(xs.max()) - rig.OX
    return x0, y0 - rig.OY, x1 - x0 + 1, y1 - y0 + 1
