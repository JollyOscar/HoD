#!/usr/bin/env python3
"""Compile and run database_view.cpp: the in-game database (src/database_view.cpp) drawn by the SDK's real Dear ImGui,
headless, from the game files of an install. Draws every page once, walks down a page with the controller, and saves
pictures of the pages asked for. Seconds, no game.

  python mod_workspace/tools/imgui_checks/run_database_view.py --install <folder with game/ and user_data/> --out <folder> topic:start item:3:0
  ... --high 1080 list:item:3:0 chapter:1@2   # next to the list; two pages further on
  ... --imgui <sdk>/thirdparty/imgui
  ... curses:5:0          # the curses page of chapter select: the set of curses, the row
  ... practice:0          # the practice room's options: the row
  ... --audit   # every page without a picture, full numbers, an explanation or a source

The pictures show the game's own tables: never commit them.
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
    ap.add_argument("--install", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--imgui", type=Path)
    ap.add_argument("--high", type=int, default=720, help="height of the pictures (1080: as on a big screen)")
    ap.add_argument("--audit", action="store_true", help="only list what pages lack (its output names the game's items: never commit it)")
    ap.add_argument("pages", nargs="*")
    args = ap.parse_args()
    imgui = args.imgui or find_imgui()
    if not imgui or not (imgui / "imgui.h").exists():
        print("error: no Dear ImGui found; pass --imgui <sdk>/thirdparty/imgui")
        return 2
    if REPO in args.out.resolve().parents:
        print("error: --out must be outside the repo (the pictures show the game's tables)")
        return 2
    args.out.mkdir(parents=True, exist_ok=True)
    cxx = os.environ.get("CXX", "clang++" if os.name == "nt" else "g++")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / ("database_view" + (".exe" if os.name == "nt" else ""))
        build = subprocess.run([cxx, "-std=c++20", "-O1", f"-I{imgui}", f"-I{SRC}", str(HERE / "database_view.cpp"), str(SRC / "database_view.cpp"), str(SRC / "book_canvas.cpp"), str(SRC / "curses_page_view.cpp"),
                                *(str(imgui / n) for n in ("imgui.cpp", "imgui_widgets.cpp", "imgui_draw.cpp", "imgui_tables.cpp")), "-o", str(exe)],
                               capture_output=True, text=True)
        if build.returncode:
            print((build.stdout + build.stderr)[-4000:])
            return 1
        env = dict(os.environ, DB_VIEW_HIGH=str(args.high))
        return subprocess.run([str(exe), str(args.install), str(args.out), *(["--audit"] if args.audit else args.pages)], env=env).returncode


if __name__ == "__main__":
    sys.exit(main())
