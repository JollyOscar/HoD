"""Read, render and build the game's 2D animation files (.OPD) and their sprite sheets (.CSR).

OPD layout (big endian; every one of the 15 player files parses and rebuilds byte for byte):
  0x20  12 x u32: file size, 0x50, 0xC4, 0x114, 0xE8, sheet list offset, sheet list size,
        frame offset, frame size, animation offset, animation size, 0
  0x118 palette file name (length-prefixed), one entry
  sheet list : u16 count, u8 entry size (38), 13 bytes 0, then per sheet: length-prefixed name
               + 25 bytes the loader overwrites
  frames     : u16 count, u8 45 (header), u8 8 (hitbox), u8 22 (part), 11 bytes 0, then per frame
               45-byte header (byte 40 = hitboxes, byte 42 = parts), hitboxes, parts
               hitbox = s16 x, y, u16 w, h          (relative to the character's origin = feet)
               part   = s16 x, y, u16 sheet, u, v, w, h, u8 palette row, u8 flip (2 = left-right, 1 = upside down), 6 bytes 0
  animations : u16 count, u8 39 (header), u8 21 (step), 12 bytes 0, then per animation
               39-byte header (bytes 0..27 = zero-terminated editor name, byte 34 = steps), steps
               step = u16 frame, u16 duration (1/60 s), 17 bytes (kept as they are)
Sheets are 128x128, 4 bits per pixel (see skin_tool.py). Facing: the art looks LEFT or RIGHT as drawn
in the sheet; the game mirrors it.

Rendering or exporting vanilla files produces game art: keep the output out of git.

Usage:
  python mod_workspace/tools/opd_tool.py info   <file.opd>
  python mod_workspace/tools/opd_tool.py check  <folder>             round trip every .opd below it
  python mod_workspace/tools/opd_tool.py sheet  <file.opd> out.png   one row per animation
"""
from __future__ import annotations

import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

FRAME_HDR, HIT_SIZE, PART_SIZE = 45, 8, 22
ANIM_HDR, STEP_SIZE = 39, 21
SHEET_ENTRY = 38
DIM, CSR_HDR = 128, 560


@dataclass
class Part:
    x: int
    y: int
    sheet: int
    u: int
    v: int
    w: int
    h: int
    pal: int = 0
    flip: int = 0
    tail: bytes = b"\0" * 6

    def pack(self) -> bytes:
        return struct.pack(">hh5HBB", self.x, self.y, self.sheet, self.u, self.v, self.w, self.h,
                           self.pal, self.flip) + self.tail


@dataclass
class Frame:
    parts: list[Part] = field(default_factory=list)
    hits: list[tuple[int, int, int, int]] = field(default_factory=list)
    header: bytes = b"\0" * FRAME_HDR

    def pack(self) -> bytes:
        h = bytearray(self.header)
        h[40], h[42] = len(self.hits), len(self.parts)
        return (bytes(h) + b"".join(struct.pack(">hhHH", *b) for b in self.hits)
                + b"".join(p.pack() for p in self.parts))


@dataclass
class Step:
    frame: int
    time: int
    tail: bytes = bytes([0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0])

    def pack(self) -> bytes:
        return struct.pack(">HH", self.frame, self.time) + self.tail


@dataclass
class Anim:
    steps: list[Step]
    header: bytes = b"\0" * ANIM_HDR

    @property
    def name(self) -> str:
        return self.header[:28].split(b"\0")[0].decode("shift_jis", "replace")

    def pack(self) -> bytes:
        h = bytearray(self.header)
        h[34] = len(self.steps)
        return bytes(h) + b"".join(s.pack() for s in self.steps)


@dataclass
class Opd:
    prefix: bytes            # everything before the sheet list (header + default blocks + palette name)
    sheet_hdr: bytes
    sheets: list[bytes]      # raw 38-byte entries
    frame_hdr: bytes
    frames: list[Frame]
    anim_hdr: bytes
    anims: list[Anim]

    @staticmethod
    def parse(b: bytes) -> "Opd":
        t = struct.unpack(">12I", b[0x20:0x50])
        if t[0] != len(b):
            raise ValueError("not an OPD (size field)")
        so, fo, ao = t[5], t[7], t[9]
        n = struct.unpack_from(">H", b, so)[0]
        sheets = [b[so + 16 + i * SHEET_ENTRY: so + 16 + (i + 1) * SHEET_ENTRY] for i in range(n)]
        frames, p = [], fo + 16
        for _ in range(struct.unpack_from(">H", b, fo)[0]):
            h = b[p:p + FRAME_HDR]
            p += FRAME_HDR
            hits = [struct.unpack_from(">hhHH", b, p + HIT_SIZE * k) for k in range(h[40])]
            p += HIT_SIZE * h[40]
            parts = []
            for _k in range(h[42]):
                v = struct.unpack_from(">hh5HBB", b, p)
                parts.append(Part(*v, tail=b[p + 16:p + PART_SIZE]))
                p += PART_SIZE
            frames.append(Frame(parts, hits, h))
        if p != fo + t[8]:
            raise ValueError("frame section size mismatch")
        anims, p = [], ao + 16
        for _ in range(struct.unpack_from(">H", b, ao)[0]):
            h = b[p:p + ANIM_HDR]
            p += ANIM_HDR
            steps = []
            for _k in range(h[34]):
                fr, tm = struct.unpack_from(">HH", b, p)
                steps.append(Step(fr, tm, b[p + 4:p + STEP_SIZE]))
                p += STEP_SIZE
            anims.append(Anim(steps, h))
        if p != ao + t[10]:
            raise ValueError("animation section size mismatch")
        return Opd(b[:so], b[so:so + 16], sheets, b[fo:fo + 16], frames, b[ao:ao + 16], anims)

    def build(self) -> bytes:
        def sect(hdr: bytes, items: list[bytes]) -> bytes:
            return struct.pack(">H", len(items)) + hdr[2:] + b"".join(items)
        s = sect(self.sheet_hdr, self.sheets)
        f = sect(self.frame_hdr, [x.pack() for x in self.frames])
        a = sect(self.anim_hdr, [x.pack() for x in self.anims])
        so = len(self.prefix)
        pre = bytearray(self.prefix)
        fo = so + len(s)
        ao = fo + len(f)
        struct.pack_into(">I", pre, 0x20, ao + len(a))
        struct.pack_into(">6I", pre, 0x34, so, len(s), fo, len(f), ao, len(a))
        return bytes(pre) + s + f + a

    def sheet_name(self, i: int) -> str:
        e = self.sheets[i]
        return e[1:1 + e[0]].decode("ascii")


def find_ci(d: Path, name: str) -> Path | None:
    return next((f for f in d.iterdir() if f.name.lower() == name.lower()), None)


def load_sheet(path: Path):
    import numpy as np
    raw = np.frombuffer(path.read_bytes(), np.uint8)[CSR_HDR:CSR_HDR + DIM * DIM // 2]
    out = np.empty(DIM * DIM, np.uint8)
    out[0::2], out[1::2] = raw >> 4, raw & 15
    return out.reshape(DIM, DIM)


def pack_sheet(header: bytes, idx) -> bytes:
    a = idx.reshape(-1)
    return header[:CSR_HDR] + ((a[0::2] << 4) | (a[1::2] & 15)).astype("uint8").tobytes()


def load_palettes(path: Path):
    import numpy as np
    raw = np.frombuffer(path.read_bytes(), np.uint8)[32:32 + 256 * 64].reshape(256, 16, 4)
    out = np.zeros((256, 16, 4), np.uint8)
    out[..., :3] = raw[..., 2::-1].astype(int) * 255 // 31
    out[:, 1:, 3] = 255
    return out


class Renderer:
    def __init__(self, opd_path: Path):
        self.opd = Opd.parse(opd_path.read_bytes())
        d = opd_path.parent
        self.sheets = [load_sheet(find_ci(d, self.opd.sheet_name(i)) or d / "missing")
                       for i in range(len(self.opd.sheets))]
        n = self.opd.prefix[0x119]
        self.pals = load_palettes(find_ci(d, self.opd.prefix[0x11A:0x11A + n].decode("ascii")))

    def frame(self, i: int, box=(-64, -80, 64, 24), pal_base: int = 0):
        """RGBA picture of one frame; box = area around the origin."""
        import numpy as np
        x0, y0, x1, y1 = box
        img = np.zeros((y1 - y0, x1 - x0, 4), np.uint8)
        for p in reversed(self.opd.frames[i].parts):
            if p.sheet >= len(self.sheets) or p.w == 0:
                continue
            src = self.sheets[p.sheet][p.v:p.v + p.h, p.u:p.u + p.w]
            if p.flip & 2:
                src = src[:, ::-1]
            if p.flip & 1:
                src = src[::-1]
            for yy in range(src.shape[0]):
                ty = p.y - y0 + yy
                if not 0 <= ty < img.shape[0]:
                    continue
                for xx in np.nonzero(src[yy])[0]:
                    tx = p.x - x0 + int(xx)
                    if 0 <= tx < img.shape[1]:
                        img[ty, tx] = self.pals[(p.pal + pal_base) & 255][src[yy, xx]]
        return img


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print(__doc__)
        return 1
    cmd, path = argv[0], Path(argv[1])
    if cmd == "check":
        bad = n = 0
        for f in sorted(path.rglob("*")):
            if f.suffix.lower() != ".opd":
                continue
            raw = f.read_bytes()
            n += 1
            try:
                ok = Opd.parse(raw).build() == raw
            except (ValueError, struct.error, IndexError) as e:
                ok = False
                print(f"  {f}: {e}")
            bad += not ok
        print(f"{n - bad}/{n} files rebuild byte for byte")
        return 1 if bad else 0
    opd = Opd.parse(path.read_bytes())
    if cmd == "info":
        print(f"{len(opd.sheets)} sheets, {len(opd.frames)} frames, {len(opd.anims)} animations")
        for i, a in enumerate(opd.anims):
            print(f"{i:3d} {a.name!r:32s} " + " ".join(f"{s.frame}:{s.time}" for s in a.steps))
        return 0
    if cmd == "sheet":
        from PIL import Image, ImageDraw
        r = Renderer(path)
        w, h = 96, 84
        cols = min(16, max(len(a.steps) for a in opd.anims))
        im = Image.new("RGB", (cols * w + 24, len(opd.anims) * h), (70, 74, 90))
        dr = ImageDraw.Draw(im)
        for i, a in enumerate(opd.anims):
            dr.text((2, i * h + 2), str(i), fill=(255, 255, 0))
            for j, s in enumerate(a.steps[:cols]):
                if s.frame < len(opd.frames):
                    f = Image.fromarray(r.frame(s.frame, (-48, -64, 48, 20)))
                    im.paste(f, (24 + j * w, i * h), f)
        im.save(argv[2])
        return 0
    print(__doc__)
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
