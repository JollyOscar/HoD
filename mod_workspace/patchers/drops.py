#!/usr/bin/env python3
"""
Hard+ / Legend chest tables (Chapters 1-11, built from each chapter's vanilla Hard file).

Normal and plain Hard stay byte-identical to vanilla, and EnemyParam*.dat stays vanilla (the
tiers get their extra mob drops from the engine: +LCK and virtual Soul Eater stacks).
On Hard+ / Legend (mod_config.json "drops"):
  - Boss chests: gear chases and boss souls boosted (souls to hard_boss_soul_weight), plus
    character-filtered spells / dark magic / glyphs / subweapons (BOSS_CHARLOTTE_SPELLS)
  - Purple / green / blue chests: boosted rare weights + curated chapter-themed extras
    (blue chests are Water of Life online; their tables only apply solo)
  - keep_vanilla_floors runs last: no listed vanilla entry below its Hard weight, and no
    character's random pool share more than drops.max_pool_loss below Hard's
The (chapter, False) entries in the tables below are not used: Normal is never patched.
"""

from __future__ import annotations

import struct
from typing import Dict, List, Tuple

from .ssd_editor import ChestDrop, GimmickRecord, SsdFile


# Canonical stage keys mapped from filename stem
STAGE_CHAPTER = {
    "stage00_00_set": (1, False),
    "stage00_00_set_hard": (1, True),
    "stage00_01_set": (2, False),
    "stage00_01_set_hard": (2, True),
    "stage00_02_set": (3, False),
    "stage00_02_set_hard": (3, True),
    "stage00_05_set": (4, False),
    "stage00_05_set_hard": (4, True),
    "stage00_07_set": (5, False),
    "stage00_07_set_hard": (5, True),
    "stage00_08_set": (6, False),
    "stage00_08_set_hard": (6, True),
    "stage00_04_set": (7, False),
    "stage00_04_set_hard": (7, True),
    "stage00_03_set": (8, False),
    "stage00_03_set_hard": (8, True),
    "stage00_09_set": (9, False),
    "stage00_09_set_hard": (9, True),
    "stage00_10_set": (10, False),
    "stage00_10_set_hard": (10, True),
    "stage00_11_set": (11, False),
    "stage00_11_set_hard": (11, True),
}

# Verified (item_type, item_id) constants from TU2 sub_823C98B0 / 0x821D4878:
#   1=Gold, 3=WEPN, 4=GURD, 5=SWPN, 6=SOUL, 7=DKMG, 8=LERN, 9=GLYP, 12=MART, 13=USEI
IT_HIGH_POTION = (13, 0)
IT_SUPER_POTION = (13, 34)
IT_MANA_PRISM = (13, 37)

IT_WINGED_BOOTS = (4, 1)
IT_MERCURY_BOOTS = (4, 7)
IT_COMBO_BOOTS = (4, 29)
IT_ROYAL_CROWN = (4, 35)
IT_SAMURAI_HELM = (4, 43)
IT_SAMURAI_PLATE = (4, 177)
IT_SAMURAI_LEGS = (4, 5)
IT_SIMON_BANDANNA = (4, 70)
IT_SIMON_SANDALS = (4, 27)
IT_SIMON_PLATE = (4, 203)
IT_SIMON_CLOAK = (4, 231)
IT_CHAOS_RING = (4, 80)
IT_MEGINGIORD = (4, 83)
IT_GOLD_RING = (4, 101)
IT_MISER_RING = (4, 103)
IT_THIEF_RING = (4, 104)
IT_DEATH_ROBE = (4, 133)
IT_DRACULA_TUNIC = (4, 134)
IT_BERSERKER_MAIL = (4, 164)
IT_FEATHER_GEAR = (4, 165)
IT_HEALING_MAIL = (4, 166)
IT_IMPERVIOUS_MAIL = (4, 167)
IT_ROBE_DECOLLETE = (4, 168)
IT_ANCIENT_ARMOR = (4, 169)
IT_SPIKED_MAIL = (4, 188)
IT_MINERVA_MAIL = (4, 204)
IT_IMPERVIOUS_HELM = (4, 232)
IT_SLIDE_BOOTS = (4, 233)
IT_ARTEMISIAN_RING = (4, 234)
IT_APOLLONIAN_RING = (4, 235)
IT_FOOLS_TABLET = (4, 236)
IT_SONIC_BOOTS = (4, 237)
IT_DAIKOKU_RAIMENT = (4, 238)
IT_BENTEN_RAIMENT = (4, 239)
IT_RETRO_ARMOR = (4, 240)
IT_RETRO_HELM = (4, 241)
IT_RETRO_BOOTS = (4, 242)
IT_RETRO_CLOAK = (4, 243)
IT_FEATHER_BOOTS = (4, 244)
IT_FUMA_ARMOR = (4, 245)
IT_FUMA_HELM = (4, 246)
IT_FUMA_GREAVES = (4, 247)
IT_EBISU_RAIMENT = (4, 248)
IT_BISHAMON_RAIMENT = (4, 249)

IT_DEATH_SCYTHE = (3, 0)
IT_MURAMASA = (3, 6)
IT_YASUTSUNA = (3, 7)
IT_ALUCARD_SWORD = (3, 16)
IT_VALMANWAY = (3, 17)
IT_BADELAIRE = (3, 19)
IT_MJOLLNJR = (3, 60)
IT_NEBULA = (3, 72)
IT_CLAIMH_SOLAIS = (3, 78)
IT_GUNGNER = (3, 124)
IT_LAPISTE = (3, 133)
IT_PNEUMA = (3, 134)
IT_DEXTRO_CUSTOS = (3, 137)
IT_SINESTRO_CUSTOS = (3, 138)

# Charlotte-only Learning Spells (item_type = 8; natively filtered to Charlotte 0x0040 via sub_823C98B0!)
IT_LERN_NIGHTMARE = (8, 0)
IT_LERN_HEAL = (8, 2)
IT_LERN_SUMMON_SKEL = (8, 3)
IT_LERN_ACIDIC_BUBBLES = (8, 5)
IT_LERN_PIERCING_BEAM = (8, 6)
IT_LERN_ICE_NEEDLE = (8, 7)
IT_LERN_SPLASH_NEEDLE = (8, 9)
IT_LERN_DEMONSEED = (8, 10)
IT_LERN_FLAME_SHOT = (8, 11)
IT_LERN_ICE_FANG = (8, 12)
IT_LERN_THUNDERBOLT = (8, 13)
IT_LERN_POISON_SPORES = (8, 15)
IT_LERN_DEATHSCYTHE = (8, 16)
IT_LERN_DELTA_SPARK = (8, 17)
IT_LERN_HELLFIRE = (8, 18)
IT_LERN_DARK_INFERNO = (8, 19)
IT_LERN_ENERGY_FLOW = (8, 20)
IT_LERN_GHOST_CHASER = (8, 21)
IT_LERN_SICKLE_MOON = (8, 22)
IT_LERN_R_FIREBALL = (8, 23)
IT_LERN_R_SUMMON_SKEL = (8, 24)
IT_LERN_R_DEATHSCYTHE = (8, 25)

# Alucard-only Dark Magic (item_type = 7; natively filtered to Alucard 0x0002 via sub_823C98B0!)
IT_DKMG_DARK_META = (7, 0)
IT_DKMG_SUMMON_SPIRIT = (7, 1)
IT_DKMG_HELLFIRE = (7, 2)
IT_DKMG_TETRA_SPIRIT = (7, 3)
IT_DKMG_SOUL_STEAL = (7, 4)

# Whip-user Subweapons (item_type = 5; natively filtered by SWPN equip_mask via sub_823C98B0!)
IT_SWPN_RICOCHET = (5, 4)
IT_SWPN_BIBLE = (5, 5)
IT_SWPN_BOOMERANG = (5, 6)
IT_SWPN_SHURIKEN = (5, 7)
IT_SWPN_KUNAI = (5, 8)
IT_SWPN_AIRPLANE = (5, 9)
IT_SWPN_WRECKING = (5, 10)
IT_SWPN_GRENADE = (5, 11)
IT_SWPN_JAVELIN = (5, 12)
IT_SWPN_R_BOOMERANG = (5, 13)
IT_SWPN_R_FIREBOMB = (5, 14)
IT_SWPN_R_AXE = (5, 15)
IT_SWPN_R_DAGGER = (5, 16)

# Shanoa-only DLC Glyphs (item_type = 9; natively filtered to Shanoa 0x0020 via sub_823C98B0!)
IT_GLYP_GLOBUS = (9, 5)
IT_GLYP_ACERBATUS = (9, 6)
IT_GLYP_LUMINATIO = (9, 7)

# Martial Arts (item_type = 12; natively filtered by MART equip_mask to Jon/Jul/Ric/Maria!)
IT_MART_UPPERCUT = (12, 0)
IT_MART_TACKLE = (12, 1)
IT_MART_GUARDIAN = (12, 3)
IT_MART_DANGER_KNEE = (12, 4)
IT_MART_SONIC_STRIKE = (12, 5)
IT_MART_SOMERSAULT = (12, 6)
IT_MART_OMNIA_VANITAS = (12, 7)
IT_MART_FORWARD_ROLL = (12, 8)
IT_MART_SLIDING_KICK = (12, 9)

# Character-exclusive skill drops injected into Hard+ / Legend boss chests: Charlotte's spells,
# Alucard's dark magic, Shanoa's glyphs and Belmont subweapons (each filtered to the characters
# who can use it by sub_823C98B0; the name is historical).
BOSS_CHARLOTTE_SPELLS: Dict[Tuple[int, bool], List[Tuple[Tuple[int, int], int]]] = {
    (1, False): [(IT_DKMG_SUMMON_SPIRIT, 40)],
    (2, False): [(IT_LERN_HEAL, 45), (IT_DKMG_DARK_META, 40)],
    (2, True):  [(IT_LERN_HEAL, 40)],
    (3, False): [(IT_LERN_FLAME_SHOT, 45), (IT_DKMG_HELLFIRE, 40)],
    (3, True):  [(IT_LERN_FLAME_SHOT, 40), (IT_DKMG_HELLFIRE, 35)],
    (4, False): [(IT_LERN_HEAL, 45), (IT_LERN_NIGHTMARE, 40), (IT_DKMG_TETRA_SPIRIT, 45)],
    (4, True):  [(IT_LERN_HEAL, 35), (IT_LERN_NIGHTMARE, 35), (IT_DKMG_TETRA_SPIRIT, 38)],
    (5, False): [(IT_LERN_DEATHSCYTHE, 50), (IT_DKMG_SOUL_STEAL, 45)],
    (5, True):  [(IT_LERN_DEATHSCYTHE, 40), (IT_DKMG_SOUL_STEAL, 38)],
    (6, False): [(IT_LERN_HELLFIRE, 45), (IT_LERN_DARK_INFERNO, 45)],
    (6, True):  [(IT_LERN_HELLFIRE, 35), (IT_LERN_DARK_INFERNO, 35)],
    (7, False): [(IT_LERN_DELTA_SPARK, 50), (IT_DKMG_TETRA_SPIRIT, 40)],
    (7, True):  [(IT_LERN_DELTA_SPARK, 40), (IT_DKMG_TETRA_SPIRIT, 35)],
    (8, False): [(IT_LERN_GHOST_CHASER, 45), (IT_LERN_SICKLE_MOON, 40), (IT_GLYP_GLOBUS, 60)],
    (8, True):  [(IT_LERN_GHOST_CHASER, 35), (IT_LERN_SICKLE_MOON, 35), (IT_GLYP_GLOBUS, 60)],
    (9, False): [(IT_LERN_NIGHTMARE, 45), (IT_LERN_POISON_SPORES, 40), (IT_GLYP_ACERBATUS, 60)],
    (9, True):  [(IT_LERN_NIGHTMARE, 35), (IT_LERN_DARK_INFERNO, 35), (IT_GLYP_ACERBATUS, 60)],
    (10, False): [(IT_LERN_R_DEATHSCYTHE, 50), (IT_SWPN_R_AXE, 40), (IT_SWPN_R_DAGGER, 40)],
    (10, True):  [(IT_LERN_R_DEATHSCYTHE, 38), (IT_SWPN_R_AXE, 35), (IT_SWPN_R_DAGGER, 35)],
    (11, False): [(IT_LERN_DEATHSCYTHE, 45), (IT_GLYP_LUMINATIO, 60), (IT_DKMG_SOUL_STEAL, 40)],
    (11, True):  [(IT_LERN_DEATHSCYTHE, 35), (IT_LERN_HELLFIRE, 35), (IT_GLYP_LUMINATIO, 60)],
}


# Curated Purple chest injections per (chapter, is_hard): list of ((type, id), weight)
PURPLE_EXTRAS: Dict[Tuple[int, bool], List[Tuple[Tuple[int, int], int]]] = {
    # Normal Purple Chests (smooth character leveling, support gear & character-filtered skills)
    (1, False): [(IT_MERCURY_BOOTS, 25), (IT_GOLD_RING, 25), (IT_LERN_SUMMON_SKEL, 35), (IT_LERN_ACIDIC_BUBBLES, 35), (IT_SWPN_AIRPLANE, 30), (IT_DKMG_SUMMON_SPIRIT, 30)],
    (2, False): [(IT_THIEF_RING, 25), (IT_MERCURY_BOOTS, 25), (IT_LERN_HEAL, 40), (IT_LERN_THUNDERBOLT, 30), (IT_SWPN_BOOMERANG, 30), (IT_MART_GUARDIAN, 30), (IT_MART_DANGER_KNEE, 28)],
    (3, False): [(IT_LAPISTE, 30), (IT_MEGINGIORD, 25), (IT_LERN_ICE_NEEDLE, 35), (IT_LERN_FLAME_SHOT, 30), (IT_SWPN_WRECKING, 30), (IT_MART_SOMERSAULT, 28), (IT_MART_FORWARD_ROLL, 28)],
    (4, False): [(IT_PNEUMA, 30), (IT_GOLD_RING, 25), (IT_LERN_HEAL, 35), (IT_LERN_ICE_FANG, 35), (IT_SWPN_KUNAI, 30), (IT_MART_UPPERCUT, 30), (IT_MART_TACKLE, 30)],
    (5, False): [(IT_LAPISTE, 25), (IT_PNEUMA, 25), (IT_THIEF_RING, 20), (IT_LERN_PIERCING_BEAM, 35), (IT_LERN_SPLASH_NEEDLE, 30), (IT_SWPN_SHURIKEN, 30), (IT_MART_OMNIA_VANITAS, 30)],
    (6, False): [(IT_MEGINGIORD, 25), (IT_MERCURY_BOOTS, 25), (IT_LERN_NIGHTMARE, 35), (IT_LERN_FLAME_SHOT, 30), (IT_SWPN_BIBLE, 30), (IT_MART_SONIC_STRIKE, 30), (IT_DKMG_HELLFIRE, 30)],
    (7, False): [(IT_MERCURY_BOOTS, 30), (IT_THIEF_RING, 25), (IT_LERN_HEAL, 35), (IT_LERN_ENERGY_FLOW, 35), (IT_SWPN_GRENADE, 30), (IT_DKMG_TETRA_SPIRIT, 30), (IT_MART_OMNIA_VANITAS, 28)],
    (8, False): [(IT_SLIDE_BOOTS, 30), (IT_ARTEMISIAN_RING, 20), (IT_APOLLONIAN_RING, 20), (IT_LERN_DEMONSEED, 35), (IT_SWPN_JAVELIN, 32), (IT_GLYP_GLOBUS, 35), (IT_MART_GUARDIAN, 28)],
    (9, False): [(IT_DAIKOKU_RAIMENT, 30), (IT_BENTEN_RAIMENT, 30), (IT_FOOLS_TABLET, 25), (IT_LERN_POISON_SPORES, 30), (IT_GLYP_ACERBATUS, 35), (IT_DKMG_SOUL_STEAL, 30), (IT_MART_SLIDING_KICK, 28)],
    (10, False): [(IT_RETRO_CLOAK, 30), (IT_DEXTRO_CUSTOS, 25), (IT_SINESTRO_CUSTOS, 25), (IT_LERN_R_FIREBALL, 35), (IT_LERN_R_SUMMON_SKEL, 35), (IT_SWPN_R_BOOMERANG, 30), (IT_SWPN_R_FIREBOMB, 30)],
    (11, False): [(IT_EBISU_RAIMENT, 35), (IT_YASUTSUNA, 25), (IT_LERN_DEATHSCYTHE, 30), (IT_GLYP_LUMINATIO, 35), (IT_DKMG_SOUL_STEAL, 30), (IT_SWPN_RICOCHET, 30)],

    # Hard Purple Chests (chapter chase gear at 1.5%-2.5% + character-filtered rare skills/scrolls)
    (1, True): [(IT_MJOLLNJR, 20), (IT_COMBO_BOOTS, 20), (IT_SPIKED_MAIL, 20), (IT_LERN_PIERCING_BEAM, 30), (IT_LERN_ACIDIC_BUBBLES, 30), (IT_SWPN_AIRPLANE, 25), (IT_DKMG_SUMMON_SPIRIT, 25)],
    (2, True): [(IT_MURAMASA, 20), (IT_THIEF_RING, 25), (IT_HEALING_MAIL, 20), (IT_LERN_HEAL, 35), (IT_LERN_THUNDERBOLT, 30), (IT_SWPN_BOOMERANG, 25), (IT_MART_GUARDIAN, 25)],
    (3, True): [(IT_CHAOS_RING, 18), (IT_NEBULA, 20), (IT_LERN_ICE_NEEDLE, 30), (IT_LERN_FLAME_SHOT, 30), (IT_SWPN_WRECKING, 25), (IT_DKMG_HELLFIRE, 25)],
    (4, True): [(IT_ALUCARD_SWORD, 20), (IT_GUNGNER, 20), (IT_FEATHER_GEAR, 20), (IT_LERN_HEAL, 35), (IT_LERN_ICE_FANG, 30), (IT_SWPN_KUNAI, 25), (IT_MART_UPPERCUT, 25), (IT_MART_TACKLE, 25)],
    (5, True): [(IT_DEATH_SCYTHE, 20), (IT_BERSERKER_MAIL, 18), (IT_DEATH_ROBE, 20), (IT_LERN_PIERCING_BEAM, 30), (IT_LERN_DEATHSCYTHE, 25), (IT_SWPN_SHURIKEN, 25), (IT_MART_OMNIA_VANITAS, 25)],
    (6, True): [(IT_VALMANWAY, 15), (IT_CLAIMH_SOLAIS, 15), (IT_WINGED_BOOTS, 18), (IT_DRACULA_TUNIC, 18), (IT_MINERVA_MAIL, 18), (IT_SIMON_PLATE, 18), (IT_LERN_HELLFIRE, 25), (IT_LERN_DARK_INFERNO, 25), (IT_DKMG_HELLFIRE, 25), (IT_MART_SONIC_STRIKE, 25)],
    (7, True): [(IT_MISER_RING, 15), (IT_WINGED_BOOTS, 20), (IT_ROYAL_CROWN, 20), (IT_ROBE_DECOLLETE, 20), (IT_BADELAIRE, 20), (IT_LERN_DELTA_SPARK, 28), (IT_LERN_ENERGY_FLOW, 28), (IT_DKMG_TETRA_SPIRIT, 28), (IT_SWPN_GRENADE, 25)],
    (8, True): [(IT_WINGED_BOOTS, 18), (IT_SIMON_CLOAK, 22), (IT_IMPERVIOUS_HELM, 25), (IT_SLIDE_BOOTS, 25), (IT_LERN_DEMONSEED, 30), (IT_LERN_GHOST_CHASER, 30), (IT_SWPN_JAVELIN, 28), (IT_GLYP_GLOBUS, 35)],
    (9, True): [(IT_SONIC_BOOTS, 15), (IT_DAIKOKU_RAIMENT, 25), (IT_BENTEN_RAIMENT, 25), (IT_FOOLS_TABLET, 20), (IT_LERN_NIGHTMARE, 30), (IT_LERN_POISON_SPORES, 25), (IT_GLYP_ACERBATUS, 35), (IT_DKMG_SOUL_STEAL, 28)],
    (10, True): [(IT_RETRO_CLOAK, 25), (IT_RETRO_ARMOR, 15), (IT_RETRO_HELM, 15), (IT_RETRO_BOOTS, 15), (IT_FEATHER_BOOTS, 18), (IT_LERN_R_FIREBALL, 28), (IT_LERN_R_SUMMON_SKEL, 28), (IT_LERN_R_DEATHSCYTHE, 24), (IT_SWPN_R_AXE, 25), (IT_SWPN_R_DAGGER, 25)],
    (11, True): [(IT_EBISU_RAIMENT, 25), (IT_BISHAMON_RAIMENT, 50), (IT_LERN_DEATHSCYTHE, 25), (IT_LERN_HELLFIRE, 25), (IT_GLYP_LUMINATIO, 35), (IT_DKMG_SOUL_STEAL, 28)],
}

# Curated Green chest injections per (chapter, is_hard) (keeps >=75% vanilla pool!)
GREEN_EXTRAS: Dict[Tuple[int, bool], List[Tuple[Tuple[int, int], int]]] = {
    (1, False): [(IT_HIGH_POTION, 40), (IT_GOLD_RING, 20)],
    (2, False): [(IT_HIGH_POTION, 40), (IT_THIEF_RING, 20)],
    (3, False): [(IT_SUPER_POTION, 35), (IT_MEGINGIORD, 20)],
    (4, False): [(IT_SUPER_POTION, 35), (IT_SIMON_BANDANNA, 20), (IT_SIMON_SANDALS, 20)],
    (5, False): [(IT_SUPER_POTION, 35), (IT_SAMURAI_HELM, 20), (IT_SAMURAI_LEGS, 20)],
    (6, False): [(IT_SUPER_POTION, 35), (IT_SAMURAI_PLATE, 20), (IT_MERCURY_BOOTS, 20)],
    (7, False): [(IT_SUPER_POTION, 35), (IT_MANA_PRISM, 35), (IT_THIEF_RING, 20)],
    (8, False): [(IT_ARTEMISIAN_RING, 25), (IT_APOLLONIAN_RING, 25), (IT_IMPERVIOUS_HELM, 25)],
    (9, False): [(IT_FOOLS_TABLET, 25), (IT_BENTEN_RAIMENT, 25), (IT_DAIKOKU_RAIMENT, 25)],
    (10, False): [(IT_RETRO_CLOAK, 20), (IT_SUPER_POTION, 35), (IT_MANA_PRISM, 35)],
    (11, False): [(IT_EBISU_RAIMENT, 25), (IT_SUPER_POTION, 35), (IT_MANA_PRISM, 35)],

    (1, True): [(IT_MEGINGIORD, 25), (IT_THIEF_RING, 25), (IT_SUPER_POTION, 40)],
    (2, True): [(IT_THIEF_RING, 25), (IT_SIMON_BANDANNA, 25), (IT_SIMON_SANDALS, 25)],
    (3, True): [(IT_CHAOS_RING, 12), (IT_MEGINGIORD, 25), (IT_SAMURAI_HELM, 25)],
    (4, True): [(IT_SAMURAI_PLATE, 25), (IT_SAMURAI_LEGS, 25), (IT_FEATHER_GEAR, 15)],
    (5, True): [(IT_ANCIENT_ARMOR, 18), (IT_MEGINGIORD, 25), (IT_MANA_PRISM, 40)],
    (6, True): [(IT_WINGED_BOOTS, 12), (IT_IMPERVIOUS_MAIL, 15), (IT_MINERVA_MAIL, 15), (IT_SIMON_PLATE, 15)],
    (7, True): [(IT_MISER_RING, 10), (IT_WINGED_BOOTS, 15), (IT_ROYAL_CROWN, 15), (IT_ROBE_DECOLLETE, 15)],
    (8, True): [(IT_IMPERVIOUS_HELM, 25), (IT_SLIDE_BOOTS, 25), (IT_ARTEMISIAN_RING, 25), (IT_APOLLONIAN_RING, 25)],
    (9, True): [(IT_DAIKOKU_RAIMENT, 25), (IT_BENTEN_RAIMENT, 25), (IT_FOOLS_TABLET, 25), (IT_SONIC_BOOTS, 10)],
    (10, True): [(IT_RETRO_CLOAK, 25), (IT_FEATHER_BOOTS, 15), (IT_DEXTRO_CUSTOS, 20), (IT_SINESTRO_CUSTOS, 20)],
    (11, True): [(IT_EBISU_RAIMENT, 30), (IT_BISHAMON_RAIMENT, 30), (IT_FUMA_ARMOR, 10), (IT_FUMA_HELM, 10), (IT_FUMA_GREAVES, 10)],
}

# Curated Blue chest injections (co-op/bonus chests)
BLUE_EXTRAS: Dict[bool, List[Tuple[Tuple[int, int], int]]] = {
    False: [(IT_HIGH_POTION, 50), (IT_SUPER_POTION, 40), (IT_MANA_PRISM, 40), (IT_GOLD_RING, 25), (IT_MERCURY_BOOTS, 20)],
    True: [(IT_SUPER_POTION, 50), (IT_MANA_PRISM, 50), (IT_THIEF_RING, 25), (IT_MEGINGIORD, 25), (IT_CHAOS_RING, 15), (IT_WINGED_BOOTS, 15)],
}


# Chest colour comes from the type byte in the record (lead6[3]); confirmed in game with the
# bot test bed: 0/6 brown, 1 green, 2 red (one fixed item), 3 blue, 4 boss (the gold chest that
# appears when the boss dies), 5 purple.
CHEST_TYPE_CLASS: Dict[int, str] = {0: "brown", 1: "green", 2: "red", 3: "blue", 4: "boss", 5: "purple", 6: "brown"}


def chest_type(chest: GimmickRecord) -> int:
    lead6, _, _, _ = chest.get_chest_header()
    return lead6[3]


def classify_chest(stage_stem: str, chest: GimmickRecord, boss_chest: GimmickRecord | None) -> str:
    """Chest colour as the game draws it, from the record's type byte."""
    if chest is boss_chest:
        return "boss"
    return CHEST_TYPE_CLASS.get(chest_type(chest), "brown")


def _upsert_drops(drops: List[ChestDrop], additions: List[Tuple[Tuple[int, int], int]], max_total: int) -> List[ChestDrop]:
    by_key: Dict[Tuple[int, int], ChestDrop] = {}
    ordered: List[ChestDrop] = []
    for d in drops:
        k = (d.item_type, d.item_id)
        if k in by_key:
            # Keep duplicate entry separate if vanilla intentionally duplicated (e.g. Ch1 Axe)
            ordered.append(d)
        else:
            by_key[k] = d
            ordered.append(d)

    for (itype, iid), w in additions:
        k = (itype, iid)
        if k in by_key:
            by_key[k].weight = max(by_key[k].weight, w)
        else:
            nd = ChestDrop(itype, iid, w)
            by_key[k] = nd
            ordered.append(nd)

    total = sum(d.weight for d in ordered)
    if total > max_total and total > 0:
        scale = max_total / total
        for d in ordered:
            d.weight = max(5, int(round(d.weight * scale)))
    return ordered


def _boost_boss_drop_weight(d: ChestDrop, is_hard: bool, drop_cfg: dict) -> int:
    """Apply Moderate QOL scaling to an existing Boss Chest drop."""
    w = d.weight
    t = d.item_type
    scale = float(drop_cfg.get("chase_scale", 1.0))

    # Boss Souls (type 6)
    if t == 6:
        target = int(drop_cfg.get("hard_boss_soul_weight", 160) if is_hard else drop_cfg.get("normal_boss_soul_weight", 145))
        return max(w, target)

    # Glyphs (type 9: Globus, Acerbatus, Luminatio)
    if t == 9:
        return max(w, int(round((80 if is_hard else 75) * scale)))

    # Weapons (3) and Guards/Armor (4)
    if t in (3, 4):
        if is_hard:
            if w <= 5:
                base = 35   # 0.5% -> 3.5% (7x)
            elif w <= 8:
                base = 40   # 0.8% -> 4.0% (5x)
            elif w <= 10:
                base = 45   # 1.0% -> 4.5% (4.5x)
            elif w <= 20:
                base = 50   # 2.0% -> 5.0% (2.5x)
            elif w <= 30:
                base = 55   # 3.0% -> 5.5%
            else:
                base = min(70, int(round(w * 1.4)))
            return max(w, int(round(base * scale)))
        else:
            if w <= 20:
                base = 50   # e.g. Retro Cloak 1.5% -> 5%, Ebisu 2% -> 5%
            elif w <= 40:
                base = 65   # e.g. Daikoku 4% -> 6.5%
            else:
                base = min(80, int(round(w * 1.4)))
            return max(w, int(round(base * scale)))

    # Everything else (subweapons, dark magic, spells, martial arts, consumables...) keeps its vanilla
    # weight: Hard+ / Legend never make a character's unique drops rarer.
    return w


def patch_stage_drops(ssd: SsdFile, stage_stem: str, cfg: dict, tier_level: int = 0) -> dict:
    """Boost Boss, Purple, Green and Blue chest tables on a Hard+ (tier 1) or Legend (tier 2) stage.

    Normal and Hard (tier 0) keep the vanilla tables untouched, brown and red chests are never
    touched. Each chest rolls once in 0..max(10000, sum of its own weights): a hit on its own list
    gives that item, anything past it falls through to the chest's pool (sub_823AA6D8).
    """
    ch_info = STAGE_CHAPTER.get(stage_stem)
    if ch_info is None:
        return {"skipped": True}
    chapter, is_hard = ch_info
    drop_cfg = cfg.get("drops", {})
    if not is_hard or tier_level < 1:
        return {"skipped": True, "reason": "vanilla_tables"}
    if tier_level >= 2:  # Legend: rarer gear chases get another lift
        drop_cfg = {**drop_cfg, "chase_scale": float(drop_cfg.get("chase_scale", 1.0)) * 1.25}

    boss_c = ssd.boss_chest(stage_stem)
    counts = {"boss": 0, "purple": 0, "green": 0, "blue": 0}

    for chest in ssd.chests():
        kind = classify_chest(stage_stem, chest, boss_c)
        drops = chest.get_chest_drops()

        if kind == "boss":
            # Ch1's boss chest lists Summon Spirit (7, 1, Alucard's dark magic) twice at 10%:
            # merge it here; keep_vanilla_floors puts the combined 20% back.
            seen_keys = set()
            deduped: List[ChestDrop] = []
            for d in drops:
                k = (d.item_type, d.item_id)
                if k in seen_keys and d.item_type == 7:
                    continue
                seen_keys.add(k)
                deduped.append(ChestDrop(d.item_type, d.item_id, _boost_boss_drop_weight(d, is_hard, drop_cfg)))

            # Inject Charlotte-only (item_type=8) rare/boss spell drops for this chapter
            for (itype, iid), w in BOSS_CHARLOTTE_SPELLS.get((chapter, is_hard), []):
                if (itype, iid) not in seen_keys:
                    seen_keys.add((itype, iid))
                    deduped.append(ChestDrop(itype, iid, w))

            # Reserve ~220 weight headroom on Hard Boss chests so Phase 5 (+1/+2 gear) can append cleanly!
            max_w = 680 if is_hard else 880
            tot = sum(d.weight for d in deduped)
            # Over budget: scale down here; keep_vanilla_floors() (run last) puts every vanilla
            # entry back to at least its vanilla weight and shrinks only the mod's boosts.
            if tot > max_w:
                s = max_w / tot
                for d in deduped:
                    d.weight = max(15, int(round(d.weight * s)))

            chest.set_chest_drops(deduped)
            counts["boss"] += 1

        elif kind == "purple":
            boosted: List[ChestDrop] = []
            for d in drops:
                nw = d.weight
                if d.item_type in (3, 4):
                    if nw <= 5:
                        nw = 20   # e.g. Ch11 mini-boss Fuma 0.3% -> 2.0%
                    elif nw <= 15:
                        nw = 35   # e.g. Ch10 Custos 1.0% -> 3.5%
                    elif nw <= 35:
                        nw = 55   # e.g. Bishamon 3.0% -> 5.5%
                elif d.item_type == 9:
                    nw = max(nw, 40 if nw <= 15 else 55)  # Acerbatus 1%->4%, Globus 3%->5.5%
                boosted.append(ChestDrop(d.item_type, d.item_id, nw))

            extras = PURPLE_EXTRAS.get((chapter, is_hard), [])
            boosted = _upsert_drops(boosted, extras, max_total=380 if is_hard else 320)
            chest.set_chest_drops(boosted)
            counts["purple"] += 1

        elif kind == "green":
            extras = GREEN_EXTRAS.get((chapter, is_hard), [])
            if extras:
                updated = _upsert_drops(drops, extras, max_total=240)
                chest.set_chest_drops(updated)
                counts["green"] += 1

        elif kind == "blue":
            extras = BLUE_EXTRAS[is_hard]
            updated = _upsert_drops(drops, extras, max_total=250)
            chest.set_chest_drops(updated)
            counts["blue"] += 1

    return counts


# Weight budgets (per mille) per chest colour on Hard+ / Legend. A chest rolls once in
# 0..max(1000, sum), so keeping the sum under 1000 means every entry's chance is its own weight.
TIER_BUDGETS = {"boss": 920, "purple": 440, "green": 240, "blue": 250}


def keep_vanilla_floors(ssd: SsdFile, vanilla: SsdFile, stage_stem: str, model=None,
                        max_pool_loss: float | None = None) -> dict:
    """Run last on a Hard+ / Legend stage: no vanilla chest entry may end up below its vanilla
    weight (unique drops such as subweapons, spells, souls, glyphs, martial arts and dark magic
    are character-specific, and the harder tiers must never make them rarer). Duplicate vanilla
    entries count together. If a chest goes over its budget, only the mod's additions and boosts
    (the part above the vanilla floor) are scaled down.

    With an item model (tools/chest_model.ItemModel of the built item tables) and max_pool_loss,
    the additions also shrink so that no character's random pool share falls more than
    max_pool_loss below vanilla Hard's (see _cap_pool_loss)."""
    boss_m, boss_v = ssd.boss_chest(stage_stem), vanilla.boss_chest(stage_stem)
    raised = 0
    rescaled = 0
    pool_capped = 0
    for chest, vchest in zip(ssd.chests(), vanilla.chests()):
        kind = classify_chest(stage_stem, chest, boss_m)
        assert kind == classify_chest(stage_stem, vchest, boss_v), f"chest order differs on {stage_stem}"
        remaining: Dict[Tuple[int, int], int] = {}
        for d in vchest.get_chest_drops():
            remaining[(d.item_type, d.item_id)] = remaining.get((d.item_type, d.item_id), 0) + d.weight
        drops = chest.get_chest_drops()
        floors = []
        for d in drops:
            k = (d.item_type, d.item_id)
            floor = remaining.pop(k, 0)
            floors.append(floor)
            if d.weight < floor:
                d.weight = floor
                raised += 1
        for (t, i), w in remaining.items():  # a vanilla entry that was dropped entirely
            drops.append(ChestDrop(t, i, w))
            floors.append(w)
            raised += 1
        budget = TIER_BUDGETS.get(kind)
        total = sum(d.weight for d in drops)
        if budget and total > budget:
            extra = sum(d.weight - f for d, f in zip(drops, floors))
            room = max(0, budget - sum(floors))
            if extra > 0:
                s = room / extra
                for d, f in zip(drops, floors):
                    if d.weight > f:
                        d.weight = f + max(0 if f else 5, int((d.weight - f) * s))
                rescaled += 1
        if model is not None and max_pool_loss is not None:
            _, _, pool_a, pool_b = vchest.get_chest_header()
            if _cap_pool_loss(drops, floors, vchest.get_chest_drops(), pool_a, pool_b, model,
                              max_pool_loss):
                pool_capped += 1
            drops = [d for d, f in zip(drops, floors) if d.weight > 0 or f > 0]
        assert sum(d.weight for d in drops) <= 1000, f"{kind} chest over 1000 on {stage_stem}"
        chest.set_chest_drops(drops)
    return {"vanilla_entries_raised": raised, "chests_rescaled": rescaled,
            "chests_pool_capped": pool_capped}


def _cap_pool_loss(drops: List[ChestDrop], floors: List[int], vanilla_drops: List[ChestDrop],
                   pool_a: int, pool_b: int, model, max_pool_loss: float) -> bool:
    """Each roll gives what the chest's own list leaves over to an even pick from the random pool
    the game adds for the opener's character (tools/chest_model.py). The mod's additions shrink
    that share, so every pool item gets rarer. While some character's pool share is below
    (1 - max_pool_loss) of vanilla Hard's, scale down only the additions that character can use
    (the part of each entry above its vanilla floor) until it is back at the limit; additions
    nobody affected can use keep their weight. Returns True if anything was scaled."""
    from chest_model import CHAR_IDS  # tools/ is on sys.path for build_mod.py

    target = 1.0 - max_pool_loss
    vanilla_share = {}
    for cid in CHAR_IDS:
        v_share, n = model.pool_share(vanilla_drops, pool_a, pool_b, cid)
        if n and v_share > 0:
            vanilla_share[cid] = v_share

    def ratio(cid: int) -> float:
        return model.pool_share(drops, pool_a, pool_b, cid)[0] / vanilla_share[cid]

    changed = False
    for _ in range(len(CHAR_IDS) + 1):
        bad = [cid for cid in vanilla_share if ratio(cid) < target - 1e-9]
        if not bad:
            break
        cid = min(bad, key=ratio)
        idx = [k for k, (d, f) in enumerate(zip(drops, floors))
               if d.weight > f and model.usable((d.item_type, d.item_id), cid)]
        base = {k: drops[k].weight - floors[k] for k in idx}
        lo, hi = 0.0, 1.0  # scale on this character's additions; 0 = vanilla share (ratio 1)
        for _ in range(30):
            mid = (lo + hi) / 2
            for k in idx:
                drops[k].weight = floors[k] + int(base[k] * mid)
            if ratio(cid) >= target - 1e-9:
                lo = mid
            else:
                hi = mid
        for k in idx:
            drops[k].weight = floors[k] + int(base[k] * lo)
        changed = True
    if not changed:
        return False

    # An addition scaled to 0 would vanish from the chest: keep 0.1% where the limit allows.
    def all_ok() -> bool:
        return all(ratio(c) >= target - 1e-9 for c in vanilla_share)

    for d, f in zip(drops, floors):
        if f == 0 and d.weight == 0:
            d.weight = 1
            if not all_ok():
                d.weight = 0
    return changed


def patch_enemy_params(raw_bytes: bytes, cfg: dict) -> Tuple[bytes, dict]:
    """
    Boost mob soul drop rates (u16[22]) and enemy item drop rates (u16[35], u16[36]) in EnemyParam*.dat.
    Never sets soul rate > 0 on bosses (vanilla rate == 0) so boss souls continue dropping via boss chests.
    """
    assert raw_bytes[:4] == b"ENEM"
    if not cfg.get("enemy_drops", {}).get("enabled", False):
        # EnemyParam is shared by every difficulty, so it stays vanilla: Normal and Hard play
        # exactly like the original game. Hard+ / Legend get their extra souls and luck in the
        # engine instead (mod_tiers.cpp, tier loot bonus).
        return raw_bytes, {"souls_patched": 0, "items_patched": 0, "vanilla": True}
    ver, count = struct.unpack(">II", raw_bytes[4:12])
    assert 12 + count * 96 == len(raw_bytes)
    buf = bytearray(raw_bytes)

    ecfg = cfg.get("enemy_drops", {})
    soul_rare = int(ecfg.get("soul_rare", 60))       # vanilla <= 10 (0.5%-1.0%) -> config (v3.0.5: 2.0%)
    soul_std = int(ecfg.get("soul_standard", 80))    # vanilla 11..25 (2.0%-2.5%) -> config (v3.0.5: 3.5%)
    soul_high = int(ecfg.get("soul_high", 90))       # vanilla 26..40 (3.0%-4.0%) -> config (v3.0.5: 5.0%)
    soul_top = int(ecfg.get("soul_top", 100))        # vanilla > 40 (5.0%) -> config (v3.0.5: 6.0%)
    item_rare = int(ecfg.get("item_rare", 50))       # vanilla <= 20 (1.0%-2.0%) -> 5.0%

    souls_patched = 0
    items_patched = 0

    for i in range(count):
        off = 12 + i * 96
        u16s = list(struct.unpack(">48H", buf[off : off + 96]))
        d1_type, d2_type, soul_type = u16s[14], u16s[16], u16s[18]
        s_rate, d1_rate, d2_rate = u16s[22], u16s[35], u16s[36]

        # Mob soul drop rate (u16[22])
        if soul_type == 6 and s_rate > 0:
            if s_rate <= 10:
                new_sr = soul_rare
            elif s_rate <= 25:
                new_sr = soul_std
            elif s_rate <= 40:
                new_sr = soul_high
            else:
                new_sr = max(s_rate, soul_top)
            u16s[22] = new_sr
            souls_patched += 1

        # Item Drop 1 rate (u16[35])
        if d1_type > 0 and d1_rate > 0:
            if d1_rate <= 20:
                u16s[35] = item_rare
            elif d1_rate <= 50:
                u16s[35] = min(100, d1_rate * 2)
            else:
                u16s[35] = min(150, int(round(d1_rate * 1.5)))
            items_patched += 1

        # Item Drop 2 rate (u16[36])
        if d2_type > 0 and d2_rate > 0:
            if d2_rate <= 20:
                u16s[36] = item_rare
            elif d2_rate <= 50:
                u16s[36] = min(100, d2_rate * 2)
            else:
                u16s[36] = min(150, int(round(d2_rate * 1.5)))
            items_patched += 1

        buf[off : off + 96] = struct.pack(">48H", *u16s)

    return bytes(buf), {"souls_patched": souls_patched, "items_patched": items_patched}
