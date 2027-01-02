#!/usr/bin/env python3
"""Which checks does this change need? The cheapest ones that prove it, and nothing else.

  python mod_workspace/tools/test_plan.py                 # this branch against origin/main
  python mod_workspace/tools/test_plan.py --base v3.2.6   # everything since a release
  python mod_workspace/tools/test_plan.py --files mod_workspace/patchers/gear.py ...
  python mod_workspace/tools/test_plan.py --run-offline   # also compile and run the offline tests it lists

Run it before every test session and again after every fix. It reads the diff only: no game, no PC needed.
The order is always: offline test, data check, one build, solo bots (side by side), one co-op session.
Stop at the last line it prints. `bot_test.py run` skips what already passed on the same build.

A changed file with no rule is listed under THINK: decide what could break, then add a rule here.
Offline test: mod_workspace/tools/tests/test_plan_test.py
"""
from __future__ import annotations

import argparse
import fnmatch
import os
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
os.environ.setdefault("HOD_BOT_ROOT", str(REPO))  # only the scenario list is needed, no installed game
sys.path.insert(0, str(Path(__file__).resolve().parent))
import bot_test  # noqa: E402

SRC = "mod_workspace/recomp_build/pkg/src/src/"
TESTS = "mod_workspace/tools/tests/"


@dataclass
class Rule:
    """files: names in src/ (or repo paths with a '/'); bots: "scenario --options"; look: what a person or a
    screenshot has to judge; note: how to keep the run small, or why nothing is needed."""
    files: str
    bots: tuple[str, ...] = ()
    look: str = ""
    note: str = ""


NOTHING = "no game needed"
RULES = [
    # ---- engine: one feature each
    Rule("boss_hud.*", ("boss_hp_bar --chapters 1",), note="other chapters only if the boss list changed"),
    Rule("hero_achievements_core.h", ("hero_achievements",), note="--cast = the characters whose rules changed"),
    Rule("achievements.* png_core.h", ("achievements_coop",), look="F6 > Collection > Achievements and a pop-up (one screenshot each)"),
    Rule("book_loadouts.cpp book_loadouts.h", ("book_loadouts",), look="the grimoire's first page and the list (one screenshot each)"),
    Rule("menu_pages.*", ("achievements", "database_menu"), look="the pages (the scenarios stop at each)"),
    Rule("database_row*.* game_text.h", ("database_menu",), look="the menu with the compendiums: eleven rows inside the box, the hand on ours"),
    Rule("card_aura*.*", ("aura",)),
    Rule("player_cards*.*", ("player_cards",), look="the lobby with both cards on, and the Player Cards tab in Customization and in F6 (one screenshot each)",
         note="python mod_workspace/tools/imgui_checks/run_player_cards_view.py first (seconds, no game: draws every card and the tab)"),
    Rule("prestige_rows.*", ("prestige_leave",), look="the lobby's book while its page turns: no Prestige on the other page"),
    Rule("prestige*.* game_text.h", ("prestige", "prestige_cut_early", "prestige_cut_late", "prestige_seal", "prestige_coop"), look="the page, Death and the new level, the row in both menus, the orbs on the lobby's cards",
         note="python mod_workspace/tools/imgui_checks/run_prestige_view.py first (seconds, no game)"),
    Rule("lobby_countdown*.*", ("lobby_countdown",), look="the banner in the lobby and over the shop, gold and red (one screenshot each); listen once"),
    Rule("database*.* book_canvas.* game_art_core.h", look="the database: the list, one item, one enemy, one character (bot action menu_page database=..., one screenshot each)",
         note="python mod_workspace/tools/imgui_checks/run_database_view.py first (seconds, no game: draws every page)"),
    Rule("card_rewards.*", ("card_rewards --cast 1,5,6,7",), look="the message and the Monster Compendium (one screenshot each)",
         note="5 = HP, damage, experience; 1 souls, 7 spells, 6 glyphs: only the ones that changed"),
    Rule("crits.cpp crits.h", ("crits", "crits_coop"), look="a crit's number beside a normal one (one screenshot)"),
    Rule("cards.*", ("aura_unlock", "yorick_skull"), note="needs a HRMOD_TEST_CARD_RATE=1 test build for the card win"),
    Rule("card_icons.* card_icon_art.h card_art.h", look="Monster Compendium (one screenshot)"),
    Rule("card_sound.*", look="listen once (--sound record)"),
    Rule("crush_scale.cpp crush_scale.h", ("dual_crush --difficulty legend",)),
    Rule("custom_gear_gfx.cpp custom_gear_moves.cpp", ("custom_gear --weapons IDS", "custom_gear_coop"),
         note="IDS = only the weapons whose code changed"),
    Rule("skill_levels.*", ("skill_levels --cast IDS", "skill_level_steps"), look="equipment menu: level bars (one screenshot)",
         note="IDS = 1 Soma, 2 Alucard, 6 Shanoa, 7 Charlotte, 8 Yoko, 9 Maria, 11 Fuma: only the ones that changed"),
    Rule("retired_skills_core.h", ("skill_levels_coop",), note="its offline test covers the save"),
    Rule("dead_loot.*", ("dead_loot",)),
    Rule("clean_spawn.*", ("clean_spawn",)),
    Rule("damage_meter.*", ("mvp_card", "meter_alone", "yorick_skull")),
    Rule("run_stats.*", ("results_card",)),
    Rule("endless.cpp endless.h", ("endless",), note="endless_over / endless_leave only if the end of a run changed"),
    Rule("enemy_speed.*", ("results_card",)),
    Rule("jukebox.*", ("jukebox_sync",)),
    Rule("jukebox_view.*", look="its pictures in all three looks (imgui_checks/run_jukebox_view.py --install; it also presses every button), then the small player once in the game"),
    Rule("level_up.*", ("level_up",)),
    Rule("map_ping.cpp map_ping.h pity.cpp pity.h", ("pity_ping --chapter 7 --hard",)),
    Rule("mastery_growth.cpp", ("mastery_growth --cast IDS",), note="IDS = only the characters that changed"),
    Rule("menu_modes.cpp menu_modes.h", ("menu_modes",), note="menu_modes_coop too if what the guest sees changed"),
    Rule("menu_tiers.cpp menu_tiers.h", ("menu_tiers",),
         note="menu_tiers_coop if what the guest sees changed, menu_tiers_locked if the unlocks did"),
    Rule("miser_ring.cpp", ("miser_ring",)),
    Rule("tough_ring.cpp", look="solo: get hit with one and two Tough Ring +1 on (0.12 s, 0.04 s stun; without 0.2 s)"),
    Rule("fly_xp.*", ("fly_xp",)),
    Rule("party_scale.cpp party_scale.h", ("party_scale",)),
    Rule("curses.cpp curses.h", ("curses",)),
    Rule("curses_page*.*", ("curses_page", "curses_page_coop"), look="the page and the X button on chapter select next to the Shop page (run_database_view.py ... curses:5:0 draws it without the game)"),
    Rule("practice.cpp practice.h", ("practice",), look="its row, the X page and the damage readout at the top left"),
    Rule("daily.cpp daily.h", ("daily", "daily_coop"), look="the row under Endless, and the preparation screen with it"),
    Rule("rival.cpp rival.h", ("rival", "rival_coop")),
    Rule("randomizer.cpp randomizer.h", ("rando",)),
    Rule("rush_loot_core.h", note="its offline test rolls the table"),
    Rule("sorin_moves.cpp sorin_moves.h", ("sorin_charge", "sorin_follow", "sorin_body", "sorin_moves"),
         note="sorin_dive instead if only the dive kick changed; sorin_stats if damage counting did, sorin_taunt if only the taunt did"),
    Rule("sorin_ultimate_core.h sorin_ultimate_fx.h sorin_ultimate_sound_core.h", ("sorin_ultimate", "sorin_ult_crush"), look="the clip of it, one sword is enough"),
    Rule("sorin_rise_core.h sorin_rise_fx.h sorin_lift*", ("sorin_rise", "sorin_air", "yorick_skull"), look="a clip of it, one sword is enough"),
    Rule("sorin_level9_core.h", ("sorin_level9",), look="the dash cut, counter and five blades at level 9, one clip"),
    Rule("sorin_skills.cpp sorin_skills.h", ("sorin_skills",),
         look="Sorin's skill page (Preparations > equipment): five names, icons, MP, level bars, description"),
    Rule("sorin_counter.h", ("sorin_counter", "sorin_counter --counter off", "sorin_air", "sorin_stance"),
         note="the counter draw; its rules alone: sorin_counter_core_test"),
    Rule("sorin_moves_fx.h", look="the changed effect (sorin_colours takes the pictures; solo clip is enough)"),
    Rule("sorin_fx_art.h", look="the changed effect (sorin_colours takes the pictures; solo clip is enough)"),
    Rule("sorin_crush.cpp sorin_crush.h", ("sorin_crush",)),
    Rule("sorin_movelist.*", look="F6 > Character > Sorin's Moves, playing him and not (`bot_test.py menu --keep-open`, one screenshot each)"),
    Rule("sorin_gear.cpp", ("sorin_gear",)),
    Rule("rafe.cpp rafe.h rafe_core.h", ("rafe",)),
    Rule("rafe_cards.cpp rafe_cards.h", ("rafe_cards_coop", "rafe_subweapon"), look="one clip of the four pairs",
         note="the co-op run holds every solo check too; the rules alone: rafe_cards_core_test"),
    Rule("rafe_menu.cpp rafe_menu.h", ("rafe_cards",),
         look="Rafe's skill page (Preparations > equipment): five rows, A on RB turns the Suit, bars, texts; the same page of Jonathan and Sorin"),
    Rule("rafe_movelist.*", look="F6 > Character > Rafe's Cards, playing him and not (`bot_test.py menu --keep-open`, one screenshot each)"),
    Rule("player_moves.*", ("rafe_cards",)),
    Rule("sorin_slot.*", ("sorin",)),
    Rule("sorin_sound.* game_voice.* weapon_sound.*", look="listen once, solo (--sound record)"),
    Rule("yamato_wave.* weapon_special.*", ("sorin_yamato",)),
    Rule("teammates.*", ("teammates",)),
    Rule("extras_packet.h", ("loot_feed", "palette_sync", "teammates", "mvp_card"),
         note="every extras packet starts with its header: one co-op run per kind of packet is enough"),
    Rule("voice_language.cpp voice_language.h", ("voice_language",), note="--cast 3,1 too if the loading changed"),
    Rule("tier_records.cpp tier_records.h", ("tier_records",), note="tier_records_coop if the co-op clear changed"),
    Rule("stage_flow.*", ("stage_flow", "boss_rush", "rush_skip --want-skip host,guest"),
         note="rush_skip --bots 1 --want-skip solo and rush_skip --skip-lost-acks too if the lobby skip changed"),
    Rule("netplay/*", ("stage_flow --delay-ms 120",)),
    Rule("skin_fx.h", ("palette_sync",)),
    Rule("guest_mem.h", ("aura", "aura_unlock", "sorin_crush", "sorin_gear", "results_card"),
         note="the shared memory reads: one run of each module that uses them"),
    Rule("extras_palette.*", ("palette_sync",), look="F6 > Character: the palette preview and a skin (one screenshot)"),
    Rule("pick_5bit.h", look="F6 > Character > Color Palettes: move a swatch's hue slider, then drag the circle; the slider stays (also Hair color)",
         note="python mod_workspace/tools/imgui_checks/run_palette_pick_harness.py first (seconds, no game)"),
    Rule("sorin_sword_icons.h", look="one of Sorin's swords in the equip menu (one screenshot)",
         note="made by sorin_art/sword_art.py; sorin_sword_art_test.py says if it is out of date"),
    Rule("asset_patch.* icon_sheet_core.h yamato_look_core.h yamato_id.h special_items.*",
         look="the item in the equip menu (one screenshot)"),
    Rule("ui_layout.* graphics_menu.* settings_tabs.h notice.* controls_menu.cpp online_menu.cpp",
         look="the changed panel (`bot_test.py menu --keep-open`, one screenshot)"),
    Rule("widescreen.h", look="one overlay that uses it, at 16:9 and at the aspect ratio it is for (docs/research/widescreen.md)"),
    Rule("game_dialog_nav.*", look="Exit Game box with keyboard and pad"),
    Rule("osk.cpp osk.h", look="type a name with a real pad in F6 > Settings > Online (one screenshot with the keyboard up)",
         note="python mod_workspace/tools/imgui_checks/run_osk_harness.py first (seconds, no game)"),
    Rule("ui_pad*", ("ui_pad",), note="with a controller connected; without one it proves nothing"),
    Rule("safe_file.h test_audio.h sorin_text.h rafe_text.h *_core.h", note="its offline test is the whole check"),
    Rule("testbot.* balance_probe.* test_audio.cpp", note="test driver only: rerun the one scenario that uses what changed"),
    Rule("update_check.* crash_log.* main.cpp harmonyrecomp_app.h controller_remap.* saves.* dlc.*",
         note="smoke_test.ps1 (starts, loads, no error in the log)"),
    Rule("framerate_fixes.cpp frame_step.h", ("fps_probe --fps-enemy NAME --fps-clean --fps-motion",),
         look="the place the fix is for, solo, at 144 FPS",
         note="NAME = each enemy whose fix changed, with --chapter of its stage (tools/fps_probe.py where NAME) "
              "and --fps-classes for its shots; then fps_probe.py motion on both CSVs: same speed and life"),
    Rule("fps_probe.*", ("fps_probe",), note="test bed only: one probe run shows it still logs"),
    Rule("game_fixes.* widescreen.cpp", look="the place the fix is for, solo"),
    # ---- data
    Rule("mod_workspace/patchers/gear.py mod_workspace/patchers/late_gear.py",
         note="numbers only: verify_mod is the whole check. A new weapon or base weapon: custom_gear --weapons IDS"),
    Rule("mod_workspace/patchers/randomizer.py", ("rando",)),
    Rule("mod_workspace/patchers/*.py mod_workspace/mod_config.json", note="verify_mod is the whole check"),
    # ---- art
    Rule("mod_workspace/tools/sorin_art/* mod_workspace/tools/build_sorin_*.py",
         note="pictures: a gif from the tool; new hit boxes: check_sorin_boxes.py, then sorin_body"),
    Rule("mod_workspace/tools/rafe_art/* mod_workspace/tools/build_rafe_menu.py", look="his page on character select and the HP bar face, HOD_RAFE=1",
         note="pictures only: Sorin's must come out as before (build_sorin_menu.py)"),
    # ---- never needs the game
    Rule("*.md docs/* PATCH_NOTES.md .gitignore .gitattributes .github/* mod_workspace/tools/* *.bat *.ps1", note=NOTHING),
    Rule("mod_workspace/build_mod.py mod_workspace/hod_paths.py mod_workspace/installs.py "
         "mod_workspace/publish_release.py mod_workspace/updater/* mod_workspace/mod_assets/*",
         note="one data build into the sandbox + verify_mod"),
    Rule("mod_workspace/recomp_build/*", note="one build + smoke_test.ps1"),
]

# The two files every feature hooks into: judged by the words in the changed lines, not by the file.
SHARED_FILES = ("mod_tiers.cpp", "mod_tiers.h", "mod_extras.cpp", "mod_extras.h")
WORDS = [
    (r"dupe|opener|ChestRoll|RerunChest", "chest_dupe"),
    (r"boss.?chest", "boss_chest"),
    (r"pity", "pity_ping --chapter 7 --hard"),
    (r"_hardplus|_legend|Redirect", "hard_plus"),
    (r"rando", "rando"),
    (r"palette|\.COL|live_col|skin", "palette_sync"),
    (r"BossRush|boss_rush|RushState", "boss_rush"),
    (r"endless", "endless"),
    (r"sell.?extras|SellMenu", "sell_extras"),
    (r"wishlist|teammate", "teammates"),
    (r"warp", "warp_spots --chapters 1"),
    (r"party_scal|party_boss", "party_scale"),
    (r"curses", "curses"),
    (r"loot.?feed", "loot_feed"),
    (r"achievements?::", "achievements_coop"),
    (r"menu_pages::", "achievements"),
    (r"database_row::", "database_menu"),
    (r"crits::|critical hits", "crits"),
    (r"card_rewards::", "card_rewards --cast 1,5,6,7"),
    (r"aura", "aura"),
    (r"sprite_preview|SpritePreview", "achievements"),  # opens Color Palettes (Soma); Sorin's preview: look in F6
    (r"Shielded|sorin_crush", "sorin_crush"),
]


@dataclass
class Plan:
    offline: list[str] = field(default_factory=list)      # test names
    build: bool = False
    data: bool = False
    bots: dict[str, set] = field(default_factory=dict)    # "scenario --options" -> files that ask for it
    looks: dict[str, set] = field(default_factory=dict)
    notes: dict[str, set] = field(default_factory=dict)
    think: list[str] = field(default_factory=list)


def offline_tests() -> list[str]:
    return sorted(p.name for p in (REPO / TESTS).glob("*test*.cpp"))


def tests_for(path: str) -> list[str]:
    """Offline tests that include this header, plus the test itself when it changed."""
    name = Path(path).name
    if path.startswith(TESTS):
        return [name] if name.endswith(".cpp") and (REPO / path).exists() else []
    if not (path.startswith(SRC) and name.endswith(".h")):
        return []
    return [t for t in offline_tests()
            if f'"{name}"' in (REPO / TESTS / t).read_text(encoding="utf-8")]


def rule_for(path: str) -> Rule | None:
    short = path[len(SRC):] if path.startswith(SRC) else None
    for rule in RULES:
        for pattern in rule.files.split():
            in_src = not any(c in pattern for c in "/") or pattern.startswith("netplay/")
            if short is not None and in_src and not pattern.endswith((".md", ".bat", ".ps1")) and fnmatch.fnmatch(short, pattern):
                return rule
            if short is None and fnmatch.fnmatch(path, pattern):
                return rule
    return None


def code_lines(diff: str) -> str:
    """The changed lines (and the function each hunk is in) without comments."""
    keep = [l for l in diff.splitlines() if l.startswith(("+", "-", "@@")) and not l.startswith(("+++", "---"))]
    return "\n".join(re.sub(r"//.*", "", l) for l in keep)


def make_plan(files: list[str], diff_of) -> Plan:
    plan = Plan()
    for path in files:
        name = Path(path).name
        plan.offline += [t for t in tests_for(path) if t not in plan.offline]
        code = path.startswith("mod_workspace/recomp_build/") and name.endswith((".cpp", ".h", ".txt", ".toml", ".py"))
        if code:
            body = re.sub(r"^@@.*$", "", code_lines(diff_of(path)), flags=re.M)
            if not re.search(r"^[+-][ \t]*\S", body, re.M) and diff_of(path):
                plan.notes.setdefault(f"comments only, {NOTHING}", set()).add(name)
                continue
            plan.build = True
        if path.startswith("mod_workspace/patchers/") or path == "mod_workspace/mod_config.json" \
                or path.startswith("mod_workspace/mod_assets/") or path == "mod_workspace/build_mod.py":
            plan.data = True
        if path.startswith(SRC) and name in SHARED_FILES:
            hits = [s for words, s in WORDS if re.search(words, code_lines(diff_of(path)), re.I)]
            for s in hits:
                plan.bots.setdefault(s, set()).add(name)
            if not hits:
                plan.think.append(f"{name}: shared file, and its changed lines name no feature a scenario covers")
            continue
        rule = rule_for(path)
        if rule is None:
            plan.think.append(path)
            continue
        for s in rule.bots:
            plan.bots.setdefault(s, set()).add(name)
        if rule.look:
            plan.looks.setdefault(rule.look, set()).add(name)
        if rule.note and rule.note != NOTHING:
            plan.notes.setdefault(rule.note, set()).add(name)
    return plan


def same_steps(specs: list[str], both: argparse.Namespace) -> bool:
    """Whether each one still does the same thing with the options of the others."""
    for spec in specs:
        alone = bot_test.build_parser().parse_args(["run", *spec.split()])
        scen = bot_test.SCENARIOS[alone.scenario]
        alone.bots = scen.bots
        shared = argparse.Namespace(**{**vars(both), "scenario": scen.name, "bots": scen.bots})
        if scen.build_steps(0, "host", alone) != scen.build_steps(0, "host", shared):
            return False
    return True


def sessions(specs: list[str]) -> list[tuple[int, list[str]]]:
    """[(bots, specs that share one session)]: as few game starts as the settings allow."""
    ap = bot_test.build_parser()
    groups: list[tuple[int, list[str]]] = []
    for spec in specs:
        args = ap.parse_args(["run", *spec.replace("IDS", "1").split()])
        scen = bot_test.SCENARIOS[args.scenario]
        for bots, group in groups:
            names = [g.split()[0] for g in group] + [scen.name]
            options = {o for g in [*group, spec] for o in [" ".join(g.split()[1:])]}
            if bots == scen.bots and len(options - {""}) <= 1 and "IDS" not in spec + " ".join(group):
                both = ap.parse_args(["run", ",".join(names), *" ".join(options - {""}).split()])
                try:
                    if same_steps([*group, spec], both) and \
                            not bot_test.why_not_together([bot_test.SCENARIOS[n] for n in names], both):
                        group.append(spec)
                        break
                except OSError:  # a scenario that needs the sandbox's data to write its steps
                    pass
        else:
            groups.append((scen.bots, [spec]))
    return sorted(groups, key=lambda g: g[0])


def command(specs: list[str]) -> str:
    options = next((o for o in (" ".join(s.split()[1:]) for s in specs) if o), "")
    return f"python mod_workspace/tools/bot_test.py run {','.join(s.split()[0] for s in specs)} {options}".rstrip()


def show(plan: Plan, files: list[str]) -> str:
    out = [f"{len(files)} changed file(s)."]
    n = 0

    def step(title: str, lines: list[str]) -> None:
        nonlocal n
        n += 1
        out.extend([f"{n}. {title}", *(f"     {l}" for l in lines)])
    if plan.offline:
        step("Offline tests (seconds, no game; --run-offline does them)", plan.offline)
    if plan.data:
        step("Data build + check", ["python mod_workspace/build_mod.py --build",
                                    "python mod_workspace/tools/verify_mod.py --target sandbox"])
    if plan.build:
        step("One exe build with every change of this round in it", ["powershell -File mod_workspace\\tools\\re\\build_exe.ps1"])
    groups = sessions(list(plan.bots))
    solo = [g for bots, g in groups if bots == 1]
    coop = [g for bots, g in groups if bots > 1]
    for title, gs in (("Solo bots, at the same time (each with its own --room)", solo), ("Co-op, last", coop)):
        if gs:
            step(title, [f"{command(g)}   <- {', '.join(sorted({f for s in g for f in plan.bots[s]}))}" for g in gs])
    if plan.looks:
        step("Look or listen once (clip or screenshot from a run above if it shows it)",
             [f"{k}   <- {', '.join(sorted(v))}" for k, v in plan.looks.items()])
    if plan.think:
        step("THINK: no rule for these. What could break, and what is the cheapest way to see it?", plan.think)
    if n == 0:
        out.append("Nothing to test: this change can't affect the game.")
    if plan.notes:
        out += ["Keep it small:", *(f"  - {', '.join(sorted(v))}: {k}" for k, v in plan.notes.items())]
    if n:
        out.append("All of it passed? Stop testing. A run that passed proves its line for this build; don't repeat it.")
    return "\n".join(out)


def git(*args: str) -> str:
    return subprocess.run(["git", "-C", str(REPO), *args], capture_output=True, text=True, encoding="utf-8",
                          errors="replace", check=True).stdout


def run_offline(names: list[str]) -> int:
    failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        for name in names:
            exe = Path(tmp) / (Path(name).stem + (".exe" if os.name == "nt" else ""))
            build = subprocess.run([os.environ.get("CXX", "clang++" if os.name == "nt" else "g++"), "-std=c++20", "-O1",
                                    "-I", str(REPO / SRC), str(REPO / TESTS / name), "-o", str(exe), *([] if os.name == "nt" else ["-lpthread", "-ldl", "-lm"])],
                                   capture_output=True, text=True)
            res = subprocess.run([str(exe)], capture_output=True, text=True, cwd=REPO) if build.returncode == 0 else build
            print(f"  {'PASS' if res.returncode == 0 else 'FAIL'}  {name}")
            if res.returncode:
                failed += 1
                print((res.stdout + res.stderr)[-2000:])
    return failed


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", default="origin/main", help="compare with this (default origin/main)")
    ap.add_argument("--files", nargs="+", help="plan for these files instead of the diff")
    ap.add_argument("--run-offline", action="store_true", help="compile and run the offline tests in the plan")
    args = ap.parse_args()
    if args.files:
        files, base = [f.replace("\\", "/") for f in args.files], None
    else:
        base = git("merge-base", args.base, "HEAD").strip()
        files = sorted({*git("diff", "--name-only", base).split("\n"),
                        *git("ls-files", "--others", "--exclude-standard").split("\n")} - {""})
    plan = make_plan(files, lambda p: git("diff", base, "--", p) if base else "")
    print(show(plan, files))
    return 1 if args.run_offline and run_offline(plan.offline) else 0


if __name__ == "__main__":
    sys.exit(main())
