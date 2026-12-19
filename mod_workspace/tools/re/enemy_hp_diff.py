#!/usr/bin/env python3
"""Find enemy HP fields from `[test] enemy dump` lines (bot_test.py run boss_hp_probe).

Usage: python enemy_hp_diff.py <bot log> [<bot log> ...]

Prints, per log:
  1. offsets whose 32-bit value (as int or float) equals the EnemyParam record's HP (u16 at
     record +6), or a simple multiple of it (incl. the co-op HP scaling), for many enemies in the first dump (max/current HP);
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


PTR = re.compile(r"\[test\] enemy ptr (\d+) obj=(0x[0-9a-f]+) name=(\w+) off=(\d+) ptr=(0x[0-9a-f]+) "
                 r"hex=([0-9a-f]+)")


def halfwords(hexstr):
    b = bytes.fromhex(hexstr)
    for off in range(0, len(b) - 1, 2):
        yield off, struct.unpack(">H", b[off:off + 2])[0]


def analyse(path):
    dumps = defaultdict(dict)  # seq -> obj -> (name, rec_hex, obj_hex)
    blocks = defaultdict(dict)  # seq -> (name, obj, "obj"|"*off ptr") -> hex
    for ln in open(path, errors="replace"):
        m = LINE.search(ln)
        if m:
            seq, obj, vt, name, rec, rec_hex, obj_hex = m.groups()
            dumps[int(seq)][obj] = (name, rec_hex, obj_hex, vt)
            blocks[int(seq)][(name, obj, "obj")] = obj_hex
            continue
        m = PTR.search(ln)
        if m:
            seq, obj, name, off, ptr, hx = m.groups()
            blocks[int(seq)][(name, obj, f"*+{off}={ptr}")] = hx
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
                    # 1.4 = 2-player co-op HP scaling (Ch1 Gergoth 1200 -> 1680); 1.2/1.6/1.8
                    # cover other party sizes and tiers.
                    for mult in (1.0, 1.2, 1.4, 1.6, 1.8, 2.0, 2.8, 4.0, 5.6, 0.5, 1.5, 3.0):
                        if abs(r - mult) < 1e-3:
                            hits[(off, kind, mult)] += 1
        break  # first dump only
    print(f"-- fields equal to record HP x mult (out of {n} enemies in the first dump):")
    for (off, kind, mult), c in hits.most_common(15):
        print(f"   +{off:<5} {kind:5} x{mult:<4} {c} enemies")
    # 2. Fields that fell between consecutive dumps, in the object and in every pointed-to block.
    seqs = sorted(blocks)
    print("-- fields that decreased between consecutive dumps (u32 / u16 / float, plausible HP):")
    for a, b in zip(seqs, seqs[1:]):
        for key in sorted(blocks[a].keys() & blocks[b].keys()):
            ha, hb = blocks[a][key], blocks[b][key]
            if ha == hb:
                continue
            wa = {off: (u, f) for off, u, f in words(ha)}
            wb = {off: (u, f) for off, u, f in words(hb)}
            out = []
            for off in sorted(wa.keys() & wb.keys()):
                (ua, fa), (ub, fb) = wa[off], wb[off]
                if ua == ub:
                    continue
                if 0 <= ub < ua < 1_000_000:
                    out.append(f"+{off} u32 {ua}->{ub}")
                elif fa == fa and fb == fb and 0 <= fb < fa < 1e6 and fa >= 1:
                    out.append(f"+{off} f32 {fa:.1f}->{fb:.1f}")
            ha16 = dict(halfwords(ha))
            for off, vb in halfwords(hb):
                va = ha16.get(off)
                if off % 4 and va is not None and 0 <= vb < va < 60000 and va >= 10:
                    out.append(f"+{off} u16 {va}->{vb}")
            if out:
                name, obj, where = key
                print(f"   #{a}->#{b} {name} {obj} {where}: " + "; ".join(out[:30]))

for p in sys.argv[1:]:
    analyse(p)
