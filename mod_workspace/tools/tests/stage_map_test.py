#!/usr/bin/env python3
"""Offline test of stage_map.py's object list and landing spots, and of bot_test.py's Boss Rush landing check.
No game files needed (a made-up 20 x 12 cell map):  python mod_workspace/tools/tests/stage_map_test.py"""
import argparse
import contextlib
import io
import os
import struct
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
os.environ["HOD_BOT_ROOT"] = str(REPO)
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import bot_test as B  # noqa: E402
import stage_map as M  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    if not ok:
        fails += 1
        print(f"FAIL  {what}")


W, H = 20, 12


def make_hit2(path: Path) -> None:
    """Room 1 left of cell x 10, room 2 (the boss room) from there. Solid floor on row 10, a
    three-cell ledge on row 7 (x 12..14) in the boss room."""
    cells = []
    for cy in range(H):
        for cx in range(W):
            room = 1 if cx < 10 else 2
            solid = cy >= 10 or (cy == 7 and 12 <= cx <= 14)
            cells += [room, M.SOLID if solid else 0]
    head = b"*HT*" + struct.pack(">HHII", W, H, 288, 2)
    path.write_bytes(head + bytes(288 - len(head)) + bytes(cells))


def make_set(path: Path) -> None:
    """One enemy (Menace's code, x in half pixels) and three objects (size, x, y, name)."""
    off2, off3 = 32, 64
    head = bytearray(32)
    head[12:16] = struct.pack(">I", off2)
    head[16:20] = struct.pack(">I", off3)
    head[28:30] = struct.pack(">H", 1)
    enemy = struct.pack(">IHH", 0, 2 * 240, 144) + b"last".ljust(24, b"\0")
    objs = b""
    for name, x, y in (("candle", 40, 40), ("bighammer", 216, 96), ("lever_b", 120, 144)):
        objs += struct.pack(">HHH", 16, x, y) + name.encode() + b"\0"
    path.write_bytes(bytes(head) + enemy + objs)


with tempfile.TemporaryDirectory() as tmp:
    hit, st = Path(tmp) / "m_hit.hit2", Path(tmp) / "m_set.dat"
    make_hit2(hit)
    make_set(st)
    hm = M.HitMap(str(hit))
    enemies, objs = M.read_set(str(st))
    check(enemies == [("last", 240, 144)], f"enemy x halved: {enemies}")
    check([o[0] for o in objs] == ["candle", "bighammer", "lever_b"], f"objects read: {objs}")
    boss = M.boss_of(enemies, 3)
    rid = hm.at(*hm.cell(*boss))[0]
    check(rid == 2, f"boss room {rid}")

    rows = M.stage_objects(hm, objs)
    check([r[0] for r in rows] == ["bighammer", "lever_b"], f"decoration left out: {rows}")
    rows = M.stage_objects(hm, objs, finds=["hammer", "candle"])
    check([r[0] for r in rows] == ["candle", "bighammer"], f"--find keeps matches only, decoration too: {rows}")
    check(rows[1][3:] == (2, 0), f"hammer in the boss room, in air: {rows[1]}")

    spots = M.landing_spots(hm, 216, 96, count=3, prefer_room=2)
    check(spots and spots[0] == (0, 216, 96, 2), f"standing on the ledge right at the hammer: {spots}")
    check(all(sy == 96 for _d, _x, sy, _r in spots), f"nearest three are all on the ledge: {spots}")
    check(all(r == 2 for *_x, r in M.landing_spots(hm, 150, 144, count=4, prefer_room=2)),
          "prefer_room puts the boss room's cells first")
    check(M.landing_spots(hm, 216, 96, radius=0) == [(0, 216, 96, 2)], "radius 0 = only the cell itself")
    check(M.describe_spot(hm, 216, 96, 2) == "BOSS ROOM, cell air, floor 1 rows below", M.describe_spot(hm, 216, 96, 2))
    check(M.describe_spot(hm, 40, 170, 2).startswith("room 1, cell SOLID"), M.describe_spot(hm, 40, 170, 2))

    # The --objects / --find / --land-near report runs and names what it found.
    out = io.StringIO()
    a = argparse.Namespace(objects=False, find=["hammer"], land_near=[216.0, 96.0])
    with contextlib.redirect_stdout(out):
        M.object_report(3, hm, enemies, objs, a)
    text = out.getvalue()
    check("bighammer" in text and "(BOSS ROOM)" in text and "stand at (216, 96)" in text, text)
    check("left of the boss" in text, f"side of the boss: {text}")
    check('{"Menace", 216.0f, 96.0f,' in text, f"kBossWarps row printed: {text}")

# bot_test: where Boss Rush put a bot.
want = B.boss_warp_table()[3][0]
tx, ty = want


def log(px, py, target=want, extra=""):
    return (f"[extras] Warped player to Menace ({target[0]}, {target[1]})\n"
            f"[extras] Warp check Menace: player at ({px}, {py}), target ({target[0]}, {target[1]}) - OK\n"
            f"[test] state: main_menu=false in_stage=true chapter=3 peers=1 pos=({px},{py})\n{extra}")


ok, msg = B.rush_landing_result("bot2", log(tx + 3, ty + 40), 3)
check(ok, f"lands on the spot: {msg}")
ok, msg = B.rush_landing_result("bot2", log(tx + 60, ty), 3)
check(not ok and "dx +60" in msg, f"pushed sideways fails: {msg}")
ok, msg = B.rush_landing_result("bot2", log(tx, ty + 400), 3)
check(not ok, f"fell off fails: {msg}")
ok, msg = B.rush_landing_result("bot2", log(tx, ty, target=B.boss_warp_table()[3][1]), 3)
check(not ok and "arena spot" in msg, f"the door spot is not the arena spot: {msg}")
ok, msg = B.rush_landing_result("bot2", log(2600, 1968, target=(2600, 1968)), 3)
check(not ok and "arena spot" in msg, f"the old spot behind Menace fails: {msg}")
check(want == B.RUSH_SPOTS[3], f"kBossWarps puts Chapter 3 on the hammer: {want}")
ok, msg = B.rush_landing_result("bot2", "[test] state: pos=(1,2)\n", 3)
check(not ok and "no Boss Rush warp" in msg, msg)

steps = B.boss_rush_steps(0, "guest", B.build_parser().parse_args(["run", "boss_rush", "--rush-chapter", "3"]))
check(any(s.get("state") == "player" for s in steps) and steps[-2] == {"do": "state"},
      f"boss_rush waits for the player, then logs where it stands: {steps[-4:]}")
check(B.SCENARIOS["boss_rush"].extras_settings.get("rush_warp_into_arena") is True,
      "boss_rush turns 'Warp inside the boss arena' on")

print("stage_map_test: " + ("all passed" if fails == 0 else f"{fails} failed"))
sys.exit(1 if fails else 0)
