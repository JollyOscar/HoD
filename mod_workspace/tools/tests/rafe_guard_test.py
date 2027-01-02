#!/usr/bin/env python3
"""Rafe must change nothing for anybody else: every call into rafe_cards from a file of others is listed here with the line that
makes it do nothing unless its player is a Rafe. A new call, or a guard that is gone, fails.  No game needed."""
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[2] / "recomp_build/pkg/src/src"
OWN = {"rafe_cards.cpp", "rafe_cards.h", "rafe.cpp", "rafe.h"}
# function: (where it is called, how often, what its body must hold before anything it changes, why that is enough)
CALLS = {
    "ReadInput": ({"sorin_moves.cpp": 1}, "!IsRafe(player) || !IsLocal(player) || !stage_flow::IsInStage()) return false;", "the hook goes on as before"),
    "Answer": ({"sorin_moves.cpp": 2}, "if (button == 0u || (button != t_hidden.sub && button != t_hidden.rb && button != t_hidden.skill && button != t_hidden.attack)) return -1;",
               "t_hidden is only filled inside ReadInput, after its guard; -1 = the game's own answer"),
    "BodyHeight": ({"mod_tiers.cpp": 1}, "if (!player || player != L.player || !L.rush.on) return 0;", "0 = the box stays as it is"),
    "AfterHitboxes": ({"mod_tiers.cpp": 1}, "if (!player || player != L.player) return;", "L.player is only set for a Rafe"),
    "AfterPlayerStep": ({"mod_tiers.cpp": 1}, "if (!his || !in_stage || guest::LooksLikeSkeleton(player)) {", "before it only a friend's Rafe is heard"),
    "OnLocalHit": ({"damage_meter.cpp": 1}, "if (!Plays() ||", "Plays() = this PC's player is a Rafe in a stage"),
    "Plays": ({"damage_meter.cpp": 1}, "return g_plays.load(", "one more reason to measure, never one less"),
    "OnKill": ({"cards.cpp": 1}, "if (!his) return;", "his cards only"),
    "OnPrestige": ({"prestige.cpp": 1}, "if (after == g_found) return;", "only his own file, only when a card of his was above level 1"),
    "OnStageChange": ({"mod_extras.cpp": 1}, "if (g_unsaved) SaveLocked();", "only his own file, only after he found or chose a card"),
    "OnNetPacket": ({"mod_extras.cpp": 1}, "p.session_id != session || !Sane(p)", "keeps what to draw and hear, touches no game memory"),
    "Draw": ({"mod_extras.cpp": 1}, "(s.fx.empty() && !s.own.on)) return;", "nothing to draw without a Rafe"),
    "Init": ({"mod_extras.cpp": 1}, "const Loaded loaded = Load(g_path);", "Load never throws (rafe_cards_core_test)"),
    "Level": ({"rafe_menu.cpp": 1, "rafe_movelist.cpp": 1, "sorin_skills.cpp": 1}, "FoundNow().copies", "reads only; asked for his card ids only"),
    "SuitInHand": ({"sorin_skills.cpp": 1}, "FoundNow().hand", "reads only; asked for his card ids only"),
    "SetSuit": ({"rafe_menu.cpp": 1}, "!Has(g_found.copies, CardOf(suit))) return false;", "his own file; the page asks only while he is shown"),
    "TestSetCopies": ({"testbot.cpp": 1}, "if (!testbot::Active() ||", "test driver"),
    "DescribeForTest": ({"testbot.cpp": 1}, "", "test driver, reads only"),
}


def body(text: str, name: str) -> str:
    m = re.search(rf"^[\w:<> ]+ {name}\([^;{{]*\) {{", text, re.M)
    if not m:
        return ""
    line_end = text.find("\n", m.end())
    if text[m.end():line_end].rstrip().endswith("}"):
        return text[m.end():line_end]
    return text[m.end():text.index("\n}", m.end())]


def main() -> int:
    bad = 0

    def check(ok: bool, what: str) -> None:
        nonlocal bad
        bad += not ok
        print(("PASS  " if ok else "FAIL  ") + what)

    found: dict[str, dict[str, int]] = {}
    for path in sorted([*SRC.rglob("*.cpp"), *SRC.rglob("*.h")]):
        if path.name in OWN:
            continue
        text = re.sub(r"//.*", "", path.read_text(encoding="utf-8"))
        for name in re.findall(r"\brafe_cards::(\w+)\(", text):
            found.setdefault(name, {}).setdefault(path.name, 0)
            found[name][path.name] += 1
    text = (SRC / "rafe_cards.cpp").read_text(encoding="utf-8")
    for name in sorted(found.keys() | CALLS.keys()):
        where, guard, why = CALLS.get(name, ({}, "", ""))
        check(found.get(name, {}) == where, f"{name}: called from {found.get(name, {})}, listed {where}")
        b = body(text, name)
        at = b.find(guard)
        check(bool(b) and at >= 0, f"{name}: has its guard ({why})")
        # what changes the game must come after it
        writes = [m.start() for m in re.finditer(r"PutU32|PutF32|player_moves::(?:AddMp|AddBox|Shove)|SaveLocked\(\);|ResetLocal\(player\)", b)]
        check(not guard or all(w > at for w in writes) or name == "OnStageChange", f"{name}: writes nothing before it")
    check(len(re.findall(r"\bL\.player = |ResetLocal\(player\);", text)) == 2 and "if (L.player != player) ResetLocal(player);" in body(text, "AfterPlayerStep"),
          "L.player is set in one place, after the guard of AfterPlayerStep")
    check(text.count("t_hidden = {") == 2 and "t_hidden = {sub, rb, skill, L.sub.Holds() ? attack : 0u};" in body(text, "ReadInput"), "buttons are only hidden while his own input is read")
    print(f"{bad} check(s) failed" if bad else "all passed")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
