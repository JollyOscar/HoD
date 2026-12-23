#!/usr/bin/env python3
"""Offline test of test_plan.py and of bot_test.py's shared sessions, fast menus and "already passed" list.
No game files needed:  python mod_workspace/tools/tests/test_plan_test.py"""
import os
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
os.environ["HOD_BOT_ROOT"] = str(REPO)
sys.path.insert(0, str(REPO / "mod_workspace" / "tools"))
import bot_test as B  # noqa: E402
import test_plan as T  # noqa: E402

fails = 0


def check(ok: bool, what: str) -> None:
    global fails
    if not ok:
        fails += 1
        print(f"FAIL  {what}")


def args_of(*argv: str):
    args = B.build_parser().parse_args(["run", *argv])
    args.bots = args.bots or B.SCENARIOS[args.scenario.split(",")[0]].bots
    return args


# ---- the plan: every source file has a rule, every scenario it names exists
for f in sorted((REPO / T.SRC).rglob("*")):
    path = f.relative_to(REPO).as_posix()
    if f.suffix in (".cpp", ".h") and f.name not in T.SHARED_FILES:
        check(T.rule_for(path) is not None, f"no rule for {path}")
for f in sorted((REPO / "mod_workspace" / "patchers").glob("*.py")):
    check(T.rule_for(f.relative_to(REPO).as_posix()) is not None, f"no rule for {f.name}")
specs = {s for r in T.RULES for s in r.bots} | {s for _, s in T.WORDS}
for spec in specs:
    B.build_parser().parse_args(["run", *spec.replace("IDS", "1").split()])  # exits on a wrong name or option


def plan_text(*files: str, diff: str = "") -> str:
    return T.show(T.make_plan(list(files), lambda p: diff), list(files))


check("Nothing to test" in plan_text("README.md", "docs/HOD_MECHANICS_AND_TECH.md", "PATCH_NOTES.md"), "docs need no test")
check("bot_test" not in plan_text(T.SRC + "cards_core.h"), "a rule header needs its offline test only")
check("cards_core_test.cpp" in plan_text(T.SRC + "cards_core.h"), "cards_core.h names its test")
check("bot_test" not in plan_text(T.SRC + "endless.cpp", diff="@@ x @@\n-  // old\n+  // new\n"), "comments need no test")
check("run chest_dupe" in plan_text(T.SRC + "mod_tiers.cpp", diff="@@ x @@\n+  dupe_window = 3;\n"), "shared file: by its words")
check("THINK" in plan_text(T.SRC + "mod_tiers.cpp", diff="@@ x @@\n+  int q = 3;\n"), "shared file without a known word")
both = plan_text(T.SRC + "party_scale.cpp", T.SRC + "damage_meter.cpp")
check("run party_scale,mvp_card" in both, "two co-op checks share a session")

# ---- shared sessions: same barriers on every bot, none used twice, one way through the menus
for fast in (True, False):
    B.use_menus(fast)
    for names in ("party_scale,mvp_card,stage_flow,boss_rush", "sorin_moves,stage_flow", "miser_ring,level_up",
                  "endless_leave,stage_flow", "sorin_body,miser_ring"):
        args = args_of(names)
        scens = B.session_order([B.SCENARIOS[n] for n in names.split(",")], args)
        check(B.why_not_together(scens, args) == "", f"{names}: {B.why_not_together(scens, args)}")
        syncs = []
        for i in range(args.bots):
            steps = B.session_steps(scens, i, "host" if i == 0 else "guest", args)
            syncs.append([s["name"] for s in steps if s["do"] == "sync"])
            check(len(set(syncs[-1])) == len(syncs[-1]), f"{names}: a barrier is used twice")
            check(sum(s.get("state") == "main_menu" and s.get("button") == "Start" for s in steps) == 1, f"{names}: boots once")
            check(sum(s["do"] == "mark" and s["name"].startswith("part_") for s in steps) == 2 * len(scens), f"{names}: marks")
        check(all(s == syncs[0] for s in syncs), f"{names}: host and guest pass the same barriers")
    order = B.session_order([B.SCENARIOS[n] for n in ("endless_leave", "stage_flow")], args_of("endless_leave,stage_flow"))
    check([s.name for s in order] == ["stage_flow", "endless_leave"], "the scenario that breaks up the team goes last")
B.use_menus(True)
for names in ("mvp_card,miser_ring", "mvp_card,results_card", "aura_unlock,stage_flow", "sorin_moves,sorin_stats",
              "menu_tiers,miser_ring", "stage_flow,tier_records_coop"):
    check(B.why_not_together([B.SCENARIOS[n] for n in names.split(",")], args_of(names)) != "", f"{names} must not share")
one = args_of("mvp_card")
check(B.session_steps([B.SCENARIOS["mvp_card"]], 0, "host", one) == B.SCENARIOS["mvp_card"].build_steps(0, "host", one),
      "a single scenario runs exactly as before")

# ---- the log of a shared session, cut into its scenarios
log = ("[t] boot line\n[t] [test] mark part_a_begin t=1\n[t] in a\n[t] [test] state: lobby_kind=1 peers=1\n"
       "[t] [test] mark part_a_end t=2\n[t] between\n[t] [test] mark part_b_begin t=3\n[t] in b\n")
a = B.part_log(log, "a")
check("boot line" in a and "in a" in a and "between" not in a and "in b" not in a, "part a holds its own lines")
check("[test] DONE ok (its part) lobby_kind=1 peers=1" in a, "part a ends with its last state")
check(B.part_log(log, "b") is None, "part b never ended")
check(B.lost_in_menus({"bot1": "[test] FAIL step 9", "bot2": "x"}), "lost in the menus")
check(not B.lost_in_menus({"bot1": "[test] sync guests_ready passed\n[test] FAIL step 60", "bot2": "x"}), "a real failure")

# ---- what passed is remembered for exactly this build
with tempfile.TemporaryDirectory() as tmp:
    B.ROOMS_DIR = Path(tmp)
    scen = B.SCENARIOS["mvp_card"]
    key = B.check_key(scen, one, "exe1", "data1")
    check(key == B.check_key(scen, args_of("mvp_card,party_scale"), "exe1", "data1"), "same check alone or in a session")
    check(key not in B.ledger(), "nothing passed yet")
    B.ledger({key: "now"})
    check(B.ledger().get(key) == "now", "remembered")
    for other in (B.check_key(scen, one, "exe2", "data1"), B.check_key(scen, one, "exe1", "data2"),
                  B.check_key(scen, args_of("mvp_card", "--delay-ms", "120"), "exe1", "data1"),
                  B.check_key(scen, args_of("mvp_card", "--bots", "3"), "exe1", "data1")):
        check(other not in B.ledger(), "another build or another test is not the same check")

    # The report of a session: one passes and is remembered, the one that never ran fails
    B.BOTS = Path(tmp) / "bots"
    pair = [B.Scenario("a", "", 1, lambda i, r, x: [], lambda logs, x: [("in a" in logs["bot1"], "a ran")]),
            B.Scenario("b", "", 1, lambda i, r, x: [], lambda logs, x: [])]
    bot = B.Bot("bot1", 0, "host", [])
    bot.dir.mkdir(parents=True)
    bot.log.write_text(log, encoding="utf-8")
    code = B.report(pair, [bot], {"bot1": "timed out"}, one, {"a": "ka", "b": "kb"})
    check(code == 1 and "ka" in B.ledger() and "kb" not in B.ledger(), "only the part that passed is remembered")

# ---- silent unless asked otherwise; every sound engine of the mod can be silenced
check(one.sound == "mute", "bots are silent by default")
for f in (REPO / T.SRC).glob("*.cpp"):
    check("ma_engine_init(" not in f.read_text(encoding="utf-8", errors="replace"), f"{f.name}: use test_audio::InitEngine")

print("all checks passed" if not fails else f"{fails} check(s) failed")
sys.exit(1 if fails else 0)
