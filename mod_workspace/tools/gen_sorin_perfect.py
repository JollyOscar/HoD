#!/usr/bin/env python3
"""Synthesize the sound of Sorin's perfect draw: a hard punch, and a clean "shing" that rises out of it and rings
on; the two echoes of the cut (kPerfectBeats in sorin_moves_core.h) land as blows under that ring, the last one heavy.

Original sound made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_perfect.py OUTPUT.wav   (needs numpy)
"""
import sys
import wave

import numpy as np

SR = 44100
LENGTH = 1.15
BEATS = (0.15, 0.30)  # kPerfectBeats
LOW, BASE = 58, 2350  # Hz: the note of the blow and of the blade
rng = np.random.default_rng(12)  # fixed seed, and the call order matters: same file every time


def times(seconds):
    return np.arange(int(seconds * SR)) / SR


def band(n, lo, hi):
    """Noise between lo and hi Hz."""
    spec = np.fft.rfft(rng.standard_normal(2 * n))
    q = np.fft.rfftfreq(2 * n, 1 / SR)
    x = np.fft.irfft(spec * (q / lo) ** 4 / (1 + (q / lo) ** 4) / (1 + (q / hi) ** 6), 2 * n)[:n]
    return x / np.sqrt(np.mean(x * x))


def tone(freq):
    """A sine whose frequency is given per sample."""
    return np.sin(2 * np.pi * np.cumsum(freq) / SR)


def punch(low, seconds, bite, hard=2.6):
    """A blow: a falling low note for the weight, a knock where small speakers can still play it, a click in front."""
    t = times(seconds)
    n = len(t)
    fade = 5.5 / seconds
    weight = tone(low + low * 2.6 * np.exp(-t * 55)) * np.exp(-t * fade)
    knock = tone(low * 3.6 + low * 7 * np.exp(-t * 70)) * np.exp(-t * fade * 1.7)
    slap = band(n, 300, 2200) * np.exp(-t * 48)
    click = band(n, 2500, 9000) * np.exp(-t * 420)
    x = np.tanh(hard * (0.8 * weight + 0.9 * knock + 0.45 * slap)) + bite * click
    return x * np.minimum(1, t * 2500) * np.minimum(1, (seconds - t) * 100)


def shing(base, seconds, decay, rise=0.075, slide=0.42):
    """A clean blade: a few pure partials, each a slow-beating pair, that light up from low to high while the steel
    runs out of the sheath, then ring together. The high ones die first."""
    t = times(seconds)
    out = np.zeros((len(t), 2))
    # Close to a chord at the bottom, so it is clean; steel, not a bell, further up.
    ratios = (1.0, 1.498, 2.003, 2.31, 2.76, 3.03, 3.37, 3.74, 4.12, 4.55)
    loud = (0.62, 0.55, 0.85, 0.50, 0.80, 0.45, 0.60, 0.38, 0.42, 0.28)
    for i, ratio in enumerate(ratios):
        start = rise * i / (len(ratios) - 1)
        u = np.maximum(0, t - start)
        amp = loud[i] * np.exp(-u * decay * (1 + 0.20 * i)) * (1 - np.exp(-u * 260))
        f = base * ratio * (1 - 0.035 * np.exp(-u * 60))  # bends up into its note
        for side, off in ((0, -0.9), (1, 0.9)):
            out[:, side] += amp * tone(f + off * (1 + 0.6 * i))
    n = int((rise + 0.05) * SR)  # the slide itself: a thin hiss that climbs
    s = np.arange(n) / SR
    carrier = 2 * np.pi * np.cumsum(3800 * (3.0 ** np.minimum(1, s / rise))) / SR
    env = np.minimum(1, s / (rise * 0.8)) ** 1.5 * np.exp(-np.maximum(0, s - rise * 0.8) * 70)
    for side in (0, 1):
        out[:n, side] += slide * env * (band(n, 20, 900) * np.cos(carrier) + band(n, 20, 900) * np.sin(carrier))
    return out


def add(mix, at, x, gain):
    if x.ndim == 1:
        x = np.stack([x, x], axis=1)
    i = int(at * SR)
    n = min(len(x), len(mix) - i)
    mix[i:i + n] += x[:n] * gain


def room(mix, seconds, level):
    """A small stone room round the steel only: the blows stay dry, so they stay hard."""
    n = int(seconds * SR)
    size = len(mix) + n
    out = mix.copy()
    for side in (0, 1):
        tail = band(n, 900, 9000) * np.exp(-np.arange(n) / SR * 6.9 / seconds)
        out[:, side] += level * np.fft.irfft(np.fft.rfft(mix[:, side], size) * np.fft.rfft(tail, size), size)[:len(mix)] / np.sqrt(np.sum(tail * tail))
    return out


def main(path):
    steel = np.zeros((int(LENGTH * SR), 2))
    add(steel, 0.012, shing(BASE, 1.1, 5.0), 0.27)
    for at, note, gain in zip(BEATS, (1.335, 1.498), (0.07, 0.13)):  # the echoes glint, in tune with the ring
        add(steel, at, shing(BASE * note, 0.5, 11.0, 0.02, 0.25), gain)
    mix = room(steel, 0.30, 0.16)
    add(mix, 0.0, punch(LOW, 0.17, 0.30), 0.59)
    add(mix, BEATS[0], punch(LOW * 1.25, 0.09, 0.15), 0.285)
    add(mix, BEATS[1], punch(LOW * 0.92, 0.20, 0.25), 0.494)
    fade = int(0.35 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.5
    mix *= 0.8 / np.abs(mix).max()
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((mix * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    main(sys.argv[1])
