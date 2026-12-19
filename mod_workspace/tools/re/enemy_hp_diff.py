#!/usr/bin/env python3
"""Find enemy HP fields from `[test] enemy dump` lines (bot_test.py run boss_hp_probe).

Usage: python enemy_hp_diff.py <bot log> [<bot log> ...]

Prints, per log:
  1. offsets whose 32-bit value (as int or float) equals the EnemyParam record's HP (u16 at
     record +6), or a simple multiple of it, for many enemies in the first dump (max/current HP);
  2. offsets whose value fell between dumps for the same object (damage taken).
"""
import re
import struct
import sys
from collections import Counter, defaultdict

LINE = re.compile(r"\[test\] enemy dump (\d+) obj=(0x[0-9a-f]+) vt=(0x[0-9a-f]+) name=(\w+) "
                  r"rec=(0x[0-9a-f]+) rec_hex=([0-9a-f]+) obj_hex=([0-9a-f]+)")


def words(hexstr):
    b = bytes.fromhex(hexstr)
    for off in range(0, len(b) - 3, 4):
        raw = b[off:off + 4]
        yield off, struct.unpack(">I", raw)[0], struct.unpack(">f", raw)[0]


def analyse(path):
    dumps = defaultdict(dict)  # seq -> obj -> (name, rec_hex, obj_hex)
    for ln in open(path, errors="replace"):
        m = LINE.search(ln)
        if m:
            seq, obj, vt, name, rec, rec_hex, obj_hex = m.groups()
            dumps[int(seq)][obj] = (name, rec_hex, obj_hex, vt)
    print(f"== {path}: {len(dumps)} dump(s): " +
          ", ".join(f"#{s}: {len(d)} enemies" for s, d in sorted(dumps.items())))
    if not dumps:
        return
    # 1. Fields matching record HP.
    hits = Counter()
    n = 0
    for seq in sorted(dumps):
        for obj, (name, rec_hex, obj_hex, vt) in dumps[seq].items():
            hp = struct.unpack(">H", bytes.fromhex(rec_hex)[6:8])[0]
            if hp <= 1:
                continue
            n += 1
            for off, u, f in words(obj_hex):
                for kind, v in (("int", float(u)), ("float", f)):
                    if v != v or v <= 0:
                        continue
                    r = v / hp
                    for mult in (1.0, 2.0, 4.0, 0.5, 1.5, 3.0):
                        if abs(r - mult) < 1e-3:
                            hits[(off, kind, mult)] += 1
        break  # first dump only
    print(f"-- fields equal to record HP x mult (out of {n} enemies in the first dump):")
    for (off, kind, mult), c in hits.most_common(15):
        print(f"   +{off:<5} {kind:5} x{mult:<4} {c} enemies")
    # 2. Fields that changed for the same object across dumps.
    seqs = sorted(dumps)
    print("-- per-object fields that decreased between consecutive dumps (ints/floats, plausible HP):")
    for a, b in zip(seqs, seqs[1:]):
        for obj in dumps[a].keys() & dumps[b].keys():
            name = dumps[a][obj][0]
            wa = {off: (u, f) for off, u, f in words(dumps[a][obj][2])}
            wb = {off: (u, f) for off, u, f in words(dumps[b][obj][2])}
            out = []
            for off in sorted(wa):
                (ua, fa), (ub, fb) = wa[off], wb[off]
                if ua == ub:
                    continue
                if 0 < ub < ua < 1_000_000:
                    out.append(f"+{off} int {ua}->{ub}")
                elif fa == fa and fb == fb and 0 <= fb < fa < 1e6 and fa >= 1:
                    out.append(f"+{off} float {fa:.1f}->{fb:.1f}")
            if out:
                print(f"   #{a}->#{b} {name} {obj}: " + "; ".join(out[:25]))


for p in sys.argv[1:]:
    analyse(p)
