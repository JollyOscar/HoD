"""Cut a painted portrait out of its paper background: writes portrait.png (what build_sorin_menu.py uses).

  python mod_workspace/tools/sorin_art/cut_portrait.py <picture.jpg|png>

Expects one figure in the middle on plain, lighter paper with free space left, right and above. The bottom
fades out like the game's own portraits. For a new picture also check HEAD and SCALE in build_sorin_menu.py.
"""
from __future__ import annotations

import sys
from pathlib import Path

import cv2
import numpy as np

OUT = Path(__file__).resolve().parent / "portrait.png"
HEIGHT = 1152
FADE = 0.86, 0.945                                               # bottom fade, as part of the picture height


def cut(bgr: np.ndarray) -> np.ndarray:
    s = cv2.resize(bgr, (round(bgr.shape[1] * HEIGHT / bgr.shape[0]), HEIGHT), interpolation=cv2.INTER_AREA)
    h, w = s.shape[:2]
    # the paper: a smooth colour field fitted on the free margins
    paper = np.zeros((h, w), bool)
    paper[:, :int(0.17 * w)] = paper[:, int(0.88 * w):] = paper[:int(0.05 * h)] = True
    paper[int(0.72 * h):, int(0.6 * w):] = False                 # the sheath may reach the edge here
    yy, xx = np.mgrid[0:h, 0:w]
    u, v = xx / w, yy / h
    basis = np.stack([np.ones_like(u), u, v, u * u, v * v, u * v], -1)
    fit = lambda img: np.stack([basis @ np.linalg.lstsq(basis[paper], img[..., c][paper], rcond=None)[0] for c in range(3)], -1)
    lab = cv2.cvtColor(s, cv2.COLOR_BGR2LAB).astype(float)
    dist = np.sqrt((((lab - fit(lab)) * (0.6, 1.6, 1.6)) ** 2).sum(-1))

    m = np.full((h, w), cv2.GC_PR_BGD, np.uint8)
    m[dist > 22] = cv2.GC_PR_FGD
    m[dist > 70] = cv2.GC_FGD
    m[paper] = cv2.GC_BGD
    m[cv2.erode((dist > 25).astype(np.uint8), np.ones((9, 9))) > 0] = cv2.GC_FGD
    cv2.setRNGSeed(1)
    cv2.grabCut(s, m, None, np.zeros((1, 65)), np.zeros((1, 65)), 6, cv2.GC_INIT_WITH_MASK)
    f = np.isin(m, (cv2.GC_FGD, cv2.GC_PR_FGD)).astype(np.uint8)
    # white hair on light paper: whatever the paper cannot reach from the margins belongs to the figure too
    wall = (dist > max(6.0, dist[paper].mean() + 4 * dist[paper].std())) | (f > 0)
    raw = wall
    wall = cv2.morphologyEx(wall.astype(np.uint8), cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (7, 7)))
    _, lab_ = cv2.connectedComponents(1 - wall, connectivity=4)
    reached = np.isin(lab_, [i for i in np.unique(lab_[paper]) if i])
    reached |= (cv2.dilate(reached.astype(np.uint8), np.ones((15, 15))) > 0) & ~raw      # paper in the corners of the outline
    f |= cv2.morphologyEx((~reached).astype(np.uint8), cv2.MORPH_OPEN, np.ones((3, 3)))
    _, lab_, st, _ = cv2.connectedComponentsWithStats(f)
    f = (lab_ == 1 + st[1:, cv2.CC_STAT_AREA].argmax()).astype(np.uint8)
    n, lab_, st, _ = cv2.connectedComponentsWithStats(1 - f)     # holes inside the figure are highlights, not paper
    for i in range(1, n):
        if st[i, cv2.CC_STAT_AREA] < 6000 and lab_[0, 0] != i:
            f[lab_ == i] = 1

    # soft edge, one pixel in, with the paper colour taken out: edge pixels borrow the nearest inner colour
    inner = cv2.erode(f, np.ones((5, 5)))
    _, near = cv2.distanceTransformWithLabels(1 - inner, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.where(inner > 0)
    at = np.zeros(near.max() + 1, int)
    at[near[ys, xs]] = np.arange(len(ys))
    col = s.copy()
    edge = inner == 0
    col[edge] = s[ys[at[near[edge]]], xs[at[near[edge]]]]
    a = cv2.GaussianBlur(cv2.erode(f, np.ones((3, 3))).astype(np.float32), (0, 0), 0.9)
    a *= np.clip((FADE[1] - v) / (FADE[1] - FADE[0]), 0, 1)
    out = np.dstack([col, (a * 255).round().astype(np.uint8)])
    out[out[..., 3] == 0] = 0
    return out


if __name__ == "__main__":
    pic = cv2.imread(sys.argv[1])
    if pic is None:
        sys.exit(f"cannot read {sys.argv[1]}")
    cv2.imwrite(str(OUT), cut(pic), [cv2.IMWRITE_PNG_COMPRESSION, 9])
    print(f"[sorin-art] {OUT}")
