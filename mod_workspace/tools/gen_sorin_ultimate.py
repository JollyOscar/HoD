#!/usr/bin/env python3
"""Synthesize the sounds of Sorin's ultimate, timed to its picture (sorin_ultimate_core.h):
  sorin_ultimate.wav   fourteen razor strokes that come faster and climb, silence with one thin note in it, then every
                       line opens at once and one last long cut goes through and rings on. Only edges and steel: nothing
                       low, no thud, no slap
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


def edge(seconds, high, low, fall):
    """A razor going past: a thin hiss that starts at once and drops from `high` to `low` Hz. Nothing under it, so no slap."""
    t = g.times(seconds)
    f = low * (high / low) ** np.exp(-t * 5.0 / seconds)
    phase = 2 * np.pi * np.cumsum(f) / SR
    env = np.minimum(1, t / 0.0015) * np.exp(-t * fall) * np.minimum(1, (seconds - t) * 90)
    out = np.zeros((len(t), 2))
    for ch in (0, 1):
        out[:, ch] = g.band(len(t), 30, 1300) * np.cos(phase) + g.band(len(t), 30, 1300) * np.sin(phase)
    return out * env[:, None]


def cut(note, ring):
    """One stroke: the edge, and the note the blade is left with."""
    x = 0.38 * g.shing(g.BASE * note, ring + 0.1, 3.2 / ring, 0.012, 0.0)
    g.add(x, 0.0, edge(0.11, 12500, 4300, 30), 1.0)
    return x * np.minimum(1, (len(x) - np.arange(len(x))) / (0.05 * SR))[:, None]


def tear(seconds, high, low, fall):
    """The space parts along a whole line: the same edge, longer, with a grain in it like silk under a razor."""
    x = edge(seconds, high, low, fall)
    t = g.times(seconds)[:len(x)]
    return x * (0.72 + 0.28 * np.sign(np.sin(2 * np.pi * np.cumsum(170 * np.exp(-t * 2.5)) / SR)))[:, None]


def ultimate(version=1):
    """1: one blade. Quick bright strokes, then a single huge draw of steel that rings on for two seconds.
    2: many blades. Every stroke leaves its own note, they pile up into a chord, and all fourteen go off like a fan."""
    mix, steel = np.zeros((int(LENGTH * SR), 2)), np.zeros((int(LENGTH * SR), 2))
    g.add(steel, 0.05, g.shing(g.BASE * 0.749, 0.5, 6.0, 0.16, 0.55), 0.16)  # the hilt loosens
    scale = (1.0, 1.122, 1.26, 1.498, 1.682)
    for i, at in enumerate(CUTS):
        note = (0.89 * 2 ** (i / 20.0)) if version == 1 else 0.749 * scale[i % 5] * (1.0 if i < 5 else 1.335 if i < 10 else 1.498)
        g.add(steel, at, side(cut(note, 0.22 if version == 1 else 1.1), PAN[i]), (0.46 if version == 1 else 0.34) + 0.010 * i)
    n = int(HUSH * SR)
    if version == 1:  # cut off short; one thin note is left in the silence
        steel[n:] *= np.maximum(0.05, np.exp(-np.arange(len(steel) - n) / SR * 16))[:, None]
        steel[int(BURST * SR):] = 0
        t = g.times(BURST - HUSH)
        g.add(steel, HUSH, g.tone(np.full(len(t), g.BASE * 1.498)) * (t / t[-1]) ** 2 * np.minimum(1, (t[-1] - t) * 200), 0.045)
    else:  # the chord hangs in the air and thins out
        steel[n:] *= np.exp(-np.arange(len(steel) - n) / SR * 4)[:, None]
        steel[int(BURST * SR):] *= 0.3
    if version == 1:
        g.add(mix, BURST, tear(0.30, 14000, 3200, 8), 0.95)
        g.add(steel, BURST, g.shing(g.BASE * 0.749, 1.8, 2.2, 0.05, 0.5), 0.26)
        g.add(steel, BURST + 0.08, g.shing(g.BASE, 1.7, 2.2, 0.05, 0.4), 0.22)
    else:
        for i in range(14):
            g.add(steel, BURST + 0.012 * i, side(cut(0.749 * scale[i % 5] * 2 ** (i // 5 * 0.5), 0.5), PAN[i]), 0.42)
            g.add(mix, BURST + 0.012 * i, side(edge(0.12, 14000 - 350 * i, 4300, 26), PAN[i]), 0.42)
    g.add(mix, LAST, tear(0.55, 15000, 2600, 6), 1.25)  # the long cut, from edge to edge
    g.add(steel, LAST, g.shing(g.BASE * 0.749, 1.67, 1.5, 0.07, 0.5), 0.42)
    g.add(steel, LAST, g.shing(g.BASE * (1.122 if version == 1 else 1.498), 1.67, 1.7, 0.09, 0.3), 0.26)
    mix += g.room(steel, 0.9, 0.24)
    fade = int(0.9 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.5
    return mix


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
