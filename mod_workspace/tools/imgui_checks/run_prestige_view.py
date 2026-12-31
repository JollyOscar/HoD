#!/usr/bin/env python3
"""Compile and run prestige_view.cpp: the Prestige pages (src/prestige_view.cpp) drawn by the SDK's real Dear ImGui, headless, and their
buttons pressed. Seconds, no game.

  python mod_workspace/tools/imgui_checks/run_prestige_view.py --out <folder outside the repo>
  ... --data <folder>      # a data folder of the game or a DLC, as often as needed: then in the game's own letters, paper and sprites
  ... --imgui <sdk>/thirdparty/imgui

With --data the pictures show the game's own art: never commit them.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from run_osk_harness import HERE, REPO, SRC, find_imgui


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--data", type=Path, action="append", default=[])
    ap.add_argument("--imgui", type=Path)
    args = ap.parse_args()
    imgui = args.imgui or find_imgui()
    if not imgui or not (imgui / "imgui.h").exists():
        print("error: no Dear ImGui found; pass --imgui <sdk>/thirdparty/imgui")
        return 2
    if REPO in args.out.resolve().parents:
        print("error: --out must be outside the repo")
        return 2
    args.out.mkdir(parents=True, exist_ok=True)
    cxx = os.environ.get("CXX", "clang++" if os.name == "nt" else "g++")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / ("prestige_view" + (".exe" if os.name == "nt" else ""))
        build = subprocess.run([cxx, "-std=c++20", "-O2", f"-I{imgui}", f"-I{SRC}", str(HERE / "prestige_view.cpp"),
                                str(SRC / "prestige_view.cpp"), str(SRC / "book_canvas.cpp"),
                                *(str(imgui / n) for n in ("imgui.cpp", "imgui_widgets.cpp", "imgui_draw.cpp", "imgui_tables.cpp")), "-o", str(exe)],
                               capture_output=True, text=True)
        if build.returncode:
            print((build.stdout + build.stderr)[-4000:])
            return 1
        return subprocess.run([str(exe), str(REPO / "mod_workspace" / "mod_assets" / "prestige"), str(args.out), *map(str, args.data)]).returncode


if __name__ == "__main__":
    sys.exit(main())
