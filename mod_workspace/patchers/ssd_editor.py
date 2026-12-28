#!/usr/bin/env python3
"""
Exact Big-Endian SSD* Stage Set Parser & Serializer for Castlevania: Harmony of Despair.

Verified byte-for-byte across all 24 base + DLC stage files:
  Header [0x00..0x40]:
    0x00: b"SSD*"
    0x04: u32 off0      (Section 0: num_spawns * 4B player spawns + 6 * f32 difficulty multipliers)
    0x08: u32 off1      (Section 1: stage portals/doors/etc., raw bytes up to off2)
    0x0C: u32 off2      (Section 2: num_enemies * 32B enemy placement records)
    0x10: u32 off3      (Section 3: variable-length gimmick records up to off3 + sec3_size)
    0x14: u32 sec3_size (Exact byte length of Section 3; file ends at align16(off3 + sec3_size))
    0x18: u16 num_spawns
    0x1A: u16 num_sec1
    0x1C: u16 num_enemies
    0x1E..0x40: remaining header bytes (preserved verbatim)

  Section 2 enemy record (32 bytes):
    0x00: u32 flags
    0x04: u16 x
    0x06: u16 y
    0x08: 24-byte null-padded ASCII codename

  Section 3 gimmick record (32 + payload_len bytes):
    0x00: u16 raw_size  (top 2 bits 0xC000 = flags e.g. flip; low 14 bits 0x3FFF = payload_len)
    0x02: u16 x
    0x04: u16 y
    0x06: 26-byte null-padded ASCII gimmick name
    0x20: payload_len bytes of payload

  For name == "treasureBox":
    payload[0x00..0x06]: 6 bytes (reserved/zero)
    payload[0x06..0x08]: u16 chest_flags
    payload[0x08..0x0C]: i32 pool_a
    payload[0x0C..0x10]: i32 pool_b
    payload[0x10..]    : N * 8-byte drops: struct(">HHI", item_type, item_id, weight)
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import List, Tuple


def _align16(n: int) -> int:
    return (n + 15) & ~15


@dataclass
class EnemySpawn:
    flags: int
    x: int
    y: int
    codename: str

    def to_bytes(self) -> bytes:
        cb = self.codename.encode("ascii")
        if len(cb) >= 24:
            raise ValueError(f"Enemy codename too long (>23 bytes): {self.codename!r}")
        return struct.pack(">IHH", self.flags, self.x, self.y) + cb + b"\x00" * (24 - len(cb))


@dataclass
class ChestDrop:
    item_type: int
    item_id: int
    weight: int


@dataclass
class GimmickRecord:
    raw_flags: int  # upper bits (raw_size & 0xC000)
    x: int
    y: int
    name_raw: bytes  # exact 26 bytes
    payload: bytearray

    @property
    def name(self) -> str:
        return self.name_raw.split(b"\x00", 1)[0].decode("ascii", errors="replace")

    @property
    def is_chest(self) -> bool:
        return self.name == "treasureBox"

    def get_chest_header(self) -> Tuple[bytes, int, int, int]:
        assert self.is_chest and len(self.payload) >= 16
        lead6 = bytes(self.payload[0:6])
        flags = struct.unpack(">H", self.payload[6:8])[0]
        pool_a, pool_b = struct.unpack(">ii", self.payload[8:16])
        return lead6, flags, pool_a, pool_b

    def get_chest_drops(self) -> List[ChestDrop]:
        assert self.is_chest and len(self.payload) >= 16
        rem = len(self.payload) - 16
        assert rem % 8 == 0, f"Unexpected chest drop payload remainder: {rem}"
        drops: List[ChestDrop] = []
        for k in range(rem // 8):
            itype, iid, weight = struct.unpack(">HHI", self.payload[16 + k * 8 : 24 + k * 8])
            drops.append(ChestDrop(itype, iid, weight))
        return drops

    def set_chest_drops(self, drops: List[ChestDrop]) -> None:
        assert self.is_chest and len(self.payload) >= 16
        # The whole list may add up to more than 1000: the game rolls only what the opener can use, so the
        # limit is 1000 per character (tools/chest_model.py ItemModel.fullest_list, checked by build_mod).
        if any(d.weight > 1000 for d in drops):
            raise ValueError(f"Chest at ({self.x},{self.y}) has a drop weight over 1000")
        new_pay = bytearray(self.payload[:16])
        for d in drops:
            new_pay += struct.pack(">HHI", d.item_type, d.item_id, d.weight)
        if len(new_pay) > 0x3FFF:
            raise ValueError(f"Chest payload exceeds 14-bit size limit: {len(new_pay)}")
        self.payload = new_pay

    def to_bytes(self) -> bytes:
        psz = len(self.payload)
        assert psz <= 0x3FFF
        raw_sz = (self.raw_flags & 0xC000) | psz
        return struct.pack(">HHH", raw_sz, self.x, self.y) + self.name_raw + bytes(self.payload)


@dataclass
class SsdFile:
    header_tail: bytes  # bytes [0x1E..0x40]
    num_spawns: int
    num_sec1: int
    sec0_spawns_raw: bytes  # num_spawns * 4 bytes
    multipliers: List[float]  # 6 floats
    sec0_tail_raw: bytes  # any bytes between multipliers and off1
    sec1_raw: bytes  # exact bytes [off1..off2]
    enemies: List[EnemySpawn]
    sec2_pad_len: int  # original padding between sec2 end and off3
    gimmicks: List[GimmickRecord]

    @classmethod
    def from_bytes(cls, data: bytes) -> "SsdFile":
        if len(data) < 0x40 or data[:4] != b"SSD*":
            raise ValueError("Not a valid SSD* stage file")
        off0, off1, off2, off3, sec3_sz = struct.unpack(">5I", data[4:24])
        num_spawns, num_sec1, num_enemies = struct.unpack(">3H", data[24:30])
        assert off0 == 0x40, f"Unexpected off0={off0:#x}"
        header_tail = data[0x1E:0x40]

        spawns_end = off0 + num_spawns * 4
        sec0_spawns_raw = data[off0:spawns_end]
        mults = list(struct.unpack(">6f", data[spawns_end : spawns_end + 24]))
        sec0_tail_raw = data[spawns_end + 24 : off1]
        sec1_raw = data[off1:off2]

        enemies: List[EnemySpawn] = []
        for k in range(num_enemies):
            eoff = off2 + k * 32
            flags, ex, ey = struct.unpack(">IHH", data[eoff : eoff + 8])
            codename = data[eoff + 8 : eoff + 32].split(b"\x00", 1)[0].decode("ascii", errors="replace")
            enemies.append(EnemySpawn(flags, ex, ey, codename))
        sec2_pad_len = off3 - (off2 + num_enemies * 32)
        assert sec2_pad_len >= 0

        end3 = off3 + sec3_sz
        if end3 > len(data):
            # A cut-off file would otherwise parse quietly with a shorter last record (slices
            # never fail) and be written back shorter still.
            raise ValueError(f"SSD* file is cut off: section 3 ends at {end3:#x}, file has {len(data):#x} bytes")
        gimmicks: List[GimmickRecord] = []
        pos = off3
        while pos < end3:
            raw_sz, gx, gy = struct.unpack(">HHH", data[pos : pos + 6])
            name_raw = data[pos + 6 : pos + 32]
            plen = raw_sz & 0x3FFF
            rflags = raw_sz & 0xC000
            payload = bytearray(data[pos + 32 : pos + 32 + plen])
            gimmicks.append(GimmickRecord(rflags, gx, gy, name_raw, payload))
            pos += 32 + plen
        assert pos == end3, f"Section 3 parse drift: pos={pos:#x} != end3={end3:#x}"

        return cls(
            header_tail=header_tail,
            num_spawns=num_spawns,
            num_sec1=num_sec1,
            sec0_spawns_raw=sec0_spawns_raw,
            multipliers=mults,
            sec0_tail_raw=sec0_tail_raw,
            sec1_raw=sec1_raw,
            enemies=enemies,
            sec2_pad_len=sec2_pad_len,
            gimmicks=gimmicks,
        )

    @classmethod
    def load(cls, path: Path | str) -> "SsdFile":
        return cls.from_bytes(Path(path).read_bytes())

    def chests(self) -> List[GimmickRecord]:
        return [g for g in self.gimmicks if g.is_chest]

    def boss_chest(self, stage_stem: str | None = None) -> GimmickRecord | None:
        cs = self.chests()
        if not cs:
            return None
        # Verified invariant across all 22 chapters (Normal & Hard):
        # Ch1-Ch7 (stage00_00,01,02,05,07,08,04) -> last chest; Ch8-Ch11 (03,09,10,11) -> first chest.
        if stage_stem:
            if any(stage_stem.startswith(p) for p in ("stage00_03_", "stage00_09_", "stage00_10_", "stage00_11_")):
                return cs[0]
            if any(
                stage_stem.startswith(p)
                for p in (
                    "stage00_00_", "stage00_01_", "stage00_02_", "stage00_05_",
                    "stage00_07_", "stage00_08_", "stage00_04_",
                )
            ):
                return cs[-1]
        non_special = [c for c in cs if c.get_chest_drops() and 0 <= c.get_chest_header()[2] < 30]
        if not non_special:
            return None
        return max(non_special, key=lambda c: len(c.get_chest_drops()))

    def to_bytes(self) -> bytes:
        off0 = 0x40
        sec0 = self.sec0_spawns_raw + struct.pack(">6f", *self.multipliers) + self.sec0_tail_raw
        off1 = off0 + len(sec0)
        off2 = off1 + len(self.sec1_raw)

        sec2 = b"".join(e.to_bytes() for e in self.enemies)
        sec2_pad = b"\x00" * self.sec2_pad_len
        off3 = off2 + len(sec2) + len(sec2_pad)

        sec3 = b"".join(g.to_bytes() for g in self.gimmicks)
        sec3_sz = len(sec3)

        header = (
            b"SSD*"
            + struct.pack(">5I", off0, off1, off2, off3, sec3_sz)
            + struct.pack(">3H", self.num_spawns, self.num_sec1, len(self.enemies))
            + self.header_tail
        )
        assert len(header) == 0x40

        out = header + sec0 + self.sec1_raw + sec2 + sec2_pad + sec3
        aligned_len = _align16(len(out))
        if aligned_len > len(out):
            out += b"\x00" * (aligned_len - len(out))
        return out

    def save(self, path: Path | str) -> None:
        Path(path).write_bytes(self.to_bytes())


def verify_all(vanilla_root: Path) -> None:
    files = sorted(
        list((vanilla_root / "base_data" / "stage").glob("*_set*.dat"))
        + list((vanilla_root / "dlc_data").rglob("*_set*.dat"))
    )
    assert len(files) == 24, f"Expected 24 stage files, found {len(files)}"
    exact = 0
    for p in files:
        orig = p.read_bytes()
        ssd = SsdFile.from_bytes(orig)
        reenc = ssd.to_bytes()
        assert reenc == orig, f"Byte mismatch on {p.name}: orig={len(orig)} reenc={len(reenc)}"
        exact += 1
    print(f"Verified {exact}/{len(files)} SSD* stage files: 100% byte-for-byte identical round-trip.")


if __name__ == "__main__":
    verify_all(Path(__file__).resolve().parents[2] / "vanilla_backup")
