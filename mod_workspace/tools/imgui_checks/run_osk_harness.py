#!/usr/bin/env python3
"""Compile and run osk_harness.cpp: the controller on-screen keyboard (src/osk.cpp) and
src/game_dialog_nav.cpp against the SDK's real Dear ImGui, headless. Seconds, no game.

  python mod_workspace/tools/imgui_checks/run_osk_harness.py                  # SDK next to pkg/src
  python mod_workspace/tools/imgui_checks/run_osk_harness.py --imgui <sdk>/thirdparty/imgui

Not one of the plain offline tests in tools/tests (those need nothing but a compiler);
this one needs the SDK clone that build.py makes, for its thirdparty/imgui.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
SRC = REPO / "mod_workspace" / "recomp_build" / "pkg" / "src" / "src"
PKG = REPO / "mod_workspace" / "recomp_build" / "pkg"


def find_imgui() -> Path | None:
    for sdk in (PKG / "rexglue-sdk", PKG / "sdk"):
        imgui = sdk / "thirdparty" / "imgui"
        if (imgui / "imgui.h").exists():
            return imgui
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--imgui", type=Path, help="the SDK's thirdparty/imgui folder")
    args = ap.parse_args()
    imgui = args.imgui or find_imgui()
    if not imgui or not (imgui / "imgui.h").exists():
        print("error: no Dear ImGui found; pass --imgui <sdk>/thirdparty/imgui")
        return 2
    cxx = os.environ.get("CXX", "clang++" if os.name == "nt" else "g++")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / ("osk_harness" + (".exe" if os.name == "nt" else ""))
        cmd = [cxx, "-std=c++20", "-O1", f"-I{imgui}", f"-I{HERE / 'stubs'}", f"-I{SRC}",
               str(HERE / "osk_harness.cpp"), str(SRC / "osk.cpp"), str(SRC / "game_dialog_nav.cpp"),
               *(str(imgui / n) for n in ("imgui.cpp", "imgui_widgets.cpp", "imgui_draw.cpp", "imgui_tables.cpp")),
               "-o", str(exe)]
        build = subprocess.run(cmd, capture_output=True, text=True)
        if build.returncode:
            print((build.stdout + build.stderr)[-4000:])
            print("FAIL  osk_harness (does not compile)")
            return 1
        res = subprocess.run([str(exe)], capture_output=True, text=True)
        print(res.stdout + res.stderr, end="")
        print(f"{'PASS' if res.returncode == 0 else 'FAIL'}  osk_harness")
        return res.returncode


if __name__ == "__main__":
    sys.exit(main())
