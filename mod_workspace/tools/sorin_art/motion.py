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


def lay_over(steps: list[tuple[int, int]], film, hits, poses: dict[int, Pose]):
    """His own pictures over a base animation: every tick keeps the boxes the base has there.

    A film may be shorter than the animation; the rest then plays as the base has it (mostly the idle stance).
    It may be longer only where the base holds the same boxes from start to end (the dive kick ahead).
    """
    boxes = [f for f, n in steps for _ in range(n)]
    more = sum(n for _, n, _ in film) - len(boxes)
    if more > 0:
        if any(hits(f) != hits(boxes[0]) for f in boxes):
            raise ValueError(f"film lasts {len(boxes) + more} ticks, the base animation {len(boxes)}")
        boxes += boxes[-1:] * more
    out, t = [], 0
    for p, n, _ in film:
        while n:
            k = 1
            while k < n and hits(boxes[t + k]) == hits(boxes[t]):
                k += 1
            out.append((None, p, k, next(b for b in boxes if hits(b) == hits(boxes[t]))))
            t, n = t + k, n - k
    end = 0
    for f, n in steps:
        end += n
        if end > t:
            out.append((f, poses[f], end - t, f))
            t = end
    return out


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
    """One fast cut along a flat ellipse: it snaps open, stands for a moment, then closes towards the blade tip.

    a0 -> a1: angles (rig.vec degrees: 0 down, 90 ahead, 180 up); start: first tick; ticks: how long it shows;
    tip: the angle where the outstretched blade meets it. The blade itself does not turn.
    """
    OPENS, STANDS = 0.5, 3                                       # share open on the first tick, ticks at full size

    def __init__(self, c, r, squash, thick, a0, a1, start, ticks, tip=92.0):
        self.c, self.r, self.squash, self.thick = c, r, squash, thick
        self.a0, self.a1, self.start, self.ticks, self.tip = a0, a1, start, ticks, tip

    def state(self, t):
        """(tail angle, leading angle, thickness) at a tick, or None when nothing is drawn."""
        i = t - self.start
        if not 0 <= i < self.ticks:
            return None
        if i == 0:
            return self.a0, self.a0 + (self.a1 - self.a0) * self.OPENS, self.thick
        k = max(0, i - self.STANDS + 1) / (self.ticks - self.STANDS + 1) * 0.8
        return self.a0 + (self.tip - self.a0) * k, self.a1 + (self.tip - self.a1) * k, self.thick * (1 - 0.55 * k)


def slash_box(mask: np.ndarray, body_x: int = 2) -> tuple[int, int, int, int] | None:
    """Attack box around drawn slash pixels, reaching back to his body so nothing hides inside the cut."""
    ys, xs = np.nonzero(mask)
    if not len(ys):
        return None
    # single stray pixels at the thin ends of the crescent do not count
    y0, y1 = (int(round(v)) for v in np.percentile(ys, (2, 98)))
    x0, x1 = min(int(np.percentile(xs, 2)) - rig.OX, body_x), int(xs.max()) - rig.OX
    return x0, y0 - rig.OY, x1 - x0 + 1, y1 - y0 + 1
