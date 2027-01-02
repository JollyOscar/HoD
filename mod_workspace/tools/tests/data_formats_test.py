#!/usr/bin/env python3
"""Offline test of the two game-file codecs every data build goes through, on made-up files:
patchers/ssd_editor.py (SSD* stage sets: chests, enemies, gimmicks) and tools/txrc_tool.py
(TXRC text: item names, descriptions, menus). No game files needed:
    python mod_workspace/tools/tests/data_formats_test.py
On the real files both are checked by `python mod_workspace/patchers/ssd_editor.py` and
`python mod_workspace/tools/txrc_tool.py verify` (need vanilla_backup/)."""
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace"))
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
from patchers.ssd_editor import ChestDrop, EnemySpawn, SsdFile  # noqa: E402
from txrc_tool import TxrcFile, _scramble_slice  # noqa: E402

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


# ================================================================ SSD* stage sets

def name26(s: str) -> bytes:
    return s.encode("ascii") + b"\x00" * (26 - len(s))


def chest_payload(kind: int, pool_a: int, pool_b: int, drops) -> bytes:
    lead6 = bytes([0, 0, 0, kind, 0, 0])
    return lead6 + struct.pack(">Hii", 0x0101, pool_a, pool_b) + b"".join(struct.pack(">HHI", *d) for d in drops)


def gimmick(name: str, x: int, y: int, payload: bytes, flags: int = 0) -> bytes:
    return struct.pack(">HHH", flags | len(payload), x, y) + name26(name) + payload


def make_ssd(gimmicks, enemies=(), spawns=4, sec2_pad=16, sec0_tail=b"\x01\x02\x03\x04", sec1=b"\xAA" * 40) -> bytes:
    sec0 = b"".join(struct.pack(">HH", 10 * i, 20 * i) for i in range(spawns))
    sec0 += struct.pack(">6f", 1.0, 1.5, 2.0, 0.75, 1.25, 3.0) + sec0_tail
    sec2 = b"".join(struct.pack(">IHH", f, x, y) + n.encode() + b"\x00" * (24 - len(n)) for f, x, y, n in enemies)
    sec3 = b"".join(gimmicks)
    off0 = 0x40
    off1 = off0 + len(sec0)
    off2 = off1 + len(sec1)
    off3 = off2 + len(sec2) + sec2_pad
    head = b"SSD*" + struct.pack(">5I", off0, off1, off2, off3, len(sec3)) + struct.pack(">3H", spawns, 3, len(enemies))
    head += bytes(range(0x40 - len(head)))  # the rest of the header is kept verbatim
    out = head + sec0 + sec1 + sec2 + b"\x00" * sec2_pad + sec3
    return out + b"\x00" * ((-len(out)) % 16)


brown = gimmick("treasureBox", 100, 200, chest_payload(0, 3, -1, [(3, 1, 50), (13, 0, 200)]))
candle = gimmick("candle", 5, 6, b"\x09" * 7, flags=0x4000)  # odd payload length, flip flag
purple = gimmick("treasureBox", 300, 40, chest_payload(5, -1, -1, [(4, 7, 10), (9, 2, 15), (6, 3, 30)]))
boss = gimmick("treasureBox", 999, 999, chest_payload(4, 12, 13, [(6, 40, 145), (3, 9, 5), (7, 1, 100), (7, 1, 100)]))
door = gimmick("door", 1, 2, b"")
raw = make_ssd([brown, candle, purple, door, boss],
               enemies=[(1, 10, 20, "skeleton"), (0x80000000, 65535, 0, "x" * 23)])
ssd = SsdFile.from_bytes(raw)
check(ssd.to_bytes() == raw, "SSD* round trip is byte for byte")
check(len(ssd.to_bytes()) % 16 == 0, "SSD* file length stays 16-byte aligned")
check([g.name for g in ssd.gimmicks] == ["treasureBox", "candle", "treasureBox", "door", "treasureBox"], "gimmick names")
check(ssd.gimmicks[1].raw_flags == 0x4000 and len(ssd.gimmicks[1].payload) == 7, "gimmick flag bits and payload length")
check(len(ssd.chests()) == 3, "three chests")
check([(e.codename, e.x) for e in ssd.enemies] == [("skeleton", 10), ("x" * 23, 65535)], "enemy records")
check(ssd.multipliers == [1.0, 1.5, 2.0, 0.75, 1.25, 3.0], "difficulty multipliers")

c = ssd.chests()[2]
lead6, flags, pa, pb = c.get_chest_header()
check(lead6[3] == 4 and flags == 0x0101 and (pa, pb) == (12, 13), "chest header (type byte, flags, pools)")
check([(d.item_type, d.item_id, d.weight) for d in c.get_chest_drops()] ==
      [(6, 40, 145), (3, 9, 5), (7, 1, 100), (7, 1, 100)], "chest drops, duplicates kept")
check(ssd.chests()[0].get_chest_header()[3] == -1, "a pool of -1 reads as -1 (signed)")

# Changing a chest: payload grows, every offset after it moves, the file still parses the same.
c.set_chest_drops(c.get_chest_drops() + [ChestDrop(4, 80, 20), ChestDrop(5, 3, 30)])
ssd.enemies.append(EnemySpawn(2, 7, 8, "zombie"))
again = SsdFile.from_bytes(ssd.to_bytes())
check(len(again.chests()[2].get_chest_drops()) == 6, "a longer drop list survives a save")
check(again.gimmicks[3].name == "door" and again.gimmicks[4].x == 999, "records keep their order")
check([e.codename for e in again.enemies] == ["skeleton", "x" * 23, "zombie"], "an added enemy survives a save")
check(again.to_bytes() == ssd.to_bytes(), "a saved edit round-trips again")
check(raises(lambda: c.set_chest_drops([ChestDrop(3, 1, 1001)]), ValueError), "a drop over 1000 weight is refused")
c.set_chest_drops([ChestDrop(3, 1, 1000), ChestDrop(3, 2, 401)])
check(sum(d.weight for d in c.get_chest_drops()) == 1401,
      "a whole chest may pass 1000: the limit is per character (loot_tables_test.py, fullest_list)")
check(raises(lambda: EnemySpawn(0, 0, 0, "y" * 24).to_bytes(), ValueError), "an enemy codename needs its null byte (max 23)")
check(raises(lambda: SsdFile.from_bytes(b"SSD?" + bytes(60)), ValueError), "wrong magic is refused")
check(raises(lambda: SsdFile.from_bytes(raw[:-30]), ValueError), "a cut-off file is refused, not read short")

# boss_chest: Ch1-Ch7 last chest, Ch8-Ch11 first, unknown stages the biggest listed chest with a normal pool.
check(ssd.boss_chest("stage00_00_set_hard") is ssd.chests()[-1], "Ch1 boss chest = last chest")
check(ssd.boss_chest("stage00_04_set") is ssd.chests()[-1], "Ch7 (stage00_04) boss chest = last chest")
check(ssd.boss_chest("stage00_03_set_hard") is ssd.chests()[0], "Ch8 (stage00_03) boss chest = first chest")
check(ssd.boss_chest("stage00_11_set") is ssd.chests()[0], "Ch11 boss chest = first chest")
check(ssd.boss_chest("dlc_stage") is ssd.chests()[0], "another stage: the biggest chest with a pool 0..29")
check(SsdFile.from_bytes(make_ssd([door])).boss_chest("stage00_00_set") is None, "no chests, no boss chest")

# ================================================================ TXRC text

def txrc(categories, key=b"\x5A\x13\xC7\x29") -> TxrcFile:
    return TxrcFile(key=key, version=1, reserved=0, cat_cnt_off=0x20, cat_tbl_off=0x30,
                    categories=[list(c) for c in categories])


cats = [["Short Sword", "Claymore", ""], ["A basic sword.", "Heavy.", "A basic sword."],
        [], ["Ünïcödé 剣 ♥"], ["x" * 1023]]
t = txrc(cats)
blob = t.to_bytes()
back = TxrcFile.from_bytes(blob)
check(back.categories == cats, "TXRC strings round trip (empty, repeated, non-ASCII, 1023 bytes)")
check(back.to_bytes() == blob, "TXRC re-encodes byte for byte")
check(back.key == t.key and back.version == 1, "key and version kept")
check(len(blob) % 16 == 0, "TXRC length 16-byte aligned")

_m, _k, _v, cco, cto, idx_off, text_off, _r = struct.unpack(">4s4s6I", blob[:32])
check(blob[:4] == b"TXRC" and (cco, cto) == (0x20, 0x30), "header offsets")
check(struct.unpack(">H", blob[0x20:0x22])[0] == len(cats), "category count")
check(b"Claymore" not in blob and b"basic sword" not in blob, "the text pool is scrambled")
plain = bytearray(blob)
_scramble_slice(plain, text_off, t.key)
check(b"Claymore" in plain[text_off:] and plain[:text_off] == blob[:text_off],
      "only bytes from text_off on are scrambled, the tables before stay plain")
check(plain[text_off:].count(b"A basic sword.") == 1, "identical strings are stored once")
entries = struct.unpack(f">{(text_off - idx_off) // 4}I", blob[idx_off:text_off])
check(entries[2] == 0, "an empty string has a zero index entry")
check(entries[3] == entries[5], "...and repeated strings share one entry")
check(entries[6 + 0 + 0] >> 22 == len("Ünïcödé 剣 ♥".encode()), "string length is its UTF-8 byte length")

check(raises(lambda: txrc([["y" * 1024]]).to_bytes(), ValueError), "a string over 1023 bytes is refused")
check(raises(lambda: txrc([["é" * 512]]).to_bytes(), ValueError), "the limit counts bytes, not characters")
check(raises(lambda: TxrcFile.from_bytes(b"TXRX" + bytes(40)), ValueError), "wrong magic is refused")
short = txrc([["hello world", "abc"], ["z" * 12]]).to_bytes()
check(TxrcFile.from_bytes(short[:-4]).categories == [["hello world", "abc"], ["z" * 12]], "cutting only padding is harmless")
check(all(raises(lambda n=n: TxrcFile.from_bytes(short[:-n]), ValueError) for n in (8, 12, 20)),
      "a cut-off TXRC file is refused, not read with short strings")

t2 = txrc([["a", "b"], ["da", "db"]])
check(t2.append_pair(0, 1, "c", "dc") == 2 and t2.get(1, 2) == "dc", "append_pair adds a name and its description at one index")
t2.append(0, "lonely")
check(raises(lambda: t2.append_pair(0, 1, "e", "de"), ValueError), "append_pair refuses when the two lists are out of step")
check(raises(lambda: t2.append(9, "z"), IndexError), "append to a missing category is refused")
t2.set(0, 0, "A")
check(TxrcFile.from_bytes(t2.to_bytes()).get(0, 0) == "A", "set + save")

print(f"\n{fails} failed" if fails else "\nall data format checks passed")
sys.exit(1 if fails else 0)
