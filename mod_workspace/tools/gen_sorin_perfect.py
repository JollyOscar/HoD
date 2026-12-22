#!/usr/bin/env python3
"""Synthesize the sound of Sorin's perfect draw: a blade leaving its sheath, then two lighter rings on
the beats of the echoes (kPerfectBeats in sorin_moves_core.h).

Original sound made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_perfect.py OUTPUT.wav   (needs numpy)
"""
import sys
import wave

import numpy as np

SR = 44100
LENGTH = 1.0
BEATS = (0.15, 0.30)  # kPerfectBeats
rng = np.random.default_rng(12)  # fixed seed, and the call order matters: same file every time


def bandpass(x, lo, hi):
    n = 2 * len(x)  # room behind it, so that nothing wraps around
    spec = np.fft.rfft(x, n)
    q = np.fft.rfftfreq(n, 1 / SR)
    spec *= 1 / (1 + (q / hi) ** 6)
    spec *= (q / lo) ** 4 / (1 + (q / lo) ** 4)
    return np.fft.irfft(spec, n)[:len(x)]


def steel(base, seconds, decay, bright=1.0):
    """A struck blade: partials that do not line up, each a slightly detuned pair, high ones die first."""
    t = np.arange(int(seconds * SR)) / SR
    out = np.zeros((len(t), 2))
    for i, ratio in enumerate((1.0, 1.51, 2.13, 2.87, 3.71, 4.63)):
        f = base * ratio * (1 + 0.012 * np.exp(-t * 30))  # settles as it rings
        amp = bright ** i / (1 + 0.45 * i) * np.exp(-t * decay * (1 + 0.35 * i))
        for side, detune in ((0, -1.6), (1, 1.6)):
            out[:, side] += amp * np.sin(2 * np.pi * np.cumsum(f + detune * (i + 1)) / SR + rng.uniform(0, 6.28))
    return out * np.minimum(1, t * 900)[:, None]


def scrape(seconds, lo, hi, rise):
    n = int(seconds * SR)
    t = np.linspace(0, 1, n)
    env = np.where(t < rise, (t / rise) ** 2, ((1 - t) / (1 - rise)) ** 2.5)
    return np.stack([bandpass(rng.standard_normal(n), lo, hi) * env for _ in range(2)], axis=1)


def add(mix, at, x, gain):
    i = int(at * SR)
    n = min(len(x), len(mix) - i)
    mix[i:i + n] += x[:n] * gain


def main(path):
    mix = np.zeros((int(LENGTH * SR), 2))
    add(mix, 0.0, scrape(0.11, 3200, 12000, 0.55), 0.55)      # out of the sheath
    add(mix, 0.035, steel(1870, 0.9, 5.5, 0.95), 0.34)        # and it sings
    t = np.arange(int(0.16 * SR)) / SR                        # the weight behind it
    thump = np.sin(2 * np.pi * np.cumsum(62 + 150 * np.exp(-t * 45)) / SR) * np.exp(-t * 26)
    add(mix, 0.03, np.stack([thump, thump], axis=1), 0.7)
    for at, base, gain in zip(BEATS, (2490, 2960), (0.16, 0.27)):  # the echoes cut
        add(mix, at - 0.02, scrape(0.07, 4200, 13000, 0.3), gain * 1.3)
        add(mix, at, steel(base, 0.6, 9.0, 0.9), gain)
    size = len(mix) + int(0.35 * SR)                          # a small stone room
    for c in (0, 1):
        n = int(0.35 * SR)
        ir = bandpass(rng.standard_normal(n) * np.exp(-np.arange(n) / SR * 14), 400, 8000)
        ir /= np.sqrt((ir ** 2).sum())
        mix[:, c] += 0.22 * np.fft.irfft(np.fft.rfft(mix[:, c], size) * np.fft.rfft(ir, size), size)[:len(mix)]
    mix = np.tanh(mix * 1.1)
    fade = int(0.3 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.5
    mix *= 0.7 / np.abs(mix).max()
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((mix * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    main(sys.argv[1])
