#!/usr/bin/env python3
"""Synthesize the sounds of Sorin's ultimate, timed to its picture (sorin_ultimate_core.h):
  sorin_ultimate.wav   the steel of it: a deep draw, fourteen cuts that bite hard and die at once while a low rumble
                       grows, silence, then every line opens and one deep, heavy cut goes through
  sorin_ult_ready.wav  the fifth bright diamond: three small clear notes
The little air there is comes from the game's own blade swings, which the game adds from the player's own files when it
starts (sorin_ultimate_sound_core.h). The click of the guard is his own sheathing sound.

Original sounds: noise and sine waves, and pieces of his perfect draw and sheathing in the same folder. No game audio.
Usage: python gen_sorin_ultimate.py mod_workspace/mod_assets   (needs numpy)
"""
import sys
import wave
from pathlib import Path

import numpy as np

import gen_sorin_perfect as g

SR = g.SR
# sorin_ultimate_core.h: kCuts, hush, burst, the last of kBeats
CUTS = [0.32, 0.48, 0.62, 0.74, 0.845, 0.935, 1.01, 1.075, 1.13, 1.175, 1.215, 1.25, 1.285, 1.32]
HUSH, BURST, LAST = 1.36, 1.75, 1.93
LENGTH = 3.1
# kAirPan, kAirNote and kSteelScale in sorin_ultimate_sound_core.h
PAN = (0.5, -0.5, 0.3, -0.6, 0.6, -0.3, 0.6, -0.6, 0.4, -0.6, 0.5, -0.4, 0.6, 0)
NOTE = (0.92, 1.06, 0.88, 1.10, 0.96, 1.14, 1.0, 1.18, 0.95, 1.2, 1.04, 1.24, 1.1, 0.9)
STEEL_SCALE = 0.4
STEEL = (1290, 1940, 2870, 3650, 4730, 6080, 7350, 8900)
rng = None


def read(path):
    with wave.open(str(path)) as w:
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, w.getnchannels()) / 32768
    return np.repeat(x, 2, 1) if x.shape[1] == 1 else x


def played(x, note):
    """Faster and higher, or slower and lower."""
    t = np.arange(int(len(x) / note)) * note
    return np.stack([np.interp(t, np.arange(len(x)), x[:, c]) for c in (0, 1)], 1)


def side(x, pan):
    x = x if x.ndim == 2 else np.stack([x, x], 1)
    return x * np.array((np.sqrt(1 - pan), np.sqrt(1 + pan)))


def scrape(n, freq, width):
    """Metal that scrapes instead of ringing: a very narrow band of noise."""
    k = np.arange(int(3 * SR / width)) / SR
    z = rng.standard_normal(n + len(k)) + 1j * rng.standard_normal(n + len(k))
    size = 2 * len(z)
    b = np.fft.ifft(np.fft.fft(z, size) * np.fft.fft(np.exp(-np.pi * width * k), size))[len(k):len(k) + n]
    b /= np.sqrt((abs(b) ** 2).mean())
    return (b * np.exp(2j * np.pi * freq * np.arange(n) / SR)).real


def bite(seconds, note=1.0, decay=0.06, bright=1.0, lowest=0):
    """An edge biting: a hard click, then rough steel that dies at once. No tone lasts long enough to sound like a bell."""
    n = int(seconds * SR)
    t = np.arange(n) / SR
    x = np.zeros(n)
    for j, f in enumerate(STEEL[lowest:]):
        f *= note * rng.uniform(0.96, 1.04)
        x += scrape(n, f, rng.uniform(25, 90)) * np.exp(-t / (decay * rng.uniform(0.6, 1.2) * (1.25 - 0.09 * j))) * (1 if j < 4 else bright)
    hiss = np.diff(rng.standard_normal(n + 1))
    x += 2.2 * hiss * np.exp(-t / 0.006) + 0.3 * bright * hiss * np.exp(-t / (decay * 0.5))
    x *= np.minimum(t / 0.0006, 1) * np.minimum((seconds - t) / 0.01, 1)
    x = np.tanh(x / 4)
    return x / abs(x).max()


def rumble(n, low, high):
    f = np.fft.rfftfreq(2 * n, 1 / SR)
    x = np.fft.irfft(np.fft.rfft(rng.standard_normal(n), 2 * n) * (f / low) ** 3 / (1 + (f / low) ** 3) / (1 + (f / high) ** 6), 2 * n)[:n]
    return x / np.sqrt((x * x).mean())


def ultimate(folder):
    draw, slide = read(folder / "sorin_perfect.wav"), read(folder / "sorin_sheathe.wav")
    tear, last_tear = read(folder / "sorin_cut_hit1.wav"), read(folder / "sorin_cut_hit3.wav")
    draw = draw * np.exp(-np.maximum(0, np.arange(len(draw)) / SR - 0.16) * 9)[:, None]  # short: no long tones
    mix = np.zeros((int(LENGTH * SR), 2))
    g.add(mix, 0, played(draw, 0.62), 0.42)
    g.add(mix, 0, played(slide, 1.15), 0.40)
    n = int(HUSH * SR)
    t = np.arange(n) / SR
    g.add(mix, 0, side(rumble(n, 60, 260) * (t / HUSH) ** 1.3, 0), 0.07)
    for i, at in enumerate(CUTS):
        big = 1 if i in (0, 2, 5, 13) else 0.78
        g.add(mix, at + 0.035, side(bite(0.20, NOTE[i], 0.04, 1.1, i % 3), PAN[i]), 0.38 * big)
        g.add(mix, at, side(played(tear, NOTE[i] * 1.05), PAN[i]), 0.15 * big)
    mix[n:] *= np.exp(-np.arange(len(mix) - n) / SR * 30)[:, None]
    mix[int((BURST - 0.05) * SR):] = 0
    for i, (late, pan, note, low) in enumerate(((0, -0.6, 1.1, 0.82), (0.045, 0.6, 0.95, 0.9), (0.09, -0.2, 1.18, 0.75), (0.135, 0.3, 1.0, 0.86))):
        g.add(mix, BURST + late, side(bite(0.16, note, 0.045, 1, i % 2), pan), 0.50)
        g.add(mix, BURST + late, side(played(tear, low), pan), 0.18)
    # the last cut: bite, tear, weight, short dark steel
    g.add(mix, LAST, side(bite(0.9, 0.80, 0.10), 0), 1.0)
    g.add(mix, LAST + 0.022, side(bite(0.5, 0.66, 0.10, 0.7), 0.4), 0.55)
    g.add(mix, LAST + 0.05, side(bite(0.4, 0.9, 0.07, 0.8), -0.5), 0.40)
    g.add(mix, LAST, played(last_tear, 0.72), 0.62)
    n = int(1.1 * SR)
    t = np.arange(n) / SR
    boom = np.sin(2 * np.pi * np.cumsum(58 + 130 * np.exp(-t / 0.035)) / SR) * np.exp(-t / 0.20) + 0.5 * rumble(n, 110, 320) * np.exp(-t / 0.20)
    g.add(mix, LAST, side(np.tanh(1.6 * boom) * np.minimum(t / 0.002, 1) * np.minimum((1.1 - t) / 0.2, 1), 0), 0.60)
    g.add(mix, LAST - 0.01, played(draw, 0.60), 0.50)
    fade = int(0.3 * SR)
    mix[-fade:] *= np.linspace(1, 0, fade)[:, None]
    return mix


def ready():
    mix = np.zeros((int(0.9 * SR), 2))
    for i, note in enumerate((1.0, 1.498, 2.003)):
        t = g.times(0.7 - 0.06 * i)
        x = g.tone(np.full(len(t), g.BASE * 0.5 * note)) + 0.3 * g.tone(np.full(len(t), g.BASE * note))
        g.add(mix, 0.065 * i, x * np.exp(-t * 7) * np.minimum(1, t / 0.003) * np.minimum(1, (t[-1] - t) * 40), 0.3)
    return g.room(mix, 0.4, 0.2)


def main(folder):
    global rng
    rng = np.random.default_rng(77)  # fixed seed, and the call order matters: same files every time
    x = ultimate(folder) * STEEL_SCALE
    assert np.abs(x).max() < 1, "STEEL_SCALE is too high"
    g.save(folder / "sorin_ultimate.wav", x)
    g.rng = np.random.default_rng(31)
    x = ready()
    g.save(folder / "sorin_ult_ready.wav", x * 0.85 / np.abs(x).max())


if __name__ == "__main__":
    main(Path(sys.argv[1]))
