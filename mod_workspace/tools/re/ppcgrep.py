#!/usr/bin/env python3
"""Grep the ReXGlue generated PPC C++ and report the enclosing function for each hit.

Usage:
  python ppcgrep.py <regex> [--mod default|dllyoko|...] [--max N] [--ctx K]
  python ppcgrep.py --func sub_XXXXXXXX [--mod default] [--lines N]   # dump a function body
"""
import argparse
import bisect
import re
import sys
from pathlib import Path

GEN = Path(__file__).resolve().parents[2] / "recomp_build" / "pkg" / "src" / "generated"
FN_RE = re.compile(r"^(?:DEFINE_REX_FUNC|PPC_FUNC_IMPL)\((?:__imp__)?(sub_[0-9A-Fa-f]+)\)")


def files_for(mod):
    d = GEN / mod
    return sorted(p for p in d.glob("*.cpp") if "recomp" in p.name)


def index(lines):
    starts, names = [], []
    for i, ln in enumerate(lines):
        m = FN_RE.match(ln)
        if m:
            starts.append(i)
            names.append(m.group(1))
    return starts, names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pattern", nargs="?")
    ap.add_argument("--mod", default="default")
    ap.add_argument("--max", type=int, default=200)
    ap.add_argument("--ctx", type=int, default=0)
    ap.add_argument("--func")
    ap.add_argument("--lines", type=int, default=400)
    ap.add_argument("--asm", action="store_true", help="only print asm comment lines when dumping")
    ap.add_argument("--funcs-only", action="store_true")
    a = ap.parse_args()

    if a.func:
        target = a.func
        for p in files_for(a.mod):
            lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
            for i, ln in enumerate(lines):
                m = FN_RE.match(ln)
                if m and m.group(1).lower() == target.lower():
                    out = []
                    for j in range(i, len(lines)):
                        if j > i and FN_RE.match(lines[j]):
                            break
                        s = lines[j]
                        if a.asm:
                            t = s.strip()
                            if not (t.startswith("//") or t.startswith("loc_") or j == i):
                                continue
                        out.append(f"{j+1}: {s}")
                        if len(out) >= a.lines:
                            break
                    print(f"== {p.name}")
                    print("\n".join(out))
                    return
        print("not found")
        return

    rx = re.compile(a.pattern)
    count = 0
    seen_funcs = {}
    for p in files_for(a.mod):
        lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
        starts, names = None, None
        for i, ln in enumerate(lines):
            if rx.search(ln):
                if starts is None:
                    starts, names = index(lines)
                k = bisect.bisect_right(starts, i) - 1
                fn = names[k] if k >= 0 else "?"
                if a.funcs_only:
                    seen_funcs[fn] = seen_funcs.get(fn, 0) + 1
                    continue
                print(f"{p.name}:{i+1} [{fn}] {ln.strip()}")
                for c in range(1, a.ctx + 1):
                    if i + c < len(lines):
                        print(f"    {lines[i+c].strip()}")
                count += 1
                if count >= a.max:
                    return
    if a.funcs_only:
        for fn, c in sorted(seen_funcs.items()):
            print(fn, c)


if __name__ == "__main__":
    main()
