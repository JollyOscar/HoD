#!/usr/bin/env python3
"""Offline test of tools/fps_probe.py: a made-up bot log with two probes (60 and 144 FPS), no game.

  python mod_workspace/tools/tests/fps_probe_test.py
"""
from __future__ import annotations

import io
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import fps_probe  # noqa: E402

FAILS = 0


def check(ok: bool, what: str) -> None:
    global FAILS
    if not ok:
        FAILS += 1
        print("FAIL", what)


def fbits(v: float) -> int:
    return struct.unpack(">I", struct.pack(">f", v))[0]


def float_steps(start: float, step: float, n: int = 16) -> str:
    out, v = [], start
    for _ in range(n):
        nv = v + step
        out.append(f"{fbits(v):08x}:{fbits(nv):08x}")
        v = nv
    return ",".join(out)


def int_steps(start: int, step: int, n: int = 16, shift: int = 0, rest: int = 0) -> str:
    out, v = [], start
    for i in range(n):
        nv = v + step if i != 7 else 0  # one reset in the middle
        out.append(f"{(v << shift) | rest:08x}:{(nv << shift) | rest:08x}")
        v = nv
    return ",".join(out)


def probe(label: str, fps: float) -> str:
    dt, calls = 8.0, int(8.0 * fps)
    k = 60.0 / fps  # a time-based step shrinks by this much per update
    lines = [
        f"[test] fps_probe {label} start seconds=8.0 name=oferia bytes=4096 enemy_bytes=65536",
        f"[test] fps_probe {label} class vt=0x821e1000 update=0x822f0000 name=oferia objs=1 calls={calls} dt={dt:.6f}",
        f"[test] fps_probe {label} class vt=0x821e2000 update=0x82300000 name=- objs=3 calls={calls * 3} dt={dt * 3:.6f}",
        # the enemy: a whole counter +1 per update (the bug), a position moved by time, a pointer
        f"[test] fps_probe {label} field vt=0x821e1000 off=240 changes=400 s={int_steps(3, 1)}",
        f"[test] fps_probe {label} field vt=0x821e1000 off=88 changes=400 s={float_steps(1500.0, 2.0 * k)}",
        f"[test] fps_probe {label} field vt=0x821e1000 off=300 changes=9 s=40001000:40002000,40002000:40003000,"
        "40003000:40001000,40001000:40002000",
        # its shot: a float timer +1.0 per update (the bug), a byte counter in byte 2 of a word, speed by time
        f"[test] fps_probe {label} field vt=0x821e2000 off=128 changes=900 s={float_steps(0.0, 1.0)}",
        f"[test] fps_probe {label} field vt=0x821e2000 off=132 changes=900 s={int_steps(1, 1, shift=8, rest=0x7f000003)}",
        f"[test] fps_probe {label} field vt=0x821e2000 off=96 changes=900 s={float_steps(-40.0, -3.0 * k)}",
        f"[test] fps_probe {label} seconds 8.0 classes 2 fields 6 skipped 0 end",
    ]
    return "\n".join(lines)


def main() -> int:
    log = "noise line\n" + probe("r60", 60.0) + "\n[test] fps limit 144\n" + probe("r144", 144.0) + "\n"
    probes = fps_probe.parse(log)
    check(set(probes) == {"r60", "r144"}, f"two probes: {sorted(probes)}")
    check(abs(probes["r60"].fps - 60.0) < 0.5 and abs(probes["r144"].fps - 144.0) < 0.5,
          f"rates {probes['r60'].fps:.1f} {probes['r144'].fps:.1f}")

    out = io.StringIO()
    rows = fps_probe.report(log, show_all=True, out=out)
    text = out.getvalue()
    got = {(r.klass.vt, fps_probe.real_offset(r)): r.verdict for r in rows}
    check(got.get((0x821E1000, 240)) == "FRAMES", f"enemy counter +240: {got.get((0x821E1000, 240))}")
    check(got.get((0x821E1000, 88)) == "TIME", f"enemy position +88: {got.get((0x821E1000, 88))}")
    check((0x821E1000, 300) not in got, "a pointer is no step")
    check(got.get((0x821E2000, 128)) == "FRAMES", f"shot float timer +128: {got.get((0x821E2000, 128))}")
    check(got.get((0x821E2000, 134)) == "FRAMES", f"shot byte counter at +134 (byte 2 of +132): {got}")
    check(got.get((0x821E2000, 96)) == "TIME", f"shot speed +96: {got.get((0x821E2000, 96))}")
    check(rows and rows[0].verdict == "FRAMES", "frame counters first")
    check("sub_822F0000 +240" in text and "3 field(s) count frames, 2 count time" in text, text)

    # Without --all the time-based fields stay out.
    out = io.StringIO()
    fps_probe.report(log, out=out)
    check("+88 " not in out.getvalue() and "+240 " in out.getvalue(), out.getvalue())

    # One rate only: steady +-1 steps are the suspects.
    out = io.StringIO()
    rows = fps_probe.report(probe("r144", 144.0), out=out)
    check({(r.klass.vt, fps_probe.real_offset(r)) for r in rows} == {(0x821E1000, 240), (0x821E2000, 128), (0x821E2000, 134)},
          f"one-rate suspects: {[(hex(r.klass.vt), r.off) for r in rows]}")

    # where: names and codenames match the same way (part of either, case and spaces ignored).
    names = {"oferia": "Frozen Shade", "ecto01": "Ectoplasm", "harpy": "Harpy"}
    check(fps_probe.match_names("frozen shade", names, {"oferia", "harpy"}) == {"oferia"}, "by name")
    check(fps_probe.match_names("ECTO", {}, {"ecto01", "harpy"}) == {"ecto01"}, "by codename, no names")
    check(fps_probe.match_names("Ectoplasm", names, {"harpy"}) == set(), "only enemies of that stage")

    print("ok" if not FAILS else f"{FAILS} failed")
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
