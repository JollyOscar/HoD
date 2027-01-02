#!/usr/bin/env python3
"""
End-to-End Automated Verification Suite for Castlevania: Harmony of Despair
Unified 4-Tier Expansion Mod (Normal -> Hard -> Hard+ -> Legend).

Validates:
  - WEPN (145..164), GURD (250..281), and all 12 DLC TXRCs + pristine base textres_en.txrc ("Hard")
  - All 44 stage files (11 Normal, 11 Hard, 11 Hard+, 11 Legend) round-trip & weight caps
  - Normal-mode stats & placements 100% vanilla
  - Tiered gear gating: Normal and Hard get none, Hard+ gets Tier 0..1, Legend gets all 52 (+1/+2)
    items, checked on what each character can really roll (chest list + the game's random pool)
  - 5-star gear on Hard+ / Legend only in the chests that give it on vanilla Hard
  - Hard+ / Legend additions cost no character's random pool more than drops.max_pool_loss
  - All 122 Legend enemy promotions are 100% stage-native
  - All 6 EnemyParam*.dat soul/item boosts (bosses untouched)
  - dist/HoD_ModPack.zip manifest SHA-256 verification (including game_bin/harmonyrecomp.exe)
"""

from __future__ import annotations

import hashlib
import json
import re
import struct
import sys
import zipfile
from pathlib import Path

MOD_ROOT = Path(__file__).resolve().parents[2]
WORKSPACE = MOD_ROOT / "mod_workspace"
sys.path.insert(0, str(WORKSPACE))
sys.path.insert(0, str(WORKSPACE / "tools"))

from patchers.characters import (
    BASE_WEAPON_TLC,
    DARK_MAGIC_TUNING,
    DLC15_WEAPON_TLC,
    DLC16_WEAPON_TLC,
    MARIA_BEAST_TUNING,
    MARTIAL_ART_TUNING,
    SHANOA_GLYPH_TUNING,
    SOMA_SOUL_TUNING,
    SUBWEAPON_TUNING,
    WEAPON_STAT_OFFSETS,
    YOKO_SPIRIT_TUNING,
)
from patchers.charlotte import BOOK_OF_BINDING_ID, BOOK_OF_BINDING_PATCH, CHARLOTTE_SPELL_TUNING
from patchers.drops import STAGE_CHAPTER
from patchers.gear import (
    ALL_GUARDS,
    ALL_WEAPONS,
    CUSTOM_GUARDS,
    CUSTOM_WEAPONS,
    DLC02_HASH,
    DLC03_HASH,
    DLC04_HASH,
    DLC07_HASH,
    DLC15_HASH,
    DLC16_HASH,
    LANGS,
    LATE_GUARDS,
    LATE_WEAPONS,
    YAMATO_ID,
    _load_all_guard_records,
)
from patchers import late_gear, rafe_gear, sorin_gear
from patchers.ssd_editor import SsdFile
from txrc_tool import TxrcFile
from chest_model import CHAR_IDS, RAFE_ID, SORIN_ID, ItemModel, misplaced_five_stars

VB_BASE = MOD_ROOT / "vanilla_backup" / "base_data"
VB_DLC = MOD_ROOT / "vanilla_backup" / "dlc_data"
import hod_paths  # noqa: E402

if "--target" in sys.argv:  # verify_mod.py [--target stable|sandbox]; default follows HOD_TARGET (stable)
    hod_paths.set_target(sys.argv[sys.argv.index("--target") + 1])
TARGET = hod_paths.current_target()
GAME_BASE = hod_paths.game_base()
USER_DLC = hod_paths.user_dlc()
DIST_DIR = MOD_ROOT / "dist"
CFG = json.loads((WORKSPACE / "mod_config.json").read_text(encoding="utf-8"))
SORIN_ON = sorin_gear.enabled(CFG)
SORIN_KEYS = sorin_gear.item_keys()
N_SORIN_WEAPONS = len(sorin_gear.SORIN_WEAPONS)  # his ids hold blank records while he is off
N_SORIN_GUARDS = len(sorin_gear.SORIN_GUARDS)
RAFE_ON = rafe_gear.enabled(CFG)
RAFE_KEYS = rafe_gear.item_keys()
OWN_KEYS = SORIN_KEYS | RAFE_KEYS  # only one of the mod's own characters can use these
LAST_GUARD = (rafe_gear.RAFE_GUARDS if RAFE_ON else LATE_GUARDS)[-1]["id"]


def verify_tables_and_txrc():
    # 1. Verify WEPN DLC16 + 6-language TXRCs
    w16 = (USER_DLC / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat").read_bytes()
    magic, ver, cnt, sid, res = struct.unpack(">4s4I", w16[:20])
    assert magic == b"WEPN" and sid == 144 and sid + cnt == LATE_WEAPONS[-1]["id"] + 1
    assert len(w16) == 20 + cnt * 150
    for lang in LANGS:
        tx = TxrcFile.load(USER_DLC / DLC16_HASH / "data" / "text" / f"textres16_{lang}.txrc")
        assert len(tx.categories[0]) == cnt and len(tx.categories[1]) == cnt
        for i, spec in enumerate(CUSTOM_WEAPONS):
            rec = w16[20 + (i + 1) * 150 : 20 + (i + 2) * 150]
            nid, did = struct.unpack(">II", rec[56:64])
            atk, atk2 = struct.unpack(">HH", rec[28:32])
            price = struct.unpack(">I", rec[48:52])[0]
            rar = struct.unpack(">H", rec[144:146])[0]
            assert nid == did == i + 1
            assert tx.get(0, nid) == spec["name"]
            assert tx.get(1, did) == spec["desc"]
            assert atk == spec["atk"] and atk2 == spec["atk2"]
            assert price == 0 and rar == 5
            # Pool switch (u16[1]) off: custom gear never joins a chest's random pool.
            assert struct.unpack(">H", rec[2:4])[0] == 0, f"{spec['name']} is in a chest pool"

    # 2. Verify GURD DLC07 + 6-language TXRCs
    g07 = (USER_DLC / DLC07_HASH / "data" / "item" / "guardset_dlc07.dat").read_bytes()
    magic, ver, cnt, sid, res = struct.unpack(">4s4I", g07[:20])
    assert magic == b"GURD" and sid == 245 and sid + cnt == LAST_GUARD + 1
    assert len(g07) == 20 + cnt * 78
    for lang in LANGS:
        tx = TxrcFile.load(USER_DLC / DLC07_HASH / "data" / "text" / f"textres07_{lang}.txrc")
        assert len(tx.categories[2]) == cnt and len(tx.categories[3]) == cnt
        for spec in ALL_GUARDS:
            i = spec["id"] - 250
            rec = g07[20 + (i + 5) * 78 : 20 + (i + 6) * 78]
            nid, did = struct.unpack(">II", rec[0:8])
            price = struct.unpack(">I", rec[66:70])[0]
            rar = struct.unpack(">H", rec[72:74])[0]
            assert nid == did == i + 5
            assert tx.get(2, nid) == spec["name"]
            assert tx.get(3, did) == spec["desc"]
            assert price == 0 and rar == 5
            assert struct.unpack(">H", rec[10:12])[0] == 0, f"{spec['name']} is in a chest pool"

    # The shop stocks an item by its own flag, whatever the price: a copied flag sold it for 0 gold.
    for data, size, first, off in ((w16, 150, 1, 146), (g07, 78, 5, 74)):
        for i in range(first, (len(data) - 20) // size):
            assert struct.unpack_from(">H", data, 20 + i * size + off)[0] == 0, f"new item {i} ({size}-byte table) is in the shop"

    # 3. Verify Base textres_en.txrc keeps pristine "Hard" label (dynamic HUD shows active tier)
    tx_base = TxrcFile.load(GAME_BASE / "text" / "textres_en.txrc")
    assert tx_base.get(16, 103) == "Hard", f"Expected pristine 'Hard' UI label, got {tx_base.get(16, 103)!r}"
    # 4. The exe's list of base weapons (custom weapons attack as their base weapon) matches gear.py.
    core = (WORKSPACE / "recomp_build" / "pkg" / "src" / "src" / "custom_gear_core.h").read_text(encoding="utf-8")
    bases = [int(n) for n in re.findall(r"^\s+(\d+),\s+// 1\d\d ", core, re.M)]
    assert bases == [w["base_id"] for w in CUSTOM_WEAPONS], "custom_gear_core.h kBaseWeapon differs from gear.py base_id"
    late = re.search(r"kLateBaseWeapon\[\] = \{(.*?)\};", core, re.S).group(1)
    assert [int(n) for n in re.findall(r"^\s+(\d+),", late, re.M)] == [w["base_id"] for w in LATE_WEAPONS[1:]]
    assert f"kFirstLateWeapon = {LATE_WEAPONS[1]['id']};" in core
    print(
        f"[PASS] WEPN (145..{144 + len(CUSTOM_WEAPONS)}), GURD (250..{249 + len(CUSTOM_GUARDS)}, {LATE_GUARDS[0]['id']}..{LATE_GUARDS[-1]['id']}), "
        "12 DLC TXRCs, and pristine base textres_en.txrc verified."
    )


def verify_charlotte():
    # 1. Verify Book of Binding (weaponset.dat ID 122)
    w_base = (GAME_BASE / "player" / "weaponset.dat").read_bytes()
    magic, ver, cnt, sid, _ = struct.unpack(">4s4I", w_base[:20])
    assert magic == b"WEPN" and sid == 0 and len(w_base) == 20 + cnt * 150
    off = 20 + BOOK_OF_BINDING_ID * 150
    atk1, atk2 = struct.unpack_from(">HH", w_base, off + 28)
    bonus_int = struct.unpack_from(">h", w_base, off + 16)[0]
    bonus_mnd = struct.unpack_from(">h", w_base, off + 20)[0]
    assert (atk1, atk2) == (BOOK_OF_BINDING_PATCH["atk1"], BOOK_OF_BINDING_PATCH["atk2"])
    assert bonus_int == BOOK_OF_BINDING_PATCH["int"] and bonus_mnd == BOOK_OF_BINDING_PATCH["mnd"]

    # 2. Verify all 26 vanilla LERN spells across base learningset.dat + DLC04 learningset_dlc04.dat
    checked = 0
    for lp in (
        GAME_BASE / "player" / "learningset.dat",
        USER_DLC / DLC04_HASH / "data" / "item" / "learningset_dlc04.dat",
    ):
        raw = lp.read_bytes()
        m, v, c, s, _ = struct.unpack(">4s4I", raw[:20])
        assert m == b"LERN" and len(raw) == 20 + c * 58
        for i in range(c):
            sp_id = s + i
            name, _, (exp_a1, exp_a2, exp_mp) = CHARLOTTE_SPELL_TUNING[sp_id]
            ro = 20 + i * 58
            a1, a2 = struct.unpack_from(">hh", raw, ro + 28)
            mp = struct.unpack_from(">h", raw, ro + 36)[0]
            assert (a1, a2, mp) == (exp_a1, exp_a2, exp_mp), f"LERN[{sp_id}] {name} mismatch"
            checked += 1
    assert checked == 26
    print(
        f"[PASS] Charlotte Book of Binding ({atk1}->{atk2} ATK, +{bonus_int} INT/+{bonus_mnd} MND) "
        f"and all {checked} LERN spells verified."
    )


def verify_characters_vanilla():
    """character_tlc is off: every character table must be byte-identical to vanilla."""
    from patchers.characters import CHARACTER_TABLE_FILES

    def target_of(rel: str) -> Path:
        if rel.startswith("base_data/"):
            return GAME_BASE / rel[len("base_data/"):]
        return USER_DLC / rel[len("dlc_data/"):]

    rels = list(CHARACTER_TABLE_FILES) + [
        "base_data/player/weaponset.dat",
        "base_data/player/learningset.dat",
        f"dlc_data/{DLC04_HASH}/data/item/learningset_dlc04.dat",
    ]
    for rel in rels:
        van = (MOD_ROOT / "vanilla_backup" / rel).read_bytes()
        cur = target_of(rel).read_bytes()
        assert cur == van, f"{rel} differs from vanilla"
    # Pulse Blade (ID 144) is record 0 of weaponset_dlc16.dat, which also holds the custom weapons.
    w16 = (USER_DLC / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat").read_bytes()
    v16 = (VB_DLC / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat").read_bytes()
    assert w16[20:170] == v16[20:170], "Pulse Blade (weaponset_dlc16 ID 144) differs from vanilla"
    print(f"[PASS] Character stats vanilla: {len(rels)} tables byte-identical to vanilla, Pulse Blade vanilla.")


def verify_characters():
    # 1. Verify fixed weapons & Alucard Shield (base + DLC15 + DLC16)
    def check_wepn(path: Path, patches: dict):
        raw = path.read_bytes()
        m, v, cnt, sid, _ = struct.unpack(">4s4I", raw[:20])
        assert m == b"WEPN" and len(raw) == 20 + cnt * 150
        for wid, spec in patches.items():
            idx = wid - sid
            assert 0 <= idx < cnt
            off = 20 + idx * 150
            a1, a2 = struct.unpack_from(">HH", raw, off + 28)
            assert (a1, a2) == (spec["atk1"], spec["atk2"]), f"WEPN[{wid}] ATK mismatch: {(a1, a2)}"
            for sk, sv in spec.get("stats", {}).items():
                actual = struct.unpack_from(">h", raw, off + WEAPON_STAT_OFFSETS[sk])[0]
                assert actual == sv, f"WEPN[{wid}] {sk} mismatch: {actual} != {sv}"
        return len(patches)

    n_weps = 0
    n_weps += check_wepn(GAME_BASE / "player" / "weaponset.dat", BASE_WEAPON_TLC)
    n_weps += check_wepn(USER_DLC / DLC15_HASH / "data" / "item" / "weaponset_dlc15.dat", DLC15_WEAPON_TLC)
    n_weps += check_wepn(USER_DLC / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat", DLC16_WEAPON_TLC)

    # 2. Verify skill tables (DKMG, SPRT, BST4, GLYP, SWPN, SOUL)
    def check_table(paths, magic_exp, rec_size, a1_off, a2_off, mp_off, tuning):
        seen = 0
        for p in paths:
            raw = p.read_bytes()
            m, v, cnt, sid, _ = struct.unpack(">4s4I", raw[:20])
            assert m == magic_exp and len(raw) == 20 + cnt * rec_size
            for i in range(cnt):
                rid = sid + i
                if rid not in tuning:
                    continue
                name, _, (ea1, ea2, emp) = tuning[rid]
                off = 20 + i * rec_size
                a1 = struct.unpack_from(">h", raw, off + a1_off)[0]
                a2 = struct.unpack_from(">h", raw, off + a2_off)[0]
                mp = struct.unpack_from(">h", raw, off + mp_off)[0]
                assert (a1, a2, mp) == (ea1, ea2, emp), f"{magic_exp.decode()}[{rid}] {name} mismatch"
                seen += 1
        assert seen == len(tuning), f"{magic_exp.decode()}: verified {seen} != {len(tuning)}"
        return seen

    n_dk = check_table([GAME_BASE / "player" / "darkmagicset.dat"], b"DKMG", 62, 28, 30, 36, DARK_MAGIC_TUNING)
    n_sp = check_table([GAME_BASE / "player" / "spiritset.dat"], b"SPRT", 62, 28, 30, 36, YOKO_SPIRIT_TUNING)
    n_b4 = check_table([GAME_BASE / "player" / "beast4set.dat"], b"BST4", 62, 28, 30, 36, MARIA_BEAST_TUNING)
    n_gl = check_table(
        [
            GAME_BASE / "player" / "glyphset.dat",
            USER_DLC / DLC02_HASH / "data" / "item" / "glyphset_dlc02.dat",
            USER_DLC / DLC03_HASH / "data" / "item" / "glyphset_dlc03.dat",
            USER_DLC / DLC07_HASH / "data" / "item" / "glyphset_dlc07.dat",
        ],
        b"GLYP", 62, 28, 30, 36, SHANOA_GLYPH_TUNING,
    )
    n_sw = check_table(
        [
            GAME_BASE / "player" / "subweaponset.dat",
            USER_DLC / DLC02_HASH / "data" / "item" / "subweaponset_dlc02.dat",
            USER_DLC / DLC04_HASH / "data" / "item" / "subweaponset_dlc04.dat",
            USER_DLC / DLC16_HASH / "data" / "item" / "subweaponset_dlc16.dat",
        ],
        b"SWPN", 70, 10, 12, 16, SUBWEAPON_TUNING,
    )
    n_so = check_table([GAME_BASE / "player" / "soulset.dat"], b"SOUL", 60, 34, 36, 42, SOMA_SOUL_TUNING)

    # 3. Verify Martial Arts (MART 60B)
    raw_ma = (GAME_BASE / "player" / "martialartsset.dat").read_bytes()
    m, v, cnt, sid, _ = struct.unpack(">4s4I", raw_ma[:20])
    assert m == b"MART" and len(raw_ma) == 20 + cnt * 60
    n_ma = 0
    for i in range(cnt):
        rid = sid + i
        if rid not in MARTIAL_ART_TUNING:
            continue
        name, _, (epct, emp) = MARTIAL_ART_TUNING[rid]
        off = 20 + i * 60
        pct = struct.unpack_from(">h", raw_ma, off + 28)[0]
        mp = struct.unpack_from(">h", raw_ma, off + 34)[0]
        assert (pct, mp) == (epct, emp), f"MART[{rid}] {name} mismatch"
        n_ma += 1
    assert n_ma == len(MARTIAL_ART_TUNING)

    print(
        f"[PASS] All-Character TLC verified: {n_weps} weapons/shield, {n_dk} DKMG, {n_sp} SPRT, "
        f"{n_b4} BST4, {n_gl} GLYP, {n_sw} SWPN, {n_ma} MART, {n_so} SOUL."
    )


def verify_stages():
    wep_tier = {w["id"]: w["min_tier"] for w in ALL_WEAPONS}
    grd_tier = {g["id"]: g["min_tier"] for g in ALL_GUARDS}
    wep_max = {w["id"]: w.get("max_tier", 2) for w in ALL_WEAPONS}  # 1 = Hard+ only
    grd_max = {g["id"]: g.get("max_tier", 2) for g in ALL_GUARDS}

    seen_by_tier = {0: set(), 1: set(), 2: set()}
    promoted_by_tier = {0: 0, 1: 0, 2: 0}

    sources = []
    for p in sorted((VB_BASE / "stage").glob("stage00_*_set*.dat")):
        sources.append((p, GAME_BASE / p.relative_to(VB_BASE)))
    for p in sorted(VB_DLC.rglob("stage00_*_set*.dat")):
        sources.append((p, USER_DLC / p.relative_to(VB_DLC)))

    assert len(sources) == 22
    total_checked = 0
    # What each chest really gives each character: its own list plus the random pool the game
    # builds from the item tables (tools/chest_model.py). Custom gear must not reach Normal or
    # Hard through either, and the tiers' additions may shrink a character's pool share by at
    # most drops.max_pool_loss.
    model = ItemModel.from_install(GAME_BASE, USER_DLC)
    cfg = json.loads((WORKSPACE / "mod_config.json").read_text(encoding="utf-8"))
    max_pool_loss = float(cfg.get("drops", {}).get("max_pool_loss", 0.10))
    custom_keys = ({(3, w["id"]) for w in ALL_WEAPONS} | {(4, g["id"]) for g in ALL_GUARDS}
                   | set(sorin_gear.tier_gear()) | set(rafe_gear.tier_gear()))
    rolls_checked = 0
    pool_checked = 0
    worst_pool_ratio = 1.0

    def no_custom_in_rolls(ssd, fname):
        nonlocal rolls_checked
        for c in ssd.chests():
            _, _, pa, pb = c.get_chest_header()
            for cid in [*CHAR_IDS, SORIN_ID, RAFE_ID]:
                leaked = custom_keys & set(model.roll(c.get_chest_drops(), pa, pb, cid))
                assert not leaked, f"Custom gear {sorted(leaked)} in a {fname} chest roll (char {cid})"
                rolls_checked += 1

    floors_checked = 0
    for vb_p, dst_p in sources:
        stem = vb_p.stem
        ch, is_hard = STAGE_CHAPTER[stem]
        vb_ssd = SsdFile.load(vb_p)

        if not is_hard:
            cur_ssd = SsdFile.load(dst_p)
            assert cur_ssd.to_bytes() == dst_p.read_bytes(), f"Round-trip mismatch on {dst_p.name}"
            assert dst_p.read_bytes() == vb_p.read_bytes(), f"Normal stage differs from vanilla: {stem}"
            assert cur_ssd.multipliers == vb_ssd.multipliers, f"Normal multipliers changed on {stem}!"
            assert cur_ssd.enemies == vb_ssd.enemies, f"Normal enemies changed on {stem}!"
            bc = cur_ssd.boss_chest(stem)
            assert bc is not None
            no_custom_in_rolls(cur_ssd, dst_p.name)
            for c in cur_ssd.chests():
                drops = c.get_chest_drops()
                tot = sum(d.weight for d in drops)
                assert tot <= 1000
                if c is bc:
                    assert tot <= 950
                for d in drops:
                    assert not (d.item_type == 3 and d.item_id >= 145), f"Custom weapon leaked into Normal {stem}"
                    assert not (d.item_type == 4 and d.item_id >= 250), f"Custom guard leaked into Normal {stem}"
                    if d.item_type == 5:
                        assert 0 <= d.item_id <= 19, f"Out-of-range SWPN {d.item_id} in Normal {stem}"
                    elif d.item_type == 7:
                        assert 0 <= d.item_id <= 4, f"Out-of-range DKMG {d.item_id} in Normal {stem}"
                    elif d.item_type == 8:
                        assert 0 <= d.item_id <= 25, f"Out-of-range LERN {d.item_id} in Normal {stem}"
                    elif d.item_type == 9:
                        assert 0 <= d.item_id <= 7, f"Out-of-range GLYP {d.item_id} in Normal {stem}"
                    elif d.item_type == 12:
                        assert 0 <= d.item_id <= 10, f"Out-of-range MART {d.item_id} in Normal {stem}"
                    elif d.item_type == 13:
                        assert 0 <= d.item_id <= 63, f"Out-of-range USEI {d.item_id} in Normal {stem}"
            total_checked += 1
        else:
            prefix = stem[: -len("_set_hard")]
            native_pool = {e.codename for e in vb_ssd.enemies}
            tier_specs = [
                (0, f"{prefix}_set_hard.dat"),
                (1, f"{prefix}_set_hardplus.dat"),
                (2, f"{prefix}_set_legend.dat"),
            ]
            mults_mob_hp = []
            mults_mob_atk = []
            mults_boss_hp = []
            for t_lvl, fname in tier_specs:
                cur_p = dst_p.parent / fname
                assert cur_p.exists(), f"Missing tier stage file: {cur_p}"
                cur_ssd = SsdFile.load(cur_p)
                assert cur_ssd.to_bytes() == cur_p.read_bytes(), f"Round-trip mismatch on {fname}"
                mults_mob_hp.append(cur_ssd.multipliers[0])
                mults_mob_atk.append(cur_ssd.multipliers[1])
                mults_boss_hp.append(cur_ssd.multipliers[3])

                assert len(cur_ssd.enemies) == len(vb_ssd.enemies)
                for e_old, e_new in zip(vb_ssd.enemies, cur_ssd.enemies):
                    assert e_new.codename in native_pool, f"Non-native enemy {e_new.codename} in {fname}!"
                    if e_new.codename != e_old.codename:
                        promoted_by_tier[t_lvl] += 1

                if t_lvl == 0:
                    # Hard (tier 0) is the vanilla file, byte for byte (stats, chests, enemies).
                    assert cur_p.read_bytes() == vb_p.read_bytes(), f"Hard (Tier 0) differs from vanilla: {fname}"
                    no_custom_in_rolls(cur_ssd, fname)
                else:
                    for vc, c in zip(vb_ssd.chests(), cur_ssd.chests()):
                        _, _, pa, pb = vc.get_chest_header()
                        for cid in CHAR_IDS:
                            v_share, n = model.pool_share(vc.get_chest_drops(), pa, pb, cid)
                            if not n or v_share <= 0:
                                continue
                            m_share, _ = model.pool_share(c.get_chest_drops(), pa, pb, cid)
                            ratio = m_share / v_share
                            worst_pool_ratio = min(worst_pool_ratio, ratio)
                            assert ratio >= 1.0 - max_pool_loss - 1e-6, (
                                f"{fname}: char {cid}'s random pool share {m_share / 10:.1f}% vs Hard "
                                f"{v_share / 10:.1f}% (more than {max_pool_loss:.0%} rarer)"
                            )
                            pool_checked += 1

                bc = cur_ssd.boss_chest(stem)
                assert bc is not None
                if t_lvl >= 1:
                    # Drops are character-specific and the tiers exist to help with the harder curve:
                    # no vanilla entry (subweapons, spells, souls, glyphs, martial arts...) may be rarer
                    # on Hard+ / Legend than on Hard. Duplicate vanilla entries count together.
                    for vc, c in zip(vb_ssd.chests(), cur_ssd.chests()):
                        van, cur = {}, {}
                        for d in vc.get_chest_drops():
                            van[(d.item_type, d.item_id)] = van.get((d.item_type, d.item_id), 0) + d.weight
                        for d in c.get_chest_drops():
                            cur[(d.item_type, d.item_id)] = cur.get((d.item_type, d.item_id), 0) + d.weight
                        for k, w in van.items():
                            assert cur.get(k, 0) >= w, (
                                f"Vanilla drop {k} is rarer on {fname} ({cur.get(k, 0)}) than on Hard ({w})"
                            )
                            floors_checked += 1
                for c in cur_ssd.chests():
                    drops = c.get_chest_drops()
                    # The limit is per character: the game rolls only what the opener can use.
                    most, cid = model.fullest_list(drops)
                    assert most <= 1000, f"Chest weight > 1000 for character {cid} on {fname}: {most}"
                    if c is bc:
                        shared = sum(d.weight for d in drops if (d.item_type, d.item_id) not in OWN_KEYS)
                        assert shared <= 950, f"Boss chest weight > 950 on {fname}: {shared}"
                    for d in drops:
                        if (d.item_type, d.item_id) in RAFE_KEYS:
                            assert RAFE_ON and c is bc, f"Rafe's gear in {fname}"  # see verify_rafe
                            continue
                        if (d.item_type, d.item_id) in SORIN_KEYS:
                            assert SORIN_ON and c is bc, f"Sorin's gear in {fname}"  # see verify_sorin
                            continue
                        if d.item_type == 3 and d.item_id >= 145:
                            assert d.item_id in wep_tier
                            assert wep_tier[d.item_id] <= t_lvl <= wep_max[d.item_id], (
                                f"Weapon {d.item_id} (min_tier={wep_tier[d.item_id]}, max_tier={wep_max[d.item_id]}) "
                                f"leaked into tier {t_lvl} ({fname})"
                            )
                            seen_by_tier[t_lvl].add(("W", d.item_id))
                        elif d.item_type == 4 and d.item_id >= 250:
                            assert d.item_id in grd_tier
                            assert grd_tier[d.item_id] <= t_lvl <= grd_max[d.item_id], (
                                f"Guard {d.item_id} (min_tier={grd_tier[d.item_id]}, max_tier={grd_max[d.item_id]}) "
                                f"leaked into tier {t_lvl} ({fname})"
                            )
                            seen_by_tier[t_lvl].add(("G", d.item_id))
                        elif d.item_type == 5:
                            assert 0 <= d.item_id <= 19, f"Out-of-range SWPN {d.item_id} in {fname}"
                        elif d.item_type == 7:
                            assert 0 <= d.item_id <= 4, f"Out-of-range DKMG {d.item_id} in {fname}"
                        elif d.item_type == 8:
                            assert 0 <= d.item_id <= 25, f"Out-of-range Charlotte LERN spell {d.item_id} in {fname}"
                        elif d.item_type == 9:
                            assert 0 <= d.item_id <= 7, f"Out-of-range GLYP {d.item_id} in {fname}"
                        elif d.item_type == 12:
                            assert 0 <= d.item_id <= 10, f"Out-of-range MART {d.item_id} in {fname}"
                        elif d.item_type == 13:
                            assert 0 <= d.item_id <= 63, f"Out-of-range USEI {d.item_id} in {fname}"
                total_checked += 1

            assert mults_mob_hp[0] < mults_mob_hp[1] < mults_mob_hp[2], (
                f"Mob HP scaling not strictly increasing across tiers on Ch{ch}: {mults_mob_hp}"
            )
            assert mults_mob_atk[0] < mults_mob_atk[1] < mults_mob_atk[2], (
                f"Mob ATK scaling not strictly increasing across tiers on Ch{ch}: {mults_mob_atk}"
            )
            assert mults_boss_hp[0] < mults_boss_hp[1] < mults_boss_hp[2], (
                f"Boss HP scaling not strictly increasing across tiers on Ch{ch}: {mults_boss_hp}"
            )

    assert total_checked == 44
    exp_t0 = set()  # Hard is vanilla: no custom gear
    exp_t1 = {("W", w["id"]) for w in ALL_WEAPONS if w["min_tier"] <= 1 and w["drops"]} | {
        ("G", g["id"]) for g in ALL_GUARDS if g["min_tier"] <= 1
    }
    exp_t2 = {("W", w["id"]) for w in ALL_WEAPONS if w["drops"] and w.get("max_tier", 2) >= 2} | {
        ("G", g["id"]) for g in ALL_GUARDS if g.get("max_tier", 2) >= 2
    }
    assert seen_by_tier[0] == exp_t0, f"Tier 0 mismatch: {seen_by_tier[0] ^ exp_t0}"
    assert seen_by_tier[1] == exp_t1, f"Tier 1 mismatch: {seen_by_tier[1] ^ exp_t1}"
    assert seen_by_tier[2] == exp_t2, f"Tier 2 mismatch: {seen_by_tier[2] ^ exp_t2}"
    assert promoted_by_tier[0] == 0 and promoted_by_tier[1] == 0 and promoted_by_tier[2] == 122
    print(
        f"[PASS] All 44 stage files verified: Normal and Hard byte-identical to vanilla, "
        f"Hard+ ({len(exp_t1)} custom), Legend ({len(exp_t2)} custom + 122 stage-native elite remixes); "
        f"{floors_checked} vanilla drops on Hard+/Legend at least as common as on Hard; "
        f"{rolls_checked} Normal/Hard chest rolls (list + random pool, per character) without custom gear; "
        f"{pool_checked} Hard+/Legend random pools within {max_pool_loss:.0%} of Hard "
        f"(worst {1 - worst_pool_ratio:.1%} rarer)."
    )


def verify_five_star_chests():
    """5-star gear on Hard+ and Legend only in the chests that give it (or the item it is made from) on vanilla Hard."""
    model = ItemModel.from_install(GAME_BASE, USER_DLC)
    five = set()
    for path in [*(GAME_BASE / "player").glob("*.dat"), *USER_DLC.glob("*/data/item/*.dat")]:
        raw = path.read_bytes()
        kind = {b"WEPN": (3, 144), b"GURD": (4, 72)}.get(raw[:4])  # item type, offset of the stars
        if kind is None:
            continue
        count, start = struct.unpack_from(">II", raw, 8)
        size = (len(raw) - 20) // max(count, 1)
        five |= {(kind[0], start + i) for i in range(count)
                 if struct.unpack_from(">H", raw, 20 + i * size + kind[1])[0] == 5}
    five -= OWN_KEYS  # their gear has no vanilla chest, see verify_sorin and verify_rafe
    base_of = {(3, w["id"]): (3, w["base_id"]) for w in ALL_WEAPONS} | {(4, g["id"]): (4, g["base_id"]) for g in ALL_GUARDS}
    assert {k for k in base_of if k not in five} == set(), "custom gear that is not 5-star"

    def chests(path):
        return [(c.get_chest_drops(), *c.get_chest_header()[2:]) for c in SsdFile.load(path).chests()]

    sources = [(p, GAME_BASE / p.relative_to(VB_BASE)) for p in (VB_BASE / "stage").glob("stage00_*_set_hard.dat")]
    sources += [(p, USER_DLC / p.relative_to(VB_DLC)) for p in VB_DLC.rglob("stage00_*_set_hard.dat")]
    assert len(sources) == 11
    vanilla = {p.stem: chests(p) for p, _ in sources}
    # Not on vanilla Hard: the Retro Cloak keeps its vanilla Normal chest, the Ch10 boss
    allowed = {("stage00_10_set_hard", (4, 243))}
    entries = 0
    for suffix in ("_set_hardplus", "_set_legend"):
        tier = {p.stem: chests(dst.with_name(p.stem[: -len("_set_hard")] + suffix + ".dat")) for p, dst in sources}
        wrong = misplaced_five_stars(model, vanilla, tier, five, base_of, allowed)
        assert not wrong, f"5-star gear outside its vanilla Hard chests on {suffix[5:]} (stage, chest, item): {wrong}"
        entries += sum((d.item_type, d.item_id) in five for cs in tier.values() for c in cs for d in c[0])
    print(f"[PASS] 5-star gear on Hard+/Legend: all {entries} chest entries are in chests that give the item, "
          f"or the one it is made from, on vanilla Hard")


def verify_late_gear():
    """The weapons after Sorin's ids. Yamato: 10% above Muramasa +2, Soma, Alucard and Sorin only, own graphic bytes and icon cell."""
    raw = (USER_DLC / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat").read_bytes()
    first = struct.unpack_from(">I", raw, 12)[0]

    def record(wid):
        return raw[20 + (wid - first) * 150:][:150]

    header = (WORKSPACE / "recomp_build/pkg/src/src/yamato_id.h").read_text()
    assert f"kYamatoWeaponId = {YAMATO_ID}u;" in header, "yamato_id.h and gear.py disagree"
    taken = set(range(first)) | {w["id"] for w in ALL_WEAPONS} | (
        {w["id"] for w in sorin_gear.SORIN_WEAPONS} if SORIN_ON else set()) | (
        {w["id"] for w in rafe_gear.RAFE_WEAPONS} if RAFE_ON else set())
    for wid in range(first + 1, YAMATO_ID):  # nobody can hold a blank record, no chest gives it
        if wid not in taken:
            rec = record(wid)
            assert rec[52:56] == b"\0" * 4 and struct.unpack_from(">hH", rec) == (99, 0), f"weapon {wid} is not blank"
    yamato, muramasa2 = record(YAMATO_ID), record(162)
    for off in (*range(14, 24, 2), 28, 30):  # STR INT CON MND LCK, ATK ATK2
        base, new = (struct.unpack_from(">h", r, off)[0] for r in (muramasa2, yamato))
        assert new == (base * 11 + 5) // 10, f"Yamato +{off}: {new}, Muramasa +2 has {base}"
    model = ItemModel.from_install(GAME_BASE, USER_DLC)
    for spec in LATE_WEAPONS:
        rec = record(spec["id"])
        assert model.raw_mask[(3, spec["id"])] == spec.get("char_mask", model.raw_mask[(3, spec["base_id"])])
        assert rec[2:4] == bytes(2), f"{spec['name']} is in a chest pool"
        for lang in LANGS:
            tx = TxrcFile.load(USER_DLC / DLC16_HASH / "data" / "text" / f"textres16_{lang}.txrc")
            nid, did = struct.unpack_from(">II", rec, 56)
            assert tx.get(0, nid) == spec["name"] and tx.get(1, did) == spec["desc"]
        if "gfx" not in spec:  # looks like the weapon it is made from
            continue
        for char in range(16):  # its own sprite files for the characters who can use it, nobody else's changed
            own = spec["char_mask"] >> char & 1
            off = late_gear.GFX_OFF + 4 * char + 3
            assert rec[off] == ((spec["sorin_gfx"] if char + 1 == SORIN_ID else spec["gfx"]) if own else muramasa2[off]), f"{spec['name']}: graphic byte {char}"
        assert struct.unpack_from(">H", rec, late_gear.ICON_OFF)[0] == spec["icon"]
    vanilla_guards = _load_all_guard_records(MOD_ROOT / "vanilla_backup")
    raw = (USER_DLC / DLC07_HASH / "data" / "item" / "guardset_dlc07.dat").read_bytes()
    first = struct.unpack_from(">I", raw, 12)[0]
    for spec in ALL_GUARDS:
        if "res_scale" in spec:  # every resistance of the base item, multiplied
            base = struct.unpack_from(">11h", vanilla_guards[spec["base_id"]], 20)
            got = struct.unpack_from(">11h", raw, 20 + (spec["id"] - first) * 78 + 20)
            assert any(base) and got == tuple(v * spec["res_scale"] for v in base), f"{spec['name']}: resistances {got}, base {base}"
    # Its pictures are made by the exe from the Muramasa's files: the numbers there match both records
    look = (WORKSPACE / "recomp_build/pkg/src/src/yamato_look_core.h").read_text(encoding="utf-8")
    gfx = lambda rec, char: rec[late_gear.GFX_OFF + 4 * (char - 1) + 3]
    u16 = lambda rec, off: struct.unpack_from(">H", rec, off)[0]
    for name, value in (("kGraphic", f"0x{gfx(yamato, 1):02X}"), ("kSomaGraphic", f"0x{gfx(muramasa2, 1):02X}"),
                        ("kAlucardGraphic", f"0x{gfx(muramasa2, 2):02X}"), ("kAlucardFirstRow", u16(yamato, 66)),
                        ("kIconCell", u16(yamato, late_gear.ICON_OFF)),
                        ("kMuramasaIconCell", u16(muramasa2, late_gear.ICON_OFF))):
        assert f" {name} = {value}u;" in look, f"yamato_look_core.h: {name} should be {value}"
    cpp = (WORKSPACE / "recomp_build/pkg/src/src/special_items.cpp").read_text(encoding="utf-8")
    # its name keeps the blue outline, it shows as 6 stars, for the characters who can use it
    assert f"{{3, harmony::kYamatoWeaponId, 6, {LATE_WEAPONS[0]['char_mask']:#x}u}}" in cpp
    drops = (WORKSPACE / "recomp_build/pkg/src/src/rush_loot_core.h").read_text(encoding="utf-8")
    assert f"{{3, kYamatoWeaponId, {LATE_WEAPONS[0]['char_mask']:#x}u, 11, 3, 50}}" in drops, "Yamato: not 0.5% on Legend"
    print("[PASS] Yamato: Muramasa +2 stats x1.1, Soma, Alucard and Sorin only, own graphic bytes and icon cell, text in 6 languages (its pictures are made by the exe)")


def verify_skill_levels():
    """Levels 10 to 15 (skill_levels_core.h): every skill that hits goes there, except the two that heal, and the souls
    listed as passive are exactly those without an attack."""
    core = (WORKSPACE / "recomp_build/pkg/src/src/skill_levels_core.h").read_text(encoding="utf-8")
    passive = {int(n) for n in re.findall(r"\d+", re.search(r"kPassiveSouls\[\] = \{(.*?)\};", core, re.S).group(1))}
    layout = {b"SOUL": (60, 34), b"SWPN": (70, 10), b"LERN": (58, 28), b"DKMG": (62, 28), b"GLYP": (62, 28), b"SPRT": (62, 28), b"BST4": (62, 28)}
    attack = {m: set() for m in layout}
    total = {m: 0 for m in layout}
    vb = MOD_ROOT / "vanilla_backup"
    for path in [*(vb / "base_data" / "player").glob("*.dat"), *(vb / "dlc_data").glob("*/data/item/*.dat")]:
        raw = path.read_bytes()
        if raw[:4] not in layout:
            continue
        size, at = layout[raw[:4]]
        count, start = struct.unpack_from(">II", raw, 8)
        total[raw[:4]] += count
        for i in range(count):
            rec = 20 + i * size
            low, high = struct.unpack_from(">hh", raw, rec + at)
            soul_kind = struct.unpack_from(">H", raw, rec + 12)[0] if raw[:4] == b"SOUL" else 1
            if high > low >= 0 and soul_kind in (1, 5, 9, 14):  # the kinds that attack
                attack[raw[:4]].add(start + i)
    assert set(range(total[b"SOUL"])) - attack[b"SOUL"] == passive, (
        f"skill_levels_core.h: passive souls differ: {set(range(total[b'SOUL'])) - attack[b'SOUL'] ^ passive}")
    want = {b"SWPN": set(range(20)), b"LERN": set(range(26)) - {2}, b"DKMG": {1, 2, 3, 4}, b"GLYP": set(range(8)) - {4},
            b"SPRT": {0, 1, 2}, b"BST4": {0, 1, 2, 4}}  # and Dark Metamorphosis, which only heals
    assert {m: attack[m] for m in want} == want, f"skills that hit: {attack}"
    print(f"[PASS] Skill levels 10 to 15: {sum(map(len, attack.values()))} skills that hit, {len(passive)} passive souls stay at nine copies.")


def verify_rafe():
    """Rafe's gear: records and text as specified, usable by nobody else, nobody else's chests changed by it, his own
    items obtainable on the tiers they belong to. Off: his weapon ids are blank (verify_late_gear) and nothing names him."""
    R = rafe_gear
    roster = (GAME_BASE / "player" / "player_default.def").read_bytes()
    from patchers.sorin import record_id, split_records
    mine = [r for r in split_records(roster) if record_id(r) == RAFE_ID]
    tables = ((DLC16_HASH, "16", "weaponset", 150, (0, 1), R.RAFE_WEAPONS, 56, 52, 2), (DLC07_HASH, "07", "guardset", 78, (2, 3), R.RAFE_GUARDS, 0, 16, 10))
    if not RAFE_ON:
        assert not mine and not any(p.name == "dllRafe.dll" for p in (GAME_BASE / "player_dll").glob("*")), "Rafe is off but in the roster"
        for pkg, num, *_ in tables:
            for lang in LANGS:
                tx = TxrcFile.load(USER_DLC / pkg / "data" / "text" / f"textres{num}_{lang}.txrc")
                assert not {R.FULL_NAME, *(s["name"] for s in R.RAFE_WEAPONS + R.RAFE_GUARDS)} & {t for c in tx.categories for t in c}
        print("[SKIP] Rafe is off (mod_config.json rafe.enabled); nothing of him was built")
        return
    assert len(mine) == 1 and struct.unpack_from(">15I", mine[0], 44) == R.STARTING_GIDS and struct.unpack_from(">3I", mine[0], 4) == R.TEXT_IDS
    for pkg, num, table, size, cats, specs, name_off, mask_off, switch_off in tables:
        raw = (USER_DLC / pkg / "data" / "item" / f"{table}_dlc{num}.dat").read_bytes()
        sid = struct.unpack_from(">I", raw, 12)[0]
        for lang in LANGS:
            tx = TxrcFile.load(USER_DLC / pkg / "data" / "text" / f"textres{num}_{lang}.txrc")
            if num == "16":
                assert tuple(tx.get(c, R.TEXT_INDEX) for c in R.TEXT_CATS) == (R.FULL_NAME, R.BIO, R.SHORT_NAME)
            for spec in specs:
                rec = raw[20 + (spec["id"] - sid) * size:][:size]
                nid, did = struct.unpack_from(">II", rec, name_off)
                assert tx.get(cats[0], nid) == spec["name"] and tx.get(cats[1], did) == spec["desc"]
                assert len(spec["name"]) <= 22 and all(len(x) <= 36 for x in spec["desc"].split("\n"))
                assert struct.unpack_from(">I", rec, mask_off)[0] == R.RAFE_BIT, spec["name"]
                switch = struct.unpack_from(">H", rec, switch_off)[0]
                assert bool(switch) == (spec.get("pool") is not None) and not (switch and "min_tier" in spec), spec["name"]

    src = WORKSPACE / "recomp_build/pkg/src/src"
    text_h = (src / "rafe_text.h").read_text(encoding="utf-8")  # his texts once more, for players without the Fuma DLC
    for name, value in (("kFullName", R.FULL_NAME), ("kShortName", R.SHORT_NAME), ("kBio", R.BIO)):
        code = re.search(rf"{name} =(.*?);\n", text_h, re.S).group(1)
        assert "".join(re.findall(r'"(.*?)"', code)).replace("\\n", "\n") == value, f"rafe_text.h: {name} differs"
    core = (src / "custom_gear_core.h").read_text(encoding="utf-8")
    assert f"kFirstWhip = {R.FIRST_WEAPON}, kWhips = {len(R.RAFE_WEAPONS)}, kBaseWhip = {R.BASE_WHIP};" in core, "custom_gear_core.h: his whips"

    stages = {p.stem for root in (VB_BASE, VB_DLC) for p in root.rglob("stage*_set_hard.dat")}
    for spec in R.RAFE_WEAPONS + R.RAFE_GUARDS:
        assert {s for s, _ in spec.get("drops", ())} <= stages, f"{spec['name']} is placed in a stage that doesn't exist"
    model = ItemModel.from_install(GAME_BASE, USER_DLC)
    assert not any(model.usable(k, c) for k in RAFE_KEYS for c in (*CHAR_IDS, SORIN_ID))
    assert all(model.usable(k, RAFE_ID) for k in RAFE_KEYS)
    others = [k for k in model.raw_mask if model.usable(k, RAFE_ID) and k not in RAFE_KEYS]
    assert {k for k in others if k[0] == 3} == {(3, R.BASE_WHIP)} and {k[0] for k in others} == {3, 4, 5, 13}, "Rafe can use another character's skill"
    for kind in (4, 5):  # clothes, subweapons
        assert {k for k in others if k[0] == kind} == {k for k in model.raw_mask if k[0] == kind and model.usable(k, R.JONATHAN_ID)}

    seen, best, compared, worst = {m: set() for m in range(4)}, {}, 0, 0
    from gen_loot_catalog import stage_files
    for path, _stem, chapter, mode in stage_files():
        for c in SsdFile.load(path).chests():
            _, _, pa, pb = c.get_chest_header()
            drops = c.get_chest_drops()
            rest = [d for d in drops if (d.item_type, d.item_id) not in RAFE_KEYS]
            for cid in (*CHAR_IDS, SORIN_ID):
                roll = model.roll(drops, pa, pb, cid)
                assert roll == model.roll(rest, pa, pb, cid) and not RAFE_KEYS & set(roll), f"{path.name}: char {cid} changed"
                compared += 1
            his = model.roll(drops, pa, pb, RAFE_ID)
            listed = sum(d.weight for d in drops if model.usable((d.item_type, d.item_id), RAFE_ID))
            worst = max(worst, listed)
            assert listed <= 1000, f"{path.name}: Rafe's list sums to {listed}"
            for k in RAFE_KEYS & set(his):
                seen[mode].add(k)
                if his[k][0] > best.get(k, (0,))[0]:
                    best[k] = (his[k][0], chapter, mode)
    tier = R.tier_gear()
    base_line = {(t, s["id"]) for t, lst in ((3, R.RAFE_WEAPONS), (4, R.RAFE_GUARDS)) for s in lst if s.get("pool") is not None}
    for mode in range(4):
        assert seen[mode] & set(tier) == {k for k, t in tier.items() if t <= mode - 1}, f"mode {mode}: Rafe's tier gear"
        missing = (base_line if mode else {(3, 226)}) - seen[mode]
        assert not missing, f"mode {mode}: Rafe cannot find {sorted(missing)}"
    lowest = min(best.items(), key=lambda kv: kv[1][0])
    print(f"[PASS] Rafe: {len(R.RAFE_WEAPONS)} whips + {len(R.RAFE_GUARDS)} clothes, text in {len(LANGS)} languages; {compared} rolls of the other "
          f"characters unchanged by them; his fullest list {worst}; rarest item {lowest[0]} {lowest[1][0] / 10:.1f}% at its best chest.")


def verify_sorin():
    """Sorin's gear: records and text as specified, usable by nobody else, no other character's
    chest changed by it, and every item obtainable by him on the tiers it belongs to."""
    if not SORIN_ON:
        w16 = (USER_DLC / DLC16_HASH / "data" / "item" / "weaponset_dlc16.dat").read_bytes()
        for i in range(N_SORIN_WEAPONS):
            rec = w16[20 + (1 + len(CUSTOM_WEAPONS) + i) * 150:][:150]
            assert rec[52:56] == bytes(4) and rec[2:4] == bytes(2) and rec[48:52] == bytes(4), "reserved id in use"
        g07 = (USER_DLC / DLC07_HASH / "data" / "item" / "guardset_dlc07.dat").read_bytes()
        for i in range(N_SORIN_GUARDS):
            rec = g07[20 + (5 + len(CUSTOM_GUARDS) + i) * 78:][:78]
            assert rec[16:20] == bytes(4) and rec[10:12] == bytes(2) and rec[66:70] == bytes(4), "reserved armour id in use"
        print("[SKIP] Sorin's gear is off (mod_config.json sorin.enabled); nothing of it was built")
        return
    S = sorin_gear
    for pkg, num, table, magic, size, cats, specs, name_off in (
        (DLC16_HASH, "16", "weaponset", b"WEPN", 150, (0, 1), S.SORIN_WEAPONS, 56),
        (DLC07_HASH, "07", "guardset", b"GURD", 78, (2, 3), S.SORIN_GUARDS, 0),
    ):
        raw = (USER_DLC / pkg / "data" / "item" / f"{table}_dlc{num}.dat").read_bytes()
        m, _, cnt, sid, _ = struct.unpack(">4s4I", raw[:20])
        last = LATE_WEAPONS[-1]["id"] if num == "16" else LAST_GUARD
        assert m == magic and sid + cnt == last + 1 and len(raw) == 20 + cnt * size
        for lang in LANGS:
            tx = TxrcFile.load(USER_DLC / pkg / "data" / "text" / f"textres{num}_{lang}.txrc")
            for spec in specs:
                rec = raw[20 + (spec["id"] - sid) * size:][:size]
                nid, did = struct.unpack_from(">II", rec, name_off)
                assert tx.get(cats[0], nid) == spec["name"] and tx.get(cats[1], did) == spec["desc"]
                assert len(spec["name"]) <= 22 and all(len(x) <= 36 for x in spec["desc"].split("\n"))
            if num == "16":
                got = tuple(tx.get(c, S.TEXT_INDEX) for c in S.TEXT_CATS)
                assert got == (S.FULL_NAME, S.BIO, S.SHORT_NAME)
        for spec in specs:
            rec = raw[20 + (spec["id"] - sid) * size:][:size]
            mask = struct.unpack_from(">I", rec, 52 if size == 150 else 16)[0]
            switch = struct.unpack_from(">H", rec, 2 if size == 150 else 10)[0]
            assert mask == S.SORIN_BIT, f"{spec['name']} mask {mask:#x}"
            if size == 150:  # slash or strike, never both: the game averages the resistances
                assert struct.unpack_from(">H", rec, 10)[0] & 7 == (2 if spec.get("blunt") else 1), spec["name"]
            assert bool(switch) == (spec.get("pool") is not None), f"{spec['name']} pool switch"
            assert not (switch and "min_tier" in spec), f"{spec['name']}: tier gear in a pool"

    # the exe has his texts and starting sword once more, for players without the Fuma DLC
    text_h = (WORKSPACE / "recomp_build/pkg/src/src/sorin_text.h").read_text(encoding="utf-8")
    for name, value in (("kFullName", S.FULL_NAME), ("kShortName", S.SHORT_NAME), ("kBio", S.BIO)):
        code = re.search(rf"{name} =(.*?);\n", text_h, re.S).group(1)
        assert "".join(re.findall(r'"(.*?)"', code)).replace("\\n", "\n") == value, f"sorin_text.h: {name} differs"
    assert S.TEXT_IDS[0] == 16 << 26 | 6 << 16 | 1 and S.STARTING_GIDS[0] == 51 + 165

    stages = {p.stem for root in (VB_BASE, VB_DLC) for p in root.rglob("stage*_set_hard.dat")}
    for spec in S.SORIN_WEAPONS + S.SORIN_GUARDS:  # a stage that doesn't exist would never drop it
        assert {s for s, _ in spec.get("drops", ())} <= stages, f"{spec['name']} is placed in a stage that doesn't exist"

    model = ItemModel.from_install(GAME_BASE, USER_DLC)
    vanilla = ItemModel.from_tables(
        list((VB_BASE / "player").glob("*.dat")) + list(VB_DLC.glob("*/data/item/*.dat")))
    assert not any(model.usable(k, c) for k in SORIN_KEYS for c in CHAR_IDS)
    assert all(model.usable(k, SORIN_ID) for k in SORIN_KEYS)
    # The game's own swords he can hold: the list in the patcher and in the exe match the rule on the
    # tables, and he gets no other character's weapon or skill.
    fits = set()
    for p in [GAME_BASE / "player" / "weaponset.dat", *USER_DLC.glob("*/data/item/weaponset_dlc*.dat")]:
        raw = p.read_bytes()
        n, first = struct.unpack_from(">II", raw, 8)
        fits |= {first + i for i in range(n) if S.is_borrowed_sword(raw[20 + i * 150:170 + i * 150])}
    fits -= {w["id"] for w in LATE_WEAPONS}  # these say in their own mask who can use them
    header = (MOD_ROOT / "mod_workspace/recomp_build/pkg/src/src/sorin_gear_core.h").read_text(encoding="utf-8")
    ranges = re.search(r"kBorrowedSwords\[\] = \{(.*?)\};", header, re.S).group(1)
    in_exe = {i for a, b in re.findall(r"\{(\d+), (\d+)\}", ranges) for i in range(int(a), int(b) + 1)}
    assert fits == S.BORROWED_SWORDS == in_exe, f"swords he can borrow: {sorted(fits ^ S.BORROWED_SWORDS)} {sorted(fits ^ in_exe)}"
    others = [k for k in model.raw_mask if model.usable(k, SORIN_ID) and k not in SORIN_KEYS]
    assert not RAFE_KEYS & set(others), "Sorin can use Rafe's gear"
    assert {k[1] for k in others if k[0] == 3} == S.BORROWED_SWORDS | {S.BARE_KNUCKLES} | {w["id"] for w in LATE_WEAPONS if w.get("char_mask", 0) & S.SORIN_BIT}
    assert {k[0] for k in others} == {3, 4, 13}, "Sorin can use another character's skill"

    seen = {m: set() for m in range(4)}
    best = {}
    compared = 0
    worst_sum = 0
    from gen_loot_catalog import stage_files
    for path, _stem, chapter, mode in stage_files():
        for c in SsdFile.load(path).chests():
            _, _, pa, pb = c.get_chest_header()
            drops = c.get_chest_drops()
            rest = [d for d in drops if (d.item_type, d.item_id) not in SORIN_KEYS]
            for cid in CHAR_IDS:
                # Same roll whether his entries and pool items exist or not.
                roll = model.roll(drops, pa, pb, cid)
                assert roll == model.roll(rest, pa, pb, cid)
                assert not SORIN_KEYS & set(roll)
                assert model.pool_items(pa, pb, cid) == [
                    k for k in model.pool_items(pa, pb, cid) if k not in SORIN_KEYS]
                if mode < 2:
                    assert roll == vanilla.roll(drops, pa, pb, cid), f"{path.name}: char {cid} changed"
                compared += 1
            mine = model.roll(drops, pa, pb, SORIN_ID)
            listed = sum(d.weight for d in drops if model.usable((d.item_type, d.item_id), SORIN_ID))
            assert listed <= 1000, f"{path.name}: Sorin's list sums to {listed}"
            if SORIN_KEYS & {(d.item_type, d.item_id) for d in drops}:
                worst_sum = max(worst_sum, listed)  # a boss chest his +1 / +2 gear is in
                assert listed <= 920, f"{path.name}: Sorin's list sums to {listed}"
            for k in SORIN_KEYS & set(mine):
                seen[mode].add(k)
                if mine[k][0] > best.get(k, (0,))[0]:
                    best[k] = (mine[k][0], chapter, mode)
    tier = S.tier_gear()
    base_line = {(t, s["id"]) for t, lst in ((3, S.SORIN_WEAPONS), (4, S.SORIN_GUARDS))
                 for s in lst if s.get("pool") is not None}
    for mode in range(4):
        want = {k for k, t in tier.items() if t <= mode - 1}
        got = seen[mode] & set(tier)
        assert got == want, f"mode {mode}: Sorin tier gear {sorted(got ^ want)}"
        # Normal's chapters 1-6 only reach the low pools: the first two swords must be there.
        missing = (base_line if mode else {(3, 166), (3, 167)}) - seen[mode]
        assert not missing, f"mode {mode}: Sorin cannot find {sorted(missing)}"
    lowest = min(best.items(), key=lambda kv: kv[1][0])
    print(f"[PASS] Sorin: {len(S.SORIN_WEAPONS)} swords + {len(S.SORIN_GUARDS)} armour pieces, text in "
          f"{len(LANGS)} languages; {compared} rolls of the other characters unchanged by them; base line "
          f"obtainable from Hard on (first two swords on Normal), +1/+2 on Hard+/Legend only (his boss list sums to {worst_sum} at most; "
          f"rarest item {lowest[0]} {lowest[1][0] / 10:.1f}% at its best chest).")


def verify_card_jingles():
    """The three pickup jingles are installed. The card icons are drawn by the exe (src/asset_patch.cpp)."""
    for kind in ("blue", "green", "gold"):
        assert (GAME_BASE / "hrmod" / f"card_pickup_{kind}.wav").is_file(), f"no {kind} card jingle"
    assert (GAME_BASE / "hrmod" / "achievement.wav").is_file(), "no achievement sound"
    ours = sorted(p.name for p in (Path(__file__).resolve().parents[1] / "mod_assets" / "player_cards").glob("*.png"))
    there = sorted(p.name for p in (GAME_BASE / "hrmod" / "player_cards").glob("*.png"))
    assert len(ours) == 40 and there == ours, f"player cards: {len(there)} of {len(ours)} pictures installed"
    ours = sorted(p.name for p in (Path(__file__).resolve().parents[1] / "mod_assets" / "countdown").iterdir() if p.suffix != ".ttf")
    there = sorted(p.name for p in (GAME_BASE / "hrmod" / "countdown").glob("*"))
    assert len(ours) == 16 and there == ours, f"lobby countdown: {len(there)} of {len(ours)} files installed"
    ours = sorted(p.name for p in (Path(__file__).resolve().parents[1] / "mod_assets" / "prestige").iterdir())
    there = sorted(p.name for p in (GAME_BASE / "hrmod" / "prestige").glob("*"))
    assert len(ours) == 52 and there == ours, f"Prestige: {len(there)} of {len(ours)} files installed"
    print("[OK] Enemy card pickup jingles, the achievement sound, the player cards, the lobby countdown and Prestige")


def verify_crimson_gaze():
    """card_aura_eyes.h was made from the Sorin file that is installed: with another number of pictures his eye stays off."""
    text = (Path(__file__).resolve().parents[1] / "recomp_build" / "pkg" / "src" / "src" / "card_aura_eyes.h").read_text(encoding="utf-8")
    eyes = len(re.findall(r"\d+", re.search(r"kSorin\[\] = \{(.*?)\};", text, re.S)[1]))
    opd = (GAME_BASE / "opd" / "player" / "sorin" / "p_sorin.opd").read_bytes()
    pictures = struct.unpack_from(">H", opd, struct.unpack_from(">I", opd, 0x20 + 7 * 4)[0])[0]
    assert eyes == pictures, f"Crimson gaze: eye places for {eyes} pictures of Sorin, his file has {pictures}. Make his part of card_aura_eyes.h anew"
    print(f"[OK] Crimson gaze: an eye place for each of Sorin's {pictures} pictures")


def verify_enemies():
    pairs = [(VB_BASE / "enemy" / "EnemyParam.dat", GAME_BASE / "enemy" / "EnemyParam.dat")]
    for p in sorted(VB_DLC.rglob("EnemyParam*.dat")):
        pairs.append((p, USER_DLC / p.relative_to(VB_DLC)))

    assert len(pairs) == 6
    mob_souls = 0
    for vb_p, cur_p in pairs:
        vb = vb_p.read_bytes()
        cur = cur_p.read_bytes()
        assert len(vb) == len(cur)
        assert vb == cur, f"EnemyParam differs from vanilla: {cur_p}"  # enemy drop/soul rates are vanilla
        cnt = struct.unpack(">I", vb[8:12])[0]
        for i in range(cnt):
            off = 12 + i * 96
            u_old = struct.unpack(">48H", vb[off : off + 96])
            u_new = struct.unpack(">48H", cur[off : off + 96])
            if u_old[22] == 0:
                assert u_new[22] == 0, f"Boss soul rate changed in {vb_p.name}[{i}]"
            elif u_old[18] == 6:
                assert u_old[22] <= u_new[22] <= 120, f"Unexpected mob soul rate {u_new[22]} (vanilla {u_old[22]}) in {vb_p.name}[{i}]"
                mob_souls += 1
    print(f"[PASS] All 6 EnemyParam tables byte-identical to vanilla ({mob_souls} mob soul rates; Hard+/Legend add Soul Eater stacks in the exe).")


def verify_rando():
    """Loot Randomizer class table: rebuilt from this install it is byte-identical to the shipped
    one, every class is one category + character mask (+ rarity band in Balanced), and for a
    spread of seeds both modes are deterministic, class-preserving permutations."""
    from patchers import randomizer as R

    R.selftest()
    path = GAME_BASE / "hrmod" / "rando_classes.tsv"
    assert path.exists(), f"Missing {path}"
    shipped = path.read_text(encoding="utf-8")
    model = ItemModel.from_install(GAME_BASE, USER_DLC)
    items, stats = R.obtainable_items(GAME_BASE, USER_DLC, model)
    rebuilt = R.ClassTable.build(items, model, R.read_rarities(R.install_table_paths(GAME_BASE, USER_DLC)))
    assert rebuilt.to_tsv() == shipped, "rando_classes.tsv is stale (rebuild the data)"
    table = R.ClassTable.from_tsv(shipped)
    R.check_table(table)
    expected = {k for k in items if k[0] in R.SHUFFLE_TYPES and k in model.mask} - R.custom_gear_keys()
    assert set(table.keys) == expected, "an obtainable item is missing from the shuffle"
    assert not any(k[0] in (1, 13) for k in table.keys), "gold / consumables must stay vanilla"
    fps = set()
    for mode in (R.MODE_BALANCED, R.MODE_CHAOS):
        for seed in (1, 2, 1000, 123456, 999999, 0xFFFFFFFF):
            m = R.build_map(table, seed, mode)
            assert m == R.build_map(table, seed, mode)
            R.check_map(table, m, mode)
            for k, v in m.items():  # whoever could use the original can use the replacement
                assert all(model.usable(k, c) == model.usable(v, c) for c in CHAR_IDS)
            fps.add(R.fingerprint(m))
    assert len(fps) == 12, "two seeds / modes gave the same shuffle"
    bal = len(set(table.cls[R.MODE_BALANCED].values()))
    print(f"[PASS] Loot Randomizer: {len(table.rows)} items ({stats['stage_files']} stage files, "
          f"{stats['pools']} pools, {stats['enemy_tables']} enemy tables) in {bal} balanced classes; "
          f"12 seed/mode maps are class-preserving permutations; self-test fingerprint "
          f"{R.fingerprint(R.build_map(table, 1, R.MODE_BALANCED))}")


def verify_zip():
    zp = DIST_DIR / "HoD_ModPack.zip"
    assert zp.exists(), f"Missing {zp}"
    with zipfile.ZipFile(zp, "r") as zf:
        names = set(zf.namelist())
        for req in (
            "manifest_sha256.json",
            "install_mod.bat",
            "uninstall_mod.bat",
            "P2P_SETUP_GUIDE.md",
            "update_mod.ps1",
            "update_mod.bat",
            "updater_config.json",
            "game_bin/harmonyrecomp.exe",
            "base_data/hrmod/loot_catalog.tsv",
            "base_data/player/weaponset.dat",
            "base_data/player/learningset.dat",
            "base_data/player/darkmagicset.dat",
            "base_data/player/spiritset.dat",
            "base_data/player/beast4set.dat",
            "base_data/player/glyphset.dat",
            "base_data/player/subweaponset.dat",
            "base_data/player/martialartsset.dat",
            "base_data/player/soulset.dat",
            f"dlc_data/{DLC04_HASH}/data/item/learningset_dlc04.dat",
            f"dlc_data/{DLC15_HASH}/data/item/weaponset_dlc15.dat",
            f"dlc_data/{DLC16_HASH}/data/item/weaponset_dlc16.dat",
            f"dlc_data/{DLC16_HASH}/data/item/subweaponset_dlc16.dat",
        ):
            assert req in names, f"{zp.name} missing {req}"
        manifest = json.loads(zf.read("manifest_sha256.json").decode("utf-8"))
        assert manifest["mode"] == "unified_4_tier" and manifest["includes_exe"] is True
        for arc, exp_hash in manifest["files"].items():
            assert arc in names, f"{zp.name} missing payload {arc}"
            actual = hashlib.sha256(zf.read(arc)).hexdigest()
            assert actual == exp_hash, f"{zp.name} hash mismatch on {arc}"
        print(
            f"[PASS] {zp.name}: {manifest['file_count']} files (incl. harmonyrecomp.exe + updater), "
            f"Sync Hash={manifest['pack_hash_short']} ({zp.stat().st_size:,} B)"
        )

    # Verify dist/update_feed/ delta feed integrity
    feed_dir = DIST_DIR / "update_feed"
    assert (feed_dir / "manifest_sha256.json").exists(), "Missing update_feed/manifest_sha256.json"
    assert (feed_dir / "HoD_DataPatch.zip").exists(), "Missing update_feed/HoD_DataPatch.zip"
    assert (feed_dir / "harmonyrecomp.exe").exists(), "Missing update_feed/harmonyrecomp.exe"
    assert (feed_dir / "HOW_TO_PUBLISH.md").exists(), "Missing update_feed/HOW_TO_PUBLISH.md"
    feed_man = json.loads((feed_dir / "manifest_sha256.json").read_text(encoding="utf-8"))
    assert feed_man["pack_hash"] == manifest["pack_hash"], "update_feed manifest hash mismatch!"
    assert hashlib.sha256((feed_dir / "harmonyrecomp.exe").read_bytes()).hexdigest() == feed_man["exe_sha256"]
    with zipfile.ZipFile(feed_dir / "HoD_DataPatch.zip", "r") as dzf:
        dnames = set(dzf.namelist())
        assert "game_bin/harmonyrecomp.exe" not in dnames, "HoD_DataPatch.zip should NOT contain exe!"
        assert "update_mod.ps1" in dnames and "manifest_sha256.json" in dnames
        for arc, exp_hash in feed_man["files"].items():
            if arc == "game_bin/harmonyrecomp.exe":
                continue
            assert arc in dnames, f"HoD_DataPatch.zip missing {arc}"
            assert hashlib.sha256(dzf.read(arc)).hexdigest() == exp_hash
            mirrored = feed_dir / "files" / Path(*arc.split("/"))
            assert mirrored.exists() and hashlib.sha256(mirrored.read_bytes()).hexdigest() == exp_hash
    print(
        f"[PASS] dist/update_feed/ verified: HoD_DataPatch.zip ({(feed_dir / 'HoD_DataPatch.zip').stat().st_size:,} B), "
        f"standalone exe, and {feed_man['file_count']} mirrored delta files."
    )


if __name__ == "__main__":
    print(f"=== Verifying {TARGET} install ({hod_paths.install_root()}) ===")
    verify_tables_and_txrc()
    verify_charlotte()
    _cfg = json.loads((WORKSPACE / "mod_config.json").read_text(encoding="utf-8"))
    if _cfg.get("character_tlc", {}).get("enabled", False):
        verify_characters()
    else:
        verify_characters_vanilla()
    verify_stages()
    verify_five_star_chests()
    verify_late_gear()
    verify_skill_levels()
    verify_sorin()
    verify_rafe()
    verify_crimson_gaze()
    verify_card_jingles()
    verify_enemies()
    verify_rando()
    if TARGET == "stable":
        verify_zip()  # dist/ is always packaged from stable
    else:
        print("[SKIP] dist/ package checks (packages are only built from stable)")
    print("\nALL AUTOMATED CHECKS PASSED!")
