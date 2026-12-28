"""Cut a painted portrait out of its paper background: writes portrait.png (what build_sorin_menu.py uses).

  python mod_workspace/tools/sorin_art/cut_portrait.py <picture.jpg|png>

Expects one dark figure with light hair on lighter, cloudy paper, with free paper left, right and above. The bottom
fades out like the game's own portraits. HAIR_Y, NECK and STRANDS belong to the current picture: for a new one set
them again, and check HEAD and SCALE in build_sorin_menu.py.
"""
from __future__ import annotations

import sys
from pathlib import Path

import cv2
import numpy as np

OUT = Path(__file__).resolve().parent / "portrait.png"
HEIGHT = 1152
FADE = 0.86, 0.945                                               # bottom fade, as part of the picture height
# in the picture at HEIGHT: above HAIR_Y the edge is hair, except the coat's collar (below NECK[1], right of NECK[0])
HAIR_Y, NECK = 290, (400, 232)
STRANDS = 322, 195, 392, 300                                     # loose strands: paper shows between them


def paper_colour(lab: np.ndarray, figure: np.ndarray) -> np.ndarray:
    """The cloudy paper behind the figure: the free paper round it, blurred into it."""
    free = (1 - cv2.dilate(figure, np.ones((25, 25), np.uint8))).astype(np.float32)
    num, den = np.zeros_like(lab), np.zeros(figure.shape, np.float32)
    for sigma, k in ((8, 1), (20, 1e-3), (60, 1e-6)):
        num += k * cv2.GaussianBlur(lab * free[..., None], (0, 0), sigma)
        den += k * cv2.GaussianBlur(free, (0, 0), sigma)
    return num / np.maximum(den, 1e-12)[..., None]


def cut(bgr: np.ndarray) -> np.ndarray:
    s = cv2.resize(bgr, (round(bgr.shape[1] * HEIGHT / bgr.shape[0]), HEIGHT), interpolation=cv2.INTER_AREA)
    h, w = s.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    lab = cv2.cvtColor(s, cv2.COLOR_BGR2LAB).astype(np.float32)
    far = lambda paper: np.sqrt((((lab - paper) * (0.6, 1.6, 1.6)) ** 2).sum(-1)).astype(np.float32)

    # rough figure: far from the mean paper of the margins, filled
    side = np.r_[lab[:, :w // 8].reshape(-1, 3), lab[:h // 16].reshape(-1, 3)]
    rough = (cv2.GaussianBlur(far(side.mean(0)), (0, 0), 1.5) > 24).astype(np.uint8)
    _, lbl, st, _ = cv2.connectedComponentsWithStats(rough)
    rough = cv2.morphologyEx((lbl == 1 + st[1:, 4].argmax()).astype(np.uint8), cv2.MORPH_CLOSE, np.ones((25, 25), np.uint8))
    paper = paper_colour(lab, rough)
    d = far(paper)

    # paper = what looks like it and hangs together with the margins, or lies between the strands or the legs
    n, lbl, st, _ = cv2.connectedComponentsWithStats((cv2.GaussianBlur(d, (0, 0), 0.7) < 6.5).astype(np.uint8), connectivity=4)
    free = np.zeros((h, w), bool)
    x0, y0, x1, y1 = STRANDS
    for i in range(1, n):
        x, y, cw, ch, area = st[i]
        if area > 20000 or (area >= 4 and x >= x0 and x + cw <= x1 and y >= y0 and y + ch <= y1):
            free |= lbl == i
    free |= cv2.dilate(((yy > FADE[0] * h) & (lab[..., 0] > 125) & (np.abs(lab[..., 2] - 130) < 12)).astype(np.uint8), np.ones((3, 3))) > 0
    _, lbl, st, _ = cv2.connectedComponentsWithStats((~free).astype(np.uint8), connectivity=8)
    f = (lbl == 1 + st[1:, 4].argmax()).astype(np.uint8)
    hair = (yy < HAIR_Y) & ~((yy > NECK[1]) & (xx > NECK[0]))

    # hair: every strand stays, as solid as it differs from the paper
    dist = cv2.distanceTransform(f, cv2.DIST_L2, 5)
    a_hair = np.where(dist > 4, 1, np.clip((cv2.GaussianBlur(d, (0, 0), 0.5) - 9) / 14, 0, 1) * f)
    glow = np.clip((lab[..., 2] - 132) / 4, 0, 1) * np.clip((lab[..., 0] - 140) / 25, 0, 1) * np.clip((134 - lab[..., 1]) / 2, 0, 1)
    box = (xx >= x0) & (xx < x1) & (yy >= y0) & (yy < y1) & (dist < 14)
    a_hair = np.where(box, a_hair * (1 - 0.8 * glow), a_hair)    # paper between the strands, lit up by the gold line
    _, lbl, st, _ = cv2.connectedComponentsWithStats((a_hair > 0.2).astype(np.uint8), connectivity=8)
    a_hair = np.where(lbl == 1 + st[1:, 4].argmax(), a_hair, 0)  # no loose crumbs
    # the rest: soft edge three pixels in, behind the gold line the painting has round the figure
    solid = cv2.morphologyEx(f, cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (7, 7)))
    dist2 = cv2.distanceTransform(solid, cv2.DIST_L2, 5)
    a_body = cv2.GaussianBlur((dist2 > 3.2).astype(np.float32), (0, 0), 0.9)
    t = cv2.GaussianBlur(hair.astype(np.float32), (0, 0), 2)
    a = a_hair * t + a_body * (1 - t)

    # colours: the body's edge borrows the nearest inner colour, the hair's gets the paper and the gold taken out
    inner = (dist2 > 5).astype(np.uint8)
    _, near = cv2.distanceTransformWithLabels(1 - inner, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.where(inner > 0)
    at = np.zeros(near.max() + 1, int)
    at[near[ys, xs]] = np.arange(len(ys))
    body, edge = s.astype(np.float32), inner == 0
    body[edge] = s[ys[at[near[edge]]], xs[at[near[edge]]]]
    behind = cv2.cvtColor(np.clip(paper, 0, 255).astype(np.uint8), cv2.COLOR_LAB2BGR).astype(np.float32)
    k = np.maximum(a_hair, 0.35)[..., None]
    strand = cv2.cvtColor(np.clip((s - behind * (1 - k)) / k, 0, 255).astype(np.uint8), cv2.COLOR_BGR2LAB).astype(np.float32)
    gold = (np.clip((strand[..., 2] - 130) / 4, 0, 1) * np.clip((9 - dist) / 4, 0, 1))[..., None]
    strand = strand * (1 - gold) + np.dstack([np.minimum(strand[..., 0], 165), np.full((h, w), 128.0), np.full((h, w), 129.0)]) * gold
    strand = cv2.cvtColor(np.clip(strand, 0, 255).astype(np.uint8), cv2.COLOR_LAB2BGR)

    col = strand * t[..., None] + body * (1 - t[..., None])
    a = a * np.clip((FADE[1] - yy / h) / (FADE[1] - FADE[0]), 0, 1)
    out = np.dstack([col, a * 255]).round().astype(np.uint8)
    out[out[..., 3] == 0] = 0
    return out


if __name__ == "__main__":
    pic = cv2.imread(sys.argv[1])
    if pic is None:
        sys.exit(f"cannot read {sys.argv[1]}")
    cv2.imwrite(str(OUT), cut(pic), [cv2.IMWRITE_PNG_COMPRESSION, 9])
    print(f"[sorin-art] {OUT}")
