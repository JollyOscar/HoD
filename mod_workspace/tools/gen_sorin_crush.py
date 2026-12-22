#!/usr/bin/env python3
"""Synthesize the two sounds of Sorin's dual crush, timed to its picture (sorin_crush_core.h):
  sorin_crush_cuts.wav  the air drawn in, eight fast slices, then a held breath while the picture stands still
  sorin_shatter.wav     the screen breaks: a low impact, bursting glass, shards raining down

Original sounds made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_crush.py OUTPUT_FOLDER   (needs numpy)
"""
import sys
import wave
from pathlib import Path

import numpy as np

SR = 44100
# sorin_crush_core.h: kFirstCut + i * kCutStep, kFreeze, kBreak
CUTS = [0.04 + 0.045 * i for i in range(8)]
FREEZE, BREAK = 0.42, 0.62
PAN = (0.55, -0.6, 0.35, -0.45, 0.65, -0.7, 0.4, 0.0)      # the cuts come from both sides
NOTE = (1.0, 1.19, 0.94, 1.26, 1.06, 1.41, 1.19, 0.75)     # no two in a row alike; the last one is the heavy one
rng = np.random.default_rng(12)  # fixed seed, and the call order matters: same files every time


def band(n, lo, hi):
    """Noise between lo and hi Hz."""
    spec = np.fft.rfft(rng.standard_normal(2 * n))
    q = np.fft.rfftfreq(2 * n, 1 / SR)
    x = np.fft.irfft(spec * (q / lo) ** 4 / (1 + (q / lo) ** 4) / (1 + (q / hi) ** 6), 2 * n)[:n]
    return x / np.sqrt(np.mean(x * x))


def times(seconds):
    return np.arange(int(seconds * SR)) / SR


def tone(freq):
    """A sine whose frequency is given per sample."""
    return np.sin(2 * np.pi * np.cumsum(freq) / SR)


def add(mix, at, x, gain=1.0, pan=0.0):
    i = int(at * SR)
    if x.ndim == 1:
        x = np.stack([x * np.sqrt((1 - pan) / 2), x * np.sqrt((1 + pan) / 2)], axis=1)
    n = min(len(x), len(mix) - i)
    mix[i:i + n] += x[:n] * gain


def room(mix, seconds, level, lo=500, hi=7000):
    """A short, wide echo: the sound convolved with fading noise."""
    n = int(seconds * SR)
    fade = np.exp(-np.arange(n) / SR * 6.9 / seconds)
    size = len(mix) + n
    out = mix.copy()
    for side in range(2):
        tail = band(n, lo, hi) * fade
        wet = np.fft.irfft(np.fft.rfft(mix[:, side], size) * np.fft.rfft(tail, size), size)[:len(mix)]
        out[:, side] += level * wet / np.sqrt(np.sum(tail * tail))
    return out


def slice_(note, heavy):
    """One cut: a hard edge, air torn from high to low, and the blade singing for a moment."""
    t = times(0.34 if heavy else 0.17)
    n = len(t)
    fall = np.exp(-t * (13 if heavy else 52))
    high, low = np.exp(-t * 60), 1 - np.exp(-t * 60)
    air = 1.3 * band(n, 5200 * note, 13000) * high + 0.55 * band(n, 1500 * note, 5200 * note) * low
    x = 0.42 * air * fall * np.minimum(1, t / 0.003)
    edge = band(n, 3000, 15000) * np.exp(-t * 330)
    x += 1.1 * edge
    for i, ratio in enumerate((1.0, 1.51, 2.13, 2.87, 3.71)):
        f = 2350 * note * ratio
        if f < 15000:
            x += 0.22 / (1 + 0.5 * i) * tone(f * (1 + 0.03 * np.exp(-t * 60))) * np.exp(-t * (9 if heavy else 34) * (1 + 0.3 * i))
    body = tone(90 + (330 if heavy else 260) * np.exp(-t * 55)) * np.exp(-t * (18 if heavy else 42))
    return x + (0.95 if heavy else 0.5) * body


def cuts():
    mix = np.zeros((int(BREAK * SR), 2))
    # The air is drawn in, and rises under the slices until everything stops.
    t = times(FREEZE)
    rise = t / FREEZE
    for pan in (-0.8, 0.8):
        add(mix, 0, band(len(t), 900, 4200) * (0.05 + 0.05 * rise ** 2), 1, pan)
    add(mix, 0, tone(70 * 2 ** (1.6 * rise)) * (0.08 + 0.12 * rise ** 2))
    for i, at in enumerate(CUTS):
        heavy = i == len(CUTS) - 1
        add(mix, at, slice_(NOTE[i], heavy), 1.15 if heavy else 0.62 + 0.035 * i, PAN[i])
    mix = room(mix, 0.30, 0.09)
    # The picture stands still: the ringing is sucked away and a thin glass note swells, with small cracks.
    i = int(FREEZE * SR)
    left = np.arange(len(mix) - i) / SR
    mix[i:] *= np.exp(-left * 17)[:, None]
    hold = len(left) / SR
    swell = (left / hold) ** 2.2
    for f, pan in ((2093, -0.5), (2217, 0.5), (3951, 0.0)):  # two notes too close together: tension
        add(mix, FREEZE, tone(np.full(len(left), float(f))) * swell, 0.13, pan)
    for pan in (-0.6, 0.6):
        add(mix, FREEZE, band(len(left), 5000, 12000) * swell ** 1.6, 0.10, pan)
    for at in (0.450, 0.497, 0.530, 0.553, 0.570, 0.583):  # cracks, faster and faster
        c = times(0.02)
        add(mix, at, (band(len(c), 3500, 14000) * np.exp(-c * 380) + 0.6 * tone(np.full(len(c), rng.uniform(3200, 6000))) * np.exp(-c * 250)),
            0.10 + 0.9 * (at - 0.44), rng.uniform(-0.8, 0.8))
    gone = int(0.016 * SR)  # and a blink of silence before it breaks
    mix[-gone:] = 0
    mix[-2 * gone:-gone] *= np.linspace(1, 0, gone)[:, None]
    return mix


def shard(freq, decay):
    """One piece of glass: a few partials that don't fit together, gone quickly."""
    t = times(min(1.2, decay * 7))
    x = np.zeros(len(t))
    for ratio, level in ((1, 1), (2.32, 0.6), (4.25, 0.35), (6.63, 0.2)):
        if freq * ratio < 16000:
            x += level * np.sin(2 * np.pi * freq * ratio * t + rng.uniform(0, 6.28)) * np.exp(-t / decay * ratio ** 0.5)
    return x * np.minimum(1, t * 3000)


def shatter():
    length = 2.3
    mix = np.zeros((int(length * SR), 2))
    t = times(1.1)
    add(mix, 0, tone(43 + 150 * np.exp(-t * 34)) * np.exp(-t * 5.5), 1.5)             # the impact, felt more than heard
    add(mix, 0, band(len(t), 60, 260) * np.exp(-t * 15), 0.40)
    add(mix, 0, band(len(t), 1800, 15000) * np.exp(-t * 420), 1.3)                     # the crack
    for pan in (-0.8, 0.8):                                                            # the pane bursts
        add(mix, 0.002, band(len(t), 2600, 13000) * (0.75 * np.exp(-t * 24) + 0.16 * np.exp(-t * 5)), 0.62, pan)
        add(mix, 0.022, band(len(t), 3800, 14000) * np.exp(-t * 30), 0.35, -pan)
    for _ in range(46):                                                                # big pieces
        add(mix, 0.07 * rng.random() ** 1.5, shard(rng.uniform(1300, 4600), rng.uniform(0.04, 0.16)), 0.17, rng.uniform(-0.9, 0.9))
    for _ in range(150):                                                               # the rain of splinters
        at = 0.06 + 1.45 * rng.random() ** 1.9
        add(mix, at, shard(rng.uniform(2600, 8200), rng.uniform(0.02, 0.10)), 0.135 * (1 - at / 1.75) ** 1.3 * rng.uniform(0.4, 1.3), rng.uniform(-1, 1))
    for at, f in ((0.46, 3136), (0.71, 4186), (0.93, 2794), (1.24, 3729)):             # the last pieces ring out
        add(mix, at, shard(f, 0.22), 0.11 * (1.35 - at * 0.6), rng.uniform(-0.7, 0.7))
    mix = room(mix, 1.3, 0.30)
    n = int(0.5 * SR)
    mix[-n:] *= (np.linspace(1, 0, n) ** 1.5)[:, None]
    return mix


def save(path, mix, drive):
    mix = np.tanh(mix * drive)
    mix = mix * 0.89 / np.abs(mix).max()
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((mix * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    save(folder / "sorin_crush_cuts.wav", cuts(), 1.1)
    save(folder / "sorin_shatter.wav", shatter(), 0.9)
