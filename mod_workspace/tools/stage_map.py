"""Stage room/collision map reader for HoD (stageNN_NN_hit.hit2 + _set.dat).

hit2 format (verified against enemy/chest placements, 2026-12-18):
  0x00 '*HT*'   0x04 u16 width (cells)   0x06 u16 height (cells)
  0x08 u32 offset of the cell grid (288)   0x0C u32 room count
  0x10 room adjacency table (count, neighbour ids...)   -- not needed here
  grid: width*height big-endian u16 cells, row-major. One cell = 16 x 16 world px.
    high byte = room id (0 = outside the castle), low byte = collision
    (0 = air, 3 = solid, other = slope / one-way platform shapes).

Usage:
  python tools/stage_map.py [--target sandbox] [--png OUTDIR] [--chapter N]
Prints, for each chapter, the boss room, its doorways and how the Boss Rush warp
targets in mod_extras.cpp relate to it, plus a suggested in-room landing spot.

Finding a landing spot next to a stage object (e.g. the Ch3 hammer that hits Menace):
  python tools/stage_map.py --chapter 3 --objects                 # every object of the stage file
  python tools/stage_map.py --chapter 3 --find hammer --find lever  # only names containing these
  python tools/stage_map.py --chapter 3 --land-near X Y            # standable spots closest to (X, Y)
Object x/y are printed as the stage file stores them. Enemy x is in half pixels (verified);
for objects the unit is NOT verified yet: confirm a spot with a warp (bot `warp` action or
`bot_test.py run warp_spots --chapters N`) before it goes in kBossWarps.
"""
from __future__ import annotations

import argparse
import glob
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import hod_paths  # noqa: E402

CELL_W, CELL_H = 16, 16  # fitted 2026-12-18 against chest positions (every chest stands on a floor)
CHAPTER_STAGE = {1: "00", 2: "01", 3: "02", 4: "05", 5: "07", 6: "08",
                 7: "04", 8: "03", 9: "09", 10: "10", 11: "11"}
BOSS_CODE = {1: "fafni", 2: "puppet", 3: "last", 4: "brau", 5: "death", 6: "x1dr00",
             7: "asyu", 8: "DLL_Region", 9: "DLL_PsBeel", 10: "DLL_FcDracula",
             11: "DLL_Ryukotsu"}
SOLID = 3
DECOR = ("candle", "candleDlc", "gearobj")  # stage objects left out of the object lists


def find_file(root_game: str, root_user: str, name: str) -> str | None:
    p = os.path.join(root_game, "assets", "data", "stage", name)
    if os.path.exists(p):
        return p
    hits = glob.glob(os.path.join(root_user, "0000000000000000", "58410A7A", "00000002", "*",
                                  "data", "stage", name))
    return hits[0] if hits else None


class HitMap:
    def __init__(self, path: str):
        d = open(path, "rb").read()
        assert d[:4] == b"*HT*", path
        self.w, self.h = struct.unpack(">HH", d[4:8])
        off = struct.unpack(">I", d[8:12])[0]
        self.rooms = struct.unpack(">I", d[12:16])[0]
        g = d[off:off + self.w * self.h * 2]
        self.room = g[0::2]
        self.col = g[1::2]

    def at(self, cx: int, cy: int):
        if 0 <= cx < self.w and 0 <= cy < self.h:
            i = cy * self.w + cx
            return self.room[i], self.col[i]
        return 0, SOLID

    def cell(self, x: float, y: float):
        return int(x) // CELL_W, int(y) // CELL_H

    def bbox(self, rid: int):
        xs, ys = [], []
        for i, r in enumerate(self.room):
            if r == rid:
                xs.append(i % self.w)
                ys.append(i // self.w)
        return (min(xs), min(ys), max(xs), max(ys)) if xs else None

    def standable(self, cx: int, cy: int, clearance: int = 4) -> bool:
        """Cell (cx,cy) is air with `clearance` air rows above and ground right below."""
        for k in range(clearance):
            if self.at(cx, cy - k)[1] != 0:
                return False
        return self.at(cx, cy + 1)[1] != 0

    def floor_below(self, cx: int, cy: int, limit: int = 60):
        for k in range(limit):
            if self.at(cx, cy + k)[1] != 0:
                return cy + k - 1, k
        return None, None

    def doorways(self, rid: int):
        """Air cells of room `rid` that touch air cells of another room."""
        out = []
        for i, r in enumerate(self.room):
            if r != rid or self.col[i] != 0:
                continue
            cx, cy = i % self.w, i // self.w
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                r2, c2 = self.at(cx + dx, cy + dy)
                if r2 not in (0, rid) and c2 == 0:
                    out.append((cx, cy, r2))
                    break
        return out


def read_set(path: str):
    s = open(path, "rb").read()
    off2 = struct.unpack(">I", s[12:16])[0]
    n2 = struct.unpack(">H", s[28:30])[0]
    enemies = []
    for k in range(n2):
        e = off2 + k * 32
        _, x, y = struct.unpack(">IHH", s[e:e + 8])
        x //= 2  # enemy x is stored in half-pixel units (verified in game 2026-12-18)
        enemies.append((s[e + 8:e + 32].split(b"\0")[0].decode("ascii", "replace"), x, y))
    objs = []
    off3 = struct.unpack(">I", s[16:20])[0]
    for m in re.finditer(rb"[+P]?[A-Za-z][A-Za-z0-9_]{2,30}\x00", s[off3:]):
        i = off3 + m.start()
        psz, x, y = struct.unpack(">HHH", s[i - 6:i])
        if psz < 4000:
            objs.append((m.group()[:-1].decode(), x, y))
    return enemies, objs


def load_warps():
    src = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                       "recomp_build", "pkg", "src", "src", "mod_extras.cpp")
    txt = open(src, encoding="utf-8").read()
    body = txt[txt.index("kBossWarps[12]"):]
    rows = re.findall(r'\{"([^"]+)",\s*([\d.]+)f,\s*([\d.]+)f,\s*([\d.]+)f,\s*([\d.]+)f', body)
    return {i: (n, float(x), float(y), float(ax), float(ay)) for i, (n, x, y, ax, ay) in
            enumerate(rows) if i >= 1 and i <= 11}


def suggest_landing(hm: HitMap, rid: int, boss_c, doors):
    """Standable cell inside the boss room, close to a doorway, at least 6 cells from the boss."""
    best = None
    for (dx, dy, _r2) in doors:
        for ox in range(-8, 9):
            for oy in range(-6, 12):
                cx, cy = dx + ox, dy + oy
                if hm.at(cx, cy)[0] != rid or not hm.standable(cx, cy):
                    continue
                if abs(cx - boss_c[0]) < 6 and abs(cy - boss_c[1]) < 6:
                    continue
                score = abs(ox) + abs(oy)
                if best is None or score < best[0]:
                    best = (score, cx, cy)
    return best


def pick_spots(hm: HitMap, rid: int, boss_c, doors, prefer_xy):
    """Return (arena_cell, door_cell) for the doorway closest to prefer_xy.

    arena: standable cell of the boss room 3..12 cells in from the doorway, >= 6 cells from the boss.
    door:  standable cell of the neighbouring room 2..8 cells outside the same doorway.
    """
    if not doors:
        # Sealed arena (Brauner): the standable cell farthest from the boss, 4 cells off the wall.
        bb = hm.bbox(rid)
        cells = [(cx, cy) for cx in range(bb[0] + 4, bb[2] - 3) for cy in range(bb[1], bb[3] + 1)
                 if hm.at(cx, cy)[0] == rid and hm.standable(cx, cy)]
        if not cells:
            return None, None
        far = max(cells, key=lambda c: abs(c[0] - boss_c[0]) + abs(c[1] - boss_c[1]))
        return far, far
    px, py = prefer_xy[0] / CELL_W, prefer_xy[1] / CELL_H
    groups = {}
    for dx, dy, r2 in doors:
        groups.setdefault(r2, []).append((dx, dy))
    ranked = sorted(groups.items(), key=lambda kv: min(abs(c[0] - px) + abs(c[1] - py) for c in kv[1]))
    for r2, cells in ranked:
        cx_door = sorted(c[0] for c in cells)[len(cells) // 2]
        rows = [c[1] for c in cells]
        mid_y = (min(rows) + max(rows)) // 2
        bb = hm.bbox(rid)
        inward = 1 if cx_door <= (bb[0] + bb[2]) // 2 else -1
        if max(rows) - min(rows) > 8 * (max(c[0] for c in cells) - min(c[0] for c in cells) + 1):
            pass
        arena = door = None
        for step in range(3, 25):
            for oy in sorted(range(-6, 10), key=abs):
                cx, cy = cx_door + inward * step, mid_y + oy
                if hm.at(cx, cy)[0] == rid and hm.standable(cx, cy) and \
                        not (abs(cx - boss_c[0]) < 8 and abs(cy - boss_c[1]) < 8):
                    arena = (cx, cy)
                    break
            if arena:
                break
        for step in range(4, 17):
            for oy in sorted(range(-6, 10), key=abs):
                cx, cy = cx_door - inward * step, mid_y + oy
                if hm.at(cx, cy)[0] == r2 and hm.standable(cx, cy):
                    door = (cx, cy)
                    break
            if door:
                break
        if arena:
            return arena, door
    # No side doorway works (e.g. the room opens through its floor): nearest standable cell
    # of the boss room to any doorway, away from the boss.
    best = None
    for dx, dy, _r2 in doors:
        for ox in range(-24, 25):
            for oy in range(-12, 24):
                cx, cy = dx + ox, dy + oy
                if hm.at(cx, cy)[0] != rid or not hm.standable(cx, cy):
                    continue
                if abs(cx - boss_c[0]) < 8 and abs(cy - boss_c[1]) < 8:
                    continue
                score = abs(ox) + abs(oy)
                if best is None or score < best[0]:
                    best = (score, cx, cy, _r2, dx, dy)
    if best:
        door = None
        r2, dx, dy = best[3], best[4], best[5]
        for rad in range(1, 24):
            for ox in range(-rad, rad + 1):
                for oy in range(-rad, rad + 1):
                    cx, cy = dx + ox, dy + oy
                    if hm.at(cx, cy)[0] == r2 and hm.standable(cx, cy):
                        door = (cx, cy)
                        break
                if door:
                    break
            if door:
                break
        return (best[1], best[2]), door
    return None, None


def stage_objects(hm: HitMap, objs, finds=None, skip=DECOR):
    """[(name, x, y, room, collision)] of the stage file's objects, in file order.

    finds: lower-case substrings; an object is kept when its name contains any of them
    (then nothing is skipped). Without finds, the decoration in `skip` is left out."""
    out = []
    for n, x, y in objs:
        if finds:
            if not any(f in n.lower() for f in finds):
                continue
        elif n in skip:
            continue
        r, col = hm.at(*hm.cell(x, y))
        out.append((n, x, y, r, col))
    return out


def landing_spots(hm: HitMap, x: float, y: float, count: int = 5, radius: int = 24, prefer_room: int | None = None):
    """Standable cells closest to world (x, y): [(dist_px, spot_x, spot_y, room)], nearest first.

    The spot is spot_xy() of the cell (16 px above its floor, the kBossWarps convention).
    With prefer_room, cells of that room come before cells of other rooms."""
    cx0, cy0 = hm.cell(x, y)
    found = []
    for cy in range(cy0 - radius, cy0 + radius + 1):
        for cx in range(cx0 - radius, cx0 + radius + 1):
            r, col = hm.at(cx, cy)
            if col != 0 or not hm.standable(cx, cy):
                continue
            sx, sy = spot_xy((cx, cy))
            d = ((sx - x) ** 2 + (sy - y) ** 2) ** 0.5
            other = 0 if prefer_room is None or r == prefer_room else 1
            found.append((other, d, sx, sy, r))
    found.sort()
    return [(round(d), sx, sy, r) for _o, d, sx, sy, r in found[:count]]


def describe_spot(hm: HitMap, x: float, y: float, boss_rid: int) -> str:
    """Room, cell kind and floor under a world spot (as the report does for the warp table)."""
    c = hm.cell(x, y)
    r, col = hm.at(*c)
    fy, dist = hm.floor_below(*c)
    where = "BOSS ROOM" if r == boss_rid else f"room {r}"
    kind = "SOLID" if col == SOLID else ("air" if col == 0 else f"shape {col}")
    floor = f"floor {dist} rows below" if dist is not None else "no floor in the collision map"
    return f"{where}, cell {kind}, {floor}"


def spot_xy(cell):
    """World position 16 px above the floor of a standable cell (the old warp table's convention)."""
    return cell[0] * CELL_W + CELL_W // 2, (cell[1] + 1) * CELL_H - 16


def render(hm: HitMap, path: str, marks, crop=None, scale=4):
    from PIL import Image, ImageDraw
    x0, y0, x1, y1 = crop or (0, 0, hm.w - 1, hm.h - 1)
    im = Image.new("RGB", ((x1 - x0 + 1) * scale, (y1 - y0 + 1) * scale))
    dr = ImageDraw.Draw(im)
    for cy in range(y0, y1 + 1):
        for cx in range(x0, x1 + 1):
            r, c = hm.at(cx, cy)
            col = (60, 60, 60) if c == SOLID else ((0, 0, 0) if c == 0 else (190, 190, 190))
            if c == 0 and r and marks.get("room") == r:
                col = (40, 0, 0)
            dr.rectangle([(cx - x0) * scale, (cy - y0) * scale,
                          (cx - x0 + 1) * scale - 1, (cy - y0 + 1) * scale - 1], fill=col)
    for (x, y, color) in marks.get("points", []):
        X, Y = (x / CELL_W - x0) * scale, (y / CELL_H - y0) * scale
        dr.ellipse([X - 4, Y - 4, X + 4, Y + 4], outline=color, width=2)
    im.save(path)


def boss_of(enemies, ch: int):
    return next(((x, y) for n, x, y in enemies if n == BOSS_CODE[ch]), None)


def object_report(ch: int, hm: HitMap, enemies, objs, a) -> None:
    """--objects / --find / --land-near for one chapter."""
    warps = load_warps()
    boss = boss_of(enemies, ch)
    rid = hm.at(*hm.cell(*boss))[0] if boss else -1
    name = warps[ch][0] if ch in warps else f"Ch{ch}"
    print(f"Ch{ch} {name}: map {hm.w}x{hm.h} cells, boss {BOSS_CODE[ch]} at "
          f"{boss if boss else 'not found'} in room {rid}")
    if a.objects or a.find:
        finds = [f.lower() for f in a.find] if a.find else None
        rows = stage_objects(hm, objs, finds)
        print(f"  {len(rows)} object(s){' matching ' + ', '.join(a.find) if a.find else ''} "
              f"(x, y as stored; room {rid} = boss room):")
        for n, x, y, r, col in rows:
            side = ""
            if boss:
                side = " left of the boss" if x < boss[0] else (" right of the boss" if x > boss[0] else " level with the boss")
            print(f"    {n:<24} ({x:>5},{y:>5})  room {r:>3}{' (BOSS ROOM)' if r == rid else ''}{side}")
            if finds:
                for d, sx, sy, r2 in landing_spots(hm, x, y, count=3, prefer_room=r or rid):
                    print(f"        stand at ({sx}, {sy}): {d} px away, room {r2}")
    if a.land_near:
        x, y = a.land_near
        print(f"  ({x:.0f}, {y:.0f}) itself: {describe_spot(hm, x, y, rid)}")
        if boss:
            print(f"  boss at ({boss[0]}, {boss[1]}): this point is {x - boss[0]:+.0f} px in x, {y - boss[1]:+.0f} px in y from it")
        here = hm.at(*hm.cell(x, y))[0]
        spots = landing_spots(hm, x, y, count=5, prefer_room=here or rid)  # the point's own room first
        if not spots:
            print("  no standable cell within 24 cells (the spot may stand on a gimmick that the collision map lacks)")
        for d, sx, sy, r in spots:
            print(f"    stand at ({sx}, {sy}): {d} px away, room {r}{' (BOSS ROOM)' if r == rid else ''}")
        if spots and ch in warps:
            _n, wx, wy, ax, ay = warps[ch]
            sx, sy = spots[0][1], spots[0][2]
            print(f"  kBossWarps row with the nearest spot as the arena spot (door spot unchanged):")
            print(f'    {{"{name}", {sx:.1f}f, {sy:.1f}f, {ax:.1f}f, {ay:.1f}f, "..."}},')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", default="sandbox")
    ap.add_argument("--png", default=None, help="write one overlay PNG per chapter here")
    ap.add_argument("--cpp", action="store_true", help="print a kBossWarps-style table")
    ap.add_argument("--chapter", type=int, choices=range(1, 12), metavar="1-11", help="only this chapter")
    ap.add_argument("--objects", action="store_true", help="list the stage file's objects (needs --chapter)")
    ap.add_argument("--find", action="append", metavar="TEXT",
                    help="only objects whose name contains TEXT (any case; repeatable), with spots to stand on")
    ap.add_argument("--land-near", nargs=2, type=float, metavar=("X", "Y"),
                    help="standable spots closest to this world point (needs --chapter)")
    a = ap.parse_args()
    if (a.objects or a.find or a.land_near) and not a.chapter:
        ap.error("--objects, --find and --land-near need --chapter")
    game = str(hod_paths.game_dir(a.target))
    user = str(hod_paths.user_root(a.target))
    warps = load_warps()
    cpp = []
    for ch in ([a.chapter] if a.chapter else range(1, 12)):
        st = CHAPTER_STAGE[ch]
        hp = find_file(game, user, f"stage00_{st}_hit.hit2")
        sp = find_file(game, user, f"stage00_{st}_set.dat")
        if not hp or not sp:
            print(f"Ch{ch}: stage files missing")
            continue
        hm = HitMap(hp)
        enemies, objs = read_set(sp)
        if a.objects or a.find or a.land_near:
            object_report(ch, hm, enemies, objs, a)
            continue
        boss = boss_of(enemies, ch)
        bc = hm.cell(*boss)
        rid = hm.at(*bc)[0]
        bb = hm.bbox(rid)
        doors = hm.doorways(rid)
        name, wx, wy, ax, ay = warps[ch]
        print(f"Ch{ch:<2} {name:<14} boss {BOSS_CODE[ch]} at ({boss[0]},{boss[1]}) room {rid} "
              f"world x {bb[0]*CELL_W}-{(bb[2]+1)*CELL_W} y {bb[1]*CELL_H}-{(bb[3]+1)*CELL_H}")
        side = {}
        for dx, dy, r2 in doors:
            side.setdefault(r2, []).append((dx, dy))
        for r2, cells in side.items():
            xs = [c[0] for c in cells]
            ys = [c[1] for c in cells]
            print(f"      doorway to room {r2}: x {min(xs)*CELL_W}-{(max(xs)+1)*CELL_W} "
                  f"y {min(ys)*CELL_H}-{(max(ys)+1)*CELL_H}")
        for tag, x, y in (("warp", wx, wy), ("alt ", ax, ay)):
            print(f"      {tag} ({x:.0f},{y:.0f}): {describe_spot(hm, x, y, rid)}")
        arena, door = pick_spots(hm, rid, bc, doors, boss)
        if arena:
            ax2, ay2 = spot_xy(arena)
            dx2, dy2 = spot_xy(door) if door else (ax2, ay2)
            print(f"      arena spot: ({ax2}, {ay2})   door spot: ({dx2}, {dy2})")
            cpp.append((ch, name, ax2, ay2, dx2, dy2))
        else:
            cpp.append((ch, name, wx, wy, ax, ay))
        near = [(n, x, y) for n, x, y in objs if hm.at(*hm.cell(x, y))[0] == rid
                and n not in DECOR]
        if near:
            print("      objects in boss room:", ", ".join(f"{n}@{x},{y}" for n, x, y in near))
        if a.png:
            os.makedirs(a.png, exist_ok=True)
            pad = 12
            crop = (max(0, bb[0] - pad), max(0, bb[1] - pad), min(hm.w - 1, bb[2] + pad),
                    min(hm.h - 1, bb[3] + pad))
            pts = [(boss[0], boss[1], (255, 0, 0)), (wx, wy, (0, 140, 255)), (ax, ay, (0, 255, 255))]
            if arena:
                pts.append(spot_xy(arena) + ((0, 255, 0),))
            if door:
                pts.append(spot_xy(door) + ((255, 255, 0),))
            pts += [(x, y, (255, 0, 255)) for n, x, y in near]
            render(hm, os.path.join(a.png, f"ch{ch:02d}_boss.png"), {"room": rid, "points": pts}, crop)

    if a.cpp:
        print("\n// arena (x, y), boss door (alt_x, alt_y)")
        for ch, name, x, y, dx, dy in cpp:
            print(f'    {{"{name}", {x:.1f}f, {y:.1f}f, {dx:.1f}f, {dy:.1f}f, ...}},  // Ch{ch}')


if __name__ == "__main__":
    main()
