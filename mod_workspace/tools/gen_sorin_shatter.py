#!/usr/bin/env python3
"""Synthesize the breaking glass of Sorin's dual crush: a crack, a burst of splinters and falling shards.

Original sound made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_shatter.py OUTPUT.wav   (needs numpy)
"""
import sys
import wave

import numpy as np

SR = 44100
LENGTH = 1.5
rng = np.random.default_rng(12)  # fixed seed: same file every time


def highpass_noise(n, lo):
    spec = np.fft.rfft(rng.standard_normal(n))
    q = np.fft.rfftfreq(n, 1 / SR)
    return np.fft.irfft(spec * (q / lo) ** 4 / (1 + (q / lo) ** 4) / (1 + (q / 13000) ** 6), n)


def shard(freq, decay, gain):
    """One piece of glass: a few partials that don't fit together, gone quickly."""
    t = np.arange(int(min(LENGTH, decay * 7) * SR)) / SR
    x = np.zeros(len(t))
    for ratio, level in ((1, 1), (2.32, 0.6), (4.25, 0.35), (6.63, 0.2)):
        if freq * ratio < 16000:
            x += level * np.sin(2 * np.pi * freq * ratio * t + rng.uniform(0, 6.28)) * np.exp(-t / decay * ratio ** 0.5)
    return gain * x


out = np.zeros((int(LENGTH * SR), 2))


def add(at, x, pan=0.0):
    i = int(at * SR)
    x = x[:len(out) - i]
    out[i:i + len(x), 0] += x * np.sqrt((1 - pan) / 2)
    out[i:i + len(x), 1] += x * np.sqrt((1 + pan) / 2)


t = np.arange(int(0.5 * SR)) / SR
add(0, 1.3 * np.sin(2 * np.pi * (70 * t + 1.6 * (1 - np.exp(-t * 40)))) * np.exp(-t * 16))  # weight
for side in (-0.7, 0.7):
    n = int(0.6 * SR)
    add(0, 0.9 * highpass_noise(n, 2200) * np.exp(-np.arange(n) / SR * 13), side)
for _ in range(26):  # the burst
    add(rng.uniform(0, 0.05), shard(rng.uniform(1500, 5200), rng.uniform(0.03, 0.12), 0.22), rng.uniform(-0.9, 0.9))
for _ in range(60):  # pieces landing, fewer and quieter
    at = 0.08 + 1.05 * rng.random() ** 1.6
    add(at, shard(rng.uniform(2200, 7500), rng.uniform(0.02, 0.09), 0.20 * (1.2 - at)), rng.uniform(-1, 1))

out[-int(0.2 * SR):] *= np.linspace(1, 0, int(0.2 * SR))[:, None]
out = np.tanh(out * 0.9)
out *= 0.89 / np.abs(out).max()
with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes((out * 32767).astype("<i2").tobytes())
