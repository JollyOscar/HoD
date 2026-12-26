#!/usr/bin/env python3
"""
Konami TXRC Text Resource Codec for Castlevania: Harmony of Despair (Xbox 360 / HarmonyRecomp).

Format (CVHD Big-Endian variant, matching Konami TXRC / piratesephiroth/txrcconv):
  [0x00..0x04] magic      : b"TXRC"
  [0x04..0x08] key        : 4-byte obfuscation key (k0, k1, k2, k3)
  [0x08..0x0C] version    : u32 BE (1)
  [0x0C..0x10] cat_cnt_off: u32 BE (0x20) -> u16 BE category count (padded to 16B)
  [0x10..0x14] cat_tbl_off: u32 BE (0x30) -> num_cats * (u16 BE count, u16 BE start_idx)
  [0x14..0x18] idx_tbl_off: u32 BE        -> 16-byte aligned u32 BE entries: (byte_len << 22) | byte_off
  [0x18..0x1C] text_off   : u32 BE        -> 16-byte aligned scrambled UTF-8 string pool
  [0x1C..0x20] reserved   : u32 BE (0)

Scrambling (CVHD):
  - Bytes [0 .. text_off) are stored UNSCRAMBLED (big-endian header + category table + index table).
  - Bytes [text_off .. EOF) are XORed with: (key[i % 3] + (i // 3) * key[3]) & 0xFF
    where `i` is the absolute file byte offset.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Tuple


CATEGORY_NAMES = {
    0: "weapon_names",
    1: "weapon_descs",
    2: "guard_names",
    3: "guard_descs",
    4: "use_names",
    5: "use_descs",
    6: "char_full_names",
    7: "char_bios",
    8: "char_short_names",
    9: "enemy_names",
    10: "enemy_descs",
    11: "ui_prompts",
    12: "stages_and_menus",
    13: "skill_names",
    14: "skill_descs",
    15: "misc_symbols",
    16: "system_messages",
}


def _align16(n: int) -> int:
    return (n + 15) & ~15


def _scramble_slice(buf: bytearray, start: int, key: bytes) -> None:
    k0, k1, k2, k3 = key[0], key[1], key[2], key[3]
    k3_tuple = (k0, k1, k2)
    for i in range(start, len(buf)):
        buf[i] ^= (k3_tuple[i % 3] + (i // 3) * k3) & 0xFF


@dataclass
class TxrcFile:
    key: bytes
    version: int
    reserved: int
    cat_cnt_off: int
    cat_tbl_off: int
    categories: List[List[str]]
    extra_cat_cnt_tail: bytes = b"\x00" * 14

    @classmethod
    def from_bytes(cls, raw: bytes) -> "TxrcFile":
        if len(raw) < 32 or raw[:4] != b"TXRC":
            raise ValueError("Not a valid TXRC file (missing TXRC magic)")
        magic, key, version, cat_cnt_off, cat_tbl_off, idx_tbl_off, text_off, reserved = struct.unpack(
            ">4s4s6I", raw[:32]
        )
        assert magic == b"TXRC"

        # Unscramble text pool [text_off .. EOF)
        dec = bytearray(raw)
        _scramble_slice(dec, text_off, key)

        num_cats = struct.unpack(">H", raw[cat_cnt_off : cat_cnt_off + 2])[0]
        extra_tail = raw[cat_cnt_off + 2 : cat_tbl_off]

        cat_meta: List[Tuple[int, int]] = []
        for c in range(num_cats):
            cnt, start_idx = struct.unpack(">HH", raw[cat_tbl_off + c * 4 : cat_tbl_off + c * 4 + 4])
            cat_meta.append((cnt, start_idx))

        n_idx_slots = (text_off - idx_tbl_off) // 4
        entries = struct.unpack(f">{n_idx_slots}I", raw[idx_tbl_off : idx_tbl_off + n_idx_slots * 4])

        categories: List[List[str]] = []
        for cnt, start_idx in cat_meta:
            cat_strs: List[str] = []
            for k in range(cnt):
                val = entries[start_idx + k]
                slen = (val >> 22) & 0x3FF
                soff = val & 0x3FFFFF
                if slen == 0:
                    cat_strs.append("")
                else:
                    if text_off + soff + slen > len(dec):
                        # Slices never fail: a cut-off file would read short strings quietly.
                        raise ValueError(f"TXRC file is cut off: string {start_idx + k} ends past the end of the file")
                    sbytes = bytes(dec[text_off + soff : text_off + soff + slen])
                    cat_strs.append(sbytes.decode("utf-8"))
            categories.append(cat_strs)

        return cls(
            key=key,
            version=version,
            reserved=reserved,
            cat_cnt_off=cat_cnt_off,
            cat_tbl_off=cat_tbl_off,
            categories=categories,
            extra_cat_cnt_tail=extra_tail,
        )

    @classmethod
    def load(cls, path: Path | str) -> "TxrcFile":
        return cls.from_bytes(Path(path).read_bytes())

    def get(self, cat: int, idx: int) -> str:
        return self.categories[cat][idx]

    def set(self, cat: int, idx: int, text: str) -> None:
        self.categories[cat][idx] = text

    def append(self, cat: int, text: str) -> int:
        if cat >= len(self.categories):
            raise IndexError(f"Category {cat} out of range (have {len(self.categories)})")
        idx = len(self.categories[cat])
        self.categories[cat].append(text)
        return idx

    def append_pair(self, name_cat: int, desc_cat: int, name: str, desc: str) -> int:
        """Append (name, desc) into paired name/desc categories and verify matching index."""
        n_idx = self.append(name_cat, name)
        d_idx = self.append(desc_cat, desc)
        if n_idx != d_idx:
            raise ValueError(
                f"Paired category desync: cat {name_cat} idx {n_idx} != cat {desc_cat} idx {d_idx}"
            )
        return n_idx

    def to_bytes(self) -> bytes:
        num_cats = len(self.categories)
        cat_cnt_off = self.cat_cnt_off
        cat_tbl_off = self.cat_tbl_off

        # Category table (num_cats * 4 bytes), padded to 16 bytes
        cat_tbl = bytearray()
        running_idx = 0
        flat_strings: List[str] = []
        for cat_strs in self.categories:
            cat_tbl += struct.pack(">HH", len(cat_strs), running_idx)
            running_idx += len(cat_strs)
            flat_strings.extend(cat_strs)

        idx_tbl_off = _align16(cat_tbl_off + len(cat_tbl))
        cat_tbl_pad = b"\x00" * (idx_tbl_off - (cat_tbl_off + len(cat_tbl)))

        # Pack string pool (deduplicating identical non-empty byte strings, matching Konami TXRC)
        text_pool = bytearray()
        seen: Dict[bytes, int] = {}
        idx_tbl = bytearray()
        for s in flat_strings:
            sb = s.encode("utf-8")
            if len(sb) == 0:
                idx_tbl += struct.pack(">I", 0)
                continue
            if len(sb) > 0x3FF:
                raise ValueError(f"TXRC string exceeds 1023-byte limit ({len(sb)} bytes): {s[:40]!r}")
            entry_val = seen.get(sb)
            if entry_val is None:
                off = len(text_pool)
                if off > 0x3FFFFF:
                    raise ValueError(f"TXRC text pool exceeds 4 MiB offset limit: {off:#x}")
                entry_val = (len(sb) << 22) | off
                seen[sb] = entry_val
                text_pool += sb
            idx_tbl += struct.pack(">I", entry_val)

        text_off = _align16(idx_tbl_off + len(idx_tbl))
        idx_tbl_pad = b"\x00" * (text_off - (idx_tbl_off + len(idx_tbl)))

        text_pool_aligned = _align16(len(text_pool))
        text_pad = b"\x00" * (text_pool_aligned - len(text_pool))

        header = struct.pack(
            ">4s4s6I",
            b"TXRC",
            self.key,
            self.version,
            cat_cnt_off,
            cat_tbl_off,
            idx_tbl_off,
            text_off,
            self.reserved,
        )
        cat_cnt_block = struct.pack(">H", num_cats) + self.extra_cat_cnt_tail
        assert len(header) == cat_cnt_off
        assert len(header) + len(cat_cnt_block) == cat_tbl_off

        out = bytearray()
        out += header
        out += cat_cnt_block
        out += cat_tbl
        out += cat_tbl_pad
        out += idx_tbl
        out += idx_tbl_pad
        assert len(out) == text_off
        out += text_pool
        out += text_pad

        # Scramble ONLY [text_off .. EOF) for CVHD big-endian format
        _scramble_slice(out, text_off, self.key)
        return bytes(out)

    def save(self, path: Path | str) -> None:
        Path(path).write_bytes(self.to_bytes())


def verify_all(vanilla_root: Path) -> None:
    files = sorted(vanilla_root.rglob("*.txrc"))
    assert files, f"No .txrc files found under {vanilla_root}"
    exact_bytes = 0
    for p in files:
        orig = p.read_bytes()
        tx = TxrcFile.from_bytes(orig)
        reenc = tx.to_bytes()
        tx2 = TxrcFile.from_bytes(reenc)
        assert tx.categories == tx2.categories, f"String mismatch after round-trip on {p}"
        if reenc == orig:
            exact_bytes += 1
    print(
        f"Verified {len(files)}/{len(files)} TXRC files: 100% lossless string round-trip "
        f"({exact_bytes}/{len(files)} byte-for-byte identical)."
    )


def main() -> None:
    ap = argparse.ArgumentParser(description="Konami TXRC codec for Castlevania: Harmony of Despair")
    sub = ap.add_subparsers(dest="cmd", required=True)

    sub.add_parser("verify", help="Verify round-trip encode/decode on all pristine TXRC files in vanilla_backup/")

    p_dump = sub.add_parser("dump", help="Dump decoded strings of a .txrc file")
    p_dump.add_argument("path", type=Path)
    p_dump.add_argument("--json", action="store_true", help="Output JSON instead of readable text")

    args = ap.parse_args()
    mod_root = Path(__file__).resolve().parents[2]

    if args.cmd == "verify":
        verify_all(mod_root / "vanilla_backup")
    elif args.cmd == "dump":
        tx = TxrcFile.load(args.path)
        if args.json:
            obj = {
                CATEGORY_NAMES.get(i, f"cat_{i}"): strs
                for i, strs in enumerate(tx.categories)
                if strs
            }
            print(json.dumps(obj, indent=2, ensure_ascii=False))
        else:
            for ci, strs in enumerate(tx.categories):
                if not strs:
                    continue
                cname = CATEGORY_NAMES.get(ci, f"cat_{ci}")
                print(f"=== Cat {ci:2d}: {cname} ({len(strs)}) ===")
                for idx, s in enumerate(strs):
                    print(f"  [{idx:3d}] {s!r}")


if __name__ == "__main__":
    main()
