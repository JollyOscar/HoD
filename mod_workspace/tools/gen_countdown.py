#!/usr/bin/env python3
"""Makes what the lobby countdown (src/lobby_countdown.cpp) needs next to its ten pictures in mod_assets/countdown:

letters.bin    the letters of the two typefaces lying there (Jacquard 24 and 12, OFL), as 1-bit pictures
glow.png       the glow round the banner: red channel = the wide one, green = the tight one (110 x 440 banner, 70 round it, at half size)
bell.wav       a deep bell for its start, tick.wav for the last three seconds: made from sine waves and noise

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
    t = np.arange(int(3.2 * SR)) / SR
    x = np.zeros_like(t)
    # The partials of a church bell on a low A: hum, prime, tierce, quint, nominal and above
    for ratio, gain, fall in ((0.5, .55, 1.5), (1, .8, 1.1), (1.19, .55, .9), (1.5, .3, .65), (2, .7, .6), (2.51, .28, .36), (3.01, .22, .25), (4.17, .14, .14), (5.43, .08, .09)):
        for off in (-0.35, 0.35):  # two close tones: it beats a little, as a cast bell does
            x += gain / 2 * np.sin(2 * np.pi * (110 * ratio + off) * t + off) * np.exp(-t / fall)
    strike = np.random.default_rng(10).standard_normal(len(t)) * np.exp(-t / 0.012) * 0.25
    x += np.convolve(strike, np.ones(12) / 12, "same")
    x *= np.minimum(1, t / 0.002) * np.minimum(1, (t[-1] - t) / 0.3)
    return x


def tick():
    t = np.arange(int(0.16 * SR)) / SR
    x = sum(g * np.sin(2 * np.pi * f * t) * np.exp(-t / d) for f, g, d in ((820, .8, .022), (1630, .5, .014), (2790, .3, .008), (240, .5, .03)))
    x += np.random.default_rng(3).standard_normal(len(t)) * np.exp(-t / 0.003) * 0.5
    return x * np.minimum(1, t / 0.0006)


if __name__ == "__main__":
    (HERE / "letters.bin").write_bytes(letters())
    glow().save(HERE / "glow.png", optimize=True)
    save("bell.wav", bell(), 0.8)
    save("tick.wav", tick(), 0.7)
