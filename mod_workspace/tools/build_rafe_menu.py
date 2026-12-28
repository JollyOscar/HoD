"""Cut Rafe's four menu pictures (portrait number 12) from his own painting.

  python mod_workspace/tools/build_rafe_menu.py --menu <game/assets/data/menu> --out <folder>
writes chara_SEL12.dds, ui_chara12.dds, ui_face12.dds, g_face12.dds. Works like build_sorin_menu.py: the frame of
ui_face comes from the local install's own files, so the output must never be committed.
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image

from build_sorin_menu import FADE, frame_line, lift, load, place, save

ART = Path(__file__).resolve().parent / "rafe_art" / "portrait.png"         # made by rafe_art/cut_portrait.py
HEAD = (405, 310)                                                            # middle of the face in it
# picture: scale, where HEAD lands, gamma (as bright as the game's own; the small faces are lighter)
CHARA_SEL = 0.425, (330, 162), 0.88
UI_CHARA = 0.64, (490, 262), 0.88
UI_FACE = 0.37, (172, 90), 0.85
G_FACE = 0.36, (74, 82), 0.55
BEHIND = 26, 36, 38


def keep_black(img: Image.Image, before: Image.Image) -> Image.Image:
    """A strongly lifted picture with its darkest parts as they were: the black hat stays black."""
    a, b = (np.asarray(i).astype(float) for i in (img, before))
    k = np.clip(b[..., :3].max(-1, keepdims=True) / 80, 0, 1)
    a[..., :3] = a[..., :3] * k + b[..., :3] * (1 - k)
    return Image.fromarray(a.round().astype(np.uint8), "RGBA")


def build(menu: Path, out: Path) -> None:
    out.mkdir(parents=True, exist_ok=True)
    art = Image.open(ART).convert("RGBA")
    put = lambda size, how: place(size, lift(art, how[2]), how[0], (HEAD, how[1]))

    # character select: whip and coat fade out at the knees, where everybody does
    hdr, v = load(menu / "chara_SEL00.dds")
    size = (v.shape[1], v.shape[0])
    a = put(size, CHARA_SEL)
    a[..., 3] = (a[..., 3] * np.clip((FADE[1] - np.arange(size[1])) / (FADE[1] - FADE[0]), 0, 1)[:, None]).astype(np.uint8)
    save(out / "chara_SEL12.dds", hdr, a)

    # behind the gear, shop and compendium pages: pale, runs out of the page at the bottom
    hdr, v = load(menu / "ui_chara00.dds")
    big = put(size, UI_CHARA)
    big[..., 3] = (big[..., 3].astype(int) * int(v[..., 3].max()) // 255).astype(np.uint8)
    save(out / "ui_chara12.dds", hdr, big)

    # status page: head, shoulders and the raised card in the game's frame
    hdr, line = frame_line(menu)
    face = put((line.shape[1], line.shape[0]), UI_FACE).astype(float)
    face[:9] = face[-9:] = 0
    face[:, :9] = face[:, -9:] = 0
    fa = face[..., 3:] / 255.0
    oa = line + fa * (1 - line)
    face = np.concatenate([face[..., :3] * fa * (1 - line) / np.maximum(oa, 1e-6), oa * 255], -1).round()
    save(out / "ui_face12.dds", hdr, face)

    # beside the HP bar
    hdr, _ = load(menu / "g_face00.dds")
    g = place((144, 144), keep_black(lift(art, G_FACE[2]), art), G_FACE[0], (HEAD, G_FACE[1]))
    k = g[..., 3:] / 255.0                               # dark behind him, else the stage shows under the hat
    g = np.concatenate([g[..., :3] * k + np.array(BEHIND) * (1 - k), np.full((144, 144, 1), 255.0)], -1)
    yy, xx = np.mgrid[0:144, 0:144]
    r = np.hypot((xx - 72) / 45.0, (yy - 82) / 48.0)
    g[..., 3] *= np.clip((1.0 - r) * 14, 0, 1)
    save(out / "g_face12.dds", hdr, g.round())


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--menu", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    n = ap.parse_args()
    build(n.menu, n.out)
    print(f"[rafe-art] 4 menu pictures -> {n.out}")
