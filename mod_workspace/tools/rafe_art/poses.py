"""What Rafe does in every animation of his sprite file.

BASE   animation number of the base character (Jonathan, 0..82) -> what Rafe does in it, so the game code that plays
       animation N gets the matching action. Same length and boxes as the base; only LOOPS may have a length of their own.
MOVES  his own animations, appended after the base ones (numbers 83..98). Never renumber: the game code plays them by number.

A line is a list of (picture, ticks). Pictures are "set.number" in pics.json; the last one stays for the rest of the time.
Alex chose the look and timing of idle, run, jump and whip swing (2026-12-28): the arm is held back until tick 16, the whip is
out at 19 and gone after 34; he leans a little in the air, his hands move and his legs stay close together.
"""
from __future__ import annotations


def film(name: str, ids, ticks) -> list[tuple[str, int]]:
    """Pictures of a set; `ticks` = each, or one number per picture."""
    ids = list(ids)
    return [(f"{name}.{i}", t) for i, t in zip(ids, ticks if isinstance(ticks, (list, tuple)) else [ticks] * len(ids))]


def pick(name: str, *pairs) -> list[tuple[str, int]]:
    return [(f"{name}.{i}", t) for i, t in pairs]


IDLE = film("idle", range(16), 6)
RUN = film("run", range(16), 5)
LOW = film("crouch", range(8, 15), 7)
RISE = pick("leap", (0, 2), (1, 4), (2, 3), (3, 3), (4, 2), (5, 3), (6, 3), (7, 2), (8, 3))
FALL = pick("leap", (8, 2), (9, 2), (10, 2), (11, 3), (12, 3), (13, 3), (14, 4), (15, 4))
HOVER = pick("leap", (13, 5), (14, 5), (15, 5)) * 3
LAND = pick("leap", (16, 4), (17, 4))
TOUCH = film("land", range(0, 8), 3)                       # both feet, one hand on the floor
RISE_UP = pick("land", (8, 3), (9, 4), (10, 5))
RECOVER = pick("swing", (10, 4), (11, 4), (12, 4), (13, 4), (14, 4), (15, 4))
ROLL = film("roll", range(7), 2)

# which picture of the swing shows at which tick
SWING = ((0, 4), (1, 5), (2, 8), (3, 2), (4, 3), (5, 3), (6, 3), (7, 3), (8, 4))


def swing(name: str) -> list[tuple[str, int]]:
    return pick(name, *SWING)


MAGIC = ((0, 2), (1, 2), (2, 3), (3, 2), (4, 2), (5, 2), (6, 5), (8, 6), (9, 4))
THROW = ((1, 3), (2, 3), (3, 4), (4, 2), (5, 3), (6, 5), (7, 5), (8, 4), (9, 4))
THRUST = ((3, 4), (4, 2), (5, 3), (6, 6), (7, 6), (8, 4), (9, 3))
POWER = pick("crush", (0, 3), (1, 3)) + film("crush", (2, 3, 4, 5, 6), 5) * 3
TAUNT = film("taunt", range(12), [5, 5, 6, 6, 6, 7, 6, 6, 8, 6, 5, 5])
HURT = pick("hurtf", (1, 3), (2, 3), (3, 4), (4, 4), (5, 4), (6, 4), (7, 4), (8, 3), (9, 3))
SMASH = lambda low, air: pick("swing" + low + air, (0, 6), (1, 6), (2, 8), (3, 3), (4, 4), (5, 5), (6, 6), (7, 5), (8, 5))
IDLE_IN = pick("land", (10, 4)) + IDLE

LOOPS = {1, 5}
BASE: dict[int, list[tuple[str, int]]] = {
    0: IDLE, 1: RUN, 32: film("run", range(8), 4), 35: RECOVER + IDLE,
    2: film("start", range(4), 3),
    3: pick("stop", (7, 3), (6, 3), (5, 3), (4, 3)) + film("start", range(4), 3),
    4: film("stop", range(10), 3),
    5: LOW, 6: film("crouch", range(0, 9), 3), 7: RISE_UP + IDLE, 13: film("crouch", range(1, 9), 3),
    8: RISE, 11: RISE, 9: FALL + HOVER, 79: RISE + FALL + HOVER,
    10: film("twice", range(11), 3) + HOVER, 33: pick("leap", (8, 3), (9, 2)),
    12: LAND + IDLE, 31: LAND + IDLE,
    14: pick("back", (0, 2), (1, 3), (2, 3), (3, 4), (4, 4), (5, 4), (6, 4), (7, 4), (8, 3), (9, 4)) + IDLE,
    15: film("slide", range(9), 4), 44: film("rush", (2, 3, 4, 5, 6, 7, 8, 9), 6),
    16: ROLL + film("crouch", range(3, 9), 2), 26: ROLL + ROLL[:3] + film("crouch", range(3, 9), 3),
    28: film("roll", range(6), 2), 78: pick("slide", (8, 3)) + ROLL + film("crouch", range(3, 9), 4),
    29: film("dive", (1, 2, 3, 4, 5, 6), 2), 30: film("stomp", (3, 5), 3),
    # the whip: standing, crouching, in the air, down from the air; 70 = held out
    34: swing("swing"), 36: swing("swing_low"), 38: swing("swing_air"),
    66: pick("swing_air", *SWING[:3], (3, 2)) + pick("swing_down", (0, 5), (1, 5), (2, 6)),
    70: pick("swing", (4, 3), (5, 3), (6, 3), (7, 4), (8, 5), (9, 13)),
    37: film("crouch", range(4, 15), 5), 40: RECOVER + IDLE, 42: film("crouch", range(4, 15), 5),
    # cards and everything thrown or cast
    21: pick("magic_low", *MAGIC) + LOW, 27: pick("tower", (0, 2), (1, 1), (4, 3), (5, 5), (6, 5), (7, 5), (8, 5), (9, 5)),
    20: HURT, 22: HURT + IDLE, 23: pick("hurtf", (1, 2), (2, 3), (3, 6), (4, 6), (5, 6), (6, 6), (7, 6)),
    57: pick("hurtf", (1, 5), (2, 5), (3, 5), (4, 5), (5, 6)), 71: pick("hurtb", (0, 5), (1, 5), (2, 5), (3, 5), (4, 6)),
    24: POWER, 59: film("crush", (2, 3, 4), 6), 62: POWER, 58: film("crush", (2, 3, 4, 5), 6), 60: pick("magic_air", (6, 1)),
    25: film("dead", range(15), [4, 4, 4, 4, 4, 5, 5, 5, 5, 3, 3, 3, 4, 6, 14]),  # state 31: his HP is gone
    17: pick("throw", *THROW), 18: pick("throw_air", (3, 2), (4, 2), (5, 2), (6, 6), (7, 6)),
    39: pick("throw", *THROW), 41: pick("throw_low", *THROW), 43: pick("throw_air", *THROW),
    45: pick("throw", (2, 5), (3, 5)), 46: pick("tower", (4, 3), (5, 4)),
    49: SMASH("", ""), 63: SMASH("", ""), 50: SMASH("_low", ""), 64: SMASH("_low", ""), 51: SMASH("_air", ""), 65: SMASH("_air", ""),
    52: pick("throw", *THRUST), 54: pick("throw_low", *THRUST), 56: pick("throw_air", *THRUST),
    72: pick("throw", *THROW), 73: pick("throw_low", *THROW), 74: pick("throw_air", *THROW),
    75: pick("throw", *THRUST), 76: pick("throw_low", *THRUST), 77: pick("throw_air", *THRUST),
    53: RISE_UP + IDLE, 55: film("crouch", range(4, 15), 5),
    47: pick("rush", (0, 4)) + film("dive", range(1, 7), 4), 61: pick("throw", *THROW) + swing("swing") + IDLE,
    19: TAUNT + IDLE + TAUNT + IDLE + IDLE, 48: TAUNT + IDLE,
    67: [("stone.0", 1)], 68: [("stone.0", 24)], 69: pick("rush", (2, 5), (3, 5)) + film("stop", range(4, 10), 3) + IDLE,
    80: film("guard_in", (0, 1), 10), 81: pick("guard_in", (1, 25)), 82: pick("guard_in", (1, 30)),
}

# name, loop, line. Numbers 83, 84, ...
MOVES: list[tuple[str, bool, list[tuple[str, int]]]] = [
    ("whip_run", False, [(f"swing_run.{t}", 1) for t in range(35)]),                                  # 83: use it instead of 34 while he runs
    ("card", False, pick("magic", (2, 1), (3, 1), (4, 1), (5, 2), (6, 5), (8, 5), (9, 3))),               # 84: the Magician, 0.3 s
    ("card_low", False, pick("magic_low", (2, 1), (3, 1), (4, 1), (5, 2), (6, 5), (8, 5), (9, 3))),       # 85
    ("card_air", False, pick("magic_air", (2, 1), (3, 1), (4, 1), (5, 2), (6, 5), (8, 5), (9, 3))),       # 86
    ("rush", True, pick("rush", (0, 1)) + film("rush", range(1, 10), 3)),                                 # 87: the Chariot, Flame and Storm
    ("rush_ice", True, pick("ice", (0, 2)) + film("ice", range(1, 9), 4)),                                # 88: the Chariot, Frost
    ("tower", False, pick("tower", (0, 2), (1, 2), (2, 3), (3, 4), (4, 4), (5, 4), (6, 5), (7, 5), (9, 5), (10, 3), (11, 3), (12, 3), (13, 3))),  # 89
    ("moon_in", False, film("guard_in", (0, 1), 3)),                                                  # 90
    ("moon", True, film("guard", range(24), 2)),                                                      # 91
    ("moon_out", False, pick("guard_in", (1, 4), (0, 5))),                                            # 92
    ("hurt", False, HURT),                                                                            # 93
    ("hurt_back", False, film("hurtb", range(9), [3, 3, 4, 4, 4, 4, 3, 3, 3])),                           # 94
    ("blown", False, film("blown", range(9), [4, 4, 4, 4, 4, 4, 4, 5, 30])),                              # 95
    ("dead", False, film("dead", range(15), [5, 5, 5, 6, 8, 8, 8, 8, 8, 4, 4, 4, 6, 8, 30])),              # 96
    ("crush", True, POWER),                                                                           # 97: dual crush
    ("taunt", False, TAUNT),                                                                          # 98
]

# Where he can be hit in his own moves: as in this animation of the base character. Not while he is hurt or dead.
BODY = {"whip_run": 34, "card": 0, "card_low": 5, "card_air": 9, "rush": 0, "rush_ice": 0, "tower": 0, "moon_in": 0, "moon": 0, "moon_out": 0,
        "crush": 0, "taunt": 0}
