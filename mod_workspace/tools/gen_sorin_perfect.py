#!/usr/bin/env python3
"""Synthesize the sound of Sorin's perfect draw: a clean "shing" that rings on, and under it the two echoes of the cut
(kPerfectBeats in sorin_moves_core.h) tearing something wet open, the last one longer. No blow, nothing low.

Original sound made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_perfect.py OUTPUT.wav   (needs numpy)
"""
import sys
import wave

import numpy as np

SR = 44100
LENGTH = 1.15
BEATS = (0.15, 0.30)  # kPerfectBeats
BASE = 2640  # Hz: the note of the blade
RING = 0.15  # how loud it is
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


def whip(seconds=0.10):
    """The cut leaving the sheath: a short snap of air with nothing low in it."""
    t = times(seconds)
    n = len(t)
    air = band(n, 900, 5000) * np.minimum(1, t / 0.006) * np.exp(-t * 60)
    return air + 0.8 * band(n, 2500, 9000) * np.exp(-t * 420)


def tear(seconds, wet, size=1.0):
    """Something wet tearing open: fibres that snap faster and faster, a slippery mouth-like squelch under them, and
    drops that fly off after it. Everything below 250 Hz is cut away, so it never thuds."""
    t = times(seconds)
    n = len(t)
    hold = 0.62 * seconds  # the rip itself; the rest is wet
    out = np.zeros((n, 2))
    fibres = np.zeros((n, 2))
    at = 0.0
    while at < hold:  # each fibre: a tiny burst, higher and closer to the next the further the tear runs
        u = at / hold
        m = int((0.0030 + 0.0045 * rng.random() * (1 - 0.5 * u)) * SR)
        f = (850 + 1500 * u) * (0.65 + 0.9 * rng.random()) / size
        grain = band(m, f, 2.6 * f) * np.exp(-np.arange(m) / m * 4.5) * (0.35 + 0.65 * rng.random())
        k, pan = int(at * SR), 0.5 + 0.35 * (rng.random() - 0.5)
        m = min(m, n - k)
        fibres[k:k + m, 0] += grain[:m] * (1 - pan)
        fibres[k:k + m, 1] += grain[:m] * pan
        at += (0.0052 - 0.0030 * u) * (0.4 + 1.2 * rng.random())
    out += 1.15 * fibres * (np.minimum(1, t / 0.004) * np.exp(-np.maximum(0, t - 0.6 * hold) * 26))[:, None]
    # The squelch: two narrow bands of noise that slide against each other, opening and closing.
    lump = np.interp(t, np.linspace(0, seconds, 14), 0.25 + 0.75 * rng.random(14))
    for start, end, width, level in ((520, 1150, 150, 0.8), (1500, 850, 260, 0.55)):
        centre = np.geomspace(start, end, n) / size * (1 + 0.12 * np.sin(2 * np.pi * 27 * t + start))
        phase = 2 * np.pi * np.cumsum(centre) / SR
        slip = band(n, 12, width) * np.cos(phase) + band(n, 12, width) * np.sin(phase)
        out += (wet * level * 0.55 * slip * lump * np.minimum(1, t / 0.010) * np.exp(-t * 3.6 / seconds))[:, None]
    for _ in range(int(9 * wet)):  # drops: short blips that rise
        k, m = int((0.35 + 0.5 * rng.random()) * n), int((0.008 + 0.012 * rng.random()) * SR)
        m = min(m, n - k)
        u, f, pan = np.arange(m) / m, 600 + 1100 * rng.random(), rng.random()
        blip = tone(f * (1 + 0.8 * u)) * np.sin(np.pi * u) ** 2 * (0.25 + 0.35 * rng.random()) * wet
        out[k:k + m, 0] += blip * (1 - pan)
        out[k:k + m, 1] += blip * pan
    q = np.fft.rfftfreq(2 * n, 1 / SR)
    cut = (q / 250) ** 6 / (1 + (q / 250) ** 6)
    out = np.fft.irfft(np.fft.rfft(out, 2 * n, axis=0) * cut[:, None], 2 * n, axis=0)[:n]
    out = np.tanh(1.5 * out / np.sqrt(np.mean(out[:int(hold * SR)] ** 2)) * 0.5)
    return out * np.minimum(1, (seconds - t) * 80)[:, None]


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
    """A small stone room round the steel only: the tearing stays dry and close."""
    n = int(seconds * SR)
    size = len(mix) + n
    out = mix.copy()
    for side in (0, 1):
        tail = band(n, 900, 9000) * np.exp(-np.arange(n) / SR * 6.9 / seconds)
        out[:, side] += level * np.fft.irfft(np.fft.rfft(mix[:, side], size) * np.fft.rfft(tail, size), size)[:len(mix)] / np.sqrt(np.sum(tail * tail))
    return out


def main(path):
    steel = np.zeros((int(LENGTH * SR), 2))
    add(steel, 0.012, shing(BASE, 1.1, 3.6), 1.0)
    mix = RING * room(steel, 0.30, 0.16)
    add(mix, 0.0, whip(), 0.18)
    add(mix, BEATS[0], tear(0.15, 0.7, 0.85), 0.20)
    add(mix, BEATS[1], tear(0.30, 1.0, 1.1), 0.28)
    fade = int(0.35 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.5
    mix *= min(1.0, 0.85 / np.abs(mix).max())
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((mix * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    main(sys.argv[1])
