#!/usr/bin/env python3
"""Type-check the mod's C++ without the game or the Windows toolchain: clang -fsyntax-only on every file in
src/ against the real SDK (the commit in sdk-pin.txt, with build.py's SDK_PATCHES applied). For a cloud session
or any PC without the build zip. Minutes, no game files.

  python mod_workspace/tools/cloud_typecheck.py                 # every .cpp in src/ and src/netplay/
  python mod_workspace/tools/cloud_typecheck.py sorin_moves.cpp sorin_skills.cpp
  python mod_workspace/tools/cloud_typecheck.py --sdk <folder>  # an SDK clone to use (default: pkg/rexglue-sdk,
                                                                # else one cloned into the temp folder once)

What it proves: every name, type and call in the mod's own code fits the SDK and the other mod files.
What it does not: the game-generated header (generated/default/harmonyrecomp_init.h) is replaced by a stand-in
that declares every sub_XXXXXXXX the mod names, so a wrong function address or a hook the codegen doesn't make
still only shows in the real build; nothing is linked. Off Windows, <windows.h> is a stand-in too (WINDOWS_H below):
a file that calls a Win32 function it lacks fails with an undeclared name, so add that one there. The real
build (build_exe.ps1) stays the check before any release.
Needs clang++ (or --cxx) and git; the first run clones the SDK and six of its submodules (fmt, spdlog, imgui,
tomlplusplus, simde, xxHash).
"""
from __future__ import annotations

import argparse
import concurrent.futures
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
PKG = REPO / "mod_workspace/recomp_build/pkg"
SRC = PKG / "src/src"
SUBMODULES = ("fmt", "spdlog", "imgui", "tomlplusplus", "simde", "xxHash")
INCLUDES = ("include", "thirdparty/imgui", "thirdparty/tomlplusplus/include", "thirdparty/fmt/include",
            "thirdparty/spdlog/include", "thirdparty/simde", "thirdparty/xxHash")
# The generated header defines these; the stand-in only has to make them compile.
STAND_IN = """// Stand-in for generated/default/harmonyrecomp_init.h (made by tools/cloud_typecheck.py): for a type check only.
#pragma once
#include <rex/hook.h>
#include <rex/image_info.h>
#include <rex/ppc.h>
#define REX_CALL_INDIRECT_FUNC(target) ((void)(target))
#define REX_FUNC_PROLOGUE() ((void)0)
#define REX_LOAD_U8(x) (*(volatile uint8_t*)(base + (x)))
#define REX_LOAD_U16(x) __builtin_bswap16(*(volatile uint16_t*)(base + (x)))
#define REX_LOAD_U32(x) __builtin_bswap32(*(volatile uint32_t*)(base + (x)))
#define REX_LOAD_U64(x) __builtin_bswap64(*(volatile uint64_t*)(base + (x)))
#define REX_STORE_U8(x, v) (*(volatile uint8_t*)(base + (x)) = (v))
#define REX_STORE_U16(x, v) (*(volatile uint16_t*)(base + (x)) = __builtin_bswap16(v))
#define REX_STORE_U32(x, v) (*(volatile uint32_t*)(base + (x)) = __builtin_bswap32(v))
#define REX_STORE_U64(x, v) (*(volatile uint64_t*)(base + (x)) = __builtin_bswap64(v))
extern const rex::PPCImageInfo PPCImageConfig;
"""
# Windows CRT names the mod uses, for clang on Linux or macOS.
SHIM = """#pragma once
#ifndef _WIN32
#include <ctime>
inline int localtime_s(std::tm* out, const std::time_t* t) { return localtime_r(t, out) ? 0 : 1; }
#endif
"""
# Off Windows: the few Win32 names the mod calls, so the files that include <windows.h> are checked too. On Windows
# the real header is used and this one is not written.
WINDOWS_H = """// Stand-in for <windows.h> (made by tools/cloud_typecheck.py): only the names the mod uses, for a type check only.
#pragma once
#include <cstddef>
#include <cstdint>
typedef int BOOL;
typedef unsigned long DWORD;
typedef std::size_t SIZE_T;
typedef void* HANDLE;
typedef const void* LPCVOID;
typedef void* LPVOID;
#define WINAPI
extern "C" HANDLE WINAPI GetCurrentProcess();
extern "C" BOOL WINAPI ReadProcessMemory(HANDLE process, LPCVOID address, LPVOID buffer, SIZE_T size, SIZE_T* read);
"""


def read_pin() -> tuple[str, str]:
    pin = dict(line.split("=", 1) for line in (PKG / "src/sdk-pin.txt").read_text().split() if "=" in line)
    return pin["url"], pin["commit"]


def git(*args: str, cwd: Path) -> None:
    subprocess.run(["git", *args], cwd=cwd, check=True, stdout=subprocess.DEVNULL)


def prepare_sdk(sdk: Path) -> None:
    """Clone the pinned SDK with the submodules a type check needs, then apply build.py's SDK patches (idempotent)."""
    if not (sdk / "include/rex/hook.h").exists():
        url, commit = read_pin()
        print(f"cloning the SDK {commit[:12]} into {sdk} (once)")
        sdk.mkdir(parents=True, exist_ok=True)
        git("init", "-q", cwd=sdk)
        git("remote", "add", "origin", url, cwd=sdk)
        git("fetch", "-q", "--depth", "1", "origin", commit, cwd=sdk)
        git("checkout", "-q", "FETCH_HEAD", cwd=sdk)
    missing = [m for m in SUBMODULES if not (sdk / "thirdparty" / m).is_dir() or not any((sdk / "thirdparty" / m).iterdir())]
    if missing:
        git("submodule", "update", "--init", "--depth", "1", *[f"thirdparty/{m}" for m in missing], cwd=sdk)
    spec = importlib.util.spec_from_file_location("hod_build", PKG / "src/scripts/build.py")
    build = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(build)
    build.SDK_DIR = sdk
    build.apply_sdk_patches()


def stand_in(folder: Path) -> Path:
    """generated/default/harmonyrecomp_init.h declaring every sub_XXXXXXXX (and its __imp__) and every register
    save/restore helper (__savegprlr_N and the like) the mod names."""
    names: set[str] = set()
    helpers: set[str] = set()
    for f in [*SRC.rglob("*.cpp"), *SRC.rglob("*.h"), *(PKG / "src").glob("*.toml")]:
        text = f.read_text(encoding="utf-8", errors="ignore")
        names |= set(re.findall(r"sub_[0-9A-F]{8}\b", text))
        helpers |= set(re.findall(r"\b__(?:save|rest)[a-z]+_\d+\b", text))  # register save/restore helpers
    header = folder / "generated/default/harmonyrecomp_init.h"
    header.parent.mkdir(parents=True, exist_ok=True)
    header.write_text(STAND_IN + "".join(f"REX_EXTERN({n});\nREX_EXTERN(__imp__{n});\n" for n in sorted(names))
                      + "".join(f"REX_EXTERN({h});\n" for h in sorted(helpers)))
    (folder / "typecheck_shim.h").write_text(SHIM)
    if sys.platform != "win32":
        (folder / "windows.h").write_text(WINDOWS_H)
    return folder


def check(cxx: str, sdk: Path, stub: Path, path: Path) -> tuple[Path, str]:
    cmd = [cxx, "-std=c++23", "-fsyntax-only", "-w", "-ferror-limit=20", "-DREX_FUNC_TABLE_BASE=0x8C000000ull",
           '-DHARMONYRECOMP_VERSION="typecheck"', "-include", str(stub / "typecheck_shim.h"), f"-I{stub}", f"-I{SRC}",
           f"-I{PKG / 'src'}", f"-I{PKG / 'src/third_party'}", *[f"-I{sdk / i}" for i in INCLUDES], str(path)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    errors = [line for line in r.stderr.splitlines() if " error: " in line or "fatal error:" in line]
    return path, "\n".join(errors)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="*", help="files in src/ (default: every .cpp there and in netplay/)")
    ap.add_argument("--sdk", type=Path, help="SDK clone to use")
    ap.add_argument("--cxx", default=os.environ.get("CXX_TYPECHECK", "clang++"))
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    args = ap.parse_args()
    if not shutil.which(args.cxx):
        print(f"error: {args.cxx} not found (pass --cxx)")
        return 2
    sdk = args.sdk or (PKG / "rexglue-sdk" if (PKG / "rexglue-sdk/include").exists()
                       else Path(tempfile.gettempdir()) / "hod_typecheck_sdk")
    prepare_sdk(sdk)
    files = [SRC / f for f in args.files] if args.files else sorted([*SRC.glob("*.cpp"), *SRC.glob("netplay/*.cpp")])
    failed = 0
    with tempfile.TemporaryDirectory() as tmp, concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        stub = stand_in(Path(tmp))
        for path, errors in pool.map(lambda f: check(args.cxx, sdk, stub, f), files):
            rel = path.relative_to(SRC).as_posix()
            if errors:
                failed += 1
                print(f"FAIL  {rel}\n" + "\n".join("      " + e.replace(str(SRC) + os.sep, "") for e in errors.splitlines()))
            else:
                print(f"ok    {rel}")
    print(f"\n{failed} of {len(files)} failed" if failed else f"\nall {len(files)} files type-check")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
