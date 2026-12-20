"""Character skin tool: export a character's sprite sheets to PNG, import edited PNGs back.

Sprite sheet format (.CSR, verified 2026-12-20 against data/opd/player/soma):
  8752 bytes = 560-byte header (same in every player sheet: 128x128, 4bpp) + 8192 bytes of
  pixels, 128x128, 4 bits per pixel, row-major; the even pixel is the HIGH nibble.
  Index 0 is transparent; 1..15 come from the character's .COL palette (16,416 bytes,
  palettes pal[0..7] at [32..544), 16 entries x 4 bytes B,G,R,A with 5-bit channels).
  Each sheet holds whole animation frames. Where each frame is cut from is stored
  elsewhere (the player DLL / OPD), so a skin must keep every pose inside the pixels the
  vanilla pose covers (painting over transparent pixels that a frame's box never reads is
  invisible in game).

A skin = edited copies of some of a character's sheets, in
  <user_data>/hrmod/skins/<char>/<skin name>/<sheet>.csr
(only sheets that differ from vanilla are written). Game art and anything derived from it,
skins included, must never be committed to git.

Usage (from the repo root, sandbox by default):
  python mod_workspace/tools/skin_tool.py list
  python mod_workspace/tools/skin_tool.py export soma --out skins_work/soma [--slot 0]
      -> one 128x128 indexed PNG per sheet + atlas.png (all sheets, read-only overview)
  python mod_workspace/tools/skin_tool.py import soma skins_work/soma --name "White Coat"
      -> validates every PNG and writes the changed sheets into the skin folder
PNGs may be indexed (palette order must match the export) or RGB/RGBA; RGB pixels must use
exactly the exported colours (magenta 255,0,255 or alpha 0 = transparent).
"""
from __future__ import annotations

import argparse
import os
import re
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import hod_paths  # noqa: E402

DIM = 128
HDR = 560
CSR_SIZE = HDR + DIM * DIM // 2
COL_SIZE = 16416
KEY_RGB = (255, 0, 255)

# char id (mod_extras.cpp numbering) -> (name, folder under data/opd/player, palette file, in DLC?)
CHARS = {
    1: ("soma", "soma", "c_soma.col", False),
    2: ("alucard", "aru", "C_X2BASE.COL", False),
    3: ("jonathan", "tpm", "c_tpm.col", False),
    4: ("julius", "julius", "c_juli.col", True),
    5: ("richter", "ric", "c_0s_ric.col", True),
    6: ("shanoa", "syanoa", "c_rplay.col", False),
    7: ("charlotte", "tpf", "C_TPF.COL", False),
    8: ("yoko", "yoko", "c_yoko.col", True),
    9: ("maria", "maria", "C_2PLAY.COL", True),
    10: ("simon", "simon", "c_simon.col", True),
    11: ("getsu", "fuma", "c_fuma.col", True),
}


def find_char(arg: str) -> int:
    a = arg.strip().lower()
    for cid, (name, folder, _, _) in CHARS.items():
        if a in (str(cid), name, folder.lower()):
            return cid
    raise SystemExit(f"[ERROR] unknown character {arg!r}; see `list`")


def char_dir(cid: int) -> Path | None:
    name, folder, col, dlc = CHARS[cid]
    roots = []
    if dlc:
        base = hod_paths.user_dlc()
        if base.is_dir():
            roots = [p / "data" for p in sorted(base.iterdir()) if p.is_dir()]
    else:
        roots = [hod_paths.game_base()]
    for r in roots:
        d = r / "opd" / "player" / folder
        if d.is_dir() and any(f.name.lower() == col.lower() for f in d.iterdir()):
            return d
    return None


def find_ci(d: Path, name: str) -> Path | None:
    for f in d.iterdir():
        if f.name.lower() == name.lower():
            return f
    return None


def sheets(d: Path) -> list[Path]:
    out = []
    for f in sorted(d.iterdir(), key=lambda p: p.name.lower()):
        if f.suffix.lower() == ".csr" and f.stat().st_size == CSR_SIZE:
            out.append(f)
    return out


def read_palette(col_path: Path, slot: int) -> list[tuple[int, int, int]]:
    data = col_path.read_bytes()
    if len(data) != COL_SIZE:
        raise SystemExit(f"[ERROR] {col_path} is {len(data)} bytes, expected {COL_SIZE}")
    pal = []
    off = 32 + slot * 64
    for i in range(16):
        b, g, r, _a = data[off + i * 4: off + i * 4 + 4]
        pal.append((r * 255 // 31, g * 255 // 31, b * 255 // 31))
    pal[0] = KEY_RGB
    return pal


def csr_to_idx(raw: bytes) -> bytearray:
    px = raw[HDR:HDR + DIM * DIM // 2]
    idx = bytearray(DIM * DIM)
    for i, b in enumerate(px):
        idx[2 * i] = b >> 4
        idx[2 * i + 1] = b & 15
    return idx


def idx_to_csr(header: bytes, idx: bytes) -> bytes:
    px = bytearray(DIM * DIM // 2)
    for i in range(len(px)):
        px[i] = ((idx[2 * i] & 15) << 4) | (idx[2 * i + 1] & 15)
    return header[:HDR] + bytes(px)


# ---- minimal PNG writer/reader (stdlib only) ---------------------------------------

def _chunk(t: bytes, d: bytes) -> bytes:
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)


def write_indexed_png(path: Path, w: int, h: int, idx: bytes, pal) -> None:
    rows = b"".join(b"\0" + bytes(idx[y * w:(y + 1) * w]) for y in range(h))
    plte = b"".join(bytes(c) for c in pal)
    data = (b"\x89PNG\r\n\x1a\n"
            + _chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
            + _chunk(b"PLTE", plte)
            + _chunk(b"tRNS", b"\x00")  # index 0 transparent
            + _chunk(b"IDAT", zlib.compress(rows, 9))
            + _chunk(b"IEND", b""))
    path.write_bytes(data)


def _paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else (b if pb <= pc else c)


def read_png(path: Path):
    """Returns (w, h, kind, pixels, palette, trns). kind 'idx' -> pixels are indices,
    'rgba' -> pixels are (r,g,b,a) tuples."""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, idat, plte, trns = 8, b"", None, None
    w = h = depth = ctype = interlace = 0
    while pos < len(data):
        n, = struct.unpack(">I", data[pos:pos + 4])
        t = data[pos + 4:pos + 8]
        d = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if t == b"IHDR":
            w, h, depth, ctype, _c, _f, interlace = struct.unpack(">IIBBBBB", d)
        elif t == b"PLTE":
            plte = [tuple(d[i:i + 3]) for i in range(0, len(d), 3)]
        elif t == b"tRNS":
            trns = d
        elif t == b"IDAT":
            idat += d
        elif t == b"IEND":
            break
    if interlace:
        raise ValueError("interlaced PNG; save without interlacing")
    chans = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(ctype)
    if chans is None or depth not in (1, 2, 4, 8) or (depth != 8 and ctype != 3):
        raise ValueError(f"unsupported PNG (color type {ctype}, {depth}-bit); use 8-bit RGB/RGBA or indexed")
    bpp = max(1, chans * depth // 8)
    stride = (w * chans * depth + 7) // 8
    raw = zlib.decompress(idat)
    prev = bytearray(stride)
    rows = []
    p = 0
    for _y in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif f == 4:
                line[i] = (line[i] + _paeth(a, b, c)) & 255
        rows.append(line)
        prev = line
    if ctype == 3:
        px = []
        per = 8 // depth
        for line in rows:
            for x in range(w):
                byte = line[x // per]
                shift = 8 - depth * (x % per + 1)
                px.append((byte >> shift) & ((1 << depth) - 1))
        return w, h, "idx", px, plte, trns
    px = []
    for line in rows:
        for x in range(w):
            s = line[x * chans:(x + 1) * chans]
            if ctype == 0:
                px.append((s[0], s[0], s[0], 255))
            elif ctype == 4:
                px.append((s[0], s[0], s[0], s[1]))
            elif ctype == 2:
                px.append((s[0], s[1], s[2], 255))
            else:
                px.append((s[0], s[1], s[2], s[3]))
    return w, h, "rgba", px, None, None


def png_to_idx(path: Path, pal) -> bytearray:
    w, h, kind, px, plte, trns = read_png(path)
    if (w, h) != (DIM, DIM):
        raise ValueError(f"is {w}x{h}, must be {DIM}x{DIM}")
    lut = {c: i for i, c in enumerate(pal)}
    if kind == "idx":
        # Indexed: trust indices if the palette still matches the export; else go by colour.
        if plte and [tuple(c) for c in plte[:16]] == list(pal) and max(px) < 16:
            return bytearray(px)
        px = [(*(plte[i] if plte and i < len(plte) else (0, 0, 0)),
               (trns[i] if trns and i < len(trns) else 255)) for i in px]
    out = bytearray(DIM * DIM)
    bad = {}
    for i, (r, g, b, a) in enumerate(px):
        if a == 0 or (r, g, b) == KEY_RGB:
            continue
        v = lut.get((r, g, b))
        if v is None or v == 0:
            bad.setdefault((r, g, b), (i % DIM, i // DIM))
            continue
        out[i] = v
    if bad:
        sample = ", ".join(f"rgb{c} at {xy}" for c, xy in list(bad.items())[:5])
        raise ValueError(f"{len(bad)} colour(s) not in the character's palette: {sample}")
    return out


# ---- commands ---------------------------------------------------------------------------

def cmd_list(_args) -> int:
    print(f"target: {hod_paths.current_target()}")
    for cid, (name, folder, col, dlc) in CHARS.items():
        d = char_dir(cid)
        n = len(sheets(d)) if d else 0
        where = str(d) if d else "(not found" + (": DLC not unpacked yet)" if dlc else ")")
        print(f"  {cid:2d} {name:10s} {n:3d} sheets  {where}")
    skins = hod_paths.user_root() / "hrmod" / "skins"
    if skins.is_dir():
        for c in sorted(skins.iterdir()):
            for s in sorted(c.iterdir()) if c.is_dir() else []:
                print(f"  skin {c.name}/{s.name}: {len(list(s.glob('*.csr')))} sheets")
    return 0


def cmd_export(args) -> int:
    cid = find_char(args.char)
    d = char_dir(cid)
    if not d:
        raise SystemExit(f"[ERROR] {CHARS[cid][0]} not found in the {hod_paths.current_target()} install")
    pal = read_palette(find_ci(d, CHARS[cid][2]), args.slot)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    shs = sheets(d)
    cols = 8
    atlas_w, atlas_h = cols * DIM, ((len(shs) + cols - 1) // cols) * DIM
    atlas = bytearray(atlas_w * atlas_h)
    for k, s in enumerate(shs):
        idx = csr_to_idx(s.read_bytes())
        write_indexed_png(out / (s.stem + ".png"), DIM, DIM, idx, pal)
        ox, oy = (k % cols) * DIM, (k // cols) * DIM
        for y in range(DIM):
            atlas[(oy + y) * atlas_w + ox:(oy + y) * atlas_w + ox + DIM] = idx[y * DIM:(y + 1) * DIM]
    write_indexed_png(out / "atlas.png", atlas_w, atlas_h, atlas, pal)
    (out / "README.txt").write_text(
        f"{CHARS[cid][0]} sprite sheets from {d} (palette slot {args.slot}).\n"
        "Edit the per-sheet PNGs (not atlas.png). Keep them 128x128 and use only the 15 colours\n"
        "already in the palette; magenta / transparent = empty. Keep each pose inside the area\n"
        "the original pose covers. Then run skin_tool.py import.\n"
        "This is game art: never commit it to git.\n", encoding="utf-8")
    print(f"exported {len(shs)} sheets of {CHARS[cid][0]} to {out}")
    return 0


def cmd_import(args) -> int:
    cid = find_char(args.char)
    d = char_dir(cid)
    if not d:
        raise SystemExit(f"[ERROR] {CHARS[cid][0]} not found in the {hod_paths.current_target()} install")
    name = args.name.strip()
    if not re.fullmatch(r"[A-Za-z0-9 _\-]{1,32}", name):
        raise SystemExit("[ERROR] --name: 1-32 letters, digits, space, _ or -")
    pal = read_palette(find_ci(d, CHARS[cid][2]), args.slot)
    src = Path(args.src)
    dst = hod_paths.user_root() / "hrmod" / "skins" / CHARS[cid][0] / name
    by_stem = {s.stem.lower(): s for s in sheets(d)}
    changed, errors, unknown = [], [], []
    for png in sorted(src.glob("*.png")):
        if png.stem.lower() == "atlas":
            continue
        sheet = by_stem.get(png.stem.lower())
        if not sheet:
            unknown.append(png.name)
            continue
        try:
            idx = png_to_idx(png, pal)
        except ValueError as e:
            errors.append(f"{png.name}: {e}")
            continue
        vanilla = sheet.read_bytes()
        new = idx_to_csr(vanilla, idx)
        if new != vanilla:
            van_idx = csr_to_idx(vanilla)
            outside = sum(1 for i in range(DIM * DIM) if idx[i] and not van_idx[i])
            changed.append((sheet.name, new, outside))
    for e in errors:
        print("[ERROR]", e)
    if unknown:
        print("[WARN] no matching vanilla sheet, ignored:", ", ".join(unknown))
    if errors:
        return 1
    if not changed:
        print("nothing differs from vanilla; no skin written")
        return 0
    dst.mkdir(parents=True, exist_ok=True)
    for f in dst.glob("*.csr"):
        f.unlink()
    for fname, data, outside in changed:
        (dst / fname).write_bytes(data)
        note = f"  ({outside} px painted where vanilla was empty: may be cut off in game)" if outside else ""
        print(f"  {fname}{note}")
    print(f"wrote {len(changed)} sheet(s) to {dst}")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--target", choices=hod_paths.TARGETS, default="sandbox")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    e = sub.add_parser("export")
    e.add_argument("char")
    e.add_argument("--out", required=True)
    e.add_argument("--slot", type=int, default=0, choices=range(8))
    i = sub.add_parser("import")
    i.add_argument("char")
    i.add_argument("src")
    i.add_argument("--name", required=True)
    i.add_argument("--slot", type=int, default=0, choices=range(8))
    args = ap.parse_args()
    hod_paths.set_target(args.target)
    return {"list": cmd_list, "export": cmd_export, "import": cmd_import}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
