"""Cut Sorin's four menu pictures (portrait number 11) from his own illustration.

  python mod_workspace/tools/build_sorin_menu.py --menu <game/assets/data/menu> --out <folder>
writes chara_SEL11.dds, ui_chara11.dds, ui_face11.dds, g_face11.dds. The ornamental frame of ui_face is
taken at build time from the local install's own files, so the output must never be committed.
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path

import numpy as np
from PIL import Image

ART = Path(__file__).resolve().parent / "sorin_art" / "portrait.png"        # made by sorin_art/cut_portrait.py
HEAD = (437, 200)                                                             # middle of the face in it
SCALE = {"chara_SEL": 0.64, "ui_chara": 0.85, "ui_face": 0.54, "g_face": 0.50}
LIFT = {"big": 0.92, "g_face": 0.68}                                          # gamma: as bright as the game's own (the small faces are lighter)
FADE = 548, 578                                                               # chara_SEL: everybody fades out at the knees here


def lift(img: Image.Image, gamma: float) -> Image.Image:
    a = np.asarray(img).astype(float)
    a[..., :3] = 255 * (a[..., :3] / 255) ** gamma
    return Image.fromarray(a.round().astype(np.uint8), "RGBA")


def load(p: Path) -> tuple[bytes, np.ndarray]:
    b = p.read_bytes()
    h, w = struct.unpack("<2I", b[12:20])
    a = np.frombuffer(b[128:128 + w * h * 4], np.uint8).reshape(h, w, 4)
    return b[:128], a[..., [1, 2, 3, 0]].copy()          # stored A R G B


def save(p: Path, hdr: bytes, rgba: np.ndarray) -> None:
    p.write_bytes(hdr + rgba[..., [3, 0, 1, 2]].astype(np.uint8).tobytes())


def place(size, img: Image.Image, scale: float, at) -> np.ndarray:
    """img scaled, its point `at[0]` landing on `at[1]`, on a transparent canvas."""
    (sx, sy), (dx, dy) = at
    m = img.resize((round(img.width * scale), round(img.height * scale)), Image.LANCZOS)
    c = Image.new("RGBA", size)
    c.paste(m, (round(dx - sx * scale), round(dy - sy * scale)))
    return np.asarray(c).copy()


def frame_line(menu: Path) -> tuple[bytes, np.ndarray]:
    """Header and frame of the bust pictures: how solid its line is at each pixel (0..1)."""
    # frame line = darkness that every vanilla bust picture has at that pixel
    line = None
    for p in sorted(menu.glob("ui_face[01][0-9].dds")):
        if p.stem in ("ui_face11", "ui_face12"):         # the mod's own
            continue
        hdr, f = load(p)
        dark = f[..., 3] * np.clip(1.0 - f[..., :3].max(-1) / 90.0, 0, 1)
        line = dark if line is None else np.minimum(line, dark)
    line[25:195, 135:225] = 0                            # no ornament reaches the middle
    line[75:150, 40:270] = 0
    line[150:220, 24:225] = line[140:172, 225:258] = line[172:190, 225:252] = 0     # dark clothes everybody has there, no frame
    line = np.clip(line / 255.0 * 1.25, 0, 1)[..., None]
    return hdr, line


def build(menu: Path, out: Path) -> None:
    out.mkdir(parents=True, exist_ok=True)
    art = Image.open(ART).convert("RGBA")
    pic = lift(art, LIFT["big"])

    hdr, v = load(menu / "chara_SEL00.dds")
    size = (v.shape[1], v.shape[0])
    a = place(size, pic, SCALE["chara_SEL"], (HEAD, (352, 128)))
    a[..., 3] = (a[..., 3] * np.clip((FADE[1] - np.arange(size[1])) / (FADE[1] - FADE[0]), 0, 1)[:, None]).astype(np.uint8)
    save(out / "chara_SEL11.dds", hdr, a)

    hdr, v = load(menu / "ui_chara00.dds")
    big = place(size, pic, SCALE["ui_chara"], (HEAD, (430, 240)))
    big[..., 3] = (big[..., 3].astype(int) * int(v[..., 3].max()) // 255).astype(np.uint8)
    save(out / "ui_chara11.dds", hdr, big)

    hdr, line = frame_line(menu)
    face = place((line.shape[1], line.shape[0]), pic, SCALE["ui_face"], (HEAD, (165, 66))).astype(float)
    face[:9] = face[-9:] = 0
    face[:, :9] = face[:, -9:] = 0
    fa = face[..., 3:] / 255.0
    oa = line + fa * (1 - line)
    face = np.concatenate([face[..., :3] * fa * (1 - line) / np.maximum(oa, 1e-6), oa * 255], -1).round()
    save(out / "ui_face11.dds", hdr, face)

    hdr, g0 = load(menu / "g_face00.dds")
    g = place((144, 144), lift(art, LIFT["g_face"]), SCALE["g_face"], (HEAD, (77, 82)))
    yy, xx = np.mgrid[0:144, 0:144]
    r = np.hypot((xx - 72) / 45.0, (yy - 82) / 48.0)
    g[..., 3] = (g[..., 3] * np.clip((1.0 - r) * 14, 0, 1)).astype(np.uint8)
    save(out / "g_face11.dds", hdr, g)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--menu", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    n = ap.parse_args()
    build(n.menu, n.out)
    print(f"[sorin-art] 4 menu pictures -> {n.out}")
