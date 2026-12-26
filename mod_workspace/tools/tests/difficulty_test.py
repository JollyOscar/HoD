#!/usr/bin/env python3
"""Offline test of patchers/difficulty.py (Hard / Hard+ / Legend multipliers and Legend's enemy
promotions) on made-up stage files. No game files:  python mod_workspace/tools/tests/difficulty_test.py"""
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "mod_workspace"))
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import patchers.difficulty as DF  # noqa: E402
from patchers.drops import STAGE_CHAPTER  # noqa: E402
from patchers.ssd_editor import SsdFile  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    print(f"{'PASS' if ok else 'FAIL'}  {what}")
    if not ok:
        fails += 1


def stage(mults, codenames) -> SsdFile:
    sec0 = struct.pack(">6f", *mults)
    sec2 = b"".join(struct.pack(">IHH", 0, i, 0) + n.encode() + b"\x00" * (24 - len(n)) for i, n in enumerate(codenames))
    off1 = 0x40 + len(sec0)
    head = b"SSD*" + struct.pack(">5I", 0x40, off1, off1, off1 + len(sec2), 0) + struct.pack(">3H", 0, 0, len(codenames))
    raw = head + bytes(0x40 - len(head)) + sec0 + sec2
    return SsdFile.from_bytes(raw + bytes((-len(raw)) % 16))


HARD = [1.5, 1.25, 1.0, 1.5, 1.25, 1.0]
CH = {ch: stem for stem, (ch, hard) in STAGE_CHAPTER.items() if hard for ch in [ch]}

# ---- the presets themselves
p = DF.DIFFICULTY_PRESETS
check(all(len(v["early_mults"]) == 6 and len(v["late_mults"]) == 6 for v in p.values()), "six factors per preset and half")
check(p["vanilla_hard"]["early_mults"] == [1.0] * 6 == p["vanilla_hard"]["late_mults"], "Hard keeps vanilla factors")
sq = all(abs(l - h * h) < 1e-9 for half in ("early_mults", "late_mults")
         for h, l in zip(p["hard_plus"][half], p["legend"][half]))
check(sq, "Legend is Hard+ squared (the documented ladder)")
check(not p["hard_plus"]["elite_remixes"] and p["legend"]["elite_remixes"], "only Legend promotes enemies")

# ---- multipliers
for preset in ("vanilla_hard", "hard_plus", "legend"):
    for ch in (1, 5, 6, 11):
        ssd = stage(HARD, ["ya_skl"])
        res = DF.patch_stage_difficulty(ssd, CH[ch], preset, {})
        half = "early_mults" if ch <= 5 else "late_mults"
        want = [round(m * f, 4) for m, f in zip(HARD, p[preset][half])]
        want[2], want[5] = min(want[2], 2.6), min(want[5], 2.8)
        if [round(x, 4) for x in SsdFile.from_bytes(ssd.to_bytes()).multipliers] != want:
            check(False, f"{preset} Ch{ch} multipliers")
            break
    else:
        check(True, f"{preset}: Hard x factors, DEF capped (Ch1-5 early half, Ch6-11 late half)")

ssd = stage(HARD, [])
before = ssd.to_bytes()
DF.patch_stage_difficulty(ssd, CH[3], "vanilla_hard", {})
check(ssd.to_bytes() == before, "Hard (tier 0) leaves ordinary multipliers byte for byte as they were")
ssd = stage([1.0, 1.0, 2.5, 1.0, 1.0, 2.5], [])
DF.patch_stage_difficulty(ssd, CH[2], "legend", {})
check([round(m, 2) for m in ssd.multipliers][2::3] == [2.6, 2.8], "Mob DEF capped at 2.6, Boss DEF at 2.8")
res = DF.patch_stage_difficulty(stage(HARD, []), "stage00_00_set", "legend", {})
check(res.get("reason") == "normal_mode_untouched", "Normal stage files are never scaled")
check(DF.patch_stage_difficulty(stage(HARD, []), "stage00_99_set_hard", "legend", {}) == {"skipped": True}, "unknown stage skipped")
try:
    DF.patch_stage_difficulty(stage(HARD, []), CH[1], "nightmare", {})
    check(False, "an unknown preset is refused")
except ValueError:
    check(True, "an unknown preset is refused")
ssd = stage(HARD, [])
DF.patch_stage_difficulty(ssd, CH[1], "hard_plus", {"difficulty_presets": {"hard_plus": {"early_mults": [3.0] + [1.0] * 5}}})
check(round(ssd.multipliers[0], 3) == 4.5 and round(ssd.multipliers[1], 3) == 1.25, "mod_config difficulty_presets overrides a preset")

# ---- Legend promotions
rules_ok = []
for ch, rules in DF.LEGEND_PROMOTIONS.items():
    for src, dst, stride in rules:
        if not (src != dst and stride >= 2 and 0 < len(dst) < 24):
            rules_ok.append((ch, src, dst, stride))
check(not rules_ok and set(DF.LEGEND_PROMOTIONS) == set(range(1, 12)), f"a rule for every chapter, stride 2+, names fit ({rules_ok})")

names = ["ya_skl"] * 7 + ["nirus"] * 3 + ["boosk"] * 2 + ["minoHD", "troop", "axe_am", "Gergoth"]
ssd = stage(HARD, names)
res = DF.patch_stage_difficulty(ssd, CH[1], "legend", {})
got = [e.codename for e in SsdFile.from_bytes(ssd.to_bytes()).enemies]
# Skeletons: every 2nd -> minoHD, else every 3rd -> troop: #2 mino, #3 troop, #4 mino, #6 mino, #5 #7 #1 stay.
check(got[:7] == ["ya_skl", "minoHD", "troop", "minoHD", "ya_skl", "minoHD", "ya_skl"], f"skeleton strides ({got[:7]})")
check(got[7:10] == ["nirus", "nirus", "axe_am"] and got[10:12] == ["boosk", "minoHD"], "every 3rd Fleaman, every 2nd Spittle Bone")
check(got[12:] == ["minoHD", "troop", "axe_am", "Gergoth"], "targets and the boss untouched")
check(res["enemies_promoted"] == 6, f"promotion count ({res['enemies_promoted']})")
ssd = stage(HARD, names)
DF.patch_stage_difficulty(ssd, CH[1], "hard_plus", {})
check([e.codename for e in ssd.enemies] == names, "Hard+ promotes nobody")
try:
    DF.patch_stage_difficulty(stage(HARD, ["ya_skl", "ya_skl"]), CH[1], "legend", {})
    check(False, "a promotion to an enemy the stage doesn't have stops the build")
except AssertionError:
    check(True, "a promotion to an enemy the stage doesn't have stops the build")

print(f"\n{fails} failed" if fails else "\nall difficulty checks passed")
sys.exit(1 if fails else 0)
