#!/usr/bin/env python3
"""Synthesize Sorin's sounds: the touch each of his swords adds to a slash (sorin_slash_<name>.wav), his
skills, the awakened form, and the taunt's sigh and club loop (sorin_<name>.wav).

Under a slash the game's own sword sound (SE_PL_ATK_SWORD) keeps playing and is the base; the layers start
with it and are quieter. Original sounds made from sine waves and noise; no game audio is used.
Usage: python gen_sorin_sounds.py OUTPUT_FOLDER [NAME...]   (needs numpy)
"""
import sys
import wave
import zlib
from pathlib import Path

import numpy as np

SR = 44100
HOP, WIN = 128, 512


class Maker:
    def __init__(self, name, seconds):
        self.rng = np.random.default_rng(zlib.crc32(name.encode()))  # each sword its own fixed noise
        self.mix = np.zeros((int(seconds * SR), 2))

    def add(self, x, gain=1.0, at=0.0, pan=0.0):
        i = int(at * SR)
        n = min(len(x), len(self.mix) - i)
        if n > 0:
            self.mix[i:i + n, 0] += x[:n] * gain * np.sqrt(1 - pan)
            self.mix[i:i + n, 1] += x[:n] * gain * np.sqrt(1 + pan)

    def paint(self, seconds, mask):
        """Noise shaped by mask(t, f): any moving whoosh, rip or hiss. Peak 1."""
        n = int(seconds * SR)
        x = np.concatenate([np.zeros(WIN), self.rng.standard_normal(n), np.zeros(WIN)])
        w = np.hanning(WIN + 1)[:-1]
        f = np.fft.rfftfreq(WIN, 1 / SR)
        out = np.zeros(len(x))
        for i in range(0, len(x) - WIN, HOP):
            t = (i - WIN / 2) / SR
            out[i:i + WIN] += np.fft.irfft(np.fft.rfft(x[i:i + WIN] * w) * mask(max(t, 0.0), f)) * w
        out = out[WIN:WIN + n]
        return out / (np.abs(out).max() + 1e-9)

    def whoosh(self, seconds, f0, f1, width, peak=0.3, sharp=2.0):
        """A band of air that moves from f0 to f1 Hz; loudest at `peak` of its length."""
        def mask(t, f):
            u = min(t / seconds, 1.0)
            c = f0 * (f1 / f0) ** u
            env = (u / peak) ** sharp if u < peak else ((1 - u) / (1 - peak)) ** sharp
            return env * np.exp(-0.5 * (np.log2(np.maximum(f, 20) / c) / width) ** 2)
        return self.paint(seconds, mask)

    def ring(self, seconds, freqs, decay, attack=0.002, bend=0.0):
        """Struck metal: partials that die faster the higher they are, each a slightly detuned pair."""
        t = np.arange(int(seconds * SR)) / SR
        out = np.zeros(len(t))
        for k, f in enumerate(freqs):
            d = decay * (freqs[0] / f) ** 0.6
            for det in (-1, 1):
                ff = f * (1 + det * self.rng.uniform(0.0006, 0.002)) * (1 + bend * np.exp(-t / 0.03))
                out += np.sin(2 * np.pi * np.cumsum(ff) / SR + self.rng.uniform(0, 6.28)) * np.exp(-t / d) / (1 + 0.6 * k)
        out *= np.minimum(t / attack, 1) * np.minimum((seconds - t) / 0.02, 1)
        return out / np.abs(out).max()

    def crackle(self, seconds, count, lo, hi, length, early=2.0):
        """Tiny snaps (ice, embers, sparks), thickest at the start when early > 1."""
        out = np.zeros(int(seconds * SR))
        for _ in range(count):
            i = int(self.rng.random() ** early * (len(out) - 1))
            f = lo * (hi / lo) ** self.rng.random()
            n = int(length * self.rng.uniform(0.4, 1.6) * SR)
            t = np.arange(n) / SR
            g = np.exp(-t / (length / 4)) * (0.5 * np.sin(2 * np.pi * f * t) + 0.5 * self.rng.standard_normal(n))
            g *= self.rng.uniform(0.2, 1.0)
            m = min(n, len(out) - i)
            out[i:i + m] += g[:m]
        return out / (np.abs(out).max() + 1e-9)

    def thump(self, seconds, f0, f1, decay):
        t = np.arange(int(seconds * SR)) / SR
        f = f1 + (f0 - f1) * np.exp(-t / 0.025)
        return np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / decay) * np.minimum(t / 0.004, 1)


STEEL = (1.0, 2.76, 5.4, 8.9)  # a free bar, the bright inharmonic ring of a blade


def bar(f, n=4):
    return [f * r for r in STEEL[:n] if f * r < 15000]


# ---- one function per sword -------------------------------------------------------------------
def threadbare(m, up=0):  # worn: loose fittings rattle, hardly any ring
    m.add(m.whoosh(0.16, 2600, 900, 0.7), 0.35)
    for i, at in enumerate((0.055, 0.083, 0.104)):
        m.add(m.ring(0.06, bar(2100 + 170 * i, 3), 0.012), 0.38 - 0.09 * i, at, 0.2)


def ashen(m, up=0):  # a reed: thin, whistling air and falling ash
    m.add(m.whoosh(0.24, 1500, 3100, 0.09, 0.35), 0.55)
    m.add(m.whoosh(0.30, 5200, 2600, 0.6, 0.3), 0.3, 0.02)


def widow(m, up=0):  # one muffled stroke of a clock
    m.add(m.whoosh(0.16, 3000, 1100, 0.6), 0.25)
    m.add(m.ring(0.75, [523, 627, 1046, 1568, 2510], 0.26, 0.006), 0.42, 0.03)


def courtesy(m, up=0):  # cold: a glassy ting, frost creeping after the cut
    m.add(m.ring(0.35, [3520 - 400 * up, 5870 - 500 * up, 9300], 0.09), 0.34, 0.02, 0.15)
    m.add(m.crackle(0.38 + 0.12 * up, 46 + 24 * up, 3500, 11000, 0.006), 0.6, 0.05, -0.15)
    m.add(m.whoosh(0.34, 9000, 5200, 0.4, 0.2), 0.22, 0.03)
    if up:
        m.add(m.thump(0.2, 210, 95, 0.05), 0.4, 0.01)


def argument(m, up=0):  # a rough rip with embers in its wake
    rip = m.whoosh(0.2, 900, 330, 0.55, 0.25)
    t = np.arange(len(rip)) / SR
    m.add(rip * (0.55 + 0.45 * np.sign(np.sin(2 * np.pi * 74 * t))), 0.7)
    m.add(m.crackle(0.42, 26 + 16 * up, 1100, 5200, 0.009, 1.3), 0.5, 0.06)
    if up:
        m.add(m.whoosh(0.42, 420, 1300, 0.75, 0.25), 0.6, 0.03)


def valcrest(m, up=0):  # the heirloom: a clean, noble ring that gets fuller with each version
    m.add(m.whoosh(0.18, 3800, 1700, 0.5), 0.28)
    m.add(m.ring(0.6 + 0.12 * up, bar(1175), 0.17 + 0.04 * up), 0.42, 0.015, -0.1)
    m.add(m.ring(0.6 + 0.12 * up, bar(1760, 3), 0.14 + 0.04 * up), 0.2 + 0.06 * up, 0.03, 0.2)
    if up > 1:
        m.add(m.ring(0.7, bar(587, 3), 0.24), 0.26, 0.01)


def murasame(m, up=0):  # dew: a wet hiss, then drops shaken off the blade
    m.add(m.whoosh(0.26, 7000, 2400, 0.45, 0.2), 0.4)
    for i in range(4 + 2 * up):
        n = 0.05
        t = np.arange(int(n * SR)) / SR
        f = m.rng.uniform(1100, 2300) * (1 + 9 * t)
        drop = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / 0.011) * np.minimum(t / 0.001, 1)
        m.add(drop, m.rng.uniform(0.2, 0.5), 0.07 + 0.05 * i + m.rng.uniform(0, 0.03), m.rng.uniform(-0.5, 0.5))


def onimaru(m, up=0):  # a small temple bell under a breath of light
    f = 880 / (1 + 0.12 * up)
    m.add(m.ring(0.8, [f, 2.0 * f, 2.4 * f, 3.01 * f, 4.5 * f], 0.24, 0.004), 0.42, 0.02)
    m.add(m.whoosh(0.5, 3600, 6400, 0.3, 0.45), 0.2, 0.03)


def dojigiri(m, up=0):  # an ogre's weight behind a plain edge
    m.add(m.thump(0.3, 190, 62 - 6 * up, 0.085), 0.8)
    growl = m.whoosh(0.28, 420, 170, 0.5, 0.2)
    t = np.arange(len(growl)) / SR
    m.add(growl * (0.6 + 0.4 * np.sin(2 * np.pi * 43 * t)), 0.7, 0.01)
    m.add(m.ring(0.2, bar(760, 3), 0.045), 0.2, 0.02)


def kusanagi(m, up=0):  # storm: a snap of current, stuttering out, in a gust
    n = int((0.22 + 0.06 * up) * SR)
    t = np.arange(n) / SR
    gate = np.repeat(m.rng.random(n // 260 + 1) ** 2, 260)[:n]
    buzz = np.sign(np.sin(2 * np.pi * 118 * t)) * 0.4 + m.rng.standard_normal(n) * 0.6
    spec = np.fft.rfft(buzz * gate * np.exp(-t / 0.075))
    f = np.fft.rfftfreq(n, 1 / SR)
    zap = np.fft.irfft(spec * (f / 1800) ** 2 / (1 + (f / 1800) ** 2) / (1 + (f / 9500) ** 4), n)
    m.add(zap / np.abs(zap).max(), 0.6, 0.015, 0.1)
    m.add(m.crackle(0.05, 10, 3000, 9000, 0.004), 0.5, 0.005)
    m.add(m.whoosh(0.4, 500, 1500, 0.5, 0.4), 0.4)


def starless(m, up=0):  # the air is pulled in, then silence with a few stars in it
    pull = m.whoosh(0.2, 300, 2400, 0.4, 0.92, 2.5)
    m.add(pull, 0.5)
    m.add(m.thump(0.3, 120, 58, 0.07), 0.38, 0.17)
    for i, f in enumerate((4186, 5588, 6272)):
        m.add(m.ring(0.36, [f, f * 1.5], 0.1, 0.03), 0.09, 0.2 + 0.055 * i, (-0.6, 0.6, 0.1)[i])
    m.add(m.whoosh(0.45, 700, 240, 0.35, 0.1), 0.3 + 0.05 * up, 0.18)


def bokken(m, up=0):  # hard wood: a low swish and a dry knock
    m.add(m.whoosh(0.2, 1100, 420, 0.6), 0.6)
    m.add(m.ring(0.09, [410, 1130, 2050], 0.02, 0.001), 0.4, 0.05)


def iron(m, up=0):  # no edge: a heavy bar through the air, a dull clank, no ring
    m.add(m.whoosh(0.26, 620, 210, 0.6, 0.35), 0.8)
    m.add(m.thump(0.22, 150, 58 - 5 * up, 0.06), 0.6, 0.03)
    m.add(m.ring(0.16, [297, 713, 1190, 1874], 0.035, 0.001), 0.42, 0.05)


def yamato(m, up=0):  # the thinnest edge of all: a second cut inside the first, and a long high note
    m.add(m.whoosh(0.09, 8500, 3600, 0.4, 0.2), 0.55)
    m.add(m.whoosh(0.10, 9500, 4200, 0.4, 0.2), 0.45, 0.07, 0.3)
    m.add(m.ring(0.85, bar(2349, 3), 0.27), 0.3, 0.02)


# ---- his skills -------------------------------------------------------------------------------
def ready(m, up=0):  # the charge is full: a pin of light on the guard
    m.add(m.ring(0.4, [4699, 7040, 9390], 0.11, 0.004), 0.5)
    m.add(m.whoosh(0.12, 5000, 9000, 0.4, 0.8), 0.2)


def click(m, at, gain=1.0):  # the guard meets the mouth of the sheath
    for late, f, g in ((0.0, 1500, 0.55), (0.012, 940, 0.8)):
        m.add(m.ring(0.12, [f, f * 1.83, f * 3.1], 0.014, 0.0006), g * gain, at + late)
    m.add(m.thump(0.09, 260, 130, 0.02), 0.5 * gain, at + 0.01)


def sheathe(m, up=0):  # steel slides home, then the guard clicks shut (he bows his head on tick 20)
    slide = m.whoosh(0.30, 2300, 4300, 0.35, 0.75, 1.3)
    t = np.arange(len(slide)) / SR
    m.add(slide * (0.75 + 0.25 * np.sin(2 * np.pi * 95 * t)), 0.4, 0.02)
    click(m, 0.325)


def dash(m, up=0):  # gone in a gust, one long cut on arrival
    m.add(m.whoosh(0.26, 2100, 320, 0.7, 0.1), 0.8)
    m.add(m.whoosh(0.22, 7600, 1500, 0.5, 0.15), 0.6)
    m.add(m.ring(0.5, bar(1320, 3), 0.13), 0.2, 0.01)
    click(m, 0.233, 0.45)  # when the hits land


def far(m, up=0):  # space is cut open somewhere else: a reversed breath, then thin cuts
    m.add(m.whoosh(0.16, 900, 5200, 0.4, 0.95, 2.6), 0.5)
    for i, at in enumerate((0.15, 0.22, 0.29)):
        m.add(m.whoosh(0.1, 9000 - 900 * i, 3000, 0.4, 0.12), 0.55, at, (-0.5, 0.5, 0.0)[i])
        m.add(m.ring(0.3, [2637 - 260 * i, 5010 - 300 * i], 0.05), 0.16, at, (0.5, -0.5, 0.0)[i])
    m.add(m.thump(0.25, 150, 60, 0.06), 0.4, 0.2)
    click(m, 0.433, 0.3)


def blades(m, up=0):  # they appear one after the other around him
    for i, f in enumerate((1568, 1865, 2093, 2489, 2794, 3136)):
        m.add(m.ring(0.55, [f, f * 2.76], 0.16, 0.012), 0.2, 0.045 * i, (-0.6, 0.6, -0.3, 0.3, -0.1, 0.1)[i])
    m.add(m.whoosh(0.6, 1400, 4200, 0.35, 0.4), 0.3)


def shot(m, up=0):  # one blade leaves
    m.add(m.whoosh(0.18, 6500, 2100, 0.35, 0.12), 0.7)
    m.add(m.ring(0.25, [3136, 6200], 0.05), 0.18)


BURST = 17 / 60  # when he throws his arms out in the awakening animation


def soft(x, drive):
    return np.tanh(x * drive) / np.tanh(drive)


def lowpass(x, hz, circular=False):
    """Gentle low-pass; circular = for loops."""
    n = len(x) if circular else 2 * len(x)
    f = np.fft.rfftfreq(n, 1 / SR)
    return np.fft.irfft(np.fft.rfft(x, n, axis=0).T / np.sqrt(1 + (f / hz) ** 4), n).T[:len(x)]


def awaken(m, up=0):  # everything is drawn in, breaks out, and catches fire
    n = int(BURST * SR)
    t = np.arange(n) / SR
    u = t / BURST
    tone = sum(np.sign(np.sin(2 * np.pi * np.cumsum(f0 * 2 ** (2.6 * u ** 1.6)) / SR)) for f0 in (62, 62.9, 93.4))
    m.add(lowpass(tone, 2600) / 3 * u ** 1.7, 0.5)
    m.add(m.whoosh(BURST, 260, 5200, 0.8, 0.97, 2.2), 0.9)
    m.add(m.crackle(BURST, 34, 1500, 8000, 0.006, 0.5), 0.45)
    # the burst: a drop into the lowest octave under a wall of air
    long = int(1.5 * SR)
    t = np.arange(long) / SR
    drop = np.sin(2 * np.pi * np.cumsum(36 + 120 * np.exp(-t / 0.07)) / SR) * np.exp(-t / 0.36) * np.minimum(t / 0.002, 1)
    drop *= np.minimum((1.5 - t) / 0.4, 1)
    m.add(soft(drop, 2.4), 0.85, BURST)
    m.add(m.thump(0.25, 320, 90, 0.05), 0.9, BURST)

    def blast(tt, f):
        low = np.exp(-tt / 0.42) * np.exp(-0.5 * (np.log2(np.maximum(f, 20) / 260) / 1.2) ** 2)
        high = np.exp(-tt / 0.16) * np.exp(-0.5 * (np.log2(np.maximum(f, 20) / 2200) / 1.3) ** 2)
        return low + 0.9 * high
    for pan in (-0.8, 0.8):
        m.add(soft(m.paint(1.6, blast), 2.6), 0.95, BURST, pan)
    # and the flame it leaves behind, handing over to the aura loop
    for pan in (-0.7, 0.7):
        m.add(m.paint(1.9, lambda tt, f: flame(tt, f) * min(tt / 0.15, 1) * np.exp(-tt / 1.1)), 1.0, BURST + 0.05, pan)
    m.add(m.crackle(1.5, 90, 900, 9000, 0.010, 1.7), 0.75, BURST, 0.4)
    m.add(m.crackle(1.5, 90, 700, 7000, 0.013, 1.7), 0.75, BURST + 0.02, -0.4)
    m.mix = soft(m.mix / 1.6, 1.8)


def flame(t, f):
    """Roaring fire: low air that flaps about eleven times a second, and a hiss above it."""
    flap = 0.72 + 0.28 * np.sin(2 * np.pi * 11 * t) * np.sin(2 * np.pi * 2.75 * t + 1)
    low = np.exp(-0.5 * (np.log2(np.maximum(f, 20) / 230) / 0.9) ** 2)
    return flap * low + 0.13 * np.exp(-0.5 * (np.log2(np.maximum(f, 20) / 3400) / 0.7) ** 2)


def awaken_end(m, up=0):  # the fire is blown out
    m.add(m.whoosh(0.7, 1700, 160, 0.8, 0.12, 1.2), 0.9)
    m.add(m.thump(0.4, 110, 46, 0.12), 0.5)
    m.add(m.crackle(0.5, 22, 900, 5000, 0.009, 1.6), 0.35, 0.05)


def seamless(m, x, seconds):
    """Folds what runs past the end of a loop back over its start, at even loudness."""
    n, k = int(seconds * SR), len(x) - int(seconds * SR)
    w = np.linspace(0, np.pi / 2, k)
    out = x[:n].copy()
    out[:k] = x[:k] * np.sin(w) + x[n:n + k] * np.cos(w)
    return out


AURA = 4.0


def aura(m, up=0):  # loop: the fire around him while he is awakened
    for pan in (-0.8, 0.8):
        m.add(seamless(m, m.paint(AURA + 0.5, flame), AURA), 0.8, 0, pan)
        m.add(m.crackle(AURA - 0.06, 60, 900, 8000, 0.010, 1.0), 0.5, 0, pan)
    t = np.arange(int(AURA * SR)) / SR
    m.add(np.sin(2 * np.pi * 52 * t) * (0.7 + 0.3 * np.sin(2 * np.pi * 1.5 * t)), 0.22)


# ---- the taunt --------------------------------------------------------------------------------
def sigh(m, up=0):  # a light sigh: breath through an open mouth that closes, hardly any voice
    seconds = 1.0
    track = lambda t, a, b: a + (b - a) * min(t / 0.8, 1.0)

    def mask(t, f):
        u = t / seconds
        env = min(u / 0.13, 1.0) ** 1.4 * max(1 - u, 0) ** 1.5
        out = np.zeros(len(f))
        for (a, b), width, g in (((680, 430), 130, 1.0), ((1230, 1010), 170, 0.62), ((2550, 2380), 260, 0.34), ((3500, 3300), 420, 0.16)):
            out += g / (1 + ((f - track(t, a, b)) / width) ** 2)
        return env * (out + 0.05) * (f / (f + 180)) / (1 + (f / 5200) ** 4)
    breath = m.paint(seconds, mask)
    n = int(seconds * SR)
    t = np.arange(n) / SR
    drift = np.interp(np.arange(n), np.arange(n // 900 + 2) * 900, m.rng.standard_normal(n // 900 + 2) * 0.012)
    phase = np.cumsum((112 - 30 * t) * (1 + drift)) / SR % 1.0
    glottis = np.where(phase < 0.6, np.sin(np.pi * phase / 0.6) ** 2, 0.0) - 0.3
    voiced = np.zeros(n)
    for f, bw, g in ((560, 90, 1.0), (1120, 120, 0.4), (2450, 200, 0.12)):
        k = np.arange(int(0.03 * SR)) / SR
        voiced += np.convolve(glottis, np.sin(2 * np.pi * f * k) * np.exp(-np.pi * bw * k), "full")[:n] * g
    voiced *= np.minimum(t / 0.16, 1) ** 2 * np.exp(-(t / 0.34) ** 2)
    m.add(breath, 0.8)
    m.add(voiced / np.abs(voiced).max(), 0.2)


# The ghost's dance (sorin_ghost.bin) is 129 ticks long: one bar of four beats, 111.6 BPM. His arms sway on
# beats 1 and 2, he spins into beat 3, points up on it (tick 64), and shuffles from beat 4 (tick 94) on.
DANCE = 129 / 60
BEAT = DANCE / 4
BARS = 4


def club(m, up=0):  # loop: original deep house, four bars = four dances
    total = len(m.mix)
    drums, music = np.zeros((total, 2)), np.zeros((total, 2))

    def put(to, x, gain, beat, pan=0.0):  # tails wrap round to the start
        at = (int(round(beat * BEAT * SR)) + np.arange(len(x))) % total
        np.add.at(to, at, np.outer(x * gain, [np.sqrt(1 - pan), np.sqrt(1 + pan)]))

    kt = np.arange(int(0.34 * SR)) / SR
    kick = soft(np.sin(2 * np.pi * np.cumsum(47 + 135 * np.exp(-kt / 0.028)) / SR) * np.exp(-kt / 0.13), 1.8)
    kick *= np.minimum((0.34 - kt) / 0.03, 1)
    hat = lambda s: m.paint(s, lambda t, f: np.exp(-t / (s / 3)) * (f > 6500))
    clap = m.paint(0.22, lambda t, f: (np.exp(-t / 0.05) + 0.6 * (t % 0.011 < 0.004) * (t < 0.03))
                   * np.exp(-0.5 * (np.log2(np.maximum(f, 20) / 1500) / 0.7) ** 2))
    midi = lambda n: 440 * 2 ** ((n - 69) / 12)

    def bass(note, s):
        t = np.arange(int(s * SR)) / SR
        x = sum(np.sin(2 * np.pi * midi(note) * k * t) / k * np.exp(-t * k * 3.2) for k in range(1, 7))
        return x * np.minimum(t / 0.004, 1) * np.minimum((s - t) / 0.02, 1)

    def stab(notes, s, bright):
        t = np.arange(int(s * SR)) / SR
        x = np.zeros(len(t))
        for n in notes:
            for det in (-0.004, 0.0, 0.005):
                for k in range(1, 9):
                    x += np.sin(2 * np.pi * midi(n) * (1 + det) * k * t + 1.7 * k + 50 * det) / k * np.exp(-t * (2.5 + k * bright))
        return x / len(notes) / 3 * np.minimum(t / 0.006, 1) * np.minimum((s - t) / 0.05, 1)

    # Am9 | Fmaj7 | Dm9 | Em7: bass notes on the offbeats, chords pushed ahead of the beat
    chords = ((33, (57, 60, 64, 71)), (29, (57, 60, 64, 65)), (38, (57, 60, 64, 65)), (28, (55, 59, 62, 64)))
    for b, (root, chord) in enumerate(chords):
        o = 4 * b
        for q in range(4):
            put(drums, kick, 1.0, o + q)
            put(drums, hat(0.13), 0.20, o + q + 0.5, 0.15)
            for s in (0.27, 0.77):  # a little swing
                put(drums, hat(0.045), 0.07, o + q + s, -0.3)
        for q in (1, 3):
            put(drums, clap, 0.42, o + q)
        for q in (3.25, 3.5, 3.75):  # his feet
            put(drums, hat(0.05), 0.15, o + q, 0.4)
        for q, n, s in ((0.5, 0, 0.2), (1.5, 0, 0.2), (1.77, 12, 0.1), (2.5, 7, 0.2), (3.5, 12, 0.18), (3.77, 10, 0.1)):
            put(music, bass(root + n, s), 0.55, o + q)
        put(music, stab(chord, 0.42, 1.5), 1.0, o + 0.77, -0.25)
        put(music, stab(chord, 0.30, 2.2), 0.75, o + 1.5, 0.25)
        put(music, stab([n + 12 for n in chord], 0.8, 0.8), 1.1, o + 2, 0.1)  # the finger goes up
        put(music, m.whoosh(0.5 * BEAT * 1.0, 700, 5200, 0.5, 0.97, 1.8), 0.24, o + 1.5)  # the spin
    pump = np.minimum((np.arange(total) / SR % BEAT) / (0.55 * BEAT), 1) ** 1.3  # the music ducks under every kick
    m.mix += drums * 0.75 + music * (0.25 + 0.75 * pump)[:, None]
    m.mix = lowpass(m.mix, 5200, True)  # heard from the next room


# name: (recipe, version, seconds)
SOUNDS = {
    "ready": (ready, 0, 0.42), "sheathe": (sheathe, 0, 0.5), "dash": (dash, 0, 0.6), "far": (far, 0, 0.65),
    "blades": (blades, 0, 0.85), "shot": (shot, 0, 0.28), "awaken": (awaken, 0, 2.3), "awaken_end": (awaken_end, 0, 0.75),
    "aura_loop": (aura, 0, AURA), "sigh": (sigh, 0, 1.0), "club_loop": (club, 0, DANCE * BARS),
}
SWORDS = {
    "threadbare": (threadbare, 0, 0.25), "ashen": (ashen, 0, 0.36), "widow": (widow, 0, 0.8),
    "courtesy": (courtesy, 0, 0.5), "courtesy1": (courtesy, 1, 0.6),
    "argument": (argument, 0, 0.52), "argument1": (argument, 1, 0.55),
    "valcrest": (valcrest, 0, 0.65), "valcrest1": (valcrest, 1, 0.75), "valcrest2": (valcrest, 2, 0.9),
    "murasame": (murasame, 0, 0.4), "murasame1": (murasame, 1, 0.5), "murasame2": (murasame, 2, 0.6),
    "onimaru": (onimaru, 0, 0.85), "onimaru1": (onimaru, 1, 0.85), "onimaru2": (onimaru, 2, 0.85),
    "dojigiri": (dojigiri, 0, 0.35), "dojigiri1": (dojigiri, 1, 0.35), "dojigiri2": (dojigiri, 2, 0.35),
    "kusanagi": (kusanagi, 0, 0.45), "kusanagi1": (kusanagi, 1, 0.45), "kusanagi2": (kusanagi, 2, 0.45),
    "starless": (starless, 0, 0.7), "starless1": (starless, 1, 0.7), "starless2": (starless, 2, 0.7),
    "bokken": (bokken, 0, 0.25), "iron": (iron, 0, 0.32), "iron1": (iron, 1, 0.32), "iron2": (iron, 2, 0.32),
    "yamato": (yamato, 0, 0.9),
}


def make(name):
    global SR
    SR = 48000 if name.endswith("_loop") else 44100  # loops at the player's own rate: resampling would open the seam
    recipe, version, seconds = SOUNDS.get(name) or SWORDS[name]
    m = Maker(name, seconds)
    recipe(m, version)
    x = m.mix
    if not name.endswith("_loop"):
        x = x * np.minimum((len(x) - np.arange(len(x))) / (0.02 * SR), 1)[:, None]
    return x / np.abs(x).max() * 0.8


def main():
    out = Path(sys.argv[1])
    for name in sys.argv[2:] or [*SWORDS, *SOUNDS]:
        pcm = (make(name) * 32767).astype("<i2")
        with wave.open(str(out / f"sorin_{'slash_' if name in SWORDS else ''}{name}.wav"), "wb") as w:
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes(pcm.tobytes())


if __name__ == "__main__":
    main()
