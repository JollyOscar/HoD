"""Draw Sorin's swords: the overlay the game puts over his swing (blade, slash and attack boxes).

  python mod_workspace/tools/build_sorin_swords.py --weapons <game/assets/data/opd/weapon/wp> --out <folder>
writes p_wp??.opd, c_wp??.col and f_wp??*.csr, one set per sword: b0..be = weapon ids 165..179, bf = the maces he borrows,
c1 = the Yamato, c2..d0 = ids 180..194. A weapon record picks its file with the graphic byte in the character's slot
(graphic_byte in patchers/sorin_gear.py). The blade in his hand is drawn in sorin_art/sword_art.py, one for each of his own swords;
the slash has the colours and size of the sword's look, one of the 17 below. Step times and attack
boxes come from the katana each record is copied from, so damage and reach stay as they were; the slash is
drawn out to that box, one picture per tick, in step with his arm (poses.SWING). The output holds the local game's numbers and headers: never commit it.
"""
from __future__ import annotations

import argparse
import sys
from dataclasses import replace
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "sorin_art")]

import opd_tool as opd  # noqa: E402
import motion  # noqa: E402
import poses  # noqa: E402
import rig  # noqa: E402
import sword_art  # noqa: E402
from build_sorin_art import Packer, tiles  # noqa: E402

# (katana file the record is copied from, edge glow, middle, core, guard, blade back, blade length, slash size)
LOOKS = [
    ("10", (92, 84, 78), (150, 140, 128), (214, 206, 192), (120, 92, 64), (84, 76, 72), 25.0, 0.90),      # Threadbare Edge
    ("56", (96, 104, 112), (168, 178, 184), (228, 236, 238), (132, 128, 120), (92, 98, 106), 27.0, 0.94), # Ashen Reed
    ("57", (98, 58, 140), (172, 118, 214), (240, 222, 255), (130, 100, 150), (78, 58, 104), 27.0, 0.97),  # Widow's Hour
    ("58", (48, 104, 164), (116, 190, 232), (234, 250, 255), (150, 170, 190), (62, 92, 128), 28.0, 1.0),  # Cold Courtesy
    ("69", (142, 30, 44), (226, 84, 72), (255, 228, 214), (170, 120, 60), (96, 42, 50), 29.0, 1.03),      # Last Argument
    ("69", (44, 122, 86), (226, 200, 112), (255, 252, 230), (196, 152, 76), (70, 104, 92), 30.0, 1.06),   # Valcrest Unbowed
    ("58", (60, 90, 206), (140, 214, 255), (255, 255, 255), (196, 208, 226), (66, 84, 156), 28.0, 1.05),  # Cold Courtesy +1
    ("69", (186, 24, 30), (255, 132, 66), (255, 244, 214), (214, 150, 70), (120, 36, 44), 29.0, 1.08),    # Last Argument +1
    ("69", (40, 164, 104), (250, 222, 120), (255, 255, 240), (226, 180, 90), (66, 128, 104), 30.0, 1.10), # Valcrest Unbowed +1
    ("69", (236, 150, 40), (255, 236, 150), (255, 255, 255), (250, 206, 110), (150, 104, 60), 31.0, 1.14),# Valcrest Unbowed +2
    ("58", (46, 118, 138), (140, 222, 226), (240, 255, 255), (120, 150, 160), (58, 98, 112), 28.0, 1.02), # Murasame
    ("58", (150, 104, 30), (246, 196, 84), (255, 248, 214), (176, 54, 40), (110, 84, 48), 28.0, 1.04),    # Onimaru
    ("69", (118, 36, 22), (214, 120, 72), (250, 232, 214), (92, 88, 84), (88, 48, 40), 30.0, 1.10),       # Dojigiri
    ("69", (66, 104, 38), (190, 240, 90), (252, 255, 220), (206, 176, 86), (78, 98, 60), 29.0, 1.06),     # Kusanagi
    ("69", (30, 22, 104), (104, 96, 230), (236, 232, 255), (206, 206, 224), (40, 36, 84), 34.0, 1.14),    # Starless Meridian
    ("69", (58, 62, 72), (134, 140, 152), (206, 210, 218), (96, 74, 52), (44, 46, 54), 28.0, 1.10),       # unsharpened iron
    ("69", (120, 190, 255), (226, 244, 255), (255, 255, 255), (232, 236, 244), (52, 74, 128), 32.0, 1.14), # Yamato
]


FREE = [i for i in range(2, 16) if i not in (rig.D2, rig.C4, rig.WHT)]       # palette entries the slash doesn't use


def entries_of(sw: sword_art.Sword) -> dict[str, int]:
    used = sorted({c for ln in (24, 34) for c in sw.held(ln).values()} - {"k"})
    assert len(used) <= len(FREE), f"{sw.name}: {len(used)} colours in the blade"
    return {"k": rig.OUT} | dict(zip(used, FREE))


def draw_held(img: np.ndarray, sw: sword_art.Sword, hand, length: float, right: float) -> np.ndarray:
    """The blade from the front of his fist on, so that his fingers stay visible."""
    img, key = img.copy(), entries_of(sw)
    x0, y0 = int(rig.OX + hand[0]) + 2, int(rig.OY + hand[1])
    for (x, y), c in sw.held(int(min(length, right - (x0 - rig.OX) - 1))).items():
        img[y0 + y, x0 + x] = key[c]
    return img


def fitted(sl: motion.Slash, right: float, k: float) -> motion.Slash:
    """The swing's slash opened to the right edge of this katana's attack box."""
    return motion.Slash(sl.c, right - sl.c[0], sl.squash, sl.thick * k, sl.a0, sl.a1, sl.start, sl.ticks, sl.tip)


def picture(t: int, combo: bool, length: float, k: float, right: float, sw: sword_art.Sword | None = None) -> tuple[np.ndarray, np.ndarray]:
    """What the sword shows at a tick of the swing: (whole picture, slash alone)."""
    img, fx = np.zeros((rig.H, rig.W), np.uint8), []
    slash = np.zeros_like(img)
    hand = poses.swing_hand(t)
    cut = fitted(poses.SWING, right, k)
    back = fitted(poses.BACKSWING, right, k)
    use = back if combo and t >= back.start else cut

    def blade(p, deg, ln):
        fx.append(lambda im, P, a, b: poses._over(im, rig._blade(np.asarray(p, float), deg, ln, 0.0)))
    if cut.start <= t < 19:
        st = use.state(t)
        if st:
            f = poses.arc(use.c, use.r, st[0], st[1], st[2], use.squash)
            slash = f(slash, None, None, None)
            fx.append(f)
        if t < poses.SHEATHED:                           # in line with the arm for the whole cut
            if sw:
                fx.append(lambda im, P, a, b: draw_held(im, sw, hand, length, right))
            else:
                blade(hand, 91.0, min(length, right - hand[0] - 2.0))
    for f in fx:
        img = f(img, None, None, None)
    return img, slash


def ticks_of(a: opd.Anim, frames) -> list:
    """The attack boxes at every tick of an animation."""
    return [frames[s.frame].hits for s in a.steps for _ in range(s.time)]


def build(weapons: Path, out: Path) -> list[str]:
    out.mkdir(parents=True, exist_ok=True)
    done = []
    for byte, look, sw in sword_art.files():
        src, edge, mid, core, guard, back, length, k = LOOKS[look]
        tag = f"wp{byte:02x}"
        path = opd.find_ci(weapons, f"p_wp{src}.opd")
        base = opd.Opd.parse(path.read_bytes())
        pk, frames, anims, cache = Packer(), [], [], {}
        for a in base.anims:
            steps, t = [], 0
            combo = len(a.steps) == 9                    # the swing that cuts twice
            for s in a.steps:
                b = base.frames[s.frame]
                # one picture per tick while the sword moves; the last, long step of the double cut is empty
                for ticks in ([1] * s.time if t < 19 and s.time < 20 else [s.time]):
                    right = max((x + w for f in base.frames for x, _, w, _ in f.hits), default=54)
                    img, slash = picture(t, combo, length, k, right, sw)
                    key = (img.tobytes(), tuple(b.hits))
                    if key not in cache:
                        parts = []
                        for x, y, p in tiles(img, 2):
                            sh, u, v = pk.add(p)
                            parts.append(opd.Part(int(x), int(y), sh, u, v, p.shape[1], p.shape[0]))
                        cache[key] = len(frames)
                        frames.append(opd.Frame(parts, list(b.hits), b.header))
                    steps.append(replace(s, frame=cache[key], time=ticks))
                    t += ticks
            anims.append(opd.Anim(steps, a.header))
        names = [f"f_{tag}.csr"] if len(pk.sheets) == 1 else [f"f_{tag}_{i:02d}.csr" for i in range(len(pk.sheets))]
        e0 = base.sheets[0]
        entries = [(bytes([len(m)]) + m.encode()).ljust(34, b"\0") + e0[34:] for m in names]
        col = f"c_{tag}.col"
        old = base.prefix[0x119]
        pre = bytearray(base.prefix)
        assert len(col) == old
        pre[0x11A:0x11A + old] = col.encode()
        raw = opd.Opd(bytes(pre), base.sheet_hdr, entries, base.frame_hdr, frames, base.anim_hdr, anims).build()
        assert opd.Opd.parse(raw).build() == raw
        (out / f"p_{tag}.opd").write_bytes(raw)
        pal = list(rig.PALETTE)
        pal[rig.D2], pal[rig.C4], pal[rig.WHT], pal[rig.G2], pal[rig.G1] = edge, mid, core, guard, back
        if sw:
            for c, i in entries_of(sw).items():
                pal[i] = sw.pal[c]
        data = bytearray(opd.find_ci(weapons, base.prefix[0x11A:0x11A + old].decode()).read_bytes())
        row = b"".join(bytes((b >> 3, g >> 3, r >> 3, 0)) for r, g, b in pal)
        for i in [*range(8), *range(240, 248)]:
            data[32 + i * 64: 96 + i * 64] = row
        (out / col).write_bytes(data)
        hdr = opd.find_ci(weapons, base.sheet_name(0)).read_bytes()
        for m, s in zip(names, pk.sheets):
            (out / m).write_bytes(opd.pack_sheet(hdr, s))
        # the attack boxes and times must be the katana's own
        for a, b in zip(base.anims, anims, strict=True):
            assert ticks_of(a, base.frames) == ticks_of(b, frames)
        done.append(tag)
    return done


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--weapons", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    n = ap.parse_args()
    print("[sorin-art] swords:", " ".join(build(n.weapons, n.out)))
