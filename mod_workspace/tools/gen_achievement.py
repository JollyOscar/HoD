#!/usr/bin/env python3
"""Synthesize the sound of an unlocked achievement: three quick bell notes and a fourth that rings.

Original sound made from sine waves; no game audio is used.
Usage: python gen_achievement.py OUTPUT.wav   (needs numpy)
"""
import sys
import wave

import numpy as np

SR = 44100
LENGTH = 1.5
NOTES = ((0.00, 74, 0.55), (0.075, 77, 0.6), (0.15, 81, 0.7), (0.24, 86, 1.0))  # D minor: start, MIDI note, loudness
PARTIALS = ((1.0, 1.0, 3.2), (2.0, 0.45, 4.5), (2.99, 0.30, 7.0), (4.2, 0.16, 11.0), (0.5, 0.35, 3.0))  # ratio, loudness, decay


def bell(note, seconds):
    t = np.arange(int(seconds * SR)) / SR
    hz = 440 * 2 ** ((note - 69) / 12)
    y = sum(gain * np.sin(2 * np.pi * hz * ratio * t) * np.exp(-t * decay) for ratio, gain, decay in PARTIALS)
    return y * np.minimum(1, t / 0.002)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = np.zeros((int(LENGTH * SR), 2))
    for i, (start, note, gain) in enumerate(NOTES):
        at, pan = int(start * SR), 0.18 * (-1) ** i
        y = bell(note, LENGTH - start)[:len(out) - at] * gain
        out[at:at + len(y), 0] += y * np.sqrt((1 - pan) / 2)
        out[at:at + len(y), 1] += y * np.sqrt((1 + pan) / 2)
    for delay, wet in ((0.031, 0.18), (0.067, 0.12), (0.113, 0.08)):  # a little room, the other side answers
        n = int(delay * SR)
        out[n:] += wet * out[:-n, ::-1]
    fade = int(0.3 * SR)
    out[-fade:] *= np.linspace(1, 0, fade)[:, None]
    out *= 0.7 / np.abs(out).max()
    with wave.open(sys.argv[1], "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((out * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    main()
