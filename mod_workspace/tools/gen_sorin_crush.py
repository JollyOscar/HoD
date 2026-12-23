#!/usr/bin/env python3
"""Synthesize the two sounds of Sorin's dual crush, timed to its picture (sorin_crush_core.h):
  sorin_crush_cuts.wav  six heavy, guttural slashes, a flurry of nine and one last big one, glass cracking behind
                        each, then the cracks creep on while the picture stands still
  sorin_shatter.wav     the screen breaks: a sub drop and a heavy thump, then the pane comes down in three waves

Original sounds made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_crush.py OUTPUT_FOLDER   (needs numpy)
"""
import sys
import wave
from pathlib import Path

import numpy as np

SR = 44100
# sorin_crush_core.h: kCutTimes, kFreeze, kBreak
CUTS = [0.10, 0.34, 0.56, 0.76, 0.93, 1.07, 1.19, 1.24, 1.285, 1.33, 1.375, 1.42, 1.465, 1.51, 1.555, 1.74]
FLURRY = 6  # the first cut of it
FREEZE, BREAK = 1.82, 2.10
PAN = (0.55, -0.6, 0.35, -0.45, 0.65, -0.7, 0.4, -0.35, 0.7, -0.6, 0.3, -0.7, 0.55, -0.4, 0.65, 0.0)  # from both sides
# No two in a row alike; the flurry climbs, the last one is the heaviest.
NOTE = (0.92, 1.08, 0.86, 1.12, 0.95, 1.18, 1.00, 1.20, 0.94, 1.24, 1.02, 1.28, 1.08, 1.32, 1.16, 0.70)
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


def clink(freq):
    """One small piece of glass. It never rings: glass loses the same share of its energy with every swing, so
    a piece is silent after a few dozen of them (2 to 10 ms), and no two pieces share a pitch."""
    t = times(0.045)
    x = np.zeros(len(t))
    for _ in range(4):
        f = min(15000.0, freq * rng.uniform(0.75, 2.4))
        x += rng.uniform(0.3, 1.0) * np.sin(2 * np.pi * f * t + rng.uniform(0, 6.28)) * np.exp(-t * np.pi * f / rng.uniform(35, 95))
    return 0.6 * x + 0.5 * band(len(t), 2500, 14000) * np.exp(-t * 1600)


def pitch(low, high):
    return low * (high / low) ** rng.random()


def sweep(n, start, end, speed, width):
    """Noise around a pitch that falls from start to end Hz: the sound of something big torn open."""
    t = np.arange(n) / SR
    carrier = np.cumsum(end + (start - end) * np.exp(-t * speed)) / SR * 2 * np.pi
    slow = band(n, 20, width), band(n, 20, width)
    return slow[0] * np.cos(carrier) + slow[1] * np.sin(carrier)


def slash(note, room_for):
    """One cut: a throaty growl torn downwards, with a bite at the front and a blow underneath.
    room_for: 0 in the flurry, 1 a single cut with time to be heard, 2 the last one."""
    t = times((0.20, 0.34, 0.46)[room_for])
    n = len(t)
    fall = np.exp(-t * (40, 19, 9)[room_for]) * np.minimum(1, t / 0.0025)
    growl = 1.0 * sweep(n, 1150 * note, 190 * note, (60, 44, 34)[room_for], 260)   # the throat
    growl += 0.7 * sweep(n, 2700 * note, 640 * note, (55, 40, 30)[room_for], 700)  # the tearing edge
    rasp = 0.5 + 0.5 * np.sign(tone(np.full(n, 72.0 * note)) + 0.25)            # it rattles, like a voice
    rasp = np.convolve(rasp, np.ones(60) / 60, "same")
    x = np.tanh(2.6 * growl * (0.35 + 0.65 * rasp) * fall) * np.exp(-t * (16, 7, 3)[room_for])
    bite = band(n, 1200, 8500) * np.exp(-t * 170)
    blow = np.tanh(1.8 * tone((52, 46, 40)[room_for] + 165 * note * np.exp(-t * 42)) * np.exp(-t * (38, 17, 10)[room_for]))
    return 0.80 * x + 0.80 * bite + (1.05, 1.25, 1.45)[room_for] * blow


def crackle(seconds, pieces, low, high):
    """Glass giving way: a run of hard little snaps that thins out, each one ringing for a moment."""
    mix = np.zeros((int((seconds + 0.16) * SR), 2))
    for k in range(pieces):
        at = seconds * (k / pieces) ** 1.35 + rng.uniform(0, 0.004)
        c = times(0.014)
        snap = band(len(c), 2800, 15000) * np.exp(-c * rng.uniform(350, 800))
        level, pan = (1 - 0.6 * k / pieces) * rng.uniform(0.55, 1.2), rng.uniform(-0.7, 0.7)
        add(mix, at, snap, 0.55 * level, pan)
        add(mix, at, clink(pitch(low, high)), 0.45 * level, pan)
    return mix


def cuts():
    mix = np.zeros((int(BREAK * SR), 2))
    t = times(CUTS[0] + 0.01)  # the blade is swung back
    add(mix, 0, sweep(len(t), 140, 520, 40, 250) * (t / t[-1]) ** 1.5, 0.22)
    glass = np.zeros_like(mix)
    for i, at in enumerate(CUTS):
        kind = 2 if i == len(CUTS) - 1 else 0 if i >= FLURRY else 1
        # What is left of the last cut makes way, so that they stay separate blows.
        n, dip = int(at * SR), int(0.016 * SR)
        mix[n - dip:n] *= np.linspace(1, 0.12, dip)[:, None]
        mix[n:] *= 0.12
        level = (0.78 + 0.022 * (i - FLURRY), 0.92 + 0.02 * i, 1.35)[kind]
        add(mix, at, slash(NOTE[i], kind), level, 0.75 * PAN[i])
        # Behind the blade the glass cracks, more of it with every cut.
        crack = crackle((0.05, 0.12, 0.06)[kind], (7 + (i - FLURRY) // 2, 9 + 2 * i, 14)[kind], 1700, 5600)
        add(glass, at + (0.014, 0.030, 0.014)[kind], crack, (1.1, 1.05 + 0.05 * i, 1.5)[kind])
    t = times(CUTS[-1] - CUTS[-2] - 0.03)  # a breath before the last one: the blade is drawn back
    rise = (t / t[-1]) ** 2
    add(mix, CUTS[-2] + 0.03, sweep(len(t), 130, 420, 14, 220) * rise, 0.40)
    mix = room(mix + glass, 0.28, 0.06, 200, 6000)
    # The picture stands still: the last blow dies away while cracks creep through the pane, faster and faster.
    i = int(FREEZE * SR)
    left = np.arange(len(mix) - i) / SR
    mix[i:] *= np.exp(-left * 11)[:, None]
    swell = (left / (len(left) / SR)) ** 2
    add(mix, FREEZE, np.tanh(2 * tone(32 + 22 * swell)) * swell, 0.42)            # the pane groans
    at, gap = FREEZE + 0.035, 0.040
    while at < BREAK - 0.03:
        add(mix, at, crackle(0.012, 3, 1900, 6000), 0.25 + 2.4 * (at - FREEZE))
        at += gap
        gap = max(0.007, gap * 0.82)
    gone = int(0.012 * SR)  # and a blink of silence before it breaks
    mix[-gone:] = 0
    mix[-2 * gone:-gone] *= np.linspace(1, 0, gone)[:, None]
    return mix


def grains(n, density, decay):
    """The crunch of a pane coming apart: thousands of tiny breaks, fewer and fewer. No hiss, no tone."""
    t = np.arange(n) / SR
    hits = (rng.random(n) < density / SR * np.exp(-t / decay)) * rng.random(n) ** 2 * 3
    size = int(0.004 * SR)
    env = np.convolve(hits, np.exp(-np.arange(size) / (0.0011 * SR)))[:n]
    return env


def pane(size, decay):
    """One sheet of glass coming down."""
    n = int(0.9 * SR)
    t = np.arange(n) / SR
    mix = np.zeros((n, 2))
    add(mix, 0, band(n, 900, 9000) * np.exp(-t * 300), 1.5)
    for pan in (-0.85, 0.85):
        add(mix, 0, band(n, 420, 2600) * grains(n, 1500 * size, decay * 0.8), 0.80, pan)
        add(mix, 0, band(n, 2000, 8000) * grains(n, 2600 * size, decay), 0.55, pan)
    for _ in range(int(330 * size)):
        add(mix, min(0.8, rng.exponential(decay * 1.2)), clink(pitch(1200, 6500)), 0.34 * rng.random() ** 1.5 + 0.04, rng.uniform(-0.95, 0.95))
    return mix


def shatter():
    length = 2.4
    glass = np.zeros((int(length * SR), 2))
    add(glass, 0.0, pane(1.3, 0.085), 1.0)     # the pane bursts
    add(glass, 0.14, pane(0.9, 0.075), 0.62)   # the upper half follows
    add(glass, 0.34, pane(1.0, 0.11), 0.50)    # and the rest comes down
    for _ in range(210):  # pieces hit the ground and hop: quicker and quieter every time
        at, gap, level = 0.12 + 1.45 * rng.random() ** 1.25, rng.uniform(0.03, 0.11), 0.46 * rng.random() ** 1.3 + 0.05
        level *= (1 - at / 1.75)
        low, pan = pitch(1400, 5800), rng.uniform(-1, 1)
        for _ in range(rng.integers(2, 7)):
            add(glass, at, clink(low * rng.uniform(0.85, 1.2)), level, pan)
            at, gap, level = at + gap, gap * 0.68, level * 0.66
    glass = room(glass, 0.55, 0.13, 250, 4500)
    mix = 0.80 * glass
    t = times(1.2)
    end = 1 - t / t[-1]
    soft = np.minimum(1, t / 0.0015)
    add(mix, 0, np.tanh(1.5 * tone(33 + 95 * np.exp(-t * 17)) * np.exp(-t * 4.6)) * end * soft, 2.2)        # the sub drop
    add(mix, 0, np.tanh(2.0 * tone(58 + 190 * np.exp(-t * 60)) * np.exp(-t * 19)) * end * soft, 2.1)       # the thump
    add(mix, 0, band(len(t), 45, 420) * np.exp(-t * 15) * end * soft, 1.0)                               # and its weight
    add(mix, 0.345, np.tanh(1.6 * tone(40 + 70 * np.exp(-t * 35)) * np.exp(-t * 14)) * end * soft, 0.75)   # the rest lands
    n = int(0.6 * SR)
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
    save(folder / "sorin_crush_cuts.wav", cuts(), 0.55)
    save(folder / "sorin_shatter.wav", shatter(), 0.30)
