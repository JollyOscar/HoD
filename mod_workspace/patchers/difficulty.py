#!/usr/bin/env python3
"""
Difficulty Preset Patcher ("vanilla_hard", "hard_plus", "legend") for HarmonyRecomp.

- Leaves Normal mode (*_set.dat) stats and placements 100% vanilla.
- Scales the 6 big-endian floats in *_set_hard.dat Section 0 (verified directly from TU2 sub_82240538):
    [0] Mob HP mult,  [1] Mob ATK mult,  [2] Mob DEF mult,
    [3] Boss HP mult, [4] Boss ATK mult, [5] Boss DEF mult
- In "legend" preset, also applies crash-safe, stage-native Section 2 enemy promotions
  (ground-to-ground and air-to-air ONLY, never touching scripted bosses/minibosses/hazards).
- Optionally updates the in-game "Hard" UI label in textres_en.txrc to "Hard+" or "Legend"
  for instant visual verification in Stage Select.
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import Dict, List, Tuple

TOOLS_DIR = Path(__file__).resolve().parents[1] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from txrc_tool import TxrcFile
from .drops import STAGE_CHAPTER
from .ssd_editor import SsdFile


# Verified SSD* Section 0 float layout (TU2 default.xex sub_82240538):
#   [0] Mob HP, [1] Mob ATK, [2] Mob DEF, [3] Boss HP, [4] Boss ATK, [5] Boss DEF
DIFFICULTY_PRESETS: Dict[str, dict] = {
    "vanilla_hard": {
        "ui_label": "Hard",
        "early_mults": [1.0, 1.0, 1.0, 1.0, 1.0, 1.0],
        "late_mults": [1.0, 1.0, 1.0, 1.0, 1.0, 1.0],
        "elite_remixes": False,
    },
    "hard_plus": {
        "ui_label": "Hard+",
        # Chapters 1-5: 1.8x Mob HP, 1.35x Mob ATK, 1.25x Mob DEF, 1.9x Boss HP, 1.35x Boss ATK, 1.2x Boss DEF
        "early_mults": [1.80, 1.35, 1.25, 1.90, 1.35, 1.20],
        # Chapters 6-11: 1.6x Mob HP, 1.30x Mob ATK, 1.20x Mob DEF, 1.7x Boss HP, 1.30x Boss ATK, 1.15x Boss DEF
        "late_mults": [1.60, 1.30, 1.20, 1.70, 1.30, 1.15],
        "elite_remixes": False,
    },
    "legend": {
        "ui_label": "Legend",
        # Chapters 1-5: 3.2x Mob HP, 1.85x Mob ATK, 1.50x Mob DEF, 3.4x Boss HP, 1.80x Boss ATK, 1.35x Boss DEF
        "early_mults": [3.20, 1.85, 1.50, 3.40, 1.80, 1.35],
        # Chapters 6-11: 2.65x Mob HP, 1.70x Mob ATK, 1.30x Mob DEF, 2.85x Boss HP, 1.70x Boss ATK, 1.30x Boss DEF
        "late_mults": [2.65, 1.70, 1.30, 2.85, 1.70, 1.30],
        "elite_remixes": True,
    },
}


# Stage-native Legend enemy promotion rules per chapter:
#   chapter -> list of (source_codename, target_codename, stride)
# Every `stride`-th occurrence of `source_codename` is promoted to `target_codename`.
# STRICT INVARIANTS:
#   1. `target_codename` is ALWAYS already present in that exact chapter's Hard file (zero missing DLL/sprite risk).
#   2. Ground mobs only promote to ground elites; flying mobs only promote to flying/floating elites.
#   3. Scripted bosses, gate minibosses (Ch10/Ch11), and stationary hazards are NEVER touched.
LEGEND_PROMOTIONS: Dict[int, List[Tuple[str, str, int]]] = {
    # Ch1 (Gergoth): Skeleton -> Minotaur/Gurkha, Fleaman -> Axe Knight
    1: [
        ("ya_skl", "minoHD", 2),
        ("ya_skl", "troop", 3),
        ("nirus", "axe_am", 3),
        ("boosk", "minoHD", 2),
    ],
    # Ch2 (Puppet Master): Une/Skeleton -> Glasya Labolas / Disc Armor, Matango -> Sea Demon / Gurkha
    2: [
        ("ya_skl", "grasha", 2),
        ("sf_une", "disk00", 2),
        ("matan0", "troop", 3),
        ("imp", "sedm", 2),
    ],
    # Ch3 (Menace): Skeleton -> Minotaur / Glasya Labolas, Imp -> Flame Demon
    3: [
        ("ya_skl", "minoHD", 2),
        ("nirus", "grasha", 3),
        ("imp", "frdm", 2),
    ],
    # Ch4 (Brauner): Skeleton -> The Creature / Dullahan, Bat -> Flame Demon
    4: [
        ("ya_skl", "frank", 2),
        ("nirus", "dula00", 2),
        ("armc02", "frdm", 2),
        ("imp", "frdm", 2),
    ],
    # Ch5 (Death): Harpy/Imp -> Sea Demon / Malachi, Skeleton Gunman/Axe -> Nova Skeleton / Disc Armor
    5: [
        ("harpy", "sedm", 3),
        ("imp", "evil", 2),
        ("axe_am", "YA_SK7", 2),
        ("boosk", "disk00", 2),
    ],
    # Ch6 (Dracula): Imp/Specter -> Malachi / Thunder Demon, Troop/Dullahan -> Final Guard / Nova Skeleton
    6: [
        ("imp", "evil", 2),
        ("spec00", "thdm", 2),
        ("troop", "final", 2),
        ("dula00", "YA_SK7", 2),
        ("snip0", "final", 3),
    ],
    # Ch7 (Astarte): Skeleton/Mummy -> Final Guard / Nova Skeleton, Harpy -> Flame Demon / Malachi
    7: [
        ("ya_skl", "final", 2),
        ("mum", "YA_SK7", 3),
        ("harpy", "frdm", 2),
        ("succ", "evil", 2),
    ],
    # Ch8 (Legion): Bat -> Malachi, Une/Fish Head -> Final Guard / Nova Skeleton / Disc Armor
    8: [
        ("armc02", "evil", 4),
        ("armc02", "frdm", 3),
        ("sf_une", "final", 2),
        ("DLL_PSfishh", "YA_SK7", 3),
        ("troop", "disk00", 2),
    ],
    # Ch9 (Beelzebub): Bat -> Gaibon / Malachi, Fleaman/Bone Scimitar -> Slogra / Nova Skeleton / Dullahan
    9: [
        ("armc02", "DLL_PSgaibon", 2),
        ("fm68", "DLL_PSberrigan", 2),
        ("boosk", "YA_SK7", 2),
        ("snip0", "dula00", 3),
        ("troop", "evil", 3),
    ],
    # Ch10 (Origins): Retro Skeleton/Hunchback -> R. Axe-Man / R. Black Knight, Retro Bat -> R. Phantom Bat
    10: [
        ("DLL_FCskl", "DLL_FCaxe", 3),
        ("DLL_FCskl", "DLL_FClance", 4),
        ("DLL_FCnomi", "DLL_FCaxe", 5),
        ("DLL_FCbat", "DLL_FCbigbat", 3),
        ("DLL_FCcrow", "DLL_FCbigbat", 4),
    ],
    # Ch11 (Legend of Fuma): Kung Fugu -> Hellmont, Pejora's Mask -> Gyropyre / Peepillary
    # (Never touches gate minibosses DLL_FuDokugan, DLL_FuKyokotsu, DLL_FuRyukibi or boss DLL_Ryukotsu!)
    11: [
        ("DLL_FuFugubara", "DLL_FuSimon", 3),
        ("DLL_FuHisyouka", "DLL_FuSimon", 4),
        ("DLL_FuHannya", "DLL_FuHiguruma", 4),
        ("DLL_FuHannya", "DLL_FuKetsugan", 5),
    ],
}


def patch_stage_difficulty(ssd: SsdFile, stage_stem: str, preset_name: str, cfg: dict) -> dict:
    """Apply difficulty multipliers and (in Legend) stage-native enemy promotions to a Hard stage."""
    ch_info = STAGE_CHAPTER.get(stage_stem)
    if ch_info is None:
        return {"skipped": True}
    chapter, is_hard = ch_info
    if not is_hard:
        return {"skipped": True, "reason": "normal_mode_untouched"}

    preset = DIFFICULTY_PRESETS.get(preset_name)
    if preset is None:
        raise ValueError(f"Unknown difficulty preset: {preset_name!r}. Choose from {list(DIFFICULTY_PRESETS)}")

    # Allow custom overrides in mod_config.json
    custom_presets = cfg.get("difficulty_presets", {})
    if preset_name in custom_presets:
        preset = {**preset, **custom_presets[preset_name]}

    factors = preset["early_mults"] if chapter <= 5 else preset["late_mults"]
    old_mults = [round(m, 3) for m in ssd.multipliers]
    new_mults = [round(m * f, 4) for m, f in zip(ssd.multipliers, factors)]
    # Cap Mob DEF (slot 2) at 2.6 and Boss DEF (slot 5) at 2.8 so multi-hit weapons stay fun
    new_mults[2] = min(new_mults[2], 2.6)
    new_mults[5] = min(new_mults[5], 2.8)
    ssd.multipliers = new_mults

    promoted = 0
    if preset.get("elite_remixes", False):
        rules = LEGEND_PROMOTIONS.get(chapter, [])
        native_pool = {e.codename for e in ssd.enemies}
        # Track per-source counters so promotions distribute evenly across the map
        seen_src: Dict[str, int] = {}
        for enemy in ssd.enemies:
            orig_code = enemy.codename
            cnt = seen_src.get(orig_code, 0) + 1
            seen_src[orig_code] = cnt
            for src_code, dst_code, stride in rules:
                if orig_code == src_code and (cnt % stride == 0):
                    assert dst_code in native_pool, (
                        f"Safety abort: target {dst_code!r} not native to Ch{chapter} ({stage_stem})"
                    )
                    enemy.codename = dst_code
                    promoted += 1
                    break

    return {
        "preset": preset_name,
        "old_mults": old_mults,
        "new_mults": [round(m, 3) for m in new_mults],
        "enemies_promoted": promoted,
    }


def patch_difficulty_ui_text(vb_root: Path, game_base_root: Path, preset_name: str) -> str:
    """Update base textres_en.txrc 'Hard' label to match active preset ('Hard', 'Hard+', 'Legend')."""
    label = DIFFICULTY_PRESETS[preset_name]["ui_label"]
    src = vb_root / "base_data" / "text" / "textres_en.txrc"
    dst = game_base_root / "text" / "textres_en.txrc"
    tx = TxrcFile.load(src)
    if label != "Hard":
        assert tx.get(16, 103) == "Hard", f"Unexpected cat[16][103]: {tx.get(16, 103)!r}"
        tx.set(16, 103, label)
        if tx.get(16, 201) == "You have completed Hard Mode.":
            tx.set(16, 201, f"You have completed {label} Mode.")
    dst.parent.mkdir(parents=True, exist_ok=True)
    tx.save(dst)
    return label
