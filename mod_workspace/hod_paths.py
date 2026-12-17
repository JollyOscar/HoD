"""Install-target paths for the HoD Expansion Mod tools.

Two installs live under the mod root:

  stable   E:\\Games\\HoD_Modded\\game + user_data      what you play with friends; only
                                                     changed by publishing a release or
                                                     restoring a restore point
  sandbox  E:\\Games\\HoD_Modded\\sandbox\\game + user_data   where every test build goes

Tools pick the target from the HOD_TARGET environment variable ("stable" or "sandbox").
build_mod.py and verify_mod.py also take --target, which sets it.
"""

from __future__ import annotations

import os
from pathlib import Path

MOD_ROOT = Path(__file__).resolve().parent.parent
TARGETS = ("stable", "sandbox")
DLC_REL = Path("0000000000000000") / "58410A7A" / "00000002"


def current_target() -> str:
    name = os.environ.get("HOD_TARGET", "stable").strip().lower() or "stable"
    if name not in TARGETS:
        raise SystemExit(f"[ERROR] HOD_TARGET must be one of {TARGETS}, got {name!r}")
    return name


def set_target(name: str) -> None:
    if name not in TARGETS:
        raise SystemExit(f"[ERROR] target must be one of {TARGETS}, got {name!r}")
    os.environ["HOD_TARGET"] = name


def install_root(target: str | None = None) -> Path:
    target = target or current_target()
    return MOD_ROOT if target == "stable" else MOD_ROOT / "sandbox"


def game_dir(target: str | None = None) -> Path:
    return install_root(target) / "game"


def game_base(target: str | None = None) -> Path:
    return game_dir(target) / "assets" / "data"


def user_root(target: str | None = None) -> Path:
    return install_root(target) / "user_data"


def user_dlc(target: str | None = None) -> Path:
    return user_root(target) / DLC_REL


def require_install(target: str | None = None) -> None:
    target = target or current_target()
    if not (game_dir(target) / "harmonyrecomp.exe").exists():
        hint = "Run:  powershell -File sandbox.ps1 -Action create" if target == "sandbox" else ""
        raise SystemExit(f"[ERROR] No {target} install at {install_root(target)}. {hint}")
