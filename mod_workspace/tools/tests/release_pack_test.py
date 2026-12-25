#!/usr/bin/env python3
"""Offline test of what a release ships and how friends' installs are matched: build_mod.py's
file list, manifest and Sync Hash, its stable-install guard, and hod_paths.py. Runs on a made-up
install in a temp folder: no game files, nothing outside the temp folder is read or written.
    python mod_workspace/tools/tests/release_pack_test.py"""
import contextlib
import hashlib
import io
import os
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace"))
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
os.environ.pop("HOD_TARGET", None)
import build_mod as B  # noqa: E402
import hod_paths as H  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    print(f"{'PASS' if ok else 'FAIL'}  {what}")
    if not ok:
        fails += 1


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


# ================================================================ hod_paths

check(H.install_root("stable") == H.MOD_ROOT and H.install_root("sandbox") == H.MOD_ROOT / "sandbox",
      "stable = the mod root, sandbox = sandbox/")
check(H.game_base("sandbox") == H.MOD_ROOT / "sandbox" / "game" / "assets" / "data", "sandbox game data path")
check(H.user_dlc("sandbox").as_posix().endswith("sandbox/user_data/0000000000000000/58410A7A/00000002"), "sandbox DLC path")
check(not str(H.game_dir("sandbox")).startswith(str(H.game_dir("stable")) + os.sep), "sandbox paths never fall inside stable's game/")
saved = os.environ.get("HOD_TARGET")
try:
    os.environ["HOD_TARGET"] = " Sandbox "
    check(H.current_target() == "sandbox", "HOD_TARGET is read without case or spaces")
    os.environ["HOD_TARGET"] = "vanilla"
    try:
        H.current_target()
        check(False, "an unknown HOD_TARGET is refused")
    except SystemExit:
        check(True, "an unknown HOD_TARGET is refused")
    try:
        H.set_target("E:/Games/HoD")
        check(False, "set_target refuses anything but stable / sandbox")
    except SystemExit:
        check(True, "set_target refuses anything but stable / sandbox")
finally:
    if saved is None:
        os.environ.pop("HOD_TARGET", None)
    else:
        os.environ["HOD_TARGET"] = saved

# ================================================================ build_mod.py guards (exit before touching anything)

class GotPastGuards(Exception):
    """build_mod.main() reached bind_target(): with a broken guard it would now write a real install."""


def run_build(*args: str) -> tuple[int, str]:
    """build_mod.main() with these arguments, in this process. bind_target() is swapped for a stop, so a
    guard that stops working fails this test instead of building into the stable install on the PC it runs on."""
    out = io.StringIO()
    keep_argv, keep_bind = sys.argv, B.bind_target

    def stop(name: str) -> None:
        raise GotPastGuards(name)

    sys.argv, B.bind_target = ["build_mod.py", *args], stop
    try:
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            B.main()
        return 0, out.getvalue()
    except SystemExit as e:
        return (e.code if isinstance(e.code, int) else 1), out.getvalue() + ("" if isinstance(e.code, int) or e.code is None else str(e.code))
    except GotPastGuards as e:
        return 99, out.getvalue() + f"got past the guards (target {e})"
    finally:
        sys.argv, B.bind_target = keep_argv, keep_bind


code, text = run_build("--target", "stable", "--build")
check(code != 0 and "Refusing to write the stable install" in text,
      "build_mod.py refuses stable without --allow-stable")
code, text = run_build("--package")
check(code != 0 and "only packages the stable install" in text, "build_mod.py --package refuses the sandbox")
code, text = run_build()
check(code == 0 and "usage" in text.lower(), "build_mod.py with no action only prints help")
code, text = run_build("--target", "stable", "--allow-stable", "--build")
check(code == 99, "the stop in this test works: with --allow-stable main() goes on to bind_target")

# ================================================================ file list, manifest, Sync Hash

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    van_base, van_dlc = root / "vanilla_backup" / "base_data", root / "vanilla_backup" / "dlc_data"
    game_dir = root / "sandbox" / "game"
    game_base, user_dlc = game_dir / "assets" / "data", root / "sandbox" / "user_data" / "dlc"

    def put(path: Path, data: bytes) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    # vanilla copy
    put(van_base / "stage" / "stage00_00_set.dat", b"normal")
    put(van_base / "stage" / "stage00_00_set_hard.dat", b"hard")
    put(van_base / "player" / "weaponset.dat", b"retired")  # in RETIRED_MOD_FILES
    put(van_base / "enemy" / "EnemyParam.dat", b"enemies")
    put(van_dlc / "pkgA" / "stage00_20_set_hard.dat", b"dlc hard")
    put(van_dlc / "pkgA" / "data" / "item" / "x.dat", b"dlc item")
    # the built install
    put(game_base / "stage" / "stage00_00_set.dat", b"normal")  # unchanged: not shipped
    put(game_base / "stage" / "stage00_00_set_hard.dat", b"hard")  # unchanged: not shipped
    put(game_base / "stage" / "stage00_00_set_hardplus.dat", b"hard+")  # new tier: shipped
    put(game_base / "stage" / "stage00_00_set_legend.dat", b"legend")
    put(game_base / "player" / "weaponset.dat", b"retired")  # same as vanilla but retired: shipped
    put(game_base / "enemy" / "EnemyParam.dat", b"enemies v2")  # changed: shipped
    put(game_base / "hrmod" / "rando_classes.tsv", b"V\t1\t0\n")  # mod asset: shipped
    put(game_base / "scratch" / "notes.txt", b"not vanilla, not ours")  # stray file: not shipped
    put(user_dlc / "pkgA" / "stage00_20_set_hard.dat", b"dlc hard")
    put(user_dlc / "pkgA" / "stage00_20_set_legend.dat", b"dlc legend")
    put(user_dlc / "pkgA" / "data" / "item" / "x.dat", b"dlc item v2")
    put(game_dir / "harmonyrecomp.exe", b"MZ exe")

    keep = {k: getattr(B, k) for k in ("VANILLA_BASE", "VANILLA_DLC", "GAME_DIR", "GAME_BASE", "USER_DLC")}
    B.VANILLA_BASE, B.VANILLA_DLC, B.GAME_DIR, B.GAME_BASE, B.USER_DLC = van_base, van_dlc, game_dir, game_base, user_dlc
    try:
        files = B.collect_pack_files(True)
        arcs = {arc: h for _, arc, h in files}
        want = {"base_data/stage/stage00_00_set_hardplus.dat", "base_data/stage/stage00_00_set_legend.dat",
                "base_data/player/weaponset.dat", "base_data/enemy/EnemyParam.dat", "base_data/hrmod/rando_classes.tsv",
                "dlc_data/pkgA/stage00_20_set_legend.dat", "dlc_data/pkgA/data/item/x.dat", B.EXE_ARC}
        check(set(arcs) == want, f"shipped: changed files, new tiers, mod assets, retired tables, the exe ({sorted(set(arcs) ^ want)})")
        check(arcs["base_data/enemy/EnemyParam.dat"] == sha(b"enemies v2"), "file hashes are SHA-256 of the built file")
        check(B.EXE_ARC not in {a for _, a, _ in B.collect_pack_files(False)}, "a data-only pack leaves the exe out")

        cfg = {"mod_version": "9.9.9", "changelog": ["NEW: a", "  ", "FIX: b  "]}
        m = B.make_manifest(files, {}, cfg)
        check(m["files"] == dict(sorted(arcs.items())) and m["file_count"] == len(arcs), "manifest lists every shipped file")
        check(m["includes_exe"] and m["exe_sha256"] == sha(b"MZ exe"), "manifest records the exe")
        check(m["patch_notes"] == ["NEW: a", "FIX: b"], "blank changelog lines dropped, others trimmed")
        check(m["mod_version"] == "9.9.9" and m["pack_hash_short"] == m["pack_hash"][:12].upper(), "version and short hash")
        expect = hashlib.sha256("".join(f"{a}:{h}\n" for a, h in sorted(arcs.items())).encode()).hexdigest()
        check(m["pack_hash"] == expect, "Sync Hash = SHA-256 over 'archive:sha256' lines in name order")
        check(B.make_manifest(list(reversed(files)), {}, cfg)["pack_hash"] == m["pack_hash"], "Sync Hash does not depend on file order")
        check(B.make_manifest(files, {"mod_version": "1.0"}, {"changelog": ["other"]})["pack_hash"] == m["pack_hash"],
              "Sync Hash does not depend on version text or notes")
        no_exe = B.make_manifest([f for f in files if f[1] != B.EXE_ARC], {}, cfg)
        check(no_exe["data_hash_short"] == m["data_hash_short"] and no_exe["pack_hash"] != m["pack_hash"]
              and not no_exe["includes_exe"], "data hash ignores the exe, Sync Hash does not")
        changed = [(p, a, h if a != "base_data/enemy/EnemyParam.dat" else sha(b"x")) for p, a, h in files]
        check(B.make_manifest(changed, {}, cfg)["pack_hash"] != m["pack_hash"], "one changed file changes the Sync Hash")
        check(m["vanilla_files"] == {"base_data/stage/stage00_00_set.dat": sha(b"normal"),
                                     "base_data/stage/stage00_00_set_hard.dat": sha(b"hard"),
                                     "dlc_data/pkgA/stage00_20_set_hard.dat": sha(b"dlc hard")},
              "vanilla_files: every vanilla table the pack doesn't ship, with its vanilla hash")
        check(not set(m["vanilla_files"]) & set(m["files"]), "no file is both shipped and restored to vanilla")
        check(list(m["vanilla_files"]) == sorted(m["vanilla_files"]), "vanilla_files sorted (stable manifest text)")
    finally:
        for k, v in keep.items():
            setattr(B, k, v)

print(f"\n{fails} failed" if fails else "\nall release pack checks passed")
sys.exit(1 if fails else 0)
