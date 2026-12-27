"""The look of each of Sorin's own swords: a 16x16 menu icon and the blade in his hand. All of it is our own drawing.

  python mod_workspace/tools/sorin_art/sword_art.py            writes src/sorin_sword_icons.h (the exe draws the icons)
  python mod_workspace/tools/sorin_art/sword_art.py --png F    a picture with all of them, to look at
After a change to an icon run it once; tools/tests/sorin_sword_art_test.py fails while the header is out of date.
The blades are read by tools/build_sorin_swords.py.

Icon: hilt at the upper right, point at the lower left. A sword is put together from strings along its length:
  grip   3 pairs of pixels from the pommel to the guard
  blade  pairs (edge side, back side) from the guard to the point
  sheath pairs from its mouth down, on the right below the blade
  put    {(x, y): colours}, drawn over it: guard, fittings
  loose  the same, but without the dark outline: sparks, drops, threads
Blade in his hand (point to the right): guard = 7 rows, the 4th at his fist; up / low = the two rows of the blade,
repeated along its length; tip = its last pixels; loose = {column: colour} below the blade.
"""
from __future__ import annotations

import argparse
from pathlib import Path

FIRST_CELL = 141                      # icon sheet cells 141..170, in the order of the weapon ids 165..194
HEADER = Path(__file__).resolve().parents[2] / "recomp_build/pkg/src/src/sorin_sword_icons.h"


def hexes(s: str) -> dict:
    """'k 10181c  w ffffff' -> {'k': (16, 24, 28), ...}"""
    p = s.split()
    return {a: tuple(int(b[i:i + 2], 16) for i in (0, 2, 4)) for a, b in zip(p[::2], p[1::2], strict=True)}


def icon(grip="", blade="", sheath="", put=None, loose=None) -> list[str]:
    g = {}
    for n, pair in enumerate(sheath.split()):
        for i, c in enumerate(pair):
            g[13 - n + i, 7 + n] = c
    for n, pair in enumerate(blade.split()):
        for i, c in enumerate(pair):
            g[7 - n + i, 5 + n] = c
    for n, pair in enumerate(grip.split()):
        for i, c in enumerate(pair):
            g[12 - n + i, 1 + n] = c
    for (x, y), s in (put or {}).items():
        for i, c in enumerate(s):
            if c != " ":
                g[x + i, y] = c
    g = {p: c for p, c in g.items() if c != "."}
    for x, y in list(g):
        for q in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if q not in g and 0 <= q[0] < 16 and 0 <= q[1] < 16:
                g[q] = "k"
    for (x, y), s in (loose or {}).items():
        for i, c in enumerate(s):
            if c != " ":
                g[x + i, y] = c
    assert all(0 <= x < 16 and 0 <= y < 16 for x, y in g), sorted(g)
    return ["".join(g.get((x, y), ".") for x in range(16)) for y in range(16)]


class Sword:
    def __init__(self, name, pal, rows, guard, up, low, tip="w", at=2, loose=None):
        self.name, self.pal, self.rows = name, hexes(pal), rows
        self.guard, self.up, self.low, self.tip, self.at, self.loose = guard, up, low, tip, at, loose or {}
        assert len(rows) == 16 and all(len(r) == 16 for r in rows), name
        assert len(guard) == 7, name

    def held(self, length: int) -> dict:
        """{(x, y): colour letter}, x from the front of his fist, y from the middle of the hilt."""
        g = {}
        for x in range(self.at, length):
            n = x - self.at
            g[x, 0] = self.up[n % len(self.up)]
            if x < length - 1:
                g[x, 1] = self.low[n % len(self.low)]
        for i, c in enumerate(self.tip):
            g[length - len(self.tip) + i, 0] = c
        for y, r in enumerate(self.guard):
            for x, c in enumerate(r):
                if c not in " .":
                    g[x, y - 3] = c
        g = {p: c for p, c in g.items() if c != "."}  # "." = a chip out of the edge
        for x, y in list(g):
            for q in ((x + 1, y), (x, y + 1), (x, y - 1)):
                if q not in g:
                    g[q] = "k"
        for x, c in self.loose.items():
            if x < length - 1:
                g[x, 3] = c
        return g


# guards in the hand, 7 rows each
DISC = ["", ".g", "gg", "gg", "gg", ".g", ""]
BAR = [".g", ".g", "gg", "gy", "gg", ".g", ".g"]
WING = ["..g", ".gg", "yg", "yg", "yg", ".gg", "...g"]
WINGS = ["...y", ".ggy", "yg", "yg", "yg", ".ggy", "...y"]
DROP = ["", ".t", "tT", "tT", "tT", ".T", ""]
RING = [".rrr", "r...r", "r...r", "r...r", "r...r", "r...r", ".rrr"]
RING2 = [".rrr", "r...r", "r.R.r", "rRRRr", "r.R.r", "r...r", ".rrr"]
SUN = [".y", "", "yg", "gy", "yg", "", ".y"]
SUN2 = ["y.y", ".g", "yg", "gy", "yg", ".g", "y.y"]
HORN = ["..h", ".h", "gh", "gg", "gh", ".h", "..h"]
HORN2 = ["...h", ".hh", "gh", "gg", "gh", ".hh", "...h"]
GLASS = ["gg", "gg", ".g", ".y", ".g", "gg", "gg"]
SQUARE = ["", "gg", "gy", "gy", "gy", "gg", ""]
LEAF = ["", "..g", ".g", "gg", "gg", ".g", "..g"]
COIL = ["..y", ".y", "yg", ".y", "yg", ".y", "..y"]
HOOK = ["", "", "gg", "gg", "gg", "..gg", "...."]

VAL = "k 121614 i f4ecce o aa9670 g c49840 y ffe184 w fafcf4 s e2cc80 b 968c6e f 18563a F 3c9260 e 0c3024 r c03040"
MUR = "k 0e1c28 i f0f8fa o 86a6b2 t 2c8492 T 84e2dc w f0ffff a 6cccde b 3a788c c 78d8f0 f 144a5c F 2e7a88 p d6e8ec"
MER = "k 423c68 v 4a3080 V 8e6cce r e2e6f4 R b8a0ff s f0f4ff w f0f4ff n 100e1a d 1a143a D 3c307c c d8ccff"
ONI = "k 24140c i d83c30 o 8c1c20 g c49038 y ffe48c w fffcee s f6d078 b b48c4a f a82c28 F e05c40 p fff8e0 c ffeeaa"
DOJ = "k 140e0e i 8a5a38 o 583422 g 5c5854 h d8cab0 w f4e6d8 s c0704a b 5a342c f 3c2620 F 6c4632 p b49468 c e0402c"
KUS = "k 141c10 i dce6a8 o 7c9650 g b09640 y f4e27c w fcffdc s b4e650 b 5a7c34 f 2e5426 F 5c8c3c p d2b45a c e8ff50"
KAB = "k 101218 i 6c7ca0 o 3c4868 g 7c828e y b8bec8 w dce0e6 s 8a909c b 4a4e58 f 2a2c36 F 505664 p a0a4ae c c49a4c"
COU = "k 101a2e i f0f4fa o a4b4cc g 96aabe y e2ecf6 w f4fcff s 82c4ea b 40709c f 1c3260 F 3c5c9a p f0f4fa c b4e6ff"
ARG = "k 180c10 i 40343c o 201a20 g aa783c y ecbc6c w ffe6de s e0483e b 78202a f 30141c F 6c2430 p d8a45c c ff9632"


def recolour(base: str, **new) -> str:
    p = base.split()
    d = dict(zip(p[::2], p[1::2])) | new
    return " ".join(f"{a} {b}" for a, b in d.items())


VAL0 = """
............kkk.
...........kiok.
......kk..kiok..
......kgkkiok...
.......kygok....
......kwkgyk....
.....kwsk.kgk.k.
....kwsk...kkkfk
...kwsk....kfFgk
..kwsk....kfFgk.
.kwsk....kfFek..
.kbk....kfFek...
.kk....kygek....
......kfgek.....
......kfek......
.......kk.......""".split()
MUR0 = """
.............kk.
............kok.
...........kik..
.........kkok...
........ktik....
........kTtk....
.......kwktk..k.
......kwak...kfk
.....kwak...kFfk
....kwak...kFfk.
...kwak...kFfk..
..kwakc..kFfk...
.kwak...kpfk....
.kak.c..kfk.....
..k......k......
....c...........""".split()
MUR1 = """
.............kk.
............kpk.
...........kik..
........kkkok...
.......kTttk....
........kTtk....
.......kwktTk.k.
...c..kwak.k.kfk
.....kwak...kFpk
....kwak...kFfk.
.c.kwak...kpfk..
..kwakc..kFfk...
.kwak...kpfk....
.kak.c..kfk..c..
..k..cc..k......
...c............""".split()
MUR2 = """
...........c.kk.
..c.........kpk.
.cwc.......kik..
..c....kkkkok...
.......kTTtk....
........kwTk....
...c...kwktTk.k.
......kwakTk.kpk
.....kwakkk.kFpk
c...kwak...kFfk.
...kwakc..kpfk..
..kwakcwckFfk.c.
.kwakc.ckpfk.cwc
.kakcwc.kpk...c.
..k..c...k......
................""".split()
MER0 = """
..............kk
.............kvk
............kVk.
........kk.kvk..
.......krrkVk...
......kr.krk....
......kr.krk....
.......krrk.....
......kskk......
.....ksnk....k..
....ksnk..k.kdk.
...ksnk....kDdk.
..ksnk..k.kDrk..
.ksnk....kDdk...
.knk....kDdk....
.kk......kk.....""".split()


def over(rows: list[str], put: dict) -> list[str]:
    g = [list(r) for r in rows]
    for (x, y), s in put.items():
        for i, c in enumerate(s):
            if c != " ":
                g[y][x + i] = c
    return ["".join(r) for r in g]


B8 = "ws ws ws ws ws ws bs"
S7 = "fF fF fF fF fF fF"

SWORDS = [  # weapon ids 165..194
    # chipped old steel, a frayed thread hanging from the grip, no sheath left
    Sword("Threadbare Edge", "k 1c1814 i 8c5a3c o 5a3826 g 6e6458 w d6cec0 s 96887a b 584e48 c c05040",
          icon("io oi io", "ws ws s. ws ws .s bs", put={(8, 4): "gg", (9, 5): "g"}, loose={(14, 3): "c", (15, 4): "c", (14, 5): "c", (13, 6): "c"}),
          ["", "", ".g", "gg", ".g", "", ""], "sssssbssss", "wwww.wwwwwww", "s"),
    # thin as a reed, hardly a guard, bamboo sheath with nodes, ash in the air
    Sword("Ashen Reed", "k 20261f i a8ac94 o 70765e g 8c927c w eef2f0 s b4bebe b 7c868a f 8a8a68 F b8b88c p 5c5e44 c c8ccc8",
          icon("i. o. i.", "w. s. w. w. w. w. s.", "F. F. pp F. F. pp F.", {(9, 4): "gg"}, {(3, 5): "c", (1, 8): "c", (5, 13): "c"}),
          ["", "", "g", "gg", "g", "", ""], "w", "b", "w"),
    # an hourglass for a guard, a black sheath with a mourning band
    Sword("Widow's Hour", "k 140e1e i 38283e o c8a0dc g a08cb4 y f0deff w f6e8ff s aa76d6 b 583a80 f 241a30 F 48345c p c8a0dc c d2a0ff",
          icon("oi io oi", B8, "fF fF pp fF fF fF", {(7, 3): "ggg", (8, 4): "y", (9, 4): "y", (8, 5): "ggg", (10, 6): "g"}, {(3, 4): "c", (1, 7): "c"}),
          GLASS, "sssssy", "w", "w"),
    # correct in everything: square guard, white wrap, a sheath with a white cuff
    Sword("Cold Courtesy", COU, icon("ii oo ii", B8, "pp fF fF fF fF ff", {(8, 4): "ggy", (8, 5): "ygg"}), SQUARE, "s", "w", "w"),
    # a long red blade and a guard like a full stop
    Sword("Last Argument", ARG, icon("io oi", "ws ws ws ws ws ws ws bs", "fF fF fF yy fF fF", {(10, 3): "g", (9, 4): "gy", (10, 5): "g", (8, 3): "g"}), BAR, "sssssssb", "w", "ww"),
    Sword("Valcrest Unbowed", VAL, VAL0, WING, "s", "w", "w"),
    Sword("Cold Courtesy +1", recolour(COU, s="4c9cff", g="b8c8dc", f="142a78", F="3454c0"),
          icon("ii gg ii", B8, "pp fF gg fF fF pp", {(8, 3): "y", (7, 4): "ygy", (8, 5): "ygy", (10, 6): "y"}, {(2, 4): "c", (1, 5): "cwc", (2, 6): "c", (5, 13): "c"}),
          ["..y", ".gg", "yg", "gy", "yg", ".gg", "..y"], "sssc", "w", "ww", loose={9: "c", 18: "c"}),
    Sword("Last Argument +1", recolour(ARG, s="ff7a28", w="fff2c8", b="a02c1c", i="6c2024", F="942c28", y="ffd07c"),
          icon("yo io", "ws ws ws ws ws ws ws bs", "yy fF fF yy fF yy", {(8, 2): "g", (8, 3): "gg", (9, 4): "gy", (10, 5): "gg", (12, 5): "g"}, {(3, 5): "c", (1, 8): "c", (4, 7): "c", (5, 14): "c"}),
          [".gg", ".g", "gg", "gy", "gg", ".g", ".gg"], "ssscss", "w", "yww", loose={7: "c", 13: "c", 20: "c"}),
    # the family seal, cut anew: a red stone in the guard
    Sword("Valcrest Unbowed +1", recolour(VAL, F="48b878", f="1c6c48"),
          over(VAL0, {(9, 4): "r", (5, 2): "kyk", (12, 7): "kgk", (11, 7): "g", (10, 10): "yy", (8, 12): "yg"}), [r.replace("yg", "yr") if i == 3 else r for i, r in enumerate(WINGS)], "s", "w", "yw"),
    # everything green turns to white and gold
    Sword("Valcrest Unbowed +2", recolour(VAL, f="d8d0b4", F="fffbe8", e="a89468", s="ffcc48", y="fff0a8", g="dca038", r="30a868"),
          over(VAL0, {(9, 4): "r", (5, 1): "kyk", (5, 2): "kgyk", (12, 7): "ggk", (11, 7): "k", (13, 6): "yk", (10, 10): "gg", (8, 12): "gg", (2, 4): "y", (1, 5): "yyy", (2, 6): "y", (4, 14): "y", (13, 13): "y"}),
          [r.replace("yg", "yr") if i == 3 else r for i, r in enumerate(WINGS)], "sssssy", "w", "yyw", loose={8: "y", 17: "y"}),
    Sword("Murasame", MUR, MUR0, DROP, "b", "wwa", "aaw", loose={8: "c", 16: "c", 21: "c"}),
    # a round sun for a guard, red wrap, red sheath
    Sword("Onimaru", ONI, icon("ii oi ii", B8, "yf fF fF fF fF yf", {(9, 3): "g", (8, 4): "gyg", (9, 5): "g"}), SUN, "s", "w", "w"),
    # broad and dark, two horns
    Sword("Dojigiri", DOJ, icon("io io io", "wss wbs wbs wbs wbs wbs ss.", "ff pp ff ff pp", {(7, 3): "h", (8, 4): "gg", (9, 5): "gg", (11, 6): "h", (6, 2): "h", (12, 6): "h"}), HORN, "b", "s", "sw"),
    # a leaf-shaped blade with a green vein, a guard like two blades of grass
    Sword("Kusanagi", KUS, icon("io oi io", "sw sws wbs wbs sbs ws bs", "fF Ff fF pp fF Ff", {(7, 2): "g", (8, 3): "g", (9, 4): "yg", (10, 5): "g", (11, 5): "g"}), LEAF, "s", "wwwb", "sw"),
    Sword("Starless Meridian", MER, MER0, RING, "n", "w", "nw", at=4),
    Sword("Murasame +1", recolour(MUR, T="c8fafa", f="183e70", F="3870b0"), MUR1, [".T", ".t", "tT", "tT", "tT", ".T", ".T"], "ab", "wwa", "aaw", loose={6: "c", 11: "c", 16: "c", 21: "c"}),
    Sword("Onimaru +1", recolour(ONI, s="ffd65c", F="ee6a48"),
          icon("yi oi yi", B8, "yy fF fF yy fF yy", {(9, 2): "y", (8, 3): "g", (7, 4): "ygyg", (9, 5): "gg", (9, 6): "y"}, {(14, 4): "p", (13, 5): "p", (15, 5): "p", (2, 5): "c", (4, 3): "c"}),
          SUN2, "sssy", "w", "yw", loose={12: "c"}),
    Sword("Dojigiri +1", recolour(DOJ, s="d0522e", h="efe2c8", F="844e34"),
          icon("ho io io", "wss wbs wcs wbs wcs wbs ss.", "pp ff pp ff pp", {(7, 3): "h", (8, 4): "gg", (9, 5): "gg", (6, 2): "h", (6, 1): "h", (11, 6): "h", (12, 6): "h", (13, 5): "h"}), HORN2, "bbbbc", "s", "sw"),
    Sword("Kusanagi +1", recolour(KUS, s="ccff3c", F="6ea43e"),
          icon("yo oi io", "sw sws wbs wbs sbs ws bs", "pp Ff fF pp fF pp", {(7, 2): "y", (8, 3): "g", (9, 4): "yg", (10, 5): "g", (11, 5): "y"}, {(3, 3): "c", (2, 4): "cc", (2, 5): "c", (1, 6): "c", (5, 13): "c", (4, 14): "c"}),
          LEAF, "sssc", "wwwb", "cw", loose={10: "c", 11: "c", 18: "c"}),
    Sword("Starless Meridian +1", recolour(MER, r="f4f6ff", V="a884f0"),
          over(MER0, {(8, 5): "R", (9, 6): "k", (8, 6): "R", (3, 3): "c", (1, 6): "c", (4, 7): "c", (12, 8): "c", (10, 13): "r"}), RING2, "nnnnR", "w", "nw", at=4, loose={14: "c"}),
    Sword("Murasame +2", recolour(MUR, T="ffffff", t="78bee8", a="96dafa", c="96daff", f="223478", F="5c84d6", b="5a96d2"), MUR2,
          ["T.T", ".T", "tT", "TT", "tT", ".T", "T.T"], "aab", "w", "aww", loose={6: "c", 9: "c", 13: "c", 17: "c", 22: "c"}),
    # the sun is whole, with a chain of beads
    Sword("Onimaru +2", recolour(ONI, f="f0e4c0", F="fffaec", s="ffde58", o="b02826"),
          icon("yi ii yi", B8, "yy fF yy fF yy fF", {(9, 2): "y", (8, 3): "gyg", (7, 4): "ygwg", (8, 5): "gyg", (9, 6): "y"}, {(14, 4): "i", (15, 5): "i", (15, 6): "i", (3, 1): "c", (2, 2): "cwc", (3, 3): "c", (1, 6): "c", (5, 4): "c", (4, 14): "c"}),
          ["y.y.", ".gg", "yg", "gw", "yg", ".gg", "y.y."], "ssy", "w", "yyw", loose={8: "c", 15: "c", 21: "c"}),
    # black iron, golden horns
    Sword("Dojigiri +2", recolour(DOJ, s="e83a28", b="381c20", h="f4c04c", F="7c2a28", f="2a1416", p="d8a040", c="ff8c3c"),
          icon("hi oi hi", "wss wbs wcs wcs wcs wbs ss.", "pp fF pp fF pp fF", {(7, 3): "h", (8, 4): "gh", (9, 5): "hg", (6, 2): "h", (6, 1): "h", (7, 0): "h", (11, 6): "h", (12, 6): "h", (13, 5): "h", (14, 4): "h"}, {(3, 5): "c", (1, 8): "c"}),
          ["..hh", ".hh", "gh", "gg", "gh", ".hh", "..hh"], "bbc", "s", "csw", loose={9: "c", 18: "c"}),
    # the serpent itself round the hilt
    Sword("Kusanagi +2", recolour(KUS, s="e4ff4a", f="203e4c", F="3c7c84", g="d2a83c", i="fff4c0"),
          icon("yo yi yo", "sw sws wcs wcs scs ws bs", "yy Ff yy fF yy Ff", {(6, 3): "y", (7, 2): "yy", (9, 3): "y", (8, 4): "ygy", (8, 5): "yg", (10, 6): "y", (11, 5): "y"}, {(3, 2): "c", (2, 3): "cc", (3, 4): "c", (2, 5): "c", (1, 6): "c", (14, 12): "c", (13, 13): "cc", (13, 14): "c", (5, 13): "c"}),
          COIL, "ssc", "wwwc", "cw", loose={7: "c", 8: "c", 14: "c", 15: "c", 21: "c"}),
    # the circle closes: a golden point on it, the sheath full of stars
    Sword("Starless Meridian +2", recolour(MER, r="ffffff", V="c8a0ff", R="ffd878", D="5a48b4", c="ffffff"),
          over(MER0, {(8, 5): "R", (8, 6): "R", (7, 4): "krRrk", (9, 7): "R", (12, 11): "r", (10, 13): "R", (9, 14): "r", (3, 2): "c", (2, 3): "cRc", (3, 4): "c", (1, 7): "c", (5, 6): "R", (13, 7): "c", (3, 9): "R", (6, 14): "c"}),
          [".rRr", "r...r", "r.R.r", "RRRRR", "r.R.r", "r...r", ".rRr"], "nnR", "w", "Rnw", at=4, loose={10: "c", 17: "R", 22: "c"}),
    # one piece of wood, the grip wrapped in cloth
    Sword("Ironwood Bokken", "k 20140c i e6dcc0 o b4a888 w cc9458 s 96623a b 6c4228 g 6c4228",
          icon("ii oo ii", "ws ws sw ws ws ws bs", put={(8, 4): "ws"}), ["", "", "", "ws", "bb", "", ""], "wwwwsw", "s", "w"),
    # the sword stays inside: iron bands, a cord from the guard round the sheath
    Sword("Ironbound Sheath", "k 101216 i 74685a o 463e38 g 82868e y b8bcc4 w c8ccd4 s 5a5e68 b 383a44 c b4523c f 383a44 F 5a5e68",
          icon("io oi io", "sbb sbb wgg sbb sbb wgg sbb gg.", put={(8, 4): "gy", (7, 6): "c", (8, 7): "c", (9, 6): "c", (10, 6): "c"}),
          ["", "gg", "gy", "gy", "gy", "gg", ""], "ssssw", "bbbbg", "gg"),
    # an iron rod that narrows to its end, with a hook to catch a blade
    Sword("Kabutowari", KAB, icon("io oi io", "wss wbs wbs ws ws ws s.", put={(8, 4): "gy", (5, 4): "g", (5, 5): "g", (6, 4): "g"}), HOOK, "w", "b", "s"),
    Sword("Kabutowari +1", recolour(KAB, i="a83c3c", o="6c2028"),
          icon("yo oi io", "wss wbs wps wbs wps ws ss", put={(8, 4): "gy", (5, 4): "g", (4, 4): "g", (4, 5): "g", (6, 4): "g", (10, 5): "g", (11, 6): "g"}),
          ["", ".g", "gg", "gg", "gg", ".ggg", "...."], "wwwwp", "b", "gs"),
    Sword("Kabutowari +2", recolour(KAB, i="b89040", o="5c4420", s="50545e", b="22242c", g="c49a4c", y="f8dc8c", F="3a3e4a"),
          icon("yo oi yo", "wss wbs wcs wbs wcs ws cc", "cc fF cc fF cc", {(8, 4): "gy", (5, 4): "g", (4, 4): "y", (4, 5): "g", (6, 4): "g", (10, 5): "gy"}),
          [".y", ".g", "gg", "gy", "gg", ".ggy", "...."], "wwc", "b", "ccw"),
]


# For the swords and maces of Soma and Alucard in his hands (they keep the game's own icons): clean steel, plain iron
STEEL = Sword("plain steel", "k 14181e g 8a6a3c y d8b468 w f4f8fc s b4c0cc b 6c7884", ["." * 16] * 16, ["", ".g", "gg", "gy", "gg", ".g", ""], "s", "w", "w")
MACE = Sword("plain iron", "k 101218 g 5c6068 y a8aeb8 w ccd2da s 868c98 b 484c56", ["." * 16] * 16, ["", "", "gg", "gy", "gg", "", ""], "w", "b", "ss")

IRON, YAMATO = 15, 16
LOOK = [*range(15), *([10, 11, 12, 13, 14] * 2), 0, IRON, IRON, IRON, IRON]  # weapon ids 165..194: OwnLook in src/sorin_gear_core.h


def files() -> list[tuple[int, int, Sword | None]]:
    """(graphic byte, look, drawing of the blade; None = the plain one) of every sprite file: b0..be = ids 165..179,
    bf = the maces he borrows, c1 = the Yamato in his hands, c2..d0 = ids 180..194,
    d1 = the plain swords he borrows (BorrowedPicture in src/sorin_gear_core.h)."""
    assert len(SWORDS) == len(LOOK)
    return ([(0xB0 + n, LOOK[n], SWORDS[n]) for n in range(15)] + [(0xBF, IRON, MACE), (0xC1, YAMATO, None), (0xD1, 0, STEEL)]
            + [(0xC2 + n - 15, LOOK[n], SWORDS[n]) for n in range(15, 30)])


def rgba(sw: Sword) -> list[tuple]:
    """The icon's 256 pixels, row by row."""
    return [(*sw.pal[c], 255) if c != "." else (0, 0, 0, 0) for r in sw.rows for c in r]


def header() -> str:
    out = ["// Menu icons of Sorin's own swords, cells 141..170 of the weapon icon sheet (weapon ids 165..194).",
           "// Made by mod_workspace/tools/sorin_art/sword_art.py: change them there and run it.", "",
           "#pragma once", "", "#include <array>", "#include <cstdint>", "#include <iterator>", "",
           '#include "icon_sheet_core.h"', "", "namespace harmony::sorin_icons {", "",
           f"constexpr uint32_t kFirstCell = {FIRST_CELL}u;", "",
           "// Row by row, 5 bits per colour; 0 = transparent", f"inline constexpr icon_sheet::Art kArt[] = {{"]
    for sw in SWORDS:
        px = [0 if a == 0 else 0x8000 | (int(r) >> 3) << 10 | (int(g) >> 3) << 5 | int(b) >> 3 for r, g, b, a in rgba(sw)]
        out.append(f"    {{{{  // {sw.name}")
        out += ["        " + ", ".join(f"0x{p:04X}" if p else "0" for p in px[i:i + 16]) + "," for i in range(0, 256, 16)]
        out.append("    }},")
    out += ["};", "inline constexpr uint32_t kCount = static_cast<uint32_t>(std::size(kArt));", "",
            "constexpr icon_sheet::Icon SheetIcon(uint32_t n) {", "  icon_sheet::Icon icon;",
            "  icon.cell = kFirstCell + n;", "  icon.art = kArt[n];", "  return icon;", "}", "",
            "}  // namespace harmony::sorin_icons", ""]
    return "\n".join(out)


def board(path: str) -> None:
    from PIL import Image
    z, im = 6, Image.new("RGBA", (6 * 190, 5 * 170), (40, 40, 60, 255))
    for n, sw in enumerate(SWORDS):
        x, y = n % 6 * 190, n // 6 * 170
        ic = Image.new("RGBA", (16, 16))
        ic.putdata(rgba(sw))
        im.alpha_composite(ic.resize((16 * z, 16 * z), 0), (x + 40, y + 6))
        h = Image.new("RGBA", (34, 9))
        for (px, py), c in sw.held(27).items():
            h.putpixel((px + 1, py + 4), (*sw.pal[c], 255))
        im.alpha_composite(h.resize((34 * 5, 45), 0), (x + 8, y + 112))
    im.convert("RGB").save(path)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--png")
    n = ap.parse_args()
    if n.png:
        board(n.png)
    else:
        HEADER.write_text(header(), encoding="utf-8", newline="\n")
        print("wrote", HEADER.name)
