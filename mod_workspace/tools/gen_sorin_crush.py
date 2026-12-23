#!/usr/bin/env python3
"""Synthesize the two sounds of Sorin's dual crush, timed to its picture (sorin_crush_core.h):
  sorin_crush_cuts.wav  eight heavy, guttural slashes, glass cracking behind each one, then the cracks creep on
                        while the picture stands still
  sorin_shatter.wav     the screen breaks: a deep blow, the pane crashing down in three waves, shards raining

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
NOTE = (1.0, 1.22, 0.88, 1.15, 0.94, 1.28, 1.05, 0.72)     # no two in a row alike; the last one is the heaviest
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


def shard(freq, decay):
    """One piece of glass: a few partials that don't fit together, gone quickly."""
    t = times(min(1.2, decay * 7))
    x = np.zeros(len(t))
    for ratio, level in ((1, 1), (2.32, 0.6), (4.25, 0.35), (6.63, 0.2)):
        if freq * ratio < 16000:
            x += level * np.sin(2 * np.pi * freq * ratio * t + rng.uniform(0, 6.28)) * np.exp(-t / decay * ratio ** 0.5)
    return x * np.minimum(1, t * 3000)


def sweep(n, start, end, speed, width):
    """Noise around a pitch that falls from start to end Hz: the sound of something big torn open."""
    t = np.arange(n) / SR
    carrier = np.cumsum(end + (start - end) * np.exp(-t * speed)) / SR * 2 * np.pi
    slow = band(n, 20, width), band(n, 20, width)
    return slow[0] * np.cos(carrier) + slow[1] * np.sin(carrier)


def slash(note, heavy):
    """One cut: a throaty growl torn downwards, with a bite at the front and a blow underneath."""
    t = times(0.42 if heavy else 0.20)
    n = len(t)
    fall = np.exp(-t * (9 if heavy else 40)) * np.minimum(1, t / 0.0025)
    growl = 1.0 * sweep(n, 1500 * note, 260 * note, 34 if heavy else 60, 260)   # the throat
    growl += 0.7 * sweep(n, 3600 * note, 900 * note, 30 if heavy else 55, 700)  # the tearing edge
    rasp = 0.5 + 0.5 * np.sign(tone(np.full(n, 92.0 * note)) + 0.25)            # it rattles, like a voice
    rasp = np.convolve(rasp, np.ones(60) / 60, "same")
    x = np.tanh(2.6 * growl * (0.35 + 0.65 * rasp) * fall) * np.exp(-t * (3 if heavy else 16))
    bite = band(n, 1800, 11000) * np.exp(-t * 170)
    blow = np.tanh(2.2 * tone((46 if heavy else 62) + 210 * note * np.exp(-t * 48)) * np.exp(-t * (12 if heavy else 46)))
    return 0.85 * x + 0.85 * bite + (0.85 if heavy else 0.60) * blow


def crackle(seconds, pieces, low, high):
    """Glass giving way: a run of hard little snaps that thins out, each one ringing for a moment."""
    mix = np.zeros((int((seconds + 0.16) * SR), 2))
    for k in range(pieces):
        at = seconds * (k / pieces) ** 1.35 + rng.uniform(0, 0.004)
        c = times(0.014)
        snap = band(len(c), 2800, 15000) * np.exp(-c * rng.uniform(350, 800))
        level, pan = (1 - 0.6 * k / pieces) * rng.uniform(0.55, 1.2), rng.uniform(-0.7, 0.7)
        add(mix, at, snap, 0.55 * level, pan)
        add(mix, at, shard(rng.uniform(low, high), rng.uniform(0.007, 0.022)), 0.42 * level, pan)
    return mix


def cuts():
    mix = np.zeros((int(BREAK * SR), 2))
    t = times(CUTS[0] + 0.01)  # the blade is swung back
    add(mix, 0, sweep(len(t), 180, 700, 40, 300) * (t / t[-1]) ** 1.5, 0.22)
    glass = np.zeros_like(mix)
    for i, at in enumerate(CUTS):
        heavy = i == len(CUTS) - 1
        # What is left of the last cut makes way, so that eight separate blows stay audible.
        n, dip = int(at * SR), int(0.016 * SR)
        mix[n - dip:n] *= np.linspace(1, 0.12, dip)[:, None]
        mix[n:] *= 0.12
        add(mix, at, slash(NOTE[i], heavy), 1.25 if heavy else 0.86 + 0.02 * i, 0.75 * PAN[i])
        # Behind the blade the glass cracks, more of it with every cut.
        add(glass, at + 0.014, crackle(0.15 if heavy else 0.05, 20 if heavy else 6 + i // 2, 2400, 6800), 1.5 if heavy else 1.0 + 0.05 * i)
    mix = room(mix + glass, 0.28, 0.06, 200, 6000)
    # The picture stands still: the last blow dies away while cracks creep through the pane, faster and faster.
    i = int(FREEZE * SR)
    left = np.arange(len(mix) - i) / SR
    mix[i:] *= np.exp(-left * 11)[:, None]
    swell = (left / (len(left) / SR)) ** 2
    add(mix, FREEZE, np.tanh(2 * tone(38 + 26 * swell)) * swell, 0.30)            # the pane groans
    for f, pan in ((1567, -0.5), (1661, 0.5)):                                      # and sings under the strain
        add(mix, FREEZE, tone(np.full(len(left), float(f))) * swell, 0.09, pan)
    at, gap = 0.455, 0.030
    while at < BREAK - 0.03:
        add(mix, at, crackle(0.012, 3, 2600, 7000), 0.25 + 3.2 * (at - 0.45))
        at += gap
        gap = max(0.007, gap * 0.80)
    gone = int(0.012 * SR)  # and a blink of silence before it breaks
    mix[-gone:] = 0
    mix[-2 * gone:-gone] *= np.linspace(1, 0, gone)[:, None]
    return mix


def crash(size):
    """A sheet of glass hitting the ground."""
    n = int(1.2 * SR)
    t = np.arange(n) / SR
    mix = np.zeros((n, 2))
    add(mix, 0, band(n, 1500, 14000) * np.exp(-t * 300), 1.1)
    for pan in (-0.85, 0.85):
        body = 1.2 * band(n, 500, 4200) * np.exp(-t * 17 / size) + 0.9 * band(n, 3500, 14000) * np.exp(-t * 11 / size)
        clatter = 0.35 + 0.65 * np.abs(band(n, 12, 70))  # not a hiss: it breaks up into pieces
        add(mix, 0, np.tanh(1.3 * body * clatter), 0.62, pan)
    for _ in range(int(46 * size)):
        add(mix, 0.13 * size * rng.random() ** 1.4, shard(rng.uniform(900, 4800), rng.uniform(0.03, 0.15)), 0.20, rng.uniform(-0.95, 0.95))
    return mix


def shatter():
    length = 3.0
    mix = np.zeros((int(length * SR), 2))
    t = times(1.5)
    add(mix, 0, np.tanh(2.0 * tone(36 + 170 * np.exp(-t * 30)) * np.exp(-t * 5.0)) * (1 - t / t[-1]), 0.95)      # the blow, felt more than heard
    add(mix, 0, np.tanh(2.4 * band(len(t), 90, 900) * np.exp(-t * 9)), 0.75)                   # and its roar
    add(mix, 0.0, crash(1.3), 1.15)      # the pane bursts
    add(mix, 0.15, crash(0.8), 0.85)     # the upper half follows
    add(mix, 0.36, crash(1.15), 0.90)     # and the rest comes down
    for _ in range(230):                 # splinters rain and skitter
        at = 0.10 + 1.95 * rng.random() ** 1.8
        add(mix, at, shard(rng.uniform(2200, 8200), rng.uniform(0.02, 0.11)), 0.17 * (1 - at / 2.3) ** 1.2 * rng.uniform(0.4, 1.4), rng.uniform(-1, 1))
    for at, f in ((0.62, 2637), (0.90, 3520), (1.18, 2349), (1.55, 3136), (1.98, 2794)):       # the last pieces ring out
        add(mix, at, shard(f, 0.24), 0.17 * (1.3 - at * 0.45), rng.uniform(-0.7, 0.7))
    mix = room(mix, 1.9, 0.36, 250, 7000)
    n = int(0.7 * SR)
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
    save(folder / "sorin_crush_cuts.wav", cuts(), 1.0)
    save(folder / "sorin_shatter.wav", shatter(), 0.8)
