#!/usr/bin/env python3
"""Synthesize the two sounds of Sorin's perfect draw. The first is a clean "shing" that rings on, with a short, quiet
breath of air under it for each of the two echoes of the cut (kPerfectBeats in sorin_moves_core.h): all there is to
hear when they miss. The second is played on top when an echo really hits an enemy (Tear() in sorin_moves.cpp): thick
cloth ripping, with a small slice under it. No blow, nothing low.

Original sound made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_perfect.py sorin_perfect.wav sorin_tear.wav   (needs numpy)
"""
import sys
import wave

import numpy as np

SR = 44100
LENGTH = 1.75
BEATS = (0.15, 0.30)  # kPerfectBeats
BASE = 2640  # Hz: the note of the blade
RING = 0.15  # how loud it is
WET = 0.0  # a trace of blood in the tearing (0 = dry cloth)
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


def tear(seconds, wet=0.0):
    """Thick cloth or leather ripped apart: threads that snap one by one, faster and higher as the rip picks up speed,
    a rough hiss that follows them, and a last hard snap. `wet` lets a little of something slippery into it (0 = dry).
    Everything below 250 Hz is cut away, so it never thuds."""
    t = times(seconds)
    n = len(t)
    rip = 0.80 * seconds  # then the last snap and its short tail
    hits = np.zeros((n, 2))
    at = 0.0
    while at < rip:
        u = at / rip
        k, pan = int(at * SR), 0.5 + 0.3 * (rng.random() - 0.5)
        level = (0.45 + 0.55 * u) * (0.25 + 0.75 * rng.random() ** 4)
        hits[k] += level * np.array((1 - pan, pan)) * rng.choice((-1, 1))
        at += (0.0085 - 0.0050 * u) * (0.3 + 1.4 * rng.random())
    hits[int(rip * SR)] += 1.2
    hits[0] += 1.4  # it starts with a crack: this is an impact
    size = 2 * n
    q = np.fft.rfftfreq(size, 1 / SR)
    # What each thread sounds like: a very short rough burst, brightest around 1.1, 2.7 and 5 kHz.
    m = int(0.012 * SR)
    burst = rng.standard_normal(m) * np.exp(-np.arange(m) / SR * 520)
    body = sum(a / (1 + ((q - f) / w) ** 2) for f, w, a in ((1100, 420, 1.0), (2700, 900, 0.8), (5000, 1900, 0.55)))
    body = body * (q / 250) ** 6 / (1 + (q / 250) ** 6)
    voice = np.fft.rfft(burst, size) * body
    snaps = np.fft.irfft(np.fft.rfft(hits, size, axis=0) * voice[:, None], size, axis=0)[:n]
    snaps /= np.sqrt(np.mean(snaps[:int(rip * SR)] ** 2))
    # The hiss between them moves with the threads, so it is part of the rip and not a layer of its own.
    soft = np.exp(-np.arange(int(0.02 * SR)) / SR * 260)
    follow = np.fft.irfft(np.fft.rfft(np.abs(hits).sum(1), size) * np.fft.rfft(soft, size), size)[:n]
    hiss = band(n, 1200, 7000) * follow / follow.max()
    out = snaps + 0.45 * hiss[:, None]
    if wet:
        phase = 2 * np.pi * np.cumsum(np.geomspace(700, 1000, n)) / SR
        out += (wet * band(n, 40, 420) * np.cos(phase) * follow / follow.max())[:, None]
    out = np.tanh(0.5 * out)
    return out * np.minimum(1, (seconds - t) * 120)[:, None]


def slice_():
    """The blade going in: a thin, quick stroke that falls a little."""
    t = times(0.09)
    phase = 2 * np.pi * np.cumsum(np.geomspace(6500, 3000, len(t))) / SR
    x = band(len(t), 20, 1500) * np.cos(phase) + band(len(t), 20, 1500) * np.sin(phase)
    return x * np.minimum(1, t / 0.010) ** 1.5 * np.exp(-np.maximum(0, t - 0.010) * 55)


def whoosh(seconds=0.17):
    """The echo going through nothing but air: one short breath."""
    t = times(seconds)
    n = len(t)
    u = t / seconds
    phase = 2 * np.pi * np.cumsum(700 + 900 * np.sin(np.pi * u ** 0.8)) / SR
    x = np.stack([band(n, 15, 700) * np.cos(phase) + band(n, 15, 700) * np.sin(phase) for _ in range(2)], axis=1)
    return (0.8 * x + 0.35 * band(n, 1500, 5000)[:, None]) * (np.sin(np.pi * u ** 0.7) ** 2)[:, None]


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


def save(path, mix):
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((mix * 32767).astype("<i2").tobytes())


def main(path, tear_path):
    steel = np.zeros((int(LENGTH * SR), 2))
    add(steel, 0.012, shing(BASE, 1.7, 2.0, 0.11, 0.39), 1.0)
    mix = RING * room(steel, 0.55, 0.18)
    add(mix, 0.0, whip(), 0.18)
    add(mix, BEATS[0], whoosh(), 0.055)
    add(mix, BEATS[1], whoosh(0.20), 0.07)
    fade = int(0.8 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.5
    mix *= min(1.0, 0.85 / np.abs(mix).max())
    save(path, mix)
    rip = tear(0.24, WET)
    add(rip, 0.0, slice_(), 0.16)  # quiet, under the tear
    save(tear_path, rip * 0.85 / np.abs(rip).max())


if __name__ == "__main__":
    main(*sys.argv[1:3])
