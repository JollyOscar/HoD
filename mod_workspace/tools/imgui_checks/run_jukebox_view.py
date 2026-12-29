#!/usr/bin/env python3
"""Compile and run jukebox_view.cpp: the music player and the Jukebox tab (src/jukebox_view.cpp) drawn by the SDK's real
Dear ImGui, headless, in every look. Presses the player's buttons with a mouse and the tab's with a controller, and saves
pictures (.ppm) of all pages. Seconds, no game.

  python mod_workspace/tools/imgui_checks/run_jukebox_view.py --out <folder> --install <folder with game/>
  ... --imgui <sdk>/thirdparty/imgui
  ... --fonts serif.ttf plain.ttf bold.ttf   # instead of Windows' typefaces

Without --install the game's letters and paper are missing: Brass and Parchment then use a Windows typeface and a plain page.
The pictures show the game's paper and letters: never commit them.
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
    ap.add_argument("--install", type=Path)
    ap.add_argument("--imgui", type=Path)
    ap.add_argument("--fonts", nargs=3, default=[])
    args = ap.parse_args()
    imgui = args.imgui or find_imgui()
    if not imgui or not (imgui / "imgui.h").exists():
        print("error: no Dear ImGui found; pass --imgui <sdk>/thirdparty/imgui")
        return 2
    if REPO in args.out.resolve().parents:
        print("error: --out must be outside the repo (the pictures show the game's art)")
        return 2
    args.out.mkdir(parents=True, exist_ok=True)
    cxx = os.environ.get("CXX", "clang++" if os.name == "nt" else "g++")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / ("jukebox_view" + (".exe" if os.name == "nt" else ""))
        build = subprocess.run([cxx, "-std=c++20", "-O1", f"-I{imgui}", f"-I{SRC}", str(HERE / "jukebox_view.cpp"), str(SRC / "jukebox_view.cpp"), str(SRC / "book_canvas.cpp"),
                                *(str(imgui / n) for n in ("imgui.cpp", "imgui_widgets.cpp", "imgui_draw.cpp", "imgui_tables.cpp")), "-o", str(exe)],
                               capture_output=True, text=True)
        if build.returncode:
            print((build.stdout + build.stderr)[-4000:])
            return 1
        return subprocess.run([str(exe), str(args.install or "-"), str(args.out), *args.fonts]).returncode


if __name__ == "__main__":
    sys.exit(main())
