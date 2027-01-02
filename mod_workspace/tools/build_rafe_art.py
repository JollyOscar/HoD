"""Build Rafe Harrow's sprite files (p_rafe.opd, f_rafe??.csr, c_rafe.col) and his whips (p_wpd2..d6).

The pixels come only from tools/rafe_art (original art). The animation numbering, timings, boxes and file headers are read
at build time from the base character and his whip in the local install, so the output is game-derived: never commit it.

Usage (from the repo root):
  python mod_workspace/tools/build_rafe_art.py --out <folder> [--base <P_TPM.OPD>] [--weapons <opd/weapon/wp>] [--preview p.png]
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
import hod_paths  # noqa: E402
import opd_tool as opd  # noqa: E402
from build_sorin_art import Packer, _cut_up  # noqa: E402
from rafe_art import poses  # noqa: E402

ART = HERE / "rafe_art"
SHEET, COL = "f_rafe%02x.csr", "c_rafe.col"
OX, OY, W, H = 80, 96, 192, 128                     # his feet on the drawing board
BASE_WHIP = "75"                                    # the Vampire Killer: ticks and boxes of every swing
WHIPS = {0xD2: "steel", 0xD3: "thorn", 0xD4: "copper", 0xD5: "blue", 0xD6: "gold"}   # graphic byte -> look in whip.json
BOX_DROP = 3                                        # his fist is this much lower than Jonathan's: the boxes follow the drawn whip
SWING_TICKS = 35

# places in his palette (pics.png): coat 3 4 5, scarf 6 9 12, trousers 8 10
COAT, SCARF = (4, 5, 6), (7, 10, 13)
OUTFITS = [
    dict(),                                                                                   # navy coat, mustard scarf
    dict(coat=((44, 14, 20), (78, 24, 32), (118, 44, 50)), scarf=((70, 70, 78), (138, 138, 148), (206, 206, 214))),
    dict(coat=((16, 34, 26), (28, 58, 44), (52, 88, 68)), scarf=((84, 32, 20), (146, 58, 34), (208, 96, 50))),
    dict(coat=((42, 30, 20), (74, 54, 36), (112, 84, 56)), scarf=((20, 60, 70), (34, 102, 114), (64, 158, 166))),
    dict(coat=((34, 34, 38), (62, 62, 70), (94, 94, 104)), scarf=((92, 16, 24), (150, 28, 36), (214, 52, 52))),
    dict(coat=((36, 22, 50), (60, 38, 84), (92, 64, 122)), scarf=((58, 74, 30), (102, 126, 48), (158, 186, 78))),
    dict(coat=((66, 62, 58), (118, 112, 104), (174, 166, 154)), scarf=((26, 38, 84), (42, 62, 136), (74, 104, 196))),
    dict(coat=((14, 42, 52), (24, 70, 84), (48, 106, 120)), scarf=((92, 42, 74), (152, 74, 120), (214, 122, 170))),
]


class Pictures:
    def __init__(self, name: str = "pics"):
        im = Image.open(ART / f"{name}.png")
        self.sheet = np.asarray(im)
        p = im.getpalette()
        self.palette = [tuple(p[3 * i:3 * i + 3]) for i in range(16)]
        self.places = json.loads((ART / f"{name}.json").read_text())

    def board(self, place) -> np.ndarray:
        x, y, w, h, ax, ay = place
        out = np.zeros((H, W), np.uint8)
        out[OY + ay:OY + ay + h, OX + ax:OX + ax + w] = self.sheet[y:y + h, x:x + w]
        return out


def tiles(img: np.ndarray, depth: int):
    """As build_sorin_art.tiles, for this drawing board."""
    pad = np.pad(img, 8)
    for (y0, y1, x0, x1), win in _cut_up(pad > 0, (0, pad.shape[0], 0, pad.shape[1]), depth):
        h, w = -(-(y1 - y0) // 4) * 4, -(-(x1 - x0) // 4) * 4
        piece = np.zeros((h, w), np.uint8)
        a, b, c, d = max(y0, win[0] - 1), min(y1, win[1] + 1), max(x0, win[2] - 1), min(x1, win[3] + 1)
        piece[a - y0:b - y0, c - x0:d - x0] = pad[a:b, c:d]
        yield x0 - 8 - OX, y0 - 8 - OY, piece


def fit(line: list[tuple[str, int]], ticks: int) -> list[str]:
    """One picture name per tick; the last one stays."""
    out = [p for p, t in line for _ in range(t)][:ticks]
    return out + [out[-1]] * (ticks - len(out))


def rows(vanilla: bytes, pals: dict[int, list[tuple]]) -> bytes:
    out = bytearray(vanilla)
    for i, pal in pals.items():
        for k, (r, g, b) in enumerate(pal):
            out[32 + i * 64 + k * 4: 36 + i * 64 + k * 4] = bytes((b >> 3, g >> 3, r >> 3, 0))
    return bytes(out)


def outfit(base: list[tuple], i: int) -> list[tuple]:
    p = list(base)
    for places, key in ((COAT, "coat"), (SCARF, "scarf")):
        for k, c in zip(places, OUTFITS[i].get(key, ())):
            p[k] = c
    return p


def write(out: Path, stem: str, base: opd.Opd, base_dir: Path, todo, anims, sheet: str, col: str, pals: dict, depth: int = 3, first: int = -1) -> dict:
    """Pack the pictures, write the files, read them back and compare every frame with its drawing. todo = (board, hits, header)."""
    pk, seen, frames, pieces = Packer(), {}, [], []
    for i, (img, hits, hdr) in enumerate(todo):
        frames.append(opd.Frame([], [tuple(map(int, b)) for b in hits], hdr))
        pieces += [(i, x, y, p) for x, y, p in tiles(img, 0 if i == first else depth)]
    for i, x, y, p in sorted(pieces, key=lambda t: (t[0] != first, -max(t[3].shape), -t[3].size, t[0])):
        key = (p.shape, p.tobytes())
        if key not in seen:
            seen[key] = pk.add(p)
        s, u, v = seen[key]
        frames[i].parts.append(opd.Part(int(x), int(y), s, u, v, p.shape[1], p.shape[0]))
    if len(pk.sheets) > 256:
        raise SystemExit(f"[ERROR] too many sheets: {len(pk.sheets)}")
    names = [sheet % i if "%" in sheet else sheet for i in range(len(pk.sheets))]
    assert len(set(names)) == len(names), "one sheet expected"
    e0 = base.sheets[0]
    entries = [(bytes([len(n)]) + n.encode()).ljust(34, b"\0") + e0[34:] for n in names]
    pre = bytearray(base.prefix)
    old = pre[0x119]
    vanilla_col = opd.find_ci(base_dir, bytes(pre[0x11A:0x11A + old]).decode()).read_bytes()
    pre[0x119] = len(col)
    pre[0x11A:0x11A + 14] = col.encode().ljust(14, b"\0")
    raw = opd.Opd(bytes(pre), base.sheet_hdr, entries, base.frame_hdr, frames, base.anim_hdr, anims).build()
    assert opd.Opd.parse(raw).build() == raw
    out.mkdir(parents=True, exist_ok=True)
    header = opd.find_ci(base_dir, base.sheet_name(0)).read_bytes()
    (out / f"{stem}.opd").write_bytes(raw)
    (out / col).write_bytes(rows(vanilla_col, pals))
    for n, s in zip(names, pk.sheets):
        (out / n).write_bytes(opd.pack_sheet(header, s))
    r = opd.Renderer(out / f"{stem}.opd")
    q = np.array([(*((c >> 3) * 255 // 31 for c in k), 255) for k in pals[0]] + [(0, 0, 0, 0)] * (16 - len(pals[0])), np.uint8)
    q[0] = 0
    bad = [i for i, (img, _, _) in enumerate(todo) if not np.array_equal(r.frame(i, (-OX, -OY, W - OX, H - OY)), q[img])]
    if bad:
        raise SystemExit(f"[ERROR] {stem}: frames differ after packing: {bad[:20]}")
    return dict(frames=len(frames), sheets=len(pk.sheets))


def body_boxes(base, name: str, ticks: int) -> list[list]:
    """Where he can be hit in a move of his own, for each tick: box 0 (never an attack box) of what the base character does then.
    The running lash follows the swing it replaces tick by tick, every other move keeps one box."""
    if name not in poses.BODY:
        return [[]] * ticks
    boxes = [base.frames[s.frame].hits[:1] for s in base.anims[poses.BODY[name]].steps for _ in range(s.time)]
    if not boxes[0]:
        raise SystemExit(f"[ERROR] {name}: base animation {poses.BODY[name]} starts without a body box")
    return [boxes[i] if name == "whip_run" and i < len(boxes) and boxes[i] else boxes[0] for i in range(ticks)]


def build(base_path: Path, out: Path) -> dict:
    base, art = opd.Opd.parse(base_path.read_bytes()), Pictures()
    places = art.places["pics"]
    missing = [n for n in range(len(base.anims)) if n not in poses.BASE]
    if missing:
        raise SystemExit(f"[ERROR] nothing to show in base animations {missing}")
    first = [None] * len(base.frames)                # the base frames keep their numbers
    plan = []
    for n, a in enumerate(base.anims):
        own = sum(t for _, t in poses.BASE[n])
        shown = [s for s in a.steps for _ in range(s.time)]
        if n in poses.LOOPS and own > len(shown):
            assert not any(base.frames[s.frame].hits for s in shown), n
            shown = [shown[0]] * own
        names = fit(poses.BASE[n], len(shown))
        plan.append((names, shown))
        for p, s in zip(names, shown):
            if first[s.frame] is None:
                first[s.frame] = p
    todo = [(p or "idle.0", f.hits, f.header) for p, f in zip(first, base.frames)]
    known: dict[tuple, int] = {}

    def frame(p, hits, hdr) -> int:
        key = (p, tuple(hits), bytes(hdr))
        if key not in known:
            known[key] = len(todo)
            todo.append((p, hits, hdr))
        return known[key]

    def runs(ids, tail):
        steps = []
        for f in ids:
            if steps and steps[-1].frame == f:
                steps[-1].time += 1
            else:
                steps.append(opd.Step(f, 1, tail))
        return steps
    anims = []
    for (names, shown), a in zip(plan, base.anims):
        ids = [frame(p, base.frames[s.frame].hits, base.frames[s.frame].header) for p, s in zip(names, shown)]
        anims.append(opd.Anim(runs(ids, a.steps[0].tail), a.header))
        assert len(anims[-1].steps) < 256
    hdr, listing = base.frames[0].header, []
    for name, loop, line in poses.MOVES:
        h = bytearray(opd.ANIM_HDR)
        h[0:28] = bytes([len(name)]) + name.encode()[:26].ljust(27, b"\0")
        shown = [p for p, t in line for _ in range(t)]
        steps = runs([frame(p, hits, hdr) for p, hits in zip(shown, body_boxes(base, name, len(shown)))], base.anims[0].steps[0].tail)
        listing.append(dict(anim=len(anims), name=name, loop=loop, ticks=sum(t for _, t in line)))
        anims.append(opd.Anim(steps, bytes(h)))
    boards = {p: art.board(places[p]) for p in {t[0] for t in todo}}
    for f in out.glob("f_raf*.csr"):
        f.unlink()
    pals = {i: outfit(art.palette, i) for i in range(8)}
    pals |= {240 + i: p for i, p in pals.items()}
    info = write(out, "p_rafe", base, base_path.parent, [(boards[p], h, d) for p, h, d in todo], anims, SHEET, COL, pals, first=0)
    return info | dict(base_anims=len(base.anims), moves=listing)


def build_whips(weapons: Path, out: Path) -> list[str]:
    path = opd.find_ci(weapons, f"p_wp{BASE_WHIP}.opd")
    base, art, done = opd.Opd.parse(path.read_bytes()), Pictures("whip"), []
    assert len(base.anims) == 2 and all(sum(s.time for s in a.steps) == SWING_TICKS for a in base.anims)
    todo, anims, known = [], [], {}
    for a, way in zip(base.anims, ("forward", "down")):
        steps, t = [], 0
        for s in a.steps:
            f = base.frames[s.frame]
            hits = [(x, y + BOX_DROP, w, h) for x, y, w, h in f.hits]
            for _ in range(s.time):
                key = (way if t >= 17 else "", t)
                if key not in known:
                    known[key] = len(todo)
                    todo.append((art.board(art.places[way][t]), hits, f.header))
                steps.append(opd.Step(known[key], 1, s.tail))
                t += 1
        anims.append(opd.Anim(steps, a.header))
    for byte, look in WHIPS.items():
        tag = f"wp{byte:02x}"
        pal = [(0, 0, 0)] + [tuple(c) for c in art.places["looks"][look]]
        for f in out.glob(f"f_{tag}*.csr"):
            f.unlink()
        write(out, f"p_{tag}", base, weapons, todo, anims, f"f_{tag}_%02d.csr", f"c_{tag}.col", {i: pal for i in range(256)})
        done.append(tag)
    return done


def preview(path: Path, to: Path) -> None:
    """One row per animation, a picture every few ticks."""
    r = opd.Renderer(path)
    w, h, n = 120, 84, 14
    im = Image.new("RGB", (w * n + 30, h * len(r.opd.anims)), (90, 94, 112))
    from PIL import ImageDraw
    d = ImageDraw.Draw(im)
    for i, a in enumerate(r.opd.anims):
        t = [s.frame for s in a.steps for _ in range(s.time)]
        d.text((2, i * h + 2), f"{i}\n{len(t)}", fill=(255, 225, 130))
        for k in range(n):
            g = Image.fromarray(r.frame(t[min(len(t) - 1, k * len(t) // n)], (-50, -76, 70, 8)))
            im.paste(g, (30 + k * w, i * h), g)
    im.save(to)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--base", type=Path)
    ap.add_argument("--weapons", type=Path)
    ap.add_argument("--preview", type=Path)
    a = ap.parse_args()
    data = hod_paths.game_base()
    info = build(a.base or data / "opd" / "player" / "tpm" / "P_TPM.OPD", a.out)
    whips = build_whips(a.weapons or data / "opd" / "weapon" / "wp", a.out / "wp")
    print(f"[rafe-art] {info['frames']} frames, {info['sheets']} sheets, {info['base_anims']} + {len(info['moves'])} animations, whips {', '.join(whips)} -> {a.out}")
    for m in info["moves"]:
        print(f"  {m['anim']:3d} {m['name']:10s} {'loop' if m['loop'] else 'once'} {m['ticks']}")
    if a.preview:
        preview(a.out / "p_rafe.opd", a.preview)
    return 0


if __name__ == "__main__":
    sys.exit(main())
