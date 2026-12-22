"""Sorin's poses. Two parts:

BASE   frame number -> Pose for the frame numbers of the base character's animation file, so the
       game code that plays animation N gets Sorin doing the matching action.
MOVES  Sorin's own animations, appended after the base ones (first number = base count, 104).
       Each: name, loop flag, steps of (Pose, duration in 1/60 s, attack box or None).
"""
from __future__ import annotations

import math
from dataclasses import replace

import numpy as np

import rig
from motion import Slash, at, film, hold_at, shoulder
from rig import C4, G1, G2, LIN, OX, OY, WHT, D2, Pose, lerp, vec

BASE: dict[int, Pose] = {}

# ---------------------------------------------------------------- key poses
STAND = Pose(lean=0.0, coat=(-4.0, 0.0))
SIDE = replace(STAND, turn=0.35)
CROUCH = Pose(hip=(-2.0, -7.0), lean=24.0, turn=0.6, footf=(-8.0, 0.0, 10.0), footb=(11.0, 0.0, 0.0),
              handf=(4.0, 10.0), handb=(6.0, 9.0), coat=(-58.0, -30.0), curl=-9.0, coat_len=16.0,
              hair=-20.0, sheath=(-2.0, -1.0, -76.0))
RISE = Pose(hip=(0.0, -23.0), lean=10.0, turn=0.45, footf=(6.0, -9.0, 25.0), footb=(-7.0, -2.0, 50.0),
            handf=(-6.0, 9.0), handb=(8.0, 5.0), coat=(-42.0, -20.0), hair=-35.0)
FALL = Pose(hip=(0.0, -24.0), lean=6.0, turn=0.5, footf=(3.0, -6.0, 30.0), footb=(-4.0, -1.0, 45.0),
            handf=(-9.0, 4.0), handb=(9.0, 2.0), coat=(-105.0, -62.0), curl=-10.0, hair=-125.0, hair_curl=-10.0)
STANCE = Pose(hip=(0.0, -17.5), lean=18.0, turn=0.55, footf=(-10.0, 0.0, 0.0), footb=(11.0, 0.0, 0.0),
              handf=(3.0, 11.0), handb=(-5.0, 11.5), head="down", coat=(-34.0, -10.0), hair=-28.0,
              sheath=(-1.0, -1.0, -78.0))
HURT = Pose(hip=(-2.0, -21.0), lean=-16.0, turn=0.7, footf=(-7.0, 0.0, 0.0), footb=(6.0, 0.0, 0.0),
            handf=(-7.0, 9.0), handb=(9.0, 7.0), head="hurt", coat=(18.0, 42.0), curl=6.0, hair=30.0, hair_curl=8.0)


def seq(frames, keys):
    """Spread key poses [(t, Pose)...] over frame numbers; the cloth ripples along the way."""
    frames = list(frames)
    n = len(frames)
    for i, f in enumerate(frames):
        t = i / (n - 1) if n > 1 else 0.0
        for (t0, a), (t1, b) in zip(keys[:-1], keys[1:]):
            if t <= t1 + 1e-9:
                p = lerp(a, b, (t - t0) / max(1e-6, t1 - t0))
                break
        else:
            p = keys[-1][1]
        BASE[f] = replace(p, wave=p.wave + i * 0.8)


def put(frames, pose, **kw):
    for i, f in enumerate(frames):
        BASE[f] = replace(pose, wave=pose.wave + i * 1.1, **kw)


def every(total, *spans):
    """Picture times: spans (until, step), e.g. every(16, (8, 1), (16, 2))."""
    out, t = [], 0
    for until, step in spans:
        while t < until:
            out.append(t)
            t += step
    return [*out, total]


def strike(p: Pose, hand, **kw) -> Pose:
    """Near arm thrown out to `hand`, chest closing toward the target."""
    return replace(p, **{**dict(handf=tuple(map(float, hand)), turn=0.3, lean=p.lean + 6.0,
                                handb=(-7.0, 9.0), coat=(p.coat[0] - 34.0, p.coat[1] - 22.0),
                                hair=p.hair - 35.0), **kw})


def gait(ph: float) -> Pose:
    """Run cycle; ph 0..1."""
    def foot(q):
        a = 2 * math.pi * q
        x = 11.0 * math.cos(a)
        lift = max(0.0, math.sin(a))
        return (x + 1.0, -9.0 * lift - (1.5 if lift > 0 else 0.0) * lift, 55.0 * lift * (0.4 - 0.6 * math.cos(a)) if lift else 0.0)
    s = math.cos(2 * math.pi * ph)
    bob = 1.6 * abs(math.sin(2 * math.pi * ph + 0.4))
    return Pose(hip=(1.0, -20.5 - bob), lean=15.0, turn=0.3, footf=foot(-ph % 1.0), footb=foot((0.5 - ph) % 1.0),
                handf=(-7.0 * s + 1.0, 9.0 - 1.5 * abs(s)), handb=(7.0 * s + 2.0, 8.5 - 1.5 * abs(s)),
                coat=(-58.0 + 7 * math.sin(4 * math.pi * ph), -34.0 + 5 * math.sin(4 * math.pi * ph + 1)),
                curl=-7.0, hair=-68.0 + 8 * math.sin(4 * math.pi * ph + 2), wave=4 * math.pi * ph,
                sheath=(-4.0, -1.0, -66.0))


# ---------------------------------------------------------------- base set
for i in range(8):                                               # breathing
    s = math.sin(math.pi * i / 7)
    BASE[i] = replace(STAND, hip=(0.0, -22.0 + 0.45 * s), handf=(-0.5 - 0.3 * s, 13.2 - 0.5 * s),
                      coat=(-8.0 - 3.0 * s, -2.0 - 2.0 * s), hair=-12.0 - 5.0 * s, wave=0.25 * i)
put((24, 334, 362, 382), STAND)
put((121, 122, 123, 124, 365), replace(STAND, handb=(-2.5, 1.5), elbowb=1, head="down"))
for i, f in enumerate([*range(8, 22), 22, 23]):
    BASE[f] = gait(i / 16)
seq((25, 393, 394, 395, 396, 397, 398, 399, 400), [(0, STAND), (0.35, replace(SIDE, hip=(1.0, -20.0), lean=10.0, coat=(-22.0, -8.0))),
                                                  (1, gait(5 / 16))])
seq((26, 387, 27, 391, 392, 39), [(0, replace(SIDE, lean=8.0, coat=(-26.0, -12.0))), (1, gait(10 / 16))])

STOP = Pose(hip=(-2.0, -20.0), lean=-9.0, turn=0.5, footf=(-9.0, 0.0, 0.0), footb=(8.0, 0.0, -8.0),
            handf=(-6.0, 11.0), handb=(6.0, 11.0), coat=(-46.0, -24.0), hair=-34.0)
seq(range(28, 33), [(0, STOP), (1, replace(STAND, lean=2.0, footf=(-6.0, 0.0, 0.0), coat=(-18.0, -6.0)))])
SETTLE = replace(STOP, lean=-4.0, coat=(16.0, 34.0), curl=5.0, hair=18.0, hair_curl=5.0)
seq(range(33, 39), [(0, replace(STOP, coat=(-6.0, 10.0))), (0.4, SETTLE), (1, replace(STAND, coat=(-2.0, 5.0)))])
put((107, 108, 335, 336), replace(SETTLE, coat=(30.0, 52.0), handf=(-9.0, 7.0)))

seq((40, 41, 42), [(0, RISE), (1, replace(RISE, coat=(-50.0, -26.0)))])
put((97, 163), RISE)
seq((43, 388, 44, 389, 45, 390, 46, 47, 48), [(0, replace(RISE, lean=6.0)), (0.5, replace(FALL, coat=(-70.0, -38.0), hair=-80.0)), (1, FALL)])
seq((49, 50, 51, 52, 53, 54, 55, 56), [(0, replace(FALL, hip=(0.0, -21.0), footf=(-3.0, 0.0, 5.0), footb=(4.0, 0.0, 5.0))),
                                       (0.15, replace(STAND, hip=(0.0, -19.0), lean=8.0, coat=(-60.0, -28.0), hair=-60.0)),
                                       (0.5, replace(STAND, coat=(-26.0, -8.0), hair=-26.0)), (1, STAND)])
seq(range(57, 72), [(0, replace(CROUCH, hip=(-1.0, -14.0), lean=14.0, coat=(-82.0, -46.0), hair=-70.0)),
                    (0.25, replace(CROUCH, coat=(-84.0, -44.0), hair=-55.0)), (1, CROUCH)])
seq((72, 73, 74), [(0, CROUCH), (0.5, replace(STAND, hip=(-1.0, -14.0), lean=10.0, coat=(-24.0, -8.0))), (1, STAND)])
RISER = Pose(hip=(0.0, -26.0), lean=0.0, turn=0.2, footf=(1.0, -4.0, 60.0), footb=(-1.0, -1.0, 65.0), handf=(-1.0, 13.0),
             handb=(1.0, 13.0), coat=(-10.0, 1.0), curl=1.0, hair=-4.0, hair_curl=0.0, head="up", sheath=(-2.0, -1.0, -20.0))
put((75, 76, 77, 217, 218), RISER)

# weapon swings: raised, thrown forward, recover (hand positions follow the weapon sprites)
ATK = Pose(hip=(1.0, -20.0), lean=4.0, turn=0.5, footf=(-9.0, 0.0, 0.0), footb=(9.0, 0.0, 0.0), coat=(-24.0, -8.0), hair=-20.0)
WIND = replace(ATK, handf=(-5.0, -5.0), elbowf=1, handb=(6.0, 8.0), lean=-2.0, turn=0.7)
OUTS = strike(ATK, (15.0, 0.0))
seq((78, 79), [(0, WIND), (1, replace(WIND, lean=0.0))])
seq((80, 81), [(0, OUTS), (1, replace(OUTS, coat=(-64.0, -36.0)))])
seq((82, 83, 84, 85), [(0, strike(ATK, (9.0, 8.0))), (1, replace(ATK, handf=(1.0, 12.0)))])
seq((86, 87), [(0, replace(ATK, footf=(-6.0, 0.0, 0.0), footb=(6.0, 0.0, 0.0))), (1, STAND)])
CWIND = replace(CROUCH, handf=(-5.0, -5.0), elbowf=1, lean=4.0)
COUT = strike(CROUCH, (15.0, 0.5), coat=(-74.0, -46.0))
put((88, 253), CWIND)
put((89, 90), COUT)
seq((91, 92, 93, 94, 95, 96), [(0, replace(CROUCH, handf=(9.0, 8.0))), (1, CROUCH)])
AWIND = replace(RISE, handf=(-5.0, -5.0), elbowf=1, lean=0.0)
AOUT = strike(RISE, (15.0, 0.0), coat=(-66.0, -42.0))
put((98, 254), AWIND)
put((99, 100), AOUT)
seq((101, 102), [(0, strike(RISE, (8.0, 9.0))), (1, RISE)])
GLIDE = Pose(hip=(-2.0, -21.0), lean=48.0, turn=0.25, footf=(-9.0, -7.0, 60.0), footb=(-15.0, -2.0, 65.0), handf=(-10.0, 5.0),
             handb=(-7.0, 7.0), coat=(-78.0, -58.0), curl=-6.0, hair=-88.0, hair_curl=-2.0, sheath=(-3.0, 0.0, -80.0))
put((103, 104, 105, 106), GLIDE)
SLIDE = Pose(hip=(-1.0, -5.5), lean=-24.0, turn=0.5, footf=(20.0, 0.0, -10.0), footb=(7.0, 0.0, 0.0), handf=(-8.0, 9.0),
             handb=(7.0, 6.0), coat=(-80.0, -62.0), curl=-2.0, coat_len=15.0, hair=-70.0, sheath=(-3.0, 0.0, -84.0))
seq(range(109, 116), [(0, replace(SLIDE, hip=(-2.0, -8.5), lean=-6.0, footf=(13.0, -5.0, -20.0))), (0.4, SLIDE), (1, SLIDE)])
KICK = Pose(hip=(-1.0, -17.0), lean=-28.0, turn=0.45, footf=(13.0, 4.0, 35.0), footb=(3.0, -10.0, 40.0), handf=(-9.0, 6.0),
            handb=(8.0, 5.0), coat=(-140.0, -118.0), curl=-6.0, coat_len=15.0, hair=-140.0, sheath=(-3.0, -1.0, -120.0))
seq((116, 117, 118, 119, 120), [(0, replace(RISE, hip=(0.0, -15.0), footf=(4.0, -3.0, 20.0), footb=(-2.0, -1.0, 30.0), coat=(-88.0, -50.0))), (0.5, KICK), (1, KICK)])
seq((125, 126, 127, 216), [(0, replace(ATK, handf=(0.0, 9.0))), (0.34, OUTS), (0.67, OUTS), (1, strike(ATK, (8.0, 7.0)))])


def heave(ids, stand: Pose, down: Pose):
    """Two-handed overhead blow: gather, lift, crash down, hold, rise."""
    up = replace(stand, handf=(8.0, -11.0), handb=(5.0, -12.0), elbowf=1, elbowb=1, head="up", lean=-6.0, coat=(-36.0, -14.0))
    a, *rest = ids
    BASE[a] = replace(stand, handf=(4.0, 7.0), handb=(1.0, 8.0))
    put(rest[:2], up)
    BASE[rest[2]] = replace(up, lean=14.0, handf=(9.0, -11.0), handb=(5.0, -11.0), head="side")
    seq(rest[3:-2], [(0, down), (0.6, replace(down, coat=(down.coat[0] + 26, down.coat[1] + 14))),
                     (1, replace(down, coat=(down.coat[0] + 40, down.coat[1] + 24)))])
    seq(rest[-2:], [(0, lerp(down, stand, 0.45)), (1, stand)])


SMASH = Pose(hip=(-2.0, -14.5), lean=66.0, turn=0.35, footf=(-10.0, 0.0, 0.0), footb=(7.0, 0.0, 0.0), handf=(9.0, 9.5), handb=(5.0, 10.0),
             head_tilt=-24.0, coat=(-92.0, -62.0), hair=-100.0, sheath=(-3.0, -1.0, -88.0))
heave(range(128, 141), ATK, SMASH)
heave([149, *range(150, 160), 160], replace(CROUCH, hip=(-1.0, -12.0)), replace(SMASH, hip=(-2.0, -9.5), lean=72.0, handf=(10.0, 6.0), handb=(6.0, 6.5)))
heave((141, 142, 143, 144, 145, 146, 147, 148, 224), RISE, replace(SMASH, hip=(-1.0, -20.0), footf=(-9.0, -8.0, 50.0), footb=(2.0, -8.0, 30.0), coat=(-128.0, -96.0)))

put((161, 162), HURT)
# somersault of the second jump: a tucked roll, one turn over seven frames
TUCK = Pose(hip=(0.0, -20.0), lean=34.0, turn=0.35, footf=(7.0, -9.0, 30.0), footb=(3.0, -8.0, 30.0), handf=(8.0, 9.0), handb=(9.0, 8.0),
            head="down", coat=(-88.0, -60.0), curl=16.0, coat_len=15.0, hair=-80.0, hair_curl=12.0, sheath=(-3.0, -1.0, -70.0))
seq((164, 165, 166), [(0, RISE), (1, replace(TUCK, lean=24.0))])
for ids in (range(167, 174), range(174, 180), (209, 210, 211, 212), (213, 214, 215)):
    n = {7: 7, 6: 7, 4: 5, 3: 5}[len(ids)]
    for i, f in enumerate(ids):
        BASE[f] = replace(TUCK, roll=45.0 + 360.0 * i / n, wave=i * 0.9)
seq((180, 181), [(0, replace(TUCK, lean=20.0, coat=(-64.0, -36.0))), (1, replace(RISE, coat=(-60.0, -34.0)))])
put((182, 183), replace(CROUCH, head="hurt", lean=-10.0, handf=(-7.0, 7.0), handb=(9.0, 6.0), coat=(-40.0, 10.0)))
seq((184, 185, 186, 187), [(0, replace(HURT, lean=2.0, head="down", hair=-14.0, hair_curl=-6.0, coat=(-30.0, -4.0), handf=(1.0, 8.0))),
                           (1, replace(HURT, lean=6.0, head="down", hair=-20.0, hair_curl=-6.0, coat=(-22.0, -6.0), handf=(3.0, 8.0), handb=(1.0, 8.0)))])
AIRHURT = Pose(hip=(-1.0, -23.0), lean=-20.0, turn=0.6, footf=(4.0, -6.0, 40.0), footb=(8.0, -2.0, 45.0), handf=(2.0, 12.0), handb=(9.0, 9.0),
               head="hurt", coat=(38.0, 62.0), curl=5.0, hair=62.0, hair_curl=9.0)
put((188, 203, 308), AIRHURT)
FLUNG = Pose(hip=(2.0, -20.0), lean=-72.0, turn=0.6, footf=(20.0, -13.0, -60.0), footb=(16.0, -8.0, -50.0), handf=(-3.0, 12.0), handb=(6.0, 11.0),
             head="hurt", coat=(58.0, 82.0), curl=-6.0, hair=-20.0, hair_curl=-14.0, sheath=(-1.0, 1.0, 40.0))
seq((189, 190, 191, 192, 193), [(0, HURT), (0.25, replace(FLUNG, lean=-52.0)), (0.6, FLUNG), (1, FLUNG)])
# crouching spin
for i, f in enumerate(range(194, 203)):
    t = i / 8
    turn = math.cos(2 * math.pi * t) * 0.6
    side = math.cos(2 * math.pi * t)
    BASE[f] = replace(CROUCH, turn=turn if abs(turn) > 0.15 else 0.15, head="back" if 0.25 < t < 0.75 else "side", handf=(7.0 * side, 8.0), handb=(-6.0 * side, 9.0),
                      coat=(-70.0 * side - 12, 62.0 * (1 - side) * 0.6 - 30), hair=-80.0 * side, wave=i * 1.2)
# head-down plunge out of the roll
for i, f in enumerate(range(204, 209)):
    BASE[f] = Pose(hip=(0.0, -22.0), lean=4.0, turn=0.7, footf=(-6.0 - i, -4.0, 40.0), footb=(7.0 + i, -5.0, 40.0), handf=(-9.0, -4.0), handb=(9.0, -4.0),
                   elbowf=1, coat=(-30.0, 14.0), coat_len=14.0, hair=-150.0, roll=180.0, wave=i * 0.9)
DRILL = Pose(hip=(0.0, -22.0), lean=0.0, turn=0.4, footf=(0.5, 5.0, 75.0), footb=(4.0, -9.0, 50.0), handf=(-9.0, 1.0), handb=(9.0, -1.0), elbowb=1,
             coat=(-168.0, -188.0), curl=0.0, coat_len=22.0, hair=-176.0, hair_curl=0.0, sheath=(-3.0, -1.0, -150.0))
put((219, 221), DRILL)
BASE[220] = replace(KICK, coat=(-152.0, -136.0), coat_len=20.0)
put((222, 223), strike(FALL, (14.0, 1.0), coat=(-76.0, -44.0)))
BASE[225] = replace(HURT, head="down", lean=8.0, coat=(-14.0, 4.0), hair=-6.0)

# thrusts, long arms: wind back, lunge, hold, recover
LUNGE = strike(replace(ATK, hip=(3.0, -17.5), footf=(-11.0, 0.0, 10.0), footb=(12.0, 0.0, 0.0)), (15.0, 1.0), lean=12.0)
BACKW = replace(ATK, handf=(-8.0, 0.0), handb=(9.0, 6.0), lean=-4.0, turn=0.7)
CLUNGE = strike(CROUCH, (15.0, 1.0), lean=22.0, coat=(-80.0, -52.0))
ALUNGE = strike(RISE, (15.0, 1.0), lean=16.0, coat=(-72.0, -46.0))
CBACK = replace(CROUCH, handf=(-6.0, 5.0), handb=(9.0, 6.0))
ABACK = replace(RISE, handf=(-8.0, 0.0), handb=(9.0, 6.0))
put((226, 231), BACKW)
seq((227, 228, 229, 230), [(0, OUTS), (0.34, LUNGE), (1, OUTS)])
put((232, 237), CBACK)
seq((233, 234, 235, 236), [(0, COUT), (0.34, CLUNGE), (1, COUT)])
BASE[237] = COUT
put((238, 243), ABACK)
seq((239, 240, 241, 242), [(0, AOUT), (0.34, ALUNGE), (1, AOUT)])
put((244, 245, 246, 247), WIND)
seq((248, 249, 250, 251, 252), [(0, OUTS), (0.4, LUNGE), (1, OUTS)])

# bare hands: guard up, straight punch
GUARD = replace(ATK, handf=(6.0, 4.0), handb=(8.0, 1.0), turn=0.5)
CGUARD = replace(CROUCH, handf=(5.0, 5.0), handb=(7.0, 4.0))
AGUARD = replace(RISE, handf=(4.0, 5.0), handb=(6.0, 3.0))
put((255, 258, 259, 260), GUARD)
put((256, 257), strike(GUARD, (15.0, 1.0), handb=(4.0, 6.0)))
put((261, 264), CGUARD)
put((262, 263), strike(CGUARD, (15.0, 1.5), handb=(4.0, 6.0)))
BASE[265] = AGUARD
put((266, 267), strike(AGUARD, (15.0, 1.0), handb=(4.0, 6.0)))

# sheathed sword: Sorin's own school. Hand on the hilt, then the draw.
KATA = dict(hilt=False)
IAI_A = replace(STANCE, hip=(0.0, -19.0), footf=(-8.0, 0.0, 0.0), footb=(8.0, 0.0, 0.0), lean=10.0, head="side", **KATA)
IAI_OUT = strike(IAI_A, (15.0, 0.0), lean=10.0, sheath=(-2.0, -1.0, -84.0), handb=(-4.0, 11.0))
put((268, 269, 272, 273), replace(IAI_A, hilt=True))
put((270, 271, 274), IAI_OUT)
ASTANCE = replace(RISE, handf=(3.0, 11.0), handb=(-4.0, 11.0), sheath=(-2.0, -1.0, -76.0), **KATA)
BASE[277] = replace(ASTANCE, hilt=True)
put((275, 276, 278), strike(ASTANCE, (15.0, 0.0), handb=(-4.0, 11.0)))
CSTANCE = replace(CROUCH, handf=(4.0, 9.5), handb=(-3.0, 10.0), sheath=(-1.0, -1.0, -82.0), **KATA)
put((279, 282, 283), replace(CSTANCE, hilt=True))
put((280, 281), strike(CSTANCE, (15.0, 0.5), handb=(-3.0, 10.0)))

# The normal swing (base animations 62 standing, 63 in the air, 64 crouching) plays under a separate sword
# picture (build_sorin_swords.py). Both are drawn from these ticks, so the blade stays in his hand.
SWING_TICKS = 19                                                 # length of the sword picture
SWING = Slash((4.0, -34.0), 50.0, 0.26, 11.0, 20.0, 146.0, 2, [0.35, 0.75, 1.0], [0.0, 0.0, 0.06, 0.12, 0.2, 0.3, 0.42, 0.56, 0.72, 0.86])
BACKSWING = Slash((4.0, -34.0), 50.0, 0.26, 11.0, 160.0, 20.0, 9, [0.35, 0.75, 1.0], [0.0, 0.0, 0.1, 0.3, 0.55, 0.8])
_sw_keys = [(0, IAI_A), (1, replace(IAI_A, lean=14.0, hip=(-1.0, -18.0))), (2, replace(IAI_OUT, handf=(10.0, 7.0))), (4, IAI_OUT, "out"),
            (6, replace(IAI_OUT, handf=(14.0, -2.5)), "out"), (13, replace(IAI_OUT, handf=(14.0, -2.0), coat=(-34.0, -14.0), hair=-30.0)), (17, IAI_A), (35, IAI_A)]


def swing_hand(t: float) -> np.ndarray:
    """The near hand of the standing swing at a tick, where the sword picture puts the grip."""
    p = at(_sw_keys, t)
    d = np.asarray(p.handf)
    n = float(np.hypot(*d))
    return shoulder(p) + d / n * (min(n, 13.55) + 0.8)


def _swing(rest: Pose, cut_pose: Pose, dy: float):
    """The same swing from another stance; dy = how much lower the engine puts the sword picture."""
    keys = [(0, rest), (1, replace(rest, lean=rest.lean + 4.0)), (3, cut_pose, "out"), (13, replace(cut_pose, coat=(cut_pose.coat[0] * 0.6, cut_pose.coat[1] * 0.6))), (17, rest), (35, rest)]

    def fx(t, p):
        if dy or rest is not IAI_A:
            p = hold_at(p, swing_hand(t) + np.array([0.0, dy])) if t < 17 else p
        return replace(p, hilt=t >= SWING_TICKS)
    return film(_sw_keys if rest is IAI_A else keys, every(36, (6, 1), (14, 2), (18, 1), (36, 3)), fx)


# firearm set: the weapon itself is part of the body frames, so Sorin's hand carries a small pistol
def _pistol(tilt=0.0, flash=False):
    def f(img, P, wf, wb):
        L = rig.Layer().reduce()
        u, n = vec(90.0 + tilt), vec(tilt)
        L.line([wf, wf + u * 8.0], D2)
        L.line([wf - n * 1.0, wf + u * 9.0 - n * 1.0], WHT if flash else rig.D1)
        L.line([wf, wf + n * 2.0], G1)
        if flash:
            L.line([wf + u * 10, wf + u * 17], G2)
            L.line([wf + u * 10 - n, wf + u * 14 - n], WHT)
            L.line([wf + u * 10 + n, wf + u * 13 + n], rig.R2)
        return np.where(L.px > 0, L.px, img)
    return f


def gun(ids, base: Pose):
    aim = replace(base, handf=(13.5, 0.5), turn=0.35, handb=(-1.0, 12.0))
    for f, tilt, fl in zip(ids, (0, 0, 28, 14, 0), (False, True, False, False, False)):
        BASE[f] = replace(aim, handf=(13.5, 0.5 - tilt * 0.12), fx=[_pistol(tilt, fl)])


SIDE_AIM = replace(STAND, footf=(-5.0, 0.0, 0.0), footb=(6.0, 0.0, 0.0))
gun(range(284, 289), SIDE_AIM)
seq(range(289, 294), [(0, replace(SIDE_AIM, handf=(6.0, 4.0), elbowf=1)), (1, STAND)])
gun(range(294, 299), CROUCH)
seq(range(299, 303), [(0, replace(CROUCH, handf=(6.0, 4.0), elbowf=1)), (1, CROUCH)])
gun(range(303, 307), RISE)

SIT = Pose(hip=(-1.0, -13.0), lean=-34.0, turn=0.5, footf=(15.0, -2.0, -30.0), footb=(13.0, -4.0, -30.0), handf=(-1.0, 13.0), handb=(7.0, 10.0),
           head="hurt", coat=(30.0, 56.0), curl=-8.0, coat_len=16.0, hair=-10.0, sheath=(-1.0, 1.0, 50.0))
BASE[307] = replace(HURT, lean=-6.0)
seq(range(309, 315), [(0, replace(SIT, hip=(0.0, -16.0))), (1, replace(SIT, head="down"))])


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
seq((328,), [(0, replace(TUCK, lean=40.0, coat=(-110.0, -70.0)))])
for f, wg, y in ((329, 0.5, -24.0), (330, 0.4, -22.0), (331, 0.6, -18.0), (332, 0.8, -10.0), (333, 1.0, -4.0)):
    BASE[f] = Pose(fx=[raven(wg, (2.0, y))])

# casting and signature poses
seq((337, 338), [(0, replace(GLIDE, lean=26.0)), (1, replace(GLIDE, lean=30.0, handf=(8.0, -8.0)))])
BACKCAST = Pose(hip=(1.0, -21.0), lean=8.0, turn=-0.8, footf=(-6.0, 0.0, 0.0), footb=(6.0, 0.0, 0.0), handf=(-3.0, 12.0), handb=(8.0, -11.0), elbowb=1,
                head="back", coat=(-16.0, 12.0), hair=-6.0)
put(range(339, 344), BACKCAST)
SWEEP = strike(ATK, (15.0, -1.0), lean=16.0, coat=(-44.0, -18.0))
seq((344, 345, 346), [(0, BACKW), (0.6, BACKW), (1, replace(SWEEP, blade=90.0, blade_len=24.0, hilt=False))])
seq((347, 348, 349, 350), [(0, SWEEP), (1, replace(SWEEP, coat=(-30.0, -10.0)))])
FOCUS = replace(STAND, handf=(8.0, 5.0), handb=(4.0, 5.0), head="down", coat=(-6.0, 0.0), turn=0.5)
put((351, 352), FOCUS)
OPEN = Pose(hip=(0.0, -21.0), lean=-3.0, turn=0.7, footf=(-7.0, 0.0, 0.0), footb=(7.0, 0.0, 0.0), handf=(-10.0, 5.0), handb=(9.0, 7.0), elbowf=-1,
            coat=(-38.0, -14.0), hair=-34.0)
seq((353, 354, 355, 356, 357), [(0, lerp(FOCUS, OPEN, 0.5)), (0.5, OPEN), (1, replace(OPEN, coat=(-46.0, -20.0), hair=-44.0))])
put((358, 359), STAND)
seq((360, 361), [(0, replace(WIND, head="up", handf=(-9.0, -7.0))), (1, replace(WIND, head="up", handf=(-10.0, -6.0), coat=(-34.0, -14.0)))])
put((363, 364), replace(FOCUS, head="side", handf=(8.0, 3.0), handb=(4.0, 3.0)))
LOW = Pose(hip=(0.0, -15.0), lean=34.0, turn=0.5, footf=(-9.0, 0.0, 0.0), footb=(11.0, 0.0, 0.0), handf=(4.0, 10.0), handb=(1.0, 11.0), head="down",
           coat=(24.0, 60.0), curl=5.0, hair=-30.0)
seq((366, 367, 368), [(0, LOW), (1, replace(LOW, coat=(10.0, 44.0)))])
seq((379, 380, 381), [(0, LOW), (1, replace(LOW, coat=(10.0, 44.0)))])
seq((383, 384, 385, 386), [(0, replace(ATK, coat=(4.0, 16.0))), (1, replace(ATK, coat=(24.0, 50.0), handf=(-6.0, 9.0)))])
seq((369, 370), [(0, replace(ATK, handf=(8.0, -12.0), elbowf=1, lean=8.0, head="up")), (1, replace(ATK, handf=(8.0, -12.0), elbowf=1, lean=6.0))])
DRAWBOW = strike(ATK, (15.0, 0.0), handb=(-4.0, 1.0), lean=2.0, turn=0.6)
put((371, 372, 375, 376), DRAWBOW)
put((373, 374), replace(DRAWBOW, coat=(-36.0, -14.0)))


def _stone(img, P, wf, wb):
    m = np.array([0, 1, 9 + 1, 10, 11, 11, 10, 11, 10, 11, 10, 11, 10, 11, 10, 11], np.uint8)
    return m[img]


COWER = replace(HURT, lean=-8.0, handf=(7.0, 2.0), handb=(6.0, 0.0), head="hurt", fx=[_stone])
BASE[377] = COWER
BASE[378] = replace(COWER, hip=(-1.0, -21.0))
BASE[423] = replace(COWER, hip=(-3.0, -21.0))
BASE[401] = Pose(hip=(0.0, -22.0), lean=0.0, turn=-0.8, handf=(-1.0, 13.2), handb=(1.0, 13.2), head="back", coat=(-9.0, 9.0), curl=0.0, hair=-2.0, hair_curl=0.0)
BASE[424] = CROUCH

# team attack: back to the wind, sword raised to the sky
TEAM = Pose(hip=(-1.0, -20.0), lean=2.0, turn=0.6, footf=(-9.0, 0.0, 0.0), footb=(9.0, 0.0, 0.0), handf=(5.0, 7.0), handb=(1.0, 6.0), head="down",
            coat=(-52.0, -18.0), hair=-48.0)
for i, f in enumerate(range(402, 407)):
    s = math.sin(2 * math.pi * i / 5)
    BASE[f] = replace(TEAM, coat=(-58.0 - 16 * s, -22.0 - 9 * s), wave=2 * math.pi * i / 5)
RAISE = Pose(hip=(-1.0, -18.5), lean=-4.0, turn=0.6, footf=(-11.0, 0.0, 0.0), footb=(11.0, 0.0, 0.0), handf=(9.0, -11.0), elbowf=1, handb=(-6.0, 9.0),
             head="up", coat=(-52.0, -22.0), hair=-52.0, hilt=False, blade=142.0, blade_len=22.0)
seq((407, 408), [(0, replace(TEAM, handf=(3.0, 9.0))), (1, STANCE)])
BASE[409] = replace(RAISE, blade=165.0, handf=(3.0, -12.0))
BASE[410] = replace(RAISE, blade=95.0, handf=(12.0, 0.0), blade_len=20.0)
for i, f in enumerate((411, 412, *range(413, 423))):
    s = math.sin(2 * math.pi * i / 10)
    BASE[f] = replace(RAISE, coat=(-60.0 - 20 * s, -26.0 - 12 * s), hair=-56.0 - 16 * s, wave=2 * math.pi * i / 10)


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
        for lim, col in ((1.0, C4), (0.62, G2), (0.36, WHT)):
            L.big[(lead >= 0) & (d >= 0) & (d <= w * lim)] = col
        return _over(img, L.reduce())
    return f


def streak(x0, x1, y, h=2.0, col=(C4, G2, WHT)):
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
            L.line([q - u, q + u], G2 if k == 1.0 else C4)
        L.line([q - (size * 0.4, 0), q + (size * 0.4, 0)], WHT)
        L.dot(q, WHT)
        return _over(img, L)
    return f


def aura(ph, strength=1.0):
    """Ragged flame rim behind the awakened body."""
    def f(img, P, wf, wb):
        m = img > 0
        out = img.copy()
        for k, col in ((1, G2), (2, C4), (3, C4)):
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
        L.line([q - n, q - n + u * length * 0.85], C4)
        L.line([q, q + u * length], WHT)
        L.line([q - n * 2.0, q + n * 2.0], G2)
        L.line([q - u * 3.5, q], G2)
        return _over(img, L)
    return f


# ---------------------------------------------------------------- Sorin's own animations
def afterimage(pose: Pose, dx: float, dy: float = 0.0, every: int = 2, col=C4):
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


def ripple(p, n, amp=5.0, fx=None):
    """Breathing loop: the cloth moves, the body rises and sinks by less than a pixel."""
    out = []
    for i in range(n):
        s, c = math.sin(2 * math.pi * i / n), math.cos(2 * math.pi * i / n)
        out.append(replace(p, hip=(p.hip[0], p.hip[1] + 0.35 * c), coat=(p.coat[0] - amp * s, p.coat[1] - amp * 0.6 * s), hair=p.hair - amp * 1.4 * s,
                           wave=p.wave + 2 * math.pi * i / n, fx=[*(fx(i) if fx else p.fx)]))
    return out


def loop(p, n, ticks, amp=5.0, fx=None):
    return [(q, ticks, None) for q in ripple(p, n, amp, fx)]


def cut(keys, marks, slash: Slash, live, more=None):
    """A film with a slash: the blade follows the leading edge, the drawn slash is the attack box."""
    rest = {}

    def fx(t, p):
        st = slash.state(t)
        h = shoulder(p) + np.asarray(p.handf) * min(1.0, 14.3 / max(1e-3, float(np.hypot(*p.handf))))
        if t >= slash.start:
            if st and t - slash.start < len(slash.opening):
                rest["aim"] = slash.aim(h, st[0], 27.0)
            d, ln = rest.get("aim", (104.0, 27.0))
            if p.blade is not None:                        # after the cut the blade eases into the keyed finish
                k = min(1.0, max(0.0, (t - slash.start - len(slash.opening)) / 5.0))
                turn = (p.blade - d + 180.0) % 360.0 - 180.0       # the short way round
                p = replace(p, blade=d + turn * k, blade_len=ln + (p.blade_len - ln) * k)
        add = list(more(t, p)) if more else []
        if st:
            a = arc(slash.c, slash.r, slash.a0, st[0], slash.thick, slash.squash, st[1])
            a.slash = True
            add.append(a)
        return replace(p, fx=[*p.fx, *add])
    return film(keys, marks, fx, live)


READY = replace(STANCE, hilt=True)
COIL = replace(READY, hip=(-2.5, -15.5), lean=27.0, handf=(1.0, 11.5), coat=(-20.0, -2.0))
DEEP = replace(READY, hip=(-2.0, -14.0), lean=27.0, footf=(-13.0, 0.0, 12.0), footb=(13.5, 0.0, 0.0), handf=(3.5, 10.0), handb=(-4.0, 10.5), coat=(-44.0, -18.0),
               hair=-40.0, sheath=(-1.0, -1.0, -86.0))
CUT = strike(replace(STANCE, hip=(4.0, -16.0), footf=(-12.0, 0.0, 15.0), footb=(14.0, 0.0, 0.0)), (14.0, -2.0), lean=16.0, head="side", hilt=False,
             blade=104.0, handb=(-4.0, 11.0), sheath=(-1.0, -1.0, -80.0), coat=(-70.0, -44.0), hair=-74.0)
LOWCUT = replace(CUT, handf=(9.0, 9.0), lean=20.0, blade=50.0)
AFTER = replace(CUT, handf=(12.0, -7.0), elbowf=1, blade=128.0, coat=(-40.0, -18.0), hair=-44.0)
HOLD = replace(AFTER, hip=(3.0, -17.0), lean=12.0, coat=(-26.0, -8.0), hair=-26.0)
RETURN = replace(STANCE, hip=(0.0, -20.0), lean=4.0, head="down", hilt=False, handf=(5.0, 9.0), blade=-70.0, blade_len=20.0, footf=(-7.0, 0.0, 0.0),
                 footb=(7.0, 0.0, 0.0), coat=(-24.0, -8.0))
CLICK = replace(RETURN, blade=None, hilt=True, handf=(3.0, 11.0))
HOME = replace(RETURN, blade_len=3.0, handf=(3.0, 10.5))           # blade all but in
PROUD = replace(STAND, handf=(-2.0, 13.0), handb=(-2.5, 10.5), turn=0.6)
GLOW = lambda i: [aura(i * 1.3)]
AIRREADY = replace(ASTANCE, hilt=True, head="down")
AIRCUT = strike(ASTANCE, (14.0, 0.0), blade=100.0, handb=(-4.0, 11.0))
CRREADY = replace(CSTANCE, hilt=True, head="down")
CRCUT = strike(CSTANCE, (14.0, 0.5), blade=92.0, handb=(-3.0, 10.0))
DASH = replace(GLIDE, hip=(2.0, -16.0), lean=52.0, footf=(-4.0, 0.0, 10.0), footb=(-16.0, -1.0, 40.0), handf=(7.0, 9.0), handb=(1.0, 9.0), head="down")
DASHEND = replace(STANCE, hip=(0.0, -14.5), lean=10.0, footf=(-13.0, 0.0, 10.0), footb=(13.0, 0.0, 0.0), hilt=False, blade=-62.0, handf=(-9.0, 7.0),
                  coat=(-76.0, -48.0), hair=-76.0)
KNEEL = replace(CROUCH, hip=(-1.0, -9.5), lean=8.0, head="down", hilt=False, handf=(5.0, 7.0), handb=(1.0, 10.0), blade=-98.0, blade_len=22.0, coat=(-60.0, -30.0),
                coat_len=17.0, hair=-60.0, sheath=(1.0, -5.0, -98.0))
OVER = replace(STANCE, hip=(1.0, -20.0), lean=-8.0, head="up", hilt=False, handf=(4.0, -13.0), handb=(1.0, -12.5), elbowf=1, elbowb=1, blade=196.0, coat=(-22.0, 0.0),
               footf=(-8.0, 0.0, 20.0), footb=(8.0, -2.0, -8.0))
CHOP = replace(CUT, hip=(5.0, -14.0), lean=34.0, handf=(11.0, 8.0), handb=(6.0, 9.5), blade=66.0, coat=(-84.0, -56.0), hair=-90.0)
CALL = replace(STAND, handf=(6.0, -12.0), elbowf=1, handb=(-3.0, 11.0), turn=0.5, lean=-2.0, coat=(-30.0, -12.0), hair=-28.0)
CROSS = replace(STAND, hip=(0.0, -21.0), handf=(8.0, -1.0), elbowf=1, handb=(-3.0, 11.0), head="down", lean=6.0, turn=0.45, coat=(-12.0, -2.0))
POINT = strike(replace(ATK, handb=(-6.0, 10.0)), (15.0, -1.0), lean=2.0, hip=(1.0, -20.5))
AWAKE = replace(STAND, hip=(0.0, -23.0), lean=-2.0, handf=(-6.0, 11.0), handb=(6.0, 11.0), coat=(-36.0, -14.0), hair=-150.0, footf=(-5.0, 0.0, 0.0), footb=(5.0, 0.0, 0.0))
BURST = replace(OPEN, head="up", hip=(0.0, -22.0), lean=-10.0, handf=(-11.0, 3.0), handb=(10.0, 4.0), coat=(-100.0, -60.0), hair=-165.0)
FOLD = replace(FOCUS, hip=(0.0, -17.5), lean=22.0, handf=(6.0, 6.0), handb=(3.0, 6.0), footf=(-8.0, 0.0, 0.0), footb=(8.0, 0.0, 0.0))
SIDEON = replace(READY, hip=(-1.0, -19.0), lean=2.0, turn=0.35, head="side", handf=(2.0, 11.5))
HILT = (3.0, -17.0)


def spark(times, p=HILT):
    """{tick: size} -> glints on the hilt."""
    return lambda t, q: [glint(p, times[t])] if t in times else []


def sheathe(keys, marks, glints, at_=(4.0, -20.0)):
    g = spark(glints, at_)
    return film(keys, marks, lambda t, p: replace(p, fx=[*p.fx, *g(t, p)]))


def spin(t0, t1, a0, a1, r=25.0):
    """The drawn blade turning round the hand, with a faint ring behind it."""
    def f(t, p):
        if not t0 <= t < t1:
            return p
        a = a0 + (a1 - a0) * (t - t0) / (t1 - t0)
        h = shoulder(p) + np.asarray(p.handf)
        back = 100.0 if a1 > a0 else -100.0
        return replace(p, blade=(a + 180) % 360 - 180, blade_len=22.0, fx=[*p.fx, arc((float(h[0]), float(h[1])), r, a - back, a, 2.6, 1.0, 0.15)])
    return f


_dash_a, _dash_b = afterimage(DASH, -13), afterimage(DASH, -25, 0, 2, rig.C3)
MOVES: list[tuple[str, bool, list]] = [
    ("iai_ready", False, film([(0, lerp(STAND, READY, 0.3)), (4, READY)], [0, 1, 2, 3, 5])),
    ("iai_hold", True, loop(READY, 8, 3)),
    ("iai_timed_flash", False, film([(0, READY), (5, DEEP)], [0, 1, 2, 3, 4, 5, 7], lambda t, p: fxp(p, glint(HILT, (3.0, 5.0, 8.0, 7.0, 4.0, 2.5, 0)[t])))),
    ("iai_cut", False, cut([(0, READY), (1, COIL), (2, LOWCUT), (4, CUT, "out"), (7, AFTER, "out"), (15, HOLD)], every(16, (8, 1), (16, 2)),
                           Slash((4.0, -27.0), 54.0, 0.40, 12.0, 14.0, 150.0, 2, [0.35, 0.75, 1.0], [0.0, 0.0, 0.15, 0.4, 0.62, 0.84]), (2, 7))),
    ("iai_return_cut", False, cut([(0, AFTER), (1, replace(AFTER, handf=(8.0, -11.0), lean=6.0)), (3, replace(CUT, handf=(14.0, 1.0)), "out"),
                                   (6, replace(LOWCUT, handf=(7.0, 10.5), lean=24.0, blade=30.0), "out"), (13, replace(LOWCUT, blade=24.0, coat=(-34.0, -12.0), hair=-30.0))],
                                  every(16, (8, 1), (16, 2)),
                                  Slash((4.0, -27.0), 53.0, 0.44, 12.0, 160.0, 18.0, 2, [0.35, 0.75, 1.0], [0.0, 0.0, 0.15, 0.4, 0.62, 0.84]), (2, 7))),
    ("iai_timed_cut", False, cut([(0, DEEP), (1, LOWCUT), (3, replace(CUT, hip=(7.0, -14.0), footf=(-15.0, 0.0, 20.0), footb=(17.0, 0.0, 0.0)), "out"),
                                  (6, replace(AFTER, hip=(6.0, -14.5), footf=(-15.0, 0.0, 20.0), footb=(17.0, 0.0, 0.0), handf=(8.0, -11.0), blade=165.0), "out"),
                                  (20, replace(HOLD, hip=(5.0, -15.5), footf=(-14.0, 0.0, 15.0), footb=(16.0, 0.0, 0.0), handf=(8.0, -11.0), blade=160.0))],
                                 every(21, (9, 1), (21, 2)),
                                 Slash((2.0, -28.0), 65.0, 0.46, 17.0, -70.0, 176.0, 1, [0.45, 0.85, 1.0], [0.0, 0.0, 0.12, 0.3, 0.5, 0.7, 0.88]), (1, 7),
                                 lambda t, p: [afterimage(DEEP, -5), afterimage(DEEP, -11, 0, 2, rig.C3)][:max(0, 3 - t // 2)] if t < 6 else [])),
    ("iai_sheathe", False, sheathe([(0, replace(AFTER, blade=150.0)), (4, replace(RETURN, handf=(9.0, 2.0), blade=60.0, blade_len=26.0, head="side")), (8, RETURN),
                                    (19, HOME), (20, CLICK), (26, CLICK), (33, STAND)], every(33, (10, 1), (20, 2), (23, 1), (33, 2)), {20: 5.0, 21: 3.5, 22: 2.0})),
    ("air_ready", True, loop(AIRREADY, 5, 2)),
    ("air_cut", False, cut([(0, AIRREADY), (1, replace(AIRREADY, lean=20.0)), (2, replace(AIRCUT, handf=(10.0, 7.0))), (4, AIRCUT, "out"), (7, replace(AIRCUT, handf=(12.0, -6.0), blade=130.0), "out"),
                            (12, replace(AIRCUT, handf=(12.0, -6.0), blade=126.0))], every(13, (8, 1), (13, 2)),
                           Slash((2.0, -29.0), 52.0, 0.62, 12.0, 10.0, 158.0, 2, [0.35, 0.75, 1.0], [0.0, 0.0, 0.15, 0.4, 0.62, 0.84]), (2, 7))),
    ("crouch_ready", True, loop(CRREADY, 4, 3, 3.0)),
    ("crouch_cut", False, cut([(0, CRREADY), (1, replace(CRREADY, lean=30.0)), (2, replace(CRCUT, handf=(8.0, 7.0))), (4, CRCUT, "out"), (7, replace(CRCUT, handf=(13.0, -3.0), blade=112.0), "out"),
                               (13, replace(CRCUT, handf=(13.0, -3.0), blade=110.0, coat=(-50.0, -24.0)))], every(14, (8, 1), (14, 2)),
                              Slash((4.0, -15.0), 53.0, 0.30, 11.0, 24.0, 142.0, 2, [0.35, 0.75, 1.0], [0.0, 0.0, 0.15, 0.4, 0.62, 0.84]), (2, 7))),
    ("dash_start", False, film([(0, READY), (2, replace(COIL, hip=(-3.0, -14.0), lean=34.0)), (4, DASH, "out")], [0, 1, 2, 3, 4, 5])),
    ("dash_travel", True, [(fxp(replace(DASH, wave=1.6 * i, coat=(DASH.coat[0] - 5 * (i % 2), DASH.coat[1] - 3 * (i % 2))), _dash_a, _dash_b,
                                streak(-66 + 5 * i, 2, -26 + 3 * i, 1.0 + 0.3 * (i % 2)), streak(-52 - 4 * i, 0, -11 - 2 * i, 1.4 - 0.3 * (i % 2))), 1, None) for i in range(4)]),
    ("dash_end", False, film([(0, DASHEND), (5, replace(DASHEND, hip=(-1.0, -13.0), handf=(-10.0, 5.0), blade=-74.0)), (9, replace(RETURN, hip=(-1.0, -16.0), lean=14.0, blade_len=22.0)),
                              (13, replace(HOME, hip=(0.0, -18.0), lean=9.0)), (14, replace(CLICK, hip=(0.0, -18.0), lean=8.0)), (22, CLICK), (31, STAND)],
                             every(31, (17, 1), (31, 2)),
                             lambda t, p: fxp(p, *([afterimage(DASH, -12 - 3 * t)] if t < 3 else []),
                                              *([arc((0.0, -20.0), 34 + t * 0.5, -150, -40, 7 - t, 0.6, min(0.9, t * 0.16))] if t < 6 else []),
                                              *([glint((4.0, -18.0), (6.5, 5.0, 3.0)[t - 14])] if 14 <= t < 17 else [])))),
    ("far_cut", False, film([(0, READY), (6, replace(SIDEON, lean=-4.0, handf=(1.0, 11.0))), (8, COIL), (9, replace(CUT, handf=(12.0, 5.0), blade=80.0)),
                             (11, replace(CUT, handf=(9.0, -10.0), elbowf=1, blade=156.0), "out"), (15, replace(AFTER, handf=(9.0, -10.0), blade=160.0)),
                             (20, replace(RETURN, lean=10.0)), (25, replace(HOME, lean=8.0)), (26, replace(CLICK, lean=8.0)), (30, CLICK), (34, STAND)],
                            every(34, (6, 2), (15, 1), (25, 2), (28, 1), (34, 2)),
                            lambda t, p: fxp(p, *([glint(HILT, (3.0, 5.0, 6.0)[t - 6])] if 6 <= t < 9 else []),
                                             *([arc((4.0, -28.0), 38, 40, (90, 140, 170, 172, 174, 176)[t - 9], 7, 0.9, (0, 0, 0.1, 0.35, 0.6, 0.8)[t - 9])] if 9 <= t < 15 else []),
                                             *([glint((4.0, -20.0), (4.0, 2.5)[t - 26])] if 26 <= t < 28 else [])))),
    ("call_blades", False, film([(0, STAND), (4, CROSS), (7, replace(CROSS, head="side", lean=2.0)), (10, CALL, "out"), (18, CALL), (23, STAND)], every(23, (12, 1), (23, 2)),
                                lambda t, p: fxp(p, *([glint((5.0, -47.0), (3.0, 6.0, 8.0, 7.0, 5.0, 4.0, 3.0)[(t - 9) // 1])] if 9 <= t < 16 else [])))),
    ("send_blades", False, film([(0, CALL), (3, replace(CALL, handf=(-5.0, -7.0), lean=-7.0)), (6, POINT, "out"), (13, replace(POINT, coat=(-30.0, -10.0), hair=-24.0)), (18, STAND)],
                                every(18, (8, 1), (18, 2)), lambda t, p: fxp(p, *([glint((20.0, -31.0), 7.0 - 1.5 * (t - 5))] if 5 <= t < 9 else [])))),
    ("awaken", False, film([(0, STAND), (6, FOCUS), (14, FOLD), (17, BURST, "out"), (23, BURST), (33, AWAKE)], every(34, (6, 2), (26, 1), (34, 2)),
                           lambda t, p: fxp(p, *([aura(t * 0.8, min(1.4, (t - 4) * 0.12))] if t >= 6 else []),
                                            *([arc((0.0, -24.0), 26 + 4.0 * (t - 16), -179, 179, max(1.2, 6 - 0.6 * (t - 16)))] if 16 <= t < 23 else [])), stiff=0.22, damp=0.34)),
    ("awake_idle", True, loop(AWAKE, 12, 3, 9.0, GLOW)),
    ("awaken_end", False, film([(0, AWAKE), (6, replace(HURT, head="down", lean=12.0, handf=(3.0, 9.0), coat=(-14.0, 4.0), hair=-10.0)), (12, replace(FOLD, lean=14.0)), (19, STAND)],
                               every(19, (6, 1), (19, 2)), lambda t, p: fxp(p, *([aura(1 + t, 1.0 - t * 0.12)] if t < 7 else [])))),
    ("taunt", False, film([(0, STAND), (6, replace(CLICK, handf=(4.0, 9.0), blade=-70.0, blade_len=5.0, hilt=False)), (13, replace(CLICK, handf=(4.0, 9.0), blade=-70.0, blade_len=5.0, hilt=False)),
                           (14, CLICK), (20, replace(CLICK, head="side")), (40, replace(CLICK, head="side")), (48, replace(PROUD, handb=(-2.5, 1.5), elbowb=1, head="down")),
                           (68, replace(PROUD, handb=(-2.5, 1.5), elbowb=1, head="down")), (78, STAND)], every(78, (13, 2), (18, 1), (78, 3)),
                          lambda t, p: fxp(p, *([glint((4.0, -20.0), (5.0, 6.0, 4.0, 2.0)[t - 14])] if 14 <= t < 18 else [])))),
]

KATANA = {62: _swing(IAI_A, IAI_OUT, 0.0), 63: _swing(ASTANCE, strike(ASTANCE, (15.0, 0.0), handb=(-4.0, 11.0)), 0.0),
          64: _swing(CSTANCE, strike(CSTANCE, (15.0, 0.5), handb=(-3.0, 10.0)), 16.0)}
# base animations that come round to their first step, and those shown together with a weapon picture whose
# hand positions belong to its own steps (there only coat and hair move between two steps)
LOOPS = {0, 1, 5, 20, 43, 72, 73, 76, 77, 101, 103}
ARMED = {14, 16, 18, *range(24, 30), 44, 45, 46, *range(48, 60), 65, 66, *range(67, 72), *range(85, 92), 94, 95, 96}

# more of his school, numbered after the effects (130...)
MORE: list[tuple[str, bool, list]] = [
    ("iai_over_cut", False, cut([(0, AFTER), (2, OVER), (3, replace(OVER, lean=4.0)), (5, replace(CHOP, handf=(14.0, 0.0), lean=26.0), "out"), (7, CHOP, "out"),
                                 (17, replace(CHOP, lean=28.0, coat=(-40.0, -16.0), hair=-34.0))], every(18, (9, 1), (18, 2)),
                                Slash((6.0, -28.0), 46.0, 0.94, 13.0, 196.0, 42.0, 3, [0.35, 0.75, 1.0], [0.0, 0.0, 0.15, 0.4, 0.62, 0.84]), (3, 8))),
    ("iai_deep_hold", True, loop(DEEP, 8, 3, 6.0, lambda i: [glint(HILT, (2.0, 3.0, 4.0, 3.0)[i % 4])])),
    ("iai_spin_sheathe", False, film([(0, replace(AFTER, blade=150.0)), (4, replace(PROUD, hilt=False, handf=(9.0, 3.0), blade=100.0, lean=-4.0, head="up")),
                                      (16, replace(PROUD, hilt=False, handf=(9.0, 4.0), blade=100.0, lean=-5.0, head="up")), (20, RETURN), (27, HOME), (28, CLICK), (33, CLICK), (40, STAND)],
                                     every(40, (22, 1), (28, 2), (31, 1), (40, 2)),
                                     lambda t, p: spin(4, 16, 130.0, -590.0)(t, fxp(p, *([glint((4.0, -20.0), (6.0, 4.0, 2.0)[t - 28])] if 28 <= t < 31 else []))))),
    ("far_cut_fall", False, film([(0, READY), (5, replace(OVER, lean=-12.0)), (8, OVER), (9, replace(CUT, handf=(13.0, -4.0), blade=120.0)), (11, replace(CHOP, blade=40.0), "out"),
                                  (16, replace(CHOP, blade=36.0, coat=(-36.0, -14.0))), (21, replace(RETURN, lean=14.0)), (26, replace(HOME, lean=8.0)), (27, CLICK), (30, CLICK), (34, STAND)],
                                 every(34, (6, 2), (15, 1), (27, 2), (29, 1), (34, 2)),
                                 lambda t, p: fxp(p, *([arc((6.0, -28.0), 38, 190, (120, 70, 45, 43, 41, 40)[t - 9], 7, 0.95, (0, 0, 0.1, 0.35, 0.6, 0.8)[t - 9])] if 9 <= t < 15 else [])))),
    ("dash_end_kneel", False, film([(0, DASHEND), (4, replace(KNEEL, blade=-90.0, handf=(-9.0, 6.0), head="side")), (8, KNEEL), (13, replace(KNEEL, blade_len=4.0)),
                                    (14, replace(KNEEL, blade=None, hilt=True)), (21, replace(KNEEL, blade=None, hilt=True, coat=(-40.0, -14.0))), (31, STAND)], every(31, (17, 1), (31, 2)),
                                   lambda t, p: fxp(p, *([afterimage(DASH, -12 - 3 * t)] if t < 3 else []),
                                                    *([arc((0.0, -16.0), 35 + t * 0.5, -160, -40, 7 - t, 0.5, min(0.9, t * 0.16))] if t < 6 else []),
                                                    *([glint((6.0, -15.0), (6.5, 5.0, 3.0)[t - 14])] if 14 <= t < 17 else [])))),
]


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
            L.line([c - u * ln, c + u * ln], C4 if age > 1 else G2)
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
