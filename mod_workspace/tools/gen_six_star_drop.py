#!/usr/bin/env python3
"""Synthesize the 6-star drop chime: a harpsichord run into two pipe organ chords and a church bell.

Original sound made from sine waves and noise; no game audio is used.
Usage: python gen_six_star_drop.py OUTPUT.wav   (needs numpy)
"""
import sys
import wave

import numpy as np

SR = 44100
LENGTH = 2.7
rng = np.random.default_rng(6)  # fixed seed, and the call order matters: same file every time


def hz(note):
    return 440 * 2 ** ((note - 69) / 12)


def times(seconds):
    return np.arange(int(seconds * SR)) / SR


def noise(n):
    return rng.standard_normal(n)


def envelope(n, attack, release):
    env = np.ones(n)
    a, r = max(1, int(attack * SR)), min(n, int(release * SR))
    env[:a] *= np.linspace(0, 1, a)[:n]
    env[n - r:] *= np.linspace(1, 0, r) ** 1.5
    return env


def bandpass(x, lo, hi):
    spec = np.fft.rfft(x)
    q = np.fft.rfftfreq(len(x), 1 / SR)
    spec *= 1 / (1 + (q / hi) ** 6)
    spec *= (q / lo) ** 4 / (1 + (q / lo) ** 4)
    return np.fft.irfft(spec, len(x))


class Mix:
    """Music and drums on separate buses; the music ducks under each drum hit."""

    def __init__(self, seconds):
        self.music = np.zeros((int(seconds * SR), 2))
        self.drums = np.zeros_like(self.music)
        self.ducks = []

    def add(self, at, x, gain=1.0, pan=0.0):
        i = int(at * SR)
        n = min(len(x), len(self.music) - i)
        if n > 0:
            self.music[i:i + n, 0] += x[:n] * gain * np.sqrt((1 - pan) / 2)
            self.music[i:i + n, 1] += x[:n] * gain * np.sqrt((1 + pan) / 2)

    def render(self):
        b = reverb(self.music)
        b /= np.percentile(np.abs(b), 99.5)
        duck = np.ones(len(b))
        for start, gain in self.ducks:
            t = np.arange(len(b) - start) / SR
            duck[start:] *= 1 - 0.72 * min(1, gain) * np.exp(-t * 17)
        b = np.tanh((b * duck[:, None] * 0.62 + self.drums) * 1.25)
        fade = int(0.55 * SR)
        b[-fade:] *= np.linspace(1, 0, fade)[:, None] ** 1.3
        return b * (0.7 / np.abs(b).max())


def reverb(x, seconds=1.0, wet=0.15):
    n = int(seconds * SR)
    size = len(x) + n
    out = x.copy()
    for c in (0, 1):
        ir = bandpass(noise(n) * np.exp(-times(seconds) * 6), 250, 7500)
        ir /= np.sqrt((ir ** 2).sum())
        out[:, c] += wet * np.fft.irfft(np.fft.rfft(x[:, c], size) * np.fft.rfft(ir, size), size)[:len(x)]
    return out


def drum(mix, at, gain, big=False):
    t = times(0.42 if big else 0.2)
    kick = np.tanh(4 * np.sin(2 * np.pi * np.cumsum(46 + 260 * np.exp(-t * 38)) / SR)) * np.exp(-t * (7 if big else 15))
    n = noise(len(t))
    snare = bandpass(n, 900, 9000) * np.exp(-t * (17 if big else 30))
    click = bandpass(n, 2500, 16000) * np.exp(-t * 220)
    y = (kick + snare * 0.42 + click * 0.9) * gain
    i = int(at * SR)
    k = min(len(y), len(mix.drums) - i)
    mix.drums[i:i + k] += y[:k, None] * 0.75
    mix.ducks.append((i, gain * (1 if big else 0.7)))


def boom(mix, at, gain, seconds):
    t = times(seconds)
    phase = np.cumsum(38 + 130 * np.exp(-t * 16)) / SR
    mix.add(at, np.tanh(2 * np.sin(2 * np.pi * phase)) * np.exp(-t * 3.6), gain)
    mix.add(at, bandpass(noise(int(0.12 * SR)), 300, 5000) * np.exp(-times(0.12) * 40), gain * 0.6)


def crash(mix, at, gain, seconds):
    for pan in (-0.8, 0.8):
        n = noise(int(seconds * SR))
        mix.add(at, bandpass(n, 3500, 14000) * np.exp(-times(seconds) * 2.3), gain, pan)


def harpsichord(mix, at, note, gain, seconds, pan=0.0):
    t = times(seconds)
    y = sum(np.sin(2 * np.pi * hz(note) * k * (1 + 0.00015 * k * k) * t) * np.exp(-t * (4 + k * 0.9)) / k ** 0.55
            for k in range(1, min(22, int(15000 / hz(note))) + 1))
    y += 0.5 * np.sin(2 * np.pi * hz(note + 12) * t) * np.exp(-t * 7)
    pluck = bandpass(noise(len(t)), 2500, 9000) * np.exp(-t * 260)
    mix.add(at, (y * 0.45 + pluck * 0.35) * envelope(len(t), 0.0008, 0.08), gain, pan)


def organ(mix, at, notes, seconds, gain):
    t = times(seconds)
    ranks = ((0.5, 0.8), (1, 1), (2, 0.75), (3, 0.45), (4, 0.5), (6, 0.25), (8, 0.22))
    for j, note in enumerate(notes):
        y = np.zeros(len(t))
        for ratio, amp in ranks:
            q = hz(note) * ratio
            if q >= 12000:
                continue
            for detune in (-0.7, 0.8):
                y += amp * np.sin(2 * np.pi * (q * (1 + detune * 0.0011)) * t + ratio * detune)
                y += 0.18 * amp * np.sin(4 * np.pi * q * t) * (q < 6000)
        y *= 1 + 0.035 * np.sin(2 * np.pi * 6.2 * t)
        chiff = bandpass(noise(len(t)), 800, 5000) * np.exp(-t * 45) * 0.8
        mix.add(at, (y + chiff) * envelope(len(t), 0.012, min(0.35, seconds * 0.4)), gain, (-1) ** j * 0.45)


def church_bell(mix, at, note, gain, seconds):
    t = times(seconds)
    partials = ((0.5, 0.55, 1.5), (1, 1, 2), (1.19, 0.45, 2.6), (1.5, 0.35, 3), (2, 0.6, 3.4),
                (2.74, 0.4, 5), (3.76, 0.25, 8), (5.4, 0.2, 14))
    y = sum(a * np.sin(2 * np.pi * hz(note) * r * t + r) * np.exp(-t * k) for r, a, k in partials)
    mix.add(at, y * envelope(len(t), 0.0015, 0.4), gain)


def chime():
    mix = Mix(LENGTH)
    run = (62, 65, 69, 74, 72, 69, 73, 76, 79, 81)  # D minor
    for i, note in enumerate(run):
        harpsichord(mix, i * 0.052, note, 0.42, 0.45, (-1) ** i * 0.3)
        harpsichord(mix, i * 0.052, note - 12, 0.22, 0.4)
    first = len(run) * 0.052 + 0.05
    organ(mix, first, (45, 57, 61, 64, 69), 0.20, 0.075)
    drum(mix, first, 0.85)
    final = first + 0.24
    organ(mix, final, (38, 50, 57, 62, 65, 69, 74), 1.35, 0.07)
    drum(mix, final, 1.3, big=True)
    boom(mix, final, 0.7, 1.0)
    church_bell(mix, final, 62, 0.5, 1.7)
    crash(mix, final, 0.16, 1.1)
    for i, note in enumerate((86, 81, 77, 81, 86, 89)):
        harpsichord(mix, first + 0.34 + i * 0.075, note, 0.3, 0.6, (-1) ** i * 0.5)
    return mix.render()


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with wave.open(sys.argv[1], "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((chime() * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    main()
