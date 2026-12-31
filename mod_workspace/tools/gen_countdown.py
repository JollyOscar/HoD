#!/usr/bin/env python3
"""Makes what the lobby countdown (src/lobby_countdown.cpp) needs next to its ten pictures in mod_assets/countdown:

letters.bin    the letters of the two typefaces lying there (Jacquard 24 and 12, OFL), as 1-bit pictures
glow.png       the glow round the banner: red channel = the wide one, green = the tight one (110 x 440 banner, 70 round it, at half size)
bell.wav       a church bell for its start, tick.wav a clock's tick for the last three seconds: made from sine waves and noise

Usage: python gen_countdown.py   (needs numpy and Pillow)
"""
import struct
import wave
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = Path(__file__).resolve().parents[1] / "mod_assets" / "countdown"
SR = 44100
FONTS = (("jacquard-24.ttf", 43), ("jacquard-12.ttf", 20))
CHARS = [*range(0x20, 0x7F), *range(0xA1, 0x180), 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2026]


def letters() -> bytes:
    out = b"HCL1"
    for name, px in FONTS:
        font = ImageFont.truetype(str(HERE / name), px, layout_engine=ImageFont.Layout.BASIC)

        large = ImageFont.truetype(str(HERE / name), px * 64, layout_engine=ImageFont.Layout.BASIC)  # its steps are not rounded to pixels

        def draw(ch):
            im = Image.new("1", (120, 120), 0)
            d = ImageDraw.Draw(im)
            d.fontmode = "1"
            d.text((30, 70), ch, font=font, fill=1, anchor="ls")
            return im
        missing = draw("\U000F1234").tobytes()
        glyphs = []
        for code in CHARS:
            im = draw(chr(code))
            if im.tobytes() == missing:
                continue
            box = im.getbbox() or (30, 70, 30, 70)
            bits = im.crop(box) if box[2] > box[0] else None
            step = int(round(large.getlength(chr(code))))  # in 1/64 pixels
            w, h = box[2] - box[0], box[3] - box[1]
            glyphs.append(struct.pack("<IbbBBH", code, box[0] - 30, box[1] - 70, w, h, step) + (bits.tobytes() if bits else b""))
        out += struct.pack("<H", len(glyphs)) + b"".join(glyphs)
        print(name, len(glyphs), "letters")
    return out


def glow() -> Image.Image:
    banner = Image.open(HERE / "countdown-08.png").convert("RGBA").getchannel("A")
    size, pad = (440, 110), 70
    small = banner.resize((344 * 8, 86 * 8), 0).resize(size, Image.Resampling.BOX)
    mask = Image.new("L", (size[0] + 2 * pad, size[1] + 2 * pad), 0)
    mask.paste(small, (pad, pad))
    parts = [mask.filter(ImageFilter.MaxFilter(grow)).filter(ImageFilter.GaussianBlur(blur)).point(lambda v, s=strength: min(255, int(v * s * 1.25)))
             for blur, grow, strength in ((22, 9, 1.0), (7, 5, 0.95))]
    both = Image.merge("RGBA", (*parts, Image.new("L", mask.size, 0), Image.new("L", mask.size, 255)))
    return both.resize((mask.width // 2, mask.height // 2), Image.Resampling.BOX)


def save(name, x, peak):
    x = x / np.abs(x).max() * peak
    with wave.open(str(HERE / name), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(SR)
        f.writeframes((x * 32767).astype("<i2").tobytes())


def bell():
    """One stroke of a church bell in G: the partials bells are tuned to (hum, prime, minor third, fifth, nominal) and the bright ones of the
    stroke above them. Each is a close pair of tones, as no casting is quite round: that is the slow beating of the ring."""
    t = np.arange(int(6.0 * SR)) / SR
    rng = np.random.default_rng(10)
    x = np.zeros_like(t)
    #        ratio  loud  rings for (s)  beats a second
    partials = ((0.5, .42, 3.4, .35), (1, .60, 2.3, .55), (1.189, .62, 2.0, .8), (1.498, .22, 1.2, .9), (2, 1.0, 1.35, 1.1), (2.51, .30, .75, 1.6),
                (2.66, .24, .65, 1.9), (3.01, .50, .70, 1.7), (4.16, .42, .45, 2.3), (5.43, .30, .28, 3.1), (6.79, .22, .18, 3.7), (8.21, .16, .12, 4.3), (9.7, .10, .08, 5.0))
    for ratio, loud, ring, beat in partials:
        f = 196.0 * ratio
        for part, off in ((.62, -beat / 2), (.38, beat / 2)):
            x += loud * part * np.sin(2 * np.pi * (f + off) * t + rng.uniform(0, 2 * np.pi)) * np.exp(-t / ring)
    clapper = rng.standard_normal(len(t)) * np.exp(-t / 0.006)
    x += 0.5 * np.convolve(clapper, np.hanning(9) / 4, "same")
    dry = x * np.minimum(1, t / 0.0015)
    # The tower and the square below it
    room = rng.standard_normal(int(1.6 * SR)) * np.exp(-np.arange(int(1.6 * SR)) / SR / 0.45)
    room = np.convolve(room, np.hanning(25) / 12, "same")
    n = len(dry) + len(room)
    wet = np.fft.irfft(np.fft.rfft(dry, n) * np.fft.rfft(room, n), n)[:len(dry)]
    x = dry + 0.22 * wet / np.abs(wet).max() * np.abs(dry).max()
    return x * np.minimum(1, (t[-1] - t) / 1.2)


def tick():
    """A large old pendulum clock, dark and wooden: a loud tick, a third of a second later a soft tock, and each comes back faintly from the hall."""
    t = np.arange(int(0.75 * SR)) / SR
    rng = np.random.default_rng(3)

    def knock(at, loud, pitch):
        u = np.maximum(t - at, 0)
        on = (t >= at) * np.minimum(1, u / 0.0015)
        # The wood holds for a moment, then stops short
        body = np.exp(-(u / 0.017) ** 1.6) + 0.10 * np.exp(-u / 0.022)
        modes = ((1590, 1.0), (1262, .62), (1031, .80), (911, .5), (652, .5), (368, .72), (286, .3))
        tone = sum(g * np.sin(2 * np.pi * f * pitch * u + rng.uniform(0, 2 * np.pi)) for f, g in modes)
        noise = np.fft.rfft(rng.standard_normal(len(t)))
        f = np.fft.rfftfreq(len(t), 1 / SR)
        noise = np.fft.irfft(noise * np.exp(-((f - 1250) / 650) ** 2), len(t))
        return loud * on * body * (tone + 1.1 * noise / noise.std())
    dry = knock(0.0, 1.0, 1.0) + knock(0.32, .3, .97)
    x = dry.copy()
    for late, gain in ((0.098, .24), (0.196, .06)):
        n = int(late * SR)
        x[n:] += gain * dry[:-n]
    return x * np.minimum(1, (t[-1] - t) / 0.05)


if __name__ == "__main__":
    (HERE / "letters.bin").write_bytes(letters())
    glow().save(HERE / "glow.png", optimize=True)
    save("bell.wav", bell(), 0.8)
    save("tick.wav", tick(), 0.7)
