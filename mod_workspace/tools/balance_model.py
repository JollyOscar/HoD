#!/usr/bin/env python3
"""Offline balance model: what each playable character's hits are worth on every difficulty tier.

Reads the tables of the install being checked (nothing is shipped or written into the repo) and
applies the game's own formulas, read from the recompiled code:

  weapon   W   = atk1 + (atk2 - atk1) * mastery                      sub_8245D178
  attack   ATK = W + STR * (W/64 + 0.25)                             sub_8245D9A0
  skill    P   = S + INT * (S/64 + 0.25), S = atk1 + growth*level/8  sub_82533878
  art      ATK * pct/100                                             sub_82451758
  damage   max(ATK - DEF/2, 1) * (256 - DEF)/256, minimum 1          sub_82227B70

Damage per hit and hits to kill need nothing else. DPS needs swing timing, which is driven by the
animations: `--timing FILE` takes measured hits per second (see `bot_test.py run balance`), as
  {"Julius": {"attack_hps": 2.1}, "Soma": {"weapons": {"Muramasa": {"hps": 1.6, "reach": 60}}}}
With rates per weapon, the weapon with the best DPS is picked (else the highest attack). A +1/+2 weapon
swings like its base weapon. Characters without a measured rate show no DPS; nothing is guessed.

New characters are scored from a draft file (`--draft FILE`, repeatable):
  {"name": "Sorin", "stats": [7,4,4,4,8],
   "weapons": [{"name": "Threadbare Edge", "atk": 10, "stage": "start"}, ...],
   "skills":  [{"name": "Quickdraw", "pct": 150, "mp": 5, "hits": 1}, ...]}
stage = start | mid | end | plus (Hard+ drop) | plus2 (Legend drop); a draft's gear armour comes from
the same vanilla armour pool as "gear_like" (default Alucard).

Not modelled: resistances (the game multiplies by 1 - average resistance of the elements), set and item effects other than "damage dealt +n%" armour, resistance penalties of that armour, second-hand weapon stats, co-op dual crushes.

  python mod_workspace/tools/balance_model.py                       # cast summary
  python mod_workspace/tools/balance_model.py --char Julius         # one character in detail
  python mod_workspace/tools/balance_model.py --players 2 --party-scale 10 --wave 6
"""

from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]

from patchers import sorin_gear  # noqa: E402
from patchers.gear import CUSTOM_GUARDS  # noqa: E402

SORIN_ITEMS = sorin_gear.item_keys()
SORIN_TIERS = {**sorin_gear.tier_gear(), (3, 240): 2}  # and the Yamato (Legend Boss Rush only)

STATS = ("STR", "INT", "CON", "MND", "LCK")
TIERS = ("Normal", "Hard", "Hard+", "Legend")
STAGE_SUFFIX = {"Normal": "_set.dat", "Hard": "_set_hard.dat", "Hard+": "_set_hardplus.dat",
                "Legend": "_set_legend.dat"}
CHAPTER_STAGE = {1: "00", 2: "01", 4: "05", 5: "07", 6: "08", 7: "04", 8: "03", 9: "09", 10: "10", 11: "11"}
# Menace (Ch3) is left out: its parameter record has DEF 255, so the body is not what you hit.
BOSS = {1: "fafni", 2: "puppet", 4: "brau", 5: "death", 6: "x1dr01", 7: "asyu", 8: "DLL_Region",
        9: "DLL_PsBeel", 10: "DLL_FcDracula", 11: "DLL_Ryukotsu"}
CUSTOM_WEAPON_FIRST = 145  # ids from here on are the mod's +1/+2 gear (Hard+/Legend drops); vanilla has a few +1s below
CUSTOM_GUARD_FIRST = 250
GUARD_TIERS = {g["id"]: max(g["min_tier"], 1) for g in CUSTOM_GUARDS}  # 1 = from Hard+, 2 = Legend only
EFFECT_SUBWEAPON = 33  # armour effect: subweapon power +value% (sub_82533878)
EFFECT_DAMAGE = 43  # armour effect: damage dealt +value% (Berserker Mail; checked on Astarte)

# magic: (atk1, atk2, mp, character-mask) byte offsets; mask None = Soma only
SKILL_LAYOUT = {"SWPN": (10, 12, 16, 32), "SOUL": (34, 36, 42, None), "DKMG": (28, 30, 36, 44),
                "LERN": (28, 30, 36, 44), "GLYP": (28, 30, 36, 44), "SPRT": (28, 30, 36, 44),
                "BST4": (28, 30, 36, 44)}
FIRST_GID = {"SWPN": 1551, "SOUL": 1651, "DKMG": 1851, "LERN": 1861, "GLYP": 2061, "SPRT": 2161, "BST4": 2211,
             "MART": 2221}  # global id of item 0 of each kind
ITEM_TYPE = {"SWPN": 5, "SOUL": 6, "DKMG": 7, "LERN": 8, "GLYP": 9, "SPRT": 10, "BST4": 11, "MART": 12}


# ---- Formulas --------------------------------------------------------------------------

def scaled(value: float, stat: float) -> float:
    return value + stat * (value / 64.0 + 0.25)


def damage(atk: float, defence: float) -> float:
    defence = min(max(defence, 0.0), 255.0)
    return max(max(atk - defence / 2.0, 1.0) * (256.0 - defence) / 256.0, 1.0)


# ---- Tables ----------------------------------------------------------------------------

def read_table(path: Path):
    raw = path.read_bytes()
    magic, _ver, count, start, _res = struct.unpack(">4s4I", raw[:20])
    size = (len(raw) - 20) // count if count else 0
    return magic.decode("ascii", "replace"), start, [raw[20 + i * size:20 + (i + 1) * size]
                                                     for i in range(count)]


def h(rec: bytes, off: int) -> int:
    return struct.unpack_from(">h", rec, off)[0]


@dataclass
class Item:
    name: str
    atk1: int = 0
    atk2: int = 0
    mp: int = 0
    pct: int = 0
    hits: int = 1
    mask: int = 0
    stats: list = field(default_factory=lambda: [0] * 5)
    hp: int = 0
    max_mp: int = 0
    defence: int = 0
    slot: int = 0
    rarity: int = 0
    custom: bool = False
    stage: str = ""
    gid: int = 0
    cls: int = 0  # weapon class (same swing animation)
    effect: tuple = (0, 0)  # (effect id, value)
    iid: int = 0
    elements: int = 0  # bit i = damage type i (slash, strike, pierce, fire, ice, lightning, holy, dark)
    sub: bool = False  # a subweapon
    tier: int = 0      # lowest tier it drops on: 1 = Hard+, 2 = Legend


@dataclass
class Char:
    name: str
    cid: int
    stats: list
    hp: int = 300
    mp: int = 100
    equip: tuple = ()
    draft: dict | None = None

    @property
    def bit(self) -> int:
        return 1 << (self.cid - 1)


class Data:
    def __init__(self, base: Path, dlc: Path, tiers_base: Path | None = None):
        self.base, self.dlc = base, dlc
        names = self._names()
        self.weapons: dict[int, Item] = {}
        self.guards: dict[int, Item] = {}
        self.skills: list[Item] = []
        self.arts: list[Item] = []
        files = sorted((base / "player").glob("*.dat")) + sorted(dlc.glob("*/data/item/*.dat"))
        for path in files:
            if path.stat().st_size < 20:
                continue
            magic, start, recs = read_table(path)
            for i, r in enumerate(recs):
                iid = start + i
                if magic == "WEPN":
                    self.weapons[iid] = Item(
                        names.get((3, iid), f"weapon {iid}"), h(r, 28), h(r, 30),
                        mask=struct.unpack_from(">I", r, 52)[0] & 0xFFFF,
                        stats=[h(r, 14 + 2 * k) for k in range(5)], hp=h(r, 24), max_mp=h(r, 26), defence=h(r, 32),
                        rarity=h(r, 144), gid=51 + iid, cls=h(r, 6), iid=iid,
                        elements=struct.unpack_from(">H", r, 10)[0] & 0xFF)
                    self._gate(self.weapons[iid], 3, CUSTOM_WEAPON_FIRST)
                elif magic == "GURD":
                    self.guards[iid] = Item(
                        names.get((4, iid), f"armour {iid}"), mask=struct.unpack_from(">H", r, 18)[0],
                        stats=[h(r, 46 + 2 * k) for k in range(5)], hp=h(r, 56), max_mp=h(r, 58), defence=h(r, 60),
                        slot=h(r, 12), rarity=h(r, 72), effect=(h(r, 14), h(r, 44)), gid=551 + iid, iid=iid)
                    self._gate(self.guards[iid], 4, CUSTOM_GUARD_FIRST)
                elif magic in SKILL_LAYOUT:
                    a1, a2, mp, mask = SKILL_LAYOUT[magic]
                    name = names.get((ITEM_TYPE[magic], iid), f"{magic} {iid}")
                    self.skills.append(Item(
                        name, h(r, a1), h(r, a2), h(r, mp), sub=magic == "SWPN",
                        tier=2 if name.endswith("+2") else 1 if name.endswith("+1") else 0,
                        mask=1 if mask is None else struct.unpack_from(">H", r, mask)[0], gid=FIRST_GID[magic] + iid))
                elif magic == "MART":
                    self.arts.append(Item(names.get((12, iid), f"art {iid}"), pct=h(r, 28), mp=h(r, 34),
                                          mask=struct.unpack_from(">H", r, 42)[0], gid=FIRST_GID[magic] + iid))
        self.chars = self._chars()
        self.enemies = self._enemies()
        self.mults = self._mults()

    @staticmethod
    def _gate(item: Item, itype: int, first_custom: int) -> None:
        """When it can be found, and Sorin's bit where he may use it (his rule is code, not a mask)."""
        key = (itype, item.iid)
        if key in SORIN_TIERS:
            item.tier = SORIN_TIERS[key]
        elif item.iid >= first_custom and key not in SORIN_ITEMS:
            item.tier = GUARD_TIERS.get(item.iid, 1) if itype == 4 else 2 if "+2" in item.name else 1
        item.custom = item.tier > 0
        if sorin_gear.sorin_can_use(key, item.mask):
            item.mask |= sorin_gear.SORIN_BIT
        else:
            item.mask &= ~sorin_gear.SORIN_BIT

    def _names(self) -> dict:
        out = {}
        cat = self.base / "hrmod" / "loot_catalog.tsv"
        if cat.exists():
            for line in cat.read_text(encoding="utf-8").splitlines():
                p = line.split("\t")
                if p[0] == "N" and len(p) >= 5:
                    out[(int(p[1]), int(p[2]))] = p[4]
        return out

    def _chars(self) -> list[Char]:
        out = []
        for path in [self.base / "player" / "player_default.def"] + sorted(self.dlc.glob("*/data/player/*.def")):
            d = path.read_bytes()
            n, o = struct.unpack_from(">I", d, 0)[0], 4
            while n and o + 140 <= len(d):
                cid = struct.unpack_from(">I", d, o)[0]
                if 1 <= cid <= 12:  # not the Axe Armor helper
                    out.append(Char(d[o + 104:o + 120].split(b"\0")[0].decode("ascii", "replace"), cid,
                                    list(d[o + 34:o + 39]), h(d, o + 28), h(d, o + 30),
                                    struct.unpack_from(">8I", d, o + 44)))
                o += 140 + 4 * d[o + 137]
                n -= 1
        return sorted(out, key=lambda c: c.cid)

    def _enemies(self) -> dict:
        out = {}
        for path in [self.base / "enemy" / "EnemyParam.dat"] + sorted(self.dlc.glob("*/data/enemy/EnemyParam*.dat")):
            d = path.read_bytes()
            for i in range(struct.unpack_from(">I", d, 8)[0]):
                r = d[12 + i * 96:12 + (i + 1) * 96]
                code = r[80:96].split(b"\0")[0].decode("ascii", "replace")
                hp, atk, de = (struct.unpack_from(">H", r, k)[0] for k in (6, 14, 18))
                out[code] = (hp, atk, de, struct.unpack_from(">8h", r, 48))
        return out

    def _mults(self) -> dict:
        out = {}
        for ch, st in CHAPTER_STAGE.items():
            for tier, suffix in STAGE_SUFFIX.items():
                name = f"stage00_{st}{suffix}"
                hits = [p for p in [self.base / "stage" / name] if p.exists()] or sorted(
                    self.dlc.glob(f"*/data/stage/{name}"))
                if not hits:
                    continue
                d = hits[0].read_bytes()
                off0, spawns = struct.unpack_from(">I", d, 4)[0], struct.unpack_from(">H", d, 24)[0]
                out[(ch, tier)] = struct.unpack_from(">6f", d, off0 + spawns * 4)
        return out

    def boss(self, ch: int, tier: str, opt) -> tuple | None:
        """(HP, ATK, DEF, resistance % per damage type)."""
        m, base = self.mults.get((ch, tier)), self.enemies.get(BOSS[ch])
        if not m or not base:
            return None
        hp = base[0] * m[3] * (1 + (0.40 + opt.party_scale / 100.0) * (opt.players - 1)) * 1.10 ** (opt.wave - 1)
        return hp, base[1] * m[4] * 1.05 ** (opt.wave - 1), base[2] * m[5], base[3]


# ---- Loadouts --------------------------------------------------------------------------

STAGES = ("start", "mid", "end", "plus", "plus2")
STAGE_TIER = {"start": "Normal", "mid": "Hard", "end": "Hard", "plus": "Hard+", "plus2": "Legend"}
STAGE_MASTERY = {"start": 0.0, "mid": 0.5}
MASTERY_EXTRA = {3: 1 + 20 / 57, 4: 1 + 20 / 57, 5: 1 + 20 / 57, 10: 1.4, 6: 1.25}  # character: whip users, Shanoa
STAGE_GEAR_TIER = {"plus": 1, "plus2": 2}  # Item.tier that can be worn by then
MID_RARITY = 3


@dataclass
class Loadout:
    stats: list
    hp: float
    defence: float
    weapon: str
    atk: float
    gear: list
    skills: list  # (name, power per hit, hits, mp)
    slots: list = field(default_factory=list)  # (equipment slot 0..14, global item id)
    bonus: float = 1.0  # damage dealt, from armour effects
    mp: int = 0  # added by gear

    def hit(self, power: float, defence: float) -> float:
        return max(damage(power, defence) * self.bonus, 1.0)


def armour(data: Data, bit: int, stage: str, stat: int, luck: int = 0) -> list[Item]:
    """Best armour set for one stat (two accessories), DEF as the tie-break."""
    if stage == "start":
        return []
    out = []
    for slot in range(1, 6):
        pool = [g for g in data.guards.values() if g.slot == slot and g.mask & bit
                and g.tier <= STAGE_GEAR_TIER.get(stage, 0)
                and not (stage == "mid" and g.rarity > MID_RARITY)]
        # Damage dealt +50% is worth more than any other body armour's stats (attack grows by 1/64 per STR)
        pool.sort(key=lambda g: (g.stats[stat] + (g.effect[1] * 0.8 if g.effect[0] == EFFECT_DAMAGE else 0),
                                 g.defence, sum(g.stats)), reverse=True)
        out += pool[:2 if slot == 5 else 1]
    return out


def growth(cid: int, mastery: float) -> float:
    """Part of atk2 - atk1 a weapon has gained; skills outside the game's own list add to it (src/mastery_growth_core.h)."""
    return mastery * MASTERY_EXTRA.get(cid, 1.0)


def loadout(data: Data, c: Char, stage: str, stat: int, timing: dict | None = None) -> Loadout:
    mastery = STAGE_MASTERY.get(stage, 1.0)
    if stage == "start" and not c.draft:
        gear = [data.guards[g - 551] for g in c.equip[2:8] if g >= 551 and g - 551 in data.guards]
    else:
        gear = armour(data, gear_bit(data, c), stage, stat)
    stats = [b + sum(g.stats[i] for g in gear) for i, b in enumerate(c.stats)]
    best = None
    for w in weapons_for(data, c, stage):
        value = w.atk1 + (w.atk2 - w.atk1) * growth(c.cid, mastery)
        atk = scaled(value, stats[0] + w.stats[0])
        score = atk * (rate_of(timing or {}, c.name, w.name) or 0.0), atk
        if best is None or score > best[0]:
            best = (score, atk, w)
    _, atk, w = best if best else (0, 0.0, Item("none"))
    stats = [s + x for s, x in zip(stats, w.stats)]
    skills = []
    if c.draft:
        for s in c.draft.get("skills", []):
            if "pct" in s:
                skills.append((s["name"], atk * s["pct"] / 100.0, s.get("hits", 1), s.get("mp", 0)))
            else:
                skills.append((s["name"], scaled(s["atk1"] + (s["atk2"] - s["atk1"]) * mastery, stats[1]),
                               s.get("hits", 1), s.get("mp", 0)))
    else:
        for s in data.skills:
            if s.mask & c.bit and s.atk2 > 0 and s.tier <= STAGE_GEAR_TIER.get(stage, 0):
                power = scaled(s.atk1 + (s.atk2 - s.atk1) * mastery, stats[1])
                if s.sub:
                    power *= 1.0 + sum(g.effect[1] for g in gear if g.effect[0] == EFFECT_SUBWEAPON) / 100.0
                skills.append((s.name, power, 1, s.mp))
        for s in data.arts:
            if s.mask & c.bit and s.pct > 0:
                skills.append((s.name, atk * s.pct / 100.0, 1, s.mp))
    slots, acc = [(0, w.gid)] if w.gid else [], 6  # slots: 0/1 hands, 2 head, 3 body, 4 back, 5 legs, 6/7 accessories
    for g in gear:
        slots.append((acc if g.slot == 5 else g.slot + 1, g.gid))
        acc += g.slot == 5
    return Loadout(stats, c.hp + sum(g.hp for g in gear) + w.hp,
                   sum(g.defence for g in gear) + w.defence + stats[2] / 2.0, w.name, atk,
                   [g.name for g in gear], sorted(skills, key=lambda s: -s[1] * s[2]), slots,
                   1.0 + sum(g.effect[1] for g in gear if g.effect[0] == EFFECT_DAMAGE) / 100.0,
                   sum(g.max_mp for g in gear) + w.max_mp)


def gear_bit(data: Data, c: Char) -> int:
    if not c.draft:
        return c.bit
    like = c.draft.get("gear_like", "Alucard").lower()
    return next(x.bit for x in data.chars if x.name.lower() == like)


def weapons_for(data: Data, c: Char, stage: str) -> list[Item]:
    if c.draft:
        rank = STAGES.index(stage)
        return [Item(w["name"], w["atk"], w.get("atk2", w["atk"]), stats=w.get("stats", [0] * 5),
                     hp=w.get("hp", 0), defence=w.get("def", 0))
                for w in c.draft["weapons"] if STAGES.index(w["stage"]) <= rank]
    if stage == "start":
        return [data.weapons[g - 51] for g in c.equip[:1] if g - 51 in data.weapons]
    out = []
    for w in data.weapons.values():
        if not w.mask & c.bit:
            continue
        if w.tier > STAGE_GEAR_TIER.get(stage, 0):
            continue
        if stage == "mid" and w.rarity > MID_RARITY:
            continue
        out.append(w)
    return out


# ---- Reports ---------------------------------------------------------------------------

def rate_of(timing: dict, name: str, weapon: str) -> float | None:
    mine = timing.get(name, {})
    if weapon == "Yamato" and "Yamato" not in mine.get("weapons", {}):
        weapon = "Muramasa"  # the same katana swing
    v = mine.get("weapons", {}).get(re.sub(r" \+\d$", "", weapon), {}).get("hps") or mine.get("attack_hps")
    return float(v) if v else None


def summary(data: Data, chars: list[Char], opt, timing: dict) -> dict:
    """{stage: {char: row}} with the averages over every modelled boss of the stage's tier."""
    out = {}
    for stage in STAGES:
        tier = STAGE_TIER[stage]
        bosses = [b for ch in BOSS if (b := data.boss(ch, tier, opt))]
        rows = {}
        for c in chars:
            phys, magic = loadout(data, c, stage, 0, timing), loadout(data, c, stage, 1, timing)
            n = len(bosses)
            hit = sum(phys.hit(phys.atk, b[2]) for b in bosses) / n
            htk = sum(b[0] / phys.hit(phys.atk, b[2]) for b in bosses) / n
            best = max(((nm, sum(lo.hit(p, b[2]) for b in bosses) / n * k, mp)
                        for lo in (phys, magic) for nm, p, k, mp in lo.skills),
                       key=lambda s: s[1], default=("-", 0.0, 0))
            taken = sum(damage(b[1], phys.defence) for b in bosses) / n
            hps = rate_of(timing, c.name, phys.weapon)
            rows[c.name] = dict(weapon=phys.weapon, atk=phys.atk, hit=hit, htk=htk, skill=best[0],
                                skill_hit=best[1], skill_mp=best[2], hp=phys.hp, defence=phys.defence,
                                survive=phys.hp / taken, dps=hit * hps if hps else None)
        out[stage] = rows
    return out


def print_summary(table: dict, opt) -> None:
    print(f"Average over {len(BOSS)} bosses, {opt.players} player(s), party boss HP +{opt.party_scale}%, "
          f"wave {opt.wave}. Formulas from code; DPS only with measured timing.")
    for stage, rows in table.items():
        print(f"\n== {stage} gear on {STAGE_TIER[stage]}")
        print(f"{'character':<10}{'weapon':<24}{'ATK':>6}{'hit':>7}{'hits':>7}{'DPS':>7}  "
              f"{'best skill':<22}{'dmg':>7}{'MP':>4}{'DEF':>6}{'boss hits survived':>20}")
        for name, r in sorted(rows.items(), key=lambda kv: -(kv[1]["dps"] or 0) * 1e6 - kv[1]["hit"]):
            dps = f"{r['dps']:.0f}" if r["dps"] else "-"
            print(f"{name:<10}{r['weapon'][:23]:<24}{r['atk']:>6.0f}{r['hit']:>7.0f}{r['htk']:>7.0f}{dps:>7}  "
                  f"{r['skill'][:21]:<22}{r['skill_hit']:>7.0f}{r['skill_mp']:>4}{r['defence']:>6.0f}"
                  f"{r['survive']:>20.1f}")


def print_char(data: Data, c: Char, opt) -> None:
    for stage in STAGES:
        for stat, label in ((0, "STR"), (1, "INT")):
            lo = loadout(data, c, stage, stat)
            print(f"\n== {c.name}, {stage} gear for {label}: {lo.weapon} ATK {lo.atk:.0f}, HP {lo.hp:.0f}, "
                  f"DEF {lo.defence:.0f}, " + " ".join(f"{n} {v}" for n, v in zip(STATS, lo.stats)))
            if lo.gear:
                print("   " + ", ".join(lo.gear))
            for nm, p, k, mp in lo.skills[:12]:
                print(f"   {nm:<24} power {p:>6.0f} x{k}  MP {mp:>3}" + (f"  {p * k / mp:>6.1f}/MP" if mp > 0 else ""))
    print("\nPer boss (end gear for STR):")
    lo = loadout(data, c, "end", 0)
    for ch in BOSS:
        for tier in TIERS:
            b = data.boss(ch, tier, opt)
            if b:
                d = lo.hit(lo.atk, b[2])
                print(f"   Ch{ch:<3}{tier:<8} boss HP {b[0]:>7.0f} ATK {b[1]:>4.0f} DEF {b[2]:>4.0f}: "
                      f"{d:>5.0f} per hit, {b[0] / d:>5.0f} hits")


def verdicts(table: dict, drafts: list[Char]) -> list[str]:
    """Where each draft sits against the vanilla cast (hit, or DPS when both sides are measured)."""
    out = []
    dn = {c.name for c in drafts}
    for d in dn:
        for stage, rows in table.items():
            for key, label in (("dps", "DPS"), ("hit", "damage per hit"), ("skill_hit", "best skill")):
                cast = sorted(r[key] for n, r in rows.items() if n not in dn and r[key])
                mine = rows[d][key]
                if not cast or not mine:
                    continue
                mid = cast[len(cast) // 2]
                flag = "ABOVE THE TOP" if mine > cast[-1] else "ok"
                out.append(f"{d} {stage:<6}{label:<15} {mine:>6.0f}: cast median {mid:.0f}, top {cast[-1]:.0f}  {flag}")
    return out


def main() -> int:
    from hod_paths import MOD_ROOT, game_base, user_dlc
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--target", choices=("sandbox", "stable"), default="sandbox")
    ap.add_argument("--root", type=Path, default=MOD_ROOT, help="mod folder that holds game/ and sandbox/")
    ap.add_argument("--char")
    ap.add_argument("--draft", type=Path, action="append", default=[])
    ap.add_argument("--timing", type=Path)
    ap.add_argument("--players", type=int, default=1, choices=range(1, 7))
    ap.add_argument("--party-scale", type=int, default=0, choices=(0, 5, 10))
    ap.add_argument("--wave", type=int, default=1, help="Endless wave (boss HP x1.10, damage x1.05 each)")
    ap.add_argument("--json", type=Path, help="also write the summary here (derived from game data: never commit it)")
    opt = ap.parse_args()
    base = opt.root / game_base(opt.target).relative_to(MOD_ROOT)
    dlc = opt.root / user_dlc(opt.target).relative_to(MOD_ROOT)
    if not (base / "player").is_dir():
        raise SystemExit(f"[ERROR] no game data at {base}; pass --root <mod folder with your install>")
    data = Data(base, dlc)
    timing = json.loads(opt.timing.read_text(encoding="utf-8")) if opt.timing else {}
    drafts = []
    for k, path in enumerate(opt.draft):
        d = json.loads(path.read_text(encoding="utf-8"))
        drafts.append(Char(d["name"], 100 + k, d["stats"], d.get("hp", 300), d.get("mp", 100), draft=d))
    chars = data.chars + drafts
    if opt.char:
        pick = [c for c in chars if re.search(opt.char, c.name, re.I)]
        if not pick:
            raise SystemExit(f"[ERROR] no character matches {opt.char!r}: {', '.join(c.name for c in chars)}")
        for c in pick:
            print_char(data, c, opt)
        return 0
    table = summary(data, chars, opt, timing)
    print_summary(table, opt)
    for line in verdicts(table, drafts):
        print(line)
    if opt.json:
        opt.json.write_text(json.dumps(table, indent=1), encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
