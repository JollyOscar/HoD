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

def same(a: Pose, b: Pose) -> bool:
    return all(getattr(a, k) == getattr(b, k) for k in Pose.__dataclass_fields__)


def between(a: Pose, b: Pose, t: float) -> Pose | None:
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
    if abs(a.roll - b.roll) > 100 or a.pic[0] != b.pic[0]:
        return None
    return replace(lerp(a, b, t), fx=fx)


def split(steps: list[tuple[int, int]], poses: dict[int, Pose], hits, loop: bool, armed: bool, limit: int = 230):
    """[(frame, ticks)] -> [(frame or None, pose, ticks, boxes frame)]; the first part of a step is its own frame."""
    out = []
    for i, (f, n) in enumerate(steps):
        a = poses[f]
        q = steps[i + 1][0] if i + 1 < len(steps) else (steps[0][0] if loop else f)
        parts = min(5, n // 2) if n >= 3 else 1
        if n >= 3 and parts < 2:
            parts = 2
        still = armed or len(hits(f)) > 1      # the hand has to stay where the weapon picture is
        new = []
        for j in range(1, parts):
            p = None if q == f or still else between(a, poses[q], j / parts)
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
    """keys = [(tick, pose)], with 'out' as third item for a fast start and soft landing, 'line' for even steps."""
    if t <= keys[0][0]:
        return keys[0][1]
    for k0, k1 in zip(keys[:-1], keys[1:]):
        if t < k1[0]:
            u = (t - k0[0]) / (k1[0] - k0[0])
            how = k1[2] if len(k1) > 2 else "ease"
            return lerp(k0[1], k1[1], 1 - (1 - u) ** 2.4 if how == "out" else u if how == "line" else ease(u))
    return keys[-1][1]


def film(keys, marks, fx=None, live=()):
    """Sample a key-framed move. marks = ticks where a new picture starts, plus the total length.

    fx(tick, pose) -> pose adds the slash. live = [first, end) ticks that hurt.
    """
    steps = []
    for t, end in zip(marks[:-1], marks[1:]):
        p = at(keys, t)
        if fx:
            p = fx(t, p)
        steps.append((p, end - t, "slash" if live and live[0] <= t < live[1] else None))
    return steps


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
        return math.degrees(math.atan2(d[0], d[1])), float(min(length, max(16.0, np.hypot(*d) - 5.0)))


def slash_box(mask: np.ndarray, body_x: int = 2) -> tuple[int, int, int, int] | None:
    """Attack box around drawn slash pixels, reaching back to his body so nothing hides inside the cut."""
    ys, xs = np.nonzero(mask)
    if not len(ys):
        return None
    # single stray pixels at the thin ends of the crescent do not count
    y0, y1 = (int(round(v)) for v in np.percentile(ys, (2, 98)))
    x0, x1 = min(int(np.percentile(xs, 2)) - rig.OX, body_x), int(xs.max()) - rig.OX
    return x0, y0 - rig.OY, x1 - x0 + 1, y1 - y0 + 1
