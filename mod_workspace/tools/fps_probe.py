#!/usr/bin/env python3
"""Find game logic that counts frames instead of time (enemies and their shots too fast above 60 FPS).

  python mod_workspace/tools/fps_probe.py where oferia            # where an enemy stands (codename or name)
  python mod_workspace/tools/fps_probe.py where Ectoplasm --hard
  python mod_workspace/tools/fps_probe.py report <bot log>         # read the probes of one bot log
  python mod_workspace/tools/fps_probe.py report <log> --all       # also the fields that count time
  python mod_workspace/tools/fps_probe.py motion <csv> [<csv> ...] # how fast each class moved, per second

How it works: the bot action `fps_probe` (src/fps_probe.cpp) compares every object's bytes before
and after its update for a few seconds and logs, per class (vtable) and offset, the first changes.
Scenario `fps_probe` does that at 60 FPS and at 144 FPS next to one enemy. A field that moves by the
same amount per update at both rates counts frames: that is the bug. One that moves 60/144 as much
counts time and is fine. `report` sorts them and prints, for each frame-counting field, its class's
update function and offset, which is where to start reading the code:

  python mod_workspace/tools/re/ppcgrep.py --func sub_<update> --lines 3000 | findstr "+ <offset>)"

The list covers the object's main update only. An enemy's own logic and a shot's movement run in a second
loop (docs/research/fps_enemy_logic.md) and are not in it. `motion` then shows the effect: scenario `fps_probe
--fps-motion` writes fps_motion_<label>.csv per rate (in the bot's game folder), and the same class must
be as fast and live as long in both.

Offline test: mod_workspace/tools/tests/fps_probe_test.py (made-up log, no game).
"""
from __future__ import annotations

import argparse
import csv
import math
import os
import re
import statistics
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

HERE = Path(__file__).resolve().parent

START = re.compile(r"\[test\] fps_probe (\S+) start seconds=")
CLASS = re.compile(r"\[test\] fps_probe (\S+) class vt=(0x[0-9a-f]+) update=(0x[0-9a-f]+) name=(\S+) objs=(\d+) "
                   r"calls=(\d+) dt=([\d.]+)")
FIELD = re.compile(r"\[test\] fps_probe (\S+) field vt=(0x[0-9a-f]+) off=(\d+) changes=(\d+) s=(\S+)")
LIMIT = re.compile(r"\[test\] fps limit (\S+)")

# A field's step at two rates: same (ratio 1) = counts frames; ratio = dt ratio = counts time.
TOLERANCE = math.log(1.25)


@dataclass
class Klass:
    vt: int
    update: int
    name: str
    objs: int
    calls: int
    dt: float

    @property
    def fps(self) -> float:
        return self.calls / self.dt if self.dt > 0 else 0.0


@dataclass
class Field:
    vt: int
    off: int
    changes: int
    samples: list[tuple[int, int]]


@dataclass
class Probe:
    label: str
    classes: dict[int, Klass] = field(default_factory=dict)
    fields: dict[tuple[int, int], Field] = field(default_factory=dict)

    @property
    def fps(self) -> float:
        """Frames per second of the run, from the class updated most often."""
        best = max(self.classes.values(), key=lambda c: c.calls, default=None)
        return best.fps if best else 0.0


def parse(text: str) -> dict[str, Probe]:
    """Every probe in a log, by label (a later probe with the same label replaces the earlier one)."""
    probes: dict[str, Probe] = {}
    for line in text.splitlines():
        if m := START.search(line):
            probes[m.group(1)] = Probe(m.group(1))
        elif m := CLASS.search(line):
            p = probes.setdefault(m.group(1), Probe(m.group(1)))
            vt = int(m.group(2), 16)
            p.classes[vt] = Klass(vt, int(m.group(3), 16), m.group(4), int(m.group(5)), int(m.group(6)),
                                  float(m.group(7)))
        elif m := FIELD.search(line):
            p = probes.setdefault(m.group(1), Probe(m.group(1)))
            vt, off = int(m.group(2), 16), int(m.group(3))
            samples = [tuple(int(h, 16) for h in pair.split(":")) for pair in m.group(5).split(",") if ":" in pair]
            p.fields[(vt, off)] = Field(vt, off, int(m.group(4)), samples)
    return probes


def as_float(bits: int) -> float:
    return struct.unpack(">f", bits.to_bytes(4, "big"))[0]


def sane_float(v: float) -> bool:
    return math.isfinite(v) and abs(v) < 1e7 and (v == 0.0 or abs(v) > 1e-6)


def looks_like_pointer(v: int) -> bool:
    """Guest heap or image address. Positive floats from 2.0 up have the same bits, so this alone says little."""
    return 0x40000000 <= v < 0x50000000 or 0x80000000 <= v < 0x90000000


def is_steady(ds: list[float]) -> bool:
    return bool(ds) and all(abs(d - ds[0]) <= 1e-4 * max(1.0, abs(ds[0])) for d in ds)


@dataclass
class Step:
    kind: str     # "int", "byte@N", "half@N", "float" or "" (not a value that steps)
    step: float   # median size of one change (signed)
    steady: bool  # every change the same size (a counter or a constant speed)


def step_of(f: Field) -> Step:
    s = f.samples
    if not s:
        return Step("", 0.0, False)
    # A pointer moved to another object: addresses on both sides, whole words apart, no steady step.
    if all(looks_like_pointer(a) and looks_like_pointer(b) and (b - a) % 4 == 0 for a, b in s) and \
            not is_steady([as_float(b) - as_float(a) for a, b in s]):
        return Step("", 0.0, False)
    diff = 0
    for a, b in s:
        diff |= a ^ b
    deltas: list[float] = []
    kind = ""
    floats = [(as_float(a), as_float(b)) for a, b in s]
    if all(sane_float(x) and sane_float(y) for x, y in floats):
        deltas, kind = [y - x for x, y in floats], "float"
    else:
        # A counter in a byte or halfword above the word's lowest one (the rest stays): its own offset.
        for width, name in ((8, "byte"), (16, "half")):
            mask = (1 << width) - 1
            lanes = [k for k in range(0, 32, width) if (diff >> k) & mask]
            if len(lanes) != 1 or lanes[0] == 0:
                continue
            k = lanes[0]
            ds = []
            for a, b in s:
                d = (((b >> k) & mask) - ((a >> k) & mask)) & mask
                ds.append(d - (1 << width) if d >= 1 << (width - 1) else d)
            if all(abs(d) < (1 << (width - 2)) for d in ds):
                deltas, kind = [float(d) for d in ds], f"{name}@{(32 - k - width) // 8}"
                break
    if not kind:
        ints = [((b - a + 2**31) % 2**32) - 2**31 for a, b in s]
        if all(abs(d) < 65536 for d in ints):
            deltas, kind = [float(d) for d in ints], "int"
        else:
            return Step("", 0.0, False)
    # Resets (back to 0, a new state) are not steps: take the changes in the common direction.
    pos = [d for d in deltas if d > 0]
    neg = [d for d in deltas if d < 0]
    main = pos if len(pos) >= len(neg) else neg
    if not main:
        return Step(kind, 0.0, False)
    main.sort()
    med = main[len(main) // 2]
    steady = all(abs(d - med) <= 1e-4 * max(1.0, abs(med)) for d in main)
    return Step(kind, med, steady)


@dataclass
class Row:
    verdict: str  # FRAMES, TIME, UNSURE, ONCE, ONE RATE
    klass: Klass
    off: int
    kind: str
    step_a: float
    step_b: float
    ratio: float
    changes: int


def holds_frame_time(f: Field, k: Klass) -> bool:
    """The frame's own time, kept in the object: it goes up and down, but it is no step."""
    vals = [as_float(b) for _, b in f.samples]
    return bool(vals) and all(math.isfinite(v) and 0 < v < 0.1 for v in vals) and \
        abs(math.log(statistics.median(vals) * k.fps)) < TOLERANCE


def once_per_object(f: Field, k: Klass) -> bool:
    """Set a few times in an object's life (a flag, a state), not frame after frame."""
    return f.changes <= 3 * k.objs


def compare(a: Probe, b: Probe) -> list[Row]:
    """Fields of the classes seen in both probes, a at the lower frame rate."""
    rows = []
    for (vt, off), fa in a.fields.items():
        fb = b.fields.get((vt, off))
        ka, kb = a.classes.get(vt), b.classes.get(vt)
        if not fb or not ka or not kb or ka.fps <= 0 or kb.fps <= 0:
            continue
        if holds_frame_time(fa, ka) and holds_frame_time(fb, kb):
            continue
        sa, sb = step_of(fa), step_of(fb)
        if not sa.kind or sa.kind != sb.kind or sa.step == 0.0 or sb.step == 0.0 or (sa.step > 0) != (sb.step > 0):
            continue
        ratio = sb.step / sa.step
        time_ratio = ka.fps / kb.fps  # per update, a time-based step shrinks by this much
        d_frame, d_time = abs(math.log(ratio)), abs(math.log(ratio / time_ratio))
        if d_frame < TOLERANCE and d_frame < d_time:
            verdict = "FRAMES"
        elif d_time < TOLERANCE:
            verdict = "TIME"
        else:
            verdict = "UNSURE"
        if verdict == "FRAMES" and once_per_object(fa, ka) and once_per_object(fb, kb):
            verdict = "ONCE"
        if verdict == "FRAMES" and not (sa.steady and sb.steady):
            verdict = "UNSURE"  # steps of all sizes (a place drifting about): equal medians are chance
        rows.append(Row(verdict, kb, off, sa.kind, sa.step, sb.step, ratio, fa.changes + fb.changes))
    order = {"FRAMES": 0, "UNSURE": 1, "ONCE": 2, "TIME": 3}
    rows.sort(key=lambda r: (order[r.verdict], r.klass.name == "-", r.klass.vt, r.off))
    return rows


def suspects(p: Probe) -> list[Row]:
    """With one rate only: steady steps of exactly +-1 (a counter or a 1.0 timer), the usual shape of the bug."""
    rows = []
    for (vt, off), f in p.fields.items():
        k = p.classes.get(vt)
        s = step_of(f)
        if k and s.kind and s.steady and abs(abs(s.step) - 1.0) < 1e-6 and f.changes >= 8:
            rows.append(Row("ONE RATE", k, off, s.kind, s.step, 0.0, 0.0, f.changes))
    rows.sort(key=lambda r: (r.klass.name == "-", r.klass.vt, r.off))
    return rows


def real_offset(r: Row) -> int:
    """The byte the game's own load and store use (a byte or halfword counter sits inside the word)."""
    return r.off + (int(r.kind.split("@")[1]) if "@" in r.kind else 0)


def fmt_row(r: Row) -> str:
    k = r.klass
    who = k.name if k.name != "-" else "(not an enemy)"
    rate = f"{r.step_a:+.4g} -> {r.step_b:+.4g} (x{r.ratio:.2f})" if r.verdict != "ONE RATE" else f"{r.step_a:+.4g}"
    off = real_offset(r)
    return (f"{r.verdict:<8} {who:<14} vt {k.vt:#010x} update sub_{k.update:08X} +{off} (+0x{off:X}) "
            f"{r.kind:<7} step {rate}  changes {r.changes}")


def report(text: str, show_all: bool = False, names: list[str] | None = None, out=sys.stdout) -> list[Row]:
    probes = parse(text)
    if not probes:
        print("No fps_probe lines in this log (bot action fps_probe, scenario fps_probe).", file=out)
        return []
    for p in probes.values():
        enemies = sorted({k.name for k in p.classes.values() if k.name != "-"})
        print(f"probe {p.label}: {p.fps:.0f} FPS, {len(p.classes)} classes, {len(p.fields)} fields; "
              f"enemies: {', '.join(enemies) or 'none'}", file=out)
    ordered = sorted(probes.values(), key=lambda p: p.fps)
    if len(ordered) < 2 or ordered[-1].fps < ordered[0].fps * 1.5:
        rows = suspects(ordered[-1])
        print("One frame rate only (or two close ones): steady +-1 steps, the usual shape of a frame counter:", file=out)
    else:
        rows = compare(ordered[0], ordered[-1])
        print(f"Compared {ordered[0].label} ({ordered[0].fps:.0f} FPS) with {ordered[-1].label} "
              f"({ordered[-1].fps:.0f} FPS):", file=out)
    if names:
        rows = [r for r in rows if r.klass.name in names or r.klass.name == "-"]
    shown = [r for r in rows if show_all or r.verdict not in ("TIME", "ONCE")]
    for r in shown:
        print("  " + fmt_row(r), file=out)
    n_frames = sum(r.verdict in ("FRAMES", "ONE RATE") for r in rows)
    print(f"{n_frames} field(s) count frames, {sum(r.verdict == 'TIME' for r in rows)} count time"
          f"{'' if show_all else ' (--all lists them)'}.", file=out)
    return rows


# ---- motion: where every object was, frame by frame ------------------------------------------------

@dataclass
class Motion:
    vt: str
    name: str      # enemy codename, "-" for anything else
    objs: int      # objects of this class seen
    speed: float   # px per second of its own frame time: median over the objects, of an enemy the fastest one
    life: float    # seconds, median over the objects born and gone during the probe (0 = none)
    gap_ms: float  # median time between two of them appearing


def motion_rows(lines) -> tuple[float, list[Motion]]:
    """(frames per second, one row per class that moved) of one fps_motion CSV."""
    objs: dict[tuple[str, str, str, str], list[tuple[float, float, float, float]]] = {}
    end = 0.0
    for r in csv.DictReader(lines):
        ms = float(r["ms"])
        end = max(end, ms)
        objs.setdefault((r["vt"], r["enemy"], r["obj"], r["id"]), []).append(
            (ms, float(r["dt"]), float(r["x"]), float(r["y"])))
    if not objs or end <= 0:
        return 0.0, []
    fps = max(len(v) for v in objs.values()) / (end / 1000)
    classes: dict[tuple[str, str], list[list[tuple[float, float, float, float]]]] = {}
    for (vt, name, _, _), v in objs.items():
        classes.setdefault((vt, name), []).append(v)
    rows = []
    for (vt, name), all_ in classes.items():
        speeds, lives = [], []
        for v in all_:
            time = sum(p[1] for p in v[1:])
            path = sum(math.dist(a[2:], b[2:]) for a, b in zip(v, v[1:]))
            if time > 0:
                speeds.append(path / time)
                if v[0][0] > 50 and v[-1][0] < end - 100:
                    lives.append(time)
        if not speeds or max(speeds) < 1:
            continue
        born = sorted(v[0][0] for v in all_)
        gaps = [b - a for a, b in zip(born, born[1:])]
        rows.append(Motion(vt, name, len(all_), statistics.median(speeds) if name == "-" else max(speeds),
                           statistics.median(lives) if lives else 0.0, statistics.median(gaps) if gaps else 0.0))
    rows.sort(key=lambda m: (m.name == "-", m.vt))
    return fps, rows


def motion(paths: list[Path], out=sys.stdout) -> None:
    for p in paths:
        with p.open(encoding="utf-8", newline="") as f:
            fps, rows = motion_rows(f)
        print(f"{p.name}: {fps:.0f} FPS", file=out)
        for m in rows:
            print(f"  vt 0x{m.vt} {m.name:<10} x{m.objs:<4} {m.speed:7.1f} px/s"
                  f"{f'  life {m.life:.3f} s' if m.life else ''}{f'  one every {m.gap_ms:.0f} ms' if m.gap_ms >= 1 else ''}", file=out)


# ---- where an enemy stands -----------------------------------------------------------------------

def enemy_names() -> dict[str, str]:
    """codename -> name in the game's text, from the player's own vanilla_backup (empty without it)."""
    try:
        sys.path.insert(0, str(HERE))
        import hod_inspector  # noqa: E402
        tx = hod_inspector.load_txrc_map()
        ep = hod_inspector.BASE_DATA / "enemy" / "EnemyParam.dat"
        table = hod_inspector.parse_enemy_param(ep, tx.get("BASE"), tx.get("BASE"))
        return {e["codename"]: e["name"] for e in table["enemies"]}
    except Exception:  # no game files here: codenames only
        return {}


def match_names(query: str, names: dict[str, str], codenames: set[str]) -> set[str]:
    q = query.lower().replace(" ", "")
    hit = {c for c in codenames if q in c.lower()}
    hit |= {c for c, n in names.items() if q in n.lower().replace(" ", "") and c in codenames}
    return hit


def where(query: str, hard: bool, target: str) -> int:
    sys.path.insert(0, str(HERE.parent))
    sys.path.insert(0, str(HERE))
    import hod_paths  # noqa: E402
    import stage_map  # noqa: E402
    game, user = str(hod_paths.game_dir(target)), str(hod_paths.user_root(target))
    names = enemy_names()
    found = 0
    for ch in range(1, 12):
        st = stage_map.CHAPTER_STAGE[ch]
        path = stage_map.find_file(game, user, f"stage00_{st}_set{'_hard' if hard else ''}.dat")
        if not path:
            continue
        enemies, _ = stage_map.read_set(path)
        hits = match_names(query, names, {n for n, _, _ in enemies})
        for code in sorted(hits):
            spots = [(x, y) for n, x, y in enemies if n == code]
            found += len(spots)
            label = f"{code} ({names[code]})" if code in names else code
            first = ", ".join(f"({x},{y})" for x, y in spots[:6])
            print(f"Ch{ch:<2} {label}: {len(spots)} placed, at {first}{' ...' if len(spots) > 6 else ''}")
    if not found:
        print(f"No enemy matching {query!r} in the chapters' stage files"
              f"{'' if names else ' (names need vanilla_backup; try the codename)'}.")
        return 1
    print("Warp spot for the scenario: --fps-at X,Y with one of these (x is already in world pixels).")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("where", help="where an enemy is placed, per chapter")
    w.add_argument("enemy", help="codename or part of its name, e.g. oferia or 'Frozen Shade'")
    w.add_argument("--hard", action="store_true", help="the Hard stage files")
    w.add_argument("--target", default="sandbox")
    r = sub.add_parser("report", help="read the fps_probe lines of a bot log")
    r.add_argument("log", type=Path)
    r.add_argument("--all", action="store_true", help="also list the fields that count time")
    r.add_argument("--enemy", action="append", help="only this enemy's class (and the classes that aren't enemies)")
    m = sub.add_parser("motion", help="read fps_motion_<label>.csv files")
    m.add_argument("csv", type=Path, nargs="+")
    a = ap.parse_args()
    if a.cmd == "where":
        return where(a.enemy, a.hard, a.target)
    if a.cmd == "motion":
        motion(a.csv)
        return 0
    report(a.log.read_text(encoding="utf-8", errors="replace"), a.all, a.enemy)
    return 0


if __name__ == "__main__":
    sys.exit(main())
