#!/usr/bin/env python3
"""Every offline test in the repo, the way GitHub runs them on each pull request. No game, no PC needed.

  python mod_workspace/tools/ci_offline.py

1. Every Python file in the repo compiles (a syntax error fails here, not on a friend's PC).
2. Every tools/tests/*test*.py runs and exits 0.
3. Every tools/tests/*test*.cpp compiles with the same flags as `test_plan.py --run-offline`, runs and exits 0.
   A test listed in NEEDS_GAME_FILES is compiled only: it reads files from the game, which CI never has.
New tests are picked up by their name; nothing to add here unless a new one needs game files.
test_plan.py says which of these a change needs; this runs all of them, because on GitHub they cost seconds.
"""
from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC = REPO / "mod_workspace/recomp_build/pkg/src/src"
TESTS = REPO / "mod_workspace/tools/tests"
NEEDS_GAME_FILES = {
    "skin_fx_test.cpp": "hashes the game's own .csr sheets",
}


TIMEOUT_S = 300  # per test; a hung test fails instead of stalling the whole run


def tail(res: subprocess.CompletedProcess) -> str:
    return ((res.stdout or "") + (res.stderr or ""))[-3000:]


def run(cmd: list[str]) -> subprocess.CompletedProcess:
    """Runs one test from the repo root; a test that hangs past TIMEOUT_S counts as a failure."""
    try:
        return subprocess.run(cmd, capture_output=True, text=True, cwd=REPO, timeout=TIMEOUT_S)
    except subprocess.TimeoutExpired as e:
        out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        return subprocess.CompletedProcess(cmd, 1, out, f"timed out after {TIMEOUT_S} s")


def main() -> int:
    failed: list[str] = []

    tracked = subprocess.run(["git", "-C", str(REPO), "ls-files", "-z", "*.py"],
                             capture_output=True, text=True, check=True).stdout.split("\0")
    tracked = [rel for rel in tracked if rel]
    bad = []
    for rel in tracked:
        try:
            compile((REPO / rel).read_bytes(), rel, "exec")
        except (SyntaxError, ValueError) as e:
            bad.append(f"{rel}: {e}")
    print(f"{'FAIL' if bad else 'PASS'}  {len(tracked)} Python files compile")
    for line in bad:
        print(f"      {line}")
    failed += bad

    for test in sorted(TESTS.glob("*test*.py")):
        res = run([sys.executable, str(test)])
        print(f"{'PASS' if res.returncode == 0 else 'FAIL'}  {test.name}")
        if res.returncode:
            failed.append(test.name)
            print(tail(res))

    cxx = os.environ.get("CXX", "clang++" if os.name == "nt" else "g++")
    with tempfile.TemporaryDirectory() as tmp:
        for test in sorted(TESTS.glob("*test*.cpp")):
            exe = Path(tmp) / (test.stem + (".exe" if os.name == "nt" else ""))
            build = subprocess.run([cxx, "-std=c++20", "-O1", "-I", str(SRC), str(test), "-o", str(exe),
                                    *([] if os.name == "nt" else ["-lpthread", "-ldl", "-lm"])],
                                   capture_output=True, text=True)
            if build.returncode:
                print(f"FAIL  {test.name} (does not compile)")
                failed.append(test.name)
                print(tail(build))
                continue
            if test.name in NEEDS_GAME_FILES:
                print(f"PASS  {test.name} (compiles; not run: {NEEDS_GAME_FILES[test.name]})")
                continue
            res = run([str(exe)])
            print(f"{'PASS' if res.returncode == 0 else 'FAIL'}  {test.name}")
            if res.returncode:
                failed.append(test.name)
                print(tail(res))

    print(f"\n{len(failed)} failed" + (f": {', '.join(failed)}" if failed else ", all offline tests passed"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
