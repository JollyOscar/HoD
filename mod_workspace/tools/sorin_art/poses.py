"""Sorin's poses. Two parts:

BASE   frame number -> Pose for the frame numbers of the base character's animation file, so the
       game code that plays animation N gets Sorin doing the matching action.
MOVES  Sorin's own animations, appended after the base ones (first number = base count, 104).
       Each: name, loop flag, steps of (Pose, duration in 1/60 s, attack box or None).

A pose names a picture of the art sheet (look.png). Sets: idle 0-7, ready 0-8 (arms uncross, drops into the
stance), run 1-12, jump 1-12 (rise to fall), crouch 1-8, slash 3-8 / air 4-8 / crcut 4-8 (arm out, coat
settles), over 1-8 (lift, chop), hurt 4-12 (hit, thrown, flat), rise 1-8 (arm up, arms wide, burst).
"""
from __future__ import annotations

import math
from dataclasses import replace

import numpy as np

import rig
from motion import Slash, at, film
from rig import C4, D2, G1, G2, GRIP, HOME, WHT, Pose, lerp, vec

BASE: dict[int, Pose] = {}


def P(name, n, **kw) -> Pose:
    return Pose(pic=(name, float(n)), **kw)


# ---------------------------------------------------------------- key poses
STAND = P("idle", 0)
CROUCH = P("crouch", 4)
RISE = P("jump", 3)
FALL = P("jump", 10)
STANCE = P("ready", 8)
HURT = P("hurt", 4)
CUTTING = {"ready": ("slash", 4.0), "idle": ("slash", 4.0), "crouch": ("crcut", 5.0), "jump": ("air", 5.0)}


def seq(frames, keys):
    """Spread key poses [(t, Pose)...] over frame numbers."""
    frames = list(frames)
    n = len(frames)
    for i, f in enumerate(frames):
        BASE[f] = at([(t * max(1, n - 1), p, "line") for t, p in keys], i)


def play(frames, name, a, b, **kw):
    """Pictures a..b of one set over frame numbers."""
    seq(frames, [(0, P(name, a, **kw)), (1, P(name, b, **kw))])


def put(frames, pose, **kw):
    for f in frames:
        BASE[f] = replace(pose, **kw)


def every(total, *spans):
    """Picture times: spans (until, step), e.g. every(16, (8, 1), (16, 2))."""
    out, t = [], 0
    for until, step in spans:
        while t < until:
            out.append(t)
            t += step
    return [*out, total]


def strike(p: Pose, **kw) -> Pose:
    """The sword arm thrown out from a stance."""
    return replace(p, **{"pic": CUTTING[p.pic[0]], **kw})


# ---------------------------------------------------------------- base set
play(range(8), "idle", 0, 7)
put((24, 334, 362, 382, 121, 122, 123, 124, 365), STAND)
play([*range(8, 22), 22, 23], "run", 1, 12)
seq((25, 393, 394, 395, 396, 397, 398, 399, 400), [(0, P("ready", 2)), (0.4, P("ready", 4)), (0.45, P("run", 1)), (1, P("run", 5))])
play((26, 387, 27, 391, 392, 39), "run", 3, 8)
play(range(28, 33), "ready", 5, 3)                               # skid to a stop
play(range(33, 39), "ready", 3, 0)
put((107, 108, 335, 336), P("ready", 3))

play((40, 41, 42), "jump", 2, 4)
put((97, 163), RISE)
play((43, 388, 44, 389, 45, 390, 46, 47, 48), "jump", 4, 11)
seq((49, 50, 51, 52, 53, 54, 55, 56), [(0, P("crouch", 1)), (0.2, P("crouch", 1)), (0.3, P("ready", 4)), (1, P("ready", 0))])
play(range(57, 72), "crouch", 1, 8)
seq((72, 73, 74), [(0, P("crouch", 1)), (0.5, P("ready", 3)), (1, P("ready", 1))])
put((75, 76, 77, 217, 218), P("jump", 2))

# weapon swings: ready, arm out, recover
put((78, 79), STANCE)
play((80, 81), "slash", 3, 5)
play((82, 83, 84, 85), "slash", 6, 8)
play((86, 87), "ready", 4, 2)
put((88, 253), CROUCH)
play((89, 90), "crcut", 4, 5)
seq((91, 92, 93, 94, 95, 96), [(0, P("crcut", 6)), (0.4, P("crcut", 8)), (0.5, CROUCH), (1, CROUCH)])
put((98, 254), P("air", 2))
play((99, 100), "air", 4, 5)
seq((101, 102), [(0, P("air", 7)), (1, P("jump", 5))])
play((103, 104, 105, 106), "run", 4, 5)                          # glide
play(range(109, 116), "m22", 0, 6)                               # slide, feet first
play((116, 117, 118, 119, 120), "m23", 0, 4)                     # the same slide down a slope
play((125, 126, 127, 216), "slash", 3, 6)


def heave(ids, first: Pose, back: Pose):
    """Two-handed overhead blow: lift, crash down, hold, rise."""
    a, *rest = ids
    BASE[a] = first
    play(rest[:3], "over", 1, 3)
    play(rest[3:-2], "over", 4, 8)
    put(rest[-2:], back)


heave(range(128, 141), STANCE, STANCE)
heave(range(149, 161), CROUCH, P("crouch", 1))
heave((141, 142, 143, 144, 145, 146, 147, 148, 224), RISE, RISE)

play((162, 161), "m30", 0, 5)
# somersault of the second jump: one full turn
TUCK = P("m10", 0)
play(range(164, 180), "m10", 0, 11)
put((180, 181), P("jump", 5))
play((182, 183), "m31", 0, 4)
put((184,), P("m32", 1))                                         # hit from behind, thrown over
put((185,), P("m32", 0))
play((186, 187), "m32", 2, 6)
put((188, 203, 308), P("hurt", 5))
play((189, 190, 191, 192, 193), "hurt", 5, 8)
for i, f in enumerate(range(194, 203)):                          # crouching spin
    BASE[f] = P("crcut", 4 + i % 5)
put(range(204, 209), P("m10", 4))                                # head down for a moment in the roll
play(range(209, 216), "m10", 1, 10)
play((219, 221), "m40", 0, 1)                                    # dive kick straight down
BASE[220] = P("m39", 0)                                          # and down ahead
put((222, 223), P("air", 5))
BASE[225] = P("ready", 4)

# thrusts, long arms: wind back, lunge, hold, recover
put((226, 231), STANCE)
play((227, 228, 229, 230), "slash", 3, 7)
put((232, 237), CROUCH)
play((233, 234, 235, 236), "crcut", 4, 8)
put((238, 243), P("air", 2))
play((239, 240, 241, 242), "air", 4, 8)
put((244, 245, 246, 247), STANCE)
play((248, 249, 250, 251, 252), "slash", 3, 8)

# bare hands
put((255, 258, 259, 260), STANCE)
put((256, 257), P("slash", 4))
put((261, 264), CROUCH)
put((262, 263), P("crcut", 5))
BASE[265] = P("air", 2)
put((266, 267), P("air", 5))

# sheathed sword: Sorin's own school. Hand on the hilt, then the draw.
IAI_A = replace(STANCE, hilt=False)
IAI_OUT = P("slash", 4, hilt=False)
put((268, 269, 272, 273), STANCE)
put((270, 271, 274), IAI_OUT)
ASTANCE = P("air", 2, hilt=False)
BASE[277] = P("air", 2)
put((275, 276, 278), P("air", 5, hilt=False))
CSTANCE = P("crouch", 6, hilt=False)
put((279, 282, 283), P("crouch", 6))
put((280, 281), P("crcut", 5, hilt=False))

# The normal swing (base animations 62 standing, 63 in the air, 64 crouching) plays under a separate sword
# picture (build_sorin_swords.py). Both are drawn from these ticks, so the blade stays in his hand.
SWING_TICKS = 19                                                 # length of the sword picture
SWING = Slash((4.0, -34.0), 50.0, 0.26, 11.0, 20.0, 146.0, 2, 8)
BACKSWING = Slash((4.0, -34.0), 50.0, 0.26, 11.0, 160.0, 20.0, 9, 6)
SHEATHED = 14                                                    # tick at which he is back in the stance, sword going home


def coat(t: float, start: int = 2) -> float:
    """Picture of a cut at a tick: the coat streams back during the cut, drops hard when the arm stops."""
    return float(np.interp(t - start, [0, 2, 3, 5, 6], [3, 3, 5, 7, 8]))


def swing_hand(t: float) -> np.ndarray:
    """The near hand of the standing swing at a tick, where the sword picture puts the grip."""
    return np.array((1.0, -26.0) if t < 2 or t >= SHEATHED else (25.5, -35.5))


# firearm set: the weapon itself is part of the body frames, so Sorin's hand carries a small pistol
def _pistol(tilt=0.0, flash=False):
    def f(img, P, wf, wb):
        L = rig.Layer().reduce()
        u, n = vec(90.0 + tilt), vec(tilt)
        L.line([wf, wf + u * 8.0], D2)
        L.line([wf - n * 1.0, wf + u * 9.0 - n * 1.0], WHT if flash else rig.D1)
        L.line([wf, wf + n * 2.0], G1)
        if flash:
            L.line([wf + u * 10, wf + u * 17], C4)
            L.line([wf + u * 10 - n, wf + u * 14 - n], WHT)
            L.line([wf + u * 10 + n, wf + u * 13 + n], rig.R2)
        return np.where(L.px > 0, L.px, img)
    return f


def gun(ids, name: str, n: float):
    for f, tilt, fl in zip(ids, (0, 0, 28, 14, 0), (False, True, False, False, False)):
        BASE[f] = P(name, n, fx=[_pistol(tilt, fl)])


gun(range(284, 289), "slash", 7)
play(range(289, 294), "ready", 4, 0)
gun(range(294, 299), "crcut", 8)
put(range(299, 303), CROUCH)
gun(range(303, 307), "air", 6)

BASE[307] = HURT
play(range(309, 315), "hurt", 9, 12)


# ---------------------------------------------------------------- raven form (flight animations)
def raven(wing: float, body=(0.0, 0.0), dive: float = 0.0):
    """An original raven, near-black green with a gold leg ring; wing 1 = up, -1 = down."""
    def f(img, P, wf, wb):
        o = np.array([body[0], body[1] + 1.0])
        t = vec(90.0 + dive)
        layers = []
        for far in (True, False):
            L = rig.Layer()
            root = o + np.array([0.5 if far else -1.0, -2.5])
            spread = 13.0 + 3.0 * abs(wing)
            tip = root + np.array([-7.0 - 2.0 * abs(wing) + (5.0 if far else 0.0), -wing * 19.0 - 1.0])
            el = root + np.array([-1.0, -wing * spread * 0.55 - 1.5])
            trail = [tip + (root + np.array([-8.0, 1.0]) - tip) * k + np.array([-2.2 * (i % 2), 1.2 * (i % 2)]) for i, k in enumerate((0.2, 0.4, 0.6, 0.8, 1.0))]
            L.poly([root + np.array([2.0, 0]), el, tip, *trail], lambda x, y: np.sin((x - y) * 1.1) - (0.9 if far else 0.1), (rig.C1, rig.C2, rig.C3))
            layers.append(L.reduce().px)
        B = rig.Layer()
        B.capsule(o - t * 4.0, o + t * 3.0, 2.6, 2.9, (rig.C1, rig.C2, rig.C3))
        B.capsule(o - t * 9.0, o - t * 4.0, 1.7, 2.0, (rig.C1, rig.C2))
        B.capsule(o + t * 5.6 + np.array([0, -1.6]), o + t * 5.8 + np.array([0, -1.6]), 2.3, 2.2, (rig.C1, rig.C2, rig.C3))
        B.reduce()
        h = o + t * 7.8 + np.array([0, -1.6])
        B.line([h, h + t * 2.8 + np.array([0, 0.8])], G1)
        B.dot(o + t * 6.4 + np.array([0, -2.2]), WHT)
        B.line([o + np.array([-1.0, 2.6]), o + np.array([-3.0, 4.6])], G2)
        img = np.zeros_like(img)
        for px in (layers[0], B.px, layers[1]):
            img = np.where(px > 0, px, img)
        m = img > 0
        n = np.zeros_like(m)
        n[1:] |= m[:-1]
        n[:-1] |= m[1:]
        n[:, 1:] |= m[:, :-1]
        n[:, :-1] |= m[:, 1:]
        img[n & ~m] = rig.OUT
        return img
    f.blend = lambda g, t: raven(wing + (g.args[0] - wing) * t, tuple(a + (b - a) * t for a, b in zip(body, g.args[1])), dive)
    f.args = (wing, body)
    return f


_flap = [1.0, 0.95, 0.6, 0.15, -0.35, -0.75, -0.9, -0.9, -0.7, -0.3, 0.2, 0.8, 1.0]
for f, wg in zip(range(315, 328), _flap):
    BASE[f] = Pose(fx=[raven(wg)])
put((328,), TUCK)
for f, wg, y in ((329, 0.5, -24.0), (330, 0.4, -22.0), (331, 0.6, -18.0), (332, 0.8, -10.0), (333, 1.0, -4.0)):
    BASE[f] = Pose(fx=[raven(wg, (2.0, y))])

# casting and signature poses
put((337, 338), P("run", 5))
put(range(339, 344), P("rise", 2))
seq((344, 345, 346), [(0, STANCE), (0.6, STANCE), (1, P("slash", 3, blade=94.0, blade_len=20.0, hilt=False))])
play((347, 348, 349, 350), "slash", 4, 8)
FOCUS = P("ready", 2)
put((351, 352, 363, 364), FOCUS)
play((353, 354, 355, 356, 357), "rise", 4, 5)
put((358, 359), STAND)
put((360, 361), P("rise", 2))
play((366, 367, 368), "crouch", 1, 2)
play((379, 380, 381), "crouch", 1, 2)
play((383, 384, 385, 386), "ready", 4, 3)
put((369, 370), P("rise", 3))
put(range(371, 377), P("slash", 6))


def _stone(img, P, wf, wb):
    m = np.array([0, 1, 10, 10, 11, 5, 10, 5, 11, 5, 10, 11, 11, 5, 10, 11], np.uint8)
    return m[img]


put((377, 378, 423), P("m30", 1, fx=[_stone]))
BASE[401] = P("jump", 1)
BASE[424] = P("bust", 0)                         # no animation: head and shoulders beside a teammate's HP bar in a chapter (+24 of the character record)

# team attack: hand on the hilt, then the sword raised to the sky
put(range(402, 409), STANCE)
RAISE = P("rise", 2, hilt=False, blade=176.0, blade_len=24.0)
put((409, 411, 412, *range(413, 423)), RAISE)
BASE[410] = P("slash", 4, hilt=False, blade=94.0, blade_len=20.0)


# ---------------------------------------------------------------- effects drawn with the body
def _over(img, L):
    return np.where(L.px > 0, L.px, img)


def arc(c, r, a0, a1, thick=5.0, squash=1.0, fade=0.0):
    """Slash crescent about c from angle a0 to a1 (vec degrees); fade 0 = fresh, 1 = gone."""
    def f(img, P, wf, wb):
        L = rig.Layer()
        dx, dy = rig.GX - c[0], (rig.GY - c[1]) / squash
        rr = np.hypot(dx, dy)
        an = np.degrees(np.arctan2(dx, dy))
        lo, hi = min(a0, a1), max(a0, a1)
        k = np.mod(an - lo, 360.0) / (hi - lo)
        k = np.where(k <= 1, k, -1.0)
        lead = k if a1 > a0 else np.where(k >= 0, 1 - k, -1.0)
        lead = np.where(lead > fade, lead, -1.0)
        w = thick * np.sqrt(np.clip(lead, 0, 1)) * np.sqrt(np.clip((1.02 - lead) * 9, 0, 1)) * (1 - 0.6 * fade)
        d = r - rr
        for lim, col in ((1.0, D2), (0.62, C4), (0.36, WHT)):
            L.big[(lead >= 0) & (d >= 0) & (d <= w * lim)] = col
        return _over(img, L.reduce())
    return f


def streak(x0, x1, y, h=2.0, col=(D2, C4, WHT)):
    """Horizontal cut line, tapered at both ends."""
    def f(img, P, wf, wb):
        L = rig.Layer()
        t = (rig.GX - x0) / (x1 - x0)
        w = h * np.sqrt(np.clip(4 * t * (1 - t), 0, 1))
        for lim, c in zip((1.0, 0.6, 0.3), col):
            L.big[(t > 0) & (t < 1) & (np.abs(rig.GY - y) < w * lim)] = c
        return _over(img, L.reduce())
    return f


def glint(p, size):
    def f(img, P, wf, wb):
        L = rig.Layer().reduce()
        q = np.asarray(p, float)
        for a, k in ((0, 1.0), (90, 1.0), (45, 0.45), (135, 0.45)):
            u = vec(a) * size * k
            L.line([q - u, q + u], C4 if k == 1.0 else D2)
        L.line([q - (size * 0.4, 0), q + (size * 0.4, 0)], WHT)
        L.dot(q, WHT)
        return _over(img, L)
    return f


def aura(ph, strength=1.0):
    """Ragged flame rim behind the awakened body."""
    def f(img, P, wf, wb):
        m = img > 0
        out = img.copy()
        for k, col in ((1, C4), (2, D2), (3, D2)):
            sh = np.zeros_like(m)
            up = np.roll(m, -k, 0)
            for s in (-k, 0, k):
                sh |= np.roll(up, s, 1)
            yy, xx = np.nonzero(sh & (out == 0))
            keep = np.sin(xx * 0.9 + ph * 2.1 + k) + np.sin(yy * 0.55 + ph * 3.3) > (-0.6 + 0.65 * k) / max(0.2, strength)
            out[yy[keep], xx[keep]] = col
        return out
    return f


def ghost_blade(p, deg, length=15.0):
    """A spectral sword: the shape of Sorin's own blade in light."""
    def f(img, P, wf, wb):
        L = rig.Layer().reduce()
        q = np.asarray(p, float)
        u = vec(deg)
        n = np.array([u[1], -u[0]])
        L.line([q - n, q - n + u * length * 0.85], D2)
        L.line([q, q + u * length], WHT)
        L.line([q - n * 2.0, q + n * 2.0], C4)
        L.line([q - u * 3.5, q], C4)
        return _over(img, L)
    return f


# ---------------------------------------------------------------- Sorin's own animations
def afterimage(pose: Pose, dx: float, dy: float = 0.0, every: int = 2, col=D2):
    """The place he just left: a thinned silhouette behind the body."""
    def f(img, P, wf, wb):
        g = rig.draw(replace(pose, fx=[])) > 0
        g = np.roll(np.roll(g, int(round(dx)), 1), int(round(dy)), 0)
        yy, xx = np.nonzero(g & (img == 0))
        keep = (xx + yy * 2) % (every * 2) < every - 0.5
        out = img.copy()
        out[yy[keep], xx[keep]] = col
        return out
    return f


def fxp(p, *fx, **kw):
    return replace(p, fx=[*fx], **kw)


def loop(p, n, ticks, fx=None, last=None):
    """A held pose; last = number of the set's last picture when the loop plays through several."""
    out = []
    for i in range(n):
        q = replace(p, pic=(p.pic[0], p.pic[1] + (last - p.pic[1]) * i / (n - 1))) if last is not None else p
        out.append((replace(q, fx=[*(fx(i) if fx else p.fx)]), ticks, None))
    return out


def cut(ready: Pose, name: str, marks, slash: Slash, live, home: int, end: Pose, blade=94.0, more=None):
    """A draw: stance, one fast cut with the blade in line with the arm, a short hold, back into the sheath.

    home = tick at which he is back in the stance `end` with the blade sliding in.
    """
    total = marks[-1]

    def fx(t, p):
        if t < slash.start:
            p = ready
        elif t < home:
            p = P(name, max(coat(t, slash.start), 3.0 if name == "slash" else 4.0), hilt=False, blade=blade, blade_len=20.0)
        else:
            p = replace(end, hilt=False, blade=HOME, blade_len=9.0 - 4.0 * (t - home) / max(1, total - home))
        add, st = list(more(t, p)) if more else [], slash.state(t)
        if st:
            a = arc(slash.c, slash.r, st[0], st[1], st[2], slash.squash)
            a.slash = True
            add.append(a)
        return replace(p, fx=[*p.fx, *add])
    return film([(0, ready), (total, end)], marks, fx, live)


READY = STANCE
COIL = P("ready", 7)
DEEP = P("ready", 6)
CUT = P("slash", 4, hilt=False, blade=94.0, blade_len=20.0)
HOLD = P("slash", 8, hilt=False, blade=94.0, blade_len=20.0)      # the cut has stopped, coat down
RETURN = P("ready", 4, hilt=False, blade=HOME, blade_len=9.0)     # back in the stance, blade going in
CLICK = P("ready", 6)
NEARLY = replace(RETURN, pic=("ready", 6.0), blade_len=4.0)       # all but in
PROUD = P("ready", 2)
GLOW = lambda i: [aura(i * 1.3)]
AIRREADY = P("air", 2)
CRREADY = P("crcut", 2)
DASH = P("run", 5)
KNEEL = P("crcut", 2)
OVER = P("over", 2, hilt=False, blade=GRIP)                       # both hands on the grip, blade behind his head
CHOP = P("over", 6, hilt=False, blade=GRIP, blade_len=20.0)
CALL = P("rise", 2)
REST = P("ready", 0)                                           # arms crossed, first picture of the ready set
CROSS = REST
POINT = P("slash", 6)
AWAKE = P("idle", 0)
BURST = P("rise", 7)
FOLD = P("ready", 3)
SIDEON = P("ready", 5)
HILT = (3.0, -24.0)                                             # guard of the sheathed sword in the ready stance


def spark(times, p=HILT):
    """{tick: size} -> glints on the hilt."""
    return lambda t, q: [glint(p, times[t])] if t in times else []


def sheathe(keys, marks, glints, at_=HILT):
    g = spark(glints, at_)
    return film(keys, marks, lambda t, p: replace(p, fx=[*p.fx, *g(t, p)]))


OVERCUT = Slash((6.0, -28.0), 46.0, 0.94, 13.0, 196.0, 70.0, 3, 6, 82.0)
FAR = Slash((4.0, -28.0), 48.0, 0.9, 7.0, 40.0, 172.0, 9, 6)      # the wave that flies off starts from these
FARFALL = Slash((6.0, -28.0), 46.0, 0.95, 7.0, 190.0, 66.0, 9, 6, 82.0)


def _wave(sl: Slash, t):
    st = sl.state(t)
    if not st:
        return []
    a = arc(sl.c, sl.r, st[0], st[1], st[2], sl.squash)
    a.slash = True
    return [a]


_dash_a, _dash_b = afterimage(DASH, -13), afterimage(DASH, -25, 0, 2, rig.C3)
MOVES: list[tuple[str, bool, list]] = [
    ("iai_ready", False, film([(0, lerp(REST, READY, 0.3)), (4, READY)], [0, 1, 2, 3, 5])),
    ("iai_hold", True, loop(READY, 8, 3)),
    ("iai_timed_flash", False, film([(0, READY), (5, DEEP)], [0, 1, 2, 3, 4, 5, 7], lambda t, p: fxp(p, glint(HILT, (3.0, 5.0, 8.0, 7.0, 4.0, 2.5, 0)[t])))),
    ("iai_cut", False, cut(READY, "slash", every(16, (8, 1), (16, 2)), Slash((4.0, -27.0), 50.0, 0.42, 12.0, 14.0, 150.0, 2, 6), (2, 7), 10, RETURN)),
    ("iai_return_cut", False, cut(READY, "slash", every(16, (8, 1), (16, 2)), Slash((4.0, -27.0), 50.0, 0.42, 12.0, 160.0, 18.0, 2, 6), (2, 7), 10, RETURN)),
    ("iai_timed_cut", False, cut(DEEP, "slash", every(21, (9, 1), (21, 2)), Slash((2.0, -28.0), 62.0, 0.46, 17.0, -70.0, 176.0, 1, 7), (1, 7), 11, RETURN,
                                 more=lambda t, p: [afterimage(DEEP, -5), afterimage(DEEP, -11, 0, 2, rig.C3)][:max(0, 3 - t // 2)] if t < 6 else [])),
    ("iai_sheathe", False, sheathe([(0, replace(NEARLY, blade_len=5.0)), (19, replace(NEARLY, blade_len=2.0)), (20, CLICK), (26, CLICK), (33, REST)],
                                   every(33, (10, 1), (20, 2), (23, 1), (33, 2)), {20: 5.0, 21: 3.5, 22: 2.0})),
    ("air_ready", True, loop(AIRREADY, 5, 2)),
    ("air_cut", False, cut(AIRREADY, "air", every(13, (8, 1), (13, 2)), Slash((2.0, -29.0), 50.0, 0.62, 12.0, 10.0, 158.0, 2, 6), (2, 7), 10, AIRREADY)),
    ("crouch_ready", True, loop(CRREADY, 4, 3)),
    ("crouch_cut", False, cut(CRREADY, "crcut", every(14, (8, 1), (14, 2)), Slash((4.0, -15.0), 52.0, 0.30, 11.0, 24.0, 142.0, 2, 6), (2, 7), 10, CRREADY)),
    ("dash_start", False, film([(0, READY), (2, COIL), (4, DASH, "out")], [0, 1, 2, 3, 4, 5])),
    ("dash_travel", True, [(fxp(DASH, _dash_a, _dash_b,
                                streak(-66 + 5 * i, 2, -26 + 3 * i, 1.0 + 0.3 * (i % 2)), streak(-52 - 4 * i, 0, -11 - 2 * i, 1.4 - 0.3 * (i % 2))), 1, None) for i in range(4)]),
    ("dash_end", False, film([(0, P("slash", 5, hilt=False, blade=94.0, blade_len=20.0)), (4, HOLD), (7, HOLD), (8, RETURN), (13, NEARLY), (14, CLICK), (22, CLICK), (31, REST)],
                             every(31, (17, 1), (31, 2)),
                             lambda t, p: fxp(p, *([afterimage(DASH, -12 - 3 * t)] if t < 3 else []),
                                              *([arc((0.0, -20.0), 34 + t * 0.5, -150, -40, 7 - t, 0.6, min(0.9, t * 0.16))] if t < 6 else []),
                                              *([glint(HILT, (6.5, 5.0, 3.0)[t - 14])] if 14 <= t < 17 else [])))),
    ("far_cut", False, film([(0, READY), (6, SIDEON), (8, COIL), (9, replace(CUT, pic=("slash", 3.0))), (11, replace(CUT, pic=("slash", 3.0))), (15, HOLD), (19, HOLD),
                             (20, RETURN), (25, NEARLY), (26, CLICK), (30, CLICK), (34, REST)],
                            every(34, (6, 2), (15, 1), (25, 2), (28, 1), (34, 2)),
                            lambda t, p: fxp(p, *([glint(HILT, (3.0, 5.0, 6.0)[t - 6])] if 6 <= t < 9 else []), *_wave(FAR, t),
                                             *([glint(HILT, (4.0, 2.5)[t - 26])] if 26 <= t < 28 else [])))),
    ("call_blades", False, film([(0, REST), (4, CROSS), (7, CROSS), (10, CALL, "out"), (18, CALL), (23, REST)], every(23, (12, 1), (23, 2)),
                                lambda t, p: fxp(p, *([glint((-2.0, -59.0), (3.0, 6.0, 8.0, 7.0, 5.0, 4.0, 3.0)[(t - 9) // 1])] if 9 <= t < 16 else [])))),
    ("send_blades", False, film([(0, CALL), (3, CALL), (6, POINT, "out"), (13, POINT), (18, REST)],
                                every(18, (8, 1), (18, 2)), lambda t, p: fxp(p, *([glint((33.0, -32.0), 7.0 - 1.5 * (t - 5))] if 5 <= t < 9 else [])))),
    ("awaken", False, film([(0, REST), (6, FOCUS), (14, FOLD), (17, BURST, "out"), (23, BURST), (33, AWAKE)], every(34, (6, 2), (26, 1), (34, 2)),
                           lambda t, p: fxp(p, *([aura(t * 0.8, min(1.4, (t - 4) * 0.12))] if t >= 6 else []),
                                            *([arc((0.0, -24.0), 26 + 4.0 * (t - 16), -179, 179, max(1.2, 6 - 0.6 * (t - 16)))] if 16 <= t < 23 else [])))),
    ("awake_idle", True, loop(AWAKE, 12, 3, GLOW, 7)),
    ("awaken_end", False, film([(0, AWAKE), (6, HURT), (12, FOLD), (19, REST)],
                               every(19, (6, 1), (19, 2)), lambda t, p: fxp(p, *([aura(1 + t, 1.0 - t * 0.12)] if t < 7 else [])))),
    ("taunt", True, film([(0, REST), (6, NEARLY), (13, NEARLY),
                           (14, CLICK), (20, CLICK), (40, CLICK), (48, PROUD),
                           (68, PROUD), (78, REST)], every(78, (13, 2), (18, 1), (78, 3)),
                          lambda t, p: fxp(p, *([glint(HILT, (5.0, 6.0, 4.0, 2.0)[t - 14])] if 14 <= t < 18 else [])))),
]

LOOPS = {0, 1, 5, 20, 43, 72, 73, 76, 77, 101, 103}
ARMED = {14, 16, 18, *range(24, 30), 44, 45, 46, *range(48, 60), 65, 66, *range(67, 72), *range(85, 92), 94, 95, 96}

# more of his school, numbered after the effects (130...)
MORE: list[tuple[str, bool, list]] = [
    ("iai_over_cut", False, film([(0, replace(OVER, pic=("over", 1.0))), (3, replace(OVER, pic=("over", 3.0))), (4, replace(CHOP, pic=("over", 4.0))),
                                  (5, replace(CHOP, pic=("over", 4.0))), (8, replace(CHOP, pic=("over", 8.0))), (11, CHOP), (12, RETURN), (17, NEARLY)],
                                 every(18, (9, 1), (18, 2)), lambda t, p: fxp(p, *_wave(OVERCUT, t)), (3, 8))),
    ("iai_deep_hold", True, loop(DEEP, 8, 3, lambda i: [glint(HILT, (2.0, 3.0, 4.0, 3.0)[i % 4])])),
    ("iai_spin_sheathe", False, film([(0, HOLD), (5, HOLD), (6, replace(RETURN, blade_len=12.0)), (14, replace(RETURN, blade_len=9.0)),
                                      (15, replace(RETURN, pic=("ready", 2.0), blade_len=8.0)), (27, replace(RETURN, pic=("ready", 2.0), blade_len=2.0)),
                                      (28, P("ready", 2)), (34, P("ready", 2)), (40, REST)],
                                     every(40, (22, 1), (28, 2), (31, 1), (40, 2)),
                                     lambda t, p: fxp(p, *([glint((4.0, -31.0), (6.0, 4.0, 2.0)[t - 28])] if 28 <= t < 31 else [])))),
    ("far_cut_fall", False, film([(0, READY), (4, READY), (5, replace(OVER, pic=("over", 1.0))), (8, replace(OVER, pic=("over", 3.0))), (9, replace(CHOP, pic=("over", 4.0))),
                                  (13, replace(CHOP, pic=("over", 8.0))), (19, CHOP), (20, RETURN), (26, NEARLY), (27, CLICK), (30, CLICK), (34, REST)],
                                 every(34, (6, 2), (15, 1), (27, 2), (29, 1), (34, 2)), lambda t, p: fxp(p, *_wave(FARFALL, t)))),
    ("dash_end_kneel", False, film([(0, P("slash", 5, hilt=False, blade=94.0, blade_len=20.0)), (3, HOLD), (4, replace(KNEEL, hilt=False, blade=HOME, blade_len=9.0)),
                                    (13, replace(KNEEL, hilt=False, blade=HOME, blade_len=2.0)), (14, KNEEL), (21, KNEEL), (31, REST)], every(31, (17, 1), (31, 2)),
                                   lambda t, p: fxp(p, *([afterimage(DASH, -12 - 3 * t)] if t < 3 else []),
                                                    *([arc((0.0, -16.0), 35 + t * 0.5, -160, -40, 7 - t, 0.5, min(0.9, t * 0.16))] if t < 6 else []),
                                                    *([glint((2.0, -17.0), (6.5, 5.0, 3.0)[t - 14])] if 14 <= t < 17 else [])))),
]


# off the target after a dive kick: a back flip (the base character has no animation of its own for that)
MORE.append(("dive_bounce", False, []))
# the perfect draw in the air and crouching: ticks and boxes of 112 and 114
MORE += [("iai_perfect_air", False, []), ("iai_perfect_crouch", False, [])]
# his counter: parry, one slash up, one down, made of pictures of 118 and 133. No boxes: the game code places the hits
MORE.append(("counter_cut", False, []))
# 139: the rising cut (Up + B): a low slide in, then the sword swings up from below; over with the last hit (sorin_rise_fx.h draws
# the slash, over the boxes given here; kTip in sorin_rise_core.h = the point of the sword in each picture)
MORE.append(("rising_cut", False, []))
# 140..143: his counter's stance, the sheathed sword held upright before him (on the ground, in the air), and how he lowers it again
# when nothing came. The game code shows the stance exactly as long as it catches a hit. No boxes: it cuts nothing
MORE += [("counter_stand", True, []), ("counter_air", True, []), ("counter_stand_end", False, []), ("counter_air_end", False, [])]
# 144: an upright walk, only shown on the party cards in the lobby; CARD_ANIM in patchers/sorin_gear.py
MORE.append(("card_walk", True, []))
# 145, 146: his taunt: the hand goes to his face and he sighs into it (124 then holds the last picture), and the hand comes down
MORE += [("taunt_up", False, []), ("taunt_down", False, [])]

# awakened: a pale rim around his body, part of what friends see (the flame behind him is drawn by the game code)
RIM = {121: lambda t: [aura(t * 0.8, min(1.4, (t - 4) * 0.12))] if t >= 6 else [],
       122: lambda t: [aura(t / 3 * 1.3)],
       123: lambda t: [aura(1 + t, 1.0 - t * 0.12)] if t < 7 else []}


def finished(number: int) -> list:
    """Steps of one of his moves from the finished pictures; damage boxes stay the tested ones, tick by tick."""
    hits, out, t = rig.TAKES["hits"].get(str(number), {}), [], 0
    for name, i, ticks in rig.TAKES["moves"][str(number)]:
        for k in range(ticks):
            box = hits.get(str(t))
            if out and k and out[-1][2] == box:
                out[-1] = (out[-1][0], out[-1][1] + 1, box)
            else:
                out.append((P(name, i), 1, box))
            t += 1
    out = [(p, n, tuple(b) if b else None) for p, n, b in out]
    if number not in RIM:
        return out
    lit, t = [], 0
    for p, n, b in out:                                          # the outline moves, so a new picture every 2-3 ticks
        while n > 0:
            k = min(n, 3 if number == 122 else 2)
            lit.append((fxp(p, *RIM[number](t)), k, b))
            t, n = t + k, n - k
    return lit


FIRST = 104                                                      # his own animations follow the base ones
MOVES = [(name, loops, finished(FIRST + i)) for i, (name, loops, _) in enumerate(MOVES)]
MORE = [(name, loops, finished(FIRST + len(MOVES) + 5 + i)) for i, (name, loops, _) in enumerate(MORE)]
KATANA = {**{n: finished(n) for n in (62, 63, 64,                # plain swing: standing, in the air, crouching
                                      22, 23,                    # slide, on the flat and down a slope
                                      39, 40, 13, 36,            # dive kick ahead and straight down, hard landing, landing with a low spin
                                      2, 3, 4, 21,               # off into a run, turn round, skid to a stop, backdash
                                      8, 10, 75, 74, 38,         # leap, somersault of the second jump and the moves that start with it
                                      12, 19, 7,                 # landing from high up and from a hop, up from the crouch
                                      30, 31, 32, 33, 35,        # hit: standing, crouching, from behind, in the air, blown away
                                      1, 98, 65,                 # run, landing into a run, standing up after a swing
                                      101, 102, 103)},           # dual crush: stance, draw, sword held to the sky
          34: [(P("m32", i), 4, None) for _ in range(4) for i in (0, 1, 2, 1)],
          9: [(P("jump", i), n, None) for i, n in ((4, 3), (5, 4), (6, 5), (7, 4), (8, 7), (9, 8))]
             + [(P("jump", i), 5, None) for _ in range(7) for i in (10, 11, 10, 9)],   # falling: the coat beats in the wind
          25: [(P("m124", 0), 33, None)]}                       # Up held: the game's taunt, until the code starts 124


# ---------------------------------------------------------------- effects without the body (for moves that place them in the room)
def _blank(img, P, wf, wb):
    return np.zeros_like(img)


def _fxonly(*fx):
    return Pose(fx=[_blank, *fx])


def _storm(i):
    """Distant cut landing: crossing cuts around the target (origin = its centre)."""
    lines = [(-24, 100), (20, 62), (-8, 128), (30, 30), (12, 160), (-30, 84), (4, 48)]

    def f(img, P, wf, wb):
        L = rig.Layer().reduce()
        for k, (o, a) in enumerate(lines[max(0, i - 3):i + 1]):
            u = vec(a)
            n = np.array([u[1], -u[0]])
            age = min(i, 3) - k
            ln = 34 - 4 * age
            c = n * o * 0.45
            L.line([c - u * ln, c + u * ln], D2 if age > 1 else C4)
            if age <= 1:
                L.line([c - u * ln * 0.8 + n * 0.8, c + u * ln * 0.8 + n * 0.8], WHT)
        return _over(img, L)
    return f


RING = (-30, -30, 60, 60)
EFFECTS: list[tuple[str, bool, list]] = [
    ("fx_far_cut", False, [(_fxonly(glint((0.0, 0.0), 6.0)), 3, None)] + [(_fxonly(_storm(i)), 2, RING if i in (1, 3, 5) else None) for i in range(7)]
     + [(_fxonly(arc((0.0, 0.0), 34, -179, 179, 4)), 2, RING), (_fxonly(arc((0.0, 0.0), 40, -179, 179, 2)), 2, None)]),
    ("fx_blade", True, [(_fxonly(ghost_blade((-7.0, 0.0), 90.0)), 4, (-8, -3, 18, 6)), (_fxonly(ghost_blade((-7.0, 0.0), 90.0, 16.5), glint((9.0, 0.0), 2.0)), 4, (-8, -3, 18, 6))]),
    ("fx_blade_up", True, [(_fxonly(ghost_blade((0.0, 7.0), 180.0)), 4, None), (_fxonly(ghost_blade((0.0, 7.0), 180.0, 16.5), glint((0.0, -9.0), 2.0)), 4, None)]),
    ("fx_blade_break", False, [(_fxonly(glint((0.0, 0.0), 8.0)), 2, None), (_fxonly(glint((0.0, 0.0), 5.0)), 2, None), (_fxonly(glint((0.0, 0.0), 2.0)), 2, None)]),
    ("fx_delayed_cut", False, [(_fxonly(streak(-30, 30, 0.0, 1.0)), 2, None), (_fxonly(streak(-40, 40, 0.0, 3.4)), 3, (-32, -12, 64, 24)), (_fxonly(streak(-36, 36, 0.0, 1.2)), 2, None)]),
]
