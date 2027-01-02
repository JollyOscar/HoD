#!/usr/bin/env python3
"""
Custom +1 / +2 Expansion Gear & TXRC Text Patcher for HarmonyRecomp.

Appends:
  - 20 new Weapons (IDs 145..164) into package16_Char_Fuma (weaponset_dlc16.dat + textres16_*.txrc)
  - 32 new Guards/Accessories (IDs 250..281) into package07_Ch11_LegendOfFuma (guardset_dlc07.dat + textres07_*.txrc)
  - Distributes all 52 new endgame items across Chapters 1-11 Hard+ / Legend chests
    (never Normal or plain Hard: the gear exists to help with the Hard+ / Legend curve).
    Each one drops from a chest that gives its base item on vanilla Hard ("drops": stage, chest colour,
    weight); an item whose base vanilla Hard gives nowhere can sit in any chapter. Checked by verify_mod.

Safe against HarmonyRecomp/CVHD SaveData limits (500 weapon slots 0..499, 1000 guard slots 0..999).
All 6 language TXRCs (en, ja, de, es, fr, it) are updated in lockstep so no locale hits an OOB string index.
"""

from __future__ import annotations

import struct
import sys
from pathlib import Path
from typing import Dict, List, Tuple

TOOLS_DIR = Path(__file__).resolve().parents[1] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from txrc_tool import TxrcFile
from .ssd_editor import ChestDrop, SsdFile


DLC03_HASH = "8DB70085912C5829AC27A086CB48D8B39E2744FA58"  # Ch9
DLC02_HASH = "9CF520072EB8FA1F1BFFAE7F2C4CC375043CDA9658"  # Ch8
DLC04_HASH = "B7ED140B15B0633AF9A9CDC03BA3FCDCAE40188D58"  # Ch10
DLC07_HASH = "E939382FFF0128B6E9FBA68C8F1BDB186EA8ABA758"  # Ch11 (GURD host: 245..249 -> 245..281)
DLC15_HASH = "2DFBA40020122B64483033DAAF9ABDCA3D88E1CB58"  # Simon
DLC16_HASH = "4409D8560E8F59DEDB448006A29C59A848CD5EE358"  # Fuma (WEPN host: 144 -> 144..164)

LANGS = ("en", "ja", "de", "es", "fr", "it")


# ---------------------------------------------------------------------------
# 20 New Weapons (IDs 145..164)
# min_tier: 0 or 1 = drops on Hard+ and Legend, 2 = Legend only. Normal and plain Hard never get custom gear.
# max_tier: 1 = Hard+ only (left out = up to Legend). wire_custom_gear_drops skips the item above it.
# ---------------------------------------------------------------------------
CUSTOM_WEAPONS: List[dict] = [
    # --- Category 1: Endgame +1 Upgrades of Iconic Base-Game Favorites ---
    {
        "id": 145, "base_id": 0, "min_tier": 1, "name": "Death Scythe +1",
        "desc": "Reforged scythe of Death that\nreaps even immortal souls.",
        "atk": 98, "atk2": 98, "stats": {"str": 5, "int": 5, "lck": 3, "hp": 16},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "boss", 35)],
    },
    {
        "id": 146, "base_id": 72, "min_tier": 0, "name": "Nebula +1",
        "desc": "Homing chain-blade honed to\nhunt foes across the darkness.",
        "atk": 66, "atk2": 66, "stats": {"str": 4, "lck": 4},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "boss", 35)],
    },
    {
        "id": 147, "base_id": 60, "min_tier": 0, "name": "Mjollnjr +1",
        "desc": "Storm-forged hammer crackling\nwith relentless thunderbolts.",
        "atk": 42, "atk2": 42, "stats": {"str": 3, "int": 4},
        "origin_tag": 401, "drops": [("stage00_00_set_hard", "boss", 40)],
    },
    {
        "id": 148, "base_id": 124, "min_tier": 0, "name": "Gungner +1",
        "desc": "Awakened thunderbolt spear that\npierces all defenses.",
        "atk": 42, "atk2": 42, "stats": {"str": 4, "int": 4},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "boss", 40)],
    },
    {
        "id": 149, "base_id": 19, "min_tier": 0, "name": "Badelaire +1",
        "desc": "Curved heirloom blade tempered\nby countless hours of battle.",
        "atk": 44, "atk2": 82, "stats": {"str": 4, "int": 4},
        "origin_tag": 407, "drops": [("stage00_04_set_hard", "boss", 35)],
    },
    {
        "id": 150, "base_id": 120, "min_tier": 0, "name": "Heaven's Sword +1",
        "desc": "Ascended angelic blade that\nslices back through the air.",
        "atk": 48, "atk2": 48, "stats": {"str": 4, "mnd": 4},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "boss", 35)],
    },
    {
        "id": 151, "base_id": 115, "min_tier": 0, "name": "Estoc +1",
        "desc": "Masterwork piercing sword with\nblinding thrust precision.",
        "atk": 58, "atk2": 58, "stats": {"str": 4, "con": 3},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "boss", 40)],
    },
    {
        "id": 152, "base_id": 68, "min_tier": 1, "name": "RPG +1",
        "desc": "Overcharged anti-armor launcher\npacked with heavy warheads.",
        "atk": 58, "atk2": 58, "stats": {"str": 5},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "boss", 35)],
    },
    {
        "id": 153, "base_id": 34, "min_tier": 2, "name": "Vorpal Blade +1",
        "desc": "Razor-keen blade that carves\nfurther with each swift stride.",
        "atk": 20, "atk2": 20, "stats": {"str": 3, "lck": 2},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 40)],
    },
    {
        "id": 154, "base_id": 52, "min_tier": 0, "name": "Fist of Tulkas +1",
        "desc": "Legendary war gauntlets imbued\nwith unyielding fury.",
        "atk": 58, "atk2": 58, "stats": {"str": 6, "con": 4, "hp": 8},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 40)],
    },

    # --- Category 4 (Weapons): Shanoa Endgame +1 Weapon Glyphs (Hard+ Tier 2) ---
    {
        "id": 155, "base_id": 133, "min_tier": 1, "name": "Lapiste +1",
        "desc": "Empowered glyph summoning titanic\nfists of crushing stone.",
        "atk": 10, "atk2": 75, "stats": {"int": 5, "mnd": 4},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "boss", 35)],
    },
    {
        "id": 156, "base_id": 134, "min_tier": 1, "name": "Pneuma +1",
        "desc": "Empowered glyph unleashing\nrazor-sharp tempest squalls.",
        "atk": 6, "atk2": 34, "stats": {"int": 5, "mnd": 4},
        "origin_tag": 408, "drops": [("stage00_03_set_hard", "boss", 35)],
    },
    {
        "id": 157, "base_id": 137, "min_tier": 1, "name": "Dextro Custos +1",
        "desc": "Awakened Cerberus right-arm glyph\nburning with ancient power.",
        "atk": 14, "atk2": 74, "stats": {"int": 6, "mnd": 4},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },
    {
        "id": 158, "base_id": 138, "min_tier": 1, "name": "Sinestro Custos +1",
        "desc": "Awakened Cerberus left-arm glyph\nburning with ancient power.",
        "atk": 14, "atk2": 74, "stats": {"int": 6, "mnd": 4},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },

    # --- Category 2: Legend-Tier +2 Upgrades of Konami's +1 Weapons (Legend Tier 3) ---
    # Attack set for Legend bosses (4x HP, 1.4x DEF): in best gear a boss takes about 2.2x the hits the vanilla
    # weapon needs on Hard (tools/balance_model.py formulas), one step of 1.5x per tier. Sorin's +2 swords have their own balance (sorin_gear.py, tools/balance_lab.py).
    # Valmanway swings so fast that its hits are not compared.
    {
        "id": 159, "base_id": 139, "min_tier": 2, "name": "Valmanway +2",
        "desc": "Ascended gale-blade that rends\nfoes in an unseen storm.",
        "atk": 24, "atk2": 24, "stats": {"str": 3, "lck": 3},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },
    {
        "id": 160, "base_id": 140, "min_tier": 2, "name": "Claimh Solais +2",
        "desc": "Radiant sovereign greatsword\nblazing with pure holy light.",
        "atk": 140, "atk2": 140, "stats": {"str": 9, "int": 9},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },
    {
        "id": 161, "base_id": 141, "min_tier": 2, "name": "Yasutsuna +2",
        "desc": "Peerless Doujikiri katana forged\nto sever demons in a flash.",
        "atk": 76, "atk2": 76, "stats": {"str": 4, "lck": 4},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "boss", 32)],
    },
    {
        "id": 162, "base_id": 142, "min_tier": 2, "name": "Muramasa +2",
        "desc": "Blood-drunk cursed katana of\nterrifying legend.",
        "atk": 100, "atk2": 100, "stats": {"str": 5, "int": 5},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "boss", 32)],
    },
    {
        "id": 163, "base_id": 135, "min_tier": 2, "name": "Alucard Sword +2",
        "desc": "Heirloom sword awakened to the\nfull might of Dracula's son.",
        "atk": 88, "atk2": 88, "stats": {"str": 5, "int": 4},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "boss", 34)],
    },
    {
        "id": 164, "base_id": 136, "min_tier": 2, "name": "Kaiser Knuckle +2",
        "desc": "Imperial war fists capable of\nshattering castle ramparts.",
        "atk": 67, "atk2": 67, "stats": {"str": 6, "con": 4, "hp": 5},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "boss", 34)],
    },
]

# ---------------------------------------------------------------------------
# Weapons after the ids kept free for Sorin (165..239); written by patchers/late_gear.py
# ---------------------------------------------------------------------------
# Save data, and one byte in the attack packets (255 = last id). Same number in src/yamato_id.h.
YAMATO_ID = 240

LATE_WEAPONS: List[dict] = [
    {
        # Muramasa +2 with every number 10% higher (100 -> 110, 5 -> 5.5 rounded up to 6)
        "id": YAMATO_ID, "base_id": 142, "min_tier": 2, "name": "Yamato",
        "desc": "What form of power is this?",
        "atk": 110, "atk2": 110, "stats": {"str": 6, "int": 6},
        "char_mask": 0x803,  # Soma, Alucard and Sorin (bit 11; without him in the build nobody has it)
        "origin_tag": 411, "drops": [],  # in no chest list: Boss Rush only (src/rush_loot_core.h)
        # Its own sprite files and menu icon: made by the exe from the game's files as it reads them
        # (src/yamato_look_core.h, src/asset_patch.cpp); same numbers there
        "gfx": 0xC0, "icon": 140,
        "sorin_gfx": 0xC1,  # his own drawing of it (tools/build_sorin_swords.py)
    },
    # Soma's 4-star weapons: they look and swing like the weapon they are made from (src/custom_gear_core.h kLateBaseWeapon)
    {
        "id": 241, "base_id": 1, "min_tier": 1, "name": "Golden Axe +1",
        "desc": "Recast in purer gold, with an\nedge that splits castle walls.",
        "atk": 85, "atk2": 85, "stats": {"str": 5},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "boss", 34)],
    },
    {
        "id": 242, "base_id": 114, "min_tier": 1, "name": "Kris Naga +1",
        "desc": "Serpent dagger honed until its\nwavy edge sings.",
        "atk": 62, "atk2": 62, "stats": {"str": 4},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 34)],
    },
    {
        "id": 243, "base_id": 125, "min_tier": 2, "name": "Longinus +1",
        "desc": "The spear of divinity, its\nancient light awake once more.",
        "atk": 96, "atk2": 96, "stats": {"str": 6},  # swings faster than Claimh Solais +2 (140)
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "boss", 34)],
    },
    {
        "id": 244, "base_id": 18, "min_tier": 1, "name": "Kaladbolg +1",
        "desc": "Demonic sword the faeries were\nasked to temper once more.",
        "atk": 58, "atk2": 58, "stats": {"str": 5},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "green", 15)],
    },
    {
        "id": 245, "base_id": 127, "min_tier": 1, "name": "Brionac +1",
        "desc": "Five prongs, five wounds. Now\nthe demon inside is awake.",
        "atk": 52, "atk2": 52, "stats": {"str": 4},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "purple", 15)],
    },
    {
        "id": 246, "base_id": 8, "min_tier": 1, "name": "Osafune +1",
        "desc": "Nagamitsu's long sword, folded\nand polished again.",
        "atk": 48, "atk2": 48, "stats": {"str": 4},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "purple", 15)],
    },
    {
        "id": 247, "base_id": 106, "min_tier": 1, "name": "Shotel +1",
        "desc": "Its deeper curve reaches around\nevery guard.",
        "atk": 52, "atk2": 52, "stats": {"str": 4},
        "origin_tag": 408, "drops": [("stage00_03_set_hard", "green", 15)],
    },
    {
        "id": 248, "base_id": 62, "min_tier": 1, "name": "Moon Rod +1",
        "desc": "Scepter that has soaked up the\nlight of a full moon.",
        "atk": 52, "atk2": 52, "stats": {"str": 3, "int": 5},
        "origin_tag": 407, "drops": [("stage00_04_set_hard", "purple", 15)],
    },
    # --- New +1 picks (Dec 2026): Hard+ only (max_tier 1), then Legend only ---
    {
        "id": 249, "base_id": 85, "min_tier": 1, "max_tier": 1, "name": "Daybreak +1",
        "desc": "Holy blade that wakes at\ndawn with a brighter edge.",
        "atk": 64, "atk2": 64, "stats": {"str": 4},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "boss", 34)],
    },
    {
        "id": 250, "base_id": 82, "min_tier": 1, "max_tier": 1, "name": "Dainslef +1",
        "desc": "A sword that must draw blood\nonce drawn. Now it never misses.",
        "atk": 48, "atk2": 48, "stats": {"str": 4},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "purple", 15)],
    },
    {
        "id": 251, "base_id": 81, "min_tier": 1, "max_tier": 1, "name": "Ascalon +1",
        "desc": "Dragon-slaying sword, its\nedge sharpened on a scale.",
        "atk": 62, "atk2": 62, "stats": {"str": 4},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "green", 15)],
    },
    {
        "id": 252, "base_id": 80, "min_tier": 2, "name": "Balmung +1",
        "desc": "The demonic dragon slayer,\nreforged in dragon fire.",
        "atk": 77, "atk2": 77, "stats": {"str": 6},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "purple", 15)],
    },
    {
        "id": 253, "base_id": 92, "min_tier": 2, "name": "Alucard Shield +1",
        "desc": "Dracula's son's shield,\nstill strong against all.",
        "atk": 0, "atk2": 0, "stats": {"con": 12, "mnd": 12, "hp": 30},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "purple", 15)],
    },
]
ALL_WEAPONS: List[dict] = CUSTOM_WEAPONS + LATE_WEAPONS


# ---------------------------------------------------------------------------
# 32 New Armor, Boots, Cloaks & Accessories (IDs 250..281)
# Covering ALL 11 characters (Soma, Alucard, Whip Users, Charlotte/Casters, Shanoa, Fuma)
# ---------------------------------------------------------------------------
CUSTOM_GUARDS: List[dict] = [
    # --- Category 3: Upgraded +1 Endgame Accessories, Boots & Armors ---
    {
        "id": 250, "base_id": 103, "min_tier": 2, "name": "Miser Ring +1",
        "desc": "Gilded ring that turns gold into\nattack, up to 20 million gold.",
        "stats": {"str": 4, "int": 4, "lck": 5, "def": 3},
        "origin_tag": 407, "drops": [("stage00_04_set_hard", "boss", 34)],
    },
    {
        "id": 251, "base_id": 80, "min_tier": 2, "name": "Chaos Ring +1",
        "desc": "Abyssal ring that rapidly restores\nMP and bolsters arcane might.",
        "effect_val": 3, "stats": {"int": 5, "mnd": 5, "mp": 20, "def": 3},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "boss", 36)],
    },
    {
        "id": 252, "base_id": 237, "min_tier": 2, "name": "Sonic Boots +1",
        "desc": "Mythic boots that grant blazing\nspeed and heightened reflexes.",
        "effect_val": 68, "stats": {"str": 5, "int": 5, "lck": 5, "hp": 15, "mp": 15, "def": 11},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "boss", 34)],
    },
    {
        "id": 253, "base_id": 1, "min_tier": 1, "name": "Winged Boots +1",
        "desc": "Enchanted winged boots granting\nswift stride and battle poise.",
        "effect_val": 58, "stats": {"str": 3, "int": 3, "con": 3, "def": 8},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 32), ("stage00_04_set_hard", "boss", 32), ("stage00_03_set_hard", "boss", 32)],
    },
    {
        "id": 254, "base_id": 164, "min_tier": 1, "name": "Berserker Mail +1",
        "desc": "Tempered battle plate granting\nimmense power with reduced peril.",
        "res": {10: -30, 11: -30, 12: -30, 13: -30, 14: -30, 15: -30, 16: -30, 17: -30},
        "stats": {"str": 16, "int": 6, "con": -10, "mnd": -10, "hp": -10, "def": 8},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "boss", 32)],
    },
    {
        "id": 255, "base_id": 134, "min_tier": 2, "name": "Dracula's Tunic +1",
        "desc": "Sovereign dark lord's vestments\nwoven with vampire majesty.",
        "stats": {"str": 13, "int": 13, "con": 13, "mnd": 13, "lck": 6, "hp": 36, "mp": 24, "def": 37},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 32)],
    },
    {
        "id": 256, "base_id": 133, "min_tier": 1, "name": "Death's Robe +1",
        "desc": "Reaper's shroud infused with\nvast reserves of dark mana.",
        "stats": {"str": 8, "int": 8, "con": 8, "mnd": 8, "lck": 8, "mp": 66, "def": 34},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "boss", 32)],
    },
    {
        "id": 257, "base_id": 168, "min_tier": 2, "name": "Robe Decollete +1",
        "desc": "Exquisite enchanted gown with\naccelerated MP recovery.",
        "effect_val": 3, "stats": {"str": 8, "int": 12, "con": 13, "mnd": 13, "lck": 0, "hp": 42, "mp": 24, "def": 37},
        "origin_tag": 407, "drops": [("stage00_04_set_hard", "boss", 35)],
    },
    {
        "id": 258, "base_id": 35, "min_tier": 1, "name": "Royal Crown +1",
        "desc": "Sovereign diadem bestowing keen\nintellect and regal protection.",
        "stats": {"str": 4, "int": 10, "con": 4, "mnd": 10, "lck": 10, "hp": 28, "mp": 28, "def": 16},
        "origin_tag": 407, "drops": [("stage00_04_set_hard", "boss", 35)],
    },

    # --- Category 4: Non-Soma/Alucard Character Endgame +1 Gear ---
    {
        "id": 259, "base_id": 204, "min_tier": 1, "name": "Minerva Mail +1",
        "desc": "Sacred Ecclesia plate forged to\namplify glyph resonance.",
        "stats": {"str": 9, "int": 9, "con": 6, "mnd": 18, "hp": 30, "mp": 30, "def": 34},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 32)],
    },
    {
        "id": 260, "base_id": 203, "min_tier": 1, "name": "Simon's Plate +1",
        "desc": "Battle-tested Belmont armor\nblessed for vampire hunters.",
        "stats": {"str": 11, "int": 5, "con": 6, "mnd": 9, "hp": 45, "def": 36},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 32)],
    },
    {
        "id": 261, "base_id": 231, "min_tier": 2, "name": "Simon's Cloak +1",
        "desc": "Heroic hunter's cloak granting\nstalwart vigor and strength.",
        "stats": {"str": 7, "int": 4, "con": 4, "mnd": 6, "hp": 75, "def": 14},
        "origin_tag": 408, "drops": [("stage00_03_set_hard", "boss", 35)],
    },
    {
        "id": 262, "base_id": 245, "min_tier": 2, "name": "Fuma's Armor +1",
        "desc": "Masterwork Getsu clan armor\nbrimming with spiritual energy.",
        "effect_val": 4, "stats": {"str": 15, "int": 15, "con": 10, "mnd": 5, "lck": 0, "hp": 36, "mp": 45, "def": 40},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "boss", 32)],
    },
    {
        "id": 263, "base_id": 246, "min_tier": 2, "name": "Fuma's Helm +1",
        "desc": "Masterwork Getsu clan helm that\nrapidly channels spiritual power.",
        "effect_val": 3, "stats": {"str": 12, "int": 12, "con": 6, "mnd": 4, "lck": 0, "hp": 30, "mp": 45, "def": 17},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "boss", 32)],
    },
    {
        "id": 264, "base_id": 247, "min_tier": 2, "name": "Fuma's Greaves +1",
        "desc": "Masterwork Getsu clan greaves\ngranting wind-swift footing.",
        "effect_val": 60, "stats": {"str": 10, "int": 10, "con": 5, "mnd": 0, "lck": 0, "hp": 20, "mp": 22, "def": 15},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "boss", 32)],
    },
    {
        "id": 265, "base_id": 240, "min_tier": 2, "name": "Retro Armor +1",
        "desc": "8-bit legend's battle armor\nforged anew for Legend hunts.",
        "effect_val": 12, "stats": {"str": 13, "int": 7, "con": 6, "lck": 8, "hp": 45, "mp": 40, "def": 38},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },
    {
        "id": 266, "base_id": 241, "min_tier": 2, "name": "Retro Helm +1",
        "desc": "8-bit legend's helm empowered\nwith timeless hunter grit.",
        "effect_val": 6, "stats": {"str": 12, "int": 6, "con": 6, "mnd": 3, "lck": 8, "hp": 25, "mp": 20, "def": 17},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },
    {
        "id": 267, "base_id": 242, "min_tier": 2, "name": "Retro Boots +1",
        "desc": "8-bit legend's boots infused\nwith swift stride and power.",
        "effect_val": 55, "stats": {"str": 10, "int": 5, "con": 4, "mnd": 0, "lck": 6, "hp": 22, "mp": 18, "def": 15},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },
    {
        "id": 268, "base_id": 243, "min_tier": 2, "name": "Retro Cloak +1",
        "desc": "8-bit legend's cloak billowing\nwith classic vampire-slaying vigor.",
        "effect_val": 5, "stats": {"str": 9, "int": 5, "con": 6, "mnd": 0, "lck": 6, "hp": 30, "mp": 22, "def": 14},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 32)],
    },
    {
        "id": 269, "base_id": 249, "min_tier": 2, "name": "Bishamon Raiment +1",
        "desc": "Divine war-god's cloak surging\nwith boundless MP recovery.",
        "effect_val": 4, "stats": {"str": 5, "int": 8, "mnd": 6, "lck": 8, "mp": 25, "def": 10},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "purple", 15)],
    },
    {
        "id": 270, "base_id": 248, "min_tier": 1, "name": "Ebisu Raiment +1",
        "desc": "Blessed fortune cloak greatly\nboosting rare drop luck and stats.",
        "stats": {"str": 4, "int": 4, "lck": 15, "def": 10},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "purple", 15), ("stage00_03_set_hard", "boss", 32)],
    },
    {
        "id": 271, "base_id": 83, "min_tier": 0, "name": "Megingiord +1",
        "desc": "Girdle of giants bestowing\nformidable physical might.",
        "stats": {"str": 9, "con": 4, "def": 6},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 40), ("stage00_04_set_hard", "boss", 35)],
    },
    {
        "id": 272, "base_id": 234, "min_tier": 1, "name": "Artemisian Ring +1",
        "desc": "Moonlit silver ring magnifying\nspellcraft and nocturnal might.",
        "effect_val": 8, "stats": {"int": 6, "mnd": 5, "def": 4},
        "origin_tag": 408, "drops": [("stage00_03_set_hard", "boss", 35)],
    },
    {
        "id": 273, "base_id": 235, "min_tier": 1, "name": "Apollonian Ring +1",
        "desc": "Sunlit golden ring magnifying\nvalor and daytime might.",
        "effect_val": 8, "stats": {"str": 6, "con": 5, "def": 4},
        "origin_tag": 408, "drops": [("stage00_03_set_hard", "boss", 35)],
    },
    {
        "id": 274, "base_id": 104, "min_tier": 0, "name": "Thief Ring +1",
        "desc": "Master rogue's signet granting\nexceptional luck and treasure.",
        "stats": {"str": 3, "int": 3, "lck": 20, "def": 3},
        "origin_tag": 402, "drops": [("stage00_01_set_hard", "boss", 40)],
    },
    {
        "id": 275, "base_id": 0, "min_tier": 2, "name": "Artemis Shoes +1",
        "desc": "Goddess-blessed boots granting\nwinged speed and arcane mastery.",
        "effect_id": 1, "effect_val": 55,
        "stats": {"int": 10, "con": 6, "mnd": 7, "lck": 9, "mp": 20, "def": 14},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "boss", 35)],
    },

    # --- Category 5: Charlotte & Arcane Caster Endgame +1 Gear ---
    {
        "id": 276, "base_id": 105, "min_tier": 2, "name": "Astral Ring +1",
        "desc": "Reforged astral band that casts\nwith HP and bolsters arcane power.",
        "effect_id": 15, "effect_val": 30,
        "stats": {"int": 8, "mnd": 8, "hp": 45, "def": 6},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "boss", 34), ("stage00_07_set_hard", "boss", 30)],
    },
    {
        "id": 277, "base_id": 50, "min_tier": 2, "name": "Witch's Hat +1",
        "desc": "Enchanted hat of the dark sisterhood\nthat hastens MP recovery.",
        "effect_id": 6, "effect_val": 2,
        "stats": {"str": 0, "int": 14, "con": 6, "mnd": 12, "lck": 6, "hp": 20, "mp": 30, "def": 16},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "boss", 36), ("stage00_09_set_hard", "boss", 34)],
    },
    {
        "id": 278, "base_id": 108, "min_tier": 0, "name": "Sage Ring +1",
        "desc": "Blessed sage's band that accelerates\nMP recovery and sharpens spells.",
        "effect_id": 6, "effect_val": 2,
        "stats": {"int": 5, "mnd": 4, "mp": 15, "def": 3},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "green", 15)],
    },

    # --- Category 6: Soma, Alucard & Mastery-XP Character QoL +1 Gear ---
    {
        "id": 279, "base_id": 82, "min_tier": 1, "name": "Soul Eater Ring +1",
        "desc": "Empowered soul-harvesting band\nboosting soul drops and combat might.",
        "effect_id": 10, "effect_val": 1,
        "stats": {"str": 5, "int": 5, "lck": 10, "def": 3},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "boss", 34), ("stage00_03_set_hard", "boss", 32)],
    },
    {
        "id": 280, "base_id": 207, "min_tier": 1, "name": "Alucard Mail +1",
        "desc": "Reforged heirloom armor worthy of\nDracula's son in Legend hunts.",
        "stats": {"str": 9, "int": 9, "con": 6, "mnd": 14, "hp": 30, "mp": 30, "def": 34},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 32), ("stage00_09_set_hard", "boss", 34)],
    },
    {
        "id": 281, "base_id": 102, "min_tier": 0, "name": "Master Ring +1",
        "desc": "Grandmaster's signet accelerating\nskill mastery with honed stats.",
        "effect_id": 12, "effect_val": 1,
        "stats": {"str": 4, "int": 4, "mnd": 4, "def": 3},
        "origin_tag": 401, "drops": [("stage00_00_set_hard", "boss", 38), ("stage00_02_set_hard", "boss", 35)],
    },
]

# ---------------------------------------------------------------------------
# Armor and accessories after Sorin's (282..292); written by patchers/late_gear.py. +1 of 3 and 4-star pieces
# (and of the 5-star Feather Boots and Healing Mail).
# ---------------------------------------------------------------------------
LATE_GUARDS: List[dict] = [
    # --- Hard+ ---
    {
        "id": 293, "base_id": 135, "min_tier": 1, "name": "Eversing +1",
        "desc": "Armor tempered by a waterfall\nthat never stopped singing.",
        "stats": {"int": 14, "mnd": 14, "hp": 30, "def": 35},
        "chest_pool": 205,  # not every green and purple chest there has the Eversing
        "origin_tag": 404, "drops": [("stage00_07_set_hard", "purple", 15), ("stage00_04_set_hard", "green", 15), ("stage00_10_set_hard", "purple", 15)],
    },
    {
        "id": 294, "base_id": 173, "min_tier": 1, "name": "Princess Coat +1",
        "desc": "Royal coat of a lucky princess,\nnow lined for battle.",
        "stats": {"int": 6, "mnd": 6, "lck": 20, "hp": 20, "mp": 25, "def": 28},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 34)],
    },
    {
        "id": 295, "base_id": 28, "min_tier": 2, "name": "Minerva Greaves +1",
        "desc": "Greaves blessed once more\nby the goddess of war.",
        "stats": {"str": 8, "int": 9, "con": 0, "mnd": 9, "lck": 0, "hp": 18, "mp": 12, "def": 15},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 34)],
    },
    {
        "id": 296, "base_id": 170, "min_tier": 2, "name": "Europa's Dress +1",
        "desc": "A dress that carries more of\nthe goddess's blessing.",
        "stats": {"str": 11, "int": 11, "con": 11, "mnd": 11, "lck": 11, "hp": 32, "mp": 32, "def": 33},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 34)],
    },
    {
        "id": 297, "base_id": 130, "min_tier": 1, "name": "Bloodstone +1",
        "desc": "Deep red stone that draws even\nmore healing from blood.",
        "effect_val": 45, "stats": {"str": 3, "int": 3, "def": 3},
        "origin_tag": 407, "drops": [("stage00_07_set_hard", "boss", 34)],
    },
    {
        "id": 298, "base_id": 221, "min_tier": 1, "name": "Assassin's Cape +1",
        "desc": "Cape of a master assassin.\nNobody saw it move.",
        "stats": {"str": 9, "lck": 4, "hp": 15, "mp": 0, "def": 10},
        "origin_tag": 402, "drops": [("stage00_01_set_hard", "boss", 34)],
    },
    # --- Legend ---
    {
        "id": 299, "base_id": 81, "min_tier": 2, "name": "Satan's Ring +1",
        "desc": "The dark lord's ring, awake.\nIt slowly restores MP.",
        "effect_id": 6, "effect_val": 1, "stats": {"str": 9, "int": 9, "con": 9, "mnd": 9, "def": 8},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 34)],
    },
    {
        "id": 300, "base_id": 176, "min_tier": 2, "name": "Miko Dress +1",
        "desc": "Shrine dress of a high priestess\nthat speeds up MP recovery.",
        "effect_id": 6, "effect_val": 2,
        "stats": {"str": 4, "int": 16, "con": 8, "mnd": 18, "hp": 30, "mp": 40, "def": 35},
        "origin_tag": 407, "drops": [("stage00_07_set_hard", "boss", 34)],
    },
    {
        "id": 301, "base_id": 41, "min_tier": 2, "name": "Muse's Tiara +1",
        "desc": "Tiara of a muse who sings\nof greater magic.",
        "stats": {"int": 17, "mnd": 12, "mp": 45, "def": 16},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 34)],
    },
    {
        "id": 302, "base_id": 71, "min_tier": 2, "name": "Minerva Mask +1",
        "desc": "The war goddess looks through\nthis mask herself.",
        "stats": {"str": 8, "int": 15, "mnd": 16, "hp": 28, "mp": 30, "def": 17},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "boss", 34)],
    },
    {
        "id": 303, "base_id": 109, "min_tier": 2, "name": "Venus Brooch +1",
        "desc": "Brooch glowing with the favor\nof the goddess of love.",
        "stats": {"int": 9, "con": 5, "mnd": 8, "lck": 5, "hp": 15, "mp": 15, "def": 6},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "boss", 34)],
    },
    {
        "id": 304, "base_id": 218, "min_tier": 2, "name": "Black Cloak +1",
        "desc": "Cloak dyed in the darkness\nof the castle itself.",
        "stats": {"str": 8, "int": 6, "con": 5, "hp": 35, "mp": 35, "def": 12},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "boss", 34)],
    },
    {
        "id": 305, "base_id": 208, "min_tier": 2, "name": "God's Garb +1",
        "desc": "Holy garb that greatly raises\nall resistances.",
        "res": {i: 16 for i in range(10, 21)},  # twice the vanilla 8 on all eleven
        "stats": {"con": 14, "mnd": 14, "hp": 60, "mp": 25, "def": 42},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "purple", 15)],
    },
    {
        "id": 306, "base_id": 223, "min_tier": 2, "name": "Paludamentum +1",
        "desc": "Cloak of a general who also\nstudied the arcane.",
        "stats": {"int": 11, "mnd": 9, "hp": 35, "mp": 40, "def": 12},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "purple", 15)],
    },
    # --- Samurai set, the rest of Simon's set and 3 / 4-star favourites: Legend ---
    {
        "id": 307, "base_id": 177, "min_tier": 2, "name": "Samurai Plate +1",
        "desc": "Armor of a warlord who never\ntook a step back.",
        "stats": {"str": 14, "int": 6, "con": 12, "mnd": 8, "lck": 0, "hp": 70, "mp": 0, "def": 40},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "boss", 34)],
    },
    {
        "id": 308, "base_id": 43, "min_tier": 2, "name": "Samurai Helmet +1",
        "desc": "Crested helmet of a warlord,\nscarred but unbroken.",
        "stats": {"str": 14, "int": 3, "con": 10, "mnd": 5, "lck": 0, "hp": 40, "mp": 0, "def": 17},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "green", 15)],
    },
    {
        "id": 309, "base_id": 5, "min_tier": 2, "name": "Samurai Leggings +1",
        "desc": "Leggings of a warlord who\nmarched through a hundred wars.",
        "stats": {"str": 11, "int": 0, "con": 7, "mnd": 4, "lck": 0, "hp": 40, "mp": 0, "def": 15},
        "origin_tag": 407, "drops": [("stage00_04_set_hard", "green", 15)],
    },
    {
        "id": 310, "base_id": 132, "min_tier": 2, "name": "Staurolite +1",
        "desc": "Cross-shaped crystal that greatly\nstrengthens the Cross.",
        "stats": {"str": 5, "int": 8, "mnd": 4, "def": 5},
        "effect_val": 20, "chest_pool": 201,  # only two of the four green chests in Ch10 have the Staurolite
        "origin_tag": 401, "drops": [("stage00_00_set_hard", "purple", 15), ("stage00_10_set_hard", "green", 15)],
    },
    {
        "id": 311, "base_id": 136, "min_tier": 2, "name": "Demon's Mail +1",
        "desc": "Mail whose dark powers no\nlonger sleep.",
        "stats": {"str": 11, "int": 0, "con": 13, "mnd": 0, "lck": 0, "hp": 60, "mp": 0, "def": 44},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "purple", 15)],
    },
    # --- Hard+ ---
    {
        "id": 312, "base_id": 70, "min_tier": 1, "name": "Simon's Bandanna +1",
        "desc": "Bandanna of the Belmonts, tied\nfor another long night.",
        "stats": {"str": 9, "int": 3, "con": 4, "mnd": 6, "hp": 25, "def": 16},
        "origin_tag": 408, "drops": [("stage00_03_set_hard", "purple", 15)],
    },
    {
        "id": 313, "base_id": 27, "min_tier": 1, "name": "Simon's Sandals +1",
        "desc": "Sandals of the Belmonts, resoled\nfor one more castle.",
        "stats": {"str": 7, "int": 3, "con": 3, "mnd": 5, "hp": 20, "def": 14},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "purple", 15)],
    },
    {
        "id": 314, "base_id": 222, "min_tier": 1, "name": "Elven Cape +1",
        "desc": "Cape rewoven by elves. Its magic\nprotection is twice as strong.",
        "stats": {"int": 5, "con": 3, "mnd": 12, "hp": 20, "mp": 20, "def": 10},
        "res_scale": 2,
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "green", 15)],
    },
    {
        "id": 315, "base_id": 206, "min_tier": 1, "name": "Crimson Mail +1",
        "desc": "Translucent red armor that\nhardens with every battle.",
        "stats": {"str": 14, "int": 4, "con": 5, "mnd": 5, "hp": 35, "mp": 20, "def": 31},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "purple", 15)],
    },
    {
        "id": 316, "base_id": 73, "min_tier": 1, "name": "Crimson Mask +1",
        "desc": "Translucent crimson mask that\nsharpens the wearer's strikes.",
        "stats": {"str": 9, "int": 3, "mnd": 4, "hp": 18, "mp": 18, "def": 14},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "purple", 15)],
    },
    {
        "id": 317, "base_id": 31, "min_tier": 1, "name": "Crimson Greaves +1",
        "desc": "Deep red greaves made for\na merciless advance.",
        "stats": {"str": 9, "int": 3, "mnd": 3, "hp": 12, "mp": 12, "def": 13},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "green", 15)],
    },
    {
        "id": 318, "base_id": 172, "min_tier": 1, "name": "Lorica +1",
        "desc": "Muscled armor of a general who\nfought in the front line.",
        "stats": {"str": 10, "con": 6, "mnd": 10, "hp": 40, "def": 35},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "green", 15)],
    },
    {
        "id": 319, "base_id": 37, "min_tier": 1, "name": "Attica Helmet +1",
        "desc": "Its feathered crest has been\ndyed for victory.",
        "stats": {"str": 8, "con": 4, "hp": 25, "def": 15},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "green", 15)],
    },
    {
        "id": 320, "base_id": 184, "min_tier": 1, "name": "Lilith Corset +1",
        "desc": "The enchanting demon's favorite.\nSpells come easily in it.",
        "stats": {"int": 15, "mnd": 6, "lck": 6, "hp": 10, "mp": 35, "def": 27},
        "origin_tag": 402, "drops": [("stage00_01_set_hard", "purple", 15)],
    },
    {
        "id": 321, "base_id": 2, "min_tier": 1, "name": "Diamond Shoes +1",
        "desc": "Shoes cut from flawless diamond.\nNothing scratches them.",
        "stats": {"int": 4, "con": 8, "hp": 35, "def": 17},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "green", 15)],
    },
    {
        "id": 322, "base_id": 225, "min_tier": 1, "name": "Holy Mantle +1",
        "desc": "Cape of a saint, blessed against\nall that hunts at night.",
        "stats": {"con": 8, "mnd": 8, "hp": 35, "mp": 15, "def": 11},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "green", 15)],
    },
    {
        "id": 323, "base_id": 40, "min_tier": 2, "name": "Midnight Tiara +1",
        "desc": "Black tiara whose jewels hold\nthe calm of midnight.",
        "stats": {"str": 0, "int": 13, "con": 4, "mnd": 20, "lck": 0, "hp": 30, "mp": 20, "def": 16},
        "origin_tag": 408, "drops": [("stage00_03_set_hard", "green", 15)],
    },
    {
        "id": 324, "base_id": 118, "min_tier": 1, "name": "Tough Ring +1",
        "desc": "Ring of a fighter who shrugs off\neven the heaviest blows.",
        "effect_val": -40, "stats": {"con": 10, "hp": 30, "def": 6},  # effect 23: shorter stun after a hit (tough_ring.cpp; the game's own +30 makes it longer)
        "origin_tag": 401, "drops": [("stage00_00_set_hard", "boss", 34)],
    },
    # --- New +1 picks (Dec 2026): Hard+ only (max_tier 1), then Legend only ---
    {
        "id": 325, "base_id": 219, "min_tier": 1, "max_tier": 1, "name": "Crimson Cloak +1",
        "desc": "Blood-red cloak that grows\nheavier with every hunt.",
        "stats": {"str": 7, "int": 4, "mnd": 6, "hp": 25, "mp": 20, "def": 11},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "green", 15)],
    },
    {
        "id": 326, "base_id": 205, "min_tier": 1, "max_tier": 1, "name": "Valkyrie Mail +1",
        "desc": "Battle mail of the Valkyries,\nstill proof against poison.",
        "stats": {"str": 12, "int": 6, "con": 6, "mnd": 12, "hp": 30, "mp": 25, "def": 33},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "boss", 34)],
    },
    {
        "id": 327, "base_id": 72, "min_tier": 1, "max_tier": 1, "name": "Valkyrie Mask +1",
        "desc": "Winged mask that steadies\nthe eye before a strike.",
        "stats": {"str": 10, "mnd": 10, "hp": 22, "mp": 18, "def": 15},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "green", 15)],
    },
    {
        "id": 328, "base_id": 30, "min_tier": 1, "max_tier": 1, "name": "Valkyrie Greaves +1",
        "desc": "Greaves made for riders\nwho never turn back.",
        "stats": {"str": 7, "mnd": 6, "lck": 3, "hp": 15, "mp": 12, "def": 14},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "green", 15)],
    },
    {
        "id": 329, "base_id": 34, "min_tier": 1, "max_tier": 1, "name": "Gambler Glasses +1",
        "desc": "Tinted lenses that read the\nodds before the dice land.",
        "stats": {"str": 3, "int": 3, "lck": 12, "def": 8},
        "origin_tag": 401, "drops": [("stage00_00_set_hard", "boss", 34)],
    },
    {
        "id": 330, "base_id": 87, "min_tier": 1, "max_tier": 1, "name": "Rosary +1",
        "desc": "Prayer beads worn smooth\nby a thousand vigils.",
        "stats": {"con": 8, "mnd": 8, "hp": 25, "def": 5},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "green", 15)],
    },
    {
        "id": 331, "base_id": 49, "min_tier": 1, "max_tier": 1, "name": "Viking Helmet +1",
        "desc": "Horned helm of a raider\nwho came home every time.",
        "stats": {"str": 9, "con": 4, "hp": 25, "def": 15},
        "origin_tag": 402, "drops": [("stage00_01_set_hard", "purple", 15)],
    },
    {
        "id": 332, "base_id": 212, "min_tier": 1, "max_tier": 1, "name": "Brilliant Mail +1",
        "desc": "Shining mail that throws\nsubweapons even harder.",
        "effect_val": 8, "stats": {"str": 8, "int": 6, "con": 6, "hp": 30, "def": 32},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "green", 15)],
    },
    {
        "id": 333, "base_id": 90, "min_tier": 1, "max_tier": 1, "name": "Power Belt +1",
        "desc": "Thick leather belt that\nputs weight behind a swing.",
        "stats": {"str": 7, "con": 4, "hp": 25, "def": 5},
        "origin_tag": 403, "drops": [("stage00_02_set_hard", "boss", 34)],
    },
    {
        "id": 334, "base_id": 115, "min_tier": 1, "max_tier": 1, "name": "Moon Brooch +1",
        "desc": "Silver brooch that holds\nthe light of a half moon.",
        "stats": {"int": 4, "con": 5, "mnd": 7, "lck": 3, "hp": 18, "mp": 18, "def": 6},
        "origin_tag": 407, "drops": [("stage00_04_set_hard", "green", 15)],
    },
    {
        "id": 335, "base_id": 36, "min_tier": 1, "max_tier": 1, "name": "Arachne Hennin +1",
        "desc": "Tall hat spun from spider\nsilk, light as a thought.",
        "stats": {"int": 8, "con": 4, "mnd": 8, "lck": 4, "mp": 30, "def": 15},
        "origin_tag": 406, "drops": [("stage00_08_set_hard", "green", 15)],
    },
    {
        "id": 336, "base_id": 10, "min_tier": 1, "max_tier": 1, "name": "Succubus Boots +1",
        "desc": "Heeled boots that lend\ntheir wearer a demon's wit.",
        "stats": {"int": 9, "con": 4, "mnd": 6, "mp": 20, "def": 13},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "green", 15)],
    },
    {
        "id": 337, "base_id": 244, "min_tier": 1, "max_tier": 1, "name": "Feather Boots +1",
        "desc": "Boots light as a feather.\nThe back dash goes further.",
        "effect_val": 50, "stats": {"str": 4, "int": 4, "con": 4, "hp": 15, "mp": 12, "def": 14},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "boss", 34)],
    },
    {
        "id": 338, "base_id": 166, "min_tier": 2, "name": "Healing Mail +1",
        "desc": "Blessed mail that mends\nits wearer three times faster.",
        "effect_val": 3, "stats": {"str": 8, "con": 12, "mnd": 10, "hp": 60, "def": 37},
        "origin_tag": 402, "drops": [("stage00_01_set_hard", "boss", 34)],
    },
    {
        "id": 339, "base_id": 171, "min_tier": 2, "name": "Heavy Armor +1",
        "desc": "Thick plate, reworked so it\nslows its wearer half as much.",
        "effect_val": -10, "stats": {"con": 14, "mnd": 12, "hp": 70, "def": 42},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "purple", 15)],
    },
    {
        "id": 340, "base_id": 74, "min_tier": 2, "name": "Dragon Helm +1",
        "desc": "Dragon-crested helm. Its\nwearer's blows bite deeper.",
        "effect_val": 30, "stats": {"str": 10, "con": 8, "hp": 30, "def": 17},
        "origin_tag": 410, "drops": [("stage00_10_set_hard", "green", 15)],
    },
    {
        "id": 341, "base_id": 44, "min_tier": 2, "name": "Shogun Helmet +1",
        "desc": "War helm of a warlord. It\nleaves no room for doubt.",
        "stats": {"str": 16, "int": -3, "hp": 25, "def": 16},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "purple", 15)],
    },
    {
        "id": 342, "base_id": 239, "min_tier": 2, "name": "Benten Raiment +1",
        "desc": "Robe of the goddess of luck.\nHearts do even more in it.",
        "effect_val": 75, "stats": {"int": 7, "mnd": 7, "lck": 10, "hp": 25, "mp": 35, "def": 12},
        "origin_tag": 409, "drops": [("stage00_09_set_hard", "purple", 15)],
    },
    {
        "id": 343, "base_id": 88, "min_tier": 2, "name": "Tear Of Blood +1",
        "desc": "A crimson tear that never\ndried, warm to the touch.",
        "stats": {"str": 8, "int": 8, "con": 6, "hp": 30, "mp": 30, "def": 8},
        "origin_tag": 411, "drops": [("stage00_11_set_hard", "green", 15)],
    },
    {
        "id": 344, "base_id": 107, "min_tier": 2, "name": "Diamond Brooch +1",
        "desc": "Flawless brooch that sharpens\nevery spell cast near it.",
        "stats": {"int": 9, "con": 5, "mnd": 8, "lck": 3, "hp": 20, "mp": 20, "def": 6},
        "origin_tag": 404, "drops": [("stage00_05_set_hard", "boss", 34)],
    },
    {
        "id": 345, "base_id": 42, "min_tier": 2, "name": "Princess Tiara +1",
        "desc": "Royal tiara whose jewels\nbring luck to the clever.",
        "stats": {"int": 14, "mnd": 10, "lck": 12, "mp": 40, "def": 16},
        "origin_tag": 405, "drops": [("stage00_07_set_hard", "boss", 34)],
    },
]
# Every stat these leave out is zero, also where the vanilla piece has one.
for _g in LATE_GUARDS:
    _g["stats"] = {**dict.fromkeys(("str", "int", "con", "mnd", "lck", "hp", "mp", "def"), 0), **_g["stats"]}
ALL_GUARDS: List[dict] = CUSTOM_GUARDS + LATE_GUARDS


def _load_all_weapon_records(vb_root: Path) -> Dict[int, bytes]:
    recs: Dict[int, bytes] = {}
    paths = [vb_root / "base_data" / "player" / "weaponset.dat"] + sorted(
        (vb_root / "dlc_data").rglob("weaponset_dlc*.dat")
    )
    for p in paths:
        d = p.read_bytes()
        magic, ver, cnt, sid, _ = struct.unpack(">4s4I", d[:20])
        assert magic == b"WEPN"
        for i in range(cnt):
            recs[sid + i] = d[20 + i * 150 : 20 + (i + 1) * 150]
    return recs


def _load_all_guard_records(vb_root: Path) -> Dict[int, bytes]:
    recs: Dict[int, bytes] = {}
    paths = [vb_root / "base_data" / "player" / "guardset.dat"] + sorted(
        (vb_root / "dlc_data").rglob("guardset_dlc*.dat")
    )
    for p in paths:
        d = p.read_bytes()
        magic, ver, cnt, sid, _ = struct.unpack(">4s4I", d[:20])
        assert magic == b"GURD"
        for i in range(cnt):
            recs[sid + i] = d[20 + i * 78 : 20 + (i + 1) * 78]
    return recs


# Graphic bytes (+80..143) stay the base weapon's: they name base-game sprites (data/opd/weapon/...).
# The game would look for them in the Fuma DLC package (the table we append to); the exe hook in
# custom_gear_gfx.cpp makes ids 145+ load them from the base data instead.
def _build_weapon_record(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    rec = bytearray(base_rec)
    assert len(rec) == 150
    # u16[0] = chest pool id ("origin_tag": 401..411 = the chapter's boss pool), u16[1] = pool
    # switch. The game's chest setup (sub_823A9CD0) adds every record whose pool id matches the
    # chest's pool_a/pool_b and whose switch is non-zero to that chest's random pool. Ch11's boss
    # chest uses pools 402 (Normal) and 403 (Hard), so a switched-on custom item would drop there
    # on every difficulty. Custom gear only drops from the lists wire_custom_gear_drops writes.
    struct.pack_into(">hH", rec, 0, spec["origin_tag"], 0)
    # Bonus stats i16[7..13]: str, int, con, mnd, lck, hp, mp. Byte 24 is max HP, not DEF (checked in game,
    # vanilla weapons too), so a weapon with "def" stops the build instead of quietly giving HP.
    stat_offsets = {"str": 14, "int": 16, "con": 18, "mnd": 20, "lck": 22, "hp": 24, "mp": 26}
    for k, val in spec.get("stats", {}).items():
        struct.pack_into(">h", rec, stat_offsets[k], int(val))
    # ATK / ATK2 (u16[14..15] -> byte 28..32)
    struct.pack_into(">HH", rec, 28, int(spec["atk"]), int(spec["atk2"]))
    # Mark boss-only pool flags in low byte of u16[20] (matches Konami Yasutsuna -> Yasutsuna+1)
    u20 = struct.unpack_from(">H", rec, 40)[0]
    struct.pack_into(">H", rec, 40, (u20 & 0xFF00) | 0x00FF)
    # Shop price = 0 (boss-exclusive drop)
    struct.pack_into(">I", rec, 48, 0)
    # Shop stock (u16[73] -> byte 146): 0 never sold, 1 always, 2 once Chapter 6 is beaten. A copied 1 or 2
    # put the item in the shop for 0 gold.
    struct.pack_into(">H", rec, 146, 0)
    # TXRC Cat 0 name_id & Cat 1 desc_id
    struct.pack_into(">II", rec, 56, tx_idx, tx_idx)
    # Rarity = 5 stars (u16[72] -> byte 144), DLC sort_order = 0 (u16[74] -> byte 148)
    struct.pack_into(">H", rec, 144, 5)
    struct.pack_into(">H", rec, 148, 0)
    return bytes(rec)


def _build_guard_record(base_rec: bytes, spec: dict, tx_idx: int) -> bytes:
    rec = bytearray(base_rec)
    assert len(rec) == 78
    # TXRC Cat 2 name_id & Cat 3 desc_id
    struct.pack_into(">II", rec, 0, tx_idx, tx_idx)
    # u16[4] = chest pool id ("origin_tag"), u16[5] = pool switch: off, see _build_weapon_record
    struct.pack_into(">hH", rec, 8, spec["origin_tag"], 0)
    # Optional effect_id (u16[7] -> byte 14) & effect_val (i16[22] -> byte 44)
    if "effect_id" in spec:
        struct.pack_into(">H", rec, 14, int(spec["effect_id"]))
    if "effect_val" in spec:
        struct.pack_into(">h", rec, 44, int(spec["effect_val"]))
    # Optional resistance overrides (i16[10..20] -> byte 20..42)
    for idx_u16, val in spec.get("res", {}).items():
        struct.pack_into(">h", rec, int(idx_u16) * 2, int(val))
    # Or every resistance of the base item times "res_scale"
    for off in range(20, 42, 2):
        if "res_scale" in spec:
            struct.pack_into(">h", rec, off, struct.unpack_from(">h", rec, off)[0] * spec["res_scale"])
    # Stat overrides i16[23..30]: str, int, con, mnd, lck, hp, mp, def
    stat_offsets = {"str": 46, "int": 48, "con": 50, "mnd": 52, "lck": 54, "hp": 56, "mp": 58, "def": 60}
    for k, val in spec.get("stats", {}).items():
        struct.pack_into(">h", rec, stat_offsets[k], int(val))
    # Shop price = 0, rarity = 5 stars (byte 72), DLC sort_order = 0 (byte 76)
    struct.pack_into(">I", rec, 66, 0)
    struct.pack_into(">H", rec, 74, 0)  # shop stock: never sold
    struct.pack_into(">H", rec, 72, 5)
    struct.pack_into(">H", rec, 76, 0)
    return bytes(rec)


def apply_custom_gear_tables(vb_root: Path, user_dlc_root: Path, cfg: dict) -> dict:
    """
    Append all custom weapons (145..164) to DLC16 and custom guards (250..281) to DLC07,
    and update all 6 language TXRC files in both DLCs.
    """
    if not cfg.get("custom_gear", {}).get("enabled", True):
        return {"enabled": False, "weapons_added": 0, "guards_added": 0}

    all_weps = _load_all_weapon_records(vb_root)
    all_grds = _load_all_guard_records(vb_root)

    # --- 1. Append Weapons to package16_Char_Fuma (weaponset_dlc16.dat + textres16_*.txrc) ---
    w16_src = vb_root / "dlc_data" / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat"
    w16_dst = user_dlc_root / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat"
    w16_buf = bytearray(w16_src.read_bytes())
    magic, ver, w_cnt, w_sid, w_res = struct.unpack(">4s4I", w16_buf[:20])
    assert magic == b"WEPN" and w_sid + w_cnt == 145, f"Unexpected DLC16 weapon range: {w_sid}+{w_cnt}"

    tx16_by_lang: Dict[str, TxrcFile] = {}
    for lang in LANGS:
        tx_p = vb_root / "dlc_data" / DLC16_HASH / "data" / "text" / f"textres16_{lang}.txrc"
        tx16_by_lang[lang] = TxrcFile.load(tx_p)

    for idx_offset, spec in enumerate(CUSTOM_WEAPONS):
        expected_id = 145 + idx_offset
        assert spec["id"] == expected_id, f"Weapon ID mismatch: {spec['id']} != {expected_id}"
        tx_indices = set()
        for lang, tx in tx16_by_lang.items():
            tx_indices.add(tx.append_pair(0, 1, spec["name"], spec["desc"]))
        assert len(tx_indices) == 1, f"DLC16 TXRC index mismatch across languages: {tx_indices}"
        tx_idx = tx_indices.pop()
        rec = _build_weapon_record(all_weps[spec["base_id"]], spec, tx_idx)
        w16_buf += rec

    struct.pack_into(">I", w16_buf, 8, w_cnt + len(CUSTOM_WEAPONS))
    w16_dst.parent.mkdir(parents=True, exist_ok=True)
    w16_dst.write_bytes(w16_buf)
    for lang, tx in tx16_by_lang.items():
        out_tx = user_dlc_root / DLC16_HASH / "data" / "text" / f"textres16_{lang}.txrc"
        out_tx.parent.mkdir(parents=True, exist_ok=True)
        tx.save(out_tx)

    # --- 2. Append Guards to package07_Ch11_LegendOfFuma (guardset_dlc07.dat + textres07_*.txrc) ---
    g07_src = vb_root / "dlc_data" / DLC07_HASH / "data" / "item" / "guardset_dlc07.dat"
    g07_dst = user_dlc_root / DLC07_HASH / "data" / "item" / "guardset_dlc07.dat"
    g07_buf = bytearray(g07_src.read_bytes())
    magic, ver, g_cnt, g_sid, g_res = struct.unpack(">4s4I", g07_buf[:20])
    assert magic == b"GURD" and g_sid + g_cnt == 250, f"Unexpected DLC07 guard range: {g_sid}+{g_cnt}"

    tx07_by_lang: Dict[str, TxrcFile] = {}
    for lang in LANGS:
        tx_p = vb_root / "dlc_data" / DLC07_HASH / "data" / "text" / f"textres07_{lang}.txrc"
        tx07_by_lang[lang] = TxrcFile.load(tx_p)

    for idx_offset, spec in enumerate(CUSTOM_GUARDS):
        expected_id = 250 + idx_offset
        assert spec["id"] == expected_id, f"Guard ID mismatch: {spec['id']} != {expected_id}"
        tx_indices = set()
        for lang, tx in tx07_by_lang.items():
            tx_indices.add(tx.append_pair(2, 3, spec["name"], spec["desc"]))
        assert len(tx_indices) == 1, f"DLC07 TXRC index mismatch across languages: {tx_indices}"
        tx_idx = tx_indices.pop()
        rec = _build_guard_record(all_grds[spec["base_id"]], spec, tx_idx)
        g07_buf += rec

    struct.pack_into(">I", g07_buf, 8, g_cnt + len(CUSTOM_GUARDS))
    g07_dst.parent.mkdir(parents=True, exist_ok=True)
    g07_dst.write_bytes(g07_buf)
    for lang, tx in tx07_by_lang.items():
        out_tx = user_dlc_root / DLC07_HASH / "data" / "text" / f"textres07_{lang}.txrc"
        out_tx.parent.mkdir(parents=True, exist_ok=True)
        tx.save(out_tx)

    return {
        "enabled": True,
        "weapons_added": len(CUSTOM_WEAPONS),
        "weapon_id_range": f"145..{144 + len(CUSTOM_WEAPONS)}",
        "guards_added": len(CUSTOM_GUARDS),
        "guard_id_range": f"250..{249 + len(CUSTOM_GUARDS)}",
    }


# Chest colours custom gear can drop from: (weight budget of the chest, least weight of an entry scaled to fit it)
GEAR_CHESTS = {"boss": (920, 10), "purple": (440, 5), "green": (240, 5)}


def wire_custom_gear_drops(ssd: SsdFile, stage_stem: str, cfg: dict, tier_level: int = 2) -> int:
    """
    Inject custom +1/+2 gear drops assigned to `stage_stem` into its boss, purple and green chests
    filtered by `min_tier <= tier_level <= max_tier` (max_tier left out = 2):
      tier_level 1 = Hard+  (min_tier 0 and 1: +1 gear & Shanoa glyphs)
      tier_level 2 = Legend (everything but the Hard+ only gear (max_tier 1), including the +2 weapons & mythic +1 sets)
    Normal and plain Hard (tier_level 0) never get custom gear.
    """
    if tier_level < 1 or not cfg.get("custom_gear", {}).get("enabled", True):
        return 0
    from .drops import classify_chest

    weight_scale = float(cfg.get("custom_gear", {}).get("drop_weight_scale", 1.0))
    # Slight upward reward lift for stepping up to Hard+ / Legend
    tier_bonus = {0: 1.0, 1: 1.08, 2: 1.15}.get(tier_level, 1.0)
    additions: Dict[str, List[Tuple[int | None, ChestDrop]]] = {}  # (only chests with this random pool, drop)
    for item_type, specs in ((3, ALL_WEAPONS), (4, ALL_GUARDS)):
        for spec in specs:
            if not spec.get("min_tier", 0) <= tier_level <= spec.get("max_tier", 2):
                continue
            for st, kind, w in spec["drops"]:
                assert kind in GEAR_CHESTS, f"{spec['name']}: no {kind} chests"
                if st == stage_stem:
                    nw = max(10, int(round(w * weight_scale * tier_bonus)))
                    additions.setdefault(kind, []).append((spec.get("chest_pool"), ChestDrop(item_type, spec["id"], nw)))

    added = 0
    boss_c = ssd.boss_chest(stage_stem)
    for chest in ssd.chests():
        kind = classify_chest(stage_stem, chest, boss_c)
        pools = chest.get_chest_header()[2:]
        new = [d for pool, d in additions.get(kind, ()) if pool is None or pool in pools]
        if not new:
            continue
        drops = chest.get_chest_drops()
        existing = {(d.item_type, d.item_id) for d in drops}
        for nd in new:
            if (nd.item_type, nd.item_id) not in existing:
                drops.append(ChestDrop(nd.item_type, nd.item_id, nd.weight))
                added += 1
        # Leave a share of every roll to the chest's random pool
        budget, least = GEAR_CHESTS[kind]
        tot = sum(d.weight for d in drops)
        if tot > budget:
            scale = budget / tot
            for d in drops:
                d.weight = max(least, int(round(d.weight * scale)))
        chest.set_chest_drops(drops)

    return added
