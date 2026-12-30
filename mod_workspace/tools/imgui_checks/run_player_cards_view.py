#!/usr/bin/env python3
"""Compile and run player_cards_view.cpp: the Player Cards tab (src/player_cards_view.cpp) drawn by the SDK's real Dear ImGui,
headless, in four window sizes, every card clicked, and one picked with the controller. Seconds, no game.

  python mod_workspace/tools/imgui_checks/run_player_cards_view.py --out <folder outside the repo>
  ... --install <folder with game/>     # the sample cards in the game's own letters and paper
  ... --lobby <screenshot.png>          # a 16:9 screenshot of the lobby without the mod's cards: finds the player's card in it as the
                                        # game does and draws all 30 styles over it (needs Pillow)
  ... --imgui <sdk>/thirdparty/imgui

With --install or --lobby the pictures show the game's own art: never commit them.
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
    ap.add_argument("--lobby", type=Path)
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
        exe = Path(tmp) / ("player_cards_view" + (".exe" if os.name == "nt" else ""))
        build = subprocess.run([cxx, "-std=c++20", "-O2", f"-I{imgui}", f"-I{SRC}", str(HERE / "player_cards_view.cpp"),
                                str(SRC / "player_cards_view.cpp"), str(SRC / "book_canvas.cpp"),
                                *(str(imgui / n) for n in ("imgui.cpp", "imgui_widgets.cpp", "imgui_draw.cpp", "imgui_tables.cpp")), "-o", str(exe)],
                               capture_output=True, text=True)
        if build.returncode:
            print((build.stdout + build.stderr)[-4000:])
            return 1
        cmd = [str(exe), str(REPO / "mod_workspace" / "mod_assets" / "player_cards"), str(args.out)]
        if args.install:
            cmd += ["--install", str(args.install)]
        if args.lobby:
            from PIL import Image
            ppm = Path(tmp) / "lobby.ppm"
            Image.open(args.lobby).convert("RGB").save(ppm)
            cmd += ["--lobby", str(ppm)]
        return subprocess.run(cmd).returncode


if __name__ == "__main__":
    sys.exit(main())
