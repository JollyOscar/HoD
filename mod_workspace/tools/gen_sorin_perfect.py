#!/usr/bin/env python3
"""Synthesize the sounds of Sorin's perfect draw: a clean "shing" that rings on; a quick airy "psh" with a tiny shing
under it for each of its three cuts that hits an enemy; and a short breath for an echo that misses. The game starts them
with the cuts (CutSound() in sorin_moves.cpp). No blow, nothing low.

Original sound made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_perfect.py mod_workspace/mod_assets   (needs numpy)
"""
import sys
import wave
from pathlib import Path

import numpy as np

SR = 44100
LENGTH = 1.75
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


def breath(seconds, low, high, rise, fall):
    """Air pushed aside: soft noise that swells within `rise` seconds and dies away, brightest between low and high."""
    t = times(seconds)
    n = len(t)
    env = np.minimum(1, t / rise) ** 1.5 * np.exp(-np.maximum(0, t - rise) * fall) * np.minimum(1, (seconds - t) * 60)
    x = np.stack([band(n, low, high) for _ in range(2)], axis=1)
    return (0.6 * x + 0.4 * x.mean(1)[:, None]) * env[:, None]


def psh(note, heavy):
    """A cut going into something: a quick airy burst, "psh", with a tiny ring of steel under it."""
    seconds = 0.32 if heavy else 0.24
    out = np.zeros((int(seconds * SR), 2))
    add(out, 0.0, breath(seconds, 650, 2900, 0.004, 14 if heavy else 19), 1.0)  # "sh"
    add(out, 0.0, breath(0.08, 280, 1100, 0.002, 45), 1.0 if heavy else 0.8)     # "p"
    out = np.tanh(3.0 * out) / 1.8  # squeezed: loud without high peaks, so two of them at once still fit
    add(out, 0.004, shing(note, seconds - 0.01, 9.0, 0.012, 0.0), 0.16)
    return out * np.minimum(1, (seconds - times(seconds)) * 60)[:, None]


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
    """A small stone room round the steel only: the cuts stay dry and close."""
    n = int(seconds * SR)
    size = len(mix) + n
    out = mix.copy()
    for side in (0, 1):
        tail = band(n, 900, 9000) * np.exp(-np.arange(n) / SR * 6.9 / seconds)
        out[:, side] += level * np.fft.irfft(np.fft.rfft(mix[:, side], size) * np.fft.rfft(tail, size), size)[:len(mix)] / np.sqrt(np.sum(tail * tail))
    return out


def save(path, mix):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((mix * 32767).astype("<i2").tobytes())


def main(folder):
    out = Path(folder)
    steel = np.zeros((int(LENGTH * SR), 2))
    add(steel, 0.012, shing(BASE, 1.7, 2.0, 0.11, 0.39), 1.0)
    mix = RING * room(steel, 0.55, 0.18)
    add(mix, 0.0, breath(0.20, 700, 4500, 0.03, 26), 0.17)  # the swing
    fade = int(0.8 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.5
    save(out / "sorin_perfect.wav", mix * min(1.0, 0.85 / np.abs(mix).max()))
    rng.standard_normal(227904)  # keeps the breath below the one that was picked by ear
    x = breath(0.22, 600, 3000, 0.035, 22)
    save(out / "sorin_cut_miss.wav", x * 0.85 / np.abs(x).max())
    for i, note in enumerate((1.0, 1.189, 1.335)):  # three steps up from the big ring's note
        x = psh(BASE * note, i == 2)
        save(out / f"sorin_cut_hit{i + 1}.wav", x * 0.85 / np.abs(x).max())


if __name__ == "__main__":
    main(sys.argv[1])
