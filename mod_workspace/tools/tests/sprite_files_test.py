#!/usr/bin/env python3
"""Offline test of the files Sorin's build writes, on made-up data: the .OPD animation codec
(tools/opd_tool.py) and his roster record (patchers/sorin.py). No game files:
    python mod_workspace/tools/tests/sprite_files_test.py
On the real files: `python mod_workspace/tools/opd_tool.py check <folder>` (needs the game)."""
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace"))
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import opd_tool as O  # noqa: E402
from patchers import sorin as S  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    print(f"{'PASS' if ok else 'FAIL'}  {what}")
    if not ok:
        fails += 1


def raises(fn, exc=Exception) -> bool:
    try:
        fn()
    except exc:
        return True
    return False


# ================================================================ OPD

def sheet_entry(name: str) -> bytes:
    raw = bytes([len(name)]) + name.encode("ascii")
    return raw + b"\xEE" * (O.SHEET_ENTRY - len(raw))


def make_opd() -> O.Opd:
    prefix = bytearray(0x130)
    prefix[0x118:0x118 + 9] = b"\x08pal_soma"
    hdr = struct.pack(">HB", 0, O.SHEET_ENTRY) + bytes(13)
    fhdr = struct.pack(">HBBB", 0, O.FRAME_HDR, O.HIT_SIZE, O.PART_SIZE) + bytes(11)
    ahdr = struct.pack(">HBB", 0, O.ANIM_HDR, O.STEP_SIZE) + bytes(12)
    head = bytearray(O.FRAME_HDR)
    head[0] = 7  # bytes other than the counts are kept as they are
    frames = [O.Frame([O.Part(-12, -80, 0, 16, 32, 24, 48, flags=1, pal=2, tail=b"\x01" * 6)], [(-8, -60, 16, 60)], bytes(head)),
              O.Frame([], [], bytes(O.FRAME_HDR)),
              O.Frame([O.Part(0, 0, 1, 0, 0, 128, 128), O.Part(5, -5, 0, 100, 100, 28, 28)], [], bytes(O.FRAME_HDR))]
    name = bytearray(O.ANIM_HDR)
    name[:5] = b"stand"
    anims = [O.Anim([O.Step(0, 6), O.Step(2, 4, b"\x02" * 17)], bytes(name)), O.Anim([], bytes(O.ANIM_HDR))]
    opd = O.Opd(bytes(prefix), hdr, [sheet_entry("p_soma00"), sheet_entry("p_soma01")], fhdr, frames, ahdr, anims)
    return O.Opd.parse(opd.build())  # parse fills in the offsets / sizes in the header


opd = make_opd()
blob = opd.build()
t = struct.unpack(">12I", blob[0x20:0x50])
check(t[0] == len(blob), "size field = file length")
back = O.Opd.parse(blob)
check(back.build() == blob, "OPD round trip is byte for byte")
check(len(back.frames) == 3 and len(back.anims) == 2 and back.sheet_name(1) == "p_soma01", "counts and sheet names")
check(back.frames[0].parts[0] == O.Part(-12, -80, 0, 16, 32, 24, 48, 1, 2, b"\x01" * 6), "a part keeps signed x / y, flags, palette row")
check(back.frames[0].hits == [(-8, -60, 16, 60)] and back.frames[0].header[0] == 7, "hitboxes and frame header bytes")
check(back.anims[0].name == "stand" and [(s.frame, s.time) for s in back.anims[0].steps] == [(0, 6), (2, 4)], "animation steps")
check(back.anims[0].steps[1].tail == b"\x02" * 17, "step tail kept")

back.frames.append(O.Frame([O.Part(1, 2, 0, 3, 4, 5, 6)], [(0, 0, 1, 1), (1, 1, 2, 2)]))
back.anims[1].steps.append(O.Step(3, 9))
grown = O.Opd.parse(back.build())
check(len(grown.frames) == 4 and grown.frames[3].hits[1] == (1, 1, 2, 2), "an added frame survives a rebuild")
check(grown.anims[1].steps[0].frame == 3 and grown.build() == back.build(), "an added step survives, offsets follow")
check(raises(lambda: O.Opd.parse(blob + b"\0"), ValueError), "a wrong size field is refused")
bad = bytearray(blob)
struct.pack_into(">I", bad, 0x20 + 4 * 8, t[8] + 2)  # frame section size off by 2
check(raises(lambda: O.Opd.parse(bytes(bad)), ValueError), "a frame section size that does not add up is refused")

# ================================================================ Sorin's roster record

def record(rid: int, masteries: int, tag: bytes = b"Soma") -> bytes:
    rec = bytearray(S.FIXED + 4 * masteries)
    struct.pack_into(">I", rec, 0, rid)
    rec[16] = rid  # some stat
    rec[104:104 + len(tag)] = tag
    rec[120:120 + 6] = b"p_soma"
    rec[137] = masteries
    for k in range(masteries):
        struct.pack_into(">I", rec, S.FIXED + 4 * k, 1000 + k)
    return bytes(rec)


recs = [record(0, 0, b"Alucard"), record(1, 3, b"Soma"), record(2, 1, b"Jonathan")]
deff = struct.pack(">I", len(recs)) + b"".join(recs)
check(S.split_records(deff) == recs, "player_default.def splits into its records (variable length)")
check(raises(lambda: S.split_records(deff + b"\0"), ValueError), "trailing bytes are refused")
check(raises(lambda: S.split_records(struct.pack(">I", 4) + deff[4:])), "a record count past the end is refused")

out = S.add_sorin(deff, S.SPRITE)
got = S.split_records(out)
check(len(got) == 4 and [S.record_id(r) for r in got] == [0, 1, 2, S.SORIN_ID], "Sorin appended as id 12")
sorin = got[-1]
check(sorin[104:120] == b"Sorin".ljust(16, b"\0") and sorin[120:136] == S.SPRITE.ljust(16, b"\0"), "his name tag and sprite path")
check(sorin[4:104] == recs[1][4:104] and sorin[136:] == recs[1][136:], "the rest is copied from the base record (Soma)")
check(got[:3] == recs, "nobody else's record changes")
again = S.add_sorin(out, S.SPRITE)
check(again == out, "building twice replaces his record, never adds a second")
check(S.split_records(S.add_sorin(deff))[-1][120:136] == recs[1][120:136], "no sprite given: the base sprite stays")
check(raises(lambda: S.add_sorin(deff, b"x" * 16), ValueError), "a sprite path over 15 characters is refused")
check(raises(lambda: S.add_sorin(struct.pack(">I", 1) + record(0, 0))), "no base record, no Sorin")

check(S.is_own_file("player_dll/dllSorin.dll") and S.is_own_file("opd/player/sorin/p_sorin.opd")
      and S.is_own_file("menu/ui_face11.dds"), "his own files")
check(not S.is_own_file("opd/player/soma/p_soma.opd") and not S.is_own_file("player/player_default.def")
      and not S.is_own_file("menu/ui_face10.dds"), "never a vanilla file (the .def ships as a changed file instead)")

print(f"\n{fails} failed" if fails else "\nall sprite file checks passed")
sys.exit(1 if fails else 0)
