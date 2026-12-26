#!/usr/bin/env python3
"""Balance lab: whole boss fights worked out from single moves, for perfect, average and careless play.

One recording in the game gives the raw facts (how often a weapon hits, how long a skill takes, how fast MP
comes back); everything else is combined here, so a number can be tried in a second instead of in a bot run.

  * The cast: weapon hits at their measured rate plus their best skill for as long as the MP lasts.
  * Sorin: his real rules, step by step (60 per second). Every number is read from sorin_moves_core.h and
    sorin_gear_core.h, so a change there shows here at once; `--set draw_power=1.5` tries one without editing.
  * A fight starts with full MP and ends when the boss's HP is gone. Damage per second = boss HP / time,
    averaged over the bosses, with their defence and resistances.
  * PLAY says what perfect, average and careless mean, and is the same for everyone.

  python tools/balance_lab.py --root E:/Games/HoD_Modded --timing FILE            # table per tier
  python tools/balance_lab.py ... --sorin                                         # his swords one by one
  python tools/balance_lab.py ... --bosses                                        # per boss, best sword for it
  python tools/balance_lab.py ... --mobs                                          # crowds: hits to kill, reach
  python tools/balance_lab.py ... --check bots-balance/balance_probe.json         # model against a recording

Output comes from your own game files: never commit it.
"""
from __future__ import annotations

import argparse
import json
import random
import re
import sys
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import balance_model as bm  # noqa: E402

SRC = HERE.parent / "recomp_build" / "pkg" / "src" / "src"
STEP = 1.0 / 60.0
SORIN = 12


@dataclass(frozen=True)
class Play:
    """How well somebody plays. The first two hold for every character, the rest is about skills and timing."""
    uptime: float      # share of the fight spent attacking (the rest: walking, dodging, being hit)
    accuracy: float    # share of the hits made that connect
    skills: float      # share of the affordable skills really used
    hurt_every: float  # seconds between two hits taken
    perfect: float     # Sorin: share of the draws let go inside the window
    react: float       # Sorin: seconds after the glint he lets go
    late: float        # Sorin: seconds after the glint when he misses the window
    space: float       # how much of the reach problem below he feels (0 = always stands right)


PLAY = {"perfect": Play(0.95, 0.97, 1.0, 20.0, 0.95, 0.05, 0.25, 0.4),
        "average": Play(0.75, 0.85, 0.5, 8.0, 0.50, 0.08, 0.30, 0.7),
        "careless": Play(0.60, 0.70, 0.2, 5.0, 0.15, 0.10, 0.40, 1.0)}
IDEAL = Play(1.0, 1.0, 1.0, 1e9, 1.0, 0.03, 0.30, 0.0)  # what the bot does on a boss that stands still

# Until a recording says otherwise (see --timing): seconds a skill keeps its user from attacking and MP per second.
CAST_TIME = 0.7
MP_REGEN = 1.0

# Hits that connect on a boss that moves, next to a hit with a long reach (a perfect draw: 61%). From `lab --live` on
# the Ch2, 5, 7 and 9 bosses: a sword or a fist about 48%, the swing that starts Sorin's draw 37%.
NEAR_HITS = 0.8
SWING_HITS = 0.6
BLADE_HITS = 0.8  # guess: they circle 106 around him


def connects(share: float, play: Play) -> float:
    return 1.0 - (1.0 - share) * play.space


# ---- Sorin's numbers, from the C++ headers -----------------------------------------------

def read_kit(changes: dict | None = None) -> dict:
    core = (SRC / "sorin_moves_core.h").read_text(encoding="utf-8")
    gear = (SRC / "sorin_gear_core.h").read_text(encoding="utf-8")
    body = re.search(r"struct Tuning \{(.*?)\n\};", core, re.S).group(1)
    body = re.sub(r"//.*", "", body)
    kit = {}
    for line in re.findall(r"(?:float|int) ([^;]+);", body):
        for part in line.split(","):
            name, value = part.split("=")
            kit[name.strip()] = float(value.strip().rstrip("f"))
    for name in ("kFarBeats", "kDashBeats", "kPerfectBeats"):
        text = re.search(name + r"\[\] = \{(.*?)\};", core, re.S).group(1)
        kit[name] = [(float(a), float(b)) for a, b in re.findall(r"\{([\d.]+)f, ([\d.]+)f\}", text)]
    rows = re.search(r"kDrawTraits\[kSwordLooks\] = \{(.*?)\n\};", gear, re.S).group(1)
    ult = (SRC / "sorin_ultimate_core.h").read_text(encoding="utf-8")
    for name in ("cost", "power", "time", "burst"):  # his ultimate, as ult_cost and so on
        kit["ult_" + name] = float(re.search(r"(?:int|float) " + name + r" = ([\d.]+)", ult).group(1))
    kit["traits"] = [tuple(int(x) for x in m) for m in re.findall(r"\{(\d+), (\d+), (\d+), (\d+)\}", rows)]
    borrowed = re.search(r"kBorrowedTraits = \{(\d+), (\d+), (\d+), (\d+)\}", gear)
    kit["borrowed"] = tuple(map(int, borrowed.groups())) if borrowed else kit["traits"][0]
    for name, value in (changes or {}).items():
        if m := re.fullmatch(r"traits(\d+)", name):
            kit["traits"][int(m.group(1))] = tuple(int(x) for x in value.split("/"))
        elif name == "borrowed":
            kit["borrowed"] = tuple(int(x) for x in value.split("/"))
        elif name in ("kFarBeats", "kDashBeats", "kPerfectBeats"):
            kit[name] = [(t, float(s)) for (t, _), s in zip(kit[name], value.split("/"))]
        elif name in kit:
            kit[name] = float(value)
        else:
            raise SystemExit(f"[ERROR] no number called {name}")
    return kit


def look_of(iid: int) -> int:
    """OwnLook / the default of TraitsForWeapon in sorin_gear_core.h."""
    if iid == 240:
        return 16
    if not 165 <= iid < 195:
        return 0
    if iid >= 190:
        return 0 if iid == 190 else 15
    n = iid - 165
    return n if n < 15 else 10 + (n - 10) % 5


def traits_of(kit: dict, iid: int) -> tuple:
    return kit["traits"][look_of(iid)] if iid == 240 or 165 <= iid < 195 else kit["borrowed"]


# ---- A fight as a list of hits -----------------------------------------------------------

@dataclass
class Fight:
    hits: list      # (time, power x ATK, source)
    mp_spent: dict  # source -> MP


def sorin_fight(kit: dict, trait: tuple, play: Play, seconds: float, mp_max: float, regen: float, *,
                moves: frozenset = frozenset(("swing", "draw", "blades", "far", "awake")), near: bool = True,
                pips: int = 0, seed: int = 1, blade_share: float = 0.9) -> Fight:
    """His rules from sorin_moves.cpp (DrawCharge, Focus, the skills' costs and waits), played by a bot that
    holds the attack button again as soon as a draw is out, keeps the blades up and spends spare MP on distant cuts."""
    rng = random.Random(seed)
    power, charge, reach, back = trait[0] / 100.0, trait[1] / 100.0, trait[2] / 100.0, trait[3]
    hits, spent = [], {}
    mp, t = mp_max, 0.0
    held, wait, idle = 0.0, 0.0, 0.0
    awake, bright = False, 0
    blade_age, far_wait, busy = -1.0, 0.0, 0.0
    next_hurt = play.hurt_every
    letting_go = None  # seconds after the glint this draw is let go
    down = False

    def focus() -> float:
        return (1.0 + kit["focus_power"] * pips) * (kit["awake_power"] if awake else 1.0)

    chance = {"swing": connects(SWING_HITS, play), "blades": connects(BLADE_HITS, play)}

    def hit(at: float, p: float, source: str) -> None:
        if rng.random() < play.accuracy * chance.get(source, 1.0):
            hits.append((at, p, source))

    def spend(cost: float, source: str) -> bool:
        nonlocal mp
        if mp < cost:
            return False
        mp -= cost
        spent[source] = spent.get(source, 0.0) + cost
        return True

    while t < seconds:
        t += STEP
        mp = min(mp + regen * STEP, mp_max)
        wait, far_wait, busy = max(0.0, wait - STEP), max(0.0, far_wait - STEP), max(0.0, busy - STEP)
        if awake:
            mp -= kit["awake_mp_per_s"] * STEP
            if mp <= 0.0:
                mp, awake, bright = 0.0, False, 0
        elif pips:
            idle += STEP
            if idle >= kit["focus_hold"]:
                pips, idle = pips - 1, 0.0
        if t >= next_hurt:
            next_hurt += play.hurt_every
            down, busy = False, 0.4
            if awake:
                bright = max(bright - 1, 0)
            else:
                pips = max(pips - 1, 0)
        if blade_age >= 0.0:
            before = int(blade_age / kit["blade_rehit"])
            blade_age += STEP
            if blade_age >= kit["blade_time"]:
                for i in range(4):
                    hit(t + 0.15 + i * kit["blade_shot_gap"], kit["blade_shot_power"] * focus(), "blades")
                blade_age = -1.0
            elif near and (int(blade_age / kit["blade_rehit"]) > before or before == 0 and blade_age <= STEP * 1.5):
                for _ in range(4):
                    if rng.random() < blade_share:
                        hit(t, kit["blade_power"] * focus(), "blades")
        if busy > 0.0:
            continue
        if not down and "draw" in moves:
            down, held = True, -wait
            letting_go = play.react if rng.random() < play.perfect else play.late
            if near and "swing" in moves:
                hit(t + 0.07, 1.0, "swing")
        need = kit["draw_charge"] * min(max(charge, 0.4), 2.0) * (kit["awake_charge"] if awake else 1.0)
        if down:
            held += STEP
            if held >= need + letting_go:
                down, wait = False, kit["draw_recover"]
                if letting_go <= kit["draw_window"]:
                    p = kit["draw_perfect_power"] * (1.0 + kit["focus_perfect"] * pips) * power * focus()
                    for at, share in kit["kPerfectBeats"]:
                        hit(t + at, p * share, "draw")
                    if not awake:
                        pips, idle = min(pips + 1, int(kit["focus_max"])), 0.0
                        mp = min(mp + back, mp_max)
                    else:
                        bright = min(bright + 1, int(kit["focus_max"]))
                        mp = min(mp + back * kit["awake_perfect_mp"], mp_max)
                else:
                    hit(t, kit["draw_power"] * power * focus(), "draw")
                # What a break between two draws looks like: he walks, dodges or waits for an opening.
                busy = max(0.0, (need + kit["draw_recover"] + letting_go) * (1.0 / play.uptime - 1.0))
        if "awake" in moves and not awake and pips >= int(kit["focus_max"]) and mp >= 0.6 * mp_max:
            pips -= int(kit["focus_awaken"])
            awake, bright = True, 0
        if awake and bright >= int(kit["ult_cost"]) and not down and near:  # the ultimate: all its hits at the burst
            hit(t + kit["ult_burst"], kit["ult_power"] * focus(), "ultimate")
            awake, bright, busy = False, 0, kit["ult_time"]
            continue
        if rng.random() < play.skills:
            if near and "blades" in moves and blade_age < 0.0 and spend(kit["blade_mp"], "blades"):
                blade_age = 0.0
            elif "far" in moves and far_wait <= 0.0 and mp >= kit["far_mp"] + (kit["blade_mp"] if "blades" in moves and near else 0) \
                    and not awake and spend(kit["far_mp"], "far"):
                far_wait = kit["far_cooldown"]
                for at, share in kit["kFarBeats"]:
                    hit(t + kit["far_delay"] + at, kit["far_power"] * share * focus(), "far")
        elif play.skills < 1.0:
            far_wait = max(far_wait, 0.3)  # he thinks about it again a little later
    return Fight(sorted(hits), spent)


def cast_fight(hps: float, skill: tuple | None, play: Play, seconds: float, mp_max: float, regen: float,
               reach: float = 100.0, seed: int = 1) -> Fight:
    """Weapon hits at their measured rate; the skill (power in ATK units, MP, seconds) whenever the MP is there."""
    rng = random.Random(seed)
    hits, t, mp, spent = [], 0.0, mp_max, 0.0
    while t < seconds:
        if skill and mp >= skill[1] and rng.random() < play.skills:
            mp -= skill[1]
            spent += skill[1]
            took = skill[2]
            if rng.random() < play.accuracy * connects(NEAR_HITS, play):  # a shot can miss a boss that moves, too
                hits.append((t + took * 0.5, skill[0], "skill"))
        else:
            took = 1.0 / hps
            if rng.random() < play.accuracy * (connects(NEAR_HITS, play) if reach < 80 else 1.0):
                hits.append((t + took * 0.5, 1.0, "weapon"))
        t += took / play.uptime
        mp = min(mp + regen * took / play.uptime, mp_max)
    return Fight(sorted(hits), {"skill": spent})


# ---- Damage on a boss --------------------------------------------------------------------

def resist(elements: int, boss: tuple) -> float:
    kinds = [boss[3][i] for i in range(8) if elements >> i & 1]
    return 1.0 - sum(kinds) / len(kinds) / 100.0 if kinds else 1.0


def kill_time(fight: Fight, atk: float, bonus: float, factor: float, boss: tuple) -> tuple[float, dict]:
    """(seconds until the boss is down, damage per source)."""
    left, by = boss[0], {}
    t = 0.0
    for t, power, source in fight.hits:
        d = max(bm.damage(atk * power, boss[2]) * bonus * factor, 1.0)
        by[source] = by.get(source, 0.0) + d
        left -= d
        if left <= 0.0:
            return max(t, 0.5), by
    done = boss[0] - left
    return max(t, 0.5) * boss[0] / max(done, 1.0), by  # longer than the simulation: go on at the same pace


FIGHT = 240.0


@dataclass
class Row:
    name: str
    weapon: str
    dps: float
    each: list      # per boss: damage per second
    survive: float  # boss hits
    by: dict


def score(lo: bm.Loadout, fight: Fight, elements: int, bosses: list) -> tuple[float, list, dict]:
    each, total = [], {}
    for b in bosses:
        s, by = kill_time(fight, lo.atk, lo.bonus, resist(elements, b), b)
        each.append(b[0] / s)
        for k, v in by.items():
            total[k] = total.get(k, 0.0) + v
    whole = sum(total.values()) or 1.0
    return sum(each) / len(each), each, {k: v / whole for k, v in total.items()}


def mean_scores(runs: list) -> tuple[float, list, dict]:
    n = len(runs)
    return (sum(r[0] for r in runs) / n, [sum(r[1][i] for r in runs) / n for i in range(len(runs[0][1]))],
            {k: sum(r[2].get(k, 0.0) for r in runs) / n for k in runs[0][2]})


def pick_loadouts(data: bm.Data, c: bm.Char, stage: str, stat: int = 0) -> list[tuple[bm.Loadout, bm.Item]]:
    """One loadout per weapon he can hold at that point, all in the best STR (stat 1: INT) armour."""
    out = []
    for w in bm.weapons_for(data, c, stage):
        real, bm.weapons_for = bm.weapons_for, lambda *_a, _w=w: [_w]
        try:
            out.append((bm.loadout(data, c, stage, stat), w))
        finally:
            bm.weapons_for = real
    return out


def boss_list(data: bm.Data, tier: str, opt) -> list:
    return [b for ch in bm.BOSS if (b := data.boss(ch, tier, opt))]


SEEDS = (1,)  # --seeds: more of them, less luck in the table


def cast_row(data: bm.Data, c: bm.Char, stage: str, play: Play, timing: dict, bosses: list) -> Row | None:
    mine = timing.get(c.name, {})
    regen = mine.get("mp_per_s", timing.get("mp_per_s", MP_REGEN))
    best = None
    for lo, w in pick_loadouts(data, c, stage) + ([] if stage == "start" else pick_loadouts(data, c, stage, 1)):
        hps = bm.rate_of(timing, c.name, w.name)
        if not hps:
            if stage != "start":
                continue
            hps = 1.7  # a plain first weapon swings about as often as any other one-handed one
        skills = [None]
        seen = mine.get("skills", {})
        for name, power, count, mp in lo.skills:
            if mp <= 0 or seen and name not in seen or not seen and len(skills) > 6:
                continue  # only what the recording saw hit
            if name in data.art_names:
                continue  # in the game a martial art does a tenth of what the table's ATK x pct says (8..23 damage)
            took = seen.get(name, {}).get("secs") or CAST_TIME
            skills.append((power * seen.get(name, {}).get("hits", count) / lo.atk, mp, took))
        for s in skills:
            reach = mine.get("weapons", {}).get(re.sub(r" \+\d$", "", w.name), {}).get("reach", 60)
            f = cast_fight(hps, s, play, FIGHT, mp_of(data, c, lo), regen, reach)
            dps, each, by = score(lo, f, w.elements, bosses)
            if best is None or dps > best.dps:
                taken = sum(bm.damage(b[1], lo.defence) for b in bosses) / len(bosses)
                best = Row(c.name, w.name, dps, each, lo.hp / taken, by)
    return best


def merge_timing(paths: list[Path]) -> dict:
    """Several recordings, later ones win per weapon, skill and character."""
    out: dict = {}
    for path in paths:
        for who, got in json.loads(path.read_text(encoding="utf-8")).items():
            if not isinstance(got, dict):
                out[who] = got
                continue
            mine = out.setdefault(who, {})
            for key, value in got.items():
                if isinstance(value, dict):
                    mine.setdefault(key, {}).update(value)
                elif value is not None:
                    mine[key] = value
    return out


def mp_of(data: bm.Data, c: bm.Char, lo: bm.Loadout) -> float:
    return c.mp + lo.mp


def sorin_rows(data: bm.Data, c: bm.Char, stage: str, play: Play, kit: dict, timing: dict, bosses: list, **kw) -> list[Row]:
    regen = timing.get("Sorin", {}).get("mp_per_s", timing.get("mp_per_s", MP_REGEN))
    out, fights = [], {}
    for lo, w in pick_loadouts(data, c, stage):
        trait = traits_of(kit, w.iid)
        mp = mp_of(data, c, lo)
        plans = [kw["moves"]] if "moves" in kw else [frozenset(("swing", "draw", "blades", "far")),
                                                      frozenset(("swing", "draw", "blades", "far", "awake"))]
        best = None
        for moves in plans:
            key = (trait, mp, moves)
            if key not in fights:
                rest = {k: v for k, v in kw.items() if k != "moves"}
                fights[key] = [sorin_fight(kit, trait, play, FIGHT, mp, regen, moves=moves, seed=n, **rest) for n in SEEDS]
            runs = [score(lo, f, w.elements, bosses) for f in fights[key]]
            dps, each, by = mean_scores(runs)
            if best is None or dps > best.dps:
                taken = sum(bm.damage(b[1], lo.defence) for b in bosses) / len(bosses)
                best = Row("Sorin", w.name, dps, each, lo.hp / taken, by)
        out.append(best)
    return sorted(out, key=lambda r: -r.dps)


# ---- Crowds ------------------------------------------------------------------------------

def mobs(data: bm.Data, kit: dict, timing: dict, opt) -> None:
    """Seconds to kill one ordinary enemy standing in reach, averaged over the enemies of the tables, from the
    button press. Normal enemies only: 5..400 HP before the tier's multiplier, no boss."""
    skip = set(bm.BOSS.values())
    plain = [e for code, e in data.enemies.items() if code not in skip and 5 <= e[0] <= 400 and e[2] < 200]
    print(f"{len(plain)} enemies; seconds to kill one, share killed by the first hit, reach")
    for stage, tier in STAGES:
        ms = [m for (_, t), m in data.mults.items() if t == tier]
        mult = [sum(m[i] for m in ms) / len(ms) for i in range(3)]
        rows = []
        for c in data.chars:
            best = None
            for lo, w in pick_loadouts(data, c, stage):
                if c.cid == SORIN:
                    power, charge, reach, _ = traits_of(kit, w.iid)
                    need = kit["draw_charge"] * charge / 100.0
                    plan = [(0.07, 1.0)] + [(0.07 + 0.71 * i, 1.0) for i in range(1, 60)]
                    draws = [(0.07, 1.0)]
                    for i in range(40):
                        t0 = i * (need + kit["draw_recover"] + 0.05)
                        draws += [(t0 + need + 0.05 + at, kit["draw_perfect_power"] * share * power / 100.0)
                                  for at, share in kit["kPerfectBeats"]]
                    plans, far = [plan, draws], 61 * reach / 100.0
                else:
                    hps = bm.rate_of(timing, c.name, w.name) or (1.7 if stage == "start" else 0)
                    if not hps:
                        continue
                    plans = [[(0.12 + i / hps, 1.0) for i in range(80)]]
                    far = timing.get(c.name, {}).get("weapons", {}).get(re.sub(r" \+\d$", "", w.name), {}).get("reach", 0)
                took = one = 0.0
                for hp, _, de, res in plain:
                    foe = (hp * mult[0], 0, de * mult[2], res)
                    times = []
                    for plan in plans:
                        left = foe[0]
                        for t, p in plan:
                            left -= max(bm.damage(lo.atk * p, foe[2]) * lo.bonus * resist(w.elements, foe), 1.0)
                            if left <= 0:
                                break
                        times.append(t)
                    took += min(times)
                    one += min(times) <= 0.13
                row = (took / len(plain), one / len(plain), far, c.name, w.name)
                best = min(best, row) if best else row
            if best:
                rows.append(best)
        print(f"\n== {stage} gear on {tier}")
        for t, one, far, who, weapon in sorted(rows):
            print(f"  {who:<10}{weapon:<24}{t:>6.2f} s{one:>7.0%}{far:>6.0f}")


# ---- The model against the game ----------------------------------------------------------

def check(kit: dict, path: Path) -> int:
    """Power per second (damage / attack) of recorded loops against the same loop in the model."""
    data = json.loads(path.read_text(encoding="utf-8"))
    bad = 0
    print(f"{'recording':<24}{'game':>7}{'model':>7}{'off':>7}")
    for who, moves in data.items():
        if not who.startswith("Sorin#"):
            continue
        trait = traits_of(kit, int(who[6:]))
        atk = max(a["dmg"] for a in moves["mash_X"]["attacks"])
        for name, perfect in (("mash_perfect", True), ("mash_draw", False)):
            mv = moves.get(name)
            if not mv:
                continue
            total = sum(a["dmg"] for a in mv["attacks"]) / atk  # each recorded box hits a target in reach once
            swings = {}
            for a in mv["attacks"]:
                key = (a["id"], round(a["t"] / 0.25)) if a["dmg"] == atk else (a["id"], a["t"])
                swings[key] = a["dmg"]
            total = sum(swings.values()) / atk
            draws = 8
            # When the bot let go of the button: 8 draws over the recording, minus its settle time.
            secs = mv["secs"] - 0.7
            # space=0: the recording's boss stands still and every recorded box counts, so every hit connects.
            play = Play(1, 1, 1, 1e9, 1.0 if perfect else 0.0, 0.03, 0.30, space=0.0)
            f = sorin_fight(kit, trait, play, secs + 0.35, 1.0, 0.0, moves=frozenset(("swing", "draw")))
            model = sum(p for t, p, _ in f.hits)
            off = model / total - 1.0
            bad += abs(off) > 0.12
            print(f"{who + ' ' + name:<24}{total / draws:>7.2f}{model / draws:>7.2f}{off:>+7.0%}")
    return bad


# ---- Reports -----------------------------------------------------------------------------

STAGES = (("start", "Normal"), ("mid", "Hard"), ("end", "Hard"), ("plus", "Hard+"), ("plus2", "Legend"))


def table(data: bm.Data, kit: dict, timing: dict, opt) -> dict:
    out = {}
    for stage, tier in STAGES:
        bosses = boss_list(data, tier, opt)
        for level, play in PLAY.items():
            rows = []
            for c in data.chars:
                r = sorin_rows(data, c, stage, play, kit, timing, bosses)[0] if c.cid == SORIN \
                    else cast_row(data, c, stage, play, timing, bosses)
                if r:
                    rows.append(r)
            out[(stage, tier, level)] = sorted(rows, key=lambda r: -r.dps)
    return out


def print_table(tab: dict) -> None:
    print(f"{'gear, tier':<16}{'play':<10}{'Sorin':>7}{'best of the cast':>26}{'middle':>8}{'vs best':>9}{'place':>7}  sword")
    for (stage, tier, level), rows in tab.items():
        me = next(r for r in rows if r.name == "Sorin")
        cast = [r for r in rows if r.name != "Sorin"]
        mid = sorted(r.dps for r in cast)[len(cast) // 2]
        print(f"{stage + ', ' + tier:<16}{level:<10}{me.dps:>7.0f}{cast[0].name + ' ' + format(cast[0].dps, '.0f'):>26}"
              f"{mid:>8.0f}{(me.dps / cast[0].dps - 1) * 100:>+8.0f}%{rows.index(me) + 1:>7}  {me.weapon}  "
              + " ".join(f"{k} {v:.0%}" for k, v in sorted(me.by.items(), key=lambda kv: -kv[1])))


def print_cast(tab: dict) -> None:
    for (stage, tier, level), rows in tab.items():
        if level == "perfect":
            print(f"\n== {stage} gear on {tier}, perfect play")
            for r in rows:
                print(f"  {r.name:<10}{r.weapon:<24}{r.dps:>6.0f}  boss hits survived {r.survive:.1f}  "
                      + " ".join(f"{k} {v:.0%}" for k, v in r.by.items()))


def main() -> int:
    from hod_paths import MOD_ROOT, game_base, user_dlc
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--target", choices=("sandbox", "stable"), default="sandbox")
    ap.add_argument("--root", type=Path, default=MOD_ROOT)
    ap.add_argument("--timing", type=Path, required=True, nargs="+", help="recordings; later ones win")
    ap.add_argument("--set", action="append", default=[], metavar="NAME=VALUE", help="try another number of Sorin's")
    ap.add_argument("--atk", action="append", default=[], metavar="ID=ATK", help="try another attack for one of his weapons")
    ap.add_argument("--seeds", type=int, default=1, help="Sorin's fights per number, averaged")
    ap.add_argument("--sorin", action="store_true", help="every sword he can hold")
    ap.add_argument("--cast", action="store_true", help="the whole cast, perfect play")
    ap.add_argument("--bosses", action="store_true", help="per boss")
    ap.add_argument("--mobs", action="store_true", help="ordinary enemies: seconds to kill one")
    ap.add_argument("--check", type=Path, help="a balance_probe.json with Sorin's loops: model against game")
    ap.add_argument("--players", type=int, default=1)
    ap.add_argument("--party-scale", type=int, default=0)
    ap.add_argument("--wave", type=int, default=1)
    opt = ap.parse_args()
    data = bm.Data(opt.root / game_base(opt.target).relative_to(MOD_ROOT), opt.root / user_dlc(opt.target).relative_to(MOD_ROOT))
    timing = merge_timing(opt.timing)
    data.art_names = {s.name for s in data.arts}
    global SEEDS
    SEEDS = tuple(range(1, opt.seeds + 1))
    for text in opt.atk:
        iid, atk = map(int, text.split("="))
        data.weapons[iid].atk1 = data.weapons[iid].atk2 = atk
    kit = read_kit(dict(s.split("=", 1) for s in opt.set))
    if opt.check:
        return check(kit, opt.check)
    if opt.mobs:
        mobs(data, kit, timing, opt)
        return 0
    me = next(c for c in data.chars if c.cid == SORIN)
    if opt.sorin:
        for stage, tier in STAGES:
            print(f"\n== Sorin, {stage} gear on {tier}, perfect play")
            for r in sorin_rows(data, me, stage, PLAY["perfect"], kit, timing, boss_list(data, tier, opt))[:16]:
                print(f"  {r.weapon:<24}{r.dps:>6.0f}  " + " ".join(f"{k} {v:.0%}" for k, v in r.by.items()))
        return 0
    if opt.bosses:
        for stage, tier in STAGES[2:]:
            print(f"\n== {stage} gear on {tier}, perfect play: damage per second on each boss (chapter)")
            chapters = [ch for ch in bm.BOSS if data.boss(ch, tier, opt)]
            print(f"{'':<34}" + "".join(f"{'Ch' + str(ch):>7}" for ch in chapters))
            bosses = boss_list(data, tier, opt)
            rows = sorin_rows(data, me, stage, PLAY["perfect"], kit, timing, bosses)
            rows = rows[:3] + [r for r in rows[3:] if r.weapon.startswith("Kabutowari")][:1]
            rows += [r for c in data.chars if c.cid != SORIN and (r := cast_row(data, c, stage, PLAY["perfect"], timing, bosses))]
            for r in rows:
                print(f"{r.name:<10}{r.weapon[:23]:<24}" + "".join(f"{d:>7.0f}" for d in r.each))
        return 0
    tab = table(data, kit, timing, opt)
    print_table(tab)
    if opt.cast:
        print_cast(tab)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
