#!/usr/bin/env python3
"""Synthesize the sounds of Sorin's ultimate, timed to its picture (sorin_ultimate_core.h):
  sorin_ultimate.wav   a breath in, fourteen thin airy cuts that come faster and climb, silence with a faint ring of
                       steel in it, then every line opens at once and one last long cut goes through
  sorin_ult_ready.wav  the fifth bright diamond: three small clear notes
The click of the guard itself is his own sheathing sound, which the game starts with the picture.

Original sounds made from sine waves and noise, with the voices of his perfect draw (gen_sorin_perfect.py).
Usage: python gen_sorin_ultimate.py mod_workspace/mod_assets   (needs numpy)
"""
import sys
from pathlib import Path

import numpy as np

import gen_sorin_perfect as g

SR = g.SR
# sorin_ultimate_core.h: kCuts, hush, burst, the last of kBeats
CUTS = [0.32, 0.48, 0.62, 0.74, 0.845, 0.935, 1.01, 1.075, 1.13, 1.175, 1.215, 1.25, 1.285, 1.32]
HUSH, BURST, LAST = 1.36, 1.75, 1.93
LENGTH = 3.6
PAN = (0.5, -0.5, 0.3, -0.7, 0.6, -0.3, 0.7, -0.6, 0.4, -0.7, 0.6, -0.4, 0.7, 0.0)


def side(x, pan):
    return x * np.array((np.sqrt(1 - pan), np.sqrt(1 + pan)))


def cut(note, seconds):
    """One line drawn through the air: a quick breath with a hair of steel in it."""
    x = g.breath(seconds, 900 * note, 5200, 0.006, 5.0 / seconds)
    g.add(x, 0.0, g.shing(g.BASE * note, seconds, 11.0, 0.02, 0.25)[:len(x)], 0.16)
    return x * np.minimum(1, (seconds - g.times(len(x) / SR)[:len(x)]) * 80)[:, None]


def ultimate():
    mix = np.zeros((int(LENGTH * SR), 2))
    t = g.times(CUTS[0])  # the breath in
    inhale = np.stack([g.band(len(t), 250, 1800) for _ in range(2)], axis=1)
    g.add(mix, 0.0, inhale * ((t / t[-1]) ** 2.2)[:, None] * np.minimum(1, (t[-1] - t) * 90)[:, None], 0.16)
    steel = np.zeros_like(mix)
    for i, at in enumerate(CUTS):
        seconds = 0.26 - 0.010 * i
        level = 0.34 + 0.016 * i
        g.add(mix, at, side(cut(2 ** (i / 14.0) * 0.85, seconds), PAN[i]), level)
    # Silence: what is left of the flurry is cut off, one thin note swells under it.
    n = int(HUSH * SR)
    gone = int(0.06 * SR)
    mix[n:n + gone] *= np.linspace(1, 0, gone)[:, None]
    mix[n + gone:] = 0
    t = g.times(BURST - HUSH - 0.03)
    u = t / t[-1]
    for k, f in enumerate((g.BASE * 0.5, g.BASE * 0.749, g.BASE * 1.0015)):
        g.add(mix, HUSH, g.tone(np.full(len(t), f)) * u ** 2.5 * np.minimum(1, (t[-1] - t) * 60), 0.030 / (k + 1))
    # All the lines open: a wide tear made of many small ones, then the long cut and the ring that stays.
    for i in range(14):
        g.add(mix, BURST + 0.006 * i, side(g.psh(g.BASE * (0.62 + 0.055 * i), i % 4 == 0), PAN[i]), 0.17)
    g.add(mix, BURST, g.breath(0.34, 220, 1500, 0.004, 13), 0.30)  # body without a thud
    g.add(mix, LAST, g.breath(0.70, 420, 4200, 0.010, 6.5), 0.52)
    g.add(mix, LAST, g.psh(g.BASE * 0.75, True), 0.50)
    g.add(steel, BURST, g.shing(g.BASE * 0.749, 1.7, 2.4, 0.05, 0.2), 0.10)
    g.add(steel, LAST, g.shing(g.BASE, 1.6, 2.2, 0.10, 0.35), 0.17)
    mix += g.room(steel, 0.7, 0.22)
    fade = int(1.0 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.5
    return np.tanh(1.15 * mix)


def ready():
    mix = np.zeros((int(0.9 * SR), 2))
    for i, note in enumerate((1.0, 1.498, 2.003)):
        t = g.times(0.7 - 0.06 * i)
        x = g.tone(np.full(len(t), g.BASE * 0.5 * note)) + 0.3 * g.tone(np.full(len(t), g.BASE * note))
        g.add(mix, 0.065 * i, x * np.exp(-t * 7) * np.minimum(1, t / 0.003) * np.minimum(1, (t[-1] - t) * 40), 0.3)
    return g.room(mix, 0.4, 0.2)


def main(folder):
    g.rng = np.random.default_rng(31)  # fixed seed, and the call order matters: same files every time
    for name, x in (("sorin_ultimate.wav", ultimate()), ("sorin_ult_ready.wav", ready())):
        g.save(Path(folder) / name, x * 0.85 / np.abs(x).max())


if __name__ == "__main__":
    main(sys.argv[1])
