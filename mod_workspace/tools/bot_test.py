#!/usr/bin/env python3
"""Automated co-op test bed (dev only): scripted "bot" game instances on this PC.

Each bot is a copy of the SANDBOX install (never stable) under <mod root>/bots/<name>/, with its
own user_data, netplay name and lobby port. A private copy of the HarmonyRecomp online server
runs on 127.0.0.1 so the bots find each other's rooms through the game's normal search, with
the mod's sideband channels (stage_flow, extras, jukebox) working as they do online. Every bot
runs a TOML step script through the exe's test driver (src/testbot.cpp, active only while
HRMOD_TEST_SCRIPT is set), and this tool collects the logs and prints PASS/FAIL.

Before a run: `python mod_workspace/tools/test_plan.py` says which checks a change needs.
  * Several scenarios in one session: `run mvp_card,party_scale` boots, opens the room and loads the menus once.
    Names in one run need the same number of bots and settings that don't contradict each other.
  * A check that passed is remembered (exe + data + steps + settings): asking for it again on the same build
    skips it (--again runs it anyway). After a failure the same command only repeats what hasn't passed.
  * Bots are silent: neither their own sound nor the mod's reaches the speakers, and Windows' volume stays as it is.
    `--sound record` keeps them silent and writes what each one would have played to <bot folder>/sound.wav.
  * Menus go as fast as the game answers. If the bots get lost there, the run starts over once at the old
    slow pace by itself (--safe-menus: slow from the start).

Usage (from the repo root):
  python mod_workspace/tools/bot_test.py list
  python mod_workspace/tools/bot_test.py run chest_dupe [--exe PATH] [--delay-ms 0] [--keep-open]
  python mod_workspace/tools/bot_test.py check chest_dupe     # re-check the last run's logs
  python mod_workspace/tools/bot_test.py menu                 # one bot: boot to the main menu, idle
  python mod_workspace/tools/bot_test.py stop                 # stop bots this tool started
  python mod_workspace/tools/bot_test.py clean                # delete bots/ (bot installs + logs)

Parallel rooms: every command takes --room NAME. A room has its own bots root (<mod root>/bots-NAME/),
its own private server and lobby ports (picked free automatically, or --server-port /
--lobby-port-base), its own sync barriers, logs and running.json, so several rooms can run at
once on one PC (e.g. `run chest_dupe --room a` and `run stage_flow --room b` in two shells).
Without --room everything is as before: bots/, server 47670, lobby ports 47700+.
Rooms never see each other: each one talks only to its own server. The mod's sideband channels
(47659/47661/47662) are virtual ports inside that server tunnel, not OS sockets, and the game
socket (1000 -> 49000) falls back to a free port in test mode, so neither needs an offset.
Load cap: runs on the PC (all rooms and worktrees) queue until their bots fit under
--max-instances (default 4) game instances; with other bots running, timed steps stretch x1.5.

Safety:
  * Refuses to launch while the STABLE install's game is running (the user is playing with
    friends) or while bots of the same room are still running. Other instances (sandbox, other
    rooms) are listed but allowed: they use other ports, and the tool checks that its server and
    lobby ports are free before it starts anything.
  * Bots start with SW_SHOWNOACTIVATE (no focus stealing) and ignore real controllers and the
    keyboard; the tool never sends input to any window.
  * Stops only the processes it started, by pid (also recorded in <bots root>/running.json).
  * Writes only under its bots root (bots/ or bots-<room>/). Reads the sandbox install and its game data.

Script steps (TOML [[step]] tables, `do = "<action>"`), see src/testbot.cpp:
  log text | state | mark name | wait ms
  press button [ms=100 gap_ms=150 count=1 game]  (game=true, also for wait: ms of game time)   buttons: A B X Y LB RB LT RT Back Start LS RS
  hold button | release button | release_all           Up Down Left Right, combos "A+B"; Toward = to the enemy of the last warp_enemy
  stick x y [ms]                               left stick, -1..1 (y up = +1)
  press_until button state [n every_ms timeout_ms]
  wait_for state [n timeout_ms required=true not=false]   not=true waits until the state is false
     states: main_menu database_row (the hand is on it, menu with the compendiums) menu_row (n = chapter under the hand on chapter select, 30 Boss Rush, 31 Endless, 32 daily challenge)
             lobby host_lobby guest_lobby solo_prep in_stage results online hosting
             peers (n = reachable peers) chapter (n = chapter) player (local player position known) hurt (has lost HP in this stage)
             book (a grimoire's first page) mod_page (one of the mod's own pages)
  sync name [bots timeout_ms]                  file barrier shared by all bots
  warp x y [label] | warp_boss [chapter outside_door] | expect_pos x y [tolerance]
  launch chapter [hard]                        host: start a chapter from the lobby (stage_flow)
  boss_rush start end tier [endless wave]      host: F6 "Start Boss Rush" (tier 0..3), or an Endless run (from wave)
  rush_stop | rush_state [label]               host: F6 Stop / End Endless Run; log Boss Rush + Endless state
  palette_scan [char=1]                        dev: log where guest memory holds that character's palettes
  kill_boss                                    force this client's boss chest out of idle
  ui_pad_storm [ms=30000]                      F6 open, rumble and forced repaints together; logs whether the window froze
  abort                                        end the game with abort(), like the SDK on a lost graphics device (crash file check)
  warp_boss_chest [dx dy state timeout_ms]     warp to the boss chest once it settled (state>=5)
  hp delta [until=dead tries=10] | tier n | return_lobby | restart_stage | follow path
  open_boss_chest [dx tries=6]                 warp onto the settled boss chest + RT, retried until results
  give gid [last count=1]                      add global item ids gid..last on the next prep screen
  sell_extras [keep=2 seed=true gold]          Sell Extras (F12 on a prep screen): runs on the next
                                               Single Player prep / lobby frame (seed: first give 9 of a few items, gold:
                                               then set gold to this)
  boss_bar [label]                             log the boss HP bar state (tracked boss, HP, visible)
  fight_boss [timeout_ms until=hurt|next_form|form|dead|below|landed form=N frac=0.5 min_y=1700]
                                               attack the tracked enemy until the bar's boss is hurt / at
                                               form N / dead / at frac x max HP or less / at y >= min_y
  boss_hp_set [hp=1 | frac=F]                  cheat: the bar's boss (current form) drops to hp (or F x max HP)
  meter [label]                                log the damage meter (own + party totals)
  ping | pings [label]                         send a co-op map ping (G key path) / log pings shown
  pity_set dry                                 pity protection: set this character's dry streak
  achievements [unlock] [popup] [label]        unlock = hand out one by its key (see achievements_core.h), popup = the sample pop-up; logs what this
                                               bot has and what is counted for it
  stale_spawn [plant=false fixed=true]         every co-op spawn finds the last state packet of this bot while it was dying (plant); fixed=false = without the fix
  crit_luck n                                  critical hits as if the player had n LCK (-1 = their own; bots start with 0 = none)
  blue_cards n [show]                          card rewards as if n blue cards were owned (-1 = the real number); show = the
                                               message for that step
  menu_page [tab] [close] [database] [label]   the mod's pages over the main menu: tab 0 Auras, 1 Color Palettes; logs open or closed;
                                               database = a page of the database book to open ("item:3:6", "char:1", "enemy:x1dr00")
  aura [id] [colour] [rainbow] [show_team] [label]  wear a card aura (id 0 = none) as if every card were owned; logs what is drawn
  teammates [label]                            log the teammate locator view (pos, dist, down, arrow)
  jukebox [op arg label]                       jukebox/mini player: op play N|play_pause|next|prev|seek S|
                                               shuffle|repeat|volume P|source N|rescan, then log its state
  wish type id [on=true]                       tick/untick a wishlist item (saves mod_extras.toml)
  dump_enemies [label name len follow]         log enemy objects as hex (RE probe)
  enemy_clock [op=start|stop label]            measure the dt the update loop gives enemies vs everything else
  fps rate [settle_ms=1500]                    frame rate limit at once, as F6 > Settings > Graphics (0 = unlocked)
  fps_probe [op=start|stop label seconds name bytes enemy_bytes wait=true]  log which object fields step per
                                               frame (src/fps_probe.h; tools/fps_probe.py reads it); motion=true: also
                                               every object's place per frame, fps_motion_<label>.csv in the game folder,
                                               with extra words watch / watch_shot ("62372,128"); hurt_ms=N: the enemy
                                               reacts to a hit every N ms; fields=false: only that
  sorin [act_as focus bright boxes label]       Sorin's moves: give them to this bot, set focus / the awakened diamonds, log counters
  probe op=start|stop [label peers]            balance harness: record every attack the player makes (peers=true: the
                                               others' attacks as this machine plays them), then log it
  skill_level char category id level [less]    bot's own save: a skill at level 9..15 (copies, or `less` experience short of it)
  chest_gives gid                             every chest this bot opens gives this item (0 = its own again)
  owned gid | equipped char slot              log the copies in the bot's own save / the item in one gear slot
  unlock_levels tier                          skill levels past 9: 0 none, 1 up to 12 (Hard+), 2 up to 15 (Legend), -1 as saved
  clear_chapter chapter [hard]                bot's own save, in memory: chapter beaten (6 = the shop's second stock)
  set_char char | set_equip char slot gid      bot's own save, in memory: character for the next stage / one gear slot
  equip_now slot gid [ms=700]                  in a stage: change one slot at once, like the book menu (gid 0 = empty)
  open_book                                    in a stage: the grimoire's menu, wherever the player is
  pick_loadout [n]                             in the list opened with X at a grimoire: row n (from 0)
  gear_now [label]                             in a stage: log the 15 items every player has on, as this bot sees them
  mana_full                                    in a stage: MP back to full
  god [on=true]                                nothing hurts this bot's own player (on top of the room's God Mode)
  status id [secs=3]                           in a stage: give it a status effect (2 = stone)
  dummy [on=true]                              the bar's boss gets its full HP back all the time
  wait_pose [min=5 timeout_ms=8000]            wait until the tracked enemy has that many body boxes (not turning around)
  arena [on=true label]                        log 10x/s the player's place and every collider that isn't a player's
  gear_stats char slot gid                     in a stage: log that character's stat totals wearing only this item
  set_mastery char category first [count level]  bot's own save: own these use-levelled skills at that level
  set_gold gold                                bot's own save: this much gold
  records [chapter=1 label hard_score hard_time]  log a chapter's four records; with hard_score: first put that Hard
                                               record into the bot's own save
  daily [chapter skip locked]                  it is the next day whose challenge is this chapter; locked = as if this PC didn't have it
  rival [op=state|arm|without|warp|wait_here|hp|skip label]  the curse Hunted: the character that comes after the player (rival.h)
  track_enemy name | warp_enemy [dx dy]        follow one enemy's live position, warp next to it

Limits: all bots share one PC and loopback, so real internet latency/loss is not tested;
--delay-ms adds a fixed one-way delay to every packet (bots are forced onto the server relay).
Menu navigation (title -> online room) is a button script in MENU_* below; recalibrate it if
the game's menus change.
"""
from __future__ import annotations

import argparse
import hashlib
import heapq
import inspect
import json
import math
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable

TOOLS = Path(__file__).resolve().parent
WORKSPACE = TOOLS.parent
sys.path.insert(0, str(WORKSPACE))

DRIVER_MARKER = b"test driver active"
LOOPBACK_MARKER = b"network sockets bind to loopback only"  # no Windows Firewall prompts
MUTE_MARKER = b"HRMOD_TEST_AUDIO"  # the mod's own clips and music can be silenced (src/test_audio.h)
SERVER_PORT = 47670          # private local online server (the public one uses 47660)
LOBBY_PORT_BASE = 47700      # bot i uses LOBBY_PORT_BASE + 2*i as netplay_port
# Rooms pick a free block: server ROOM_PORT_FIRST + k*ROOM_PORT_STEP, lobby ports +30.. after it.
# Stays below 48000 (the game socket's real ports start at 48000 + game port).
ROOM_PORT_FIRST, ROOM_PORT_STEP, ROOM_PORT_LAST = 47770, 50, 47970
MAX_BOTS_PER_ROOM = 8
# Load cap shared by every bot_test.py on the PC (all worktrees): 6 instances at once made the
# timed menu/launch steps miss (2026-12-19), so runs queue until the load fits.
ROOMS_DIR = Path(tempfile.gettempdir()) / "hod_bot_rooms"
DEFAULT_MAX_INSTANCES = 4
ROOM_NAME = re.compile(r"^[A-Za-z0-9_-]{1,32}$")
SW_SHOWNOACTIVATE = 4


# ---- Paths --------------------------------------------------------------------------

def mod_root() -> Path:
    """The main checkout (holds sandbox/); works from a git worktree too."""
    here = WORKSPACE.parent
    if os.environ.get("HOD_BOT_ROOT"):  # test_plan.py and the offline test: no game installed
        return Path(os.environ["HOD_BOT_ROOT"])
    if (here / "sandbox").is_dir():
        return here
    try:
        out = subprocess.run(["git", "-C", str(here), "rev-parse", "--path-format=absolute",
                              "--git-common-dir"], capture_output=True, text=True, check=True)
        root = Path(out.stdout.strip()).parent
        if (root / "sandbox").is_dir():
            return root
    except (OSError, subprocess.CalledProcessError):
        pass
    raise SystemExit("[ERROR] cannot find the mod root with a sandbox/ install")


ROOT = mod_root()
SANDBOX = Path(os.environ.get("HOD_BOT_SANDBOX") or ROOT / "sandbox")  # e.g. a worktree's private one
BOTS = ROOT / "bots"            # set per room by use_room()
ROOM = ""
STABLE_GAME = (ROOT / "game").resolve()
SERVER_DIR = WORKSPACE / "recomp_build" / "pkg" / "src" / "server"


def under(path: Path, parent: Path) -> bool:
    try:
        path.resolve().relative_to(parent.resolve())
        return True
    except ValueError:
        return False


def use_room(room: str | None) -> None:
    """Point every bot path (installs, logs, sync, running.json) at this room's bots root."""
    global BOTS, ROOM
    if not room:
        return
    if not ROOM_NAME.match(room):
        raise SystemExit("[ERROR] --room: letters, digits, '-' and '_' only (max 32)")
    ROOM, BOTS = room, ROOT / f"bots-{room}"


def must_be_bot_path(path: Path) -> Path:
    if not under(path, BOTS):
        raise SystemExit(f"[ERROR] refusing to write outside {BOTS}: {path}")
    return path


# ---- Processes ----------------------------------------------------------------------

def running_game_pids() -> list[tuple[int, str]]:
    """(pid, exe path) of every harmonyrecomp.exe on the PC."""
    cmd = ["powershell", "-NoProfile", "-Command",
           "Get-Process harmonyrecomp -ErrorAction SilentlyContinue | "
           "ForEach-Object { \"$($_.Id)`t$($_.Path)\" }"]
    out = subprocess.run(cmd, capture_output=True, text=True).stdout
    procs = []
    for line in out.splitlines():
        if "\t" in line:
            pid, path = line.split("\t", 1)
            procs.append((int(pid), path.strip()))
    return procs


def refuse_if_game_running() -> None:
    """Block only on the stable game (the user playing with friends) and on this room's own
    bots; anything else (sandbox, other rooms) uses other ports and may run alongside."""
    procs = running_game_pids()
    stable = [(pid, p) for pid, p in procs if p and under(Path(p), STABLE_GAME)]
    own = [(pid, p) for pid, p in procs if p and under(Path(p), BOTS)]
    if stable:
        lines = "\n".join(f"  pid {pid}: {path}" for pid, path in stable)
        raise SystemExit("[ABORT] the stable game is running (the user may be playing online); "
                         f"bots would take CPU from it:\n{lines}\nRun again once it is closed.")
    if own:
        lines = "\n".join(f"  pid {pid}: {path}" for pid, path in own)
        raise SystemExit(f"[ABORT] bots of this room ({BOTS.name}) are still running:\n{lines}\n"
                         "Wait for that run, use another --room, or `stop` it first.")
    others = [(pid, p) for pid, p in procs if (pid, p) not in own]
    for pid, path in others:
        print(f"  note: other instance running, allowed (pid {pid}: {path or '?'})")


# ---- Room queue (load cap across parallel runs) --------------------------------------

def _try_lock(fh) -> bool:
    try:
        if os.name == "nt":
            import msvcrt
            fh.seek(0)
            msvcrt.locking(fh.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(fh.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        return True
    except OSError:
        return False


def _unlock(fh) -> None:
    try:
        if os.name == "nt":
            import msvcrt
            fh.seek(0)
            msvcrt.locking(fh.fileno(), msvcrt.LK_UNLCK, 1)
        else:
            import fcntl
            fcntl.flock(fh.fileno(), fcntl.LOCK_UN)
    except OSError:
        pass


def _lock_blocking(fh, timeout_s: float = 60) -> None:
    end = time.monotonic() + timeout_s
    while not _try_lock(fh):
        if time.monotonic() > end:
            raise SystemExit(f"[ABORT] could not lock {fh.name}")
        time.sleep(0.2)


class RoomTicket:
    """One running bot_test.py run, visible to every other run on the PC. The OS lock on
    slotK.lock lives as long as this process (also if it crashes); slotK.json says what it is."""

    def __init__(self, n: int):
        ROOMS_DIR.mkdir(parents=True, exist_ok=True)
        self.n = n
        for k in range(64):
            fh = open(ROOMS_DIR / f"slot{k}.lock", "a+")
            if _try_lock(fh):
                self.fh, self.info = fh, ROOMS_DIR / f"slot{k}.json"
                self.write("waiting")
                return
            fh.close()
        raise SystemExit("[ABORT] 64 bot runs already registered")

    def write(self, state: str) -> None:
        self.info.write_text(json.dumps({"state": state, "n": self.n, "root": str(BOTS),
                                         "room": ROOM, "pid": os.getpid()}), encoding="utf-8")

    def release(self) -> None:
        self.info.unlink(missing_ok=True)
        _unlock(self.fh)
        self.fh.close()


def running_rooms(me: RoomTicket) -> list[dict]:
    """Other live runs that have started their bots."""
    rooms = []
    for info in ROOMS_DIR.glob("slot*.json"):
        if info == me.info:
            continue
        with open(info.with_suffix(".lock"), "a+") as fh:
            if _try_lock(fh):             # nobody holds it: stale entry of a dead run
                _unlock(fh)
                continue
        try:
            d = json.loads(info.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if d.get("state") == "running":
            rooms.append(d)
    return rooms


def is_bot_exe(path: str) -> bool:
    return any(part.lower() == "bots" or part.lower().startswith("bots-")
               for part in Path(path).parts[:-1])


def wait_for_room_slot(n: int, max_instances: int, queue_timeout_s: int) -> tuple[RoomTicket, int]:
    """Queue until this run's n bots fit next to the bots already running anywhere on the PC
    (max_instances game instances; a run that is alone always starts). Returns the ticket
    (hold it while the bots run) and how many other bot instances run alongside."""
    me = RoomTicket(n)
    start, last_note = time.monotonic(), 0.0
    with open(ROOMS_DIR / "admit.lock", "a+") as admit:
        while True:
            _lock_blocking(admit)
            try:
                rooms = running_rooms(me)
                roots = [Path(r["root"]) for r in rooms]
                listed = sum(int(r.get("n", 0)) for r in rooms)
                # Bots of runs that keep no ticket (older tooling, --keep-open runs that ended).
                stray = sum(1 for _pid, p in running_game_pids()
                            if p and is_bot_exe(p) and not under(Path(p), BOTS)
                            and not any(under(Path(p), r) for r in roots))
                others = listed + stray
                if others == 0 or others + n <= max_instances:
                    me.write("running")
                    return me, others
            finally:
                _unlock(admit)
            waited = time.monotonic() - start
            if waited > queue_timeout_s:
                me.release()
                raise SystemExit(f"[ABORT] waited {int(waited)} s for a free bot slot "
                                 f"({others} bot instance(s) still running)")
            if waited - last_note >= 60 or last_note == 0.0:
                last_note = waited or 0.001
                print(f"  queued: {others} other bot instance(s) running, cap {max_instances}; "
                      f"waiting ({int(waited)} s)", flush=True)
            time.sleep(10)


def slow_steps(steps: list[dict], factor: float) -> list[dict]:
    """Stretch button gaps, poll intervals and timeouts for a loaded PC."""
    if factor == 1.0:
        return steps
    out = []
    for st in steps:
        st = dict(st)
        # Not plain waits: scenarios use them for exact offsets (e.g. guest +300 ms).
        for k in ("gap_ms", "every_ms", "timeout_ms"):
            if isinstance(st.get(k), int):
                st[k] = int(st[k] * factor)
        out.append(st)
    return out


def udp_ports_in_use() -> set[int]:
    """Local UDP ports bound by any process, from `netstat` (no socket of our own: a probe bind
    on 0.0.0.0 makes Windows Firewall ask to allow python.exe, an admin/UAC prompt)."""
    try:
        out = subprocess.run(["netstat", "-an", "-p", "UDP"], capture_output=True, text=True,
                             timeout=20).stdout
    except (OSError, subprocess.SubprocessError):
        return set()
    used = set()
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0].upper() == "UDP" and ":" in parts[1]:
            try:
                used.add(int(parts[1].rsplit(":", 1)[1]))
            except ValueError:
                pass
    return used


def ports_free(server_port: int, lobby_base: int, n: int, used: set[int] | None = None) -> bool:
    used = udp_ports_in_use() if used is None else used
    return server_port not in used and all(lobby_base + 2 * i not in used for i in range(n))


def hold_port(port: int) -> socket.socket | None:
    """Keep the server port claimed while the bots are prepared, so a room starting at the same
    time picks another block. Released just before the server binds it."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.bind(("127.0.0.1", port))
        return s
    except OSError:
        s.close()
        return None


def pick_ports(args: argparse.Namespace, n: int) -> tuple[int, int, socket.socket | None]:
    """(server port, lobby port base, claim) for this run. Explicit flags win; a room without
    flags takes the first free block; no room keeps the classic 47670 / 47700."""
    server, lobby = args.server_port, args.lobby_port_base
    if server or lobby or not ROOM:
        server = server or SERVER_PORT
        lobby = lobby or (server + 30 if args.server_port else LOBBY_PORT_BASE)
        if not ports_free(server, lobby, n):
            raise SystemExit(f"[ABORT] UDP port {server} (server) or {lobby}..{lobby + 2 * (n - 1)} "
                             "(lobby) is in use, probably by another bot room. Use --room NAME "
                             "for automatic free ports, or --server-port / --lobby-port-base.")
        return server, lobby, hold_port(server)
    used = udp_ports_in_use()
    for server in range(ROOM_PORT_FIRST, ROOM_PORT_LAST + 1, ROOM_PORT_STEP):
        if ports_free(server, server + 30, n, used):
            claim = hold_port(server)
            if claim:
                return server, server + 30, claim
    raise SystemExit("[ABORT] no free port block for another bot room (all "
                     f"{ROOM_PORT_FIRST}..{ROOM_PORT_LAST} taken)")


def record_running(entries: list[dict]) -> None:
    BOTS.mkdir(parents=True, exist_ok=True)
    (BOTS / "running.json").write_text(json.dumps(entries, indent=2), encoding="utf-8")


def stop_recorded() -> int:
    path = BOTS / "running.json"
    if not path.exists():
        return 0
    entries = json.loads(path.read_text(encoding="utf-8"))
    live = {pid: exe for pid, exe in running_game_pids()}
    stopped = 0
    for e in entries:
        pid = int(e["pid"])
        if e.get("kind") == "game":
            exe = live.get(pid)
            # Only our own bot exes: never the stable/sandbox game, even if a pid was reused.
            if not exe or not under(Path(exe), BOTS):
                continue
        subprocess.run(["taskkill", "/PID", str(pid), "/T", "/F"], capture_output=True)
        stopped += 1
    path.unlink(missing_ok=True)
    return stopped


# ---- Bot installs ---------------------------------------------------------------------

def link_or_copy_tree(src: Path, dst: Path) -> None:
    """Read-only game files (dlc/): hard links when possible, copies otherwise."""
    for dirpath, _dirs, files in os.walk(src):
        rel = Path(dirpath).relative_to(src)
        (dst / rel).mkdir(parents=True, exist_ok=True)
        for f in files:
            s, d = Path(dirpath) / f, dst / rel / f
            if d.exists():
                continue
            try:
                os.link(s, d)
            except OSError:
                shutil.copy2(s, d)


def set_toml_keys(text: str, values: dict[str, object]) -> str:
    """Replaces/sets top-level `key = value` lines (before the first [table])."""
    def fmt(v: object) -> str:
        if isinstance(v, bool):
            return "true" if v else "false"
        if isinstance(v, (int, float)):
            return str(v)
        if isinstance(v, (list, tuple)):
            return "[" + ", ".join(fmt(x) for x in v) + "]"
        return "'" + str(v) + "'" if "\\" in str(v) else json.dumps(str(v))

    lines = text.splitlines()
    table_at = next((i for i, l in enumerate(lines) if l.strip().startswith("[")), len(lines))
    head, tail = lines[:table_at], lines[table_at:]
    done = set()
    for i, line in enumerate(head):
        m = re.match(r"\s*([A-Za-z0-9_]+)\s*=", line)
        if m and m.group(1) in values:
            head[i] = f"{m.group(1)} = {fmt(values[m.group(1)])}"
            done.add(m.group(1))
    for k, v in values.items():
        if k not in done:
            head.append(f"{k} = {fmt(v)}")
    return "\n".join(head + tail) + "\n"


@dataclass
class Bot:
    name: str
    index: int
    role: str                      # "host" or "guest"
    steps: list[dict]
    dir: Path = field(init=False)

    def __post_init__(self) -> None:
        self.dir = BOTS / self.name

    @property
    def game(self) -> Path:
        return self.dir / "game"

    @property
    def user_data(self) -> Path:
        return self.dir / "user_data"

    @property
    def log(self) -> Path:
        return self.dir / "bot.log"

    def rolled_logs(self) -> list[Path]:
        """The game starts a new file at 5 MB: bot.1.log is the piece before bot.log. Oldest first."""
        return sorted(self.dir.glob("bot.*.log"), key=lambda p: int(p.suffixes[0][1:]), reverse=True)

    def whole_log(self) -> str:
        return "".join(p.read_text(encoding="utf-8", errors="replace") for p in [*self.rolled_logs(), self.log] if p.exists())

    @property
    def script(self) -> Path:
        return self.dir / "script.toml"


def replace_palette_tables(text: str, tables: str) -> str:
    """Drops every [palette.cN] table of a mod_extras.toml and appends `tables` instead."""
    out, skip = [], False
    for line in text.splitlines():
        if line.strip().startswith("["):
            skip = line.strip().startswith("[palette.")
        if not skip:
            out.append(line)
    return "\n".join(out).rstrip() + "\n\n" + tables.strip() + "\n"


def prepare_bot(bot: Bot, exe: Path, mod_settings: dict, extras_settings: dict,
                server_port: int = SERVER_PORT, lobby_port_base: int = LOBBY_PORT_BASE,
                palette_tables: str | None = None, keep_save: bool = False) -> None:
    src_game, src_ud = SANDBOX / "game", SANDBOX / "user_data"
    must_be_bot_path(bot.dir).mkdir(parents=True, exist_ok=True)
    bot.game.mkdir(exist_ok=True)
    for f in src_game.iterdir():
        if f.is_file() and f.name not in ("harmonyrecomp.exe", "harmonyrecomp.toml") \
                and f.suffix != ".log":
            d = bot.game / f.name
            if not d.exists() or d.stat().st_size != f.stat().st_size \
                    or d.stat().st_mtime < f.stat().st_mtime:
                shutil.copy2(f, d)
    if (src_game / "dlc").is_dir():
        link_or_copy_tree(src_game / "dlc", bot.game / "dlc")
    shutil.copy2(exe, bot.game / "harmonyrecomp.exe")

    # user_data: DLC packages copied once; profile, saves and settings fresh every run.
    ud = must_be_bot_path(bot.user_data)
    ud.mkdir(exist_ok=True)
    if not keep_save:
        for own in ("mod_records.toml", "mod_daily.toml"):  # the sandbox may have none to put over it
            (ud / own).unlink(missing_ok=True)
    for item in src_ud.iterdir():
        if item.name in ("cache", "jukebox_cache", "logs"):
            continue
        dst = ud / item.name
        # --keep-save: go on with what this bot saved in its last run (never the sandbox's own saves)
        if keep_save and dst.exists() and item.name != "0000000000000000" and \
                re.fullmatch(r"[0-9A-F]{16}|mod_records\.toml", item.name):
            continue
        if item.name == "0000000000000000":
            if not dst.exists():
                shutil.copytree(item, dst)
                continue
            # the mod's data build rewrites some DLC tables: refresh what differs from the sandbox
            for f in (*item.rglob("*.dat"), *item.rglob("*.txrc")):
                d = dst / f.relative_to(item)
                a = f.stat()
                b = d.stat() if d.exists() else None
                if b is None or b.st_size != a.st_size or b.st_mtime != a.st_mtime:
                    d.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(f, d)
            continue
        if dst.is_dir():
            shutil.rmtree(must_be_bot_path(dst))
        elif dst.exists():
            dst.unlink()
        if item.is_dir():
            shutil.copytree(item, dst)
        else:
            shutil.copy2(item, dst)
    prog = ud / "mod_progress.toml"
    prog.write_text(set_toml_keys(prog.read_text(encoding="utf-8") if prog.exists() else "",
                                  mod_settings), encoding="utf-8")
    extras = ud / "mod_extras.toml"
    extras_text = set_toml_keys(extras.read_text(encoding="utf-8") if extras.exists() else "",
                                extras_settings)
    if palette_tables is not None:
        extras_text = replace_palette_tables(extras_text, palette_tables)
    extras.write_text(extras_text, encoding="utf-8")

    cfg_src = src_game / "harmonyrecomp.toml"
    cfg = cfg_src.read_text(encoding="utf-8") if cfg_src.exists() else ""
    cfg = set_toml_keys(cfg, {
        "game_data_root": str(src_game / "assets"),
        "user_data_root": str(ud),
        "cache_path": str(ud / "cache"),
        "netplay_enabled": True,
        "netplay_name": bot.name,
        "netplay_server": f"127.0.0.1:{server_port}",
        "netplay_public_rooms": True,
        "netplay_port": lobby_port_base + 2 * bot.index,
        "netplay_peers": "",
        "netplay_ip": "",
        "fullscreen": False,
        "window_width": int(os.environ.get("HOD_BOT_WINDOW", "800x450").split("x")[0]),
        "window_height": int(os.environ.get("HOD_BOT_WINDOW", "800x450").split("x")[1]),
        "resolution_scale": 1,
        "vsync_rate": 60,
        "check_for_updates": False,
    })
    (bot.game / "harmonyrecomp.toml").write_text(cfg, encoding="utf-8")
    # HOD_NODLC=bot2: that bot has no Fuma and no Ch11 DLC (take the two packages out of the sandbox's
    # game/dlc for the run too, or the game installs them again)
    if bot.name in os.environ.get("HOD_NODLC", "").split(","):
        for h in ("4409D8560E8F59DEDB448006A29C59A848CD5EE358", "E939382FFF0128B6E9FBA68C8F1BDB186EA8ABA758"):
            for d in (ud / "0000000000000000/58410A7A/00000002" / h, bot.game / "dlc" / h):
                must_be_bot_path(d)
                shutil.rmtree(d) if d.is_dir() else d.unlink(missing_ok=True)
            (ud / "0000000000000000/58410A7A/Headers/00000002" / (h + ".header")).unlink(missing_ok=True)
    bot.script.write_text(steps_to_toml(bot.steps), encoding="utf-8")
    for old in [*bot.rolled_logs(), bot.log]:
        old.unlink(missing_ok=True)


def steps_to_toml(steps: list[dict]) -> str:
    out = ["# Generated by bot_test.py"]
    for s in steps:
        out.append("[[step]]")
        for k, v in s.items():
            if isinstance(v, bool):
                out.append(f"{k} = {'true' if v else 'false'}")
            elif isinstance(v, (int, float)):
                out.append(f"{k} = {v}")
            else:
                out.append(f"{k} = {json.dumps(str(v))}")
        out.append("")
    return "\n".join(out)


# ---- Local online server (with optional artificial delay) ------------------------------

def serve(port: int, delay_ms: int, log_path: str) -> None:
    import logging
    sys.path.insert(0, str(SERVER_DIR))
    import hrnp_server as hrnp  # the server friends use, unchanged

    logging.basicConfig(filename=log_path, level=logging.INFO,
                        format="%(asctime)s %(levelname)s %(message)s")

    class DelayServer(hrnp.Server):
        """Holds every relayed game packet for delay_ms before forwarding it."""

        def __init__(self, sock: socket.socket, delay: float):
            super().__init__(sock)
            self.delay = delay
            self.queue: list = []
            self.seq = 0

        def send(self, addr, data: bytes) -> None:
            if self.delay > 0 and len(data) >= 6 and data[5] == hrnp.RELAYED:
                heapq.heappush(self.queue, (time.monotonic() + self.delay, self.seq, addr, data))
                self.seq += 1
                return
            super().send(addr, data)

        def run(self) -> None:
            last_expire = time.monotonic()
            while True:
                timeout = 0.05
                if self.queue:
                    timeout = max(0.0005, min(timeout, self.queue[0][0] - time.monotonic()))
                self.sock.settimeout(timeout)
                try:
                    data, addr = self.sock.recvfrom(2048)
                    try:
                        self.handle(data, addr)
                    except Exception:  # noqa: BLE001 - keep serving
                        hrnp.log.exception("bad packet from %s", addr)
                except socket.timeout:
                    pass
                except ConnectionResetError:
                    pass
                now = time.monotonic()
                while self.queue and self.queue[0][0] <= now:
                    _, _, addr, data = heapq.heappop(self.queue)
                    hrnp.Server.send(self, addr, data)
                if now - last_expire > 5.0:
                    last_expire = now
                    self.expire()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("127.0.0.1", port))
    hrnp.log.info("bot test server on 127.0.0.1:%d, relay delay %d ms", port, delay_ms)
    DelayServer(sock, delay_ms / 1000.0).run()


# ---- Menu scripts (calibrate against the real game) -----------------------------------

# Title screen -> main menu. "Start" works on the title; A also advances any splash.
BOOT = [
    {"do": "wait", "ms": 3000},
    {"do": "press_until", "button": "Start", "state": "main_menu", "every_ms": 1500,
     "timeout_ms": 180000},
    {"do": "wait", "ms": 1500},
    {"do": "state"},
]
# Main menu -> online room. Calibrated 2026-12-18 with screenshots (menu --follow):
#   Main menu: Single Player / Multiplayer / Leaderboards / ...
#   Multiplayer: Co-op Mode / Survival Mode / Xbox LIVE Party
#   Co-op Mode: Quick Match / Custom Match / Create a Team
#   Create a Team: Player Max / Private Slots / Country / Difficulty / Chapter / Create Team
#   Host lobby: Invite to Team / Finalize Team / Disband -> after Finalize:
#               Preparations / Ready / Start the Game / Disband This Team
#   Guest lobby: Preparations / Ready / Redo Preparations / Leave This Team
MENU_HOST = [
    {"do": "press", "button": "Down", "gap_ms": 600},                # -> Multiplayer
    {"do": "press", "button": "A", "gap_ms": 2500},
    {"do": "press", "button": "A", "gap_ms": 2500},                  # Co-op Mode
    {"do": "press", "button": "Down", "count": 2, "gap_ms": 500},    # -> Create a Team
    {"do": "press", "button": "A", "gap_ms": 3000},
    {"do": "press", "button": "Down", "count": 5, "gap_ms": 400},    # -> Create Team
    {"do": "press", "button": "A", "gap_ms": 5000},
]
# Host, once every guest is in: Finalize Team, then Ready and Start the Game.
HOST_FINALIZE = [
    {"do": "press", "button": "Down", "gap_ms": 600},                # -> Finalize Team
    {"do": "press", "button": "A", "gap_ms": 4000},
]
GUEST_LEAVE = [
    {"do": "press", "button": "Up", "gap_ms": 1000},                 # Preparations -> Leave This Team
    {"do": "press", "button": "A", "gap_ms": 2000},
    {"do": "press", "button": "A", "gap_ms": 4000},                  # "Leave this team?" Yes
]
HOST_READY_START = [
    {"do": "press", "button": "Down", "gap_ms": 500},                # -> Ready
    {"do": "press", "button": "A", "gap_ms": 3000},
    {"do": "press", "button": "Down", "gap_ms": 500},                # -> Start the Game
    {"do": "press", "button": "A", "gap_ms": 3000},
]
MENU_GUEST = [
    {"do": "press", "button": "Down", "gap_ms": 600},                # -> Multiplayer
    {"do": "press", "button": "A", "gap_ms": 2500},
    {"do": "press", "button": "A", "gap_ms": 2500},                  # Co-op Mode
    {"do": "press", "button": "A", "gap_ms": 6000},                  # Quick Match (joins the room)
]
GUEST_READY = [
    {"do": "press", "button": "Down", "gap_ms": 500},                # -> Ready
    {"do": "press", "button": "A", "gap_ms": 3000},
]

SAFE_MENUS = {"BOOT": list(BOOT), "MENU_HOST": list(MENU_HOST), "HOST_FINALIZE": list(HOST_FINALIZE),
              "MENU_GUEST": list(MENU_GUEST), "GUEST_READY": list(GUEST_READY)}
# The same presses without the spare time: every page opens within 0.3 s of its press (logs of 40 runs), and
# where the game needs longer (creating the room, searching for it) the script waits for that very thing.
FAST_MENUS = {
    "BOOT": [{"do": "wait", "ms": 1500},
             {"do": "press_until", "button": "Start", "state": "main_menu", "every_ms": 700, "timeout_ms": 180000},
             {"do": "wait", "ms": 700},
             {"do": "state"}],
    "MENU_HOST": [{"do": "press", "button": "Down", "gap_ms": 300},
                  {"do": "press", "button": "A", "gap_ms": 900},
                  {"do": "press", "button": "A", "gap_ms": 900},
                  {"do": "press", "button": "Down", "count": 2, "gap_ms": 250},
                  {"do": "press", "button": "A", "gap_ms": 1000},
                  {"do": "press", "button": "Down", "count": 5, "gap_ms": 200},
                  {"do": "press", "button": "A", "gap_ms": 500},
                  {"do": "wait_for", "state": "hosting", "timeout_ms": 20000},
                  {"do": "wait", "ms": 700}],
    "HOST_FINALIZE": [{"do": "press", "button": "Down", "gap_ms": 300},
                      {"do": "press", "button": "A", "gap_ms": 1500}],
    "MENU_GUEST": [{"do": "press", "button": "Down", "gap_ms": 300},
                   {"do": "press", "button": "A", "gap_ms": 900},
                   {"do": "press", "button": "A", "gap_ms": 900},
                   {"do": "press", "button": "A", "gap_ms": 500},
                   {"do": "wait_for", "state": "peers", "n": 1, "timeout_ms": 30000},
                   {"do": "wait", "ms": 1500}],
    "GUEST_READY": [{"do": "press", "button": "Down", "gap_ms": 300},
                    {"do": "press", "button": "A", "gap_ms": 900}],
}


def use_menus(fast: bool) -> None:
    """Fills the menu scripts in place (scenarios hold on to these lists)."""
    for name, steps in (FAST_MENUS if fast else SAFE_MENUS).items():
        globals()[name][:] = [dict(s) for s in steps]


# The same in Survival Mode, whose Create a Team page has no Chapter line
SURVIVAL_HOST = [*MENU_HOST[:2], {"do": "press", "button": "Down", "gap_ms": 600}, *MENU_HOST[2:5],
                 {**MENU_HOST[5], "count": 4}, *MENU_HOST[6:]]
SURVIVAL_GUEST = [*MENU_GUEST[:2], {"do": "press", "button": "Down", "gap_ms": 600}, *MENU_GUEST[2:]]


def into_room(role: str, n_bots: int, survival: bool = False) -> list[dict]:
    """Every bot ends in the finalized team lobby, guests Ready. The host then starts a stage
    (`launch`, or HOST_READY_START for the lobby's own chapter)."""
    steps = list(BOOT)
    if role == "host":
        steps += SURVIVAL_HOST if survival else MENU_HOST
        steps += [{"do": "sync", "name": "room_open"}]
        if n_bots > 1:  # n = 0 would wait for one
            steps += [{"do": "wait_for", "state": "peers", "n": n_bots - 1, "timeout_ms": 180000}]
        steps += [{"do": "sync", "name": "all_joined", "timeout_ms": 240000},
                  {"do": "wait", "ms": 2000}]
        steps += HOST_FINALIZE
        steps += [{"do": "sync", "name": "finalized"},
                  {"do": "sync", "name": "guests_ready", "timeout_ms": 60000}]
    else:
        steps += [{"do": "sync", "name": "room_open"}]
        steps += SURVIVAL_GUEST if survival else MENU_GUEST
        steps += [{"do": "sync", "name": "all_joined", "timeout_ms": 240000},
                  {"do": "sync", "name": "finalized"},
                  {"do": "wait", "ms": 2000}]
        steps += GUEST_READY
        steps += [{"do": "sync", "name": "guests_ready", "timeout_ms": 60000}]
    steps += [{"do": "state"}]
    return steps


# ---- Scenarios ----------------------------------------------------------------------

@dataclass
class Scenario:
    name: str
    about: str
    bots: int
    build_steps: Callable[[int, str, argparse.Namespace], list[dict]]
    check: Callable[[dict[str, str], argparse.Namespace], list[tuple[bool, str]]]
    mod_settings: dict = field(default_factory=dict)
    extras_settings: dict = field(default_factory=dict)
    timeout_s: int = 900
    host_mod_settings: dict = field(default_factory=dict)  # on top of mod_settings, host only
    palettes: Callable[[str, argparse.Namespace], str] | None = None  # (role, args) -> palette tables
    prepare: Callable[["Bot", argparse.Namespace], None] | None = None  # extra per-bot setup


def chapter_chests(chapter: int, hard: bool, kind: str) -> list[tuple[int, int]]:
    """(x, y) of the chapter's chests of one kind (blue, boss, gold, ...), from the stage file."""
    from patchers.drops import STAGE_CHAPTER, classify_chest
    from patchers.ssd_editor import SsdFile
    stem = next(s for s, (ch, h) in STAGE_CHAPTER.items() if ch == chapter and h == hard)
    path = SANDBOX / "game" / "assets" / "data" / "stage" / f"{stem}.dat"
    ssd = SsdFile.load(path)
    boss = ssd.boss_chest(stem)
    return [(c.x, c.y) for c in ssd.chests() if classify_chest(stem, c, boss) == kind]


# Chests the bots open in Ch1 Normal: (colour, index into chapter_chests(1, False, colour), guest's
# RT press after the host's in ms). Blue chest 2 of the stage file, (1918, 1854), sits in a pocket
# the warp check pushes the player out of. Ch1 Normal blue chests all give Water of Life (a stage
# item, not inventory), so the purple chest (one 100% inventory item) is the loot feed check.
DUPE_PLAN = (("blue", 0, 0), ("blue", 1, 300), ("blue", 3, 1500), ("purple", 0, 0))
BOSS_SYNC_WINDOW_MS = 500   # Co-op Boss Chest Sync Bonus, Classic
LATENCY_ALLOWANCE_MS = 400


def chest_dupe_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000},
              {"do": "state"}]
    for k, (kind, index, offset) in enumerate(DUPE_PLAN):
        chests = chapter_chests(1, False, kind)
        cx, cy = chests[index % len(chests)]
        # Host stands a little left of the chest, guest a little right: both overlap it.
        dx = -10 if role == "host" else 10
        steps += [{"do": "warp", "x": cx + dx, "y": cy - 24, "label": f"{kind} chest {k + 1}"},
                  {"do": "wait", "ms": 2500},
                  {"do": "expect_pos", "x": cx + dx, "y": cy - 24, "tolerance": 64,
                   "required": False},
                  {"do": "state"},
                  {"do": "sync", "name": f"chest{k + 1}"},
                  # Mark before the guest's delay: a late guest can get the party share of a
                  # blue chest before its own (late) press, and that drop still counts.
                  {"do": "mark", "name": f"chest{k + 1}_press"}]
        if role != "host" and offset:
            steps.append({"do": "wait", "ms": offset})
        steps += [{"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
                  {"do": "wait", "ms": 4500}]
    steps += [{"do": "sync", "name": "end", "timeout_ms": 60000}, {"do": "wait", "ms": 2000},
              {"do": "state"}]
    return steps


CHEST_LINE = re.compile(r"\[mod\] (\w+) chest opened: (\d+) opener\(s\) in the (\d+) ms window "
                        r"\(\+(\d+) ms latency allowance, you (pressed|did not press)\), extra drops (\d+)")


ITEM_ADD = re.compile(r"\[test\] chest item gid (\d+) flag (\d+) owned (-?\d+) -> (-?\d+) "
                      r"player \S+ local \((.*)\)")


def items_after_presses(text: str) -> list[list[str]]:
    """Chest items handed to this bot ("gid (owned before->after)") after each chest press mark,
    up to the next warp / sync."""
    out: list[list[str]] = []
    cur: list[str] | None = None
    for line in text.splitlines():
        if re.search(r"\[test\] mark chest\d+_press", line):
            cur = []
            out.append(cur)
        elif cur is not None and re.search(r"\[test\] (warp to|sync end)", line):
            cur = None
        elif cur is not None and (m := ITEM_ADD.search(line)):
            cur.append(f"{m.group(5)} (owned {m.group(3)}->{m.group(4)})")
    return out


def items_each(kind: str, bots: int) -> int:
    """Items each bot receives when every bot opens the chest in time: one per opener, except blue
    chests (Water of Life in co-op), which are never duped: one for each player who opened it."""
    return 1 if kind == "blue" else bots


def chest_dupe_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    window = args.dupe_window_ms
    for name, text in logs.items():
        misses = re.findall(r"\[test\] expect_pos .* FAIL", text)
        results.append((not misses, f"{name}: {len(misses)} warp(s) off target"))
        grants = items_after_presses(text)
        opened = list(CHEST_LINE.finditer(text))
        results.append((len(opened) == len(DUPE_PLAN),
                        f"{name}: {len(opened)} 'chest opened' line(s), want {len(DUPE_PLAN)}"))
        for k, (kind, _index, offset) in enumerate(DUPE_PLAN):
            if k >= len(opened):
                break
            m = opened[k]
            if m.group(1).lower() != kind:
                results.append((False, f"{name}: chest {k + 1} logged as {m.group(1)}, want {kind}"))
            openers, extra = int(m.group(2)), int(m.group(6))
            in_time = offset <= window  # a later press finds the chest already open (the hold lasts the window)
            want_openers = args.bots if in_time else 1
            # Blue chests (Water of Life in co-op) are never duped: no extra drops.
            want_extra = 0 if kind == "blue" else want_openers - 1
            ok = openers == want_openers and extra == want_extra
            results.append((ok, f"{name}: {kind} chest {k + 1} (guest +{offset} ms): {openers} opener(s), "
                                f"{extra} extra drop(s); want {want_openers} / {want_extra}"))
            got = grants[k] if k < len(grants) else []
            # A blue chest gives one drop to each player who pressed in time and none to a guest
            # who pressed late (the host opened it first, so the host still gets its drop).
            want_items = want_openers
            if kind == "blue":
                want_items = 1 if (in_time or name == "bot1") else 0
            results.append((len(got) == want_items,
                            f"{name}: chest {k + 1}: {len(got)} item(s) received [{', '.join(got)}]; "
                            f"want {want_items}"))
    return results


def loot_feed_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        got = re.findall(r"\[test\] loot feed received: (.+)", text)
        results.append((len(got) > 0, f"{name}: {len(got)} loot feed packet(s) from teammates"))
    return results


def chest_and_loot_check(logs, args):
    return chest_dupe_check(logs, args) + loot_feed_check(logs, args)


# Ch1 chests the host opens alone while the guest is dead, in this order: (colour, index into chapter_chests).
# The guest's -9999 HP lands just before the first press, so that item comes while it is still falling (the hold on a
# teammate's open is only half a second); the others find a skeleton. A blue chest is only for who opens it.
# Two red ones (gold): the warp may not reach a spot in a wall, one opened is enough.
DEAD_PLAN = (("purple", 0), ("purple", 1), ("green", 0), ("red", 1), ("red", 3), ("blue", 0))
DEAD_ITEM = re.compile(r"\[test\] chest item gid (\d+) flag (\d+) owned (-?\d+) -> (-?\d+) player \S+ local "
                       r"\((.*)\) state (\w+) gold (\d+) -> (\d+)")


def dead_loot_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              *([{"do": "god"}] if role == "host" else []),
              {"do": "wait", "ms": 5000}]
    for k, (kind, index) in enumerate(DEAD_PLAN):
        cx, cy = chapter_chests(1, False, kind)[index]
        if role == "host":
            steps += [{"do": "warp", "x": cx, "y": cy - 24, "label": f"{kind} chest {k + 1}"},
                      {"do": "wait", "ms": 2500},
                      {"do": "expect_pos", "x": cx, "y": cy - 24, "tolerance": 64, "required": False}]
        steps += [{"do": "sync", "name": f"chest{k + 1}", "timeout_ms": 60000},
                  {"do": "mark", "name": f"chest{k + 1}_press"}]
        if role == "host":
            steps += [{"do": "wait", "ms": 300}, {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100}]
        elif k == 0:
            steps.append({"do": "hp", "delta": -9999})
        # The first wait also covers the fall and the change into a skeleton.
        steps.append({"do": "wait", "ms": 14000 if k == 0 else 5000})
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 60000}, {"do": "wait", "ms": 1000}, {"do": "state"}]


def dead_loot_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        host, gold_chests = name == "bot1", 0
        parts = re.split(r"\[test\] mark chest\d+_press", text)[1:]
        results.append((len(parts) == len(DEAD_PLAN), f"{name}: {len(parts)} chests tried, want {len(DEAD_PLAN)}"))
        for k, ((kind, _index), part) in enumerate(zip(DEAD_PLAN, parts)):
            got = [m.groups() for m in DEAD_ITEM.finditer(part)]
            want_state = "alive" if host else "dying" if k == 0 else "skeleton"
            what = f"{name}: {kind} chest {k + 1}: " + (", ".join(
                f"{g[4]} while {g[5]}, owned {g[2]}->{g[3]}, gold {g[6]}->{g[7]}" for g in got) or "nothing")
            if kind == "blue":
                results.append((len(got) == (1 if host else 0), what + f"; want {'one item' if host else 'nothing'}"))
                continue
            if kind == "red":
                gold_chests += bool(got)
                if not got:
                    continue
            # Received = one more owned (9 is the most the game holds), or more gold. Food is eaten, never owned.
            ok = len(got) == 1 and got[0][5] == want_state
            if ok and got[0][1] == "0":
                ok = int(got[0][3]) > int(got[0][2]) or got[0][2] == "9" or int(got[0][7]) > int(got[0][6])
            results.append((ok, what + f"; want one item received while {want_state}"))
        results.append((gold_chests > 0, f"{name}: gold from {gold_chests} red chest(s); want at least 1"))
    return results


def boss_chest_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Both bots force the --chapter's boss chest (Ch1 by default) out of idle (the boss itself
    stays up), stand on it and press RT, the guest --boss-offset ms after the host. Opening it
    clears the stage. --hard plays the chapter on vanilla Hard (tier 0)."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": args.chapter, "hard": args.hard}]
    dx = -10 if role == "host" else 10
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "boss_down"},
              {"do": "kill_boss"},
              # The chest drops to the floor once it appears: warp to where it settles.
              {"do": "warp_boss_chest", "dx": dx, "dy": -24},
              {"do": "state"},
              {"do": "sync", "name": "chest1"}]
    if role != "host" and args.boss_offset:
        steps.append({"do": "wait", "ms": args.boss_offset})
    steps += [{"do": "mark", "name": "chest1_press"},
              {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
              {"do": "wait_for", "state": "results", "timeout_ms": 30000, "required": False},
              {"do": "wait", "ms": 3000},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def _is_custom_gear(entry: str) -> bool:
    """'3:151 Estoc +1' -> True: the mod's own +1/+2 gear ids (gear.py)."""
    m = re.match(r"(\d+):(\d+)", entry)
    if not m:
        return False
    t, i = int(m.group(1)), int(m.group(2))
    return (t == 3 and i >= 145) or (t == 4 and i >= 250)


STAGE_END = re.compile(r"\[stage_flow\] Stage ended: (boss clear|failed or aborted)")


def boss_chest_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    in_time = args.boss_offset <= BOSS_SYNC_WINDOW_MS + LATENCY_ALLOWANCE_MS
    want = args.bots if in_time else 1
    for name, text in logs.items():
        misses = re.findall(r"\[test\] expect_pos .* FAIL", text)
        results.append((not misses, f"{name}: {len(misses)} warp(s) off target"))
        opened = [m for m in CHEST_LINE.finditer(text) if m.group(1) == "Boss"]
        results.append((len(opened) == 1, f"{name}: {len(opened)} 'Boss chest opened' line(s), want 1"))
        if opened:
            m = opened[0]
            openers, extra = int(m.group(2)), int(m.group(6))
            results.append((openers == want and extra == want - 1,
                            f"{name}: boss chest (guest +{args.boss_offset} ms): {openers} opener(s), "
                            f"{extra} extra drop(s); want {want} / {want - 1}"))
        grants = items_after_presses(text)
        got = grants[0] if grants else []
        results.append((len(got) == want, f"{name}: {len(got)} boss chest item(s) received "
                                          f"[{', '.join(got)}]; want {want}"))
        # Normal and vanilla Hard must never offer the mod's +1/+2 gear (weapons 145+, armour
        # 250+), not even through the pool the game adds for the opener's character.
        # Every boss chest (type 4) roll in the log, not only after this bot's press: a late
        # guest can roll its base drop from the host's open before its own press mark.
        rolled = sorted({e.rsplit(" w", 1)[0] for m in ROLL_ENTRIES.finditer(text)
                         if m.group(1) == "4" for e in m.group(2).split("; ")})
        custom = [e for e in rolled if _is_custom_gear(e)]
        results.append((bool(rolled) and not custom,
                        f"{name}: boss chest roll list has {len(rolled)} entries, "
                        f"{len(custom)} custom gear {custom}; want entries and no custom gear"))
        end = STAGE_END.search(text)
        results.append((bool(end) and end.group(1) == "boss clear",
                        f"{name}: stage end: {end.group(1) if end else 'none'}; want boss clear"))
        if end and opened:
            results.append((opened[0].start() < end.start(),
                            f"{name}: boss chest result logged "
                            f"{'before' if opened[0].start() < end.start() else 'AFTER'} the stage ended"))
    return results


def stage_flow_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Host starts Ch1, restarts it mid-stage (F5 Restart), then sends everyone back to the room's
    lobby (F5 Return to Lobby). Every bot must follow both and the room must stay intact."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "restart"}]
    if role == "host":
        steps.append({"do": "restart_stage"})
    steps += [{"do": "wait_for", "state": "in_stage", "not": True, "timeout_ms": 30000},
              {"do": "mark", "name": "left_stage"},
              {"do": "wait_for", "state": "in_stage", "timeout_ms": 120000},
              {"do": "mark", "name": "back_in_stage"},
              {"do": "wait", "ms": 5000},
              {"do": "state"},
              {"do": "sync", "name": "to_lobby"}]
    if role == "host":
        steps.append({"do": "return_lobby"})
    steps += [{"do": "wait_for", "state": "host_lobby" if role == "host" else "guest_lobby",
               "timeout_ms": 120000},
              {"do": "wait", "ms": 5000},
              {"do": "wait_for", "state": "peers", "n": args.bots - 1, "timeout_ms": 30000},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def stage_flow_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for k, (name, text) in enumerate(logs.items()):
        role = "host" if k == 0 else "guest"
        starts = [m for m in STAGE_LINE.finditer(text)]
        results.append((len(starts) == 2 and all(m.group(1) == "1" and m.group(3) == "co-op" for m in starts),
                        f"{name}: {len(starts)} co-op Ch1 'Stage started' line(s), want 2 (start + restart)"))
        ends = STAGE_END.findall(text)
        results.append((len(ends) == 2 and all(e == "failed or aborted" for e in ends),
                        f"{name}: stage ends {ends}; want 2 aborts (restart, return to lobby)"))
        back = ("Returned to Co-op Host Lobby cleanly" if role == "host"
                else "Guest returned to Co-op Lobby cleanly")
        results.append((back in text, f"{name}: '{back}' {'logged' if back in text else 'missing'}"))
        done = re.search(r"\[test\] DONE (ok|failed).*lobby_kind=(\d).*peers=(\d+)", text)
        want_kind = "1" if role == "host" else "2"
        ok = bool(done) and done.group(2) == want_kind and int(done.group(3)) >= args.bots - 1
        results.append((ok, f"{name}: ends in lobby_kind={done.group(2) if done else '?'} with "
                            f"{done.group(3) if done else '?'} peer(s); want {want_kind} / {args.bots - 1}"))
    return results


def hard_plus_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Every bot's own tier is Hard; only the host picks --tier (Hard+ by default) in the lobby.
    The host starts Ch1 Hard, then everyone opens a blue chest and a purple chest together.
    Ch1's purple chests have one item-list entry on Hard and seven on Hard+, so each client's
    roll shows which stage file it loaded. Blue chests: with 2+ players the game replaces their
    list with Water of Life (sub_823A8CD0, gid 2343) whatever the stage file says."""
    (cx, cy) = chapter_chests(1, True, "blue")[0]
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "tier", "tier": args.tier},
                  {"do": "wait", "ms": 4000},
                  {"do": "launch", "chapter": 1, "hard": True}]
    dx = -10 if role == "host" else 10
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000},
              {"do": "warp", "x": cx + dx, "y": cy - 24, "label": "blue chest 1"},
              {"do": "wait", "ms": 2500},
              {"do": "expect_pos", "x": cx + dx, "y": cy - 24, "tolerance": 64, "required": False},
              {"do": "state"},
              {"do": "sync", "name": "chest1"},
              {"do": "mark", "name": "chest1_press"},
              {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
              {"do": "wait", "ms": 4500}]
    (px, py) = chapter_chests(1, True, "purple")[0]
    steps += [{"do": "warp", "x": px + dx, "y": py - 24, "label": "purple chest 2"},
              {"do": "wait", "ms": 2500},
              {"do": "expect_pos", "x": px + dx, "y": py - 24, "tolerance": 64, "required": False},
              {"do": "sync", "name": "chest2"},
              {"do": "mark", "name": "chest2_press"},
              {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
              {"do": "wait", "ms": 4500},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


TIER_FILE = {1: ("Hard+", "_set_hardplus.dat"), 2: ("Legend", "_set_legend.dat")}
REDIRECT = re.compile(r"\[mod\] Redirecting Chapter (\d+) \(([^)]+)\) -> (\S+)")
ROLL = re.compile(r"\[mod\] Chest roll: type (\d+) list \[([^\]]*)\]")


def hard_plus_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    tier_name, suffix = TIER_FILE[args.tier]
    for name, text in logs.items():
        red = REDIRECT.findall(text)
        ok = any(ch == "1" and t == tier_name and path.endswith(suffix) for ch, t, path in red)
        results.append((ok, f"{name}: stage file redirect {red[-1][1:] if red else 'none'}; "
                            f"want {tier_name} -> *{suffix}"))
        stages = STAGE_LINE.findall(text)
        ok = bool(stages) and stages[-1] == ("1", "Hard", "co-op")
        results.append((ok, f"{name}: {stages[-1] if stages else 'no stage'}; want Chapter 1 on Hard (co-op)"))
        rolls = [m.group(2) for m in ROLL.finditer(text) if m.group(1) == "5"]
        ok = bool(rolls) and all(len(r.split(",")) > 1 for r in rolls)
        results.append((ok, f"{name}: purple chest roll list(s) {['[' + r + ']' for r in rolls]}; "
                            f"want more than vanilla Hard's one entry"))
        opened = [m for m in CHEST_LINE.finditer(text) if m.group(1) == "Blue"]
        openers = int(opened[0].group(2)) if opened else 0
        results.append((openers == args.bots, f"{name}: blue chest {openers} opener(s); want {args.bots}"))
        grants = items_after_presses(text)
        for k, what in enumerate(("blue", "purple")):
            got = grants[k] if k < len(grants) else []
            want = items_each(what, args.bots)
            ok = len(got) == want and (what != "blue" or all("Water of Life" in g for g in got))
            results.append((ok, f"{name}: {what} chest: {len(got)} item(s) received [{', '.join(got)}]; "
                                f"want {want}" + (" Water of Life (co-op blue chest rule)"
                                                  if what == "blue" else "")))
    return results


# Difficulty on the game's own chapter select: Normal, Hard, Hard+, Legend with LB / RB. Single Player's page:
# Change Characters / Select a Chapter / Main Menu / Shop / Start the Game; back from a page the cursor stays put.
OPEN_CHAPTERS = [
    {"do": "press", "button": "Down", "gap_ms": 700},                # Change Characters -> Select a Chapter
    {"do": "press", "button": "A", "gap_ms": 3500},
]
MENU_TIER = re.compile(r"\[test\] menu tier: ([\w ]+) shows '([^']*)'")
TIER_SET = re.compile(r"\[mod\] Active Hard tier set to (\S+)")


def menu_tiers_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo: up to Legend and out with B (nothing may change), then LB down from Normal to Legend, Hard+ and
    back up to Legend, A, and the stage started from the menu."""
    rb = {"do": "press", "button": "RB", "gap_ms": 1200}
    lb = {"do": "press", "button": "LB", "gap_ms": 1200}
    return BOOT + [
        {"do": "press", "button": "A", "gap_ms": 3500},                  # Single Player
        {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000},
        *OPEN_CHAPTERS, {"do": "log", "text": "menu_tiers up"}, rb, rb, rb,
        {"do": "press", "button": "B", "gap_ms": 3500},
        {"do": "log", "text": "menu_tiers left with B"},
        OPEN_CHAPTERS[-1], {"do": "log", "text": "menu_tiers down"}, lb, lb, rb,
        {"do": "press", "button": "A", "gap_ms": 3500},
        {"do": "log", "text": "menu_tiers picked"},
        {"do": "press", "button": "Up", "count": 2, "gap_ms": 700},      # Select a Chapter -> Start the Game
        {"do": "press", "button": "A", "gap_ms": 3000},
        {"do": "wait_for", "state": "in_stage", "timeout_ms": 120000},
        {"do": "wait", "ms": 4000}, {"do": "state"}]


def menu_tiers_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        up, _, rest = text.partition("menu_tiers up")[2].partition("menu_tiers left with B")
        down, _, picked = rest.partition("menu_tiers down")[2].partition("menu_tiers picked")
        for what, part, want in (("RB", up, ["Hard", "Hard+", "Legend"]), ("LB, LB, RB", down, ["Legend", "Hard+", "Legend"])):
            got = [w for where, w in MENU_TIER.findall(part) if where == "chapter select"]
            results.append((got == want, f"{name}: {what} on chapter select: {got}; want {want}"))
        results.append((not TIER_SET.findall(up + rest.partition("menu_tiers down")[0]),
                        f"{name}: leaving with B saves no difficulty"))
        saved = TIER_SET.findall(down + picked)
        results.append((saved == ["Legend"], f"{name}: difficulty saved with A: {saved}; want Legend once"))
        prep = [w for where, w in MENU_TIER.findall(down + picked) if where == "solo prep"]
        results.append((prep[-1:] == ["Legend"], f"{name}: solo preparation shows {prep[-1:]}; want Legend"))
        results += legend_stage(name, text, "solo")
    return results


def legend_stage(name: str, text: str, mode: str) -> list[tuple[bool, str]]:
    red, stages = REDIRECT.findall(text), STAGE_LINE.findall(text)
    card = [w for where, w in MENU_TIER.findall(text) if where == "title card"]
    return [(any(t == "Legend" and f.endswith("_set_legend.dat") for _, t, f in red),
             f"{name}: stage file {red[-1][1:] if red else 'not redirected'}; want Legend"),
            (bool(stages) and stages[-1][1:] == ("Hard", mode), f"{name}: stage {stages[-1:]}; want Hard ({mode})"),
            (card[-1:] == ["Legend"], f"{name}: chapter title card shows {card[-1:]}; want Legend")]


def menu_tiers_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host picks Legend on chapter select from the lobby and starts from the menu; the guest's lobby and
    stage must follow."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "press", "button": "A", "gap_ms": 1000},        # Preparations
                  *OPEN_CHAPTERS, {"do": "press", "button": "RB", "count": 3, "gap_ms": 1200},
                  {"do": "press", "button": "A", "gap_ms": 4000},
                  {"do": "sync", "name": "picked"},
                  {"do": "wait", "ms": 8000},                            # the guest hears of the difficulty
                  {"do": "press", "button": "B", "gap_ms": 1000}]        # out of Preparations
        steps += HOST_READY_START
    else:
        steps += [{"do": "sync", "name": "picked", "timeout_ms": 90000}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait", "ms": 4000},
              {"do": "state"}, {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def menu_tiers_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        prep = [w for where, w in MENU_TIER.findall(text) if where in ("host prep", "guest prep")]
        results.append((prep[-1:] == ["Legend"], f"{name}: lobby shows {prep[-1:]}; want Legend"))
        results += legend_stage(name, text, "co-op")
    return results


# Boss Rush and Endless under the last chapter of the game's chapter select (rows 30 and 31 of its list), then the daily challenge
MENU_ROW = {"boss_rush": 29, "endless": 30}
DAILY_ROW, PRACTICE_ROW = 31, 32
MODE_PREP = re.compile(r"\[test\] menu mode: page (\d+) shows '([^']*)'")
MODE_RUN = re.compile(r"\[test\] rush_state (\w+): active=(\w+) finished=\w+ mirror=(\w+) endless=(\w+) wave=(\d+) "
                      r"ch=(\d+) route=(\S+) tier=(\d+)")
MODE_ROW = re.compile(r"\[test\] menu mode: row '([^']*)' bosses (.+?) time (\S+)")
START_FROM_CHAPTERS = [
    {"do": "press", "button": "Up", "count": 2, "gap_ms": 700},          # Select a Chapter -> Start the Game
    {"do": "press", "button": "A", "gap_ms": 3000},
    {"do": "wait_for", "state": "in_stage", "timeout_ms": 120000},
    {"do": "wait_for", "state": "player", "timeout_ms": 60000},
    {"do": "wait", "ms": 6000}]


def to_row(row: int) -> dict:
    return {"do": "press_until", "button": "Down", "state": "menu_row", "n": row, "every_ms": 900, "timeout_ms": 40000}


def menu_modes_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """Best runs to show: Boss Rush 8:12.34 on Hard and 12:34.32 on Legend, Endless 128 and 1. Only in the bot's own copy."""
    path = must_be_bot_path(bot.user_data) / "mod_extras.toml"
    text = path.read_text(encoding="utf-8")
    for key, value in {"full_1": 492340, "full_3": 754329, "endless_start_1": 128, "endless_start_3": 1}.items():
        text = re.sub(rf"(?m)^{key} = \d+\n?", "", text)  # a file from before that key has none
        if "[boss_rush_pbs]" not in text:
            text = text.rstrip() + "\n\n[boss_rush_pbs]\n"
        text = text.replace("[boss_rush_pbs]\n", f"[boss_rush_pbs]\n{key} = {value}\n", 1)
    path.write_text(text, encoding="utf-8")


def menu_modes_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo, all from the game's menus: Boss Rush on Legend (its row must still be under the hand when the page is
    opened again), Endless on Hard, then a chapter, which must be an ordinary one."""
    pick = {"do": "press", "button": "A", "gap_ms": 3500}
    leave = [{"do": "rush_stop"}, {"do": "wait", "ms": 1500}, {"do": "return_lobby"},
             {"do": "wait_for", "state": "solo_prep", "timeout_ms": 120000}, {"do": "wait", "ms": 4000}]
    return BOOT + [
        {"do": "press", "button": "A", "gap_ms": 3500},                  # Single Player
        {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000},
        *OPEN_CHAPTERS, {"do": "press", "button": "RB", "count": 3, "gap_ms": 1200}, to_row(MENU_ROW["boss_rush"]),
        {"do": "wait", "ms": 2500}, pick, OPEN_CHAPTERS[-1],
        {"do": "wait_for", "state": "menu_row", "n": MENU_ROW["boss_rush"], "timeout_ms": 5000}, pick,
        *START_FROM_CHAPTERS, {"do": "rush_state", "label": "boss_rush"}, {"do": "state"}, *leave,
        *OPEN_CHAPTERS, {"do": "press", "button": "LB", "count": 2, "gap_ms": 1200}, to_row(MENU_ROW["endless"]),
        {"do": "wait", "ms": 2500}, pick,
        *START_FROM_CHAPTERS, {"do": "rush_state", "label": "endless"}, {"do": "state"}, *leave,
        *OPEN_CHAPTERS, to_row(1), pick,
        *START_FROM_CHAPTERS, {"do": "rush_state", "label": "chapter"}, {"do": "state"}]


def mode_run(name: str, text: str, label: str, want: dict) -> tuple[bool, str]:
    fields = ("active", "mirror", "endless", "wave", "ch", "route", "tier")
    found = [dict(zip(fields, m[1:])) for m in MODE_RUN.findall(text) if m[0] == label]
    ok = bool(found) and all(found[-1][k] == v for k, v in want.items())
    return ok, f"{name}: {label} run {found[-1] if found else 'missing'}; want {want}"


def menu_modes_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        results += [mode_run(name, text, "boss_rush", {"active": "true", "endless": "false", "ch": "1", "tier": "3"}),
                    mode_run(name, text, "endless", {"active": "true", "endless": "true", "wave": "1", "tier": "1"}),
                    mode_run(name, text, "chapter", {"active": "false"})]
        rows = set(MODE_ROW.findall(text))
        want = {("Boss Rush", "---------", "12:34.32"), ("Endless", "1 boss", "--:--.--"),
                ("Boss Rush", "---------", "8:12.34"), ("Endless", "128 bosses", "--:--.--")}
        results.append((rows == want, f"{name}: rows show {sorted(rows)}; want {sorted(want)}"))
        shown = [w for page, w in MODE_PREP.findall(text) if page == "40"]
        want = ["Boss Rush", "Endless", "a chapter"]
        results.append(([w for k, w in enumerate(shown) if w in want[:2] and shown[k - 1:k] != [w]] == want[:2]
                        and shown[-1:] == want[2:], f"{name}: solo preparation shows {shown}; want {want} in turn"))
        stages = STAGE_LINE.findall(text)
        endless = [m[5] for m in MODE_RUN.findall(text) if m[0] == "endless"]
        results.append(([s[0] for s in stages] == ["1", *endless, "1"], f"{name}: stages {stages}; want 1, {endless}, 1"))
        results.append((not re.search(r"\[test\] FAIL", text), f"{name}: every menu step got where it should"))
    return results


def menu_modes_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host picks Boss Rush (--menu-mode endless: Endless) on Legend on chapter select from the lobby and starts from the menu."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "press", "button": "A", "gap_ms": 1000},        # Preparations
                  *OPEN_CHAPTERS, {"do": "press", "button": "RB", "count": 3, "gap_ms": 1200},
                  to_row(MENU_ROW[args.menu_mode]), {"do": "press", "button": "A", "gap_ms": 4000},
                  {"do": "sync", "name": "picked"},
                  {"do": "wait", "ms": 8000},                            # the guest hears of it
                  {"do": "press", "button": "B", "gap_ms": 1000}]        # out of Preparations
        steps += HOST_READY_START
    else:
        steps += [{"do": "sync", "name": "picked", "timeout_ms": 120000}]
    return steps + [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait", "ms": 8000},
                    {"do": "rush_state", "label": args.menu_mode}, {"do": "state"},
                    {"do": "sync", "name": "end", "timeout_ms": 60000}]


def menu_modes_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    endless = args.menu_mode == "endless"
    title = "Endless" if endless else "Boss Rush"
    want = {"endless": "true", "wave": "1"} if endless else {"endless": "false", "ch": "1"}
    for name, text in logs.items():
        shown = [w for page, w in MODE_PREP.findall(text) if page in ("12", "13")]
        results.append((title in shown, f"{name}: lobby shows {shown}; want {title}"))
        results.append(mode_run(name, text, args.menu_mode, {"active": "true", "tier": "3", **want,
                                                             "mirror": "false" if name == "bot1" else "true"}))
        results += legend_stage(name, text, "co-op")
    chapters = {name: [s[0] for s in STAGE_LINE.findall(text)] for name, text in logs.items()}
    results.append((all(len(c) == 1 and c == chapters["bot1"] for c in chapters.values()),
                    f"chapter played {chapters}; want one, the same for everyone"))
    return results


SELECT_OPENS = re.compile(r"\[test\] chapter select opens: survival=(\w+) rows=(\d+)")
GAME_SWITCH = re.compile(r"\[test\] chapter select: the game's own switch, hard=(\w+)")


def menu_survival_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Survival's chapter select is the game's own: Chapter 1 only, LB / RB between Normal and Hard."""
    steps = into_room(role, args.bots, survival=True)
    if role == "host":
        steps += [{"do": "press", "button": "A", "gap_ms": 1000},        # Preparations
                  *OPEN_CHAPTERS, {"do": "press", "button": "RB", "count": 3, "gap_ms": 1500},
                  {"do": "press", "button": "LB", "count": 3, "gap_ms": 1500},
                  {"do": "press", "button": "RB", "gap_ms": 1500},
                  {"do": "press", "button": "Up", "gap_ms": 1500}, {"do": "press", "button": "Down", "gap_ms": 1500},
                  {"do": "press", "button": "A", "gap_ms": 4000}, {"do": "rush_state", "label": "picked"},
                  {"do": "sync", "name": "picked"},
                  {"do": "press", "button": "B", "gap_ms": 1000}]        # out of Preparations
        steps += HOST_READY_START
    else:
        steps += [{"do": "sync", "name": "picked", "timeout_ms": 120000}]
    return steps + [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait", "ms": 8000},
                    {"do": "rush_state", "label": "survival"}, {"do": "state"},
                    {"do": "sync", "name": "end", "timeout_ms": 60000}]


def menu_survival_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        if name == "bot1":
            opens, switch = SELECT_OPENS.findall(text), GAME_SWITCH.findall(text)
            results.append((opens == [("true", "1")], f"{name}: chapter select opened as {opens}; want Survival with 1 row"))
            results.append((len(switch) >= 2 and switch[-1] == "true",
                            f"{name}: Hard on after LB / RB {switch}; want the game's own switch, Hard at the end"))
            results.append(mode_run(name, text, "picked", {"active": "false"}))
        words = [w for _, w in MENU_TIER.findall(text)]
        results.append((not {"Hard+", "Legend"} & set(words), f"{name}: difficulty words {words}; want no Hard+ or Legend"))
        modes = [m[0] for m in MODE_ROW.findall(text)] + [w for _, w in MODE_PREP.findall(text) if w != "a chapter"]
        results.append((not modes, f"{name}: Boss Rush / Endless texts {modes}; want none"))
        results.append(mode_run(name, text, "survival", {"active": "false"}))
        stages = STAGE_LINE.findall(text)
        results.append((stages == [("1", "Hard", "co-op")], f"{name}: stages {stages}; want Chapter 1 on Hard"))
    return results


def survival_flow_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host tries Restart and Return to Lobby in the middle of a Survival match: both must be refused and
    everyone stays in the match. Then the guest keeps dying until the match ends on the results screen. On Hard with
    Legend picked in F6: a Survival match must not count as a chapter clear."""
    steps = into_room(role, args.bots, survival=True)
    if role == "host":
        steps += [{"do": "press", "button": "A", "gap_ms": 1000},        # Preparations
                  *OPEN_CHAPTERS, {"do": "press", "button": "RB", "gap_ms": 1500},
                  {"do": "press", "button": "A", "gap_ms": 4000}, {"do": "press", "button": "B", "gap_ms": 1000}]
        steps += HOST_READY_START

    def try_it(name: str) -> list[dict]:
        return [{"do": "wait_for", "state": "in_stage", "required": False, "timeout_ms": 60000},
                {"do": "wait", "ms": 6000}, {"do": "sync", "name": name},
                *([{"do": name}] if role == "host" else []),
                {"do": "wait", "ms": 15000}, {"do": "log", "text": f"after {name}"}, {"do": "state"}]

    return [*steps, {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
            {"do": "wait_for", "state": "player", "timeout_ms": 120000},
            *try_it("restart_stage"), *try_it("return_lobby"), {"do": "sync", "name": "kill"},
            *([] if role == "host" else [{"do": "hp", "delta": -9999, "until": "dead", "tries": 60}]),
            {"do": "wait_for", "state": "results", "required": False, "timeout_ms": 420000},
            {"do": "wait", "ms": 4000}, {"do": "state"}, {"do": "sync", "name": "end", "timeout_ms": 480000}]


def survival_flow_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        if name == "bot1":
            for step, notice in (("restart_stage", "Mid-stage Restart"), ("return_lobby", "Mid-stage Return to Lobby")):
                got = re.findall(rf"\[test\] {step} accepted=(\w+)", text)
                results.append((got == ["false"], f"{name}: {step} accepted={got}; want it refused"))
                results.append((f"{notice} is disabled in Survival Mode." in text, f"{name}: notice for {step}"))
        starts = STAGE_LINE.findall(text)
        results.append((len(starts) == 1, f"{name}: stages {starts}; want the one match"))
        for step in ("restart_stage", "return_lobby"):
            state = re.search(rf"\[test\] after {step}.*?in_stage=(\w+) stage_state=(\d+)", text, re.S)
            got = state.groups() if state else None
            results.append((got == ("true", "11"), f"{name}: after {step} in_stage, state {got}; want the match going on"))
        labels = re.findall(r"\[run_stats\] Stage stats \(local\): (.+?) (?:Normal|Hard)", text)
        results.append((labels == ["Survival"], f"{name}: run stats label {labels}; want Survival"))
        ends = re.findall(r"\[test\] results: result=(\d+) survival=(\w+)", text)
        results.append((len(ends) == 1 and ends[0][1] == "true", f"{name}: results screen (result, survival) {ends}; want Survival"))
        clears = re.findall(r"\[mod\] Recorded (.+? clear for Chapter \d+)", text)
        results.append((starts[:1] == [("1", "Hard", "co-op")] and not clears, f"{name}: on Hard, chapter clears {clears}; want none"))
    return results


def menu_tiers_locked_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Free Play off and neither Hard+ nor Legend earned: RB must skip them."""
    return BOOT + [
        {"do": "press", "button": "A", "gap_ms": 3500},                  # Single Player
        {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000},
        *OPEN_CHAPTERS, {"do": "press", "button": "RB", "count": 4, "gap_ms": 1200},
        {"do": "press", "button": "LB", "count": 4, "gap_ms": 1200}, {"do": "state"}]


def menu_tiers_locked_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        got = [w for where, w in MENU_TIER.findall(text) if where == "chapter select"]
        # A save with Ch6 beaten on Hard earns Hard+ by itself: in the status line, or when the save is read.
        earned = "Hard+=unlocked" in text or "-> Hard+ unlocked!" in text
        loop = ["Hard", "Hard+", "Normal"] if earned else ["Hard", "Normal"]
        want = [loop[k % len(loop)] for k in range(4)]
        at = len(loop) - 1 if want[-1] == "Normal" else loop.index(want[-1])
        want += [loop[(at - k) % len(loop)] for k in range(1, 5)]
        results.append((got == want, f"{name}: RB x4, LB x4 with Hard+ {'earned' if earned else 'locked'}, Legend locked: "
                                     f"{got}; want {want}"))
    return results


# High Score and Best Time of Hard+ and Legend (tier_records)
RECORDS = re.compile(r"\[test\] records (\w+): chapter=1 (.+)")
RECORD_ROW = re.compile(r"\[test\] record row: chapter 1 step (\d) score (\S+) time (\S+)")
NO_RECORD = "-1/600000"


def beat_gergoth(dx: int = 0) -> list[dict]:
    """In Ch1: Gergoth dies (lock, fall and finish as in results_card) and his chest ends the stage."""
    return [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}, {"do": "fight_boss", "timeout_ms": 60000},
            {"do": "boss_hp_set", "frac": 0.52},
            {"do": "fight_boss", "until": "below", "frac": 0.5, "timeout_ms": 120000},
            {"do": "fight_boss", "until": "landed", "min_y": 1700, "timeout_ms": 240000},
            {"do": "wait", "ms": 5000}, {"do": "boss_hp_set", "hp": 100},
            {"do": "fight_boss", "until": "dead", "timeout_ms": 420000}, {"do": "wait", "ms": 4000},
            {"do": "warp_boss_chest", "dx": dx, "dy": -24}, {"do": "open_boss_chest", "dx": dx, "tries": 6},
            {"do": "wait_for", "state": "results", "timeout_ms": 60000}]


def tier_records_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo Ch1 over a poor Hard record: a clear on Legend, then one on Hard. --keep-save: only look, after a restart."""
    lb, rb = {"do": "press", "button": "LB", "gap_ms": 1500}, {"do": "press", "button": "RB", "gap_ms": 1500}
    into = BOOT + [{"do": "press", "button": "A", "gap_ms": 3500},       # Single Player
                   {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000}]
    look = [*OPEN_CHAPTERS, to_row(1), {"do": "wait", "ms": 1500}]
    if args.keep_save:                                                   # opens on Normal
        return into + [{"do": "records", "label": "kept"}, *look, rb, rb, rb, {"do": "wait", "ms": 1500}]
    pick = [{"do": "press", "button": "A", "gap_ms": 3500}, *START_FROM_CHAPTERS]
    leave = [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 120000},
             {"do": "wait", "ms": 4000}]
    return into + [{"do": "records", "label": "before", "hard_score": 1, "hard_time": 500000}, *look, rb, rb, rb, *pick,
                   *beat_gergoth(), *leave, {"do": "records", "label": "legend"}, *look, lb, lb, rb, rb, lb, lb, *pick,
                   *beat_gergoth(), *leave, {"do": "records", "label": "hard"}, *look, rb, rb, {"do": "wait", "ms": 1500}]


def record_row(record: str) -> tuple[str, str]:
    score, time_ = map(int, record.split("/"))
    return ("---------" if score < 0 else str(score),
            "--:--.--" if time_ >= 600000 else f"{time_ // 6000}:{time_ // 100 % 60:02d}.{time_ % 100:02d}")


def saved_records(name: str) -> dict[str, str]:
    """Chapter 1's records as the bot's files hold them."""
    ud = must_be_bot_path(BOTS / name / "user_data")
    text = (ud / "mod_records.toml").read_text(encoding="utf-8") if (ud / "mod_records.toml").exists() else ""
    out = {t: "/".join(m) for t, *m in re.findall(r"\[(\w+)\]\s+score = \[(-?\d+),.*\s+time = \[(\d+),", text)}
    data = max(ud.glob("[0-9A-F]*/58410A7A/00000001/dchd_savedata/savedata.dat"), key=lambda p: p.stat().st_mtime).read_bytes()
    word = lambda at: int.from_bytes(data[at:at + 4], "big", signed=True)
    return {"hard_plus": NO_RECORD, "legend": NO_RECORD, **out, "normal": f"{word(13020)}/{word(13276)}",
            "hard": f"{word(13024)}/{word(13280)}"}


def tier_records_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        seen = {label: dict(p.split("=") for p in words.split()) for label, words in RECORDS.findall(text)}
        labels = ["kept"] if args.keep_save else ["before", "legend", "hard"]
        if any(label not in seen for label in labels):
            results.append((False, f"{name}: records logged for {sorted(seen)}; want {labels}"))
            continue
        last = seen[labels[-1]]
        if not args.keep_save:
            before, legend, hard = (seen[label] for label in labels)
            results += [(before["hard"] == "1/500000" and before["legend"] == before["hard_plus"] == NO_RECORD,
                         f"{name}: before: {before}; want Hard 1/500000, Hard+ and Legend empty"),
                        ({**before, "legend": ""} == {**legend, "legend": ""} and better(legend["legend"], NO_RECORD),
                         f"{name}: cleared on Legend: {legend}; want only Legend changed"),
                        ({**legend, "hard": ""} == {**hard, "hard": ""} and better(hard["hard"], legend["hard"]),
                         f"{name}: cleared on Hard: {hard}; want only Hard changed")]
            part = text.partition("records legend:")[2].partition("records hard:")[0]
            shown = [(int(s), score, t) for s, score, t in RECORD_ROW.findall(part)]
            want = [(2, *record_row(legend["hard_plus"])), (1, *record_row(legend["hard"])),
                    (2, *record_row(legend["hard_plus"])), (3, *record_row(legend["legend"]))]
            turns = [r for k, r in enumerate(shown) if shown[k - 1:k] != [r]]
            results.append((any(turns[k:k + 4] == want for k in range(len(turns))),
                            f"{name}: rows on LB, LB, RB, RB {turns}; want {want} in turn"))
        shown = [(int(s), score, t) for s, score, t in RECORD_ROW.findall(text.partition(f"records {labels[-1]}:")[2])]
        want = [(2, *record_row(last["hard_plus"])), (3, *record_row(last["legend"]))]
        results.append((all(w in shown for w in want), f"{name}: rows at the end {shown}; want {want}"))
        saved = saved_records(name)
        results.append((saved == last, f"{name}: files hold {saved}; want {last}"))
        results.append((better(last["legend"], NO_RECORD), f"{name}: Legend record {last['legend']}"))
    return results


def better(new: str, old: str) -> bool:
    """Both higher score and shorter time"""
    (s1, t1), (s0, t0) = (map(int, r.split("/")) for r in (new, old))
    return s1 > s0 and t1 < t0


def tier_records_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host starts Ch1 on Legend from the menu; both bots' own Legend records must take the clear."""
    steps = menu_tiers_coop_steps(i, role, args)[:-1]
    dx = -10 if role == "host" else 10
    return steps + [{"do": "records", "label": "before", "hard_score": 1, "hard_time": 500000}, {"do": "wait", "ms": 3000},
                    {"do": "sync", "name": "kill"}, {"do": "kill_boss"}, {"do": "warp_boss_chest", "dx": dx, "dy": -24},
                    {"do": "sync", "name": "chest"}, {"do": "open_boss_chest", "dx": dx, "tries": 6},
                    {"do": "wait_for", "state": "results", "timeout_ms": 60000}, {"do": "wait", "ms": 3000},
                    {"do": "records", "label": "legend"}, {"do": "sync", "name": "end", "timeout_ms": 60000}]


def tier_records_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        seen = {label: dict(p.split("=") for p in words.split()) for label, words in RECORDS.findall(text)}
        before, after = seen.get("before"), seen.get("legend")
        results.append((bool(before and after) and {**before, "legend": ""} == {**after, "legend": ""}
                        and better(after["legend"], NO_RECORD), f"{name}: {before} -> {after}; want only Legend changed"))
        results += legend_stage(name, text, "co-op")
    return results


# Co-op chest colour rules (the game's, kept by the mod on every difficulty): every blue chest
# is a Water of Life chest; brown chests stay vanilla: their stage-file list (Ch1/Ch2: 25% gold)
# plus the pool the game adds for the opener's character (foods and starter armour).
ROLL_ENTRIES = re.compile(r"\[test\] chest roll entries type (\d+): (.*)")
COLOUR_PLAN = (("blue", 0), ("blue", 1), ("blue", 3), ("blue", 4),
               ("brown", 0), ("brown", 1), ("brown", 2))
DIFFICULTY = {"normal": (False, None), "hard": (True, 0), "hardplus": (True, 1), "legend": (True, 2)}


def chest_colours_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Both bots open every Ch1 blue and brown chest they can stand on, together. Blue chest 2 of
    the stage file sits in a pocket the warp check pushes the player out of, so it is skipped."""
    hard, tier = DIFFICULTY[args.difficulty]
    steps = into_room(role, args.bots)
    if role == "host":
        if tier:
            steps += [{"do": "tier", "tier": tier}, {"do": "wait", "ms": 4000}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": hard}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000}]
    dx = -10 if role == "host" else 10
    for k, (kind, index) in enumerate(COLOUR_PLAN):
        cx, cy = chapter_chests(1, hard, kind)[index]
        steps += [{"do": "warp", "x": cx + dx, "y": cy - 24, "label": f"{kind} chest {k + 1}"},
                  {"do": "wait", "ms": 2500},
                  {"do": "expect_pos", "x": cx + dx, "y": cy - 24, "tolerance": 64,
                   "required": False},
                  {"do": "sync", "name": f"chest{k + 1}"},
                  {"do": "mark", "name": f"chest{k + 1}_press"},
                  {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
                  {"do": "wait", "ms": 4500}]
    steps += [{"do": "sync", "name": "end", "timeout_ms": 60000}, {"do": "state"}]
    return steps


ITEM_DESC = re.compile(r"^(\d+):(\d+) (.*) \(owned")


def roll_entries_after_presses(text: str) -> list[set[str]]:
    """Per chest press mark: every "type:id name" the game put in the rolled chest's list."""
    out: list[set[str]] = []
    cur: set[str] | None = None
    for line in text.splitlines():
        if re.search(r"\[test\] mark chest\d+_press", line):
            cur = set()
            out.append(cur)
        elif cur is not None and re.search(r"\[test\] (warp to|sync end)", line):
            cur = None
        elif cur is not None and (m := ROLL_ENTRIES.search(line)):
            cur.update(e.rsplit(" w", 1)[0] for e in m.group(2).split("; "))
    return out


def mimics_after_presses(text: str) -> list[bool]:
    """Per chest press mark: True when the game turned the chest into a mimic (no loot roll)."""
    out: list[bool] = []
    open_ = False
    for line in text.splitlines():
        if re.search(r"\[test\] mark chest\d+_press", line):
            out.append(False)
            open_ = True
        elif re.search(r"\[test\] (warp to|sync end)", line):
            open_ = False
        elif open_ and "[test] chest is a mimic:" in line:
            out[-1] = True
    return out


def mimic_result(name: str, kind: str, index: int, k: int, logs: dict[str, str],
                 got: list[str]) -> tuple[bool, str] | None:
    """Brown chests can be mimics (vanilla): the chest wakes an enemy and gives nothing. Returns the
    check for such a chest (every bot must see the mimic, nobody gets an item), else None."""
    seen = {n: (m := mimics_after_presses(t)) and k < len(m) and m[k] for n, t in logs.items()}
    if kind != "brown" or not seen[name]:
        return None
    others = [n for n, s in seen.items() if not s]
    return (not got and not others,
            f"{name}: {kind} chest {index} is a mimic: {len(got)} item(s) [{', '.join(got)}]; want 0"
            + (f"; NOT a mimic for {', '.join(others)}" if others else ""))


def chest_colours_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        stages = STAGE_LINE.findall(text)
        want_diff = "Normal" if args.difficulty == "normal" else "Hard"
        ok = bool(stages) and stages[-1] == ("1", want_diff, "co-op")
        results.append((ok, f"{name}: {stages[-1] if stages else 'no stage'}; want Chapter 1 on "
                            f"{want_diff} (co-op)"))
        pos = re.findall(r"\[test\] expect_pos .*: (ok|FAIL)", text)
        grants = items_after_presses(text)
        entries = roll_entries_after_presses(text)
        reached = {"blue": 0, "brown": 0}
        for k, (kind, index) in enumerate(COLOUR_PLAN):
            on_target = k < len(pos) and pos[k] == "ok"
            got = grants[k] if k < len(grants) else []
            if not on_target:
                results.append((not got, f"{name}: {kind} chest {index} not reachable by warp, "
                                         f"{len(got)} item(s) [{', '.join(got)}]"))
                continue
            reached[kind] += 1
            if (mimic := mimic_result(name, kind, index, k, logs, got)) is not None:
                results.append(mimic)
                continue
            listed = entries[k] if k < len(entries) else set()
            wrong = []
            for g in got:
                m = ITEM_DESC.match(g)
                t, i = (int(m.group(1)), int(m.group(2))) if m else (-1, -1)
                if kind == "blue" and (t, i) != (13, 22):
                    wrong.append(g)
                if kind == "brown" and g.split(" (owned")[0] not in listed:
                    wrong.append(g)
            want = ("Water of Life" if kind == "blue" else
                    f"from the game's own brown chest list ({len(listed)} entries)")
            count = items_each(kind, args.bots)
            ok = len(got) == count and not wrong
            results.append((ok, f"{name}: {kind} chest {index}: {len(got)} item(s) [{', '.join(got)}]; "
                                f"want {count}, all {want}"
                                + (f"; WRONG {wrong}" if wrong else "")))
        for kind in ("blue", "brown"):
            results.append((reached[kind] >= 2, f"{name}: {reached[kind]} {kind} chest(s) reached; want 2+"))
    return results


RANDO_SEED = 123456
RANDO_MAP = re.compile(r"\[rando\] (Balanced|Chaos) seed (\d+): .* fingerprint ([0-9A-F]{16})")
RANDO_SELF = re.compile(r"\[rando\] self-test Balanced seed 1: .* fingerprint ([0-9A-F]{16})")


def rando_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Loot Randomizer, Ch1 Normal co-op, only the host turned it on (Balanced, RANDO_SEED):
    every bot's engine builds the same map as patchers/randomizer.py (the guest through the host's
    synced settings), every brown chest item is the seed's replacement of an entry the game
    rolled from, blue chests still give Water of Life, and at least one item really moved."""
    from patchers import randomizer as R

    table = R.ClassTable.from_tsv((SANDBOX / "game" / "assets" / "data" / "hrmod" /
                                   "rando_classes.tsv").read_text(encoding="utf-8"))
    mapping = R.build_map(table, RANDO_SEED, R.MODE_BALANCED)
    want_fp = R.fingerprint(mapping)
    self_fp = R.fingerprint(R.build_map(table, 1, R.MODE_BALANCED))

    def key(desc: str) -> tuple[int, int]:
        t, i = desc.split(" ", 1)[0].split(":")
        return int(t), int(i)

    results = []
    moved = []
    for name, text in logs.items():
        st = RANDO_SELF.findall(text)
        results.append((bool(st) and st[-1] == self_fp,
                        f"{name}: engine self-test fingerprint {st[-1] if st else 'missing'}, "
                        f"Python {self_fp}"))
        maps = RANDO_MAP.findall(text)
        ok = ("Balanced", str(RANDO_SEED), want_fp) in maps
        results.append((ok, f"{name}: engine maps {maps or 'none'}; want Balanced {RANDO_SEED} "
                            f"{want_fp}"))
        stages = STAGE_LINE.findall(text)
        results.append((bool(stages) and stages[-1] == ("1", "Normal", "co-op"),
                        f"{name}: {stages[-1] if stages else 'no stage'}; want Chapter 1 Normal co-op"))
        pos = re.findall(r"\[test\] expect_pos .*: (ok|FAIL)", text)
        grants = items_after_presses(text)
        entries = roll_entries_after_presses(text)
        reached = {"blue": 0, "brown": 0}
        for k, (kind, index) in enumerate(COLOUR_PLAN):
            got = grants[k] if k < len(grants) else []
            if not (k < len(pos) and pos[k] == "ok"):
                results.append((not got, f"{name}: {kind} chest {index} not reachable by warp, "
                                         f"{len(got)} item(s) [{', '.join(got)}]"))
                continue
            reached[kind] += 1
            if (mimic := mimic_result(name, kind, index, k, logs, got)) is not None:
                results.append(mimic)
                continue
            listed = {key(e) for e in (entries[k] if k < len(entries) else set())}
            allowed = {mapping.get(e, e) for e in listed}
            wrong = []
            for g in got:
                gk = key(g)
                if kind == "blue" and gk != (13, 22):
                    wrong.append(g)
                elif kind == "brown":
                    if gk not in allowed:
                        wrong.append(g)
                    elif gk not in listed:
                        moved.append(f"{name}: {g}")
            count = items_each(kind, args.bots)
            ok = len(got) == count and not wrong
            results.append((ok, f"{name}: {kind} chest {index}: {len(got)} item(s) [{', '.join(got)}]; "
                                f"want {count}"
                                + (f"; WRONG (not the seed's swap of a rolled entry) {wrong}"
                                   if wrong else "")))
        for kind in ("blue", "brown"):
            results.append((reached[kind] >= 2, f"{name}: {reached[kind]} {kind} chest(s) reached; want 2+"))
        remapped = len(re.findall(r"\[rando\] chest ", text))
        results.append((True, f"{name}: {remapped} chest roll(s) remapped"))
    results.append((bool(moved), f"brown chest items the shuffle changed: {moved or 'none'}"))
    return results


def boss_rush_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "boss_rush", "start": args.rush_chapter, "end": args.rush_chapter,
                   "tier": args.rush_tier}]
    # The run's own warp goes 1.5 s after the player appears (Ch2: the door lever first, ~2 s more);
    # every bot logs where it stands 4 s after that, like warp_spots.
    steps += [{"do": "wait_for", "state": "chapter", "n": args.rush_chapter, "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 8500 if args.rush_chapter == 2 else 5500},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


STAGE_LINE = re.compile(r"\[stage_flow\] Stage started: Chapter (\d+) on (Normal|Hard) \((solo|co-op)\)")


# The item each bot's boss chest gives in rush_skip: another one per bot, so a mix-up shows.
SKIP_LOOT = (746, 739, 704)


def rush_skip_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Boss Rush Ch1 -> Ch2 with "skip the lobby" on (--bots 1: solo, from the preparation screen). The party clears
    Ch1's boss and opens its chest; auto-advance must take every bot from Results into Ch2 (lobby_skip_core.h).
    Each bot's boss chest gives it an item of its own, counted again in the next stage. --skip-endless: Endless on
    Ch1 from wave 8 instead, so the skip crosses the first loot step (wave 9: the next tier up)."""
    solo = args.bots == 1
    endless = args.skip_endless
    gid = SKIP_LOOT[i % len(SKIP_LOOT)]
    if solo:
        steps = BOOT + [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                        {"do": "wait", "ms": 2500}]
    else:
        steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "boss_rush", "start": 1, "end": 1, "tier": args.endless_tier, "endless": True, "wave": 8}
                  if endless else {"do": "boss_rush", "start": 1, "end": 2, "tier": args.rush_tier}]
    dx = -10 if role == "host" else 10
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "kill", "timeout_ms": 120000},
              {"do": "owned", "gid": gid},
              {"do": "chest_gives", "gid": gid},
              {"do": "kill_boss"},
              {"do": "warp_boss_chest", "dx": dx, "dy": -24},
              {"do": "sync", "name": "chest"},
              {"do": "open_boss_chest", "dx": dx, "tries": 6},
              {"do": "wait_for", "state": "results", "timeout_ms": 60000},
              {"do": "mark", "name": "results"},
              {"do": "wait_for", "state": "in_stage", "not": True, "timeout_ms": 60000},
              {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "mark", "name": "next_stage"},
              {"do": "wait", "ms": 1000},
              {"do": "dump_enemies", "len": 256, "label": "next_stage"},
              {"do": "wait", "ms": 3000},
              {"do": "owned", "gid": gid},
              {"do": "rush_state", "label": "next"},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


SKIP_LINE = re.compile(r"\[test\] lobby skip: (solo|host|guest) (fallback|gave up|skipped to chapter (\d+))")
OWNED_LINE = re.compile(r"\[test\] owned gid (\d+): (-?\d+)")
SEED_LINE = re.compile(r"\[test\] stage start: chapter (\d+) hard (\d) seed ([0-9A-F]{8})")
ENEMY_DUMP = re.compile(r"\[test\] enemy dump \d+ obj=\S+ vt=\S+ name=(\S+)")
PREP_LINE = re.compile(r"\[test\] prep screen (12|13|40) entered")


def rush_skip_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Every bot reaches Ch2 on the run's difficulty. A role in --want-skip (solo, host, guest) must have skipped:
    a "skipped to chapter 2" line and no preparation screen after the Ch1 clear. Any other role may skip or fall back
    to the lobby, and the report says which. The boss chest's item is still owned in the next stage, and in co-op
    both stages started on one seed for everybody, with the same enemies in the next one."""
    results = []
    want_ch = 1 if args.skip_endless else 2
    want_hard = min(3, args.endless_tier + 1) > 0 if args.skip_endless else args.rush_tier > 0
    want_skip = {w.strip() for w in (args.want_skip or "").split(",") if w.strip()}
    roles = {"solo"} if args.bots == 1 else {"host", "guest"}
    if want_skip - roles:
        # A typo or a role no bot plays here (host with --bots 1) would otherwise pass unchecked.
        results.append((False, f"--want-skip {sorted(want_skip - roles)}: no bot plays that role here "
                               f"(roles: {', '.join(sorted(roles))})"))
    seen = {}
    seeds, enemies = {}, {}
    for k, (name, text) in enumerate(logs.items()):
        role = "solo" if args.bots == 1 else "host" if k == 0 else "guest"
        got = [int(m.group(2)) for m in OWNED_LINE.finditer(text)]
        adds = [m for m in ITEM_ADD.finditer(text) if int(m.group(1)) == SKIP_LOOT[k % len(SKIP_LOOT)]]
        last = int(adds[-1].group(4)) if adds else None
        ok = len(got) == 2 and last is not None and got[1] == last > got[0]
        results.append((ok, f"{name}: boss chest item owned {got[0] if got else '?'} before, {last} after the chest, "
                            f"{got[1] if len(got) > 1 else '?'} in the next stage"))
        if args.skip_endless:
            m = next((m for m in RUSH_STATE.finditer(text) if m.group(1) == "next"), None)
            tier = min(3, args.endless_tier + 1)
            ok = bool(m) and m.group(5) == "true" and int(m.group(6)) == 9 and int(m.group(7)) == tier
            results.append((ok, f"{name}: Endless wave {m.group(6) if m else '?'}, loot tier {m.group(7) if m else '?'}; "
                                f"want wave 9, tier {tier}"))
        seeds[name] = [m.groups() for m in SEED_LINE.finditer(text)]
        enemies[name] = sorted(ENEMY_DUMP.findall(text))
        cleared = text.find("[stage_flow] Stage ended: boss clear")
        after = text[cleared:] if cleared >= 0 else ""
        results.append((cleared >= 0, f"{name}: Ch1 boss clear {'logged' if cleared >= 0 else 'missing'}"))
        stages = [m for m in STAGE_LINE.finditer(after)]
        if not stages:
            results.append((False, f"{name}: no stage started after the Ch1 clear"))
            continue
        ch, diff, mode = stages[0].groups()
        seen[name] = (int(ch), diff)
        ok = int(ch) == want_ch and (diff == "Hard") == want_hard and mode == ("solo" if args.bots == 1 else "co-op")
        results.append((ok, f"{name}: next stage Chapter {ch} on {diff} ({mode}); want Chapter {want_ch} on "
                            f"{'Hard' if want_hard else 'Normal'}"))
        between = after[:stages[0].start()]
        skip = [m.group(2) for m in SKIP_LINE.finditer(between) if m.group(1) == role]
        preps = PREP_LINE.findall(between)
        how = (skip[-1] if skip else "no lobby skip line") + (f", prep screen {'/'.join(preps)} shown" if preps else
                                                              ", no prep screen")
        if args.skip_lost_acks:
            ok = not any(s.startswith("skipped") for s in skip) and bool(preps) and (role != "host" or "gave up" in skip)
            results.append((ok, f"{name} ({role}): {how}; want no skip and the lobby shown"))
        elif role in want_skip:
            ok = bool(skip) and skip[-1] == f"skipped to chapter {want_ch}" and not preps
            results.append((ok, f"{name} ({role}): {how}; want skipped to chapter {want_ch} with no prep screen"))
        else:
            results.append((True, f"{name} ({role}): {how}"))
        results.append(("Boss Rush mismatch" not in text, f"{name}: no 'Boss Rush mismatch' warning"))
    if len(set(seen.values())) > 1:
        results.append((False, f"bots loaded different stages: {seen}"))
    if args.bots > 1:
        first = next(iter(seeds.values()))
        ok = len(first) == 2 and first[0][2] != first[1][2] and all(s == first for s in seeds.values())
        results.append((ok, f"stage starts (chapter, hard, seed) {seeds}; want two, the same on every bot"))
        one = next(iter(enemies.values()))
        results.append((bool(one) and all(e == one for e in enemies.values()),
                        f"enemies in the next stage: {({n: len(e) for n, e in enemies.items()})}; want the same list on every bot"))
    return results


def boss_rush_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    want_hard = args.rush_tier > 0
    seen = {}
    for name, text in logs.items():
        stages = STAGE_LINE.findall(text)
        if not stages:
            results.append((False, f"{name}: no 'Stage started' line"))
            continue
        ch, diff, mode = stages[-1]
        seen[name] = (int(ch), diff)
        ok = int(ch) == args.rush_chapter and (diff == "Hard") == want_hard and mode == "co-op"
        results.append((ok, f"{name}: Chapter {ch} on {diff} ({mode}); want Chapter "
                            f"{args.rush_chapter} on {'Hard' if want_hard else 'Normal'} (co-op)"))
        mismatch = "Boss Rush mismatch" in text
        results.append((not mismatch, f"{name}: {'a' if mismatch else 'no'} 'Boss Rush mismatch' warning"))
        if int(ch) == args.rush_chapter:
            last_start = [m.start() for m in STAGE_LINE.finditer(text)][-1]
            results.append(rush_landing_result(name, text[last_start:], args.rush_chapter))
    if len(set(seen.values())) > 1:
        results.append((False, f"bots loaded different stages: {seen}"))
    return results


# Arena spots picked by hand, kept apart from kBossWarps so that the check fails when the table is wrong.
RUSH_SPOTS = {3: (1848, 400)}  # Ch3: on the hammer


def rush_landing_result(name: str, seg: str, chapter: int) -> tuple[bool, str]:
    """Where the run's own warp put this bot (host or guest: guests take the host's spot): the
    warp's target must be the chapter's arena spot in kBossWarps (the scenario turns
    rush_warp_into_arena on), and the bot must stand there 4 s later, by warp_spots' rule:
    within 24 px of its x, on a floor at or below its y."""
    want = RUSH_SPOTS.get(chapter) or boss_warp_table()[chapter][0]
    checks = WARP_CHECK.findall(seg)
    pos = SETTLED_POS.findall(seg)
    if not checks or not pos:
        return (False, f"{name}: Ch{chapter}: no Boss Rush warp ({len(checks)} warp checks, "
                       f"{'a' if pos else 'no'} settled position)")
    label, _, _, tx, ty, _ = checks[-1]
    tx, ty = int(tx), int(ty)
    if (tx, ty) != want:
        return (False, f"{name}: Ch{chapter} ({label}): warped to ({tx},{ty}), but the arena spot is {want}")
    px, py = (int(v) for v in pos[-1])
    ok = settled_on_spot(px, py, tx, ty)
    return (ok, f"{name}: Ch{chapter} ({label}): landed at ({px},{py}), arena spot ({tx},{ty}), "
                f"dx {px - tx:+d} dy {py - ty:+d}")


def endless_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Endless on a one-chapter route (Ch1), started at wave 8 (the last Normal-loot wave): every
    bot logs the boss's HP (1680 x 1.1^7), the party kills it (a cheat drops each copy to 100 HP
    after both hit it) and opens the boss chest; auto-advance relaunches Ch1 as wave 9 on Hard (the
    first loot step), where every bot checks the stage loaded on Hard, the boss's HP still follows
    the curve (1680 x 1.1^8: Hard's own x2.75 taken back out) and the enemy clock (x1.16). Then the
    host ends the run and every bot logs the scoreboard. --endless-tier S starts the run on tier S
    (wave 1..8 = loot S, wave 9 = loot S+1 with the boss still on S x the curve)."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "boss_rush", "start": 1, "end": 1, "tier": args.endless_tier, "endless": True, "wave": 8}]
    dx = -10 if role == "host" else 10
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[1]},
              {"do": "wait", "ms": 4000},
              {"do": "rush_state", "label": "first"},
              {"do": "sync", "name": "w1", "timeout_ms": 120000},
              {"do": "warp_boss", "chapter": 1},
              {"do": "wait", "ms": 3000},
              {"do": "boss_bar", "label": "first"},
              {"do": "fight_boss", "timeout_ms": 60000}]
    steps += boss_attack_round(2)
    steps += [{"do": "sync", "name": "w1_hit", "timeout_ms": 120000},
              {"do": "boss_hp_set", "hp": 100},
              # boss_hp_set does not hold against the Endless HP rescale: on a Hard start the fight
              # still takes ~170 s on a quiet PC, so 180 s timed out under load (boss chest stuck at 2).
              {"do": "fight_boss", "until": "dead", "timeout_ms": 420000},
              {"do": "wait", "ms": 4000},
              {"do": "meter", "label": "first"},
              {"do": "sync", "name": "boss_down", "timeout_ms": 120000},
              {"do": "warp_boss_chest", "dx": dx, "dy": args.chest_dy},
              {"do": "sync", "name": "chest"},
              {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
              {"do": "wait_for", "state": "results", "timeout_ms": 60000, "required": False},
              {"do": "rush_state", "label": "results"},
              # Auto-advance: the host's game saves, sets Hard (loot step) and relaunches Ch1.
              {"do": "wait_for", "state": "in_stage", "not": True, "timeout_ms": 120000},
              {"do": "wait_for", "state": "in_stage", "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[1]},
              {"do": "enemy_clock", "op": "start", "label": "second"},
              {"do": "wait", "ms": 6000},
              {"do": "enemy_clock", "op": "stop", "label": "second"},
              {"do": "rush_state", "label": "second"},
              {"do": "sync", "name": "w2_in", "timeout_ms": 180000},
              {"do": "warp_boss", "chapter": 1},
              {"do": "wait", "ms": 3000},
              {"do": "boss_bar", "label": "second"},
              {"do": "sync", "name": "w2", "timeout_ms": 120000}]
    if role == "host":
        steps += [{"do": "rush_stop"}]
    steps += [{"do": "wait", "ms": 10000},
              {"do": "rush_state", "label": "end"},
              {"do": "sync", "name": "end", "timeout_ms": 120000}]
    return steps


RUSH_STATE = re.compile(r"\[test\] rush_state (\w+): active=(\w+) finished=(\w+) mirror=(\w+) endless=(\w+) "
                        r"wave=(\d+) ch=\d+ route=\S+ tier=(\d+) \| wave=(\d+) hp=([\d.]+) atk=([\d.]+) speed=([\d.]+)")
BAR_FAFNI = re.compile(r"\[test\] boss_bar (\w+): .*?fafni@\S+ (\d+)/(\d+)")
ENDLESS_CLOCK = re.compile(r"\[test\] enemy_clock second: enemies (\d+) ratio ([\d.]+) others (\d+) ratio ([\d.]+)")
ENDLESS_OVER = re.compile(r"\[mod\] Endless run over \(([^)]*)\): wave (\d+) \((\d+) bosses beaten.*?\| rows=(.*)")
ENDLESS_ROW = re.compile(r"\[([^\]]*?)(\*?) boss=(\d+) total=(\d+) kills=(\d+) deaths=(\d+) taken=(\d+) heals=(\d+)\]")
GERGOTH_SOLO_HP = 1200
GERGOTH_NORMAL_HP = 1680  # Ch1 Normal, 2 players (mvp_card scenario)
# Ch1 boss HP over Normal per tier (endless_core.h TierBossHp: datamine Hard x2.75, Hard+ x2, Legend x4 over Hard)
# and enemy speed per tier (TierSpeed).
CH1_TIER_HP = (1.0, 2.75, 5.5, 11.0)
TIER_SPEED = (1.0, 1.0, 1.15, 1.30)


def endless_want(start: int) -> dict[str, tuple]:
    """label -> (wave, loot tier, stage difficulty, Endless HP multiplier on top of the stage, boss HP).
    Wave 8 is the start tier's own stage on the 1.1^7 curve; wave 9 steps the loot (and the stage) up a
    tier, and Endless takes that tier's extra boss HP back out so the boss stays at start x 1.1^8."""
    nxt = min(3, start + 1)
    diff = lambda t: "Hard" if t else "Normal"
    return {"first": (8, start, diff(start), 1.1 ** 7, GERGOTH_NORMAL_HP * CH1_TIER_HP[start] * 1.1 ** 7),
            "second": (9, nxt, diff(nxt), 1.1 ** 8 * CH1_TIER_HP[start] / CH1_TIER_HP[nxt],
                       GERGOTH_NORMAL_HP * CH1_TIER_HP[start] * 1.1 ** 8)}


def endless_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    own: dict[str, tuple[str, int]] = {}
    views: dict[str, dict[str, int]] = {}
    for k, (name, text) in enumerate(logs.items()):
        role = "host" if k == 0 else "guest"
        states = {m.group(1): m for m in RUSH_STATE.finditer(text)}
        bars = {m.group(1): (int(m.group(2)), int(m.group(3))) for m in BAR_FAFNI.finditer(text)}
        stages = STAGE_LINE.findall(text)
        for idx, (label, (wave, tier, diff, hp_mult, boss_hp)) in enumerate(endless_want(args.endless_tier).items()):
            m = states.get(label)
            ok = bool(m) and m.group(5) == "true" and m.group(2) == "true" and int(m.group(6)) == wave \
                and int(m.group(7)) == tier and int(m.group(8)) == wave and abs(float(m.group(9)) - hp_mult) < 0.006
            results.append((ok, f"{name}: {label} rush state {m.group(0)[len('[test] rush_state '):] if m else 'missing'}"
                                f"; want an active Endless run on wave {wave}, loot tier {tier}, enemy HP x{hp_mult:.3f} on the stage"))
            got_diff = stages[idx][1] if idx < len(stages) else "?"
            results.append((got_diff == diff, f"{name}: {label} stage loaded on {got_diff}; want {diff}"))
            got = bars.get(label)
            ok = bool(got) and abs(got[1] - boss_hp) <= 3 and got[0] >= got[1] - 3
            results.append((ok, f"{name}: {label} Gergoth HP {got[0] if got else '?'}/{got[1] if got else '?'}; "
                                f"want full at {boss_hp:.0f}"))
        c = ENDLESS_CLOCK.search(text)
        want_clock = 1.16 * TIER_SPEED[args.endless_tier]
        ok = bool(c) and int(c.group(1)) > 0 and abs(float(c.group(2)) - want_clock) < 0.005 and abs(float(c.group(4)) - 1.0) < 0.001
        results.append((ok, f"{name}: wave 9 enemy clock {c.group(0)[len('[test] enemy_clock second: '):] if c else 'missing'}"
                            f"; want enemies x{want_clock:.3f}, everything else x1.000"))
        over = ENDLESS_OVER.search(text)
        if not over:
            results.append((False, f"{name}: no 'Endless run over' line"))
            continue
        ok = int(over.group(2)) == 9
        if role == "host":
            ok = ok and over.group(1) == "stopped by the host"
        results.append((ok, f"{name}: run over ({over.group(1)}) at wave {over.group(2)}; want wave 9"))
        rows = ENDLESS_ROW.findall(over.group(4))
        results.append((len(rows) == args.bots, f"{name}: scoreboard rows {[r[0] for r in rows]}; want {args.bots}"))
        views[name] = {r[0]: int(r[2]) for r in rows}
        me = [r for r in rows if r[1] == "*"]
        if me:
            own[name] = (me[0][0], int(me[0][2]))
            results.append((int(me[0][2]) > 0, f"{name}: own boss damage over the run {me[0][2]}; want > 0"))
        if role == "host":
            mid = "[mod] Endless: wave 8 cleared" in text
            results.append((mid, f"{name}: {'logged' if mid else 'no'} 'wave 8 cleared'"))
    truth = {p: d for p, d in own.values()}
    for name, rows in views.items():
        for pname, dmg in rows.items():
            if pname in truth:
                ok = abs(dmg - truth[pname]) <= max(2, truth[pname] * 0.01)
                results.append((ok, f"{name}: sees {pname} at {dmg} run boss damage; {pname}'s own {truth[pname]}"))
    total = sum(truth.values())
    cap = endless_want(args.endless_tier)["first"][4] * 1.02
    results.append((0 < total <= cap, f"party run boss damage {total}; want 1..{cap:.0f} (one boss kill, cheat not counted)"))
    return results


def endless_over_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The end of an Endless run in co-op: the host starts Endless on Legend (Ch1), every bot waits in
    the stage, the host ends the run, and every bot logs the Boss Rush state 3 s and 14 s later (the
    ENDLESS OVER HUD is up, then gone after 10 s) and waits for the scoreboard card to close (10 s
    after it opens). The host's Difficulty goes back to the run's start pick (Legend) and its Expansion
    tier to what it was before the run (Hard, from the scenario's selected_tier 0); a guest's doesn't move."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "boss_rush", "start": 1, "end": 1, "tier": 3, "endless": True}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "wait", "ms": 3000},
              {"do": "rush_state", "label": "running"},
              {"do": "sync", "name": "in_stage", "timeout_ms": 180000}]
    if role == "host":
        steps += [{"do": "rush_stop"}]
    steps += [{"do": "wait", "ms": 3000},
              {"do": "rush_state", "label": "over"},
              {"do": "wait", "ms": 11000},
              {"do": "rush_state", "label": "later"},
              {"do": "wait", "ms": 8000},
              {"do": "sync", "name": "end", "timeout_ms": 120000}]
    return steps


ENDLESS_OVER_STATE = re.compile(r"\[test\] rush_state (\w+): active=(\w+) finished=(\w+) mirror=(\w+) endless=(\w+) "
                                r"wave=(\d+) ch=\d+ route=\S+ tier=(\d+)")
CARD_CLOSED = re.compile(r"\[mod\] Endless scoreboard card closed after (\d+) ms")


def endless_over_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for k, (name, text) in enumerate(logs.items()):
        host = k == 0
        st = {m.group(1): m for m in ENDLESS_OVER_STATE.finditer(text)}
        want = {"running": ("true", "false", "3"), "over": ("false", "true", "3"), "later": ("false", "false", "3")}
        for label, (active, finished, tier) in want.items():
            m = st.get(label)
            ok = bool(m) and m.group(2) == active and m.group(3) == finished and m.group(5) == "true"
            if host or label == "running":
                ok = ok and m.group(7) == tier  # a guest mirrors the host's tier once the host sends it
            results.append((ok, f"{name}: {label} {m.group(0)[len('[test] rush_state '):] if m else 'missing'}; "
                                f"want active={active} finished={finished} tier={tier}"))
        reset = "[mod] Active Hard tier set to Hard" in text[text.find("rush_state running"):]
        if host:
            results.append((reset, f"{name}: {'logged' if reset else 'no'} 'Active Hard tier set to Hard' after the run "
                                   f"(Expansion tier back to its pre-run Hard)"))
        else:
            results.append((not reset, f"{name}: guest's own tier {'changed to Hard (should not)' if reset else 'untouched'}"))
        c = CARD_CLOSED.search(text)
        ok = bool(c) and 9500 <= int(c.group(1)) <= 11500
        results.append((ok, f"{name}: scoreboard card closed after {c.group(1) + ' ms' if c else '?'}; want about 10000"))
        over = "[mod] Endless run over" in text
        results.append((over, f"{name}: {'logged' if over else 'no'} 'Endless run over'"))
    return results


def endless_leave_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """A guest leaves during the host's Endless run: the host starts Endless from wave 8 (Ch1), brings
    everyone back to the lobby without ending the run, and the guest leaves the team there and starts
    Ch1 in Single Player, where nothing of the host's wave may be left."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "boss_rush", "start": 1, "end": 1, "tier": 0, "endless": True, "wave": 8}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "wait", "ms": 4000},
              {"do": "rush_state", "label": "running"},
              {"do": "sync", "name": "in_stage", "timeout_ms": 180000}]
    if role == "host":
        return steps + [{"do": "return_lobby"},
                        {"do": "wait_for", "state": "host_lobby", "timeout_ms": 120000},
                        {"do": "sync", "name": "end", "timeout_ms": 600000}]
    return steps + [{"do": "wait_for", "state": "guest_lobby", "timeout_ms": 120000},
                    {"do": "wait", "ms": 5000},
                    {"do": "rush_state", "label": "lobby"}] + GUEST_LEAVE + [
                    {"do": "wait", "ms": 3000},
                    {"do": "rush_state", "label": "left"},
                    {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 1500},
                    {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 2500},
                    {"do": "launch", "chapter": 1, "hard": False},
                    {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                    {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                    {"do": "track_enemy", "name": BOSS_CODE[1]},
                    {"do": "wait", "ms": 5000},
                    {"do": "rush_state", "label": "solo"},
                    {"do": "warp_boss", "chapter": 1},
                    {"do": "wait", "ms": 3000},
                    {"do": "boss_bar", "label": "solo"},
                    {"do": "sync", "name": "end", "timeout_ms": 600000}]


def endless_leave_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    name, text = list(logs.items())[1]
    st = {m.group(1): m for m in RUSH_STATE.finditer(text)}
    out = []
    for label, active, hp_scaled in (("running", "true", True), ("left", "false", False), ("solo", "false", False)):
        m = st.get(label)
        ok = bool(m) and m.group(2) == active and (float(m.group(9)) > 1.5) == hp_scaled
        out.append((ok, f"{name}: {m.group(0)[len('[test] rush_state '):] if m else label + ' missing'}; want "
                        f"active={active}, enemy HP {'scaled' if hp_scaled else 'x1'}"))
    left = "Left the host's Endless run" in text
    out.append((left, f"{name}: 'Left the host's Endless run' {'logged' if left else 'missing'}"))
    bar = {m.group(1): int(m.group(3)) for m in BAR_FAFNI.finditer(text)}.get("solo")
    out.append((bar == GERGOTH_SOLO_HP, f"{name}: solo Ch1 boss max HP {bar}; want {GERGOTH_SOLO_HP}"))
    return out


def boss_hp_probe_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """RE probe for the boss HP bar: both bots go to Ch1's boss (fafni), dump it (0x1000 bytes and
    0x200 behind every pointer it holds) before the fight and after each round of attacks. Both
    bots warp next to the boss's live position and attack it from alternating sides."""
    boss = "fafni"
    dump = {"do": "dump_enemies", "name": boss, "len": 0x1000, "follow": True}

    def attack_round() -> list[dict]:
        out = []
        for _ in range(8):
            out += [{"do": "warp_enemy", "dx": -40, "dy": -48},
                    {"do": "stick", "x": 1, "y": 0, "ms": 80},
                    {"do": "press", "button": "X", "ms": 80, "gap_ms": 200, "count": 5},
                    {"do": "warp_enemy", "dx": 40, "dy": -48},
                    {"do": "stick", "x": -1, "y": 0, "ms": 80},
                    {"do": "press", "button": "X", "ms": 80, "gap_ms": 200, "count": 5}]
        return out

    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "track_enemy", "name": boss},
              {"do": "wait", "ms": 3000},
              {**dump, "label": "stage_start"},
              {"do": "warp_boss", "chapter": 1},
              {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "in_boss_room"},
              {**dump, "label": "before_hits"},
              {"do": "sync", "name": "dump0"}]
    for r in (1, 2, 3):
        steps += attack_round()
        steps += [{"do": "sync", "name": f"hits{r}", "timeout_ms": 120000},
                  {"do": "wait", "ms": 500},
                  {**dump, "label": f"after_hits{r}"},
                  {"do": "state"},
                  {"do": "sync", "name": f"dump{r}"}]
    steps += [{"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def boss_hp_probe_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        dumps = re.findall(r"\[test\] enemy dump (\d+) ", text)
        seqs = sorted(set(dumps))
        results.append((len(seqs) >= 3, f"{name}: {len(dumps)} enemy dump line(s) in {len(seqs)} dump(s); "
                                        f"analyse with tools/re/enemy_hp_diff.py"))
    return results


BOSS_CODE = {1: "fafni", 2: "puppet", 3: "last", 4: "brau", 5: "death", 6: "x1dr00",
             7: "asyu", 8: "DLL_Region", 9: "DLL_PsBeel", 10: "DLL_FcDracula",
             11: "DLL_Ryukotsu"}  # same table as stage_map.py and src/boss_hud.cpp


def parse_chapters(spec: str, last: int = 11) -> list[int]:
    out = []
    for part in spec.split(","):
        if "-" in part:
            a, b = part.split("-")
            out += list(range(int(a), int(b) + 1))
        elif part.strip():
            out.append(int(part))
    return [c for c in out if 1 <= c <= last]


def boss_attack_round(cycles: int) -> list[dict]:
    out = []
    for _ in range(cycles):
        out += [{"do": "warp_enemy", "dx": -40, "dy": -48},
                {"do": "stick", "x": 1, "y": 0, "ms": 80},
                {"do": "press", "button": "X", "ms": 80, "gap_ms": 200, "count": 5},
                {"do": "warp_enemy", "dx": 40, "dy": -48},
                {"do": "stick", "x": -1, "y": 0, "ms": 80},
                {"do": "press", "button": "X", "ms": 80, "gap_ms": 200, "count": 5}]
    return out


def boss_hp_bar_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """For every chapter in --chapters (default 1-11): the host launches it, every bot logs the
    boss bar state at the stage start, next to the boss, and after attacking it, then the host
    returns the party to the lobby for the next chapter."""
    steps = into_room(role, args.bots)
    for c in parse_chapters(args.chapters):
        if role == "host":
            steps += [{"do": "wait", "ms": 2000},
                      {"do": "launch", "chapter": c, "hard": False}]
        # Loads get slow while several rooms share the PC (162 s seen with 4 rooms).
        steps += [{"do": "wait_for", "state": "chapter", "n": c, "timeout_ms": 360000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 120000},
                  {"do": "track_enemy", "name": BOSS_CODE[c]},
                  {"do": "wait", "ms": 3000},
                  {"do": "boss_bar", "label": f"ch{c}_start"},
                  {"do": "sync", "name": f"ch{c}_start", "timeout_ms": 120000},
                  {"do": "warp_boss", "chapter": c},
                  {"do": "wait", "ms": 5000},
                  {"do": "sync", "name": f"ch{c}_room", "timeout_ms": 120000},
                  {"do": "boss_bar", "label": f"ch{c}_near"}]
        # Fight through the boss's intro (Dracula talks, R. The Count and Legion start out of reach)
        # until it takes damage, then a few more swings.
        steps += [{"do": "fight_boss", "timeout_ms": args.fight_ms}]
        if c in args.next_form_chapters:
            # Multi-form boss: fight on until the next form takes over, and log the bar there.
            # Cheat (test only): the first form drops to 1 HP so the next hit ends it.
            steps += [{"do": "boss_bar", "label": f"ch{c}_form1"},
                      {"do": "boss_hp_set", "hp": 1},
                      {"do": "fight_boss", "until": "form", "form": 1, "timeout_ms": args.fight_ms * 3},
                      {"do": "wait", "ms": 1500},
                      {"do": "boss_bar", "label": f"ch{c}_form2"},
                      {"do": "fight_boss", "until": "hurt", "timeout_ms": args.fight_ms},
                      {"do": "sync", "name": f"ch{c}_form2_hurt", "timeout_ms": 120000}]
            # The host cheats form 2 a moment later, so a guest's copy dies first (the case where its
            # bar used to stay on a stale form-2 copy at 1 HP).
            if role == "host":
                steps.append({"do": "wait", "ms": 2000})
            steps += [{"do": "boss_hp_set", "hp": 1},
                      {"do": "fight_boss", "until": "form", "form": 2, "timeout_ms": args.fight_ms * 3},
                      {"do": "wait", "ms": 1500},
                      {"do": "boss_bar", "label": f"ch{c}_form3"}]
        steps += boss_attack_round(2)
        steps += [{"do": "wait", "ms": 500},
                  {"do": "boss_bar", "label": f"ch{c}_hit"},
                  {"do": "sync", "name": f"ch{c}_done", "timeout_ms": 120000}]
        if role == "host":
            steps.append({"do": "return_lobby"})
        steps += [{"do": "wait_for", "state": "host_lobby" if role == "host" else "guest_lobby",
                   "timeout_ms": 120000},
                  {"do": "wait", "ms": 4000},
                  {"do": "sync", "name": f"ch{c}_lobby", "timeout_ms": 120000}]
    steps += [{"do": "state"}, {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


BOSS_BAR = re.compile(r"\[test\] boss_bar ch(\d+)_(start|near|hit|form1|form2|form3): chapter=(\d+) boss_code=(\S+) "
                      r"form=-?\d+ tracked=(\S+) hp=(-?\d+) max=(-?\d+) visible=(true|false)")


# Ch8 Legion's core sits inside its shell of corpses, so the bots may not reach it; its HP drop
# is reported but not required. Ch6 Dracula and Ch10 R. The Count only have an intro (immune while
# talking), which fight_boss waits out.
BOSS_NO_QUICK_DAMAGE = {8}


def boss_hp_bar_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    hit_hp: dict[int, dict[str, tuple[int, int]]] = {}
    for name, text in logs.items():
        rows = {(int(m.group(1)), m.group(2)): m for m in BOSS_BAR.finditer(text)}
        for c in parse_chapters(args.chapters):
            near, hit = rows.get((c, "near")), rows.get((c, "hit"))
            if not near or not hit:
                results.append((False, f"{name}: Ch{c}: boss_bar lines missing"))
                continue
            ok_near = near.group(5) == BOSS_CODE[c] and near.group(8) == "true" and int(near.group(7)) > 0
            results.append((ok_near, f"{name}: Ch{c} next to the boss: tracked {near.group(5)} "
                                     f"{near.group(6)}/{near.group(7)} visible={near.group(8)}; "
                                     f"want {BOSS_CODE[c]}, visible"))
            hp, mx = int(hit.group(6)), int(hit.group(7))
            dropped = 0 <= hp < mx
            if c in BOSS_NO_QUICK_DAMAGE:
                results.append((hit.group(5) == BOSS_CODE[c] or hit.group(5) in ("x1dr01", "DRA3"),
                                f"{name}: Ch{c} after attacks: {hit.group(5)} {hp}/{mx} visible={hit.group(8)} "
                                f"(info: this boss can't be hurt this early, HP drop not required)"))
            elif c in args.next_form_chapters:
                for label, want in (("form2", "x1dr01"), ("form3", "DRA3")):
                    f = rows.get((c, label))
                    ok = bool(f) and f.group(5) == want and f.group(8) == "true"
                    results.append((ok, f"{name}: Ch{c} {label}: bar tracks {f.group(5) if f else '?'} "
                                        f"{f.group(6) if f else '?'}/{f.group(7) if f else '?'} "
                                        f"visible={f.group(8) if f else '?'}; want {want}, visible"))
            else:
                # A hurt boss that is still alive must have its bar showing.
                visible_ok = hit.group(8) == "true" or hp <= 0
                results.append((hit.group(5) == BOSS_CODE[c] and dropped and visible_ok,
                                f"{name}: Ch{c} after attacks: {hp}/{mx} visible={hit.group(8)}; "
                                f"want HP below max, bar visible"))
            hit_hp.setdefault(c, {})[name] = (hp, mx)
            start = rows.get((c, "start"))
            if start:
                results.append((start.group(8) == "false",
                                f"{name}: Ch{c} at the stage start: visible={start.group(8)}; want hidden"))
    for c, per in sorted(hit_hp.items()):
        maxes = {mx for _, mx in per.values()}
        results.append((len(maxes) == 1, f"Ch{c}: max HP per bot {sorted(maxes)}; want the same on every bot"))
    return results


def party_scale_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Party-size boss scaling: only the host sets Standard (+10% boss HP per extra player); the
    host starts Ch1 Normal, every bot logs its player count and multiplier, then the boss's HP next
    to it and after a few hits."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[1]},
              {"do": "wait", "ms": 3000},
              {"do": "sync", "name": "in", "timeout_ms": 120000},
              {"do": "party_scale", "label": "in"},
              {"do": "warp_boss", "chapter": 1},
              {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "room", "timeout_ms": 120000},
              {"do": "party_scale", "label": "room"},
              {"do": "boss_bar", "label": "near"},
              {"do": "fight_boss", "timeout_ms": 60000}]
    steps += boss_attack_round(2)
    steps += [{"do": "wait", "ms": 500},
              {"do": "boss_bar", "label": "hit"},
              {"do": "sync", "name": "end", "timeout_ms": 120000},
              {"do": "state"}]
    return steps


PARTY_SCALE = re.compile(r"\[test\] party_scale (\w+): mode=(\d+) players=(\d+) chapter=(\d+) mult=([\d.]+)")
PARTY_SCALED = re.compile(r"\[test\] endless scaled enemy \S+: (\d+)/(\d+) \(base max (\d+), x([\d.]+), party x([\d.]+)\)")
GERGOTH_RECORD_HP = 1200  # EnemyParam.dat fafni (vanilla data reference)


def party_scale_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    n = args.bots
    want_mult = 1.0 + 0.10 * (n - 1)
    maxes = {}
    for name, text in logs.items():
        rows = {m.group(1): m for m in PARTY_SCALE.finditer(text)}
        room = rows.get("room")
        if not room:
            results.append((False, f"{name}: party_scale line missing"))
            continue
        mode, players, mult = int(room.group(2)), int(room.group(3)), float(room.group(5))
        results.append((mode == 2, f"{name}: setting {mode}; want 2 (Standard, the host's: guests have it off locally)"))
        results.append((players == n, f"{name}: {players} player(s) counted in the stage; want {n}"))
        results.append((abs(mult - want_mult) < 1e-3, f"{name}: boss multiplier x{mult:.3f}; want x{want_mult:.3f}"))
        scaled = [m for m in PARTY_SCALED.finditer(text) if abs(float(m.group(5)) - 1.0) > 1e-6]
        if not scaled:
            results.append((False, f"{name}: no boss was scaled"))
            continue
        base = int(scaled[0].group(3))
        results.append((True, f"{name}: info: the game's own boss max HP with {n} players = {base} "
                              f"(record {GERGOTH_RECORD_HP}, x{base / GERGOTH_RECORD_HP:.3f} vanilla co-op scaling)"))
        bars = {m.group(1): m for m in BAR_FAFNI.finditer(text)}
        near, hit = bars.get("near"), bars.get("hit")
        if not near or not hit:
            results.append((False, f"{name}: boss_bar lines missing"))
            continue
        mx = int(near.group(3))
        want = round(base * want_mult)
        results.append((abs(mx - want) <= 1, f"{name}: boss max HP next to it {mx}; want {want} ({base} x{want_mult:.2f})"))
        hp_hit, mx_hit = int(hit.group(2)), int(hit.group(3))
        results.append((0 <= hp_hit < mx_hit and mx_hit == mx,
                        f"{name}: after hits {hp_hit}/{mx_hit}; want below max, max unchanged"))
        maxes[name] = mx
    results.append((len(set(maxes.values())) == 1 and len(maxes) == n,
                    f"boss max HP per bot {maxes}; want the same on all {n}"))
    return results


POTION_GID = 2322
CURSES_ALL = 7  # curses_core.h: Swift Foes 1, Cruel Foes 2, No Healing 4


def curses_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Ch1 twice. First with every curse, set by the host only; then the host has none while the guests set all of
    theirs. Each time: what counts on this bot, enemy speed, a potion after losing 60 HP, and 10 s of touching the boss."""
    steps = into_room(role, args.bots)
    for label, host_set, guest_set in (("on", CURSES_ALL, 0), ("off", 0, CURSES_ALL)):
        steps += [{"do": "curses", "label": f"lobby_{label}", "set": host_set if role == "host" else guest_set},
                  {"do": "wait", "ms": 4000},
                  {"do": "sync", "name": f"set_{label}", "timeout_ms": 120000}]
        if role == "host":
            steps.append({"do": "launch", "chapter": 1, "hard": False})
        steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 120000},
                  {"do": "wait", "ms": 2000},
                  {"do": "curses", "label": label},
                  {"do": "enemy_clock", "op": "start", "label": label},
                  {"do": "hp", "delta": -60},
                  {"do": "wait", "ms": 1500},
                  {"do": "eat", "gid": POTION_GID},
                  {"do": "wait", "ms": 5000},
                  {"do": "enemy_clock", "op": "stop", "label": label},
                  {"do": "curses", "label": f"instage_{label}", "set": 1},
                  {"do": "sync", "name": f"boss_{label}", "timeout_ms": 120000},
                  {"do": "track_enemy", "name": BOSS_CODE[1]},
                  {"do": "warp_boss", "chapter": 1},
                  {"do": "wait", "ms": 3000},
                  {"do": "log", "text": f"touch_{label}"}]
        for _ in range(6):  # where warp_boss puts them it never touches them
            steps += [{"do": "warp_enemy", "dx": 0, "dy": 0}, {"do": "wait", "ms": 1650}]
        steps += [{"do": "log", "text": f"touched_{label}"},
                  {"do": "sync", "name": f"done_{label}", "timeout_ms": 120000}]
        if role == "host":
            steps.append({"do": "return_lobby"})
        steps += [{"do": "wait_for", "state": "host_lobby" if role == "host" else "guest_lobby", "timeout_ms": 120000},
                  {"do": "wait", "ms": 4000},
                  {"do": "sync", "name": f"lobby_{label}", "timeout_ms": 120000}]
    return steps


CURSE_STATE = re.compile(r"\[test\] curses (on|off): set=(\d+) active=(\d+) speed=([\d.]+) damage=([\d.]+) luck=(\d+)")
CURSE_CLOCK = re.compile(r"\[test\] enemy_clock (on|off): enemies (\d+) ratio ([\d.]+) others (\d+) ratio ([\d.]+)")
CURSE_HIT = re.compile(r"\[test\] curse: hit ([\d.]+) -> ([\d.]+)")
HP_CHANGE = re.compile(r"\[test\] run_stats hp (-?\d+) -> (-?\d+)")
ATE = re.compile(r"\[test\] ate item \d+: hp (-?\d+) -> (-?\d+)")


def touch_losses(text: str, label: str) -> list[int]:
    """HP lost each time while the bot stood in the boss. Not the last blow: it takes only what is left."""
    part = text.partition(f"touch_{label}")[2].partition(f"touched_{label}")[0]
    return [int(m.group(1)) - int(m.group(2)) for m in HP_CHANGE.finditer(part) if int(m.group(1)) > int(m.group(2)) > 0]


def curses_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    want = {"on": (CURSES_ALL, 1.2, 1.5, 15), "off": (0, 1.0, 1.0, 0)}
    for name, text in logs.items():
        states = {m.group(1): (int(m.group(3)), float(m.group(4)), float(m.group(5)), int(m.group(6))) for m in CURSE_STATE.finditer(text)}
        clocks = {m.group(1): m for m in CURSE_CLOCK.finditer(text)}
        for label in ("on", "off"):
            results.append((states.get(label) == want[label],
                            f"{name}: {label}: (curses, speed, damage, luck) {states.get(label)}; want {want[label]}, the host's"))
            m = clocks.get(label)
            ok = bool(m) and int(m.group(2)) > 0 and abs(float(m.group(3)) - want[label][1]) < 0.005 and abs(float(m.group(5)) - 1.0) < 0.001
            results.append((ok, f"{name}: {label}: enemies x{m.group(3) if m else '?'}, the rest x{m.group(5) if m else '?'}; "
                                f"want x{want[label][1]:.2f} and x1.00"))
            results.append((f"curses set instage_{label}: refused" in text, f"{name}: {label}: curses can't be changed in the stage"))
        ate = [(int(m.group(1)), int(m.group(2))) for m in ATE.finditer(text)]
        results.append((len(ate) == 2 and ate[0][1] <= ate[0][0], f"{name}: potion with No Healing {ate[:1]}; want no gain"))
        results.append((len(ate) == 2 and ate[1][1] > ate[1][0], f"{name}: potion without curses {ate[1:]}; want a gain"))
        on, _, off = text.partition("[test] curses set lobby_off")
        hits = [(float(m.group(1)), float(m.group(2))) for m in CURSE_HIT.finditer(on)]
        results.append((all(abs(b - 1.5 * a) < 0.2 for a, b in hits), f"{name}: Cruel Foes: every one of {len(hits)} hit(s) x1.5"))
        results.append(("[test] curse:" not in off, f"{name}: nothing of a curse in the second stage"))
        cursed, plain = touch_losses(text, "on"), touch_losses(text, "off")
        usual = [Counter(x).most_common(1)[0][0] if x else 0 for x in (cursed, plain)]  # the boss's touch, not another attack
        results.append((usual[1] > 0 and abs(usual[0] - 1.5 * usual[1]) <= 1.0,
                        f"{name}: HP lost per touch {usual[0]} with Cruel Foes, {usual[1]} without; want x1.5 (all: {cursed} / {plain})"))
    return results


def curses_page_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo, with the buttons only: X on chapter select opens the curses page, the first and third curse are put on, B closes it,
    and the chapter under the hand (which must not have moved) is played with them."""
    return BOOT + [
        {"do": "press", "button": "A", "gap_ms": 3500},  # Single Player
        {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000},
        *OPEN_CHAPTERS, to_row(1), {"do": "log", "text": "page_button"}, {"do": "wait", "ms": 3000},
        {"do": "press", "button": "X", "gap_ms": 1500},
        {"do": "press", "button": "A", "gap_ms": 800},
        {"do": "press", "button": "Down", "count": 2, "gap_ms": 800},
        {"do": "press", "button": "A", "gap_ms": 800}, {"do": "log", "text": "page_filled"}, {"do": "wait", "ms": 4000},
        {"do": "press", "button": "B", "gap_ms": 1500}, {"do": "log", "text": "page_closed"}, {"do": "wait", "ms": 3000},
        {"do": "wait_for", "state": "menu_row", "n": 1, "timeout_ms": 3000},
        {"do": "press", "button": "A", "gap_ms": 3500},
        *START_FROM_CHAPTERS, {"do": "curses", "label": "played"}, {"do": "state"}]


CURSES_PAGE = re.compile(r"\[test\] curses page: open=(\w+) row=(\d+) set=(\d+)")


def curses_page_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    want = [("true", "0", "0"), ("true", "0", "1"), ("true", "1", "1"), ("true", "2", "1"), ("true", "2", "5"), ("false", "2", "5")]
    for name, text in logs.items():
        seen = CURSES_PAGE.findall(text)
        results.append((seen == want, f"{name}: (open, row, curses) after each button {seen}; want {want}"))
        played = re.search(r"\[test\] curses played: set=(\d+) active=(\d+)", text)
        results.append((bool(played) and played.groups() == ("5", "5"), f"{name}: curses in the stage {played.groups() if played else None}; want 5"))
        stages = [s[0] for s in STAGE_LINE.findall(text)]
        results.append((stages == ["1"], f"{name}: chapters played {stages}; want 1, the page's buttons don't reach the game"))
    return results


def curses_page_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The same page from the lobby: the host puts the first and third curse on with the buttons and starts chapter 1 from the menu."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "press", "button": "A", "gap_ms": 1000},        # Preparations
                  *OPEN_CHAPTERS, to_row(1),
                  {"do": "press", "button": "X", "gap_ms": 1500}, {"do": "press", "button": "A", "gap_ms": 800},
                  {"do": "press", "button": "Down", "count": 2, "gap_ms": 800},
                  {"do": "press", "button": "A", "gap_ms": 800}, {"do": "log", "text": "page_filled"}, {"do": "wait", "ms": 3000},
                  {"do": "press", "button": "B", "gap_ms": 1500}, {"do": "press", "button": "A", "gap_ms": 4000},
                  {"do": "sync", "name": "picked"}, {"do": "wait", "ms": 4000},  # the guest hears of it
                  {"do": "press", "button": "B", "gap_ms": 1000}, *HOST_READY_START]
    else:
        steps += [{"do": "sync", "name": "picked", "timeout_ms": 120000}]
    return steps + [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait", "ms": 5000},
                    {"do": "curses", "label": "played"}, {"do": "sync", "name": "end", "timeout_ms": 60000}]


def curses_page_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        played = re.search(r"\[test\] curses played: set=(\d+) active=(\d+)", text)
        results.append((bool(played) and played.group(2) == "5", f"{name}: curses in the stage {played.group(2) if played else None}; want the host's 5"))
        stages = [s[0] for s in STAGE_LINE.findall(text)]
        results.append((stages == ["1"], f"{name}: chapters played {stages}; want 1"))
    return results


def daily_clear(dx: int = 0, coop: bool = True) -> list[dict]:
    """In the stage: the rules that count, the boss hits the player (no God Mode), then it dies and the chest ends the stage."""
    wait = [{"do": "wait", "ms": 12000}] if coop else [  # Gergoth doesn't come to the door by himself, and 12 s next to him are deadly
        {"do": "wait", "ms": 3000}, {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_enemy", "dx": 0},
        {"do": "wait_for", "state": "hurt", "timeout_ms": 20000}]
    back = [] if coop else [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 1500}]  # the warp to the chest only works from there
    return [{"do": "curses", "label": "played"},
            {"do": "warp_boss", "chapter": 1}, *wait, {"do": "god"}, *back, *([{"do": "sync", "name": "kill"}] if coop else []), {"do": "kill_boss"},
            {"do": "wait", "ms": 4000}, {"do": "warp_boss_chest", "dx": dx, "dy": -24}, *([{"do": "sync", "name": "chest"}] if coop else []),
            {"do": "open_boss_chest", "dx": dx, "tries": 6},
            {"do": "wait_for", "state": "results", "timeout_ms": 60000}, {"do": "wait", "ms": 3000}]


def daily_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo on Hard, over a poor Hard record: the daily row, a clear, the row again (still picked, with the result), then
    the row as a player sees it who doesn't have the chapter, where A must do nothing, and an ordinary chapter after it."""
    pick = {"do": "press", "button": "A", "gap_ms": 3500}
    return BOOT + [
        pick, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000},  # Single Player
        {"do": "daily", "chapter": 1}, {"do": "records", "label": "before", "hard_score": 1, "hard_time": 500000},
        *OPEN_CHAPTERS, {"do": "press", "button": "RB", "gap_ms": 1200}, to_row(DAILY_ROW),
        {"do": "log", "text": "daily_row"}, {"do": "wait", "ms": 3000}, pick,
        {"do": "log", "text": "daily_prep"}, {"do": "wait", "ms": 3000},
        *START_FROM_CHAPTERS, *daily_clear(coop=False), {"do": "records", "label": "after"},
        {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 120000}, {"do": "wait", "ms": 4000},
        {"do": "log", "text": "daily_again"}, *OPEN_CHAPTERS, {"do": "wait_for", "state": "menu_row", "n": DAILY_ROW, "timeout_ms": 8000}, {"do": "wait", "ms": 2000},
        {"do": "press", "button": "B", "gap_ms": 3500}, {"do": "daily", "locked": True}, OPEN_CHAPTERS[-1],
        {"do": "wait_for", "state": "menu_row", "n": DAILY_ROW, "timeout_ms": 8000},
        {"do": "log", "text": "daily_locked"}, {"do": "wait", "ms": 3000}, pick,
        {"do": "wait_for", "state": "menu_row", "n": DAILY_ROW, "timeout_ms": 1000}, {"do": "log", "text": "daily_refused"},
        to_row(1), pick, {"do": "curses", "label": "after"}]


DAILY_DAY = re.compile(r"\[test\] daily: day (\d+) chapter (\d+) curses (\d+)")
DAILY_ROW_LINE = re.compile(r"\[test\] daily row: day (\d+) '([^']*)' step (\d) open (\w+) score (\S+) time (\S+)")
DAILY_DONE = re.compile(r"\[mod\] Daily challenge cleared: day (\d+) chapter (\d+) step (\d) (\S+) score (\d+) time (\S+?)(?:, a new best)?\s")
CURSES_NOW = re.compile(r"\[test\] curses (\w+): set=(\d+) active=(\d+) speed=[\d.]+ damage=[\d.]+ luck=(\d+)")


def daily_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        day, done = DAILY_DAY.search(text), DAILY_DONE.search(text + "\n")
        curses = {m[0]: m[1:] for m in CURSES_NOW.findall(text)}
        want = (day.group(3), day.group(3), "10") if day else None
        results.append((bool(day) and curses.get("played") == want,
                        f"{name}: (curses, active, LCK) in the stage {curses.get('played')}; want {want}: the day's, and God Mode off though the settings have it on"))
        hurt = re.search(r"Stage stats \(local\).* damage=(\d+)", text)
        results.append((bool(hurt) and int(hurt.group(1)) > 0, f"{name}: HP lost to the boss {hurt.group(1) if hurt else None}; want more than 0, without God Mode"))
        after = dict(p.split("=") for label, words in RECORDS.findall(text) if label == "after" for p in words.split())
        hard = record_row(after["hard"]) if after else None
        got = (done.group(5), done.group(6)) if done else None
        results.append((bool(done) and done.group(1, 3, 4) == (day.group(1), "1", "solo") and got == hard,
                        f"{name}: result kept {done.groups() if done else None}; want the score and time the game itself has for Hard, {hard}"))
        rows = DAILY_ROW_LINE.findall(text)
        first = [r for r in rows if r[2] == "1" and r[3] == "true"][:1]
        results.append((bool(first) and first[0][1] == "Daily: Ch. 1" and first[0][4:] == ("---------", "--:--.--"), f"{name}: the row before {first}"))
        again = text.partition("daily_again")[2]
        kept = [r for r in DAILY_ROW_LINE.findall(again) if r[2] == "1" and r[3] == "true"][:1]
        results.append((bool(kept) and kept[0][4:] == got, f"{name}: the row after it {kept}; want {got}"))
        shut = [r for r in DAILY_ROW_LINE.findall(again) if r[3] == "false"]
        results.append((bool(shut), f"{name}: the row without the chapter {shut[-1:]}"))
        refused = again.partition("daily_locked")[2].partition("daily_refused")[0]
        results.append(("picked:" not in refused and "daily_refused" in again, f"{name}: A does nothing on it"))
        results.append((curses.get("after", ("",))[0] == "0", f"{name}: curses after picking a chapter {curses.get('after')}; want none"))
        shown = [w for page, w in MODE_PREP.findall(text) if page == "40"]
        results.append((shown.count("Daily Challenge") >= 2 and shown[-1:] == ["a chapter"],
                        f"{name}: preparation shows {shown}; want the daily challenge before and after the stage, then a chapter"))
        results.append((not re.search(r"\[test\] FAIL", text), f"{name}: every menu step got where it should"))
    return results


def practice_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo: X on the practice row, other options and back again, then the stage. At the boss: hits, a hit that would kill it, gold
    that must not stay. Then back to the menu, where the save must be as before, and an ordinary chapter."""
    pick, down, ok = ({"do": "press", "button": b, "gap_ms": g} for b, g in (("A", 3500), ("Down", 800), ("A", 800)))
    fight = {"do": "fight_boss", "until": "dead", "timeout_ms": 12000}  # never: it can't be beaten
    return BOOT + [
        pick, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000},  # Single Player
        *OPEN_CHAPTERS, to_row(PRACTICE_ROW), {"do": "log", "text": "practice_row"}, {"do": "wait", "ms": 3000},
        {"do": "press", "button": "X", "gap_ms": 1500}, {"do": "press", "button": "Right", "gap_ms": 1000},
        {"do": "log", "text": "practice_options"}, {"do": "wait", "ms": 3000}, {"do": "press", "button": "Left", "gap_ms": 1000},
        down, down, ok, {"do": "press", "button": "B", "gap_ms": 1500}, {"do": "log", "text": "practice_closed"}, pick,
        {"do": "log", "text": "practice_prep"}, {"do": "wait", "ms": 3000}, {"do": "save_data", "label": "before", "mark": True},
        *START_FROM_CHAPTERS, {"do": "wait", "ms": 4000}, {"do": "track_enemy", "name": BOSS_CODE[1]},
        fight, {"do": "practice", "label": "hits"},
        {"do": "log", "text": "practice_readout"}, {"do": "wait", "ms": 1500},
        {"do": "boss_hp_set", "hp": 1.0}, {"do": "wait", "ms": 500}, fight,
        {"do": "practice", "label": "after_kill"}, {"do": "set_gold", "gold": 1234567}, {"do": "save_data", "label": "inside"}, {"do": "wait", "ms": 1000},
        {"do": "return_lobby"}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 120000}, {"do": "wait", "ms": 4000},
        {"do": "save_data", "label": "after"}, {"do": "practice", "label": "over"},
        *OPEN_CHAPTERS, {"do": "wait_for", "state": "menu_row", "n": PRACTICE_ROW, "timeout_ms": 8000}, to_row(1), pick,
        {"do": "log", "text": "practice_chapter"},
        # Picked again, but then a Boss Rush from F6 starts in the same chapter: that one is no practice
        {"do": "log", "text": "practice_then_rush"}, pick, to_row(PRACTICE_ROW), pick,
        {"do": "boss_rush", "start": 1, "end": 1, "tier": 0}, {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
        {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 4000},
        {"do": "practice", "label": "rush"}, {"do": "rush_state", "label": "rush"}]


PRACTICE_NOW = re.compile(r"\[test\] practice (\w+): active=(\w+) hits=(\d+) damage=(\d+)")
PRACTICE_PAGE = re.compile(r"\[test\] practice page: open=(\w+) row=(\d) chapter=(\d+) hp=(\w+) still=(\w+) safe=(\w+) mp=(\w+)")
LAST_CHAPTER = "+14076"  # where chapter select puts the hand next time; the game writes it when a stage is started
SAVE_DATA = re.compile(r"\[test\] save_data (\w+): different=(\d+)([ +\d]*)")


def practice_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, whole in logs.items():
        text, _, rush = whole.partition("practice_then_rush")
        began = [m[1] for m in PRACTICE_NOW.findall(rush)]
        results.append((began == ["false"] and "Practice no longer picked: the mod starts" in rush and "rush_state rush: active=true" in rush,
                        f"{name}: Practice picked, then a Boss Rush from F6: practice active {began}; want false, and the run is on"))
        pages = PRACTICE_PAGE.findall(text)
        chapters = [p[2] for p in pages]
        results.append((chapters[:3] == ["1", "2", "1"] and pages[-1:] == [("false", "2", "1", "true", "true", "true", "true")],
                        f"{name}: options page: chapters {chapters}, at the end {pages[-1:]}; want 1, 2, 1 and everything on, closed"))
        now = {m[0]: m[1:] for m in PRACTICE_NOW.findall(text)}
        hits, killed, over = (now.get(k, ("", "0", "0")) for k in ("hits", "after_kill", "over"))
        results.append((hits[0] == "true" and int(hits[2]) > 0, f"{name}: damage shown at the boss {hits}; the mod took the player there"))
        results.append((killed[0] == "true" and int(killed[2]) > int(hits[2]) and "Stage ended: boss clear" not in text,
                        f"{name}: damage after its HP was set to 1 {killed}; want more than before, it is still there"))
        saves = {m[0]: (int(m[1]), m[2].strip()) for m in SAVE_DATA.findall(text)}
        results.append((saves.get("inside", (0, ""))[0] > 0 and saves.get("after", (-1, "?"))[1] in ("", LAST_CHAPTER),
                        f"{name}: bytes of the save changed inside {saves.get('inside')}, back in the menu {saves.get('after')}; want some, then none but the last chapter"))
        results.append((over[0] == "false" and "Stage stats (local)" not in text, f"{name}: practice is over in the menu {over}, no line in the stage log"))
        shown = [w for page, w in MODE_PREP.findall(text) if page == "40"]
        results.append(("Practice" in shown and shown[-1:] == ["a chapter"], f"{name}: preparation shows {shown}; want Practice, then a chapter"))
        results.append((not re.search(r"\[test\] FAIL", whole), f"{name}: every menu step got where it should"))
    return results


def daily_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Host and guest have different days on their clocks: both must play the host's, and each keeps the result."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "daily", "chapter": 1}, {"do": "press", "button": "A", "gap_ms": 1000}, *OPEN_CHAPTERS, to_row(DAILY_ROW),
                  {"do": "press", "button": "A", "gap_ms": 4000}, {"do": "sync", "name": "picked"},
                  {"do": "wait", "ms": 8000}, {"do": "press", "button": "B", "gap_ms": 1000}, *HOST_READY_START]
    else:
        steps += [{"do": "daily", "chapter": 2}, {"do": "sync", "name": "picked", "timeout_ms": 120000}]
    return steps + [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                    {"do": "wait", "ms": 8000}, *daily_clear(-10 if role == "host" else 10), {"do": "sync", "name": "end", "timeout_ms": 60000}]


def daily_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    host = DAILY_DAY.search(logs.get("bot1", ""))
    for name, text in logs.items():
        curses = {m[0]: m[1:] for m in CURSES_NOW.findall(text)}
        want = (host.group(3), host.group(3), "10") if host else None
        results.append((bool(host) and curses.get("played") == want, f"{name}: (curses, active, LCK) {curses.get('played')}; want the host's day {want}"))
        done = DAILY_DONE.search(text + "\n")
        results.append((bool(done and host) and done.group(1, 2, 4) == (host.group(1), "1", "co-op"),
                        f"{name}: result kept {done.groups() if done else None}; want the host's day {host.group(1) if host else None}, co-op"))
        shown = [w for page, w in MODE_PREP.findall(text) if page in ("12", "13")]
        results.append(("Daily Challenge" in shown, f"{name}: lobby shows {sorted(set(shown))}"))
    return results


RIVAL_BOSS_HP = 1200  # Ch1's first boss form alone (party_scale_core.h): a rival must not count as a second player


# A katana: quick, and it hits from 6 to 59 px in front. The axe of the sandbox's Soma passes over whoever stands close and is not tall.
RIVAL_SWORD = [{"do": "set_equip", "char": 1, "slot": 0, "gid": 51 + 6}, {"do": "set_equip", "char": 1, "slot": 1, "gid": 0}]


def rival_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo Ch1 as Soma, a stage for each character of --rival, who steps in after a few seconds: the player hits it, stands still
    while it attacks, and beats it. Then, one per stage in turn: back to the lobby with it beaten, the boss chest with its extra item,
    the player's death beside one that is alive, and one that has to leave for the boss."""
    def swings(n: int) -> list[dict]:
        return [step for _ in range(n) for step in ({"do": "rival", "op": "warp", "dx": -36}, {"do": "press", "button": "X", "ms": 80, "gap_ms": 700})]

    heal = {"do": "hp", "delta": 9999}
    to_lobby = [{"do": "return_lobby"}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000}]
    beat = [{"do": "rival", "op": "hp", "to": 1}, {"do": "wait", "ms": 300}, *swings(6), {"do": "wait", "ms": 5000},
            {"do": "rival", "op": "state", "label": "beaten"}, {"do": "state"}]
    ends = [("beaten", [*beat, *to_lobby]),
            ("chest", [*beat, {"do": "god"}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}, {"do": "kill_boss"}, {"do": "wait", "ms": 4000},
                       {"do": "warp_boss_chest", "dx": 0, "dy": -24}, {"do": "open_boss_chest", "dx": 0, "tries": 6},
                       {"do": "wait_for", "state": "results", "timeout_ms": 60000}, {"do": "god", "on": False},
                       {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 90000}]),
            ("death", [{"do": "hp", "delta": -9999}, {"do": "wait", "ms": 1500},
                       {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 3000, "timeout_ms": 90000}]),
            ("boss", [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, {"do": "rival", "op": "state", "label": "at_boss"}, *to_lobby])]
    steps = BOOT + [{"do": "set_char", "char": 1}, *RIVAL_SWORD, {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 2500}]
    for n, char in enumerate(parse_chapters(args.rival, 12)):
        end, last = ends[n % len(ends)]
        fight = [{"do": "wait", "ms": 1000}, {"do": "rival", "op": "state", "label": "from"}, heal, {"do": "wait", "ms": 9000},
                 {"do": "rival", "op": "state", "label": "to"}, heal, {"do": "log", "text": "swings"}, *swings(4), heal]
        steps += [{"do": "log", "text": f"rival_char {char} {end}"}, {"do": "rival", "op": "arm", "char": char, "wait": 4},
                  {"do": "launch", "chapter": 1, "hard": False},
                  {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                  {"do": "wait", "ms": 2000}, {"do": "rival", "op": "state", "label": "waiting"}, {"do": "boss_bar", "label": "rival"},
                  {"do": "party_scale", "label": "rival"},
                  {"do": "press", "button": "Right", "ms": 2500, "gap_ms": 300},
                  {"do": "rival", "op": "wait_here", "timeout_ms": 20000, "label": "came"},
                  {"do": "rival", "op": "skip", "steps": len(fight), "label": "fight"}, *fight, *last,
                  {"do": "wait", "ms": 4000}, {"do": "log", "text": "rival_gone"}]
    return steps


RIVAL_HIT = re.compile(r"\[test\] rival hit: on (rival|player) damage (-?[\d.]+) as (-?[\d.]+)")
RIVAL_STATE = re.compile(r"\[test\] rival \w+ (\w+): char=(\d+) phase=(\d) hidden=(\w+) slot=(-?\d+) steps=(\d+) state=(\d+) "
                         r"pos=\((-?\d+),(-?\d+)\) own=\((-?\d+),(-?\d+)\) hp=(-?\d+)/(-?\d+) dealt=(-?\d+) beaten=(\w+)")
RIVAL_KEYS = ("char", "phase", "hidden", "slot", "steps", "state", "x", "y", "own_x", "own_y", "hp", "max_hp", "dealt", "beaten")


def rival_states(text: str) -> dict[str, dict]:
    return {m.group(1): {k: v if v in ("true", "false") else int(v) for k, v in zip(RIVAL_KEYS, m.groups()[1:])} for m in RIVAL_STATE.finditer(text)}


def rival_char_check(text: str, char: int, end: str) -> list[tuple[bool, str]]:
    seen = rival_states(text)
    waiting, came, a, b = (seen.get(k) for k in ("waiting", "came", "from", "to"))
    stood, _, swung = text.partition("[test] swings")
    presses = [int(m, 16) for m in re.findall(r"rival presses (0x[0-9a-f]+)", stood)]
    on_player = [float(m[2]) for m in RIVAL_HIT.findall(stood) if m[0] == "player"]
    on_rival = [float(m[2]) for m in RIVAL_HIT.findall(swung) if m[0] == "rival"]
    boss = BAR_FAFNI.search(text)
    players = re.search(r"\[test\] party_scale rival: mode=\d+ players=(\d+)", text)
    results = [
        (bool(waiting) and waiting["char"] == char and waiting["phase"] == 0 and waiting["hidden"] == "true" and waiting["slot"] == -1,
         f"waits unseen, off the player list: {waiting}"),
        (bool(boss) and int(boss.group(3)) == RIVAL_BOSS_HP and bool(players) and players.group(1) == "1",
         f"the stage is a solo one: boss HP {boss.group(3) if boss else None}, players {players.group(1) if players else None}"),
        (bool(came) and came["phase"] == 1 and abs(came["x"] - came["own_x"]) < 450, f"steps in near the player: {came}"),
        (bool(b) and abs(b["x"] - b["own_x"]) < 130, f"walks up to the player: {b and (b['x'], b['own_x'])}, before {a and (a['x'], a['own_x'])}"),
        (sum(1 for p in presses if p & 0x20) >= 3 and len(on_player) >= 2, f"its weapon and skills hit: pressed {[hex(p) for p in presses]}, the player lost {on_player}"),
        (bool(on_rival), f"the player's swings count: {on_rival}")]
    if end in ("beaten", "chest"):
        last = seen.get("beaten")
        results.append((bool(last) and last["beaten"] == "true" and last["phase"] == 3 and last["hidden"] == "true", f"can be beaten, then it is gone: {last}"))
        tail = text.partition("rival state beaten")[2]
        state = re.search(r"in_stage=(\w+).*?results=(\w+)", tail)
        results.append((bool(state) and state.groups() == ("true", "false"), f"the stage goes on after that: {state.groups() if state else None}"))
    if end == "chest":
        results.append((text.count("Rival: one more item from the boss chest") == 1, "the boss chest gives one item more, once"))
    if end == "boss":
        last = seen.get("at_boss")
        results.append((bool(last) and last["phase"] == 3 and last["hidden"] == "true" and last["beaten"] == "false", f"leaves for the boss: {last}"))
    results.append(("rival_gone" in text and "Rival: left with the stage" in text, f"the stage's end ({end}) takes it along, and the game runs on"))
    return results


def rival_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        parts = re.split(r"\[test\] rival_char (\d+) (\w+)", text)
        seen = {int(c): (end, part) for c, end, part in zip(parts[1::3], parts[2::3], parts[3::3])}
        for char in parse_chapters(args.rival, 12):
            end, part = seen.get(char, ("?", ""))
            results += [(ok, f"{name}: character {char}: {line}") for ok, line in rival_char_check(part, char, end)]
    return results


RIVAL_CAST = 0xFFF
GUEST_WITHOUT = sum(1 << (c - 1) for c in (5, 8, 9, 10, 11))  # Julius is the only DLC character the guest of rival_coop counts as having


def rival_pick(seed: int, cast: int) -> int:
    """Pick in rival_core.h, for a room."""
    v = seed ^ 0x52495641
    for shift, times in ((16, 0x7FEB352D), (15, 0x846CA68B), (16, 1)):
        v = (v ^ v >> shift) * times & 0xFFFFFFFF
    there = [c for c in range(1, 13) if cast >> (c - 1) & 1]
    return there[v % len(there)]


def rival_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host puts Hunted on; the usual rules pick who comes. Both see the same one in the same place, both can hurt it and
    be hurt, the guest's hit ends it, and each gets the extra item from the boss chest. The guest counts as one without most DLC."""
    swing = [step for _ in range(5) for step in ({"do": "rival", "op": "warp", "dx": -36 if role == "host" else 36},
                                                 {"do": "press", "button": "X", "ms": 80, "gap_ms": 700})]
    steps = into_room(role, args.bots) + [{"do": "curses", "label": "lobby", "set": 8 if role == "host" else 0}, {"do": "wait", "ms": 4000},
                                          {"do": "rival", "op": "arm", "char": -1, "wait": 6}, {"do": "sync", "name": "set", "timeout_ms": 120000}]
    steps[len(BOOT):len(BOOT)] = [{"do": "set_char", "char": 1}, *RIVAL_SWORD]  # read when the room opens
    if role != "host":
        steps.insert(len(BOOT), {"do": "rival", "op": "without", "cast": GUEST_WITHOUT})
    if role == "host":
        steps.append({"do": "launch", "chapter": 1, "hard": False})
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000}, {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "wait", "ms": 2000}, {"do": "curses", "label": "rival"}, {"do": "rival", "op": "state", "label": "waiting"},
              {"do": "party_scale", "label": "rival"},
              {"do": "press", "button": "Right", "ms": 2500, "gap_ms": 300},
              {"do": "rival", "op": "wait_here", "timeout_ms": 30000, "label": "came"}, {"do": "sync", "name": "came", "timeout_ms": 60000}]
    for k in range(4):
        steps += [{"do": "sync", "name": f"look{k}", "timeout_ms": 60000}, {"do": "rival", "op": "state", "label": f"look{k}"},
                  {"do": "hp", "delta": 9999}, {"do": "wait", "ms": 3000}]
    for who in ("host", "guest"):
        steps += [{"do": "sync", "name": f"{who}_swings", "timeout_ms": 60000}, {"do": "log", "text": f"{who}_swings"},
                  *(swing if (role == "host") == (who == "host") else []), {"do": "hp", "delta": 9999},
                  {"do": "sync", "name": f"{who}_swung", "timeout_ms": 60000}, {"do": "wait", "ms": 1000}, {"do": "rival", "op": "state", "label": f"after_{who}"}]
    if role == "host":
        steps += [{"do": "rival", "op": "hp", "to": 1}, {"do": "wait", "ms": 1000}]
    steps += [{"do": "sync", "name": "low", "timeout_ms": 60000}, *(swing if role != "host" else []),
              {"do": "sync", "name": "beaten", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}, {"do": "rival", "op": "state", "label": "beaten"},
              {"do": "god"}, {"do": "sync", "name": "boss", "timeout_ms": 60000}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "kill", "timeout_ms": 60000}, {"do": "kill_boss"}, {"do": "wait", "ms": 5000},
              {"do": "warp_boss_chest", "dx": 0 if role == "host" else 24, "dy": -24}, {"do": "sync", "name": "chest", "timeout_ms": 60000},
              {"do": "open_boss_chest", "dx": 0 if role == "host" else 24, "tries": 6},
              {"do": "wait_for", "state": "results", "timeout_ms": 60000}, {"do": "wait", "ms": 6000}, {"do": "log", "text": "rival_gone"}]
    return steps


def rival_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    seen = {name: rival_states(text) for name, text in logs.items()}
    shared = re.findall(r"Rival: characters everybody here has: (\w+) \((\d+) guests\)", logs.get("bot1", ""))
    guest = RIVAL_CAST & ~GUEST_WITHOUT
    results.append((shared[-1:] == [(f"{guest:03X}", str(args.bots - 1))], f"the host's list is what the guest has too: {shared}; want {guest:03X} at the end"))
    came = re.search(r"Rival: \w+ waits in this stage \(seed (\w+)", logs.get("bot1", ""))
    seed = int(came.group(1), 16) if came else 0
    alone = rival_pick(seed, RIVAL_CAST), rival_pick(seed, guest)
    who = {name: s.get("waiting", {}).get("char") for name, s in seen.items()}
    results.append((bool(came) and set(who.values()) == {alone[1]}, f"one the guest has: {who}, want {alone[1]}. Each from its own game would have been {alone}"
                    + (": the same by chance, this seed doesn't tell" if alone[0] == alone[1] else "")))
    for label in ("waiting", "came"):
        who = {name: s.get(label, {}).get("char") for name, s in seen.items()}
        results.append((len(set(who.values())) == 1 and None not in who.values(), f"{label}: the same character for everybody: {who}"))
    looks = []
    for k in range(4):
        at = [s.get(f"look{k}") for s in seen.values()]
        if all(at):
            looks.append(max(abs(a["x"] - at[0]["x"]) for a in at))
    results.append((len(looks) == 4 and sorted(looks)[2] < 90, f"in the same place for everybody: {looks} apart"))
    for label in ("after_host", "after_guest"):
        hp = {name: s.get(label, {}).get("hp") for name, s in seen.items()}
        results.append((None not in hp.values() and max(hp.values()) - min(hp.values()) <= 1, f"{label}: the same HP for everybody: {hp}"))
    for name, text in logs.items():
        s = seen[name]
        players = re.search(r"\[test\] party_scale rival: mode=\d+ players=(\d+)", text)
        results.append((bool(players) and int(players.group(1)) == args.bots, f"{name}: players counted: {players.group(1) if players else None}"))
        results.append((any(m[0] == "rival" for m in RIVAL_HIT.findall(text)), f"{name}: its own swings count"))
        last = s.get("beaten")
        results.append((bool(last) and last["beaten"] == "true" and last["phase"] == 3, f"{name}: beaten: {last}"))
        results.append((text.count("Rival: one more item from the boss chest") == 1, f"{name}: one more item, once"))
        results.append(("rival_gone" in text and "Rival: left with the stage" in text, f"{name}: the stage's end takes it along"))
    hits = {name: sum(1 for m in RIVAL_HIT.findall(text) if m[0] == "player") for name, text in logs.items()}
    results.append((sum(hits.values()) >= 2, f"it hurts players: {hits}"))
    steps = [seen[next(iter(seen))].get(k, {}).get("hp", 0) for k in ("look3", "after_host", "after_guest")]
    results.append((steps[0] > steps[1] > steps[2], f"the host's swings and the guest's both cost it HP: {steps}"))
    return results


CRUSH_TIER = {"normal": 0, "hard": 1, "hardplus": 2, "legend": 3}


def dual_crush_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Dual crushes keep up with the difficulty: the party goes to --chapter's boss on --difficulty (or
    into an Endless run on that chapter at --crush-wave, started on --endless-tier), both bots stand
    next to it, the guest presses RT (standby; the prompt needs about a second beside a partner) and the host joins a second later. Test builds log every
    crush hit (crush_scale.cpp)."""
    ch, tier = args.chapter, CRUSH_TIER[args.difficulty]
    steps = into_room(role, args.bots)
    if role == "host":
        if args.crush_wave:
            steps += [{"do": "wait", "ms": 2000},
                      {"do": "boss_rush", "start": ch, "end": ch, "tier": args.endless_tier,
                       "endless": True, "wave": args.crush_wave}]
        else:
            if tier >= 1:
                steps += [{"do": "tier", "tier": tier - 1}, {"do": "wait", "ms": 4000}]
            steps += [{"do": "launch", "chapter": ch, "hard": tier >= 1}]
    steps += [{"do": "wait_for", "state": "chapter", "n": ch, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[ch]},
              {"do": "wait", "ms": 4000},
              {"do": "rush_state", "label": "in"},
              {"do": "sync", "name": "in", "timeout_ms": 120000},
              {"do": "warp_boss", "chapter": ch},
              {"do": "wait", "ms": 3000},
              {"do": "fight_boss", "timeout_ms": args.fight_ms},
              {"do": "boss_bar", "label": "before"}]
    for k in range(4):
        steps += [{"do": "sync", "name": f"crush{k}", "timeout_ms": 120000},
                  {"do": "warp_enemy", "dx": -60 if role == "host" else -48, "dy": -8},
                  {"do": "wait", "ms": 2500},
                  {"do": "wait", "ms": 1000 if role == "host" else 0},
                  {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
                  {"do": "wait", "ms": 5000 if role == "host" else 6000},
                  {"do": "boss_bar", "label": f"crush{k}"}]
    steps += [{"do": "sync", "name": "end", "timeout_ms": 120000}, {"do": "state"}]
    return steps


CRUSH_HIT = re.compile(r"\[test\] crush hit (\S+): ch (\d+) tier (\d+) wave (\d+) start (\d+) power ([\d.]+) "
                       r"def ([\d.]+) -> ([\d.]+), damage ([\d.]+) x([\d.]+) = ([\d.]+)")
CRUSH_POWER = re.compile(r"\[test\] crush power ([\d.]+) -> ([\d.]+)")


def dual_crush_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        hits = [m.groups() for m in CRUSH_HIT.finditer(text)]
        if not hits:
            results.append((False, f"{name}: no scaled crush hit logged"))
            continue
        for h in dict.fromkeys(h[1:] for h in hits):
            results.append((True, f"{name}: info: Ch{h[0]} tier {h[1]} wave {h[2]} start {h[3]}: power {h[4]}, "
                                  f"DEF {h[5]} -> {h[6]}, damage {h[7]} x{h[8]} = {h[9]}"))
        for m in list(CRUSH_POWER.finditer(text))[:2]:
            results.append((True, f"{name}: info: crush power {m.group(1)} -> {m.group(2)}"))
        if args.crush_wave:
            want = 1.1 ** (args.crush_wave - 1) * (1, 1, 2, 4)[args.endless_tier]
        else:
            want = {"hardplus": 2.0, "legend": 4.0}[args.difficulty]
        got = sorted({float(h[9]) for h in hits})
        results.append((any(abs(g - want) < 0.005 * want for g in got), f"{name}: crush hits x{got}; want x{want:.3f} on the boss"))
    return results


def sorin_crush_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Sorin's own dual crush: --sorin host (with Alucard), all (two Sorins). The first two bots stand next to the
    boss and press RT three times; a third one (--bots 3) stays away and only watches."""
    ch, tier = args.chapter, CRUSH_TIER[args.difficulty]
    steps = into_room(role, args.bots or 2)
    pick = args.sorin == "all" or (role == "host" and args.sorin == "host")
    steps[len(BOOT):len(BOOT)] = [{"do": "roster", "select": 12 if pick else args.partner}, {"do": "wait", "ms": 1500}]
    if role == "host":
        if tier >= 1:
            steps += [{"do": "tier", "tier": tier - 1}, {"do": "wait", "ms": 4000}]
        steps += [{"do": "launch", "chapter": ch, "hard": tier >= 1}]
    steps += [{"do": "wait_for", "state": "chapter", "n": ch, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[ch]},
              {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "in", "timeout_ms": 120000},
              {"do": "warp_boss", "chapter": ch},
              {"do": "wait", "ms": 3000},
              {"do": "fight_boss", "timeout_ms": args.fight_ms},
              {"do": "boss_bar", "label": "before"},
              {"do": "press", "button": "RS", "gap_ms": 1500}]  # camera zoom, for screenshots
    # A hit stops the wind-up: without God Mode they stand out of the boss's reach and try more often.
    hurt = args.scenario == "sorin_crush_hurt"
    back = 140 if hurt else 0
    for k in range(6 if hurt else 3):
        steps += [{"do": "sync", "name": f"crush{k}", "timeout_ms": 120000}]
        late = (role == "host") != (args.partner == 13 and k % 2 == 1)  # who presses second; with Rafe in turn
        if i < 2:
            steps += [{"do": "warp_enemy", "dx": (-60 if role == "host" else -48) - back, "dy": -8},
                      {"do": "wait", "ms": 3500 if late else 2500},
                      {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
                      {"do": "wait", "ms": 16000 if role == "host" else 17000}]  # the crush is over, also in slow copies
        else:
            steps += [{"do": "wait", "ms": 19700}]
        steps += [{"do": "boss_bar", "label": f"crush{k}"}]
    # Then his voice: the taunt and the awakened form, or the boss hits him until he dies.
    steps += [{"do": "sync", "name": "voice", "timeout_ms": 120000}]
    if role == "host" and pick and hurt:
        for _ in range(8):
            steps += [{"do": "warp_enemy", "dx": -20, "dy": -8}, {"do": "wait", "ms": 4000}]
        steps += [{"do": "hp", "delta": -9999, "until": "dead"}, {"do": "wait", "ms": 4000}]
    elif role == "host" and pick:
        steps += [{"do": "warp_enemy", "dx": -300, "dy": -8}, {"do": "wait", "ms": 3000},
                  {"do": "stick", "x": 0, "y": 1}, {"do": "wait", "ms": 5000}, {"do": "stick", "x": 0, "y": 0},
                  {"do": "wait", "ms": 1500}, {"do": "sorin", "focus": 5, "label": "awake"},
                  {"do": "press", "button": "B", "ms": 200, "gap_ms": 5000},
                  END_FORM, {"do": "wait", "ms": 2500}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 120000}, {"do": "state"}]


# Ends Sorin's awakened form: B twice within ultimate::kTune.tap_gap (one press keeps it).
END_FORM = {"do": "press", "button": "B", "ms": 120, "count": 2, "gap_ms": 120}
SORIN_CRUSH = re.compile(r"\[test\] sorin crush \S+: characters (\d+) \+ (\d+), power ([\d.]+), .*?cut ([\d.]+), "
                         r"break ([\d.]+), local in it (true|false)")
SORIN_CRUSH_END = re.compile(r"\[test\] sorin crush \S+ over: boxes ([\d ]+), HP ([\d.]+) -> ([\d.]+), picture (\w+)")


def sorin_crush_solo_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One player: the screen shatter at each setting, in Ch1's first room (no partner, so no hits)."""
    steps = list(BOOT) + [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500},
                          {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                          {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
                          {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                          {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}]
    for look in (0, 0, 1, 2, 0):
        steps += [{"do": "sorin_crush", "look": look}, {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


SORIN_SHOW = re.compile(r"\[test\] sorin_crush (during|after): effect (\d) picture (\w+) camera shake ([\d.]+) px "
                        r"enemies x([\d.]+) shield (\w+)")


def sorin_crush_solo_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in logs.items():
        seen = SORIN_SHOW.findall(text)
        out.append((len(seen) == 10, f"{name}: {len(seen)} of 10 looks at the effect"))
        for when, look, picture, shake, clock, shield in seen:
            if when == "after":
                out.append((clock == "1.00" and shield == "off", f"{name}: effect {look}: enemies and damage back to normal"))
                continue
            out.append(((picture == "still") == (look == "0"), f"{name}: effect {look}: picture {picture}"))
            out.append(((float(shake) > 2.0) == (look != "2"), f"{name}: effect {look}: camera moved {shake} px"))
            out.append((clock == "0.02" and shield == "on", f"{name}: effect {look}: enemies x{clock}, shield {shield}"))
    return out


def sorin_crush_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for n, (name, text) in enumerate(logs.items()):
        began = SORIN_CRUSH.findall(text)
        ends = SORIN_CRUSH_END.findall(text)
        out.append((bool(began), f"{name}: {len(began)} crushes with Sorin seen {began[:1]}"))
        out.append((bool(ends) and all("0" not in e[0].split() for e in ends),
                    f"{name}: every cut and the break had a hit box {[e[0] for e in ends]}"))
        if n < 2:
            out.append((any(b[5] == "true" for b in began), f"{name}: is one of the pair"))
            out.append((bool(ends) and all(float(e[2]) >= float(e[1]) for e in ends),
                        f"{name}: lost no HP during it {[e[1:3] for e in ends]}"))
        else:
            out.append((all(b[5] == "false" for b in began), f"{name}: only watches"))
        out.append((any(e[3] == "still" for e in ends), f"{name}: the game's own picture broke"))
        # Nobody shouts the name of the crush Sorin's is built on; he shouts at the last cut.
        names = re.findall(r"\[test\] game sound (VXJ?_[A-Z]{3}\d?_WAZA\d+)", text)
        cries = re.findall(r"\[test\] crush name (\S+ -> \S+)", text)
        if args.sorin == "host":
            out.append((not names and len(cries) == len(began), f"{name}: the partner cries instead of naming a crush {cries} {names}"))
        shouts = len(re.findall(r"\[test\] sorin voice CRUSH for", text))
        out.append((shouts == len(ends) * (2 if args.sorin == "all" else 1), f"{name}: Sorin's shout heard {shouts} times"))
        for m in re.findall(r"\[test\] sorin crush breaks: .*", text):
            out.append(("enemies x0.02 shield on" in m, f"{name}: {m[7:]}"))
        for m in re.findall(r"\[test\] boss_bar.*", text):
            out.append((True, f"{name}: info: {m}"))
    hp = {}  # label -> boss HP on each bot, read seconds after the crush
    for text in logs.values():
        for label, left, most in re.findall(r"\[test\] boss_bar (\w+): .*? hp=(\d+) max=(\d+)", text):
            hp.setdefault(label, []).append((int(left), int(most)))
    for label, seen in hp.items():
        left = [h for h, _ in seen]
        out.append((len(seen) == len(logs) and max(left) - min(left) <= 0.02 * max(1, *(m for _, m in seen)),
                    f"boss HP the same on every bot after {label}: {left}"))
    # Slow copies sometimes miss the first press, so any of the three counts.
    after = [h for label, seen in hp.items() if label != "before" for h, _ in seen]
    out.append((bool(after) and min(after) < max(h for h, _ in hp.get("before", [(0, 0)])), "the crush hurt the boss"))
    counts = [len(SORIN_CRUSH.findall(text)) for text in logs.values()]
    out.append((len(set(counts)) == 1, f"every bot saw the same number of crushes: {counts}"))
    for name, text in logs.items():
        last, crushed = None, False
        for m in re.finditer(r"\[test\] (?:sorin crush \S+: characters|boss_bar (\w+): .*? hp=(\d+) max=(\d+))", text):
            if not m[1]:
                crushed = True
                continue
            left, most = int(m[2]), int(m[3])
            # The Ch1 boss stops at exactly half its HP while it falls to the next floor.
            if crushed and last is not None and last * 2 != most:
                out.append((left < last, f"{name}: the boss lost HP by {m[1]}: {last} -> {left}"))
            last, crushed = left, False
    return out


def warp_spots_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """For each chapter in --chapters, the host starts it, then boss-warps the party inside the
    arena and to the spot outside the door (the F3 / Boss Rush warp; guests get it as the host's
    warp packet). Every bot logs where it settled 4 s after each warp. --warp-after-ms sets how
    soon after the player appears the first warp goes (Boss Rush warps 1.5 s after stage start)."""
    steps = into_room(role, args.bots)
    for k, ch in enumerate(parse_warp_chapters(args.chapters)):
        if role == "host":
            steps += [{"do": "wait", "ms": 2000},
                      {"do": "launch", "chapter": ch, "hard": False}]
        steps += [{"do": "wait_for", "state": "chapter", "n": ch, "timeout_ms": 180000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                  {"do": "wait", "ms": args.warp_after_ms},
                  {"do": "sync", "name": f"ch{ch}_in"}]
        for side in ("inside", "outside"):
            steps.append({"do": "mark", "name": f"warp_ch{ch}_{side}"})
            if role == "host":
                steps.append({"do": "warp_boss", "chapter": ch, "outside_door": side == "outside",
                              "sink_px": args.sink_px})
            # Ch2 pulls the door lever first and warps ~2 s later.
            steps += [{"do": "wait", "ms": 7000 if ch == 2 else 4000},
                      {"do": "state"},
                      {"do": "sync", "name": f"ch{ch}_{side}_done"}]
        if role == "host":
            steps.append({"do": "return_lobby"})
        steps += [{"do": "wait_for", "state": "host_lobby" if role == "host" else "guest_lobby",
                   "timeout_ms": 120000},
                  {"do": "wait", "ms": 4000},
                  {"do": "sync", "name": f"ch{ch}_lobby", "timeout_ms": 120000}]
    steps += [{"do": "state"}, {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def parse_warp_chapters(spec: str) -> list[int]:
    out = []
    for part in spec.split(","):
        part = part.strip()
        if "-" in part:
            a, b = part.split("-", 1)
            out += list(range(int(a), int(b) + 1))
        elif part:
            out.append(int(part))
    # Each chapter once, in the order given: marks and barriers are named per chapter.
    chapters = list(dict.fromkeys(c for c in out if 1 <= c <= 11))
    if not chapters:
        raise SystemExit(f"[ERROR] --chapters {spec!r} selects no chapter in 1-11")
    return chapters


def boss_warp_table() -> dict[int, tuple[tuple[int, int], tuple[int, int]]]:
    """kBossWarps from mod_extras.cpp: chapter -> ((x, y) inside, (alt_x, alt_y) outside)."""
    src = Path(__file__).resolve().parent.parent / "recomp_build/pkg/src/src/mod_extras.cpp"
    text = src.read_text(encoding="utf-8")
    body = text[text.index("kBossWarps[12] = {"):]
    body = body[:body.index("};")]
    rows = re.findall(r'\{"[^"]*", (-?[\d.]+)f, (-?[\d.]+)f, (-?[\d.]+)f, (-?[\d.]+)f,', body)
    return {ch: ((int(float(r[0])), int(float(r[1]))), (int(float(r[2])), int(float(r[3]))))
            for ch, r in enumerate(rows) if ch >= 1}


WARP_CHECK = re.compile(r"\[extras\] Warp check (.+?): player at \((-?\d+), (-?\d+)\), "
                        r"target \((-?\d+), (-?\d+)\).*? - (OK|moved away|pushed sideways)")
SETTLED_POS = re.compile(r"\[test\] state: .* pos=\((-?\d+),(-?\d+)\)")


def settled_on_spot(px: int, py: int, tx: int, ty: int) -> bool:
    """A warp to (tx, ty) settled at (px, py): within 24 px of its x (not shoved sideways by the game)
    and on a floor at or below its y (not floating, not fallen far)."""
    return abs(px - tx) <= 24 and ty - 8 <= py <= ty + 160


def warp_spots_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Each warp must settle within 24 px of the spot's x (not shoved sideways by the game) and on
    a floor at or below the spot's y (not floating, not fallen far)."""
    results = []
    table = boss_warp_table()
    for name, text in logs.items():
        for ch in parse_warp_chapters(args.chapters):
            for side in ("inside", "outside"):
                start = text.find(f"[test] mark warp_ch{ch}_{side} ")
                if start < 0:
                    results.append((False, f"{name}: Ch{ch} {side}: never reached"))
                    continue
                seg = text[start:]
                end = seg.find("[test] sync ")
                seg = seg[:end] if end > 0 else seg
                checks = WARP_CHECK.findall(seg)
                pos = SETTLED_POS.findall(seg)
                if not checks or not pos:
                    results.append((False, f"{name}: Ch{ch} {side}: no warp ({len(checks)} warp checks, "
                                           f"{'a' if pos else 'no'} settled position)"))
                    continue
                label, _, _, tx, ty, _ = checks[-1]
                tx, ty = int(tx), int(ty)
                if name == "bot1":  # --sink-px lowers only the host's own warp target
                    ty -= args.sink_px
                want = table[ch][0 if side == "inside" else 1]
                if (tx, ty) != want:
                    results.append((False, f"{name}: Ch{ch} {side} ({label}): warped to ({tx},{ty}), "
                                           f"but the table's {side} spot is {want}"))
                    continue
                px, py = (int(v) for v in pos[-1])
                tries = len([c for c in checks if c[0] == label])
                ok = settled_on_spot(px, py, tx, ty)
                results.append((ok, f"{name}: Ch{ch} {side} ({label}): settled at ({px},{py}), spot ({tx},{ty}), "
                                    f"dx {px - tx:+d} dy {py - ty:+d}, {tries} warp check(s)"
                                    f"{'' if tries == 1 else ' (re-warped)'}"))
    return results


def mvp_card_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Both bots fight Ch1's boss together until it dies (a cheat drops every bot's copy to 500 HP
    after both have hit it), then log the damage meter. Checks every bot counted its own damage,
    received the other's totals, and that all bots show the same MVP."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[1]},
              {"do": "wait", "ms": 3000},
              {"do": "sync", "name": "start", "timeout_ms": 120000},
              {"do": "warp_boss", "chapter": 1},
              {"do": "wait", "ms": 4000},
              {"do": "fight_boss", "timeout_ms": 60000}]
    steps += boss_attack_round(3)
    steps += [{"do": "wait", "ms": 2500},
              {"do": "meter", "label": "mid"},
              {"do": "sync", "name": "mid", "timeout_ms": 120000}]
    # Every bot sets its own copy: each machine keeps its own boss HP, and a host-only cheat leaves
    # the guest fighting a full-HP copy (its damage would then dwarf the HP the host saw go).
    steps += [{"do": "boss_hp_set", "hp": 500}]
    steps += [{"do": "fight_boss", "until": "dead", "timeout_ms": 180000},
              {"do": "wait", "ms": 5000},
              {"do": "meter", "label": "end"},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 120000}]
    return steps


def meter_alone_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One player with nobody else, connected to the online server all along: Ch1's boss in single player."""
    return BOOT + [
        {"do": "wait_for", "state": "online", "timeout_ms": 30000},
        {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
        {"do": "wait", "ms": 2500},
        {"do": "launch", "chapter": 1, "hard": False},
        {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
        {"do": "wait_for", "state": "player", "timeout_ms": 60000},
        {"do": "track_enemy", "name": BOSS_CODE[1]},
        {"do": "wait", "ms": 3000},
        {"do": "warp_boss", "chapter": 1},
        {"do": "wait", "ms": 4000},
        {"do": "fight_boss", "timeout_ms": 60000},
    ] + boss_attack_round(2) + [
        {"do": "wait", "ms": 1500},
        {"do": "state"},
        {"do": "meter", "label": "end"}]


def meter_alone_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        stage = STAGE_LINE.findall(text)
        results.append((bool(stage) and stage[-1][2] == "solo", f"{name}: stage started {stage[-1:]}; want solo"))
        results.append(("in_stage=true" in text and re.search(r"in_stage=true .*online=true", text) is not None,
                        f"{name}: connected to the online server while in the stage"))
        end = re.search(r"\[test\] meter end: .*? rows=(.*?) boss_seen=(\d+)", text)
        mine = [r for r in METER_ROW.findall(end.group(1)) if r[1] == "*"] if end else []
        if not mine:
            results.append((False, f"{name}: no meter line"))
            continue
        dealt, hits, lost = int(mine[0][2]), int(mine[0][5]), int(end.group(2))
        results.append((hits >= 2 and lost > 0, f"{name}: {hits} hits, the boss lost {lost} HP; want at least 2 hits"))
        results.append((abs(dealt - lost) <= max(2, lost * 0.02),
                        f"{name}: the meter counted {dealt} of the {lost} HP the boss lost; want all of it"))
    return results


METER_LINE = re.compile(r"\[test\] meter (mid|end): chapter=\d+ boss_down=(true|false) local_player=\S+ rows=(.*)")
METER_ROW = re.compile(r"\[([^\]]*?)(\*?) boss=(\d+) total=(\d+) kills=(\d+) hits=(\d+)\]")


def mvp_card_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    own: dict[str, tuple[str, int]] = {}      # bot -> (player name, own boss damage at the end)
    views: dict[str, list[tuple[str, int]]] = {}
    for name, text in logs.items():
        lines = {m.group(1): m for m in METER_LINE.finditer(text)}
        mid, end = lines.get("mid"), lines.get("end")
        if not mid or not end:
            results.append((False, f"{name}: meter lines missing (mid={bool(mid)} end={bool(end)})"))
            continue
        mid_rows = METER_ROW.findall(mid.group(3))
        mine = [r for r in mid_rows if r[1] == "*"]
        results.append((bool(mine) and int(mine[0][2]) > 0,
                        f"{name}: own boss damage mid-fight {mine[0][2] if mine else '?'}; want > 0"))
        others = [r for r in mid_rows if r[1] != "*"]
        results.append((len(others) >= args.bots - 1 and all(int(r[2]) > 0 for r in others),
                        f"{name}: mid-fight rows from the party: {[(r[0], r[2]) for r in others]}; "
                        f"want {args.bots - 1} with boss damage > 0"))
        results.append((end.group(2) == "true", f"{name}: boss_down={end.group(2)} at the end; want true"))
        results.append(("[mod] MVP card:" in text, f"{name}: MVP card {'logged' if '[mod] MVP card:' in text else 'missing'}"))
        end_rows = METER_ROW.findall(end.group(3))
        views[name] = [(r[0], int(r[2])) for r in end_rows]
        me = [r for r in end_rows if r[1] == "*"]
        if me:
            own[name] = (me[0][0], int(me[0][2]))
    # Every bot's view of each player's boss damage matches that player's own count.
    truth = {pname: dmg for pname, dmg in own.values()}
    for name, rows in views.items():
        for pname, dmg in rows:
            if pname in truth:
                ok = abs(dmg - truth[pname]) <= max(2, truth[pname] * 0.01)
                results.append((ok, f"{name}: sees {pname} at {dmg} boss damage; {pname}'s own count {truth[pname]}"))
    mvps = {rows[0][0] for rows in views.values() if rows}
    results.append((len(mvps) == 1, f"MVP per bot: {sorted(mvps)}; want the same on every bot"))
    total = sum(truth.values())
    kills = {}
    for name, text in logs.items():
        m = [r for r in METER_ROW.findall(METER_LINE.findall(text)[-1][2]) if r[1] == "*"] if METER_LINE.findall(text) else []
        if m:
            kills[name] = int(m[0][4])
    results.append((sum(kills.values()) >= 1, f"kills per bot {kills}; want at least 1 in the party (the boss)"))
    results.append((0 < total <= 1680 * 1.02, f"party boss damage {total}; want 1..1714 (Ch1 Gergoth 1680 HP, cheat not counted)"))
    # No double counting: the party can't have dealt more than the boss HP any bot saw go
    # (the host's view leaves out the cheat; a guest's includes it as a synced drop).
    seen = {}
    for name, text in logs.items():
        m = re.findall(r"\[test\] meter end: .* boss_seen=(\d+)", text)
        if m:
            seen[name] = int(m[-1])
    if seen:
        low = min(seen.values())
        results.append((total <= low * 1.02 + 2,
                        f"party boss damage {total} vs boss HP seen going {seen}; want <= the smallest (no double count)"))
        results.append((total >= low * 0.7,
                        f"party boss damage {total} covers >= 70% of the smallest boss HP seen going ({low})"))
    return results


def sell_extras_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One bot opens Single Player (the Make preparations screen) and runs Sell Extras on a
    seeded inventory, then again with nothing left to sell, then once more seeded with gold
    10,000 G under the cap."""
    return BOOT + [
        {"do": "press", "button": "A", "gap_ms": 3500},                  # Single Player
        {"do": "wait_for", "state": "sell_menu", "timeout_ms": 10000},
        {"do": "sell_extras", "keep": 2, "seed": True},
        {"do": "wait", "ms": 1000},
        {"do": "sell_extras", "keep": 2, "seed": False},
        {"do": "wait", "ms": 1000},
        {"do": "sell_extras", "keep": 2, "seed": True, "gold": SELL_CAP - 10000},
        {"do": "state"}]


def sell_extras_lobby_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Every bot (host and guests) reaches the Multiplayer co-op lobby (the team's Make
    preparations screen) and runs the same three sales as sell_extras there. Guests sell after
    they pressed Ready."""
    sales = [
        {"do": "wait_for", "state": "sell_menu", "timeout_ms": 15000},
        {"do": "sell_extras", "keep": 2, "seed": True},
        {"do": "wait", "ms": 1000},
        {"do": "sell_extras", "keep": 2, "seed": False},
        {"do": "wait", "ms": 1000},
        {"do": "sell_extras", "keep": 2, "seed": True, "gold": SELL_CAP - 10000},
        {"do": "sync", "name": "sold", "timeout_ms": 120000},
        {"do": "state"}]
    return into_room(role, args.bots) + sales


SELL_CAP = 99_999_999


SELL_RESULT = re.compile(r"\[test\] sell result changed=(\d+) bad=(\d+) left_over=(\d+) "
                         r"gold (\d+) -> (\d+) expected (\d+) lost=(\d+) capped=(\w+)")


def sell_extras_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        seeds = re.findall(r"\[test\] sell seed gid (\d+) type (\d+) owned (\d+)", text)
        results.append((len(seeds) == 14, f"{name}: {len(seeds)} seeded items, want 14 (2 x weapon, "
                                          "armor, consumable, subweapon, soul, spell, martial art)"))
        runs = SELL_RESULT.findall(text)
        if len(runs) != 3:
            results.append((False, f"{name}: {len(runs)} sell result line(s), want 3"))
            continue
        labels = ["first sale", "second sale (nothing left)", "sale 10,000 G under the gold cap"]
        for k, (changed, bad, left, g0, g1, want, lost, capped) in enumerate(runs):
            ok = int(bad) == 0 and int(left) == 0 and g1 == want and int(lost) == 0
            if k == 0:
                ok = ok and int(changed) >= 3 and int(g1) > int(g0)
            elif k == 1:
                ok = ok and int(changed) == 0 and g1 == g0
            else:
                ok = ok and capped == "true" and int(g0) < int(g1) <= SELL_CAP
            results.append((ok, f"{name}: {labels[k]}: {changed} item(s) changed, {bad} bad, {left} "
                                f"left over keep, gold {g0} -> {g1} (expected {want}), {lost} G lost, "
                                f"capped={capped}"))
        where = re.findall(r"\[extras\] Sell Extras: sold \d+ item\(s\).*?, keep \d+, (prep screen)", text)
        results.append((len(where) == 3, f"{name}: {len(where)} sale(s) ran on the prep screen, want 3"))
        protected = {g for g, t, _ in seeds if t not in ("3", "4")}
        touched = [g for g in protected if re.search(rf"\[test\] sell changed gid {g} ", text)]
        results.append((not touched, f"{name}: protected seeded items changed: {touched or 'none'}"))
    return results


def results_card_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Two stages. First Ch1 Legend (the host picks the tier): every bot measures the dt the update
    loop gives enemies and everything else for 10 s (enemy speed), then the host returns the party
    to the lobby. Then Ch1 Normal with God Mode off (enemy clock again as the 1.00x control): every
    bot takes two 30 HP hits, the party warps to the boss, the guests die (Skeleton), the host
    kills the boss (a cheat drops each copy to 100 HP) so the MVP card opens with the party's run
    stats, everyone opens the boss chest (stage clear) and then waits for the final stats and the
    run_stats.tsv line."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "tier", "tier": 2},
                  {"do": "wait", "ms": 4000},
                  {"do": "launch", "chapter": 1, "hard": True}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "wait", "ms": 2000},
              {"do": "enemy_clock", "op": "start", "label": "legend"},
              {"do": "wait", "ms": 10000},
              {"do": "enemy_clock", "op": "stop", "label": "legend"},
              {"do": "sync", "name": "clock_legend", "timeout_ms": 120000}]
    if role == "host":
        steps.append({"do": "return_lobby"})
    steps += [{"do": "wait_for", "state": "host_lobby" if role == "host" else "guest_lobby",
               "timeout_ms": 120000},
              {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "lobby", "timeout_ms": 120000}]
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": 1, "hard": False}]
    dx = -10 if role == "host" else 10
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[1]},
              {"do": "enemy_clock", "op": "start", "label": "normal"},
              {"do": "wait", "ms": 3000},
              {"do": "hp", "delta": -30},
              {"do": "wait", "ms": 1500},
              {"do": "hp", "delta": -30},
              {"do": "wait", "ms": 1500},
              {"do": "enemy_clock", "op": "stop", "label": "normal"},
              {"do": "sync", "name": "to_boss", "timeout_ms": 120000},
              {"do": "warp_boss", "chapter": 1},
              {"do": "wait", "ms": 4000},
              {"do": "fight_boss", "timeout_ms": 60000}]
    if role != "host":
        # Retried until run_stats counts the death: a -9999 during the i-frames after a boss hit
        # is ignored by the game.
        steps += [{"do": "hp", "delta": -9999, "until": "dead"}, {"do": "wait", "ms": 3000}]
    # Gergoth can't be killed until he lands on the bottom floor after his floor-break fall (Frank,
    # 2026-12-21). He breaks the floor at his 50% HP lock; a cheat straight to 100 HP before that left
    # him untouchable for minutes. So: drop him to just above the lock, break it with real hits, keep
    # attacking until he is down on the bottom floor (Ch1: y ~1840-1940, the top floor is ~370),
    # then cheat him to 100 HP and finish him.
    steps += [{"do": "sync", "name": "fight", "timeout_ms": 120000},
              {"do": "boss_hp_set", "frac": 0.52},
              {"do": "fight_boss", "until": "below", "frac": 0.5, "timeout_ms": 120000},
              {"do": "fight_boss", "until": "landed", "min_y": 1700, "timeout_ms": 240000},
              {"do": "wait", "ms": 5000},  # let him finish landing
              {"do": "boss_bar", "label": "landed"},
              {"do": "boss_hp_set", "hp": 100},
              {"do": "fight_boss", "until": "dead", "timeout_ms": 420000},
              # Teammates' boss-down snapshots arrive within a second.
              {"do": "wait", "ms": 4000},
              {"do": "meter", "label": "end"},
              {"do": "state"},
              {"do": "sync", "name": "boss_down", "timeout_ms": 120000},
              {"do": "warp_boss_chest", "dx": dx, "dy": -24},
              {"do": "sync", "name": "chest"},
              # One RT press sometimes doesn't open the chest: re-warp and press again until the
              # results screen shows.
              {"do": "open_boss_chest", "dx": dx, "tries": 6},
              {"do": "wait_for", "state": "results", "timeout_ms": 30000, "required": False},
              # The line is written once every teammate's final stats are in, at the latest 12 s
              # after the stage ended.
              {"do": "wait", "ms": 15000},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


RS_LOCAL = re.compile(r"\[run_stats\] Stage stats \(local\): (.+?) \| (.+)")
RS_PARTY = re.compile(r"\[run_stats\] Party stats: (.+?) \| (\d+)/(\d+) players \| (.+)")
RS_PLAYER = re.compile(r"^(.+?): char=(.+?) deaths=(\d+) damage=(\d+) heals=(\d+) clear=(\S*) "
                       r"boss=(\S*)(?: dealt_boss=(\d+) dealt_total=(\d+) kills=(\d+))?$")
PARTY_ROW = re.compile(r"\[([^\]]*?)(\*?) deaths=(\d+) taken=(\d+) heals=(\d+)\]")
CLOCK = re.compile(r"\[test\] enemy_clock (legend|normal): enemies (\d+) ratio ([\d.]+) others (\d+) "
                   r"ratio ([\d.]+) speed ([\d.]+) \|(.*)")
CLOCK_WANT = {"legend": 1.30, "normal": 1.00}  # TierEnemySpeed in mod_tiers.cpp


def parse_rs_player(text: str) -> dict | None:
    m = RS_PLAYER.match(text.strip())
    if not m:
        return None
    return {"name": m.group(1), "char": m.group(2), "deaths": int(m.group(3)),
            "damage": int(m.group(4)), "heals": int(m.group(5)), "clear": m.group(6),
            "boss": m.group(7), "dealt_boss": int(m.group(8)) if m.group(8) else None}


def results_card_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    names = list(logs)
    local: dict[str, dict] = {}
    for name, text in logs.items():
        clocks = {m.group(1): m for m in CLOCK.finditer(text)}
        for label, want in CLOCK_WANT.items():
            m = clocks.get(label)
            if not m:
                results.append((False, f"{name}: no enemy_clock {label} line"))
                continue
            n, ratio, others, oratio = int(m.group(2)), float(m.group(3)), int(m.group(4)), float(m.group(5))
            ok = n > 0 and abs(ratio - want) < 0.005 and others > 0 and abs(oratio - 1.0) < 0.001
            results.append((ok, f"{name}: Ch1 {label}: {n} enemy object(s) at x{ratio:.3f} (want x{want:.2f}), "
                                f"{others} other object(s) at x{oratio:.3f} (want x1.000); per enemy:{m.group(7)}"))
    for k, (name, text) in enumerate(logs.items()):
        role = "host" if k == 0 else "guest"
        want_deaths = 1 if role == "guest" else 0
        # MVP card: opened at boss down, with every bot's run stats next to the damage.
        results.append(("[mod] MVP card:" in text, f"{name}: MVP card {'logged' if '[mod] MVP card:' in text else 'missing'}"))
        meter = re.search(r"\[test\] meter end: .* party=(.*)", text)
        rows = {r[0]: r for r in PARTY_ROW.findall(meter.group(1))} if meter else {}
        results.append((sorted(rows) == sorted(names),
                        f"{name}: MVP card party rows {sorted(rows)}; want all {args.bots} bots"))
        for who, r in rows.items():
            dead = 1 if who != names[0] else 0
            ok = int(r[2]) >= dead and int(r[3]) >= 60
            results.append((ok, f"{name}: MVP card row {who}: deaths {r[2]}, taken {r[3]}, heals {r[4]}; "
                                f"want deaths >= {dead}, taken >= 60"))
        # The last stage (the Legend clock stage before it ends as an abort).
        found = list(RS_LOCAL.finditer(text))
        m = found[-1] if found else None
        me = parse_rs_player(m.group(2)) if m else None
        if not me:
            results.append((False, f"{name}: no '[run_stats] Stage stats (local)' line"))
            continue
        local[me["name"]] = me
        stage = m.group(1)
        results.append((stage.endswith("clear") and "Normal" in stage,
                        f"{name}: local stage '{stage}'; want ... Normal clear"))
        results.append((me["name"] == name, f"{name}: reports itself as '{me['name']}'"))
        results.append((me["damage"] >= 60, f"{name}: damage taken {me['damage']}; want >= 60 "
                                            f"(two 30 HP hits{' + death' if role == 'guest' else ''})"))
        results.append((me["deaths"] >= want_deaths,
                        f"{name}: {me['deaths']} death(s); want >= {want_deaths}"))
        results.append((bool(me["clear"]) and float(me["clear"]) > 0,
                        f"{name}: clear time {me['clear'] or '-'} s"))
        results.append((me["boss"] not in ("", "-") and float(me["boss"]) > 0,
                        f"{name}: boss fight time {me['boss'] or '-'} s (first boss hit -> boss down)"))
    for k, (name, text) in enumerate(logs.items()):
        found = list(RS_PARTY.finditer(text))
        m = found[-1] if found else None
        if not m:
            results.append((False, f"{name}: no '[run_stats] Party stats' line"))
            continue
        got, expected = int(m.group(2)), int(m.group(3))
        party = [p for p in (parse_rs_player(e) for e in m.group(4).split(" ; ")) if p]
        seen = sorted(p["name"] for p in party)
        results.append((got == args.bots and expected == args.bots and seen == sorted(names),
                        f"{name}: party line {got}/{expected} players {seen}; want all {args.bots}"))
        for p in party:
            mine = local.get(p["name"])
            same = mine is not None and all(p[k2] == mine[k2] for k2 in
                                            ("char", "deaths", "damage", "heals", "clear", "boss"))
            results.append((same, f"{name}: row for {p['name']} "
                                  f"({p['char']}, deaths {p['deaths']}, damage {p['damage']}, heals "
                                  f"{p['heals']}, clear {p['clear']}, boss {p['boss']}) "
                                  f"{'matches' if same else 'DIFFERS from'} its own measurement"))
        host_row = next((p for p in party if p["name"] == names[0]), None)
        results.append((host_row is not None and (host_row["dealt_boss"] or 0) > 0,
                        f"{name}: host's boss damage in the log {host_row and host_row['dealt_boss']}; want > 0"))
        tsv = BOTS / name / "user_data" / "hrmod" / "run_stats.tsv"
        rows = (tsv.read_text(encoding="utf-8", errors="replace").splitlines()
                if tsv.exists() else [])
        ok = len(rows) >= 2 and rows[0].startswith("date\tmod_version\tchapter")
        if ok:
            head = rows[0].split("\t")
            cols = rows[-1].split("\t")
            col = {h: (cols[j] if j < len(cols) else "") for j, h in enumerate(head)}
            ok = (len(cols) == len(head) and col["chapter"] == "1" and col["difficulty"] == "Normal"
                  and col["mode"] == "co-op" and col["result"] == "clear" and col["players"] == str(args.bots)
                  and all(c in cols for c in names) and col["p1_boss_damage"] != "")
        results.append((ok, f"{name}: run_stats.tsv {len(rows)} line(s)"
                            + (f", last: {rows[-1][:160]!r}" if rows else "") + "; want header + "
                            f"a Ch1 Normal co-op clear line with {args.bots} players and damage dealt"))
    return results


# ---- Pity protection + map pings (v3.1) ----------------------------------------------

PITY_MODE = 2       # Strong: guaranteed at 25 dry rolls (pity_core.h)
PITY_CAP = 25


def pity_ping_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One Ch1 Hard run for both v3.1 features. Map pings: the host pings, then the guest; each
    bot logs the pings it shows. Pity: both bots set their dry streak to cap - 1 and open the boss
    chest together, so the first roll must give a 5-star item, by luck or by pity. Pity needs a
    chest with a 5-star item for both characters: use --chapter 7 --hard (Winged Boots, Royal Crown,
    Miser Ring for everyone). Ch1 always runs on Hard, where only the whip users have one (Spiked
    Mail); Normal has almost none."""
    steps = into_room(role, args.bots)
    chapter = args.chapter
    hard = True if chapter == 1 else args.hard
    if role == "host":
        steps += [{"do": "wait", "ms": 2000},
                  {"do": "launch", "chapter": chapter, "hard": hard}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "ping_host"}]
    if role == "host":
        steps.append({"do": "ping"})
    steps += [{"do": "wait", "ms": 2000}, {"do": "pings", "label": "after_host"},
              {"do": "sync", "name": "ping_guest"}]
    if role != "host":
        steps.append({"do": "ping"})
    steps += [{"do": "wait", "ms": 2000}, {"do": "pings", "label": "after_guest"},
              {"do": "pity_set", "dry": PITY_CAP - 1}]
    dx = -10 if role == "host" else 10
    steps += [{"do": "sync", "name": "boss_down"},
              {"do": "kill_boss"},
              {"do": "warp_boss_chest", "dx": dx, "dy": -24},
              {"do": "state"},
              {"do": "sync", "name": "chest1"},
              {"do": "mark", "name": "chest1_press"},
              {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
              {"do": "wait_for", "state": "results", "timeout_ms": 30000, "required": False},
              {"do": "wait", "ms": 3000},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


PITY_ROLL = re.compile(r"\[pity\] roll (\d+) \((.*?)\): (\d+) rare candidate\(s\), dry (\d+) -> (\d+), "
                       r"mode (\d+), chance ([\d.]+)(.*)")
PING_RX = re.compile(r"\[ping\] received from (.+?) \(")
PINGS_LOG = re.compile(r"\[test\] pings (\w+): (.*)")


def pity_ping_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    names = list(logs)
    for name, text in logs.items():
        others = [n for n in names if n != name]
        got = PING_RX.findall(text)
        results.append((len(got) >= len(others),
                        f"{name}: {len(got)} ping(s) received from {sorted(set(got))}; want one per teammate"))
        shown = dict(PINGS_LOG.findall(text))
        after = shown.get("after_guest", "")
        n_shown = len([p for p in after.split("; ") if p.strip()])
        results.append((n_shown >= len(names),
                        f"{name}: pings shown after both pinged: [{after}]; want {len(names)} (own + teammates)"))
        sent = re.findall(r"\[test\] ping sent=(\d)", text)
        results.append((all(v == "1" for v in sent) and len(sent) == 1,
                        f"{name}: ping sent flags {sent}; want ['1']"))
        rolls = list(PITY_ROLL.finditer(text))
        results.append((bool(rolls), f"{name}: {len(rolls)} pity roll line(s); want at least 1"))
        if rolls:
            m = rolls[0]
            rolled, cand, before, after_d, rest = m.group(1), int(m.group(3)), int(m.group(4)), \
                int(m.group(5)), m.group(8)
            converted = "converted to" in rest
            ok = cand > 0 and before == PITY_CAP - 1 and after_d == 0 and (converted or "(rare)" in rest)
            results.append((ok, f"{name}: first boss chest roll {rolled} ({m.group(2)}): {cand} rare "
                                f"candidate(s), dry {before} -> {after_d}{rest}; want dry {PITY_CAP - 1} -> 0 "
                                f"with a 5-star item"))
            if converted:
                want_gid = re.search(r"converted to (\d+)", rest).group(1)
                grants = items_after_presses(text)
                got_items = grants[0] if grants else []
                # Reached = the event for that gid raised the owned count (not just logged).
                hit = any(mm.group(1) == want_gid and int(mm.group(4)) > int(mm.group(3))
                          for mm in ITEM_ADD.finditer(text))
                results.append((hit, f"{name}: converted item gid {want_gid} reached the inventory "
                                     f"(owned count went up; chest items: {', '.join(got_items) or 'none'})"))
    return results


def palette_tables(role: str, args: argparse.Namespace) -> str:
    """Host: every character vanilla. Guests: the bots' character (Soma, char 1) in a loud custom
    green on whatever outfit colour they wear (--pal-slot N: pinned to Color N+1 instead), so the
    host's screen shows whether it applied."""
    if role == "host":
        return "[palette.c1]\ntheme_id = 0\ntarget_slot = -1\noverride_mask = 0\n"
    colours = [0, 0, 0, 2, 2, 2] + [4, 31, 6] * 14
    if getattr(args, "pal_hair", False):
        # "Separate hair from coat" (sheet fx 1 rides in entry 0's red byte): bright red hair on
        # entries 11 and 12, the green coat elsewhere.
        colours[0] = 1
        for e in (11, 12):
            colours[e * 3:e * 3 + 3] = [31, 2, 2]
    if getattr(args, "pal_skin", "") == "yuki":
        # The Yuki Terumi skin (mod_extras.cpp kSkinPresets): entry 0 carries the hair fx (1 =
        # skin_fx::kSomaGreenHair), so teammates retouch the Soma sheets they hold.
        colours = [1, 0, 0, 3, 3, 3, 31, 25, 8, 29, 19, 4, 23, 13, 2, 11, 10, 10, 8, 7, 8, 5, 5, 6,
                   3, 3, 4, 30, 27, 24, 9, 6, 3, 7, 16, 5, 14, 25, 9, 22, 17, 15, 6, 4, 2, 7, 7, 8]
    return ("[palette.c1]\ntheme_id = 12\n"
            f"target_slot = {getattr(args, 'pal_slot', -1)}\nhue_deg = 0\nsat_pct = 100\n"
            "bri_pct = 100\ntint_r = 255\ntint_g = 255\ntint_b = 255\ntint_pct = 0\n"
            "preserve_skin = false\noverride_mask = 65534\nlock_mask = 0\n"
            f"override_colors = {colours}\n")


def palette_sync_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Guests wear a custom green palette, the host none. Both sit in Ch1 for a while so the
    windows can be looked at (the host's guest player should be green)."""
    steps = into_room(role, args.bots)
    steps.insert(len(BOOT), {"do": "set_char", "char": 1})  # Soma, whoever the save played last
    if args.pal_same:
        steps.insert(len(BOOT) + 1, {"do": "outfit", "char": 1, "slot": 3})  # everyone asks for Color 4
    steps += [{"do": "wait", "ms": 8000}, {"do": "sync", "name": "lobby_palettes"}]
    if role == "host":
        steps += [{"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 6000},
              {"do": "mark", "name": "look_now"},
              {"do": "state"}]
    if getattr(args, "pal_scan", False):
        steps.append({"do": "palette_scan", "char": 1})
    steps += [{"do": "wait", "ms": 30000},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def palette_sync_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    names = list(logs)
    host = names[0]
    for name, text in logs.items():
        gone = "no longer holds" in text
        results.append((not gone, f"{name}: game kept its colour file copy "
                                  f"({'NO: rewrite refused' if gone else 'ok'})"))
    htext = logs[host]
    for guest in names[1:]:
        seen = re.search(rf"\[extras\] palette: {re.escape(guest)} plays Soma Cruz in Color (\d) "
                         rf"with palette (\S+)", htext)
        results.append((bool(seen), f"{host}: {guest}'s palette "
                                    f"{'arrived (Color ' + seen.group(1) + ', ' + seen.group(2) + ')' if seen else 'never arrived'}"))
        rest = htext[seen.end():] if seen else ""
        upd = re.search(r"\[extras\] palette: updated Soma Cruz colours in game \(custom outfit "
                        r"colours ([0-9A-F]{2}) / ([0-9A-F]{2})\)", rest)
        ok = bool(upd) and upd.group(1) != "00"
        results.append((ok, f"{host}: rewrote Soma's palettes in game after it arrived "
                            f"({'outfits ' + upd.group(1) if upd else 'no'})"))
        tex = re.search(r"\[extras\] palette: refreshed Soma Cruz's colour texture", rest)
        results.append((bool(tex), f"{host}: re-filled Soma's colour texture "
                                   f"({'yes' if tex else 'no'})"))
        if getattr(args, "pal_skin", "") == "yuki" or getattr(args, "pal_hair", False):
            # The host wears no skin: a retouch after the guest's palette came is the guest's hair.
            # The game read the sheets at boot, so the host rewrites the copies it holds.
            hair = re.search(r"\[extras\] skin: retouched (\d+) Soma Cruz sprite sheets in game "
                             r"\(fx 1\)", rest)
            what = "Yuki Terumi hair" if getattr(args, "pal_skin", "") == "yuki" else "red hair"
            results.append((bool(hair), f"{host}: retouched Soma's sheets for {guest}'s {what} "
                                        f"({hair.group(1) + ' sheets' if hair else 'NO'})"))
    if args.pal_same:
        # The game gives the second Soma another outfit: the green has to be on that one, on both screens.
        for name, text in logs.items():
            worn = {(w[2] == "true"): int(w[1]) for w in
                    re.findall(r"\[test\] worn slot \d+: character (\d+) outfit (\d) local (\w+)", text) if w[0] == "1"}
            masks = re.findall(r"updated Soma Cruz colours in game \(custom outfit colours ([0-9A-F]{2})", text)
            guest, other = worn.get(name != host), worn.get(name == host)
            ok = guest is not None and other is not None and guest != other and bool(masks) and int(masks[-1], 16) == 1 << guest
            results.append((ok, f"{name}: the green is on the guest's outfit only (guest drawn in {guest}, host in {other}, "
                                f"green on {masks[-1] if masks else 'none'} as a bit mask)"))
    for name, text in logs.items():
        made = "palette: Soma Cruz colour texture" in text
        results.append((made, f"{name}: found Soma's colour texture at boot ({'yes' if made else 'no'})"))
        gone = "colour texture" in text and "is gone" in text
        results.append((not gone, f"{name}: texture handle still valid ({'NO' if gone else 'ok'})"))
    return results


# ---- Teammate locator arrows + wishlist save (v3.2) ----------------------------------
WISH_ITEM = (4, 118)  # Tough Ring (catalog type, id)


def teammates_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Ch1 Normal, God Mode off. Both bots log where they are; the guest warps to the boss chest
    spot (far from the start), both log their teammate view (`teammates near` / `far`). Then the
    guest dies (Skeleton) and both log again (`down`). The host ticks one wishlist item, which
    saves mod_extras.toml from the game. Ends in the stage."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "near"},
              {"do": "wait", "ms": 1500},
              {"do": "state"},
              {"do": "teammates", "label": "near"},
              {"do": "sync", "name": "spread"}]
    if role != "host":
        bx, by = chapter_chests(1, False, "boss")[0]
        steps += [{"do": "warp", "x": bx, "y": by, "label": "boss chest spot"}]
    steps += [{"do": "wait", "ms": 4000},
              {"do": "sync", "name": "far"},
              {"do": "state"},
              {"do": "wait", "ms": 1500},
              {"do": "teammates", "label": "far"},
              {"do": "state"},
              {"do": "sync", "name": "die"}]
    if role != "host":
        # until="dead": a hit just before leaves i-frames and a single -9999 is ignored.
        steps += [{"do": "hp", "delta": -9999, "until": "dead"}]
    else:
        steps += [{"do": "wish", "type": WISH_ITEM[0], "id": WISH_ITEM[1], "on": True}]
    steps += [{"do": "wait", "ms": 5000},
              {"do": "teammates", "label": "down"},
              {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


AURA_IDS = [1, 2, 4, 5, 9, *range(14, 23), *range(24, 46)]
AURA_CAST_IDS = (1, 2, 17, 32, 33)


def aura_cast_steps(i: int, args: argparse.Namespace) -> list[dict]:
    """--aura-cast: bot i plays the i-th character of the list, away from the others, and wears a few auras while it stands,
    runs, holds X (Sorin: his quickdraw stance) and lets go. Sorin also awakens in two of them."""
    char = aura_cast(args)[i]
    steps = into_room("host" if i == 0 else "guest", len(aura_cast(args)))
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": char}, {"do": "wait", "ms": 1500}]
    if i == 0:
        steps += [{"do": "launch", "chapter": args.chapter, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000},
              {"do": "press", "button": "RS", "gap_ms": 1500}]      # camera zoom, for screenshots
    if i:
        steps += [{"do": "press", "button": "Right", "ms": 500 * i, "gap_ms": 500}]
    steps += [{"do": "sync", "name": "wear"}]
    for a in AURA_CAST_IDS:
        steps += [{"do": "aura", "id": a, "label": f"stand{a}"}, {"do": "wait", "ms": 1200},
                  {"do": "hold", "button": "Right"}, {"do": "wait", "ms": 250}, {"do": "aura", "label": f"run{a}"},
                  {"do": "wait", "ms": 350}, {"do": "release", "button": "Right"},
                  {"do": "press", "button": "Left", "ms": 600, "gap_ms": 700},
                  {"do": "hold", "button": "X"}, {"do": "wait", "ms": 700}, {"do": "aura", "label": f"hold{a}"},
                  {"do": "wait", "ms": 300}, {"do": "release", "button": "X"}, {"do": "aura", "label": f"let_go{a}"},
                  {"do": "wait", "ms": 1300}]
    if char == 12:
        steps += [{"do": "sorin", "focus": 5, "label": "ready"}, {"do": "aura", "id": 0, "label": "plain"},
                  {"do": "press", "button": "B", "ms": 250}, {"do": "wait", "ms": 2000},
                  {"do": "sorin", "label": "awake"}, {"do": "aura", "label": "awake0"}, {"do": "wait", "ms": 600}]
        for a in (1, 32):
            steps += [{"do": "aura", "id": a, "label": f"awake{a}"}, {"do": "wait", "ms": 1200},
                      {"do": "hold", "button": "Right"}, {"do": "wait", "ms": 250}, {"do": "aura", "label": f"awake_run{a}"},
                      {"do": "wait", "ms": 350}, {"do": "release", "button": "Right"},
                      {"do": "press", "button": "Left", "ms": 600, "gap_ms": 700}]
        steps += [{"do": "sorin", "label": "still_awake"}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 120000}]


def aura_cast(args: argparse.Namespace) -> list[int]:
    return [int(c) for c in args.aura_cast.split(",") if c.strip()]


def aura_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Ch1 Normal, side by side. The host wears all 36 auras one after the other, the guest a green Frost. Then the host
    hides teammates' auras, jumps, walks and attacks in its own, wears a rainbow, takes it off, and dies in one (Skeleton).
    Before that the guest goes far away, where the game's pointer shows a small picture of it, and comes back."""
    if args.aura_cast:
        return aura_cast_steps(i, args)
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "aura", "id": 2, "label": "lobby"}, {"do": "wait", "ms": 4000}, {"do": "aura", "label": "lobby"},
                  {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000},
              {"do": "press", "button": "RS", "gap_ms": 1500},      # camera zoom, for screenshots
              {"do": "sync", "name": "wear"}]
    if role != "host":
        steps += [{"do": "aura", "id": 17, "colour": "20E060", "label": "guest"},
                  {"do": "sync", "name": "looks", "timeout_ms": 240000},
                  {"do": "wait", "ms": 1500}, {"do": "aura", "label": "sees_host"},
                  {"do": "sync", "name": "off", "timeout_ms": 60000},
                  {"do": "wait", "ms": 1500}, {"do": "aura", "label": "host_off"},
                  {"do": "sync", "name": "again", "timeout_ms": 60000},
                  {"do": "warp", "x": AURA_AWAY[0], "y": AURA_AWAY[1], "label": "away"}, {"do": "wait", "ms": 2500},
                  {"do": "expect_pos", "x": AURA_AWAY[0], "y": AURA_AWAY[1], "tolerance": 64},
                  {"do": "sync", "name": "away", "timeout_ms": 60000}, {"do": "wait", "ms": 1500},
                  {"do": "aura", "label": "away"}, {"do": "sync", "name": "seen_away", "timeout_ms": 60000},
                  {"do": "warp", "x": AURA_LEDGE[0] + 40, "y": AURA_LEDGE[1], "label": "back"}, {"do": "wait", "ms": 2500},
                  {"do": "sync", "name": "back", "timeout_ms": 60000},
                  {"do": "sync", "name": "dead", "timeout_ms": 60000},
                  {"do": "aura", "label": "host_dead"}]
        return steps + [{"do": "sync", "name": "end", "timeout_ms": 60000}]
    steps += [{"do": "wait", "ms": 1500}]
    for a in AURA_IDS:
        steps += [{"do": "aura", "id": a, "label": f"look{a}"}, {"do": "wait", "ms": 2200}]
    steps += [{"do": "sync", "name": "looks", "timeout_ms": 240000}, {"do": "wait", "ms": 3000},
              {"do": "aura", "id": 32, "show_team": False, "label": "alone"},
              {"do": "press", "button": "Right", "ms": 700}, {"do": "press", "button": "A", "gap_ms": 200},
              {"do": "aura", "label": "jump"}, {"do": "wait", "ms": 1500},
              {"do": "press", "button": "X", "gap_ms": 60}, {"do": "aura", "label": "attack"}, {"do": "wait", "ms": 1500},
              {"do": "aura", "id": 1, "rainbow": True, "label": "rainbow"}, {"do": "wait", "ms": 2500},
              {"do": "aura", "id": 0, "label": "none"},
              {"do": "sync", "name": "off", "timeout_ms": 60000}, {"do": "wait", "ms": 3000},
              {"do": "aura", "id": 5, "label": "again"}, {"do": "sync", "name": "again", "timeout_ms": 60000},
              {"do": "sync", "name": "away", "timeout_ms": 60000},
              {"do": "warp", "x": AURA_LEDGE[0], "y": AURA_LEDGE[1], "label": "ledge"}, {"do": "wait", "ms": 2500},
              {"do": "expect_pos", "x": AURA_LEDGE[0], "y": AURA_LEDGE[1], "tolerance": 64},
              {"do": "aura", "label": "mate_away"}, {"do": "sync", "name": "seen_away", "timeout_ms": 60000},
              {"do": "sync", "name": "back", "timeout_ms": 60000}, {"do": "wait", "ms": 1000},
              {"do": "aura", "label": "mate_back"}, {"do": "wait", "ms": 1000},
              {"do": "hp", "delta": -9999, "until": "dead"}, {"do": "wait", "ms": 5000},
              {"do": "aura", "label": "dead"},
              {"do": "sync", "name": "dead", "timeout_ms": 60000},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def player_cards_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """While the team is put together and again in the lobby: both put a card on and look, then the guest takes the plain one again.
    Then into the stage: the cards stay while it loads, and are gone in it."""
    mine = 4 if role == "host" else 30
    room = into_room(role, args.bots)
    joined = next(k for k, step in enumerate(room) if step.get("name") == "all_joined") + 1
    room[joined:joined] = [{"do": "player_card", "id": mine}, {"do": "wait", "ms": 5000}, {"do": "player_card", "label": "team"},
                           {"do": "sync", "name": "team_seen", "timeout_ms": 60000}]
    return room + [
        {"do": "sync", "name": "room", "timeout_ms": 120000},
        {"do": "player_card", "id": mine}, {"do": "wait", "ms": 5000},
        {"do": "player_card", "label": "both"}, {"do": "wait", "ms": 3000},  # for a screenshot
        {"do": "sync", "name": "seen", "timeout_ms": 60000},
        *([{"do": "player_card", "id": 0}] if role != "host" else []), {"do": "wait", "ms": 4000},
        {"do": "player_card", "label": "one"},
        {"do": "sync", "name": "one_seen", "timeout_ms": 60000},
        *([{"do": "press", "button": "Down", "gap_ms": 600}, {"do": "press", "button": "A", "gap_ms": 1500}] if role == "host" else []),
        {"do": "sync", "name": "ready", "timeout_ms": 60000},
        *([{"do": "wait", "ms": 1000}] if role == "host" else []),
        {"do": "press", "button": "X", "gap_ms": 0}, {"do": "wait", "ms": 3500 if role == "host" else 4500},  # the second X = start now
        {"do": "state"}, {"do": "player_card", "label": "loading"},
        {"do": "wait_for", "state": "in_stage", "timeout_ms": 90000}, {"do": "wait", "ms": 1500},
        {"do": "player_card", "label": "stage"},
        {"do": "sync", "name": "end", "timeout_ms": 60000}]


PLAYER_CARD_LOG = re.compile(r"\[test\] player_card (\w+): (.*)")
PLAYER_CARD_RX = re.compile(r"place (\d) card (\d+)( own)?")


def player_cards_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out, places = [], []
    for k, (name, text) in enumerate(logs.items()):
        seen = {label: {("own" if own else "mate"): (int(card), int(place)) for place, card, own in PLAYER_CARD_RX.findall(body)}
                for label, body in PLAYER_CARD_LOG.findall(text)}
        team, both, one = seen.get("team", {}), seen.get("both", {}), seen.get("one", {})
        want = {"own": 4, "mate": 30} if k == 0 else {"own": 30, "mate": 4}
        out.append(({w: c for w, (c, _) in team.items()} == want, f"{name}: before Finalize Team {team}; want {want}"))
        out.append(({w: c for w, (c, _) in both.items()} == want, f"{name}: cards in the lobby {both}; want {want}"))
        left = {"own": 4} if k == 0 else {"mate": 4}
        out.append(({w: c for w, (c, _) in one.items()} == left, f"{name}: after the guest took the plain card {one}; want {left}"))
        loading = {w: c for w, (c, _) in seen.get("loading", {}).items()}
        out.append((loading == left and "main_menu=false lobby_kind=0 in_stage=false" in text,
                    f"{name}: while the stage loads {loading}; want {left}"))
        out.append(("player_card stage: nothing drawn" in text, f"{name}: no card in the stage"))
        places.append((both.get("own", (0, 0))[1], both.get("mate", (0, 0))[1]))
        out += [(True, f"{name}: {line}") for line in re.findall(r"\[cards\] player cards: (.*matched.*)", text)[-1:]]
    out.append((len(places) == 2 and 0 not in places[0] and places[0] == places[1][::-1], f"the same places on both screens: {places} (own, mate)"))
    return out


# The lobby's rows: Preparations / Ready / Start the Game (host) or Redo Preparations (guest). Preparations opens only while not ready, and
# has Change Characters / Select a Chapter (host) / Main Menu (equipment) / Shop.
def countdown_look(label: str, wait_ms: int = 1500) -> list[dict]:
    return [{"do": "wait", "ms": wait_ms}, {"do": "countdown", "label": label}, {"do": "sync", "name": f"looked_{label}", "timeout_ms": 90000}]


# round: (the guest finds the packet of itself when it was dying at its spawn, with the fix)
CLEAN_SPAWN_ROUNDS = {"first": (False, True), "unfixed": (True, False), "fixed": (True, True), "after_fail": (False, True)}


def clean_spawn_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Chapter 10 on Legend four times with the same party. Every stage but the last is failed for real (the guest dies until it is a
    skeleton, then the host dies) and the next one starts from the lobby as players do it. The guest then finds a copy of its own last
    packet from when it was dead where the game reads at the spawn, without the fix and with it; the last start is as it comes."""
    host = role == "host"
    lobby = "host_lobby" if host else "guest_lobby"
    sync = lambda name: {"do": "sync", "name": name, "timeout_ms": 180000}
    steps = into_room(role, args.bots)
    if host:
        steps += [{"do": "tier", "tier": 2}, {"do": "wait", "ms": 4000}]
    for k, (name, (plant, fixed)) in enumerate(CLEAN_SPAWN_ROUNDS.items()):
        steps.append({"do": "stale_spawn", "plant": plant and not host, "fixed": fixed})
        steps += [sync(f"go_{name}"), {"do": "mark", "name": f"spawn_{name}"}]
        if host:
            steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 10, "hard": True}]
        steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                  {"do": "wait", "ms": 12000}, {"do": "state"}, {"do": "mark", "name": f"over_{name}"}, sync(f"seen_{name}")]
        if k == len(CLEAN_SPAWN_ROUNDS) - 1:
            break
        steps += [{"do": "wait", "ms": 8000}] if host else []
        steps += [{"do": "hp", "delta": -9999, "until": "dead", "tries": 6}, {"do": "wait_for", "state": "in_stage", "not": True, "timeout_ms": 90000},
                  {"do": "press_until", "button": "A", "state": lobby, "n": 60, "every_ms": 1500, "timeout_ms": 120000},
                  {"do": "wait_for", "state": lobby, "timeout_ms": 120000}, {"do": "wait", "ms": 4000}]
    return steps + [sync("end")]


def clean_spawn_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in logs.items():
        for label in CLEAN_SPAWN_ROUNDS:
            part = re.search(rf"\[test\] mark spawn_{label}\b(.*?)\[test\] mark over_{label}\b", text, re.S)
            if not part:
                out.append((False, f"{name}: {label}: the stage was not reached"))
                continue
            dead = "[run_stats] Death 1 this stage" in part[1]
            want = label == "unfixed" and name != "bot1"
            found = re.search(r"(\[mod\] Spawn: .*|\[test\] spawn: no old .*)", part[1])
            out.append((dead == want, f"{name}: {label}: {'dead' if dead else 'alive'} 12 s after the start, want {'dead' if want else 'alive'}; "
                                      f"{found[1].strip() if found else 'no spawn line'}"))
            out.append((found is not None, f"{name}: {label}: the spawn hook ran"))
            if name != "bot1" and CLEAN_SPAWN_ROUNDS[label][0]:
                out.append(("planted the packet" in part[1], f"{name}: {label}: the packet of its own death was planted"))
    return out


def lobby_countdown_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """In one lobby: X while not ready is the game's; guest starts, host cancels; guest starts at once again and cancels itself; host starts
    with the guest in the shop until it is over. In the stage it ends; back in the lobby the guest starts with the host in the equipment menu
    until it is over; and in the third round the guest starts and the host presses "start now"."""
    host = role == "host"
    sync = lambda name: {"do": "sync", "name": name, "timeout_ms": 120000}
    press = lambda button, gap=600, **more: {"do": "press", "button": button, "gap_ms": gap, **more}
    by = lambda who, *steps: list(steps) if who == role else []
    stage = lambda n: [{"do": "wait_for", "state": "in_stage", "timeout_ms": 90000}, {"do": "state"}, *countdown_look(f"stage{n}", 3000)]
    lobby = lambda n: [sync(f"back{n}"), *by("host", {"do": "return_lobby"}),
                       {"do": "wait_for", "state": "host_lobby" if host else "guest_lobby", "timeout_ms": 90000}, {"do": "wait", "ms": 4000}, sync(f"lobby{n}")]
    steps = into_room(role, args.bots) + [sync("room")]
    steps += countdown_look("before")
    steps += by("host", press("Down"), press("A", 1500)) + [sync("ready")] + countdown_look("ready")
    steps += by("guest", press("X")) + countdown_look("first", 2000)
    steps += by("host", press("B")) + countdown_look("cancel1", 700)
    steps += by("guest", press("X", 1000), press("B")) + [sync("cancelled2")] + countdown_look("cancel2", 700)
    # The guest isn't ready now, and in the shop
    steps += by("guest", press("A", 1500), press("Up"), press("A", 1500), press("Down", count=3), press("A", 2500)) + [sync("shop")]
    steps += by("host", press("X")) + countdown_look("shop", 2500)
    steps += by("guest", press("B", 2000)) + [sync("shop_left")] + countdown_look("shop_back", 200)  # B only goes back there
    steps += by("guest", press("A", 1500)) + stage(1)
    # The host isn't ready now, and in the equipment menu
    steps += lobby(1) + by("guest", press("Down"), press("A", 1500)) + by("host", press("A", 1500), press("Down", count=2), press("A", 2500)) + [sync("gear")]
    steps += by("guest", press("X")) + countdown_look("gear", 2500) + [{"do": "wait", "ms": 4500}] + countdown_look("red", 100) + stage(2)
    steps += lobby(2) + by("guest", press("Down"), press("A", 1500)) + by("host", press("Down"), press("A", 1500)) + [sync("ready3")]
    steps += by("guest", press("X")) + countdown_look("third", 1500) + by("host", press("X")) + stage(3)
    return steps + [sync("end")]


COUNTDOWN_LOG = re.compile(r"\[test\] countdown (\w+): (\w+) second (\d+) by '([^']*)' prompt '([^']*)' page (\d+)")


def lobby_countdown_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out, seen = [], {}
    host, guest = list(logs)
    for name, text in logs.items():
        seen[name] = {label: (phase, int(second), who, prompt, int(page)) for label, phase, second, who, prompt, page in COUNTDOWN_LOG.findall(text)}
        out.append((len(re.findall(r"Stage started: Chapter", text)) == 3, f"{name}: {len(re.findall('Stage started: Chapter', text))} of 3 stages started"))
        out.append(("doesn't close by itself" not in text, f"{name}: every menu closed the game's own way"))
    # label: (phase, who, the host's X line, the guest's)
    start, now = "Start countdown", "Start now"
    want = {"before": ("none", "", "", start), "ready": ("none", "", start, start), "first": ("counting", guest, now, now), "cancel1": ("cancelled", host, start, start),
            "cancel2": ("cancelled", guest, start, start), "shop": ("counting", host, now, ""), "shop_back": ("counting", host, now, ""), "gear": ("counting", guest, "", now),
            "red": ("counting", guest, "", now), "third": ("counting", guest, now, now), "stage1": ("none", "", "", ""), "stage2": ("none", "", "", ""), "stage3": ("none", "", "", "")}
    for label, (phase, who, *prompts) in want.items():
        for name, prompt in zip(logs, prompts):
            got = seen[name].get(label, ("not seen", 0, "", "", 0))
            ok = (got[0], got[2], got[3]) == (phase, who, prompt) and (label != "red" or 1 <= got[1] <= 3)
            out.append((ok, f"{name}: {label}: {got}; want {phase} by '{who}', X = '{prompt}'"))
        both = [seen[name].get(label, ("", 99))[1] for name in logs]
        out.append((abs(both[0] - both[1]) <= 1, f"{label}: the same second on both: {both}"))
    out.append((seen[guest].get("shop", (0,) * 5)[4] == 59 and seen[host].get("gear", (0,) * 5)[4] == 17, "the guest was in the shop and the host in the equipment menu"))
    return out


ALL_SEALS = 0x7FF


def prestige_look(label: str, wait_ms: int = 1200, **more) -> list[dict]:
    return [{"do": "wait", "ms": wait_ms}, {"do": "prestige", "label": label, **more}]


def prestige_through(tag: str) -> list[dict]:
    """The page is open and all seals are there: A, then A for five seconds, Death, the new level, A."""
    return [*prestige_look(f"{tag}_seals", 2500), {"do": "prestige", "a": True}, {"do": "wait", "ms": 200}, {"do": "prestige", "a": False},
            *prestige_look(f"{tag}_confirm"), {"do": "prestige", "a": True}, *prestige_look(f"{tag}_short", 3000), {"do": "prestige", "a": False},
            *prestige_look(f"{tag}_let_go"), {"do": "prestige", "a": True}, *prestige_look(f"{tag}_hold", 3300), {"do": "wait", "ms": 2200},
            {"do": "prestige", "a": False},
            *prestige_look(f"{tag}_death1", 300), *prestige_look(f"{tag}_death2", 700), *prestige_look(f"{tag}_death3", 700), *prestige_look(f"{tag}_death4", 700),
            *prestige_look(f"{tag}_new", 3500), *prestige_look(f"{tag}_words", 3000), {"do": "prestige", "a": True}, {"do": "wait", "ms": 200},
            {"do": "prestige", "a": False}, *prestige_look(f"{tag}_after", 2500)]


def prestige_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """The bot's own copies only: Prestige as if it had never been there, and the save as it is now to compare with."""
    ud = must_be_bot_path(bot.user_data)
    (ud / "mod_prestige.toml").unlink(missing_ok=True)
    shutil.rmtree(must_be_bot_path(ud / "save-backups"), ignore_errors=True)
    shutil.copy2(bot_save(ud), must_be_bot_path(bot.dir / "savedata_before.dat"))


def bot_save(ud: Path) -> Path:
    return max(ud.glob("[0-9A-F]*/58410A7A/00000001/dchd_savedata/savedata.dat"), key=lambda p: p.stat().st_mtime)


PRESTIGE_CUT_GID = 1551  # the first skill


def prestige_cut_prepare(counts: bool) -> Callable[[Bot, argparse.Namespace], None]:
    """A reset the power went out in: the new save lies beside the old one, and the new level is written (counts) or not yet."""
    def prepare(bot: Bot, args: argparse.Namespace) -> None:
        prestige_prepare(bot, args)
        save = must_be_bot_path(bot_save(bot.user_data))
        new = bytearray(save.read_bytes())
        new[1000 + PRESTIGE_CUT_GID] ^= 0x10  # a skill's level, so the two can be told apart
        save.with_name("savedata.dat.prestige").write_bytes(new)
        (must_be_bot_path(bot.user_data) / "mod_prestige.toml").write_text(f"level = {3 if counts else 2}\nseals = {0 if counts else ALL_SEALS}\npending = {str(counts).lower()}\n", encoding="utf-8")
    return prepare


def prestige_cut_check(counts: bool) -> Callable[[dict[str, str], argparse.Namespace], list[tuple[bool, str]]]:
    def check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
        out = []
        for name, text in logs.items():
            ud = must_be_bot_path(BOTS / name / "user_data")
            at = 1000 + PRESTIGE_CUT_GID
            changed = bot_save(ud).read_bytes()[at] != (BOTS / name / "savedata_before.dat").read_bytes()[at]
            seen, toml = prestige_logs(text).get("fresh", {}), (ud / "mod_prestige.toml").read_text(encoding="utf-8")
            masks = re.findall(r"(\w+_mask) = (\d+)", (ud / "mod_progress.toml").read_text(encoding="utf-8"))
            out.append((changed == counts, f"{name}: the game has the {'new' if changed else 'old'} save"))
            out.append(((seen.get("level"), seen.get("seals")) == ((3, 0) if counts else (2, ALL_SEALS)), f"{name}: {seen}"))
            out.append(("pending = false" in toml, f"{name}: {toml.splitlines()}"))
            out.append((not list(ud.rglob("savedata.dat.prestige")), f"{name}: nothing half done is left"))
            out.append((bool(masks) and all((int(v) == 0) == counts for _, v in masks), f"{name}: chapters beaten {masks}"))
        return out
    return check


def prestige_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Main menu: the row, the page with a seal missing, then all of it. After that the same row again and the lobby of one player."""
    down = {"do": "press", "button": "Down", "count": 8, "gap_ms": 600}
    a, b = {"do": "press", "button": "A", "gap_ms": 1500}, {"do": "press", "button": "B", "gap_ms": 1500}
    on = {"do": "wait_for", "state": "prestige_row", "timeout_ms": 5000}
    return BOOT + [{"do": "wait", "ms": 4000}, {"do": "prestige", "label": "fresh"}, {"do": "prestige", "level": 2, "seals": ALL_SEALS & ~0x10}, down, on,
                   *prestige_look("row"), {"do": "press", "button": "Down", "gap_ms": 700}, {"do": "wait_for", "state": "prestige_row", "not": True, "timeout_ms": 5000},
                   {"do": "press", "button": "Up", "gap_ms": 700}, on, a, *prestige_look("missing", 2500),
                   {"do": "prestige", "a": True}, {"do": "wait", "ms": 200}, {"do": "prestige", "a": False}, *prestige_look("missing_a"),
                   {"do": "menu_page", "close": True}, {"do": "wait", "ms": 1500}, {"do": "prestige", "level": 2, "seals": ALL_SEALS},
                   {"do": "save_data", "mark": True}, a, *prestige_through("solo"), *prestige_look("row_after"),
                   {"do": "press", "button": "Up", "count": 8, "gap_ms": 600}, {"do": "press", "button": "A", "gap_ms": 3500},
                   {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000}, *prestige_look("prep", 2500),
                   {"do": "press", "button": "Down", "count": 2, "gap_ms": 500}, {"do": "press", "button": "A", "gap_ms": 3000}, *prestige_look("gear", 2000)]


# Gold in co-op: each player's own Prestige level raises what that player gets from a shared chest. (who opens, index of the red chest)
PRESTIGE_GOLD_LEVELS = {"bot1": 10, "bot2": 1}
PRESTIGE_GOLD_PLAN = (("host", 2), ("guest", 3))


def prestige_gold_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    steps = into_room(role, args.bots) + [{"do": "prestige", "level": PRESTIGE_GOLD_LEVELS["bot1" if role == "host" else "bot2"], "seals": 0}]
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "god"}, {"do": "set_gold", "gold": 1000}, {"do": "wait", "ms": 5000}]
    for k, (who, index) in enumerate(PRESTIGE_GOLD_PLAN):
        x, y = chapter_chests(1, False, "red")[index]
        if role == who:
            steps += [{"do": "warp", "x": x, "y": y - 24, "label": f"red chest {index}"}, {"do": "wait", "ms": 2500}]
        steps += [{"do": "sync", "name": f"gold{k}", "timeout_ms": 60000}, {"do": "mark", "name": f"gold{k}_press"}]
        if role == who:
            steps += [{"do": "wait", "ms": 300}, {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100}]
        steps.append({"do": "wait", "ms": 6000})
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 60000}, {"do": "state"}]


def prestige_gold_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        level, parts = PRESTIGE_GOLD_LEVELS[name], re.split(r"\[test\] mark gold\d+_press", text)[1:]
        results.append((len(parts) == len(PRESTIGE_GOLD_PLAN), f"{name}: {len(parts)} chests tried, want {len(PRESTIGE_GOLD_PLAN)}"))
        for (who, index), part in zip(PRESTIGE_GOLD_PLAN, parts):
            found = [(int(a), int(b)) for a, b in re.findall(r"\[test\] gold found (\d+) -> (\d+)", part)]
            purse = [int(m[8]) - int(m[7]) for m in DEAD_ITEM.finditer(part)]
            ok = len(found) == 1 and found[0][1] == (found[0][0] * (100 + 10 * level) + 50) // 100 and purse == [found[0][1]]
            results.append((ok, f"{name} (Prestige {level}): red chest {index} opened by the {who}: gold {found}, purse +{purse}; want it once, +{10 * level}%"))
    return results


def prestige_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """In one lobby: the guest prestiges from the lobby's menu, the host sees its orb and the message; then the host does."""
    host = role == "host"
    sync = lambda name: {"do": "sync", "name": name, "timeout_ms": 180000}
    press = lambda button, gap=600, **more: {"do": "press", "button": button, "gap_ms": gap, **more}
    by = lambda who, *steps: list(steps) if who == role else []
    row = {"do": "wait_for", "state": "prestige_row", "timeout_ms": 5000}
    steps = into_room(role, args.bots) + [sync("room"), {"do": "prestige", "level": 4 if host else 1, "seals": ALL_SEALS}, *prestige_look("orbs", 4000),
                                          {"do": "player_card", "label": "orbs"}, {"do": "player_card", "id": 104 if host else 101}, {"do": "wait", "ms": 3000},
                                          {"do": "player_card", "label": "cards"}, *prestige_look("cards"), sync("seen")]
    # The guest isn't ready now, and in the menu with the shop
    steps += by("guest", press("Down"), press("A", 1500), press("Up", 700), press("A", 1500), press("Down", count=4), row, *prestige_look("menu"), press("A", 1500),
                *prestige_through("guest"))
    steps += by("host", {"do": "wait_for", "state": "prestige_message", "timeout_ms": 120000}, *prestige_look("message", 1500))
    steps += [sync("guest_done"), *prestige_look("after_guest", 3500), {"do": "player_card", "label": "after_guest"}, sync("looked")]
    steps += by("host", press("A", 1500), press("Down", count=4), row, press("A", 1500), *prestige_through("host"))
    steps += by("guest", {"do": "wait_for", "state": "prestige_message", "timeout_ms": 120000}, *prestige_look("message", 1500))
    return steps + [sync("host_done"), *prestige_look("after_host", 3500), {"do": "player_card", "label": "after_host"}, sync("end")]


def prestige_leave_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """In one lobby, the host and then the guest: into each page of the lobby's menu and back, then the chapter starts."""
    press = lambda button, gap=600, **more: {"do": "press", "button": button, "gap_ms": gap, **more}
    steps = into_room(role, args.bots) + [{"do": "prestige", "level": 4, "seals": 0}, {"do": "sync", "name": "room", "timeout_ms": 180000}]
    if role == "guest":
        steps += [press("Down"), press("A", 1500), press("Up", 700)]  # it isn't ready any more, and on Preparations
    steps += [press("A", 1500)]
    for row in range(4):  # B comes back to the same row, not to the left page
        steps += [*([press("Down")] if row else []), *prestige_look(f"before{row}"), press("A", 3000), *prestige_look(f"page{row}"),
                  press("B", 3000), *prestige_look(f"back{row}")]
    steps += [press("Down"), {"do": "wait_for", "state": "prestige_row", "timeout_ms": 5000}, press("B", 1500),
              {"do": "sync", "name": "looked", "timeout_ms": 180000}]
    if role == "host":
        steps += [{"do": "launch", "chapter": 1, "hard": False}]
    return steps + [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait", "ms": 2000}]


def prestige_leave_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in logs.items():
        lobby = "12" if name == list(logs)[0] else "13"
        gone = re.findall(r"\[test\] prestige row of page (\d+) gone", text)
        left = re.findall(r"\[test\] prestige row of page (\d+) shows without its page", text)
        out.append((gone.count(lobby) >= 5, f"{name}: left its lobby {gone.count(lobby)} times; want 5 (four pages and the stage)"))
        out.append((not left, f"{name}: pictures with the row on another page: {({p: left.count(p) for p in sorted(set(left))}) or 'none'}"))
        came = re.findall(r"\[test\] prestige orb of page (\d+) comes", text)
        turning = re.findall(r"\[test\] prestige orb of page (\d+) shows while the book turns", text)
        out.append((came.count(lobby) >= 5, f"{name}: the orb came {came.count(lobby)} times; want 5 (at first and back from four pages)"))
        out.append((not turning, f"{name}: pictures with the orb while the book turns: {({p: turning.count(p) for p in sorted(set(turning))}) or 'none'}"))
    return out


def prestige_seal_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo Ch1 on Legend: the character's stats at level 0 and 10, then the clear gives the chapter's seal, stamped on the results and on chapter select."""
    rb, start = {"do": "press", "button": "RB", "gap_ms": 1500}, {"do": "press", "button": "A", "gap_ms": 3500}
    stats = lambda level: [{"do": "prestige", "level": level, "seals": 0, "label": f"stats{level}"}, {"do": "wait", "ms": 400},
                           {"do": "gear_stats", "char": 1, "slot": 0, "gid": 51, "shown": True}, {"do": "wait", "ms": 1200}]
    return BOOT + [start, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000}, *OPEN_CHAPTERS, to_row(1), rb, rb, rb, *prestige_look("select_before"),
                   start, *START_FROM_CHAPTERS, *stats(0), *stats(10), {"do": "prestige", "level": 0, "seals": 0}, {"do": "god"}, *beat_gergoth()[:-2], {"do": "wait", "ms": 700},
                   {"do": "prestige", "forget_warp": True}, *beat_gergoth()[-2:], *prestige_look("stamp", 600), *prestige_look("results", 4000),
                   {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 120000}, {"do": "wait", "ms": 4000},
                   *OPEN_CHAPTERS, to_row(1), *prestige_look("select_after", 2500), to_row(2), *prestige_look("select_next")]


PRESTIGE_LOG = re.compile(r"\[test\] prestige (\w+): level (\d+) seals (\d+) reset (\d)(?: room chapter (\d+) difficulty (\d+))? message '([^']*)' page (.*)")


def prestige_logs(text: str) -> dict[str, dict]:
    return {m[0]: {"level": int(m[1]), "seals": int(m[2]), "reset": int(m[3]), "room": (m[4], m[5]), "message": m[6], "page": m[7].strip()} for m in PRESTIGE_LOG.findall(text)}


def prestige_save_check(name: str, level: int) -> list[tuple[bool, str]]:
    """The save on the disk, against the one from before."""
    ud = must_be_bot_path(BOTS / name / "user_data")
    before, after = (BOTS / name / "savedata_before.dat").read_bytes(), bot_save(ud).read_bytes()
    toml = (ud / "mod_prestige.toml").read_text(encoding="utf-8")
    owned = lambda data: [b >> 4 for b in data[1000:1000 + 8331]]  # how many, a skill's level; the low half = seen
    was, now = owned(before), owned(after)
    first, end = 1551, 2321  # skills, by global id (prestige_core.h)
    kept = [g for g in range(first, end) if was[g]]
    lost = [g for g in kept if now[g] != 1]
    gear = [g for g in range(1, 8331) if not first <= g < end and now[g]]
    had = [g for g in range(1, 8331) if not first <= g < end and was[g]]
    backups = list((ud / "save-backups").rglob("savedata.dat"))
    return [(len(before) == len(after) == 0x3B00, f"{name}: the save has its size"),
            (bool(kept) and not lost, f"{name}: {len(kept)} skills kept at level 1, not so: {lost[:9]}"),
            (len(gear) < len(had), f"{name}: {len(had)} other items before, {len(gear)} after (starter gear): {gear[:20]}"),
            (f"level = {level}" in toml and "pending = false" in toml, f"{name}: {toml.splitlines()}"),
            (any(b.read_bytes() == before for b in backups), f"{name}: {len(backups)} backups of the save"),
            (not list(ud.rglob("savedata.dat.prestige")), f"{name}: nothing half done is left")]


def prestige_through_check(name: str, seen: dict[str, dict], tag: str, before: int, text: str) -> list[tuple[bool, str]]:
    want = {"seals": (before, ALL_SEALS, 0, "open"), "confirm": (before, ALL_SEALS, 0, "open"), "short": (before, ALL_SEALS, 0, "open"), "let_go": (before, ALL_SEALS, 0, "open"),
            "hold": (before, ALL_SEALS, 0, "open"), "death1": (before + 1, 0, 2, "open playing"), "words": (before + 1, 0, 2, "open playing")}
    out = []
    for label, w in want.items():
        s = seen.get(f"{tag}_{label}")
        got = (s["level"], s["seals"], s["reset"], s["page"]) if s else None
        out.append((got == w, f"{name}: {tag} {label}: {got}; want {w}"))
    after = seen.get(f"{tag}_after", {})
    out.append((after.get("level") == before + 1 and after.get("page") == "closed", f"{name}: {tag} afterwards {after}"))
    sounds = re.findall(r"\[test\] prestige sound (\w+) -> (-?\d+)", text)
    out.append((all(h != "-1" for _, h in sounds) and {"SE_BS_DEATH_KAMA_DERU", "SE_BS_DEATH_KAMA_SWING"} <= {n for n, _ in sounds}, f"{name}: sounds {sounds}"))
    return out


def prestige_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in logs.items():
        seen = prestige_logs(text)
        out.append((seen.get("missing", {}).get("page") == "open" and seen.get("missing_a", {}).get("reset") == 0 and seen["missing_a"]["level"] == 2,
                    f"{name}: with a seal missing nothing happens: {seen.get('missing_a')}"))
        out += prestige_through_check(name, seen, "solo", 2, text) + prestige_save_check(name, 3)
    return out


def prestige_seal_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out, stats = [], (28, 32, 36, 40)  # STR, INT, CON, MND of a menu's totals
    for name, text in logs.items():
        seen, cheats = prestige_logs(text), "god_mode = true" in (BOTS / name / "user_data" / "mod_progress.toml").read_text(encoding="utf-8")
        got = seen.get("select_after", {}).get("seals")
        out.append((got == (0 if cheats else 1), f"{name}: seals after the clear{' with God Mode' if cheats else ''}: {got}"))
        stamped = seen.get("results", {}).get("page", "").endswith("stamped 1")
        out.append((stamped != cheats, f"{name}: the results show {'a' if stamped else 'no'} seal"))
        out.append(((re.search(r"\[prestige\] chapter 1 beaten on Legend: (.*)", text) or [""])[0] != "", f"{name}: {re.findall(r'.prestige. chapter 1 beaten.*', text)}"))
        blocks = [{int(k): float(v) for k, v in (kv.split("=") for kv in m[4].split()) if not v.startswith("0x")} for m in GEAR_STATS.finditer(text)]
        if len(blocks) != 2:
            out.append((False, f"{name}: {len(blocks)} of 2 stat totals logged"))
            continue
        pairs = [(blocks[0].get(s), blocks[1].get(s)) for s in stats]
        out.append((all(a and b == math.ceil(round(a * 1.2, 3)) for a, b in pairs), f"{name}: STR, INT, CON, MND at level 0 and 10: {pairs}; want +20% rounded up"))
        luck = (blocks[0].get(44), blocks[1].get(44))
        out.append((None not in luck and luck[1] - luck[0] == 30, f"{name}: LCK {luck}; want +30"))
    return out


def prestige_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    host, guest = list(logs)
    seen = {name: prestige_logs(text) for name, text in logs.items()}
    out = prestige_through_check(guest, seen[guest], "guest", 1, logs[guest]) + prestige_through_check(host, seen[host], "host", 4, logs[host])
    out += prestige_save_check(guest, 2) + prestige_save_check(host, 5)
    for name, who, level in ((host, guest, 2), (guest, host, 5)):
        got = seen[name].get("message", {}).get("message")
        out.append((got == f"{who} {level}", f"{name}: message '{got}'; want '{who} {level}'"))
    orbs = {name: {label: sorted(int(x) for x in re.findall(r"orb \d:(\d+)", body)) for label, body in PLAYER_CARD_LOG.findall(text)} for name, text in logs.items()}
    room = seen[host].get("after_guest", {}).get("room")
    out.append((room == ("1", "1"), f"{host}: after the guest lost its chapters the room is on chapter and difficulty {room}"))
    want = {"orbs": [1, 4], "cards": [1, 4], "after_guest": [2, 4], "after_host": [2, 5]}
    for name in logs:
        out.append((orbs[name] == want, f"{name}: orbs {orbs[name]}; want {want}"))
    return out


# Ch1 Normal: a ledge in the middle, where the camera is far enough in that a wrongly placed aura would be in the picture,
# and the far right end of the stage.
AURA_LEDGE, AURA_AWAY = (1600, 968), (3950, 2120)
AURA_LOG = re.compile(r"\[test\] aura (\w+): (.*)")
AURA_RX = re.compile(r"place (\d+)( own)? aura (\d+) strips (\d+) at \((-?\d+), (-?\d+)\)")


def aura_cast_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for char, (name, text) in zip(aura_cast(args), logs.items()):
        who = BALANCE_CHARS.get(char, str(char))
        own = {label: [int(m[2]) for m in AURA_RX.findall(body) if m[1]] for label, body in AURA_LOG.findall(text)}
        want = {f"{what}{a}": [a] for a in AURA_CAST_IDS for what in ("stand", "run", "hold", "let_go")}
        if char == 12:
            want |= {"awake0": [], "awake1": [1], "awake_run1": [1], "awake32": [32], "awake_run32": [32]}
            state = {label: re.search(r" awake (\d)", body) for label, body in SORIN_LINE.findall(text)}
            for label in ("awake", "still_awake"):
                m = state.get(label)
                out.append((bool(m) and m[1] == "1", f"{name} ({who}): {label.replace('_', ' ')}"))
        wrong = {k: own.get(k) for k, v in want.items() if own.get(k) != v}
        out.append((not wrong, f"{name} ({who}): {len(want)} looks at its own aura, wrong: {wrong or 'none'}"))
        # All stand on the same floor, so every aura must start at the same height.
        feet = {int(m[5]) for label, body in AURA_LOG.findall(text) if label.startswith("stand") for m in AURA_RX.findall(body)}
        out.append((bool(feet) and max(feet) - min(feet) <= 2, f"{name} ({who}): all auras at the same floor, y {sorted(feet)}"))
    return out


def aura_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    if args.aura_cast:
        return aura_cast_check(logs, args)
    host, guest = list(logs)[:2]
    seen = {n: {label: {("own" if m[1] else "mate"): (int(m[2]), int(m[3])) for m in AURA_RX.findall(body)}
                for label, body in AURA_LOG.findall(text)} for n, text in logs.items()}

    def want(name: str, label: str, own: int | None, mate: int | None) -> tuple[bool, str]:
        got = seen[name].get(label)
        expect = {k: v for k, v in (("own", own), ("mate", mate)) if v}
        # Sparks pause now and then, so an aura without strips is still one that is worn.
        return got is not None and {k: v[0] for k, v in got.items()} == expect, f"{name}: aura {label}: {got}; want {expect}"

    out = [want(host, "lobby", None, None)]
    out += [want(host, f"look{a}", a, 17) for a in AURA_IDS]
    # "alone" and "jump" with teammates' auras hidden, from "rainbow" on shown again.
    return out + [want(host, "alone", 32, None), want(host, "jump", 32, None), want(host, "attack", 32, None),
                  want(host, "rainbow", 1, 17),
                  want(host, "none", None, 17), want(host, "again", 5, 17), want(host, "dead", None, 17),
                  want(host, "mate_away", 5, None), want(host, "mate_back", 5, 17), want(guest, "away", 17, None),
                  want(guest, "sees_host", 17, AURA_IDS[-1]), want(guest, "host_off", 17, None),
                  want(guest, "host_dead", 17, None)]


VOICE_CUE = re.compile(r"\[test\] voice cue (VXJ?)_([A-Z]{3})(\d)_\w+ -> played")


def voice_language_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host picks Japanese on character select (RT + A), the guest stays on English. Two stages in a row, the
    first one cleared, with nothing touched in between, then the guest changes to Japanese in the stage. The host's A
    presses pick Jonathan, where the cursor starts; the guest plays him too, so both languages of one character are
    needed at once. `--cast 3,1` = the guest is someone else."""
    cast = [int(c) for c in args.cast.split(",")] if "," in args.cast else [3, 3]
    steps = into_room(role, args.bots)
    steps.insert(len(BOOT), {"do": "set_char", "char": cast[i % len(cast)]})
    if role == "host":
        steps += [{"do": "press", "button": "A", "gap_ms": 1500},        # Preparations
                  {"do": "press", "button": "A", "gap_ms": 3500},        # Change Characters
                  {"do": "press", "button": "A", "gap_ms": 1500},        # the character -> its colour
                  {"do": "hold", "button": "RT"}, {"do": "wait", "ms": 400},
                  {"do": "press", "button": "A", "gap_ms": 400}, {"do": "release", "button": "RT"},
                  {"do": "wait", "ms": 3000}, {"do": "press", "button": "B", "gap_ms": 1500}]  # out of Preparations

    def attacks(label: str) -> list[dict]:
        return [{"do": "sync", "name": label, "timeout_ms": 120000}, {"do": "log", "text": f"voices {label}"},
                {"do": "press", "button": "X", "count": 20, "gap_ms": 600}, {"do": "wait", "ms": 1500},
                {"do": "sync", "name": f"{label}_done", "timeout_ms": 120000}, {"do": "log", "text": "voices off"}]

    def stage(label: str) -> list[dict]:
        go = [{"do": "sync", "name": f"go_{label}", "timeout_ms": 120000}]
        if role == "host":
            go += [{"do": "launch", "chapter": 1, "hard": False}]
        return go + [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
                     {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
                     *attacks(label)]

    dx = -10 if role == "host" else 10
    steps += [*stage("first"),
              {"do": "kill_boss"}, {"do": "warp_boss_chest", "dx": dx, "dy": -24}, {"do": "sync", "name": "chest"},
              {"do": "open_boss_chest", "dx": dx, "tries": 6},
              {"do": "wait_for", "state": "results", "timeout_ms": 60000}, {"do": "wait", "ms": 3000},
              {"do": "press_until", "button": "A", "state": "lobby", "every_ms": 2500, "timeout_ms": 120000},
              {"do": "wait", "ms": 5000}, *stage("second")]
    if role != "host":
        steps += [{"do": "voice", "choice": 1}]
    return steps + [{"do": "wait", "ms": 6000}, *attacks("changed"), {"do": "sync", "name": "end", "timeout_ms": 60000}]


def voice_language_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    host = next(iter(logs.values()))
    out = [("Voice language on character select: Japanese (changed)" in host, "host: RT + A on character select picks Japanese")]
    for name, text in logs.items():
        out.append(("[stage_flow] Stage ended: boss clear" in text, f"{name}: the first stage was cleared"))
        for label, want in (("first", {"1": {"VXJ"}, "2": {"VX"}}), ("second", {"1": {"VXJ"}, "2": {"VX"}}),
                            ("changed", {"1": {"VXJ"}, "2": {"VXJ"}})):
            part = text.partition(f"voices {label}")[2].partition("voices off")[0]
            got: dict[str, set[str]] = {}
            for lang, _, place in VOICE_CUE.findall(part):
                got.setdefault(place, set()).add(lang)
            out.append((got == want, f"{name}: {label}: languages heard by player {got}; want {want}"))
    return out


LAST_CARD = 46  # Gergoth's, the boss of Ch1


def aura_unlock_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """The host owns all 92 cards, the guest all but Gergoth's, and both chose an aura. Only in the bots' own copies."""
    text = (WORKSPACE / "recomp_build/pkg/src/src/cards_core.h").read_text(encoding="utf-8")
    ids = [int(m) for m in re.findall(r"^    \{(\d+), Kind::", text, re.M)]
    if len(ids) != 92 or LAST_CARD not in ids:
        raise SystemExit(f"[ERROR] {len(ids)} cards read from cards_core.h; want 92 with {LAST_CARD}")
    if bot.role != "host":
        ids.remove(LAST_CARD)
    ud = must_be_bot_path(bot.user_data)
    (ud / "mod_cards.toml").write_text(f"owned = [{', '.join(map(str, ids))}]\n", encoding="utf-8")
    aura, colour = (17, "20E060") if bot.role == "host" else (2, "E02020")
    (ud / "mod_aura.toml").write_text(f'enabled = true\nshow_teammates = true\naura = {aura}\n\n[colours]\n{aura} = ["{colour}"]\n',
                                      encoding="utf-8")


def aura_unlock_live() -> bool:
    """A local test build with every card dropping (HRMOD_TEST_CARD_RATE): the guest can win its last card."""
    return "HRMOD_TEST_CARD_RATE" in os.environ


def aura_unlock_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Ch1 Legend with the cards from aura_unlock_prepare: the host wears its aura, the guest, one card short, wears none. With
    aura_unlock_live they then beat Gergoth (lock, fall and finish as in results_card) and the guest gets its aura."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "tier", "tier": 2}, {"do": "wait", "ms": 4000}, {"do": "launch", "chapter": 1, "hard": True}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 6000}, {"do": "sync", "name": "start", "timeout_ms": 120000},
              {"do": "aura", "label": "start"}, {"do": "wait", "ms": 2000}]
    if aura_unlock_live():
        steps += [{"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "sync", "name": "to_boss"},
                  {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000},
                  {"do": "fight_boss", "timeout_ms": 60000}, {"do": "sync", "name": "fight", "timeout_ms": 120000},
                  {"do": "boss_hp_set", "frac": 0.52},
                  {"do": "fight_boss", "until": "below", "frac": 0.5, "timeout_ms": 120000},
                  {"do": "fight_boss", "until": "landed", "min_y": 1700, "timeout_ms": 240000},
                  {"do": "wait", "ms": 5000}, {"do": "aura", "label": "before"}, {"do": "boss_hp_set", "hp": 100},
                  {"do": "fight_boss", "until": "dead", "timeout_ms": 420000}, {"do": "wait", "ms": 4000},
                  {"do": "aura", "label": "won"}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 120000}]


def aura_unlock_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    host, guest = list(logs)[:2]
    want = {(host, "start"): {"own": 17}, (guest, "start"): {"mate": 17}}
    if aura_unlock_live():
        want |= {(host, "before"): {"own": 17}, (guest, "before"): {"mate": 17},
                 (host, "won"): {"own": 17, "mate": 2}, (guest, "won"): {"own": 2, "mate": 17}}
    out = []
    for (name, label), auras in want.items():
        seen = {m[1]: m[2] for m in AURA_LOG.finditer(logs[name])}
        got = {("own" if m[1] else "mate"): int(m[2]) for m in AURA_RX.findall(seen.get(label, ""))}
        out.append((label in seen and got == auras, f"{name}: {label}: draws {got}; want {auras}"))
    return out


ACHIEVEMENTS = re.compile(r"\[test\] achievements (\w+): unlocked=\[([^\]]*)\] counted=(\d) (.*)")
GAME_ACHIEVEMENT = re.compile(r"\[test\] game achievement (\d+): (\d+) points, (.*?) \| ")
MENU_PAGE = re.compile(r"\[test\] menu_page (\w+): (\w+)")
GAME_ACHIEVEMENT_POINTS = {"Lifeguard": 10, "Boned": 20, "Hunter Legend": 30}  # one of each size is enough to see the ids are right


HANDED_OUT = "untouchable_legend"  # no old save can bring it, so it is always new here


def achievements_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """A first start: the old progress is counted in every run."""
    (must_be_bot_path(bot.user_data) / "mod_achievements.toml").unlink(missing_ok=True)


def achievements_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Main menu: the Achievements row, the Customization row (was Storage Device) with both tabs, then a pop-up. Stops 6 s
    at each for a screenshot."""
    def page(downs: int, label: str) -> list[dict]:
        return [{"do": "press", "button": "Down", "count": downs, "gap_ms": 600}, {"do": "wait", "ms": 1500},
                {"do": "press", "button": "A", "gap_ms": 1500}, {"do": "menu_page", "label": label}, {"do": "wait", "ms": 6000}]

    def close(label: str) -> list[dict]:
        return [{"do": "menu_page", "close": True, "label": label}, {"do": "wait", "ms": 1500}]
    return BOOT + [{"do": "wait", "ms": 4000}, {"do": "achievements", "label": "start"}, *page(4, "achievements"), *close("closed1"),
                   *page(2, "auras"), {"do": "menu_page", "tab": 1, "label": "palettes"}, {"do": "wait", "ms": 6000}, *close("closed2"),
                   {"do": "wait", "ms": 6000},                              # the row's own line
                   {"do": "achievements", "unlock": HANDED_OUT, "label": "popup"}, {"do": "wait", "ms": 7000},
                   {"do": "press", "button": "Up", "count": 6, "gap_ms": 600}, {"do": "press", "button": "A", "gap_ms": 3500},
                   {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000}]  # the menu still works


def achievements_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in logs.items():
        game = {m[2]: int(m[1]) for m in GAME_ACHIEVEMENT.findall(text)}
        out.append((len(game) == 12 and GAME_ACHIEVEMENT_POINTS.items() <= game.items(), f"{name}: the game's own: {game}"))
        seen = dict(MENU_PAGE.findall(text))
        want = {"achievements": "open", "closed1": "closed", "auras": "open", "palettes": "open", "closed2": "closed"}
        out.append((seen == want, f"{name}: pages {seen}"))
        opened = re.findall(r"\[mod\] page opened: (\w+)", text)
        out.append((opened == ["Achievements", "Customization"], f"{name}: opened {opened}"))
        have = {label: (keys.split(","), counted) for label, keys, counted, _ in ACHIEVEMENTS.findall(text)}
        out.append((have.get("start", ([], "0"))[1] == "1", f"{name}: old progress counted, has {have.get('start')}"))
        new = set(have.get("popup", ([], ""))[0]) - set(have.get("start", ([], ""))[0])
        out.append((HANDED_OUT in new, f"{name}: new with the pop-up: {sorted(new)}; want {HANDED_OUT}"))
    return out


def database_menu_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The Database row of the main menu, then the one under the compendiums on the preparation screen: from both sides, past it and back.
    Stops at each menu and in each book for a screenshot."""
    def book(label: str) -> list[dict]:
        return [{"do": "press", "button": "A", "gap_ms": 1500}, {"do": "menu_page", "label": label}, {"do": "wait", "ms": 6000},
                {"do": "menu_page", "close": True, "label": f"{label}_closed"}, {"do": "wait", "ms": 1500}]

    def move(button: str, on: bool) -> list[dict]:
        return [{"do": "press", "button": button, "gap_ms": 700}, {"do": "wait_for", "state": "database_row", "not": not on, "timeout_ms": 5000}]
    return BOOT + [{"do": "wait", "ms": 4000}, {"do": "press", "button": "Down", "count": 7, "gap_ms": 600}, {"do": "wait", "ms": 5000},
                   *book("main"), {"do": "press", "button": "Up", "count": 7, "gap_ms": 600}, {"do": "press", "button": "A", "gap_ms": 3500},
                   {"do": "wait_for", "state": "solo_prep", "timeout_ms": 20000}, {"do": "wait", "ms": 2500},
                   {"do": "press", "button": "Down", "count": 2, "gap_ms": 500}, {"do": "press", "button": "A", "gap_ms": 3000},
                   # Upwards: the way down passes over Martial Arts or not, by what the character wears
                   {"do": "press", "button": "Up", "count": 5, "gap_ms": 700}, *move("Up", True), {"do": "wait", "ms": 5000}, *book("lobby"),
                   *move("Down", False), *move("Up", True), *move("Up", False), {"do": "wait", "ms": 4000}, *move("Down", True),
                   {"do": "press", "button": "B", "gap_ms": 3000}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 10000},
                   {"do": "press", "button": "A", "gap_ms": 3000}, {"do": "wait_for", "state": "database_row", "not": True, "timeout_ms": 5000},
                   # Opened another way than the row (as from F6), it closes too when a stage starts
                   {"do": "press", "button": "B", "gap_ms": 3000}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 10000},
                   {"do": "menu_page", "database": "section:1", "label": "f6"}, {"do": "launch", "chapter": 1, "hard": False},
                   {"do": "wait_for", "state": "in_stage", "timeout_ms": 120000}, {"do": "menu_page", "label": "stage"}]


def database_menu_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in logs.items():
        seen = dict(MENU_PAGE.findall(text))
        out.append((seen == {"main": "open", "main_closed": "closed", "lobby": "open", "lobby_closed": "closed", "f6": "open", "stage": "closed"}, f"{name}: books {seen}"))
        opened = re.findall(r"\[mod\] page opened: (\w+)", text)
        out.append((opened == ["Database"] * 3, f"{name}: opened {opened}"))
        out.append(("no Database row" not in text, f"{name}: the row is in the menu with the compendiums"))
        said = re.findall(r"\[mod\] Database row: (.*)", text)  # two menus at once is fine, a row that had to be hidden is not
        out.append((all("opened before" in line for line in said), f"{name}: the row came and went with its menu {said}"))
    return out


CARDS_AURA = 1  # Orbiting cards: Half a Deck


def achievements_coop_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """The host owns 46 cards (Half a Deck), the guest 45; both chose the aura that comes with it. Only in the bots' own copies."""
    text = (WORKSPACE / "recomp_build/pkg/src/src/cards_core.h").read_text(encoding="utf-8")
    ids = [int(m) for m in re.findall(r"^    \{(\d+), Kind::", text, re.M)][:46 if bot.role == "host" else 45]
    ud = must_be_bot_path(bot.user_data)
    (ud / "mod_achievements.toml").unlink(missing_ok=True)
    (ud / "mod_cards.toml").write_text(f"owned = [{', '.join(map(str, ids))}]\n", encoding="utf-8")
    (ud / "mod_aura.toml").write_text(f"enabled = true\nshow_teammates = true\naura = {CARDS_AURA}\n", encoding="utf-8")


def achievements_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Ch1 on Hard, God Mode off: the guest is a skeleton when the host beats Gergoth."""
    steps = into_room(role, args.bots)
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": True}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 6000}, {"do": "sync", "name": "start", "timeout_ms": 120000},
              {"do": "aura", "label": "start"}, {"do": "achievements", "label": "start"}, {"do": "track_enemy", "name": BOSS_CODE[1]}]
    if role == "host":
        # Gergoth on Hard kills this bot. The bot's own god isn't the God Mode setting, which achievements don't count with.
        steps += [{"do": "god"}, {"do": "sync", "name": "skeleton", "timeout_ms": 180000}, *beat_gergoth()]
    else:
        steps += [{"do": "hp", "delta": -9999, "until": "dead"}, {"do": "wait", "ms": 16000},
                  {"do": "sync", "name": "skeleton", "timeout_ms": 180000},
                  {"do": "wait_for", "state": "results", "timeout_ms": 900000}]
    return steps + [{"do": "wait", "ms": 5000}, {"do": "achievements", "label": "end"},
                    {"do": "sync", "name": "end", "timeout_ms": 120000}]


def achievements_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    host, guest = list(logs)[:2]
    out = []
    for name, own in ((host, "own"), (guest, "mate")):
        seen = {m[1]: m[2] for m in AURA_LOG.finditer(logs[name])}
        got = {("own" if m[1] else "mate"): int(m[2]) for m in AURA_RX.findall(seen.get("start", ""))}
        out.append((got == {own: CARDS_AURA}, f"{name}: draws auras {got}; want only the host's"))
    have = {name: {label: set(keys.split(",")) for label, keys, *_ in ACHIEVEMENTS.findall(text)} for name, text in logs.items()}
    for name in (host, guest):
        start, end = have[name].get("start", set()), have[name].get("end", set())
        fresh = end - start
        out.append((("half_a_deck" in start) == (name == host), f"{name}: Half a Deck at the start: {'half_a_deck' in start}"))
        out.append((("game_8" in fresh) == (name == host), f"{name}: Boned won: {'game_8' in fresh}; want it for the host only"))
        out.append(("tough_blood" in end and "storm_the_castle" not in fresh,
                    f"{name}: won {sorted(fresh)}; want Tough Blood, and no Storm the Castle after a boss warp"))
    return out


TEAMMATES_LOG = re.compile(r"\[test\] teammates (\w+): (.*)")
MATE_RX = re.compile(r"(\S+) (-?\d+) (-?\d+) ch(\d+) dist (\d+)((?: \w+)*)")
STATE_POS = re.compile(r"\[test\] state: .*? pos=\((-?\d+),(-?\d+)\)")


def teammates_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    names = list(logs)

    def views(text: str) -> dict[str, dict[str, tuple]]:
        out = {}
        for label, body in TEAMMATES_LOG.findall(text):
            out[label] = {m.group(1): (int(m.group(2)), int(m.group(3)), int(m.group(5)), m.group(6).split())
                          for m in MATE_RX.finditer(body)}
        return out

    def pos_around(text: str, label: str) -> tuple[int, int] | None:
        """The bot's own position: the state line just before its `teammates <label>` line."""
        cut = text.find(f"[test] teammates {label}:")
        found = STATE_POS.findall(text[:cut] if cut >= 0 else text)
        return (int(found[-1][0]), int(found[-1][1])) if found else None

    v = {n: views(t) for n, t in logs.items()}
    for name in names:
        other = next(n for n in names if n != name)
        for label in ("near", "far"):
            mate = v[name].get(label, {}).get(other)
            mine, theirs = pos_around(logs[name], label), pos_around(logs[other], label)
            if not mate or not mine or not theirs:
                results.append((False, f"{name}: teammates {label}: {other} {'seen' if mate else 'missing'}, "
                                       f"positions {mine} / {theirs}"))
                continue
            real = int(((mine[0] - theirs[0]) ** 2 + (mine[1] - theirs[1]) ** 2) ** 0.5)
            arrow = "arrow" in mate[3]
            ok = abs(mate[2] - real) <= max(64, real * 0.1) and arrow == (label == "far")
            results.append((ok, f"{name}: teammates {label}: {other} at ({mate[0]},{mate[1]}) dist {mate[2]}, "
                                f"real gap {real} (me {mine}, them {theirs}), flags {mate[3]}; "
                                f"want {'an arrow' if label == 'far' else 'no arrow'}"))
    host, guest = names[0], names[1]
    seen = v[host].get("down", {}).get(guest)
    results.append((bool(seen) and "down" in seen[3] and "arrow" in seen[3],
                    f"{host}: sees {guest} after the guest died: {seen}; want down + arrow"))
    wished = re.findall(r"\[test\] wish (\d+):(\d+) on=(\w+) list=(\d+)", logs[host])
    results.append((bool(wished), f"{host}: wish step {wished}"))
    toml = BOTS / host / "user_data" / "mod_extras.toml"
    text = toml.read_text(encoding="utf-8") if toml.exists() else ""
    wl = next((l for l in text.splitlines() if l.startswith("wishlist =")), "")
    pair = f"[{WISH_ITEM[0]}, {WISH_ITEM[1]}]"
    results.append((pair in wl, f"{host}: mod_extras.toml {wl[:90] or 'has no wishlist line'}; want {pair}"))
    for key in ("teammate_arrows = true", "wishlist_online = true"):
        results.append((key in text.splitlines(), f"{host}: mod_extras.toml has `{key}` (written by the game)"))
    for name in names:
        bad = "failed to parse mod_extras.toml" in logs[name]
        results.append((not bad, f"{name}: no mod_extras.toml parse warning"))
    return results



# ---- Jukebox lobby sync ------------------------------------------------------------------

JUKEBOX_TONES = [("Bot Tone A", 330.0), ("Bot Tone B", 440.0), ("Bot Tone C", 550.0),
                 ("Bot Tone D", 660.0)]
JUKEBOX_TONE_SEC = 24
AUDIO_EXTS = (".mp3", ".wav", ".flac", ".ogg")


def write_tone_wav(path: Path, freq: float, seconds: int, rate: int = 22050) -> None:
    """A quiet mono sine tone (made here, nothing copyrighted ships with the tool)."""
    import math
    import struct
    import wave
    frames = bytearray()
    for n in range(seconds * rate):
        frames += struct.pack("<h", int(2500 * math.sin(2 * math.pi * freq * n / rate)))
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(frames))


def jukebox_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """Host: 4 short tones in its music/ folder. Guests: no songs at all, so every song they hear
    streams from the host. Both: Lobby Sync on, sharing on, no repeat; shuffle only with
    --jb-shuffle."""
    music = must_be_bot_path(bot.dir / "music")
    music.mkdir(exist_ok=True)
    for f in music.iterdir():
        if f.is_file() and f.suffix.lower() in AUDIO_EXTS:
            f.unlink()
    if bot.role == "host":
        for title, freq in JUKEBOX_TONES:
            write_tone_wav(music / f"{title}.wav", freq, JUKEBOX_TONE_SEC)
    cache = bot.user_data / "jukebox_cache"
    if cache.is_dir():
        shutil.rmtree(must_be_bot_path(cache))
    cfg = bot.user_data / "jukebox.toml"
    text = cfg.read_text(encoding="utf-8") if cfg.exists() else ""
    cfg.write_text(set_toml_keys(text, {"play_mode": 0, "lobby_sync": True, "lobby_share_custom": True,
                                        "repeat_one": False,
                                        "shuffle": bool(getattr(args, "jb_shuffle", False)),
                                        "mini_player": 2, "music_source": 0,
                                        "builtin_song_sec": 8,
                                        "locked_spec": "", "menu_override": "",
                                        "global_boss_override": ""}), encoding="utf-8")


def jukebox_sync_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Lobby (no stage). The host plays tone A and switches to tone B 0.7 s later (the guest's
    download of A is cut off and must finish in the background). The guest, which has no songs,
    streams B and plays it at the host's time. Then: host seeks to 18 s (guest follows), B runs
    out and C starts by itself (guest follows), host pauses (guest pauses), the GUEST resumes (it
    becomes DJ of the host's song; the host keeps the next song queued), C runs out while the
    guest is DJ (the guest asks the host, which plays D for everyone), host presses Next (A, which
    the guest must already have from the background download). Each check point is a barrier,
    then both log. --jb-shuffle: the host shuffles; songs are compared host vs guest."""
    steps = into_room(role, args.bots)
    host = role == "host"

    def point(label: str, settle_ms: int) -> list[dict]:
        return [{"do": "wait", "ms": settle_ms}, {"do": "sync", "name": f"jb_{label}"},
                {"do": "jukebox", "label": label}]

    def host_does(op: str, arg: float = 0) -> list[dict]:
        return [{"do": "jukebox", "op": op, "arg": arg, "label": f"after_{op}"}] if host else []

    steps += [{"do": "wait", "ms": 3000}, {"do": "jukebox", "label": "start"},
              {"do": "sync", "name": "jb_go"}]
    steps += host_does("play", 0)
    if host:
        steps += [{"do": "wait", "ms": 700}]
    steps += host_does("play", 1)
    steps += point("first", 9000)          # guest streamed B and joined at the host's time
    steps += host_does("seek", 18)
    steps += point("seek", 2500)
    steps += point("auto", 7000)           # 24 s tone: ended ~2 s after the seek point + 3 s margin
    steps += host_does("play_pause")
    steps += point("pause", 2500)
    if not host:
        steps += [{"do": "jukebox", "op": "play_pause", "label": "guest_resume"}]
    steps += point("guest_dj", 3000)
    steps += point("handback", 21000)      # the song ends ~17.5 s later while the guest is DJ
    steps += host_does("next")
    steps += point("next", 9000)
    if not getattr(args, "jb_shuffle", False):
        # Source buttons change the song at once: HoD + DLC starts the first HoD song (built-in
        # songs move on after builtin_song_sec = 8 s here); Both moves on to the next HoD song,
        # 3x Prev goes back past the first HoD song to the last custom song; Custom plays the
        # custom song after it (wraps to the first).
        steps += host_does("source", 1)  # pressing a source starts its music at once
        steps += point("src_hod", 3000)
        steps += point("hod_auto", 9000)
        steps += host_does("source", 2) + [{"do": "wait", "ms": 500}] * host + host_does("prev") * 3
        steps += point("both_prev", 3000)
        steps += host_does("source", 0)
        steps += point("custom_next", 3000)
    steps += [{"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


JB_LINE = re.compile(r"\[test\] jukebox (\w+): (.*)")


def jukebox_states(text: str) -> dict[str, dict[str, str]]:
    out = {}
    for label, body in JB_LINE.findall(text):
        out[label] = dict(kv.split("=", 1) for kv in body.split() if "=" in kv)
    return out


def jukebox_sync_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    names = list(logs)
    host, guests = names[0], names[1:]
    st = {n: jukebox_states(t) for n, t in logs.items()}
    shuffle = bool(getattr(args, "jb_shuffle", False))
    res = []

    def title(n, label):
        return st[n].get(label, {}).get("title", "?")

    def num(n, label, key):
        try:
            return float(st[n].get(label, {}).get(key, "nan"))
        except ValueError:
            return float("nan")

    labels = ("first", "seek", "auto", "pause", "guest_dj", "handback", "next")
    if shuffle:
        res.append((st[host].get("first", {}).get("shuffle") == "1", f"{host}: shuffle on"))
        for label in labels:
            hs = title(host, label)
            res.append((hs.startswith("Bot_Tone_"), f"{host} (host) {label}: plays {hs}"))
        res.append((title(host, "auto") != title(host, "first"), f"{host}: auto moved on from "
                    f"{title(host, 'first')} to {title(host, 'auto')}"))
        res.append((title(host, "handback") != title(host, "auto"), f"{host}: handback moved on from "
                    f"{title(host, 'auto')} to {title(host, 'handback')}"))
        # Every song once before a repeat: A and B already played, so the next two are C and D.
        round2 = {title(host, "auto"), title(host, "handback")}
        res.append((round2 == {"Bot_Tone_C", "Bot_Tone_D"},
                    f"{host}: shuffle played the songs not heard yet first (auto {title(host, 'auto')}, "
                    f"handback {title(host, 'handback')}; want C and D in any order after A and B)"))
        want = {label: title(host, label) for label in labels}
    else:
        want = {"first": "Bot_Tone_B", "seek": "Bot_Tone_B", "auto": "Bot_Tone_C", "pause": "Bot_Tone_C",
                "guest_dj": "Bot_Tone_C", "handback": "Bot_Tone_D", "next": "Bot_Tone_A"}
        for label, song in want.items():
            res.append((title(host, label) == song, f"{host} (host) {label}: plays {title(host, label)}, want {song}"))
    for label, song in want.items():
        for g in guests:
            ok = title(g, label) == song and st[g].get(label, {}).get("shared") == "1"
            res.append((ok, f"{g} {label}: plays {title(g, label)} (shared={st[g].get(label, {}).get('shared')}"
                            f", from={st[g].get(label, {}).get('from')}), want {song} streamed from the host"))
    for label in ("first", "seek", "auto", "guest_dj", "handback", "next"):
        hp = num(host, label, "pos")
        for g in guests:
            gp = num(g, label, "pos")
            ok = abs(hp - gp) <= 1.5
            res.append((ok, f"{g} {label}: at {gp:.2f} s, host at {hp:.2f} s (want within 1.5 s; "
                            f"drift {st[g].get(label, {}).get('drift_ms')} ms)"))
    res.append((16.0 <= num(host, "seek", "pos") <= 23.0, f"{host} seek: at {num(host, 'seek', 'pos'):.2f} s after "
                                                         f"seeking to 18 s"))
    for n in names:
        p = st[n].get("pause", {})
        res.append((p.get("paused") == "1", f"{n} pause: paused={p.get('paused')} (host pressed pause)"))
        r = st[n].get("guest_dj", {})
        res.append((r.get("paused") == "0" and r.get("playing") == "1",
                    f"{n} guest_dj: playing={r.get('playing')} paused={r.get('paused')} (a guest resumed)"))
        res.append((num(n, "guest_dj", "pos") > num(n, "pause", "pos") + 1.0,
                    f"{n}: position moved on after the guest resumed "
                    f"({num(n, 'pause', 'pos'):.2f} -> {num(n, 'guest_dj', 'pos'):.2f} s)"))
    # A guest who took over the host's song: the host keeps the next song queued for the lobby,
    # and when the song ends the guest hands back and the host plays that next song for everyone.
    gd = st[host].get("guest_dj", {})
    res.append((gd.get("dj") == "0" and gd.get("next", "-1") != "-1",
                f"{host} guest_dj: dj={gd.get('dj')} next={gd.get('next')} (guest is DJ, host still has "
                f"the next song queued)"))
    if not shuffle:
        res.append((gd.get("next") == "3", f"{host} guest_dj: queued next index {gd.get('next')}, want 3 (Tone D)"))
    res.append((st[host].get("handback", {}).get("dj") == "1",
                f"{host} handback: dj={st[host].get('handback', {}).get('dj')} (host plays the next song again)"))
    for g in guests:
        res.append(("asking its owner to play the next song" in logs[g],
                    f"{g}: song ended while DJ -> asked the host for the next song"))
    res.append(("ended for the lobby DJ; playing the next song for everyone" in logs[host],
                f"{host}: played the next song when the guest DJ's song ended"))
    # Background download: the guest's download of tone A was cut off by the switch to B and
    # finished in the background.
    for g in guests:
        res.append(("keeps downloading in the background" in logs[g] and
                    "Finished background download of 'Bot Tone A'" in logs[g],
                    f"{g}: the cut-off download of 'Bot Tone A' finished in the background"))
    # Early download: the guest had each new song before it started, so it starts (nearly) when
    # the host does instead of after a download.
    clock = re.compile(r"(\d\d):(\d\d):(\d\d)[.,](\d{3})")

    def started(text: str, song: str) -> float | None:
        last = None
        for line in text.splitlines():
            if f"Playing custom track: {song}" in line or f"Playing synced track: {song}" in line:
                m = clock.search(line)
                if m:
                    h, mi, se, ms = (int(x) for x in m.groups())
                    last = h * 3600 + mi * 60 + se + ms / 1000
        return last

    for label in ("auto", "handback", "next"):
        song = want[label].replace("_", " ")
        for g in guests:
            if not shuffle and label != "next":
                pre = f"Prefetched next song '{song}'" in logs[g]
                res.append((pre, f"{g}: fetched '{song}' early (log 'Prefetched next song')"))
            th, tg = started(logs[host], song), started(logs[g], song)
            gap = (tg - th) if th is not None and tg is not None else None
            res.append((gap is not None and -0.5 <= gap <= 1.0,
                        f"{g} {label}: started '{song}' {'?' if gap is None else f'{gap:.2f} s'} after the host "
                        f"(want <= 1 s; a download in the gap takes ~2.3 s per MB)"))
    if not shuffle:
        # Source buttons (see jukebox_sync_steps).
        hs = st[host]
        res.append((hs.get("src_hod", {}).get("src") == "builtin" and hs.get("src_hod", {}).get("music_src") == "1",
                    f"{host} src_hod: src={hs.get('src_hod', {}).get('src')} title={title(host, 'src_hod')} "
                    f"(pressing HoD + DLC started a HoD song)"))
        res.append((hs.get("hod_auto", {}).get("src") == "builtin" and title(host, "hod_auto") != title(host, "src_hod"),
                    f"{host} hod_auto: {title(host, 'src_hod')} -> {title(host, 'hod_auto')} "
                    f"(the HoD song moved on by itself after 8 s)"))
        res.append((hs.get("hod_auto", {}).get("src") == "builtin" and
                    hs.get("hod_auto", {}).get("next_hod", "-1") not in ("-1", ""),
                    f"{host} hod_auto: next_hod={hs.get('hod_auto', {}).get('next_hod')} (the next song is queued "
                    f"while a HoD song plays)"))
        res.append((title(host, "both_prev") == "Bot_Tone_D",
                    f"{host} both_prev: plays {title(host, 'both_prev')}, want Bot_Tone_D (Both changed the song; Prev "
                    f"from the first HoD song goes back to the last custom song)"))
        res.append((title(host, "custom_next") == "Bot_Tone_A",
                    f"{host} custom_next: plays {title(host, 'custom_next')}, want Bot_Tone_A (pressing Custom changed the "
                    f"song: after Tone D it wraps to the first custom song)"))
        for g in guests:
            for label in ("src_hod", "hod_auto", "both_prev", "custom_next"):
                res.append((title(g, label) == title(host, label) and title(g, label) != "?",
                            f"{g} {label}: plays {title(g, label)}, host {title(host, label)}"))
    for n in names:
        errs = [l for l in logs[n].splitlines() if "[jukebox]" in l and ("WARN" in l or "fail" in l.lower()
                                                                        or "mismatch" in l)]
        res.append((not errs, f"{n}: no jukebox warnings{'' if not errs else ': ' + errs[0][-160:]}"))
    return res


# (label, x offset from the boss, buttons, counter the move must raise, sorin effect number a friend sees)
CH1_ROOM = {"min_x": 3110, "face": True}  # inside the boss room, turned to the boss
# A plain swing is small: held in some poses the boss is out of its reach. Let it move on, then swing again.
SECOND_TRY = [{"do": "wait", "ms": 1500}, {"do": "meter", "label": "try1"},
              {"do": "enemy_hold", "on": False}, {"do": "wait", "ms": 1500}, {"do": "enemy_hold"},
              {"do": "warp_enemy", "dx": -70, "dy": -20, **CH1_ROOM}, {"do": "wait", "ms": 200}]
SWING_AIR = [{"do": "press", "button": "A", "ms": 200}, {"do": "press", "button": "X", "ms": 200}]
SWING_LOW = [{"do": "hold", "button": "Down"}, {"do": "wait", "ms": 400}, {"do": "press", "button": "X", "ms": 200},
             {"do": "wait", "ms": 900}, {"do": "release", "button": "Down"}]
SWING = [{"do": "press", "button": "X", "ms": 200}]
SWING_EARLY = [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.2}, {"do": "release", "button": "X"}]
SORIN_MOVES = [
    # Three tries: from the same spot beside the held boss 6 of 20 early ones and 9 of 20 taps hit nothing (2026-12-26)
    ("tap", -70, (SWING + SECOND_TRY) * 2 + SWING, None, None),
    ("early", -70, (SWING_EARLY + SECOND_TRY) * 2 + SWING_EARLY, None, None),
    ("perfect", -110, [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.56}, {"do": "release", "button": "X"}], "perfect", 1),
    ("late", -80, [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 1.0}, {"do": "release", "button": "X"}], "draws", 0),
    ("chain", -80, [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.8}, {"do": "release", "button": "X"},
                     {"do": "wait", "ms": 700}] * 3, "draws", 0),  # three plain draws: three different cuts
    ("air", -80, [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.8}, {"do": "press", "button": "A", "ms": 200},
                   {"do": "release", "button": "X"}, {"do": "wait", "ms": 1500},
                   {"do": "warp_enemy", "dx": -80, "dy": -20, **CH1_ROOM}] * 2, "draws", 0),  # twice: the boss may jump over one
    ("crouch", -80, [{"do": "hold", "button": "Down"}, {"do": "wait", "ms": 400}, {"do": "hold", "button": "X"},
                      {"do": "sorin", "charge": 0.8}, {"do": "release", "button": "X"}, {"do": "wait", "ms": 900},
                      {"do": "release", "button": "Down"}], "draws", 0),
    ("swing_air", -70, SWING_AIR + SECOND_TRY + SWING_AIR, None, None),
    ("swing_low", -70, SWING_LOW + SECOND_TRY + SWING_LOW, None, None),
    ("far", -110, [{"do": "press", "button": "Y", "ms": 200}], "far", 2),
    ("far_close", -10, [{"do": "press", "button": "Y", "ms": 200}], "far", 2),  # right in front of him
    ("far_end", -230, [{"do": "press", "button": "Y", "ms": 200}], "far", 2),   # near the end of its range
    ("far_big", -110, [{"do": "hold", "button": "Y"}, {"do": "sorin", "charge": 0.9}, {"do": "release", "button": "Y"}], "big", 2),
    ("dash", -110, [{"do": "press", "button": "Right+B", "ms": 200}], "dash", 3),
    ("blades", -80, [{"do": "press", "button": "Up+Y", "ms": 200}, {"do": "wait", "ms": 5200}], "blades", 4),
    ("awaken", -110, [{"do": "sorin", "focus": 5}, {"do": "wait", "ms": 100},
                      {"do": "press", "button": "B", "ms": 200}, {"do": "wait", "ms": 600}], "awakened", 5),
    ("awake_draw", -110, [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.48}, {"do": "release", "button": "X"}], "perfect", 1),
]


# How often each move hits an enemy that stands still in it (kFarBeats and friends in sorin_moves_core.h);
# the swing that starts every charge may reach the boss too, once per press.
SORIN_PRESSES = {"perfect": 1, "awake_draw": 1, "late": 1, "crouch": 1, "chain": 3}
SORIN_HITS = {"perfect": 3, "awake_draw": 3, "late": 1, "crouch": 1, "chain": 3, "far": 4, "far_close": 4, "far_end": 4, "far_big": 7, "dash": 3}


def sorin_moves_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host gets Sorin's moves (whoever it plays) and uses each one on the Ch1 boss; the
    damage meter and the move counters are logged around every move. The guest only watches."""
    steps = into_room(role, args.bots)
    if args.sorin == "all" or (role == "host" and args.sorin == "host"):
        at = len(BOOT)
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"},
                        {"do": "outfit", "char": 12, "slot": args.sorin_outfit}]
    if role == "host":
        if args.sorin_sword and args.sorin != "none":
            steps += [{"do": "set_equip", "char": 12, "slot": 0, "gid": 51 + args.sorin_sword}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "track_enemy", "name": BOSS_CODE[1]},
              {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "start", "timeout_ms": 120000}]
    if role == "host":
        steps += [{"do": "sorin", "act_as": args.sorin == "none", "label": "on",
                   "boxes": bool(args.sorin_boxes)},
                  {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
                  {"do": "fight_boss", "timeout_ms": 60000},
                  {"do": "wait", "ms": 1500}]
        slow = SORIN_CHARGE.get(args.sorin_sword, 1.0)
        for label, dx, acts, _, _ in SORIN_MOVES:
            # Full HP every time: this boss takes no damage for a while once it is down to half.
            steps += [{"do": "boss_hp_set", "frac": 1.0},
                      {"do": "enemy_hold"},  # a miss is then the move's fault, not the boss jumping away
                      {"do": "warp_enemy", "dx": dx, "dy": -20, **CH1_ROOM},
                      {"do": "wait", "ms": 200}, NOT_TURNING,
                      {"do": "sorin", "label": "pre_" + label},
                      {"do": "meter", "label": "pre_" + label}]
            # the charge times are the starting sword's
            steps += [{**a, "charge": round(a["charge"] * slow, 3)} if "charge" in a else a for a in acts]
            steps += [{"do": "wait", "ms": 2200},  # crowded test PCs run the game slower than real time
                      {"do": "meter", "label": "post_" + label},
                      {"do": "sorin", "label": "post_" + label},
                      {"do": "enemy_hold", "on": False}, {"do": "wait", "ms": 700}]
        steps += [{"do": "sorin", "label": "aura"},  # the aura while he runs, stops, jumps and dashes (screenshots)
                  {"do": "stick", "x": 1, "y": 0, "ms": 2200}, {"do": "wait", "ms": 900},
                  {"do": "stick", "x": -1, "y": 0, "ms": 1500}, {"do": "wait", "ms": 900},
                  {"do": "press", "button": "A", "ms": 400}, {"do": "wait", "ms": 900},
                  {"do": "press", "button": "Right+B", "ms": 200}, {"do": "wait", "ms": 1200}]
        steps += [END_FORM, {"do": "wait", "ms": 3000}]  # back to normal
    steps += [{"do": "sync", "name": "end", "timeout_ms": 240000}, {"do": "state"}]
    return steps


# Dive kicks (hold Down + jump, once the double jump is used), each from above the Ch1 boss, who stands still.
# The game wants the double jump used up first: jump, jump, then Down + jump with a direction. He starts beside
# the boss, whose touch would knock him out of it.
# Each jump is up for about a second of game time at full speed: held longer than this he has landed before the next
# press, and the double jump and the kick become plain jumps (2026-12-26). Two copies can also run at a third of that.
JUMPS = [{"do": "press", "button": "A", "ms": 400}, {"do": "press", "button": "Toward+A", "ms": 400}]
KICK = [{"do": "press", "button": "Down+Toward+A", "ms": 250}]
NOT_TURNING = {"do": "wait_pose"}  # while this boss turns around, a kick or slide can pass under him
SORIN_DIVES = [  # label, what he holds before he is in the air, what he does there
    ("kick", [], JUMPS + KICK),
    ("charging", [{"do": "hold", "button": "X"}, {"do": "wait", "ms": 2300}],  # the press is a plain swing first
     JUMPS + KICK + [{"do": "wait", "ms": 900}, {"do": "release", "button": "X"}]),
    ("let_go", [{"do": "hold", "button": "X"}, {"do": "wait", "ms": 2300}],
     JUMPS + KICK + [{"do": "release", "button": "X"}]),
    ("dash_in", [], JUMPS + KICK + [{"do": "press", "button": "B", "ms": 200}]),
    ("dash_out", [], JUMPS + [{"do": "press", "button": "B", "ms": 120}] + KICK),
    ("miss", [], JUMPS + [{"do": "press", "button": "Down+A", "ms": 250}]),
]


def sorin_dive_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin dive kicks the Ch1 boss: plain, while he sheathes, letting go in the kick, and with a
    dash before or during it. Then he dives in an empty spot. The guest's game logs the same kicks."""
    steps = into_room(role, args.bots)
    if role == "host":
        at = len(BOOT)
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "start", "timeout_ms": 120000}]
    if role == "host":
        steps += [{"do": "sorin", "label": "on", "boxes": bool(args.sorin_boxes)},
                  {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
                  {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500},
                  {"do": "press", "button": "RS", "gap_ms": 1500}]  # camera zoom, for screenshots
        steps += sorin_dive_moves()
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 240000}, {"do": "state"}]


def sorin_dive_moves() -> list[dict]:
    steps = []
    for label, before, acts in SORIN_DIVES:
        steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "enemy_hold"},
                  {"do": "warp_enemy", "dx": -230 if label == "miss" else -150, "dy": -20, "min_x": 3110, "face": True},
                  {"do": "wait", "ms": 900},
                  {"do": "log", "text": f"sorin dives {label}"}, {"do": "sorin", "label": "pre_" + label},
                  {"do": "meter", "label": "pre_" + label}] + before + [NOT_TURNING] + acts
        steps += [{"do": "wait", "ms": 2500}, {"do": "meter", "label": "post_" + label},
                  {"do": "sorin", "label": "post_" + label}, {"do": "enemy_hold", "on": False}, {"do": "wait", "ms": 700}]
    # A slide into him with a draw let go after its hit: the slide may not hit again when the draw is over.
    steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "enemy_hold"},
              {"do": "warp_enemy", "dx": -60, "dy": -20, **CH1_ROOM}, {"do": "wait", "ms": 900},
              {"do": "hold", "button": "Down"}, {"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.8},
              {"do": "log", "text": "sorin dives slide"}, NOT_TURNING, {"do": "press", "button": "A", "ms": 200},
              {"do": "wait", "ms": 300}, {"do": "release", "button": "X"}, {"do": "wait", "ms": 1500}, {"do": "release", "button": "Down"},
              {"do": "log", "text": "sorin dives over"}, {"do": "enemy_hold", "on": False}]
    return steps


STATS_MOVES = [  # what the host's Sorin does alone, and how far from the boss
    ("swing", -60, [{"do": "press", "button": "X", "ms": 150, "gap_ms": 2200, "count": 2}]),
    ("draw", -90, [{"do": "hold", "button": "X"}, {"do": "wait", "ms": 3500}, {"do": "release", "button": "X"}]),
    ("dive", -150, JUMPS + KICK),
]


# ---- Counter draw (src/sorin_counter.h) -------------------------------------------------------------

COUNTER_TOML = {"on": "enabled = true\ntest_window = 5.0\n", "off": "enabled = false\n"}  # the bot's own user_data/mod_sorin_counter.toml
COUNTER_COUNTS = re.compile(r"\[test\] sorin (\w+): draws (\d+) perfect (\d+) far (\d+)(?: big \d+)? dash (\d+)")
COUNTER_ROUNDS = ("catch", "whiff", "stand", "hold")


def sorin_counter_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """Leaves the counter on (stance stretched to 5 s so the bot can walk into a hit) or off, in the bot's own copy only."""
    path = must_be_bot_path(bot.user_data) / "mod_sorin_counter.toml"
    path.write_text(COUNTER_TOML[args.counter], encoding="utf-8")


def sorin_counter_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Sorin alone at the Ch1 boss, God Mode off. catch: crouch + B away from the boss, then warp into its touch
    (caught, answered by a perfect draw). whiff: crouch + B and wait the stance out. stand: B standing (still the
    dash cut). With --counter off, crouch + B is the dash cut and nothing is caught."""
    steps = list(BOOT) + [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500},
                          {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                          {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
                          {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                          {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
                          {"do": "track_enemy", "name": BOSS_CODE[1]},
                          {"do": "sorin", "label": "on"}]
    # Waits in game time: the game runs several times slower than the clock while track_enemy is on, and a B before he
    # has landed and crouched is his dash cut.
    game = lambda ms: {"do": "wait", "ms": ms, "game": True}
    crouch_b = [{"do": "hold", "button": "Down"}, game(400), {"do": "press", "button": "B", "ms": 100, "gap_ms": 100, "game": True}]
    rounds = {
        "catch": crouch_b + [{"do": "warp_enemy", "dx": -20, "dy": -8, **CH1_ROOM}, game(1000),
                             {"do": "release", "button": "Down"}],
        "stand": [{"do": "enemy_hold"}, {"do": "press", "button": "Right+B", "ms": 100, "game": True}, game(800)],
        # attack held in the stance: the charge goes on through the answer, and the draw follows it
        "hold": crouch_b + [{"do": "hold", "button": "X"}, {"do": "warp_enemy", "dx": -20, "dy": -8, **CH1_ROOM, "face": False},
                            {"do": "god"},  # from now on: the boss still touches him, and a hit would drop the charge
                            {"do": "warp_enemy", "dx": -170, "dy": -8, **CH1_ROOM},
                            {"do": "sorin", "charge": 0.56}, {"do": "release", "button": "X"}, game(700),
                            {"do": "release", "button": "Down"}],
    }
    # The empty stance at the start of the stage: in the boss room even the held boss reaches him within the 5 s.
    steps += [{"do": "sorin", "label": "pre_whiff"}] + crouch_b + [game(5500), {"do": "release", "button": "Down"}, {"do": "wait", "ms": 1200},
              {"do": "sorin", "label": "post_whiff"}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}]
    for label in rounds:
        steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "mana_full"},
                  {"do": "warp_enemy", "dx": -170, "dy": -20, **CH1_ROOM}, game(900),
                  {"do": "sorin", "label": "pre_" + label}, {"do": "meter", "label": "pre_" + label}]
        steps += rounds[label]
        steps += [{"do": "wait", "ms": 1200}, {"do": "meter", "label": "post_" + label},
                  {"do": "sorin", "label": "post_" + label}, {"do": "enemy_hold", "on": False},
                  game(1500)]  # the whiff wait runs out
    return steps + [{"do": "state"}]


def sorin_counter_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """on: one stance per crouch + B, the hit caught and answered by one perfect draw that hits the boss, the empty
    stance ends in one whiff, B with a direction is still the dash cut. off: crouch + B dashes and no counter line shows."""
    out = []
    bot, text = next(iter(logs.items()))
    out.append(("selected character 12 " in text, f"{bot}: plays Sorin"))
    parts = {lab: text.split(f"sorin pre_{lab}:", 1)[1].split(f"sorin post_{lab}:", 1)[0]
             for lab in COUNTER_ROUNDS if f"sorin pre_{lab}:" in text and f"sorin post_{lab}:" in text}
    out.append((len(parts) == len(COUNTER_ROUNDS), f"{bot}: every round ran ({sorted(parts)})"))
    counts = {m.group(1): tuple(int(g) for g in m.groups()[1:]) for m in COUNTER_COUNTS.finditer(text)}
    meters = {}
    for label, row in SORIN_METER.findall(text):
        own = [m for m in METER_ROW.finditer(row) if m.group(2)]
        if own:
            meters[label] = int(own[0].group(4))
    dealt = {lab: meters.get("post_" + lab, 0) - meters.get("pre_" + lab, 0) for lab in COUNTER_ROUNDS}
    if args.counter == "off":
        # The game reads the file before this log opens; the dash on crouch + B below shows that it was read.
        out.append(("[test] sorin counter" not in text, f"{bot}: switched off, no counter lines"))
        out.append((counts.get("post_catch", (0, 0, 0, 0))[3] >= 1, f"{bot}: crouch + B is the dash cut ({counts.get('post_catch')})"))
        return out
    out.append(("[test] sorin counter stance 5.00 s" in text, f"{bot}: on, and the file's 5 s stance was read"))
    catch, whiff, stand, hold = (parts.get(lab, "") for lab in COUNTER_ROUNDS)
    h = counts.get("post_hold", (0, 0, 0, 0))
    out.append((hold.count("sorin counter strike") == 1 and hold.count("sorin charge starts") == 1 and h[0] + h[1] == 2,
                f"{bot}: hold: attack held in the stance, the answer and then the draw, one charge (draws, perfect, far, dash = {h})"))
    out.append((catch.count("sorin counter stance") == 1, f"{bot}: catch: one stance"))
    out.append(("sorin counter caught" in catch, f"{bot}: catch: the boss's touch was caught"))
    out.append((catch.count("sorin counter strike") == 1, f"{bot}: catch: answered once"))
    c = counts.get("post_catch", (0, 0, 0, 0))
    out.append((c[1] == 1 and c[3] == 0, f"{bot}: catch: one perfect draw, no dash (draws, perfect, far, dash = {c})"))
    out.append((dealt["catch"] > 0, f"{bot}: catch: the answer hit the boss ({dealt['catch']} damage)"))
    out.append((whiff.count("sorin counter stance") == 1 and whiff.count("sorin counter whiff") == 1
                and "sorin counter caught" not in whiff, f"{bot}: whiff: one stance, one whiff, nothing caught"))
    w = counts.get("post_whiff", (0, 0, 0, 0))
    out.append((w[1] == 0 and w[3] == 0, f"{bot}: whiff: no draw, no dash ({w})"))
    s = counts.get("post_stand", (0, 0, 0, 0))
    out.append((s[3] == 1 and "sorin counter" not in stand, f"{bot}: stand: B with a direction is still the dash cut ({s})"))
    return out


# ---- Skills in the air, late presses, the counter against everything ---------------------------------

AIR_ROUNDS = {  # after a jump: buttons, what it has to be, how often
    "air_rise": ("Up+B", "rise", dict(rises=1, dash=0)), "air_counter": ("Down+B", "counter", dict(rises=0, dash=0)),
    "air_dash": ("Right+B", "dash", dict(dash=1, rises=0)), "air_b": ("B", "dash", dict(dash=1, awakened=0)),
    "air_form": ("B", "plain", dict(awakened=1, dash=0)), "air_ult": ("B", "plain", dict(ults=1, dash=0)),
    "air_blades": ("RB", "", dict(blades=1)), "air_far": ("Y", "", dict(far=1)),
}
LATE_MOVES = {"rise": "Up+B", "counter": "Down+B", "dash": "Left+B"}
LATE_AT = (330, 380, 420, 450, 500)  # ms after a short jump begins: the last of the fall, the landing (about 450) and just after it
LATE_AFTER = {"dash": ("Right+B", 60), "rise": ("Up+B", 60), "swing": ("X", 90), "hit": ("X", 110)}
AIR_ENEMIES = {"axe_am": (-60, -8), "ya_skl": (-50, -4), "amala": (-120, -4), "eye": (-40, 10), "honeb": (-90, -4), "fm68": (-60, -4)}


def sorin_air_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Two Sorins. The host uses every skill in a jump, then presses B at the end of a jump and in the middle of other moves
    (each press has to become its own move, once). Then both, one after the other, take the counter's stance (stretched to 5 s) before
    several enemies, in the boss with the face to him, away from him and in the air, and again and again while he attacks."""
    steps = into_room(role, args.bots)
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000}]
    game = lambda ms: {"do": "wait", "ms": ms, "game": True}
    tap = lambda b, ms=80, gap=20: {"do": "press", "button": b, "ms": ms, "gap_ms": gap, "game": True}
    mark = lambda label, acts: [{"do": "mana_full"}, {"do": "sorin", "label": "pre_" + label}, *acts, {"do": "sorin", "label": "post_" + label}]
    jump = [{"do": "hold", "button": "A"}, game(230)]
    steps += [{"do": "god"}, {"do": "sorin", "label": "on", "boxes": bool(args.sorin_boxes)}]
    if role == "host":
        for label, (keys, _, _) in AIR_ROUNDS.items():
            first = [{"do": "sorin", "focus": 5}, game(80)] if label == "air_form" else [{"do": "sorin", "bright": 5}, game(80)] if label == "air_ult" else []
            again = [tap(keys)] if label == "air_rise" else []  # refused: once in each jump
            if label == "air_b":
                first = [{"do": "sorin", "focus": 0}, game(80)]
            steps += mark(label, first + jump + [tap(keys)] + ([game(420)] + again if again else [])
                          + [{"do": "release", "button": "A"}, game(3200 if label == "air_ult" else 5200 if label == "air_blades" else 1700)])
        for name, keys in LATE_MOVES.items():
            for ms in LATE_AT:
                steps += mark(f"land_{name}_{ms}", [tap("A", 60), game(ms - 80), tap(keys), game(1700)])
        steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
        for after, (first, ms) in LATE_AFTER.items():
            near = after == "hit"
            for name, keys in LATE_MOVES.items():
                if name == after:
                    continue
                steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "track_enemy", "name": BOSS_CODE[1]}, game(200), {"do": "enemy_hold"},
                          {"do": "warp_enemy", "dx": -35 if near else -190, "dy": -20, **CH1_ROOM}]
                steps += ([NOT_TURNING] if near else []) + [{"do": "track_enemy", "name": ""}, game(400)]
                steps += mark(f"after_{after}_{name}", [tap(first, 60, 10), game(ms - 60), tap(keys), game(1700)])
                steps += [{"do": "enemy_hold", "on": False}]
    steps += [{"do": "sync", "name": "moves_done", "timeout_ms": 1500000}]
    # The counter
    down_b = [tap("Down+B", 100)]
    for who in ("host", "guest"):
        if role == who:
            steps += [{"do": "sorin", "counter_window": 5.0}]
            for enemy, (dx, dy) in AIR_ENEMIES.items():
                steps += [{"do": "track_enemy", "name": enemy, "hp": 5000}, {"do": "wait", "ms": 1200}, {"do": "warp_enemy", "dx": dx, "dy": dy, "face": True},
                          game(500), {"do": "god", "on": False}]
                steps += mark("kind_" + enemy, down_b + [game(5600)]) + [{"do": "god"}, game(300)]
            steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1000},
                      {"do": "sorin", "counter_window": 1.4}]
            for label, dx, dy, face in (("front", -20, -8, True), ("side_a", 40, -8, None), ("side_b", -40, -8, None), ("in_air", -20, -60, None)):
                steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "track_enemy", "name": BOSS_CODE[1]}, game(200), {"do": "enemy_hold"},
                          {"do": "warp_enemy", "dx": -190, "dy": -20, **CH1_ROOM}, {"do": "god", "on": False}, game(500), {"do": "meter", "label": "pre_" + label},
                          {"do": "sorin", "counter_window": 5.0 if label[:4] == "side" else 1.4}]  # there it is his next attack, not his touch
                # one of side_a and side_b is behind him: he looks to where the boss was before
                steps += mark(label, down_b + [game(120), {"do": "warp_enemy", "dx": dx, "dy": dy, "min_x": 3110, "face": False}, game(5600 if label[:4] == "side" else 2000)])
                steps += [{"do": "meter", "label": "post_" + label}, {"do": "god"}, {"do": "enemy_hold", "on": False}, game(600)]
            steps += [{"do": "sorin", "label": "pre_free", "counter_window": 2.4}]
            for _ in range(10):
                steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "warp_enemy", "dx": -70, "dy": -8, "min_x": 3110, "face": True}, {"do": "god", "on": False},
                          *down_b, game(2600), {"do": "god"}, game(1100)]
            steps += [{"do": "sorin", "label": "post_free", "counter_window": 0}, {"do": "track_enemy", "name": ""}]
        steps += [{"do": "sync", "name": who + "_done", "timeout_ms": 1500000}]
    return steps + [{"do": "state"}]


def sorin_air_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    host, text = next(iter(logs.items()))

    def part(t: str, label: str) -> str:
        return t.split(f"sorin pre_{label}:", 1)[1].split(f"sorin post_{label}:", 1)[0] if f"sorin pre_{label}:" in t else ""

    lines = dict(SORIN_LINE.findall(text))
    became = re.compile(r"sorin B is (\w+) after ([\d.]+) s, pressed (\w+) now (\w+)")
    for label, (_, what, want) in AIR_ROUNDS.items():
        got = {}
        for k in want:
            m = re.search(rf"\b{k} (-?\d+)", lines.get("post_" + label, ""))
            got[k] = int(m.group(1)) if m else -1
        moves = became.findall(part(text, label))
        fine = got == want and (not what or (len(moves) == 1 and moves[0][0] == what and moves[0][3] == "air"))
        out.append((fine, f"{host}: {label}: in the air ({got}, {moves})"))
    sink = [float(y) for y in re.findall(r"sorin ultimate at [\d.]+ s feet (-?[\d.]+) air", part(text, "air_ult"))]
    out.append((bool(sink) and max(sink) - min(sink) < 30, f"{host}: air_ult: he hangs in the air for it (moves {max(sink) - min(sink) if sink else -1:.0f} px in {len(sink)} steps)"))
    out.append((part(text, "air_rise").count("sorin B pressed") == 2, f"{host}: air_rise: the second one in the same jump was pressed and refused"))
    late = [(f"land_{n}_{ms}", n) for n in LATE_MOVES for ms in LATE_AT] + [(f"after_{a}_{n}", n) for a in LATE_AFTER for n in LATE_MOVES if a != n]
    lost, slow = [], []
    for label, want in late:
        moves = became.findall(part(text, label))
        moves = moves[1:] if label.startswith(("after_dash", "after_rise")) else moves
        if [m[0] for m in moves] != [want]:
            lost.append((label, moves))
        elif float(moves[0][1]) > 0.36:
            slow.append((label, moves[0][1]))
    out.append((not lost and not slow, f"{host}: late presses: {len(late) - len(lost)} of {len(late)} became their move, once; lost {lost} slow {slow}"))
    caught = re.compile(r"sorin counter caught damage (\d+) n (\d+) answer (\w+) flags (0x[0-9a-f]+) shield ([\d.]+)")
    came, turned = set(), []  # over both players: which enemy attacks, and from which side, is up to the game
    for name, t in logs.items():
        kinds = {}
        for enemy in AIR_ENEMIES:
            p = part(t, "kind_" + enemy)
            c = [x for x in caught.findall(p) if x[1] == "1"]
            kinds[enemy] = (c[0][3] if c else "nothing came")
            out.append(("sorin hurt" not in p.split("sorin counter whiff")[0].split("sorin counter caught")[0], f"{name}: {enemy}: no hit gets through the stance ({kinds[enemy]})"))
        came |= {(enemy, v) for enemy, v in kinds.items() if v != "nothing came"}
        meters = {}
        for label, row in SORIN_METER.findall(t):
            own = [m for m in METER_ROW.finditer(row) if m.group(2)]
            if own:
                meters[label] = int(own[0].group(4))
        for label in ("front", "side_a", "side_b", "in_air"):
            p = part(t, label)
            dealt = meters.get("post_" + label, 0) - meters.get("pre_" + label, 0)
            aims = re.findall(r"sorin counter aims (-?1) from (-?1), attacker (\w+) at (-?\d+)", p)
            if aims or label[:4] != "side":
                out.append((p.count("sorin counter strike") == 1 and dealt > 0, f"{name}: {label}: one answer, {dealt} damage, (aims, faced, attacker, at) = {aims}"))
        for m in re.finditer(r"sorin counter aims (-?1) from (-?1), attacker \w+ at (-?\d+)", t):
            if m.group(1) != m.group(2):
                turned.append((name, int(m.group(3)), "sorin landed" in t[m.end():].split("sorin B is", 1)[0]))
        hurts = [float(x) for x in re.findall(r"sorin hurt, HP \d+ -> \d+, ([\d.]+) s after a catch", t)]
        early = [x for x in hurts if x < 0.55]
        later = [float(x[4]) for x in caught.findall(t) if x[1] != "1"]
        free = part(t, "free").count("sorin counter strike")
        out.append((not early and free >= 3, f"{name}: never hurt from the catch to the end of the answer: {free} counters of the free boss, hurt {early}; "
                                             f"{len(later)} more hits turned away, {sum(x <= 0.35 for x in later)} of them later than v3.3.0 protected him"))
    out.append((len({e for e, _ in came}) >= 3, f"attacks of three enemies or more caught, by touch and otherwise: {sorted(came)}"))
    out.append((any(hit for _, _, hit in turned), f"turned to an attacker behind him and hit (who, how far, hit): {turned}"))
    return out


# ---- The counter's stance, the draws in the air and the aura on the screen ---------------------------

STANCE_ROUNDS = ("ground", "air", "catch", "catch_air", "skills", "draw", "perfect")


def sorin_stance_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """The real length of the stance: sorin_counter leaves a longer one in a room it used."""
    (must_be_bot_path(bot.user_data) / "mod_sorin_counter.toml").unlink(missing_ok=True)


def sorin_stance_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Two Sorins at the start of Ch1. The host runs, jumps and dashes awakened (the camera scrolls), then stands while the guest
    runs. At the held boss the host takes the counter's stance at its real length and lets it run out, on the ground and in the
    air, is hit in a longer one, and draws in the air, normal and perfect. The guest watches."""
    steps = into_room(role, args.bots)
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000}, {"do": "god"}, {"do": "sorin", "label": "on"}]
    game = lambda ms: {"do": "wait", "ms": ms, "game": True}
    tap = lambda b, ms=80: {"do": "press", "button": b, "ms": ms, "gap_ms": 20, "game": True}
    run = [{"do": "stick", "x": 1, "y": 0, "ms": 1800}, game(500), {"do": "stick", "x": -1, "y": 0, "ms": 1200}, game(300),
           tap("A", 300), game(700), tap("Right+B"), game(900)]
    if role == "host":
        steps += [{"do": "mana_full"}, {"do": "sorin", "focus": 5}, game(100), tap("B"), game(1200), {"do": "sorin", "label": "pre_run"}, *run,
                  {"do": "press", "button": "RS", "gap_ms": 1500}, *run, {"do": "sorin", "label": "post_run"}]  # RS: near, where the view scrolls
    steps += [{"do": "sync", "name": "host_ran", "timeout_ms": 240000}, {"do": "mana_full"}]
    if role != "host":
        steps += [{"do": "press", "button": "RS", "gap_ms": 1500}, {"do": "sorin", "label": "pre_run"}, *run, {"do": "sorin", "label": "post_run"}]
    steps += [{"do": "sync", "name": "guest_ran", "timeout_ms": 240000}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
              {"do": "fight_boss", "timeout_ms": 60000}, {"do": "sync", "name": "boss", "timeout_ms": 120000}]
    if role == "host":
        steps += [END_FORM, game(1500)]
        far = [{"do": "boss_hp_set", "frac": 1.0}, {"do": "mana_full"}, {"do": "track_enemy", "name": BOSS_CODE[1]}, game(200), {"do": "enemy_hold"}]
        near = [{"do": "warp_enemy", "dx": -20, "dy": -8, "min_x": 3110, "face": False}]
        jump = [{"do": "hold", "button": "A"}, game(200)]
        draw = lambda c: [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": c - 0.2}, *jump, {"do": "sorin", "charge": c},
                          {"do": "release", "button": "X"}, {"do": "release", "button": "A"}, game(1300)]
        away = lambda dx: [{"do": "warp_enemy", "dx": dx, "dy": -20, **CH1_ROOM}, {"do": "track_enemy", "name": ""}, game(600)]
        acts = {
            "ground": away(-190) + [tap("Down+B"), game(1500)],
            "air": away(-190) + jump + [tap("Down+B"), {"do": "release", "button": "A"}, game(1500)],
            "catch": [{"do": "sorin", "counter_window": 3.0}, {"do": "warp_enemy", "dx": -190, "dy": -20, **CH1_ROOM}, game(500),
                      {"do": "god", "on": False}, tap("Down+B"), game(500), *near, game(1800), {"do": "god"}],
            "catch_air": [{"do": "warp_enemy", "dx": -190, "dy": -20, **CH1_ROOM}, game(500), {"do": "god", "on": False}, *jump, tap("Down+B"),
                          {"do": "release", "button": "A"}, *near, game(1800), {"do": "god"}],
            # Y, the blades and the awakened form take the stance's place: it must stop catching at once
            "skills": away(-190) + [{"do": "sorin", "focus": 5}] + [s for b in ("Y", "Up+Y", "B") for s in (tap("Down+B"), game(500), tap(b), game(1900))] +
                      [END_FORM, game(1200)],
            "draw": [{"do": "sorin", "counter_window": 0}] + away(-80) + draw(0.85),
            "perfect": away(-80) + [{"do": "hold", "button": "A"}, game(80), {"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.56},
                                    {"do": "release", "button": "X"}, {"do": "release", "button": "A"}, game(1300)],
        }
        for label in STANCE_ROUNDS:
            steps += far + [{"do": "sorin", "label": "pre_" + label}, {"do": "meter", "label": "pre_" + label}, *acts[label],
                            {"do": "meter", "label": "post_" + label}, {"do": "sorin", "label": "post_" + label}, {"do": "enemy_hold", "on": False}, game(500)]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 900000}, {"do": "wait", "ms": 1000}, {"do": "state"}]


def sorin_stance_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    (host, text), (guest, seen) = list(logs.items())[:2]

    def part(t: str, label: str) -> str:
        return t.split(f"sorin pre_{label}:", 1)[1].split(f"sorin post_{label}:", 1)[0] if f"sorin pre_{label}:" in t else ""

    meters = {}
    for label, row in SORIN_METER.findall(text):
        own = [m for m in METER_ROW.finditer(row) if m.group(2)]
        if own:
            meters[label] = int(own[0].group(4))
    dealt = lambda label: meters.get("post_" + label, 0) - meters.get("pre_" + label, 0)
    held = r"sorin stance pose (\d+) shown ([\d.]+) s"
    for label, first, last in (("ground", 140, 142), ("air", 141, 143)):
        p = part(text, label)
        shown = re.findall(held, p)
        time = sum(float(s) for _, s in shown)
        out.append((bool(shown) and int(shown[0][0]) == first and abs(time - 0.50) < 0.04 and "sorin counter whiff" in p,
                    f"{host}: {label}: the stance shows as long as it catches, 0.50 s ({shown})"))
        out.append((f"stance of him lowered, pose {last}" in p, f"{host}: {label}: lowered at the end (143 landed = 142)")
                   if last == 142 else ("stance of him lowered" in p, f"{host}: {label}: lowered at the end"))
    for label in ("catch", "catch_air"):
        p = part(text, label)
        out.append((p.count("sorin counter strike") == 1 and "lowered" not in p and dealt(label) > 0, f"{host}: {label}: hit in the stance, answered, {dealt(label)} damage"))
    p = part(text, "skills")
    left = p.count("counter stance left for a skill")
    out.append((left == 3 and "sorin counter whiff" not in p, f"{host}: skills: Y, blades and the awakened form end the stance ({left} of 3)"))
    for label, pose in (("draw", 112), ("perfect", 136)):
        out.append((f"sorin body pose {pose} " in part(text, label) and dealt(label) > 0, f"{host}: {label} in the air: pose {pose}, {dealt(label)} damage"))
    got = [float(x) for x in re.findall(r"sorin stance of a friend ([\d.]+) s, pose 14[01]", seen)]
    ended = got.count(0.0)  # told that a skill took its place
    out.append((len(got) - ended == 7 and ended == 3, f"{guest}: sees all seven stances {got} and is told of the three that ended early"))
    p = re.split(r"sorin stance of a friend 0\.00 s", seen)[0]
    out.append((p.count("stance of a friend lowered") == 2, f"{guest}: sees the two that ran out lowered ({p.count('stance of a friend lowered')})"))
    off = re.compile(r"the old way was off by ([\d.]+) px, flame at his head ([\d.]+) units")
    for name, t in logs.items():
        v = [(float(a), float(b)) for a, b in off.findall(part(t, "run"))]
        out.append((bool(v) and max(b for _, b in v) <= 14.0, f"{name}: while running: old placement off by up to {max((a for a, _ in v), default=-1):.0f} px, "
                                                             f"flame at his head at most {max((b for _, b in v), default=-1):.1f} units off him"))
    return out


ULT_EFFECT = 11  # Fx::kUltimate in sorin_moves_fx.h
ULT_ROUNDS = ("dash", "late", "up", "air", "awaken", "tap", "earn", "bright_dash", "ult", "after", "held_y", "again", "leave", "safe")
ULT_SAFE = 6  # ultimates beside the boss while he is free to attack


def sorin_ultimate_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin at the held Ch1 boss: five diamonds awaken him, one B keeps the form, a perfect draw earns a
    bright diamond, five of them pay for the ultimate (started inside the boss, God Mode off, with buttons pressed
    during it), and the double press ends a second form. The guest watches."""
    steps = into_room(role, args.bots)
    if role == "host":
        at = len(BOOT)
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
        if args.sorin_sword:
            steps += [{"do": "set_equip", "char": 12, "slot": 0, "gid": 51 + args.sorin_sword}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}]
    steps += [{"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000}]
    game = lambda ms: {"do": "wait", "ms": ms, "game": True}
    if role == "host":
        plain_b = {"do": "press", "button": "B", "ms": 80, "gap_ms": 80, "game": True}
        slow = SORIN_CHARGE.get(args.sorin_sword, 1.0)
        perfect = [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": round(0.48 * slow, 3)},
                   {"do": "release", "button": "X"}, game(1500)]
        awaken = [{"do": "mana_full"}, {"do": "sorin", "focus": 5}, game(100), plain_b, game(900)]
        ult = [{"do": "mana_full"}, {"do": "sorin", "bright": 5}, game(100), plain_b, game(100), {"do": "god", "on": False}, game(200),
               {"do": "press", "button": "A", "ms": 80, "game": True},  # nothing he presses breaks it off
               {"do": "press", "button": "X", "ms": 80, "game": True},
               game(900), {"do": "god", "on": True}, game(1400)]
        side_b = {"do": "press", "button": "Right+B", "ms": 80, "gap_ms": 80, "game": True}
        ready = [{"do": "mana_full"}, {"do": "sorin", "focus": 5}, game(100)]
        rounds = {
            # with the diamonds for the form in hand: only B alone may start it
            "dash": (-110, ready + [side_b, game(900)]),
            "late": (-110, ready + [{"do": "hold", "button": "B"}, game(50), {"do": "hold", "button": "Right"}, game(150),
                                    {"do": "release", "button": "B"}, {"do": "release", "button": "Right"}, game(900)]),
            "up": (-110, ready + [{"do": "press", "button": "Up+B", "ms": 80, "gap_ms": 80, "game": True}, game(900)]),
            "air": (-110, ready + [{"do": "hold", "button": "A"}, game(200),
                                   {"do": "press", "button": "B", "ms": 80, "gap_ms": 80, "game": True},
                                   {"do": "release", "button": "A"}, game(1200), plain_b, plain_b, game(700)]),
            "bright_dash": (-110, awaken + [{"do": "mana_full"}, {"do": "sorin", "bright": 5}, game(100), side_b, game(900)]),
            "awaken": (-110, awaken),
            "tap": (-110, [plain_b, game(900)]),
            "earn": (-110, perfect),
            "ult": (-20, [{"do": "sorin", "bright": 0}, game(100)] + awaken + ult),  # none left from the round before
            "after": (-110, [plain_b, game(900)]),  # no diamonds left: nothing happens
            # Y held into the ultimate and let go in it: no charge is left over, and the next tap is a plain distant cut
            "held_y": (-20, awaken + [{"do": "mana_full"}, {"do": "sorin", "bright": 5}, game(100),
                                      {"do": "hold", "button": "Y"}, game(400), plain_b, game(1000),
                                      {"do": "release", "button": "Y"}, game(1800),
                                      {"do": "sorin", "label": "held_y_over"},
                                      {"do": "press", "button": "Y", "ms": 80, "gap_ms": 80, "game": True}, game(900)]),
            "again": (-110, awaken),
            "leave": (-110, [plain_b, plain_b, game(700)]),
            # God Mode is off only during each ultimate, so a hit there is either turned away or shows as damage taken
            "safe": (-20, [{"do": "enemy_hold", "on": False}] + ([{"do": "boss_hp_set", "frac": 1.0}] + awaken + ult) * ULT_SAFE),
        }
        steps += [{"do": "god"}, {"do": "sorin", "label": "on", "boxes": bool(args.sorin_boxes)},
                  {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
                  {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
        for label in ULT_ROUNDS:
            dx, acts = rounds[label]
            # tracked only for the warp: it runs the game at a quarter of its speed
            steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "track_enemy", "name": BOSS_CODE[1]}, game(300),
                      {"do": "enemy_hold"}, {"do": "warp_enemy", "dx": dx, "dy": -20, **CH1_ROOM},
                      {"do": "track_enemy", "name": ""}, game(400),
                      {"do": "sorin", "label": "pre_" + label}, {"do": "meter", "label": "pre_" + label}]
            steps += acts
            steps += [{"do": "meter", "label": "post_" + label}, {"do": "sorin", "label": "post_" + label},
                      {"do": "enemy_hold", "on": False}, game(200)]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 300000}, {"do": "state"}]


def sorin_ultimate_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    host, text = next(iter(logs.items()))
    lines = dict(SORIN_LINE.findall(text))
    meters = {}
    for label, row in SORIN_METER.findall(text):
        own = [m for m in METER_ROW.finditer(row) if m.group(2)]
        if own:
            meters[label] = (int(own[0].group(4)), int(own[0].group(6)))

    def count(label: str, name: str) -> int:
        m = re.search(rf"\b{name} (-?\d+)", lines.get("post_" + label, ""))
        return int(m.group(1)) if m else -1

    def want(label: str, what: str, **values: int) -> None:
        got = {k: count(label, k) for k in values}
        out.append((got == values, f"{host}: {label}: {what} ({got})"))

    want("dash", "a direction + B is the dash cut", dash=1, awakened=0, awake=0)
    want("late", "so is a direction 0.05 s after B", dash=1, awakened=0, awake=0)
    want("up", "Up + B is the rising cut", rises=1, dash=0, awakened=0, awake=0)
    want("air", "in the air too (and B twice ends it)", dash=0, awakened=1, awake=0)
    want("bright_dash", "awakened with five bright diamonds, a direction + B is still the dash cut", dash=1, ults=0, awake=1)
    want("awaken", "all five diamonds awaken him", awakened=1, awake=1, pips=0, bright=0)
    want("tap", "one B keeps the form", awake=1, ults=0)
    want("earn", "a perfect draw earns a bright diamond", perfect=1, bright=1, awake=1)
    want("ult", "one ultimate, all diamonds spent, the form is over", ults=1, bright=0, awake=0, draws=0)
    want("after", "without diamonds B does nothing", awake=0, ults=0, awakened=0)
    held = lines.get("held_y_over", "")
    out.append((" ults 1 " in held and " far 0 big 0 " in held, f"{host}: held_y: Y held into the ultimate gives no distant cut after it"))
    want("held_y", "and the next tap of Y is one plain distant cut", far=1, big=0)
    want("again", "he can awaken again", awake=1, awakened=1)
    want("leave", "B twice ends the form", awake=0, ults=0)
    a, b = meters.get("pre_ult"), meters.get("post_ult")
    dealt = (b[0] - a[0], b[1] - a[1]) if a and b else (0, 0)
    atk = re.search(r"sorin ultimate starts at .* atk ([\d.]+)", text)
    out.append((dealt[1] == 7 and dealt[0] > 0, f"{host}: ult: {dealt[0]} damage in {dealt[1]} of 7 hits, "
                                                f"ATK {atk.group(1) if atk else '?'}"))
    lost = re.findall(r"party=\[[^\]]*?\*[^\]]*?taken=(\d+)", text)
    turned = sum(map(int, re.findall(r"\] sorin [^\n]*? iframes (\d+)", text.split("sorin pre_safe", 1)[-1])))
    out.append((turned > 0 and bool(lost) and int(lost[-1]) == 0,
                f"{host}: safe: hits on him turned away: {turned}, HP lost: {lost[-1] if lost else '?'}"))
    out.append((text.count("sorin ultimate over") == 2 + ULT_SAFE and "sorin ultimate broken off" not in text,
                f"{host}: ult: ran to its end"))
    out.append(("sorin ultimate sound: his own" in text, f"{host}: ult: its own sound"))
    first = text.split("sorin post_ult", 1)[0]
    quiet = first.count("sorin ultimate keeps SE_HIT_SLASH")
    out.append((quiet == 7, f"{host}: ult: the game's hit sound is left out of its 7 hits ({quiet})"))
    for name, other in logs.items():
        if name != host:
            out.append((other.count(f"[test] sorin effect {ULT_EFFECT} received") == 2 + ULT_SAFE, f"{name}: saw every ultimate"))
    return out


# What he does with an enemy he took up: a swing, and draws charged while he still cuts.
RISE_AFTER = {"follow": [{"do": "wait", "ms": 220, "game": True}, {"do": "press", "button": "X", "ms": 80, "gap_ms": 60, "game": True}],
              "draw": [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.56}, {"do": "release", "button": "X"}],
              "far": [{"do": "hold", "button": "Y"}, {"do": "wait", "ms": 350, "game": True}, {"do": "release", "button": "Y"}],
              "far_big": [{"do": "hold", "button": "Y"}, {"do": "sorin", "charge": 0.9}, {"do": "release", "button": "Y"}]}
RISE_CLOSE = {"boss_in": -4, "boss_near": -20}  # inside the boss: the slide must not take him past it
RISE_BOSS = ("boss", "boss_b", "boss_c", *RISE_CLOSE, "awake")  # all three cuts have to land
RISE_LIFT = {"lift": ("ya_skl", -34, -4), "inside": ("ya_skl", -2, -4), "against": ("ya_skl", -18, -4), "follow": ("ya_skl", -34, -4),
             "draw": ("ya_skl", -34, -4), "far": ("ya_skl", -34, -4), "far_big": ("ya_skl", -34, -4), "guest": ("ya_skl", -34, -4), "pause": ("ya_skl", -34, -4), "stays": ("minoHD", -60, 10)}  # enemy, dx, dy
RISE_ROUNDS = ("plain", *RISE_BOSS[:3], *RISE_CLOSE, "swing", "jump", "air", "crouch", "awake")


def sorin_rise_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin does the rising cut (Up + B): at enemies that go up with him and one that does not (the guest
    stands by, then does it once himself), away from the boss (how high, how he comes down), at the boss, with a swing or a second jump out of it, crouching, awakened, in the air (there only once), and with the game standing still for 3 s while an enemy is up."""
    steps = into_room(role, args.bots)
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
    if role == "host":
        if args.sorin_sword:
            steps += [{"do": "set_equip", "char": 12, "slot": 0, "gid": 51 + args.sorin_sword}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}]
    steps += [{"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000}]
    game = lambda ms: {"do": "wait", "ms": ms, "game": True}
    tap = lambda b, ms=80: {"do": "press", "button": b, "ms": ms, "gap_ms": 60, "game": True}
    if role == "host":
        up = tap("Up+B")
        rounds = {
            "plain": (-190, [up, game(1500)]),
            **{k: (-35, [up, game(1500)]) for k in RISE_BOSS[:3]},
            **{k: (dx, [up, game(1500)]) for k, dx in RISE_CLOSE.items()},
            "swing": (-190, [up, game(200), tap("X"), game(1200)]),
            "jump": (-190, [up, game(350), tap("A"), game(1500)]),
            "air": (-190, [{"do": "hold", "button": "A"}, game(200), up, {"do": "release", "button": "A"}, game(300), up, game(1500)]),
            "crouch": (-190, [{"do": "hold", "button": "Down"}, game(300), {"do": "release", "button": "Down"}, up, game(1500)]),
            "awake": (-35, [{"do": "sorin", "focus": 5}, game(100), tap("B"), game(900), {"do": "mana_full"}, up, game(1500)]),
        }
    steps += [{"do": "sorin", "label": "on", "boxes": bool(args.sorin_boxes)}, {"do": "god"}]
    for label, (enemy, dx, dy) in RISE_LIFT.items():
        near = {"do": "warp_enemy", "dx": dx, "dy": dy}
        steps += [{"do": "track_enemy", "name": enemy, "hp": 5000}, {"do": "wait", "ms": 1500}, {**near, "dx": dx - 70},
                  {"do": "wait", "ms": 2000}, {"do": "enemy_hold", "now": True}, {"do": "wait", "ms": 500}, {"do": "sync", "name": label, "timeout_ms": 120000},
                  {"do": "log", "text": f"round {label} on"}]
        if role == ("guest" if label == "guest" else "host"):
            steps += [{"do": "mana_full"}, {**near, "face": True}, {"do": "sorin", "label": "pre_" + label},
                      {"do": "meter", "label": "pre_" + label}, tap("Up+B"),
                      *([game(260), {"do": "sorin", "label": "still", "freeze": 3.0}] if label == "pause" else RISE_AFTER.get(label, [])), game(1700),
                      {"do": "meter", "label": "post_" + label}, {"do": "sorin", "label": "post_" + label}]
        steps += [{"do": "sync", "name": label + "_done", "timeout_ms": 120000}, {"do": "log", "text": f"round {label} off"}, {"do": "enemy_hold", "on": False}]
    steps += [{"do": "track_enemy", "name": ""}]
    if role == "host":
        steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
                  {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
        for label in RISE_ROUNDS:
            dx, acts = rounds[label]
            steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "mana_full"}, {"do": "track_enemy", "name": BOSS_CODE[1]}, game(300),
                      {"do": "enemy_hold"}, {"do": "warp_enemy", "dx": dx, "dy": -20, "face": True, **CH1_ROOM}, NOT_TURNING,
                      {"do": "track_enemy", "name": ""}, game(500),
                      {"do": "sorin", "label": "pre_" + label}, {"do": "meter", "label": "pre_" + label}]
            steps += acts
            steps += [{"do": "meter", "label": "post_" + label}, {"do": "sorin", "label": "post_" + label},
                      {"do": "enemy_hold", "on": False}, game(200)]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 300000}, {"do": "state"}]


def rise_touches(text: str) -> bool:
    """Whether an attack box of the rising cut and a body box ever lay over each other: the boss's place in the log is not the
    middle of his body, so a bot sometimes cuts away from him."""
    bodies: list[tuple[float, ...]] = []
    for kind, *v in re.findall(r"(body|rise) box (?:of \S+|tick \d+): (-?\d+) (-?\d+) (-?\d+) (-?\d+)", text):
        x0, y0, x1, y1 = map(float, v)
        box = (min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1))
        if kind == "body":
            bodies = (bodies + [box])[-12:]
        elif any(box[0] < b[2] and b[0] < box[2] and box[1] < b[3] and b[1] < box[3] for b in bodies):
            return True
    return False


def sorin_rise_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    host, text = next(iter(logs.items()))
    lines, meters = dict(SORIN_LINE.findall(text)), {}
    for label, row in [m for log in reversed(logs.values()) for m in SORIN_METER.findall(log)]:
        own = [m for m in METER_ROW.finditer(row) if m.group(2)]
        if own:
            meters[label] = (int(own[0].group(4)), int(own[0].group(6)))
    part = {k: text.split(f"sorin pre_{k}:", 1)[-1].split(f"sorin post_{k}:", 1)[0] for k in RISE_ROUNDS}

    def want(label: str, what: str, **values: int) -> None:
        got = {}
        for k in values:
            m = re.search(rf"\b{k} (-?\d+)", lines.get("post_" + label, ""))
            got[k] = int(m.group(1)) if m else -1
        out.append((got == values, f"{host}: {label}: {what} ({got})"))

    def path(label: str) -> list[tuple[float, int, int, float]]:
        return [(float(t), int(s), int(st), float(y)) for t, s, st, y in
                re.findall(r"sorin rise ([\d.]+) s step (\d) state (\d+) feet (-?[\d.]+)", part[label])]

    want("plain", "one rising cut, nothing else", rises=1, dash=0, awakened=0)
    p = path("plain")
    if p:
        ground = p[0][3]
        cut = ground - min((y for _, s, _, y in p if s in (2, 3, 4)), default=ground)
        top = ground - min(y for *_, y in p)
        out.append((72 <= cut <= 100, f"{host}: plain: {cut:.0f} px up while he cuts (90 by the numbers), {top:.0f} px at the top"))
        fly = {st for _, s, st, _ in p if s == 3}
        out.append((bool(fly) and fly <= {11, 14, 16}, f"{host}: plain: he is in the game's jump while he flies: states {sorted(fly)}"))
        after = re.search(r"sorin body pose 139 .*?sorin body pose 0 game (\d+)", part["plain"], re.S)
        anim = after.group(1) if after else "none"
        out.append((anim in ("8", "9", "10", "11"), f"{host}: plain: after it the game's own air picture (animation {anim})"))
    else:
        out.append((False, f"{host}: plain: no path in the log"))
    m = re.search(r"sorin anim slot \d 139 played (\d+) of", part["plain"])
    ticks = int(m.group(1)) if m else -1
    out.append((19 <= ticks <= 22, f"{host}: plain: the move itself is over after {ticks} ticks (20 by the numbers)"))
    caught = re.compile(r"lift: (\w+) number (\d+) caught (here|by a friend) at [\d.]+ s, stood at \((-?\d+), (-?[\d.]+)\)")
    down = re.compile(r"lift: number (\d+) is down after ([\d.]+) s, top (\d+), at \((-?\d+), (-?[\d.]+)\)")
    for k, (enemy, *_) in RISE_LIFT.items():
        rows = {n: t.split(f"round {k} on", 1)[-1].split(f"round {k} off", 1)[0] for n, t in logs.items()}
        who = list(logs)[1 if k == "guest" else 0]
        a, b = meters.get("pre_" + k), meters.get("post_" + k)
        hits = b[1] - a[1] if a and b else -1
        if k == "pause":  # the damage meter starts over after such a stall
            hits = rows[who].count("sorin landed")
        c = [x for x in caught.findall(rows[who]) if x[0] == enemy and x[2] == "here"]
        if k == "stays":
            out.append((not c and hits > 0, f"{who}: {k}: the {enemy} is hit {hits} times and stays where it is"))
            continue
        out.append((hits >= 3, f"{who}: {k}: {hits} hits land"))
        if k in RISE_AFTER:  # it has to land on one that he took up, before that is down
            air = rows[who] if k == "far_big" else rows[who].split(" is down after", 1)[0]  # its charge is as long as the flight
            up = set(re.findall(r"sorin landed \d+ pose 139 .*? on (0x[0-9a-f]+)", air))
            more = [(d, p) for d, p, o in re.findall(r"sorin landed (\d+) pose (\d+) .*? on (0x[0-9a-f]+)", air) if p != "139" and o in up]
            out.append((bool(more) and (k == "follow" or any(p != "0" for _, p in more)),
                        f"{who}: {k}: it lands on the enemy he took up{'' if k == 'far_big' else ', in the air'} (damage, pose): {more}"))
        for name, t in rows.items():
            seen = [x for x in caught.findall(t) if c and x[:2] == c[0][:2] and x[2] == ("here" if name == who else "by a friend")]
            back = [x for x in down.findall(t) if c and x[0] == c[0][1]]
            same = bool(seen) and bool(back) and int(back[0][2]) >= 60 and all(abs(float(seen[0][n]) - float(back[0][n])) < 2 for n in (3, 4))
            out.append((same, f"{name}: {k}: it goes up and comes back to its place: {seen[:1]} {back[:1]}"))
    full = 0
    for k in RISE_BOSS:
        a, b = meters.get("pre_" + k), meters.get("post_" + k)
        dealt = (b[0] - a[0], b[1] - a[1]) if a and b else (0, 0)
        met = rise_touches(part[k])
        full += dealt[1] == 3 and dealt[0] > 0
        out.append((dealt[1] == 3 or not met, f"{host}: {k}: {dealt[0]} damage in {dealt[1]} of 3 hits" + ("" if met else " (its body was not where he cut)")))
    out.append((full >= len(RISE_BOSS) - 2, f"{host}: all three cuts hit the boss in {full} of {len(RISE_BOSS)} rounds"))
    for k in RISE_BOSS[:3]:
        want(k, "one rising cut", rises=1)
    want("swing", "a swing out of it", rises=1, swings=1)
    want("jump", "one rising cut", rises=1)
    q = path("jump")
    high = [max(r[0][3] - y for *_, y in r) if r else 0.0 for r in (p, q)]
    out.append((high[1] > high[0] + 4, f"{host}: jump: a second jump takes him higher: {high[1]:.0f} px, without it {high[0]:.0f} px"))
    want("air", "in the air too, but only once", rises=1, dash=0)
    want("crouch", "also right out of a crouch", rises=1)
    want("awake", "also in the awakened form", rises=1, awake=1, ults=0)
    total = len(RISE_LIFT) + len(RISE_ROUNDS) - 1  # one is the guest's own
    for name, other in logs.items():
        if name != host:
            seen = other.count(f"[test] sorin effect {ULT_EFFECT + 1} received")
            out.append((seen == total, f"{name}: saw all {total} rising cuts ({seen})"))
    return out


def sorin_ult_crush_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin starts his ultimate beside the Ch1 boss and the guest presses RT for a dual crush during it.
    If the crush takes him out of it before the lines open, his five bright diamonds come back and he stays
    awakened (ultimate::BreakOff); after the crush he can start it again."""
    steps = into_room(role, args.bots)
    if role == "host":
        at = len(BOOT)
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000},
              {"do": "god"}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, {"do": "mana_full"}]
    game = lambda ms: {"do": "wait", "ms": ms, "game": True}
    plain_b = {"do": "press", "button": "B", "ms": 80, "gap_ms": 80, "game": True}
    if role == "host":
        steps += [{"do": "sorin", "label": "on"}, {"do": "boss_hp_set", "frac": 1.0}, {"do": "enemy_hold"},
                  {"do": "warp_enemy", "dx": -60, "dy": -8, **CH1_ROOM}, game(400),
                  {"do": "sorin", "focus": 5}, game(100), plain_b, game(900),  # awakened
                  {"do": "sorin", "label": "pre_crush"}, {"do": "sync", "name": "ult", "timeout_ms": 120000},
                  {"do": "mana_full"}, {"do": "sorin", "bright": 5}, game(100), plain_b, game(150),
                  # a crush needs both players: he answers the guest's call from inside his ultimate
                  {"do": "press", "button": "RT", "ms": 100, "gap_ms": 200, "count": 4, "game": True},
                  {"do": "wait", "ms": 17000},  # the crush is over, also in slow copies
                  {"do": "sorin", "label": "after_crush"}, {"do": "mana_full"}, game(300), plain_b, game(2600),
                  {"do": "sorin", "label": "again"}]
    else:
        steps += [{"do": "sync", "name": "ult", "timeout_ms": 120000}, game(500),  # he is in the flurry by now
                  {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100}, {"do": "wait", "ms": 20000}]
    # Control: the same call and answer outside the ultimate must start a crush here.
    steps += [{"do": "wait", "ms": 4000}, {"do": "sync", "name": "control", "timeout_ms": 120000}, {"do": "mana_full"},
              {"do": "log", "text": "crush control"}, {"do": "wait", "ms": 1500 if role == "host" else 600},
              {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100}, {"do": "wait", "ms": 9000}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 300000}, {"do": "state"}]


def sorin_ult_crush_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    host, text = next(iter(logs.items()))
    lines = dict(SORIN_LINE.findall(text))
    part = text.split("sorin pre_crush:", 1)[-1].split("sorin after_crush:", 1)[0]
    broken = re.search(r"sorin ultimate broken off at ([\d.]+) s back (\d)", part)
    after, again = lines.get("after_crush", ""), lines.get("again", "")
    out = [("sorin ultimate starts" in part, f"{host}: the ultimate started before the crush")]
    crush = r"sorin crush \S+: characters"
    out.append((bool(re.search(crush, text.split("crush control", 1)[-1])), f"{host}: control: outside the ultimate the same presses start a crush"))
    out.append((True, f"{host}: for reading: crushes started in the ultimate part: {len(re.findall(crush, part))}"))
    if not broken:
        # the game may not pull a player in his ultimate into a crush: then it simply runs to its end
        out.append(("sorin ultimate over" in part, f"{host}: the crush did not take him out of it, and it ran to its end"))
        return out
    t, back = float(broken.group(1)), broken.group(2) == "1"
    out.append((back == (t < 1.75), f"{host}: taken out at {t:.2f} s; diamonds back: {back} (only before the burst at 1.75 s)"))
    if back:
        out.append((" bright 5 " in after and " awake 1 " in after, f"{host}: after the crush still awakened with 5 bright diamonds ({after[:160]})"))
        out.append((" ults 1 " in again, f"{host}: and the ultimate starts again ({again[:120]})"))
    return out


STATS_CRUSHES = [(f"crush_{who}{k}", who) for who in ("guest", "host") for k in range(3)]


def sorin_stats_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The end-of-stage numbers against the boss's real HP: the host's Sorin swings, draws and dive kicks the Ch1
    boss alone, then both players crush it, once started by each of them. sorin_stats_hurt (God Mode off): only
    damage taken, two hits of 30 HP and whatever the boss does to them."""
    hurt = args.scenario == "sorin_stats_hurt"
    steps = into_room(role, args.bots or 2)
    steps[len(BOOT):len(BOOT)] = [{"do": "roster", "select": 12 if role == "host" else 2}, {"do": "wait", "ms": 1500}]
    if role == "host":
        steps += [{"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "in", "timeout_ms": 120000}]
    if hurt:
        steps += [{"do": "hp", "delta": -30}, {"do": "wait", "ms": 1500}, {"do": "hp", "delta": -30}, {"do": "wait", "ms": 1500}]
    steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
    if hurt:
        for _ in range(3):
            steps += [{"do": "warp_enemy", "dx": -20, "dy": -8}, {"do": "wait", "ms": 4000}]
        return steps + [{"do": "meter", "label": "hurt"}, {"do": "sync", "name": "end", "timeout_ms": 120000}, {"do": "state"}]
    if role == "host":
        steps += [{"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 2500}]
    return steps + sorin_stats_moves(role) + [{"do": "sync", "name": "end", "timeout_ms": 120000}, {"do": "state"}]


def sorin_stats_moves(role: str, crushes: bool = True) -> list[dict]:
    steps = []
    looks = lambda label: [{"do": "sync", "name": label, "timeout_ms": 240000}, {"do": "wait", "ms": 1500},
                           {"do": "boss_bar", "label": label}, {"do": "meter", "label": label},
                           {"do": "sync", "name": label + "_seen", "timeout_ms": 120000}]
    for label, dx, acts in STATS_MOVES:
        steps += looks("pre_" + label)
        if role == "host":
            steps += [{"do": "enemy_hold"}, {"do": "warp_enemy", "dx": dx, "dy": -20, "min_x": 3110, "face": True},
                      {"do": "wait", "ms": 900}] + acts + [{"do": "wait", "ms": 3500}, {"do": "enemy_hold", "on": False}]
        steps += looks("post_" + label)
    for label, first in STATS_CRUSHES if crushes else ():  # the two don't always connect, so each side starts it a few times
        # Full HP each time: at half his HP he can't be hurt, and then he breaks the floor.
        steps += [{"do": "boss_hp_set", "frac": 1.0}] + looks("pre_" + label)
        steps += [{"do": "enemy_hold"}, {"do": "sync", "name": label + "_held", "timeout_ms": 120000},
                  {"do": "warp_enemy", "dx": -100 if role == "host" else -88, "dy": -8, "min_x": 3110},
                  {"do": "wait", "ms": 3500 if role == first else 4500},
                  {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
                  {"do": "wait", "ms": 16000 if role == first else 15000}, {"do": "enemy_hold", "on": False}]
        steps += looks("post_" + label)
    return steps


def sorin_stats_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    names = list(logs)
    hurt = args.scenario == "sorin_stats_hurt"
    crushes = args.scenario == "sorin_stats"
    for name in names:
        text = logs[name]
        if hurt:
            lost = sum(float(a) - float(b) for a, b in re.findall(r"\[test\] run_stats hp (\d+) -> (\d+)", text) if float(a) > float(b))
            taken = re.findall(r"party=.*?\[\w+\* deaths=\d+ taken=(\d+)", text)
            out.append((bool(taken) and int(taken[-1]) >= 60 and abs(int(taken[-1]) - lost) <= 2,
                        f"{name}: damage taken {taken[-1] if taken else '-'} (HP lost {lost:.0f}, two hits of 30 among it)"))
            continue
        hp = {m[0]: float(m[1]) for m in re.findall(r"\[test\] boss_bar (\w+): .*? hp=([\d.]+)", text)}
        mine = {m[0]: float(m[1]) for m in re.findall(r"\[test\] meter (\w+): .*?\[\w+\* boss=([\d.]+)", text)}
        for label in [m[0] for m in STATS_MOVES] + [c[0] for c in STATS_CRUSHES if crushes]:
            pre, post = "pre_" + label, "post_" + label
            if not all(k in d for k in (pre, post) for d in (hp, mine)):
                out.append((False, f"{name}: {label}: not measured"))
                continue
            lost, got = hp[pre] - hp[post], mine[post] - mine[pre]
            share = 0.5 if label.startswith("crush") else float(name == names[0])
            if label.startswith("crush"):
                part = text[text.rfind(f"boss_bar {pre}:"):text.rfind(f"boss_bar {post}:")]
                if lost <= 0 and not SORIN_CRUSH.search(part):
                    continue  # the two did not connect: no crush started
            out.append((lost > 0 and abs(got - lost * share) <= max(2.0, 0.02 * lost),
                        f"{name}: {label}: the boss lost {lost:.0f} HP, this player is credited {got:.0f} (want {lost * share:.0f})"))
        if not crushes:
            continue
        # The first of the pair started it, and only that player's game applies the damage.
        owners = {m[0] for m in SORIN_CRUSH.findall(text)}
        out.append((owners == {"2", "12"}, f"{name}: crushes started by characters {sorted(owners)} (want both, 12 = Sorin)"))
    return out


SORIN_DIVE = re.compile(r"\[test\] sorin dive slot 0 (\w+) after ([\d.]+) s, fell (-?\d+), covered (\d+) steps, then state (\d+)")


def sorin_dive_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    host = next(iter(logs))
    parts = {p.partition("\n")[0].split()[0]: p for p in logs[host].split("sorin dives ")[1:]}
    for label, _, _ in SORIN_DIVES:
        part = parts.get(label, "")
        dives = SORIN_DIVE.findall(part)
        kinds = [d[0] for d in dives]
        out.append((bool(dives) and all(int(d[3]) == 0 for d in dives),
                    f"{host}: {label}: {len(dives)} dive(s) {kinds}, none hidden behind a pose of his"))
        out.append((bool(dives) and all(float(d[1]) < 1.5 for d in dives), f"{host}: {label}: he never hangs in the air"))
        if label not in ("miss", "dash_in", "dash_out"):
            out.append(("bounced" in kinds, f"{host}: {label}: he bounces off the boss"))
    lines = dict(SORIN_LINE.findall(logs[host]))
    n = re.search(r"draws (\d+) perfect (\d+)", lines.get("post_let_go", ""))
    out.append((bool(n) and sum(map(int, n.groups())) == 1, f"{host}: let_go: the draw comes out once, after the kick"))
    hits = re.findall(r"sorin landed \d+ pose (\d+) game (\d+) boxes (\d+)", parts.get("slide", ""))
    slides = sum(1 for _, game, boxes in hits if boxes == "0" and game in ("22", "23"))  # no box of his draw: the slide's own
    out.append((slides == 1 and any(pose == "114" and boxes != "0" for pose, _, boxes in hits),
                f"{host}: slide: it hits once ({slides}), and the draw in it hits too (pose, game, boxes: {hits})"))
    want = [d[0] for d in SORIN_DIVE.findall(logs[host])]
    for name, text in list(logs.items())[1:]:
        got = [d[0] for d in SORIN_DIVE.findall(text)]
        out.append((bool(want) and got == want, f"{name}: sees the same kicks ({got}, want {want})"))
    for name, text in logs.items():
        flips = [int(m.group(3)) for m in SORIN_ANIM.finditer(text) if m.group(2) == "135"]
        out.append((bool(flips), f"{name}: he flips off the target (animation 135, ticks shown {flips})"))
    return out


SORIN_LINE = re.compile(r"\[test\] sorin (\w+): (.*)")
SORIN_METER = re.compile(r"\[test\] meter (\w+): (.*)")


SORIN_LOOKS = 17  # kSwords in sorin_moves_core.h


def sorin_colours_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin shows a perfect draw in the colours of every sword, then the blades and the
    awakened form in a few of them. For screenshots of both windows; the guest checks what arrives."""
    steps = into_room(role, args.bots)
    if args.sorin == "all" or (role == "host" and args.sorin == "host"):
        at = len(BOOT)
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "start", "timeout_ms": 120000}]
    if role == "host":
        steps += [{"do": "stick", "x": 1, "y": 0, "ms": 100}]
        for look in range(SORIN_LOOKS):
            steps += [{"do": "sorin", "look": look, "label": f"look_{look}"}, {"do": "wait", "ms": 200},
                      {"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.56}, {"do": "release", "button": "X"},
                      {"do": "wait", "ms": 1300}]
        # A perfect draw while crouching and in the air: is the shine at his sheath there too?
        steps += [{"do": "sorin", "look": 5, "label": "low"}, {"do": "hold", "button": "Down"}, {"do": "wait", "ms": 400},
                  {"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.56}, {"do": "release", "button": "X"},
                  {"do": "wait", "ms": 1200}, {"do": "release", "button": "Down"}, {"do": "wait", "ms": 500},
                  {"do": "sorin", "label": "air"}, {"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.4},
                  {"do": "press", "button": "A", "ms": 100}, {"do": "sorin", "charge": 0.56},
                  {"do": "release", "button": "X"}, {"do": "wait", "ms": 1500}]
        for look in (3, 9, 13, 14):
            steps += [{"do": "sorin", "look": look, "focus": 5, "label": f"lasting_{look}"},
                      {"do": "press", "button": "Up+Y", "ms": 200, "gap_ms": 900},
                      {"do": "press", "button": "B", "ms": 200, "gap_ms": 2600},
                      END_FORM, {"do": "wait", "ms": 6000}]
        # The taunt: long enough for two dances, then a skill breaks it off.
        steps += [{"do": "sorin", "label": "taunt"}, {"do": "stick", "x": 0, "y": 1}, {"do": "wait", "ms": 5500},
                  {"do": "press", "button": "Y", "ms": 200, "gap_ms": 700}, {"do": "sorin", "label": "taunt_cut"},
                  {"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 1500}]
        # Awakened: the taunt, then back to his awakened stance.
        steps += [{"do": "sorin", "focus": 5, "label": "awake_taunt"}, {"do": "press", "button": "B", "ms": 200, "gap_ms": 2600},
                  {"do": "stick", "x": 0, "y": 1}, {"do": "wait", "ms": 3500}, {"do": "stick", "x": 0, "y": 0},
                  {"do": "wait", "ms": 2500}, {"do": "sorin", "label": "awake_after"},
                  END_FORM, {"do": "wait", "ms": 2500}]
        steps += [{"do": "sorin", "look": -1, "label": "look_off"}]
    if args.sorin == "all":  # both at once, the guest a moment longer
        steps += [{"do": "sync", "name": "taunt_all", "timeout_ms": 240000}, {"do": "log", "text": "both taunt"},
                  {"do": "stick", "x": 0, "y": 1}, {"do": "wait", "ms": 4000 if role == "host" else 5500},
                  {"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 3500 if role == "host" else 2000},
                  {"do": "log", "text": "both taunts over"}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 240000}, {"do": "state"}]


def sorin_colours_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in list(logs.items())[1:]:
        got = [int(n) for n in re.findall(r"sorin effect 1 received, look (\d+)", text)][:SORIN_LOOKS]
        out.append((got == list(range(SORIN_LOOKS)), f"{name}: every sword's colours arrived in order ({got})"))
    for name, text in logs.items():
        own = len(re.findall(r"sorin perfect sound: his own", text))
        out.append((own >= SORIN_LOOKS and "perfect sound: the game's" not in text,
                    f"{name}: perfect draws play their own sound ({own} times)"))
    for n, (name, text) in enumerate(logs.items()):
        who = "a friend" if n else "him"
        times = text.count(f"sorin ghost dances for {who}")
        out.append((times >= 1, f"{name}: the taunt's ghost dances for {who} ({times} time(s))"))
        palm = [int(m.group(7)) for m in SORIN_ANIM.finditer(text) if m.group(2) == "145" and int(m.group(3)) >= 60]
        out.append((124 in palm, f"{name}: his hand goes to his face when he taunts (then animation {palm})"))
    return out


TAUNT_ROUNDS = {  # what the host does; Up is held first
    "long": [{"do": "wait", "ms": 5000}, {"do": "stick", "x": 0, "y": 0}],
    "early": [{"do": "wait", "ms": 520}, {"do": "stick", "x": 0, "y": 0}],
    "run": [{"do": "wait", "ms": 2500}, {"do": "stick", "x": 1, "y": 0, "ms": 500}, {"do": "stick", "x": 0, "y": 0}],
    "draw": [{"do": "wait", "ms": 2500}, {"do": "stick", "x": 0, "y": 0}, {"do": "hold", "button": "X"}, {"do": "wait", "ms": 900},
             {"do": "release", "button": "X"}],
    "awake": [{"do": "wait", "ms": 2500}, {"do": "stick", "x": 0, "y": 0}],
}


def sorin_taunt_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin taunts: held, let go on the way up, run out of, a charge out of it, awakened."""
    steps = into_room(role, args.bots)
    at = len(BOOT)
    if role == "host":
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000}, {"do": "press", "button": "RS", "gap_ms": 1500}]  # camera zoom, for screenshots
    for label, acts in TAUNT_ROUNDS.items():
        steps += [{"do": "sync", "name": label, "timeout_ms": 120000}, {"do": "log", "text": f"round {label} on"}]
        if role == "host":
            if label == "awake":
                steps += [{"do": "sorin", "focus": 5, "label": "awake"}, {"do": "press", "button": "B", "ms": 200, "gap_ms": 2600}]
            steps += [{"do": "stick", "x": 0, "y": 1}, *acts, {"do": "wait", "ms": 2000}]
        steps += [{"do": "sync", "name": label + "_done", "timeout_ms": 120000}, {"do": "wait", "ms": 500},
                  {"do": "log", "text": f"round {label} off"}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 240000}, {"do": "state"}]


def sorin_taunt_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for n, (name, text) in enumerate(logs.items()):
        for label in TAUNT_ROUNDS:
            part = text.partition(f"round {label} on")[2].partition(f"round {label} off")[0]
            seen = [(int(m.group(2)), int(m.group(3)), int(m.group(7))) for m in SORIN_ANIM.finditer(part)]
            up = [(t, then) for a, t, then in seen if a == 145]
            down = [(t, then) for a, t, then in seen if a == 146]
            if label == "early":
                good = len(up) == 1 and up[0][0] < 25 and up[0][1] == 146 and len(down) == 1
            else:
                good = len(up) == 1 and up[0][0] >= 62 and up[0][1] == 124
                if label in ("long", "awake"):  # nothing else ends it: the hand comes all the way down
                    good = good and len(down) == 1 and down[0][0] >= 14
            out.append((good, f"{name}, {label}: hand up (ticks, then) {up}, hand down {down}"))
        who = "a friend" if n else "him"
        out.append((f"sorin ghost dances for {who}" in text, f"{name}: the ghost dances for {who}"))
        out.append((f"sorin club music for {who}" in text, f"{name}: its music plays for {who}"))
    return out


def sorin_moves_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    host = next(iter(logs))
    lines = dict(SORIN_LINE.findall(logs[host]))
    meters = {}
    for label, text in SORIN_METER.findall(logs[host]):
        own = [m for m in METER_ROW.finditer(text) if m.group(2)]
        if own:
            meters[label] = (int(own[0].group(4)), int(own[0].group(6)), int(own[0].group(4)) - int(own[0].group(3)))
    for label, _, _, counter, effect in SORIN_MOVES:
        text = lines.get("post_" + label, "")
        atk = re.search(r"atk ([\d.]+)", text)
        before, after = meters.get("pre_" + label), meters.get("post_" + label)
        dealt = (after[0] - before[0], after[1] - before[1]) if before and after else None
        info = (f"{label}: damage {dealt[0]} in {dealt[1]} hit(s)" if dealt else f"{label}: no meter lines")
        info += f", ATK {atk.group(1)}" if atk else ""
        if counter:
            n = re.search(rf"\b{counter} (\d+)", text)
            out.append((bool(n) and int(n.group(1)) == {"chain": 3, "air": 2}.get(label, 1), f"{host}: {label} used ({text[:110]})"))
        else:
            n = re.search(r"draws (\d+) perfect (\d+)", text)
            out.append((bool(n) and n.groups() == ("0", "0"), f"{host}: {label} is only the game's swing"))
        if label != "awaken":
            out.append((bool(dealt) and dealt[0] > 0, f"{host}: {info}"))
            if label in SORIN_HITS:
                # something else that walked into the skill counts too, so then only the lower limit is known
                others = bool(dealt) and after[2] > before[2]
                most = SORIN_HITS[label] + SORIN_PRESSES.get(label, 0)
                out.append((bool(dealt) and SORIN_HITS[label] <= dealt[1] and (others or dealt[1] <= most),
                            f"{host}: {label} hits {SORIN_HITS[label]} time(s), plus at most the swing before it"
                            f"{' (another enemy was hit too)' if others else ''}"))
            n = re.search(r"sparks (\d+)", text)
            out.append((bool(n) and int(n.group(1)) > 0, f"{host}: {label} threw sparks where it hit"))
        for name, other in logs.items():
            if name != host and effect is not None:
                out.append((f"[test] sorin effect {effect} received" in other,
                            f"{name}: saw effect {effect} ({label})"))
    if args.sorin != "none":
        for name, text in logs.items():
            o = args.sorin_outfit
            got = [int(r) for r in re.findall(r"\[test\] sorin row slot 0 = (\d+)", text)]
            want = [o, o + 16, o]
            out.append((got[-3:] == want, f"{name}: awakened colours on and off again (rows {got}, want {want})"))
    return out


SORIN_BODY = re.compile(r"\[test\] sorin (?:body pose (\d+) game (\d+) box (-?\d+) (-?\d+) (-?\d+) (-?\d+)|stance (\w+))")
SORIN_ANIM = re.compile(r"\[test\] sorin anim slot (-?\d+) (\d+) played (\d+) of (\d+) ticks, (\d+) of (\d+) steps, then (\d+)")
# His one-shot animations that a tour through every move must play to the end (anything may cut into the others).
SORIN_WHOLE = (107, 108, 109, 110, 112, 114, 117, 118, 119, 120, 121, 123, 130, 132, 133, 134, 136, 137)


def sorin_tour() -> list[tuple[str, list[dict]]]:
    """Every stance and every move of his once, nothing cut short."""
    def hold(charge: float, after: int = 1800) -> list[dict]:
        return [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": charge}, {"do": "release", "button": "X"},
                {"do": "wait", "ms": after}]

    def tap(button: str, after: int = 1800, ms: int = 120) -> list[dict]:
        return [{"do": "press", "button": button, "ms": ms}, {"do": "wait", "ms": after}]
    low = [{"do": "hold", "button": "Down"}, {"do": "wait", "ms": 900}]
    up = [{"do": "release", "button": "Down"}, {"do": "wait", "ms": 900}]
    jump = [{"do": "press", "button": "A", "ms": 350}]
    return [("stand", [{"do": "wait", "ms": 2500}]),
            ("run", [{"do": "stick", "x": 1, "y": 0, "ms": 1100}, {"do": "wait", "ms": 700}]),
            ("jump", jump + [{"do": "wait", "ms": 1500}]),
            ("double_jump", jump + [{"do": "wait", "ms": 60}] + jump + [{"do": "wait", "ms": 1500}]),
            ("backdash", tap("LB")),
            ("crouch", low + up),
            ("hold_up", [{"do": "stick", "x": 0, "y": 1, "ms": 5000}, {"do": "wait", "ms": 1200}]),
            ("taunt_blades", [{"do": "stick", "x": 0, "y": 1}, {"do": "wait", "ms": 2500}] + tap("Y") + tap("Y") +
             [{"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 1200}]),
            ("slide", low + tap("A") + up),
            ("swing", tap("X")), ("swing_low", low + tap("X") + up), ("swing_air", jump + tap("X")),
            ("charge", hold(2.0)), ("chain", hold(0.8, 500) * 3 + [{"do": "wait", "ms": 1200}]),
            ("perfect", hold(0.57, 2500) * 2),
            ("charge_low", low + hold(1.5) + up),
            ("perfect_low", low + hold(0.57, 2500) + up),
            ("draw_air", [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.8}] + jump +
             [{"do": "release", "button": "X"}, {"do": "wait", "ms": 1800}]),
            ("perfect_air", ([{"do": "hold", "button": "A"}, {"do": "wait", "ms": 80}, {"do": "hold", "button": "X"},
                              {"do": "sorin", "charge": 0.56}, {"do": "release", "button": "X"}, {"do": "wait", "ms": 200},
                              {"do": "release", "button": "A"}, {"do": "wait", "ms": 1800}]) * 2),
            ("far", tap("Y") * 2), ("far_big", [{"do": "hold", "button": "Y"}, {"do": "sorin", "charge": 0.9}, {"do": "release", "button": "Y"}, {"do": "wait", "ms": 1800}]), ("dash", tap("Right+B") + tap("Right+B")),
            ("blades", tap("Up+Y") + tap("Up+Y")),
            ("awake", [{"do": "sorin", "focus": 5}, {"do": "wait", "ms": 200}] + tap("B", 2500) + hold(0.48, 2500) +
             [{"do": "stick", "x": 0, "y": 1}, {"do": "wait", "ms": 2500}, {"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 1500}] +
             [END_FORM, {"do": "wait", "ms": 1500}]),
            ("hurt", [{"do": "hp", "delta": -30}, {"do": "wait", "ms": 1800}])]


def sorin_body_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Sorin alone in Ch1's empty first room: his whole tour. The exe logs the box he can be hit in and how much
    of each animation was played."""
    steps = list(BOOT) + [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500},
                          {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                          {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
                          {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                          {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
                          {"do": "press", "button": "RS", "gap_ms": 1500},
                          {"do": "sorin", "label": "on", "boxes": bool(args.sorin_boxes)}]
    for name, acts in sorin_tour():
        steps += [{"do": "log", "text": f"sorin stance {name}"}] + acts
    return steps + [{"do": "log", "text": "sorin stance end"}, {"do": "state"}]


def sorin_charge_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Sorin alone in Ch1 with a Yamato: he charges a draw while he runs and must run on, taps attack while he runs,
    enters the Yamato's quarter circle + attack out of a run, and gets MP back for a perfect draw."""
    look = lambda label: [{"do": "sorin", "label": label}]
    steps = list(BOOT) + [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500},
                          {"do": "set_equip", "char": 12, "slot": 0, "gid": 291},
                          {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                          {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
                          {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                          {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}]
    stick = lambda x, y, ms: [{"do": "stick", "x": x, "y": y}, {"do": "wait", "ms": ms}]
    run, stop = stick(1, 0, 700), stick(0, 0, 1200)
    back = [{"do": "stick", "x": -1, "y": 0, "ms": 1100}, {"do": "wait", "ms": 900}]
    draw = [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.56}]
    steps += run + look("pre_run_draw") + [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": 0.7}] + look("held_run_draw") + \
        [{"do": "release", "button": "X"}, {"do": "wait", "ms": 200}] + stop + look("post_run_draw") + back
    steps += run + look("pre_run_tap") + [{"do": "press", "button": "X", "ms": 80}, {"do": "wait", "ms": 700}] + look("post_run_tap") + stop + back
    steps += run + look("pre_motion") + stick(0, -1, 70) + stick(1, -1, 70) + stick(1, 0, 90) + \
        [{"do": "press", "button": "X", "ms": 80}, {"do": "wait", "ms": 900}] + stop + look("post_motion")
    # The ways a charge used to stop him.
    steps += back + stop
    hold = lambda label, before, after: before + [{"do": "hold", "button": "X"}] + after + look("pre_" + label) + \
        [{"do": "sorin", "charge": 0.7}] + look("held_" + label) + [{"do": "release", "button": "X"}, {"do": "wait", "ms": 200}] + \
        stop + look("post_" + label)
    steps += hold("stand", [], [{"do": "wait", "ms": 70}] + stick(1, 0, 180))
    steps += hold("turn", stick(1, 0, 500) + stick(-1, 0, 50), [])
    steps += hold("landing", stick(1, 0, 300) + [{"do": "press", "button": "A", "ms": 60}, {"do": "wait", "ms": 900}], []) + back + stop
    steps += look("pre_stand_tap") + probe("stand_tap", [{"do": "press", "button": "X", "ms": 80}]) + look("post_stand_tap")
    steps += look("pre_tap_y") + [{"do": "press", "button": "Y", "ms": 80}, {"do": "wait", "ms": 300}] + look("post_tap_y") + \
        [{"do": "wait", "ms": 1200}] + draw + look("pre_perfect") + \
        [{"do": "release", "button": "X"}, {"do": "wait", "ms": 250}] + look("post_perfect")
    # Behind an open grimoire his buttons are the book's: back (B) and Y do nothing. The two B at the end close it again.
    steps += [{"do": "wait", "ms": 800}] + look("pre_book") + [{"do": "open_book"}, {"do": "wait", "ms": 1500}]
    # X opens the saved loadouts there; it is held long enough for a draw.
    for button, ms in (("X", 900), ("A", 80), ("Y", 80), ("RB", 80), ("Right+B", 80), ("B", 80)):
        steps += [{"do": "press", "button": button, "ms": ms}, {"do": "wait", "ms": 1200}]
        if button == "X":  # the bot's pad doesn't reach the mod's own page
            steps += [{"do": "menu_page", "close": True, "label": "loadouts"}, {"do": "wait", "ms": 500}]
    steps += look("post_book") + [{"do": "press", "button": "Right+B", "ms": 80}, {"do": "wait", "ms": 1500}] + look("post_book_dash") + back
    # Y held while he runs (its hits on the boss: sorin_moves)
    steps += [{"do": "wait", "ms": 800}] + back + run + look("pre_run_far") + [{"do": "hold", "button": "Y"}, {"do": "sorin", "charge": 0.9}] + \
        look("held_run_far") + [{"do": "release", "button": "Y"}, {"do": "wait", "ms": 200}] + stop + look("post_run_far")
    return steps + [{"do": "state"}]


def sorin_charge_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    name, text = next(iter(logs.items()))
    lines = dict(SORIN_LINE.findall(text))
    num = lambda label, what: float((re.search(what + r" (-?[\d.]+)", lines.get(label, "")) or [0, "nan"])[1])
    at = lambda label: float((re.search(r"player \((-?\d+)", lines.get(label, "")) or [0, "nan"])[1])
    moved, swings = at("held_run_draw") - at("pre_run_draw"), num("held_run_draw", "swings")
    out.append((moved >= 75 * 0.7 and swings == 0,  # a plain run covers about 90 a second
                f"{name}: ran on {moved:.0f} units in 0.7 s of charging, {swings:.0f} swing(s)"))
    out.append((num("post_run_draw", "draws") + num("post_run_draw", "perfect") == 1, f"{name}: released the draw"))
    out.append((num("post_run_tap", "swings") == 1, f"{name}: a tap while running swings {num('post_run_tap', 'swings'):.0f} time(s)"))
    part = text[text.find("sorin pre_motion:"):text.find("sorin post_motion:")]
    pressed = re.findall(r"sorin attack pressed: (.*)", part)
    out.append(("state 37 " in part, f"{name}: quarter circle + attack out of a run gives the Yamato's special ({pressed})"))
    for label, what in (("stand", "from standing"), ("turn", "in a turn"), ("landing", "after a landing")):
        moved = abs(at("held_" + label) - at("pre_" + label))
        out.append((moved >= 30 and num("post_" + label, "draws") + num("post_" + label, "perfect") == 1,
                    f"{name}: attack held {what}: {moved:.0f} units while he charges, then the draw"))
    out.append(("sorin swing cut" in text, f"{name}: held on and pushed the stick, he breaks off the swing he began standing"))
    out.append((num("post_stand_tap", "swings") == 1, f"{name}: a tap while standing swings {num('post_stand_tap', 'swings'):.0f} time(s)"))
    gain = num("post_perfect", "mp") - num("pre_perfect", "mp")
    out.append((num("post_perfect", "perfect") == 1 and 7 <= gain <= 10,
                f"{name}: a perfect draw gives back {gain:.0f} MP (8 with the Yamato, and what comes back by itself)"))
    out.append((num("post_book", "dash") == 0 and num("post_book", r"\bfar") == 0 and num("post_book", "blades") == 0 and num("post_book", "draws") == 0 and num("post_book", "perfect") == 0 and
                num("post_book_dash", "dash") == 1,
                f"{name}: X, B, Y and RB in a grimoire set off none of his skills; the book closed, B is his dash cut again"))
    paid = num("pre_tap_y", "mp") - num("post_tap_y", "mp")
    out.append((num("post_tap_y", r"\bfar") == 1 and 9 <= paid <= 11, f"{name}: a tap on Y costs {paid:.0f} MP (10.5)"))
    moved = at("held_run_far") - at("pre_run_far")
    paid = num("held_run_far", "mp") - num("post_run_far", "mp")
    out.append((moved >= 75 * 0.9 and num("post_run_far", "big") == 1 and 15 <= paid <= 18,
                f"{name}: ran on {moved:.0f} units in 0.9 s of charging Y, then the big distant cut for {paid:.0f} MP "
                f"(18, and some comes back by itself)"))
    return out


# Charging in the middle of his moves: (buttons, what the counters must say then, what the log must show).
FOLLOW_ROUNDS = {
    "dash_x": ({"dash": 1, "perfect": 1, "draws": 0, "swings": 0}, r"charge starts: X dash 0\.[01]*[1-9]"),
    "dash_late": ({"dash": 1, "perfect": 1, "draws": 0}, r"draw 3 waits: dash 0\.[01]*[1-9].*?draw 3 comes out"),
    "dash_y": ({"dash": 1, "big": 1, "far": 0}, r"charge starts: Y dash 0\.[01]*[1-9]"),
    "dash_motion": ({"dash": 1}, r"state 37 "),
    "rise_x": ({"rises": 1, "perfect": 1, "draws": 0, "swings": 0}, r"charge starts: X dash \S+ rise true"),
    "rise_late": ({"rises": 1, "perfect": 1, "draws": 0}, r"draw 3 waits: dash \S+ rise true.*?draw 3 comes out"),
    "rise_y": ({"rises": 1, "big": 1, "far": 0}, r"charge starts: Y dash \S+ rise true"),
    "rise_y_late": ({"rises": 1, "big": 1, "far": 0}, r"sorin rise starts"),
    "rise_tap": ({"rises": 1, "swings": 1, "perfect": 0, "draws": 0}, r"hidden true"),
    "blades_x": ({"blades": 1, "perfect": 1, "swings": 0}, r"charge starts: X .* pose 119"),
    "fall_x": ({"perfect": 1, "draws": 0}, r"charge starts: X"),
}


def sorin_follow_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin holds X or Y in the middle of his other moves and lets go in them or after them."""
    steps = into_room(role, args.bots)
    if role == "host":
        at = len(BOOT)
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"},
                        {"do": "set_equip", "char": 12, "slot": 0, "gid": 291}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}]
    steps += [{"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000}]
    if role == "host":
        game = lambda ms: {"do": "wait", "ms": ms, "game": True}
        tap = lambda b, ms=60: {"do": "press", "button": b, "ms": ms, "gap_ms": 20, "game": True}
        hold, let = (lambda b: {"do": "hold", "button": b}), (lambda b: {"do": "release", "button": b})
        charge = lambda s: {"do": "sorin", "charge": s}
        stick = lambda x, y, ms: [{"do": "stick", "x": x, "y": y}, game(ms)]
        dash, up = tap("Right+B"), tap("Up+B")
        rounds = {
            "dash_x": [dash, hold("X"), charge(0.56), let("X")],
            "dash_late": [hold("X"), charge(0.47), dash, charge(0.56), let("X")],
            "dash_y": [dash, hold("Y"), charge(0.81), let("Y")],
            "dash_motion": [dash, game(140), *stick(0, -1, 60), *stick(1, -1, 60), *stick(1, 0, 60), tap("X"), *stick(0, 0, 900)],
            "rise_x": [up, hold("X"), charge(0.56), let("X")],
            "rise_late": [hold("X"), charge(0.42), up, charge(0.56), let("X")],
            "rise_y": [up, hold("Y"), charge(0.81), let("Y")],
            "rise_y_late": [hold("Y"), charge(0.72), up, charge(0.81), let("Y")],
            "rise_tap": [up, tap("X")],
            "blades_x": [tap("RB"), hold("X"), charge(0.56), let("X")],
            "fall_x": [{"do": "press", "button": "A", "ms": 250, "game": True}, game(150), hold("X"), charge(0.56), let("X")],
        }
        steps += [{"do": "sorin", "label": "on", "boxes": bool(args.sorin_boxes)}]
        for n, label in enumerate(FOLLOW_ROUNDS):
            steps += [{"do": "mana_full"}, *stick(-1 if n % 2 else 1, 0, 60), *stick(0, 0, 400), {"do": "sorin", "label": "pre_" + label}]
            steps += rounds[label] + [game(1700), {"do": "sorin", "label": "post_" + label}, *stick(-1, 0, 900), *stick(0, 0, 500)]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 300000}, {"do": "state"}]


def sorin_follow_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    host, text = next(iter(logs.items()))
    lines = dict(SORIN_LINE.findall(text))
    for label, (values, shows) in FOLLOW_ROUNDS.items():
        got = {}
        for k in values:
            m = re.search(rf"\b{k} (-?\d+)", lines.get("post_" + label, ""))
            got[k] = int(m.group(1)) if m else -1
        part = text.split(f"sorin pre_{label}:", 1)[-1].split(f"sorin post_{label}:", 1)[0]
        out.append((got == values and bool(re.search(shows, part, re.S)), f"{host}: {label}: {got}, wanted {values} and /{shows}/ in the log"))
    # the rising cut's picture stays on until its end (shorter than a charge: then he falls with the hand on the hilt, 111)
    part = text.split("sorin pre_rise_x:", 1)[-1].split("sorin post_rise_x:", 1)[0]
    after = re.search(r"sorin anim slot \d 139 played (\d+) of \d+ ticks.*?then (\d+)", part)
    out.append((bool(after) and int(after.group(1)) >= 19 and after.group(2) in ("111", "136"), f"{host}: rise_x: the rising cut plays to its end while he charges ({after.group(0) if after else 'none'})"))
    draws = sum(v.get("perfect", 0) for v, _ in FOLLOW_ROUNDS.values())
    for name, other in logs.items():
        if name != host:
            glints, seen = len(re.findall(r"sorin glint \d+ received", other)), other.count("[test] sorin effect 1 received")
            out.append((glints >= draws and seen == draws, f"{name}: saw the glint ({glints} packets) and {seen} of {draws} perfect draws"))
    return out


def sorin_body_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for name, text in logs.items():
        boxes, stance = {}, ""
        for m in SORIN_BODY.finditer(text):
            if m.group(7):
                stance = m.group(7)
            elif stance:
                key = (stance, int(m.group(1)) or int(m.group(2)), "own" if m.group(1) != "0" else "game")
                boxes.setdefault(key, []).append(tuple(int(m.group(k)) for k in (3, 4, 5, 6)))
        for (st, anim, whose), seen in boxes.items():
            print(f"     {st:<12} {whose} animation {anim:<4} body box {' '.join(map(str, dict.fromkeys(seen)))}")
        low = [b for (st, anim, whose), seen in boxes.items() for b in seen if anim in (113, 114, 137)]
        crouch = [b for (st, anim, whose), seen in boxes.items() if anim == 5 and whose == "game" for b in seen]
        top = max((b[1] for b in crouch), default=0)
        out.append((bool(low) and all(b[1] >= top for b in low),
                    f"{name}: he is no taller while he charges and draws crouching than crouching (top {[b[1] for b in low][:3]}, want >= {top})"))
        spots = [tuple(map(int, m)) for m in re.findall(r"on screen \((-?\d+), (-?\d+)\) show true", text)]
        out.append((bool(spots) and all(0 < x < 1920 and 0 < y < 1080 for x, y in spots),
                    f"{name}: his effects are drawn where he is on screen ({len(spots)} looks, x {min(spots)[0] if spots else '-'}..{max(spots)[0] if spots else '-'})"))
        awake = [int(m.group(7)) for m in SORIN_ANIM.finditer(text.partition("sorin stance awake")[2]) if m.group(2) == "124"]
        out.append((122 in awake, f"{name}: the awakened pose comes back after a taunt (then animation {awake})"))
        out.append(("sorin ghost dances for him" in text, f"{name}: holding Up brings out the taunt's ghost"))
        out.append((any(a == 124 for _, a, _ in boxes), f"{name}: he looks bored while he taunts (animation 124)"))
        part = text.partition("sorin stance perfect_air")[2].partition("sorin stance far")[0]
        out.append(("sorin perfect sound" in part and "pose 136" in part, f"{name}: a perfect draw in the air"))
        best = {}
        for m in SORIN_ANIM.finditer(text):
            n, ticks, total, steps, all_steps = (int(m.group(k)) for k in (2, 3, 4, 5, 6))
            best[n] = max(best.get(n, (0, 0, 0, 0)), (ticks, total, steps, all_steps))
        for n in SORIN_WHOLE:
            t = best.get(n)
            out.append((bool(t) and t[0] >= t[1] - 4, f"{name}: animation {n} plays to its end ({t[0]} of {t[1]} ticks, {t[2]} of {t[3]} steps shown)"
                        if t else f"{name}: animation {n} never played"))
    return out


RELEASE_SWORD = 174  # Valcrest Unbowed +2
FULL_HP = [{"do": "hp", "delta": 9999}, {"do": "wait", "ms": 150}]


def sorin_release_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Before a release, one Legend stage: the host's Sorin goes through his moves while a friend's Alucard watches, is
    hit and turned to stone, dive kicks and draws on the Ch1 boss, then kills him alone from full HP. No dual crush:
    in this gear one takes him past half, where he breaks the floor (sorin_crush and sorin_stats cover it). God Mode is off in the
    room; each bot shields its own player where the boss would kill it."""
    host = role == "host"
    steps = into_room(role, args.bots or 2)
    first = [{"do": "roster", "select": 12 if host else 2}, {"do": "wait", "ms": 1500}]
    cid, gear = 12 if host else 2, dict(balance_gear(12, argparse.Namespace(gear="plus2")))
    if host:
        gear[0] = 51 + RELEASE_SWORD
    first += [{"do": "set_equip", "char": cid, "slot": s, "gid": g} for s, g in gear.items()]  # read when the room opens
    steps[len(BOOT):len(BOOT)] = first
    if host:
        steps += [{"do": "tier", "tier": 2}, {"do": "wait", "ms": 4000}, {"do": "launch", "chapter": 1, "hard": True}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000},
              {"do": "wait_for", "state": "player", "timeout_ms": 120000},
              {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "wait", "ms": 4000},
              {"do": "sync", "name": "in", "timeout_ms": 120000}]
    if host:
        steps += [{"do": "sorin", "label": "on"}]
        for name, acts in sorin_tour():
            steps += [{"do": "log", "text": f"sorin stance {name}"}, *FULL_HP, {"do": "mana_full"}] + acts
        steps += [{"do": "log", "text": "sorin stance stone"}, {"do": "status", "id": 2, "secs": 4}, {"do": "wait", "ms": 9000}]
    steps += [{"do": "log", "text": "sorin stance end"}, {"do": "sync", "name": "tour", "timeout_ms": 900000}, {"do": "god"}]
    if host:
        steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, *FULL_HP,
                  {"do": "fight_boss", "timeout_ms": 60000}, *FULL_HP, {"do": "wait", "ms": 1000}]
        steps += [x for a in sorin_dive_moves() for x in ([*FULL_HP, {"do": "mana_full"}, a] if a["do"] == "boss_hp_set" else [a])]
    steps += [{"do": "sync", "name": "dives", "timeout_ms": 900000}, {"do": "boss_hp_set", "frac": 1.0}]
    if not host:
        steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
    # Full HP and MP before each thing they do.
    steps += [x for a in sorin_stats_moves(role, crushes=False) for x in ([a, *FULL_HP, {"do": "mana_full"}] if a["do"] == "enemy_hold" else [a])]
    steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "sync", "name": "fight", "timeout_ms": 240000}]
    looks = lambda label: [{"do": "sync", "name": label, "timeout_ms": 900000}, {"do": "wait", "ms": 1500},
                           {"do": "boss_bar", "label": label}, {"do": "sync", "name": label + "_seen", "timeout_ms": 120000}]
    ready = 0.55 * SORIN_CHARGE[RELEASE_SWORD] + 0.03
    for part, rounds in (("top", 3), ("bottom", 12)):
        steps += looks("fight_" + part)
        if host:
            for n in range(rounds):  # blades up, then distant cuts and perfect draws, next to him again every second one
                acts = []
                for k in range(6):
                    if k % 2 == 0:
                        side = -1 if (n + k // 2) % 2 else 1
                        acts += [{"do": "warp_enemy", "dx": side * 60, "dy": -20, "face": True}]
                    acts += sorin_draw(ready, "Up+Y" if k == 0 else "Y" if k % 2 else "")
                steps += [*FULL_HP, *([{"do": "mana_full"}] if n == 0 else [])]
                steps += probe(f"Sorin fight_{part}{n}", acts, 100, True)
            if part == "top":  # he breaks the floor at half his HP and can't be hurt until he is down
                steps += [{"do": "fight_boss", "until": "below", "frac": 0.5, "timeout_ms": 120000}, *FULL_HP,
                          {"do": "fight_boss", "until": "landed", "min_y": 1700, "timeout_ms": 400000}, *FULL_HP,
                          {"do": "wait", "ms": 5000}]
        steps += looks("after_" + part)
    if host:  # real hits of the boss, to see him knocked about
        steps += [{"do": "log", "text": "sorin stance boss_hits"}, *FULL_HP, {"do": "god", "on": False}]
        for _ in range(6):
            steps += [{"do": "warp_enemy", "dx": -20, "dy": -8}, {"do": "wait", "ms": 1500}, *FULL_HP]
        steps += [{"do": "god"}, {"do": "log", "text": "sorin stance end"}]
        steps += [*FULL_HP, {"do": "fight_boss", "until": "dead", "timeout_ms": 420000}]
    dx = -10 if host else 10
    return steps + [{"do": "sync", "name": "boss_down", "timeout_ms": 600000}, {"do": "wait", "ms": 5000},
                    {"do": "meter", "label": "end"}, {"do": "sync", "name": "metered", "timeout_ms": 120000},
                    {"do": "warp_boss_chest", "dx": dx, "dy": -24}, {"do": "sync", "name": "chest"},
                    {"do": "open_boss_chest", "dx": dx, "tries": 6},
                    {"do": "wait_for", "state": "results", "timeout_ms": 30000, "required": False},
                    {"do": "wait", "ms": 15000}, {"do": "state"}, {"do": "sync", "name": "end", "timeout_ms": 120000}]


def sorin_dive_legend_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """sorin_release up to its dive kicks, three rounds of them, with every collider near the boss (arena) and every
    box and hit of Sorin's (probe) in the log: for finding out why a kick or a slide missed."""
    full = sorin_release_steps(i, role, args)
    names = [s.get("name") for s in full]
    start = full[:names.index("in") + 1] + [{"do": "god"}]
    if role != "host":
        return start + [{"do": "sync", "name": "end", "timeout_ms": 1800000}]
    steps = start + [{"do": "sorin", "label": "on"}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, *FULL_HP,
                     {"do": "fight_boss", "timeout_ms": 60000}, *FULL_HP, {"do": "wait", "ms": 1000}, {"do": "arena", "label": "dives"}]
    for n in range(3):
        label = ""
        for a in sorin_dive_moves():
            if a["do"] == "boss_hp_set":
                steps += [*FULL_HP, {"do": "mana_full"}]
            if a["do"] == "enemy_hold" and a.get("on") is False:
                steps += [{"do": "probe", "op": "stop"}]
            steps += [a]
            if a["do"] == "warp_enemy":  # from before the move is held ready, so the plain swing is in it too
                label = f"dive{n}_{len([s for s in steps if s['do'] == 'warp_enemy'])}"
                steps += [{"do": "probe", "op": "start", "label": f"Sorin {label}"}]
    return steps + [{"do": "arena", "on": False}, {"do": "sync", "name": "end", "timeout_ms": 1800000}]


def sorin_dive_legend_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Every kick and slide has to hit in at least one of its three rounds. He starts at a fixed distance, but the boss's
    feet move over 100 px while he is held (enemy_hold doesn't stop his animation), so some tries end just out of
    reach. Each miss is listed: arena + probe in the log show how far off it was."""
    host = next(iter(logs))
    out, rounds = [], {}
    parts = [p for p in logs[host].split("sorin dives ")[1:] if not p.startswith("over")]
    for part in parts:
        label, _, body = part.partition("\n")
        label = label.strip()
        kinds = [d[0] for d in SORIN_DIVE.findall(body)]
        hits = re.findall(r"sorin landed (\d+) pose (\d+) game (\d+)", body)
        if label == "slide":
            ok = any(g in ("22", "23") and p == "0" for _, p, g in hits) and any(p == "114" for _, p, _ in hits)
        elif label in ("miss", "dash_in", "dash_out"):
            continue
        else:
            ok = "bounced" in kinds
        rounds.setdefault(label, []).append((ok, f"{kinds} hits (damage, pose, game) {hits}"))
    for label, tries in rounds.items():
        missed = "".join(f"; round {n} missed: {what}" for n, (ok, what) in enumerate(tries) if not ok)
        out.append((any(ok for ok, _ in tries), f"{host}: {label} hit in {sum(ok for ok, _ in tries)} of {len(tries)} rounds{missed}"))
    return out + [(len(parts) == 21, f"{host}: {len(parts)} of 21 moves done")]


def sorin_release_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    names = list(logs)
    out = sorin_dive_check(logs, args) + sorin_stats_check(logs, args)
    bars = {n: dict(re.findall(r"\[test\] boss_bar (\w+): .*? hp=([\d.]+)", t)) for n, t in logs.items()}
    for label, hp in bars[names[0]].items():
        got = [bars[n].get(label) for n in names]
        out.append((None not in got and max(map(float, got)) - min(map(float, got)) <= 1.0, f"boss HP at {label} on every copy: {got}"))
    played = {n: {int(m.group(2)) for m in SORIN_ANIM.finditer(t)} for n, t in logs.items()}
    for n in names:
        # Raising the blades, ending the awakened form and the spinning sheathe are only drawn on his own screen.
        missing = [a for a in SORIN_WHOLE if a not in played[n] and (n == names[0] or a not in (119, 123, 132))]
        out.append((not missing, f"{n}: shows all of his one-shot animations (missing {missing})"))
    rows = {}
    for n, t in logs.items():
        meter = re.search(r"\[test\] meter end: .* party=(.*)", t)
        rows[n] = {r[0]: r[2:] for r in PARTY_ROW.findall(meter.group(1))} if meter else {}
        ended = [m[-1] for m in [STAGE_END.findall(t)] if m]
        out.append((ended == ["boss clear"], f"{n}: the stage ended with {ended}"))
    out.append((len(rows[names[0]]) == len(names) and all(r == rows[names[0]] for r in rows.values()),
                f"deaths, damage taken and heals are the same on every copy: {rows[names[0]]}"))
    out.append((int(rows[names[0]].get(names[0], (0, 0, 0))[1]) > 0, f"Sorin's damage taken is counted"))
    game = {int(m.group(2)) for m in SORIN_BODY.finditer(logs[names[0]]) if m.group(2)}
    print(f"     game animations seen: blown away 35 {35 in game}, stone 92 {92 in game} 93 {93 in game}")
    # The boss only (he calls zombies): how long each half of his HP took, over the rounds' own clock.
    rounds = re.findall(r"\[probe\] Sorin fight_(top|bottom)(\d+) .*? secs=([\d.]+)", logs[names[0]])
    hits = [(h, int(n), float(t), e, float(d)) for h, n, t, e, d in re.findall(
        r"\[probe-hit\] Sorin fight_(top|bottom)(\d+) t=([\d.]+) enemy=(\S+) drop=([\d.]+)", logs[names[0]])]
    total: dict[str, float] = {}
    for _, _, _, e, d in hits:
        total[e] = total.get(e, 0.0) + d
    boss = max(total, key=total.get, default="")
    full = max((float(hp) for hp in bars[names[0]].values()), default=0.0)
    secs = {}
    for half in ("top", "bottom"):
        left, before = full / 2, 0.0
        for n, took in sorted((int(n), float(s)) for h, n, s in rounds if h == half):
            for t, d in sorted((t, d) for h, m, t, e, d in hits if (h, m, e) == (half, n, boss)):
                left -= d
                if left <= 1 and half not in secs:
                    secs[half] = before + t
            before += took
    spent = sum(secs.values())
    out.append((len(secs) == 2, f"Sorin alone took the boss's {full:.0f} HP in {spent:.1f} s of game time, "
                                f"{full / max(spent, 1e-6):.0f} per second (perfect play: balance_lab.py --bosses, Ch1 Legend)"))
    return out


SORIN_ROW = re.compile(r"\[test\] sorin (row slot (-?\d+) = (\d+) \(local (\w+)\)|awake step (\w+))")


def sorin_awake_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Two Sorins who both ask for the same outfit (the game then gives the second one a free colour;
    --sorin-custom: the host wears its own colours, the guest the next outfit). Each awakens and turns it off in turn, then the host leaves the stage awakened, and after
    a fresh start dies awakened. Every bot logs the palette row each Sorin is really drawn with."""
    slot = args.sorin_outfit + (1 if args.sorin_custom and role != "host" else 0)
    steps = into_room(role, args.bots)
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500},
                    {"do": "outfit", "char": 12, "slot": slot % 8}]
    in_stage = [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
                {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
                {"do": "press", "button": "RS", "gap_ms": 1500}]  # camera zoom, for screenshots
    awaken = [{"do": "sorin", "focus": 5, "label": "ready"}, {"do": "wait", "ms": 300},
              {"do": "press", "button": "B", "ms": 250}, {"do": "wait", "ms": 2500}]
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]

    def step(name: str) -> list[dict]:
        return [{"do": "sync", "name": name, "timeout_ms": 120000}, {"do": "log", "text": f"sorin awake step {name}"}]
    steps += in_stage
    if args.sorin_custom:  # both PCs show the guest in every outfit but the host's, for a look at them
        steps += [{"do": "sync", "name": "looks", "timeout_ms": 120000}]
        for k in [*(n for n in range(8) if n != args.sorin_outfit), -1]:
            steps += [{"do": "wear", "slot": 1, "outfit": k}, {"do": "wait", "ms": 1500}]
    steps += step("host_on") + (awaken if role == "host" else [])
    steps += step("host_off") + ([END_FORM, {"do": "wait", "ms": 2500}] if role == "host" else [])
    steps += step("guest_on") + (awaken if role != "host" else [])
    steps += step("guest_off") + ([END_FORM, {"do": "wait", "ms": 2500}] if role != "host" else [])
    steps += step("leave") + (awaken + [{"do": "return_lobby"}] if role == "host" else [])
    steps += [{"do": "wait_for", "state": "host_lobby" if role == "host" else "guest_lobby", "timeout_ms": 120000},
              {"do": "wait", "ms": 4000}] + step("again")
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000}] + in_stage
    if role != "host":  # far away, where the host's sounds must not be heard
        steps += [{"do": "warp_boss", "chapter": 1, "outside_door": True}, {"do": "wait", "ms": 1500}]
    steps += step("die")
    if role == "host":
        steps += awaken + [{"do": "hp", "delta": -9999, "until": "dead"}, {"do": "wait", "ms": 3000},
                           {"do": "sorin", "label": "dead"}]
    steps += step("end") + [{"do": "wait", "ms": 1000}, {"do": "state"}]
    return steps


def sorin_awake_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out, o = [], args.sorin_outfit
    slots = {}
    for name, text in logs.items():
        for m in SORIN_ROW.finditer(text):
            if m.group(4) == "true":
                slots[name] = int(m.group(2))
                break
    names = list(logs)
    host, guest = names[0], names[1]
    out.append((len(set(slots.values())) == 2, f"each bot has its own player slot ({slots})"))
    if len(slots) < 2:
        return out
    first = re.search(rf"\[test\] sorin row slot {slots[guest]} = (\d+)", logs[host])
    own = {"host": o, "guest": int(first.group(1)) if first else -1}
    lit = {"host": o if args.sorin_custom else o + 16, "guest": own["guest"] + 16}  # custom colours stay
    out.append((0 <= own["guest"] < 8 and own["guest"] != o,
                f"asked for outfit {o} twice, the game gave the guest {own['guest']}" if not args.sorin_custom
                else f"the guest wears outfit {own['guest']}"))
    for name, text in logs.items():
        rows, step, seen = {}, "", {}
        for m in SORIN_ROW.finditer(text):
            if m.group(5):
                step = m.group(5)
                seen[step] = {s: [r] for s, r in rows.items()}
            else:
                rows[int(m.group(2))] = int(m.group(3))
                seen.setdefault(step, {}).setdefault(int(m.group(2)), []).append(int(m.group(3)))
        h, g = slots[host], slots[guest]
        want = {"host_on": ([own["host"], lit["host"]], [own["guest"]]),
                "host_off": ([lit["host"], own["host"]], [own["guest"]]),
                "guest_on": ([own["host"]], [own["guest"], lit["guest"]]),
                "guest_off": ([own["host"]], [lit["guest"], own["guest"]])}
        for step, (wh, wg) in want.items():
            wh = list(dict.fromkeys(wh))
            got = seen.get(step, {})
            out.append((got.get(h) == wh and got.get(g) == wg,
                        f"{name}: {step}: palette rows host {got.get(h)} guest {got.get(g)}, want {wh} {wg}"))
        for step, what in (("leave", "leaving the stage"), ("die", "dying")):
            got = seen.get(step, {}).get(h, [])
            if args.sorin_custom:
                out.append((own["host"] in got and own["host"] + 16 not in got, f"{name}: own colours stay before {what} ({got})"))
                continue
            out.append((lit["host"] in got, f"{name}: awakened before {what} ({got})"))
        after = seen.get("die", {}).get(h, [None])[0]
        out.append((after == own["host"], f"{name}: normal colours in the next stage (row {after})"))
        end = seen.get("end", {}).get(h, [None])[0]
        out.append((end is not None and end < 16, f"{name}: not awakened any more once down (row {end})"))
        last = seen.get("end", {}).get(g, [None])[0]
        out.append((last == own["guest"], f"{name}: the guest kept its colours all along (row {last})"))
        for who, s in (("host", h), ("guest", g)):  # the burning stance, on his own PC and on the friend's
            on = re.search(rf"\[test\] sorin anim slot {s} 121 .*?, then 122", text)
            off = re.search(rf"\[test\] sorin anim slot {s} 122 .*?, then (?!122)", text[on.end():]) if on else None
            out.append((bool(on and off), f"{name}: the {who} burns while awakened and stops afterwards"))
    for name, text in logs.items():
        who = "him" if name == host else "a friend"
        out.append((len(re.findall(rf"\[test\] sorin voice HMPH for {who}", text)) >= 3, f"{name}: the host's hmph is asked for"))
        out.append((f"[test] sorin voice OUT1 for {who}" in text, f"{name}: the host's death cry is asked for"))
    heard = [(float(a), float(b)) for a, b in re.findall(r"\[test\] sorin of a friend, sound \S+: (\d+) away, (-?[\d.]+) dB", logs[guest])]
    near, far = [b for a, b in heard if a < 300], [b for a, b in heard if a > 1600]
    out.append((bool(near) and min(near) > -13, f"{guest}: hears the host next to it ({near[:3]} dB)"))
    out.append((bool(far) and max(far) <= -96, f"{guest}: does not hear the host far away ({far[:3]} dB)"))
    dead = re.search(r"\[test\] sorin dead: .*?awake (\d)", logs[host])
    out.append((bool(dead) and dead.group(1) == "0", f"{host}: dying ended the awakened form"))
    return out


def sorin_custom_tables(role: str, args: argparse.Namespace) -> str:
    """--sorin-custom: the host's Sorin in a loud green of its own."""
    if role != "host" or not args.sorin_custom:
        return "[palette.c12]\ntheme_id = 0\ntarget_slot = -1\noverride_mask = 0\n"
    return palette_tables("guest", argparse.Namespace()).replace("[palette.c1]", "[palette.c12]")


def sorin_yamato_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Sorin next to a Yamato, twice in one session, then the players swap parts. Both use attack
    functions of dllsoma that the mod wraps while the game runs (yamato_wave.cpp), and every new stage
    creates Sorin's character object again, so a wrapper that ends up calling itself crashes here."""
    yamato = 291
    steps = into_room(role, args.bots or 2)
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": 12 if role == "host" else 1}, {"do": "wait", "ms": 1500},
                    {"do": "set_equip", "char": 1, "slot": 0, "gid": yamato},
                    {"do": "set_equip", "char": 2, "slot": 0, "gid": yamato}]
    lobby = "host_lobby" if role == "host" else "guest_lobby"

    def swing(stage: str) -> list[dict]:
        return [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
                {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
                {"do": "press", "button": "X", "count": 3, "gap_ms": 900},
                {"do": "hold", "button": "Down"}, {"do": "wait", "ms": 400},
                {"do": "press", "button": "X", "count": 2, "gap_ms": 900}, {"do": "release", "button": "Down"},
                {"do": "wait", "ms": 500}, {"do": "press", "button": "A", "gap_ms": 250},
                {"do": "press", "button": "X", "gap_ms": 1500}, {"do": "state"},
                {"do": "log", "text": f"sorin yamato swung in stage {stage}"},
                {"do": "sync", "name": f"swung{stage.replace(' ', '_')}", "timeout_ms": 120000}, {"do": "wait", "ms": 1000}]
    for stage in ("1", "2", "3"):
        if stage == "3":
            steps += [{"do": "set_char", "char": 2 if role == "host" else 12}, {"do": "wait", "ms": 1500}]
        if role == "host":
            steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
        steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 360000}] + swing(stage)
        if stage == "2":
            if role == "host":
                steps += [{"do": "restart_stage"}]
            steps += [{"do": "wait_for", "state": "in_stage", "not": True, "timeout_ms": 30000}] + swing("2 restarted")
        if role == "host":
            steps += [{"do": "return_lobby"}]
        steps += [{"do": "wait_for", "state": lobby, "timeout_ms": 120000}, {"do": "wait", "ms": 4000},
                  {"do": "sync", "name": f"back{stage}", "timeout_ms": 120000}]
    return steps


def sorin_yamato_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for bot, text in logs.items():
        made = text.count("[sorin] character object")
        out.append((made >= 3, f"{bot}: Sorin's character object created {made} times; want 3 or more"))
        for stage in ("1", "2", "2 restarted", "3"):
            out.append((f"sorin yamato swung in stage {stage}\n" in text.replace("\r", ""), f"{bot}: still running after swinging in stage {stage}"))
        out.append(("[mod] Yamato wave: attack function 830A15D8 wrapped" in text, f"{bot}: the Yamato's attack functions are in place"))
    return out


def sorin_blade_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Sorin with one weapon (--sorin-sword), a Soma with a Muramasa beside him: swing, command special
    (twice, then once in the air), quickdraw, distant cut. For looking at the pictures."""
    sword = args.sorin_sword or 240
    steps = into_room(role, args.bots or 2)
    at = len(BOOT)
    me = 12 if role == "host" else 1
    steps[at:at] = [{"do": "roster", "select": me}, {"do": "wait", "ms": 1500},
                    {"do": "set_equip", "char": me, "slot": 0, "gid": 51 + (sword if me == 12 else 6)}]
    if role == "host":
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 4000},
              {"do": "press", "button": "RS", "gap_ms": 1000}, {"do": "sync", "name": "go", "timeout_ms": 60000}]
    if role != "host":
        return steps + [{"do": "wait", "ms": 3000}, {"do": "press", "button": "X", "count": 3, "gap_ms": 1200},
                        {"do": "sync", "name": "end", "timeout_ms": 120000}]

    def special() -> list[dict]:
        return [{"do": "stick", "x": 0, "y": -1, "ms": 60}, {"do": "stick", "x": 1, "y": -1, "ms": 60},
                {"do": "stick", "x": 1, "y": 0, "ms": 60}, {"do": "press", "button": "X", "gap_ms": 30}]
    mark = lambda t: [{"do": "log", "text": f"blade: {t}"}]
    steps += mark("swing") + [{"do": "press", "button": "X", "count": 3, "gap_ms": 1000}]
    steps += mark("special") + special() + [{"do": "wait", "ms": 1800}] + special() + [{"do": "wait", "ms": 250}] + special()
    steps += [{"do": "wait", "ms": 2000}] + mark("special in the air") + [{"do": "press", "button": "A", "ms": 200, "gap_ms": 120}] + special()
    steps += [{"do": "wait", "ms": 2500}] + mark("quickdraw") + [{"do": "hold", "button": "X"}, {"do": "wait", "ms": int(1000 * SORIN_CHARGE.get(sword, 1.0))},
                                                                 {"do": "release", "button": "X"}, {"do": "wait", "ms": 1500}]
    steps += mark("distant cut") + [{"do": "press", "button": "Y", "gap_ms": 1500}]
    steps += mark("done")
    return steps + [{"do": "state"}, {"do": "sync", "name": "end", "timeout_ms": 120000}]


def sorin_blade_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    return [("blade: done" in logs.get("bot1", ""), "bot1: every attack was tried and the game still runs")]


def sorin_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Every --sorin bot picks character 12 at the main menu, then the room plays Ch1."""
    pick = args.sorin == "all" or (role == "host" and args.sorin == "host")
    steps = into_room(role, args.bots or 2)
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": 12 if pick else 0}, {"do": "wait", "ms": 1500},
                    {"do": "roster"}]
    if role == "host":
        steps += [{"do": "launch", "chapter": 1}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 4000}, {"do": "state"},
              {"do": "press", "button": "RS", "gap_ms": 1500},      # camera zoom, for screenshots
              {"do": "hold", "button": "Right"}, {"do": "wait", "ms": 1200},
              {"do": "release", "button": "Right"},
              {"do": "press", "button": "X", "count": 4, "gap_ms": 500},
              {"do": "press", "button": "A", "gap_ms": 900},
              {"do": "press", "button": "Y", "count": 2, "gap_ms": 900},
              {"do": "press", "button": "B", "gap_ms": 900},
              {"do": "hold", "button": "Down"}, {"do": "wait", "ms": 1200},
              {"do": "release", "button": "Down"},
              {"do": "hold", "button": "Left"}, {"do": "wait", "ms": 1200},
              {"do": "release", "button": "Left"},
              {"do": "wait", "ms": 8000}, {"do": "state"},
              {"do": "log", "text": "sorin done"},
              {"do": "sync", "name": "sorin_done", "timeout_ms": 120000},
              # clear the stage: the game writes the save on the way back
              {"do": "kill_boss"},
              {"do": "warp_boss_chest", "dx": -10 if role == "host" else 10, "dy": -24},
              {"do": "sync", "name": "chest"},
              {"do": "open_boss_chest", "dx": -10 if role == "host" else 10, "tries": 6},
              {"do": "wait_for", "state": "results", "timeout_ms": 30000, "required": False},
              {"do": "wait", "ms": 6000},
              {"do": "press", "button": "A", "count": 6, "gap_ms": 1500},
              {"do": "wait", "ms": 6000}, {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def sorin_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    for bot, text in logs.items():
        out.append(("id 12 module" in text, f"{bot}: roster has character 12"))
        out.append(("ID 12" in text and "[sorin] character object" in text,
                    f"{bot}: created Sorin's character object"))
        out.append(("-> data/opd/player/sorin/p_sorin.opd" in text, f"{bot}: drawn with his own sprites"))
        out.append(("sorin done" in text, f"{bot}: still running after moving and attacking"))
    return out


# Ch1 chests whose list the sorin_gear scenario compares with the chest model.
SORIN_CHESTS = (("brown", 0), ("brown", 1), ("purple", 0), ("purple", 1))


Y_HAND_SWORD = 51 + 6  # one that Alucard and Sorin can both hold


def sorin_gear_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host plays Sorin, the guest Alucard; both open the same Ch1 chests."""
    hard, tier = DIFFICULTY[args.difficulty]
    steps = into_room(role, args.bots or 2)
    at = len(BOOT)
    steps[at:at] = [{"do": "roster", "select": 12 if role == "host" else 2},
                    {"do": "wait", "ms": 1500},
                    *({"do": "set_equip", "char": c, "slot": 1, "gid": Y_HAND_SWORD} for c in (2, 12)), {"do": "wait", "ms": 1500},
                    *({"do": "equipped", "char": c, "slot": 1} for c in (2, 12)), {"do": "owned", "gid": Y_HAND_SWORD}]
    if role == "host":
        if tier:
            steps += [{"do": "tier", "tier": tier}, {"do": "wait", "ms": 4000}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": hard}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000}]
    dx = -10 if role == "host" else 10
    for k, (kind, index) in enumerate(SORIN_CHESTS):
        cx, cy = chapter_chests(1, hard, kind)[index]
        steps += [{"do": "warp", "x": cx + dx, "y": cy - 24, "label": f"{kind} chest {k + 1}"},
                  {"do": "wait", "ms": 2500},
                  {"do": "sync", "name": f"chest{k + 1}"},
                  {"do": "mark", "name": f"chest{k + 1}_press"},
                  {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
                  {"do": "wait", "ms": 4500}]
    k = len(SORIN_CHESTS) + 1
    steps += [{"do": "warp", "x": cx + dx, "y": cy - 24, "label": "clear of the boss"},
              {"do": "kill_boss"}, {"do": "warp_boss_chest", "dx": dx, "dy": -24},
              {"do": "sync", "name": f"chest{k}"}, {"do": "mark", "name": f"chest{k}_press"},
              {"do": "open_boss_chest", "dx": dx, "tries": 6},
              {"do": "wait_for", "state": "results", "timeout_ms": 30000, "required": False},
              {"do": "wait", "ms": 5000}, {"do": "state"},
              {"do": "sync", "name": "end", "timeout_ms": 60000}]
    return steps


def sorin_gear_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Every chest list the game built = the one tools/chest_model.py predicts for that bot's
    character (12 for the host), so the sub_823C98B0 hook and the data build agree."""
    from chest_model import ItemModel
    from patchers import sorin_gear as S
    from patchers.drops import classify_chest
    from patchers.ssd_editor import SsdFile

    data = SANDBOX / "game" / "assets" / "data"
    model = ItemModel.from_install(data, next((SANDBOX / "user_data").glob("*/58410A7A/00000002")))
    suffix = {"normal": "", "hard": "_hard", "hardplus": "_hardplus", "legend": "_legend"}[args.difficulty]
    stem = "stage00_00_set" + ("" if args.difficulty == "normal" else "_hard")
    ssd = SsdFile.load(data / "stage" / f"stage00_00_set{suffix}.dat")
    boss = ssd.boss_chest(stem)
    chests = [[c for c in ssd.chests() if classify_chest(stem, c, boss) == kind][index]
              for kind, index in SORIN_CHESTS] + [boss]
    out = []
    for n, (bot, text) in enumerate(logs.items()):
        cid = 12 if n == 0 else 2
        out.append((f"selected character {cid} " in text, f"{bot}: plays character {cid}"))
        hands = {int(c): int(g) for c, g in re.findall(r"equipped char (\d+) slot 1: (\d+)", text)}
        owned = int((re.search(rf"owned gid {Y_HAND_SWORD}: (\d+)", text) or [0, "0"])[1])
        out.append((hands == {2: Y_HAND_SWORD, 12: 0} and owned >= 1,
                    f"{bot}: a sword in the Y hand (character: item) {hands}, owned {owned}; want it off Sorin only, still owned"))
        rolls = roll_entries_after_presses(text)
        checked = 0
        for k, chest in enumerate(chests):
            name = f"{SORIN_CHESTS[k][0]} chest {SORIN_CHESTS[k][1]}" if k < len(SORIN_CHESTS) else "boss chest"
            got = {tuple(map(int, e.split(" ", 1)[0].split(":"))) for e in (rolls[k] if k < len(rolls) else set())}
            if not got:
                out.append((name != "boss chest", f"{bot}: {name} gave no roll (mimic or not reached)"))
                continue
            _, _, pa, pb = chest.get_chest_header()
            want = set(model.roll(chest.get_chest_drops(), pa, pb, cid))
            checked += 1
            mine = len(got & S.item_keys())
            out.append((got == want, f"{bot}: {name} lists {len(got)} items for character {cid}, "
                                     f"{mine} of them Sorin's; model {len(want)}"
                                     + (f"; only in game {sorted(got - want)}, only in model "
                                        f"{sorted(want - got)}" if got != want else "")))
        out.append((checked >= 3, f"{bot}: {checked} chest lists compared; want 3+"))
    return out


# ---- Balance harness -------------------------------------------------------------------

BALANCE_CHARS = {1: "Soma", 2: "Alucard", 3: "Jonathan", 4: "Julius", 5: "Richter", 6: "Shanoa",
                 7: "Charlotte", 8: "Yoko", 9: "Maria", 10: "Simon", 11: "Fuma", 12: "Sorin"}


def probe(label: str, steps: list[dict], settle_ms: int = 700, game: bool = False) -> list[dict]:
    return [{"do": "probe", "op": "start", "label": label}, *steps,
            {"do": "wait", "ms": settle_ms, "game": game}, {"do": "probe", "op": "stop"}]


# Charge time of each of his swords (kSwords in sorin_gear_core.h), x the 0.55 s of a plain draw.
def sorin_charges() -> dict[int, float]:
    """Charge time of every sword against the starting one, read from the game's own table (kDrawTraits)."""
    head = (Path(__file__).resolve().parents[1] / "recomp_build/pkg/src/src/sorin_gear_core.h").read_text(encoding="utf-8")
    rows = {int(n): int(c) / 100 for c, n in re.findall(r"\{\d+, (\d+), \d+, \d+\},\s*// (\d+) ", head)}
    borrowed = int(re.search(r"kBorrowedTraits = \{\d+, (\d+),", head).group(1)) / 100
    rows |= {i + k: rows[i] for i in range(175, 180) for k in (5, 10)}  # their +1 / +2
    rows |= {i: rows[191] for i in range(192, 195)} | {190: rows[165]}  # blunt
    return {i: borrowed for i in range(1, 165)} | rows


SORIN_CHARGE = sorin_charges()


def sorin_loops(weapon: int, n: int, gap: int = 50) -> list[tuple[str, list[dict], list[dict], int]]:
    """[(name, steps before, the loop, settle ms)]: Sorin's skills used over and over, n draws each.
    gap: real ms between presses; a crowded room runs slower and needs more to see each one."""
    tap = {"do": "press", "ms": gap + 10, "gap_ms": gap + 10}
    ready = 0.55 * SORIN_CHARGE.get(weapon, 1.0)  # the game's own swords: plain draw

    def draw(charge: float) -> list[dict]:
        return [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": round(charge, 3)},
                {"do": "release", "button": "X"}, {"do": "wait", "ms": gap}]
    rest = [{"do": "wait", "ms": 36000}]  # MP back to full, or a loop runs dry halfway
    return [("mash_blades", rest, [{"do": "press", "button": "Up+Y", "ms": gap * 2}, {"do": "wait", "ms": gap * 100}], 700),
            ("mash_perfect", [], draw(ready + 0.03) * n, 700),
            ("mash_draw", [], draw(ready + 0.3) * n, 700),
            ("mash_far", rest, [{**tap, "button": "Y", "count": 1500 // gap - 5}], 700),
            ("mash_dash", rest, [{**tap, "button": "Right+B", "count": 1500 // gap - 5}], 700),
            ("mash_awake", rest + [{"do": "sorin", "focus": 5}, {"do": "wait", "ms": 200},
                                   {"do": "press", "button": "B", "ms": gap * 2, "gap_ms": 700 + gap * 4}],
             draw(ready * 0.85 + 0.03) * n, 700)]


def balance_data():
    sys.path.insert(0, str(Path(__file__).resolve().parent))  # an embedded Python does not add it
    import balance_model
    return balance_model.Data(SANDBOX / "game" / "assets" / "data",
                              SANDBOX / "user_data" / "0000000000000000" / "58410A7A" / "00000002")


def balance_runs(args: argparse.Namespace) -> list[tuple[str, int, int | None]]:
    """[(label, character id, weapon id or None)]: --cast, or one run per --weapons "char:id,id;char:id"."""
    if not args.weapons:
        return [(BALANCE_CHARS[c], c, None) for c in parse_chapters(args.cast, 12)]
    out = []
    parts = args.weapons.split(";")
    if parts[0] == "auto":  # the strongest vanilla weapon of every class each character can hold
        for cid in parse_chapters(args.cast, 11):
            best: dict = {}
            for wid, w in balance_data().weapons.items():
                if w.mask >> (cid - 1) & 1 and not w.custom and w.atk2 > best.get(w.cls, (0,))[0]:
                    best[w.cls] = (w.atk2, wid)
            out += [(f"{BALANCE_CHARS[cid]}#{wid}", cid, wid) for _, wid in sorted(best.values(), reverse=True)]
        parts = parts[1:]
    for part in parts:
        cid, ids = part.split(":")
        out += [(f"{BALANCE_CHARS[int(cid)]}#{w}", int(cid), int(w)) for w in ids.split(",")]
    return out


def balance_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One solo bot plays every character in --cast in the stage's empty first room and records what
    each button does (swing speed, reach, damage, MP, movement), with the attack probe."""
    steps = list(BOOT)
    tap = {"do": "press", "ms": 60, "gap_ms": 60}
    ch = args.probe_chapter
    for who, cid, weapon in balance_runs(args):
        steps += [{"do": "set_char", "char": cid}]
        gear = dict(balance_gear(cid, args))
        if weapon is not None:
            gear[0] = 51 + weapon
        steps += [{"do": "set_equip", "char": cid, "slot": s, "gid": g} for s, g in gear.items()]
        # The prep screen reads the character once, when it opens, so it is set at the main menu.
        steps += [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 2500},
                  {"do": "launch", "chapter": ch, "hard": False},
                  {"do": "wait_for", "state": "chapter", "n": ch, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                  {"do": "wait", "ms": 5000},
                  {"do": "state"}]
        steps += probe(f"{who} mash_X", [{**tap, "button": "X", "count": 60}])
        if cid == 12:
            for name, before, loop, settle in sorin_loops(weapon or 170, 8):
                steps += before + probe(f"{who} {name}", loop, settle)
            steps += [END_FORM, {"do": "wait", "ms": 1500}]
        if weapon is None:
            steps += probe(f"{who} mash_Y", [{**tap, "button": "Y", "count": 40}])
            steps += [{"do": "wait", "ms": 3000}]
            for b in ("X", "Y", "B", "LB", "Up+X", "Up+Y", "Down+X"):
                steps += probe(f"{who} tap_{b}", [{"do": "press", "button": b, "ms": 80, "gap_ms": 1500}])
            steps += probe(f"{who} mash_B", [{**tap, "button": "B", "count": 40}], 2500)
            steps += probe(f"{who} hold_X", [{"do": "press", "button": "X", "ms": 2000, "gap_ms": 1000}])
            steps += probe(f"{who} jump_X", [{"do": "press", "button": "A", "ms": 200, "gap_ms": 50},
                                             {**tap, "button": "X", "count": 6}])
            steps += probe(f"{who} jump", [{"do": "press", "button": "A", "ms": 500, "gap_ms": 700}])
            steps += probe(f"{who} walk", [{"do": "stick", "x": 1, "y": 0, "ms": 700}], 200)
            steps += probe(f"{who} rest", [{"do": "wait", "ms": 5000}], 0)
        if args.vs_boss:  # the same mash on the boss: real hits, to check the numbers above
            steps += [{"do": "track_enemy", "name": BOSS_CODE[ch]}, {"do": "warp_boss", "chapter": ch},
                      {"do": "wait", "ms": 4000}]
            for r in range(4):
                steps += [{"do": "warp_enemy", "dx": -40, "dy": -48}, {"do": "stick", "x": 1, "y": 0, "ms": 80}]
                steps += probe(f"{who} boss{r}", [{**tap, "button": "X", "count": 20}], 300)
            if cid == 12:  # what really connects on a boss that stands still (weak sword: it must not reach half HP)
                for name, before, loop, settle in sorin_loops(weapon or 170, 5, 180):
                    if name == "mash_dash":
                        continue  # one dash carries him past; sorin_moves checks it
                    steps += before + [{"do": "boss_hp_set", "frac": 1.0},
                                       {"do": "warp_enemy", "dx": -40 if name == "mash_blades" else -90, "dy": -20},
                                       {"do": "enemy_hold"}, {"do": "stick", "x": 1, "y": 0, "ms": 60}]
                    steps += probe(f"{who} boss_{name[5:]}", loop, settle)
                    steps += [{"do": "enemy_hold", "on": False}]
        steps += [{"do": "return_lobby"},
                  {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000},
                  {"do": "wait", "ms": 2500},
                  {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


def balance_gear(cid: int, args: argparse.Namespace) -> list[tuple[int, int]]:
    """[(slot, global item id)] for --gear; empty = what the sandbox save wears."""
    if args.gear == "save":
        return []
    data = balance_data()
    import balance_model as bm
    who = next((c for c in data.chars if c.cid == (2 if cid == 12 else cid)), None)  # Sorin: Alucard's armour
    return bm.loadout(data, who, args.gear, 0).slots if who else []


PROBE_HEAD = re.compile(r"\[probe\] (\S+) (\S+) attacks=(\d+) hits=(\d+) frames=(\d+) secs=([\d.]+) "
                        r"mp=([-\d.]+)->([-\d.]+) min=([-\d.]+) moved=\((-?\d+),(-?\d+)\) char=(\d+)")
PROBE_ATK = re.compile(r"\[probe-atk\] (\S+) (\S+) t=([\d.]+)\.\.([\d.]+) frames=(\d+) dmg=(\d+) rehit=([-\d.]+) "
                       r"owner=(\S+) id=(\S+) flags=(\S+) shape=\d+ box=\((-?\d+),(-?\d+),(-?\d+),(-?\d+)\)")
PROBE_MP = re.compile(r"\[probe-mp\] (\S+) (\S+) t=([\d.]+) cost=([\d.]+)")
PROBE_HIT = re.compile(r"\[probe-hit\] (\S+) (\S+) t=([\d.]+) enemy=(\S+) drop=([-\d.]+)")
SHOT_REHIT = 0.02  # a shot that vanishes on its first hit has a one-frame re-hit time


def hits_on_target(attacks: list[dict]) -> list[tuple[float, int]]:
    """[(time, damage)] one enemy standing in reach takes. After a hit, the same attack id can hit again
    only when its re-hit time is over, also through the other boxes of the swing (seen on Astarte:
    Muramasa's blade and its slash effect overlap and hit once per swing). Shots count one by one."""
    last: dict = {}
    out = []
    for a in sorted(attacks, key=lambda a: a["t"]):
        key, end = a["id"], a["t"] + a["active"]
        if a["rehit"] <= SHOT_REHIT:
            out.append((a["t"], a["dmg"]))
            continue
        t = max(a["t"], last.get(key, -9.0) + a["rehit"])
        while t <= end + 1e-3:
            out.append((round(t, 3), a["dmg"]))
            last[key] = t
            t += a["rehit"]
    return sorted(out)


def balance_parse(text: str) -> dict:
    """{character: {move: {...measured numbers...}}} from a bot log."""
    out: dict = {}
    for m in PROBE_HEAD.finditer(text):
        out.setdefault(m.group(1), {})[m.group(2)] = {
            "secs": float(m.group(6)), "frames": int(m.group(5)), "mp": round(float(m.group(7)) - float(m.group(9)), 1),
            "mp_end": float(m.group(8)), "moved": [int(m.group(10)), int(m.group(11))],
            "char": int(m.group(12)), "mp_gain": round(float(m.group(8)) - float(m.group(7)), 2), "attacks": [], "real_hits": [], "spent": []}
    for m in PROBE_ATK.finditer(text):
        mv = out.get(m.group(1), {}).get(m.group(2))
        if mv is not None:
            t0, t1 = float(m.group(3)), float(m.group(4))
            mv["attacks"].append({"t": t0, "active": round(t1 - t0, 3), "dmg": int(m.group(6)),
                                  "rehit": float(m.group(7)), "owner": m.group(8), "id": m.group(9),
                                  "flags": m.group(10), "box": [int(m.group(k)) for k in range(11, 15)]})
    for m in PROBE_MP.finditer(text):
        mv = out.get(m.group(1), {}).get(m.group(2))
        if mv is not None:
            mv["spent"].append([float(m.group(3)), float(m.group(4))])
    for m in PROBE_HIT.finditer(text):
        mv = out.get(m.group(1), {}).get(m.group(2))
        if mv is not None:
            mv["real_hits"].append([float(m.group(3)), float(m.group(5))])
    for moves in out.values():
        for name, mv in moves.items():
            hits = hits_on_target(mv["attacks"])
            mv["hits"], mv["damage"] = len(hits), sum(d for _, d in hits)
            if re.match(r"mash|w\d+$|xy?\d+$", name) and hits:
                window = mv["secs"] - 0.8 - (1.8 if name == "mash_B" else 0.0) - hits[0][0]
                inside = [d for t, d in hits if t < hits[0][0] + window]
                mv["hps"], mv["dps"] = round(len(inside) / window, 2), round(sum(inside) / window, 1)
    return out


def balance_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for name, text in logs.items():
        got = balance_parse(text)
        timing = {}
        for who, cid, weapon in balance_runs(args):
            moves = got.get(who, {})
            best = max((moves.get(k, {}) for k in ("mash_X", "mash_Y")), key=lambda m: m.get("dps", 0), default={})
            top = max((a["dmg"] for a in best.get("attacks", [])), default=0)
            results.append((best.get("hps", 0) > 0, f"{who}: {len(moves)} moves probed, attack {top} per hit, "
                                                    f"{best.get('hps', 0)} hits/s, {best.get('dps', 0)} damage/s"))
            seen = {m["char"] for m in moves.values()}
            results.append((seen == {cid}, f"{who}: the game really played character id {sorted(seen)}, want {cid}"))
            if best.get("hps"):
                # hits/s in units of the weapon's own attack, so weaker extra hits count for less
                rate = {"hps": round(best["dps"] / top, 3), "reach": max(a["box"][2] for a in best["attacks"])}
                if weapon is None:
                    timing.setdefault(who, {})["attack_hps"] = rate["hps"]
                else:
                    name_ = re.sub(r" \+\d$", "", balance_data().weapons[weapon].name)
                    timing.setdefault(BALANCE_CHARS[cid], {}).setdefault("weapons", {})[name_] = rate
            real = [h for k, m in moves.items() if k.startswith("boss") for h in m["real_hits"]]
            if real:
                results.append((True, f"{who}: {len(real)} real boss hits, damage {sorted({h[1] for h in real})}"))
        (BOTS / "balance_probe.json").write_text(json.dumps(got, indent=1), encoding="utf-8")
        (BOTS / "balance_timing.json").write_text(json.dumps(timing, indent=1), encoding="utf-8")
        results.append((True, f"{name}: wrote {BOTS / 'balance_probe.json'} and balance_timing.json "
                              f"(for balance_model.py --timing)"))
    return results


# ---- lab: one stage per character, everything else changed on the spot --------------------------------

LAB_SKILLS = 4
LAB_SORIN = (165, 170, 174, 177, 194, 240)  # one per kind of draw: plain, quick, heavy, blunt, the Yamato
LAB_SKILL_SLOT = 8  # what the B button uses


def lab_plan(cid: int, args: argparse.Namespace) -> tuple[list[int], list[tuple[str, int]]]:
    """(weapon ids, [(skill name, global id)]) worth measuring: the best weapon of every class, the best skills
    with the strongest armour and with the magic armour."""
    import balance_model as bm
    data = balance_data()
    if cid == 12:
        return list(LAB_SORIN), []
    who = next(c for c in data.chars if c.cid == cid)
    best: dict = {}
    for w in data.weapons.values():
        if w.mask & who.bit and not w.custom and w.atk2 > best.get(w.cls, (0,))[0]:
            best[w.cls] = (w.atk2, w.iid)
    gid = {s.name: s.gid for s in data.skills + data.arts}
    skills: dict = {}
    for stat in (0, 1):
        ranked = [s for s in bm.loadout(data, who, "end", stat).skills if s[3] > 0]
        by_mp = sorted(ranked, key=lambda s: -s[1] / s[3])  # damage per MP counts as much as damage per cast
        for pair in zip(ranked[:LAB_SKILLS], by_mp[:LAB_SKILLS]):
            for s in pair:
                skills.setdefault(s[0], gid[s[0]])
    return [i for _, i in sorted(best.values(), reverse=True)[:7]] + ([240] if data.weapons[240].mask & who.bit else []), list(skills.items())[:2 * LAB_SKILLS]


def lab_place(dx: int) -> list[dict]:
    return [{"do": "warp_enemy", "dx": -dx, "dy": -20}, {"do": "stick", "x": 1, "y": 0, "ms": 60}, {"do": "wait", "ms": 400}]


def lab_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Per character: one stage, the boss held still with endless HP, then every weapon and skill in turn; with
    --live also a boss that moves (what misses) and its attacks (what hurts)."""
    steps = list(BOOT)
    tap = {"do": "press", "ms": 60, "gap_ms": 60, "game": True}
    ch = args.probe_chapter
    data = balance_data()
    for cid in parse_chapters(args.cast, 12):
        who = BALANCE_CHARS[cid]
        weapons, skills = lab_plan(cid, args)
        steps += [{"do": "set_char", "char": cid}]
        for s in data.skills + data.arts:
            if s.gid in dict((g, n) for n, g in skills):
                kind = next(k for k in sorted(LAB_KINDS, reverse=True) if s.gid >= k)
                if LAB_KINDS[kind] in (5, 9, 10, 11):
                    steps += [{"do": "set_mastery", "char": cid, "category": LAB_KINDS[kind], "first": s.gid - kind, "level": 9}]
        gear = dict(balance_gear(cid, args))
        steps += [{"do": "set_equip", "char": cid, "slot": s, "gid": g} for s, g in gear.items()]
        steps += [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 2500},
                  {"do": "launch", "chapter": ch, "hard": False},
                  {"do": "wait_for", "state": "chapter", "n": ch, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                  {"do": "wait", "ms": 4000},
                  {"do": "track_enemy", "name": BOSS_CODE[ch]}, {"do": "warp_boss", "chapter": ch},
                  {"do": "wait", "ms": 4000}, {"do": "dummy"}]
        place = lab_place(45)
        if not args.live:
            steps += [{"do": "warp_enemy", "dx": -45, "dy": -20}, {"do": "enemy_hold"}]
            if args.both_hands:  # does a second weapon on Y add hits? (Shanoa's two glyphs)
                for w in weapons:
                    steps += [{"do": "equip_now", "slot": 0, "gid": 51 + w}, {"do": "equip_now", "slot": 1, "gid": 51 + w}, *place]
                    steps += probe(f"{who} x{w}", [{**tap, "button": "X", "count": 40}], 500, True)
                    steps += place + probe(f"{who} xy{w}", [{**tap, "button": b} for b in ("X", "Y")] * 20, 500, True)
                weapons = skills = []
            for w in weapons:
                steps += [{"do": "equip_now", "slot": 0, "gid": 51 + w}, *place]
                steps += probe(f"{who} w{w}", [{**tap, "button": "X", "count": 40}], 500, True)
                if cid == 12:
                    steps += lab_sorin(who, w, place)
            for name, gid in skills:
                steps += [{"do": "equip_now", "slot": LAB_SKILL_SLOT, "gid": gid}]
                for dx in (45, 130):  # some shots start past an enemy that stands close
                    steps += [{"do": "mana_full"}, *lab_place(dx)]
                    # 20 presses = 2.4 s: a skill cast once in that time takes at least so long
                    steps += probe(f"{who} s{gid}_{dx}", [{**tap, "button": "B", "count": 20}], 1500, True)
            if skills:
                steps += probe(f"{who} rest", [{"do": "wait", "ms": 5000, "game": True}], 0)
            steps += [{"do": "enemy_hold", "on": False}]
        else:
            if args.arena:
                steps += [{"do": "arena", "label": f"{who} ch{ch}"}]
            picked = dict(p.split(":") for p in args.weapons.split(";")) if args.weapons else {}
            for w in map(int, picked[str(cid)].split(",")) if str(cid) in picked else weapons[:1]:
                steps += [{"do": "equip_now", "slot": 0, "gid": 51 + w}]
                for r in range(10):
                    steps += [{"do": "warp_enemy", "dx": (-1 if r % 2 else 1) * 45, "dy": -20},
                              {"do": "stick", "x": 1 if r % 2 else -1, "y": 0, "ms": 60}]
                    steps += probe(f"{who} w{w}_live{r}", [{**tap, "button": "X", "count": 18}], 300, True)
                    if cid == 12:
                        steps += [{"do": "warp_enemy", "dx": (-1 if r % 2 else 1) * 45, "dy": -20},
                                  {"do": "stick", "x": 1 if r % 2 else -1, "y": 0, "ms": 60}]
                        steps += probe(f"{who} w{w}_livedraw{r}", sorin_draw(0.55 * SORIN_CHARGE.get(w, 1.0) + 0.03) * 3, 300, True)
            steps += [{"do": "arena", "on": False}]
        steps += [{"do": "dummy", "on": False}, {"do": "return_lobby"},
                  {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000},
                  {"do": "wait", "ms": 2500},
                  {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


LAB_KINDS = {1551: 5, 1651: 6, 1851: 7, 1861: 8, 2061: 9, 2161: 10, 2211: 11, 2221: 12}  # first global id -> category


def sorin_draw(charge: float, extra: str = "") -> list[dict]:
    press = [{"do": "press", "button": extra, "ms": 60, "gap_ms": 20, "game": True}] if extra else []
    return [{"do": "hold", "button": "X"}, {"do": "wait", "ms": 60, "game": True}, *press,
            {"do": "sorin", "charge": round(charge, 3)}, {"do": "release", "button": "X"}, {"do": "wait", "ms": 60, "game": True}]


def lab_sorin(who: str, weapon: int, place: list[dict]) -> list[dict]:
    """His full rotation on the target, starting with full MP: blades up, distant cuts while charging, perfect draws."""
    ready, draw = 0.55 * SORIN_CHARGE.get(weapon, 1.0), sorin_draw
    rest = [{"do": "mana_full"}, {"do": "sorin", "focus": 0}]
    out = place + probe(f"{who} w{weapon}_perfect", draw(ready + 0.03, "") * 10)
    out += place + probe(f"{who} w{weapon}_late", draw(ready + 0.3, "") * 6)
    out += rest + place + probe(f"{who} w{weapon}_full", (draw(ready + 0.03, "Up+Y") + draw(ready + 0.03, "Y") * 4) * 3)
    return out


def lab_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Writes lab.json: {character: {weapons: {name: {hps, reach, hit}}, skills: {name: {secs, hits, power}}, mp_per_s}}."""
    data = balance_data()
    names = {s.gid: s for s in data.skills + data.arts}
    out, results = {}, []
    for text in logs.values():
        got = balance_parse(text)
        for cid in parse_chapters(args.cast, 12):
            who = BALANCE_CHARS[cid]
            moves = got.get(who, {})
            mine: dict = {"weapons": {}, "skills": {}, "moves": {}}
            regen = []
            for label, mv in moves.items():
                real = mv["real_hits"]
                total = sum(d for _, d in real)
                if m := re.fullmatch(r"w(\d+)", label):
                    # The rate from his own boxes (a boss that sways out of reach must not count); real hits confirm it.
                    top = max((a["dmg"] for a in mv["attacks"]), default=0)
                    if top and mv.get("hps"):
                        mine["weapons"][re.sub(r" \+\d$", "", data.weapons[int(m.group(1))].name)] = {
                            "hps": round(mv["dps"] / top, 3), "hit": top, "real_hits": len(real),
                            "reach": max((a["box"][2] for a in mv["attacks"]), default=0)}
                elif m := re.fullmatch(r"s(\d+)_(\d+)", label):
                    s = names[int(m.group(1))]
                    at = [t for t, _ in mv["spent"]]
                    casts = len(at)
                    gaps = sorted(b - a for a, b in zip(at, at[1:]))
                    hit = len(real) / casts if casts else 0.0
                    if hit and hit > mine["skills"].get(s.name, {}).get("hits", 0.0):
                        mine["skills"][s.name] = {"from": int(m.group(2)), "casts": casts, "secs": round(gaps[len(gaps) // 2], 2) if gaps else 2.4,
                                                  "per_cast": round(total / casts, 1), "hits": round(hit, 2),
                                                  "power": max((a["dmg"] for a in mv["attacks"]), default=0)}
                elif label.startswith("rest"):
                    end, start = mv["mp_end"], mv["mp_end"] - mv.get("mp_gain", 0.0)
                    if end > start:
                        regen.append((end - start) / mv["secs"])
                else:
                    mine["moves"][label] = {"secs": mv["secs"], "mp": mv["mp"], "real": real}
            if regen:
                mine["mp_per_s"] = round(sorted(regen)[len(regen) // 2], 3)
            out[who] = mine
            weapons, skills = lab_plan(cid, args)
            for label, mv in moves.items():
                if re.fullmatch(r"xy?\d+", label):
                    results.append((True, f"{who}: {label} {mv.get('hps')} hits/s, {mv.get('dps')} damage/s, {len(mv['real_hits'])} real hits"))
            for kind in ("live", "livedraw") if args.live else ():
                share: dict = {}
                for label, mv in moves.items():
                    if m := re.fullmatch(r"(w\d+)_" + kind + r"\d+", label):
                        a, b_ = share.get(m.group(1), (0, 0))
                        share[m.group(1)] = (a + len(mv["real_hits"]), b_ + len(hits_on_target(mv["attacks"])))
                for w, (a, b_) in share.items():
                    results.append((True, f"{who}: {w} {kind} on a moving boss: {a} of {b_} hits connect"))
            if not args.live:
                results.append((len(mine["weapons"]) >= max(len(weapons) - 1, 1), f"{who}: {len(mine['weapons'])} of {len(weapons)} "
                                f"weapons, {len(mine['skills'])} of {len(skills)} skills hit, MP {mine.get('mp_per_s')} per s"))
        arena = ARENA_LINE.findall(text)
        if arena:
            (BOTS / f"arena_ch{args.probe_chapter}.txt").write_text("\n".join(arena), encoding="utf-8")
            results.append((True, f"{len(arena)} arena samples"))
    (BOTS / "lab.json").write_text(json.dumps(out, indent=1), encoding="utf-8")
    return results + [(True, f"wrote {BOTS / 'lab.json'} (balance_lab.py --timing / --check)")]


ARENA_LINE = re.compile(r"\[arena\] (.*)")

# mastery_growth: (label, character id, listed (category, sub ids), extra (category, first, count),
# weapon growth part all extras add, skill slot (8 = the B button), skills to hit the boss with one by one)
GROWTH_RUNS = [
    ("Julius", 4, (5, range(6)), (5, 12, 5), 20 / 57, 8, [1563, 1564, 1565, 1566, 1567]),
    ("Shanoa", 6, (9, range(4)), (9, 4, 4), 0.25, 8, [2066, 2067, 2068]),  # Magnes: always on its own slot
    ("Maria", 9, (11, (0, 1, 2, 4)), (11, 3, 1), 9 / 36, 8, [2211]),  # Xuan Wu: always on its own slot
    ("Charlotte", 7, (8, [i for i in range(23) if i != 17]), (8, 23, 3), 27 / 198, 8, [1884]),
    ("Jonathan", 3, (5, range(12)), (5, 12, 5), 20 / 57, 8, [1563]),
    ("Richter", 5, (5, range(6)), (5, 12, 5), 20 / 57, 8, [1563]),
    ("Simon", 10, (5, (0, 1, 2, 3, 5)), (5, 12, 5), 20 / 50, 8, [1563]),  # Vampire Killer 10..60
]
# Do no damage, so they never gain XP: once owned they count at the average level of the listed skills.
GROWTH_NO_XP = {(9, 4), (11, 3)}  # Magnes, Xuan Wu
# character id -> (weapon, extra levels, vanilla attack, attack now) with the listed skills at level 5, the
# no-XP skill owned at level 1 and the other extras not owned
GROWTH_MID = {6: (15, 5.0, 23.111, 24.431), 9: (77, 5.0, 21.556, 26.694)}


def growth_runs(args: argparse.Namespace) -> list:
    """The characters in --cast (default: all), so two rooms can share the run."""
    return [r for r in GROWTH_RUNS if r[1] in parse_chapters(args.cast, 12)]


def mastery_growth_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One solo bot per character: every skill at level 9, then each extra skill used on the Ch1 boss."""
    steps = list(BOOT)
    for who, cid, (cat, subs), (xcat, first, count), _, slot, skills in growth_runs(args):
        for gid in (["mid"] if cid in GROWTH_MID else []) + skills:
            mid = gid == "mid"
            steps += [{"do": "set_char", "char": cid}]
            steps += [{"do": "set_mastery", "char": cid, "category": cat, "first": s, "level": 5 if mid else 9} for s in subs]
            steps += [{"do": "set_mastery", "char": cid, "category": xcat, "first": s,
                       "level": 9 if not mid else 1 if (xcat, s) in GROWTH_NO_XP else 0}
                      for s in range(first, first + count)]
            if not mid:
                steps += [{"do": "set_equip", "char": cid, "slot": slot, "gid": gid}]
            steps += [{"do": "mark", "name": f"growth_{who}_{gid}"},
                      {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                      {"do": "wait", "ms": 2500},
                      {"do": "launch", "chapter": 1, "hard": False},
                      {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                      {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                      {"do": "wait", "ms": 5000},
                      {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1},
                      {"do": "wait", "ms": 4000}]
            for b in ("Y", "RB", "X") if mid else ("Y", "B", "LB", "RB", "LT", "RT", "Up+Y", "Down+Y", "Up+B", "Down+B",
                                              "Up+X", "X"):
                steps += [{"do": "warp_enemy", "dx": -40, "dy": -48}, {"do": "stick", "x": 1, "y": 0, "ms": 80},
                          {"do": "log", "text": f"growth button {b}"},
                          {"do": "press", "button": b, "ms": 80, "gap_ms": 900, "count": 2}]
            steps += [{"do": "return_lobby"},
                      {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000},
                      {"do": "wait", "ms": 2500},
                      {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000},
                      {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


# Sorin's leveling skills: name in the log and what uses it (the counter: crouch + B, then into the boss's touch).
SORIN_SKILLS = [("Dash Cut", [{"do": "press", "button": "Right+B", "ms": 200}]),
                ("Rising Cut", [{"do": "warp_enemy", "dx": -35, "dy": -20, "face": True, **CH1_ROOM}, NOT_TURNING, {"do": "wait", "ms": 500},
                                {"do": "press", "button": "Up+B", "ms": 200}]),
                ("Distant Cut", [{"do": "warp_enemy", "dx": -200, "dy": -20, **CH1_ROOM}, {"do": "wait", "ms": 300},  # not nearer than far_near
                                 {"do": "press", "button": "Y", "ms": 80}, {"do": "wait", "ms": 1500}, {"do": "press", "button": "Y", "ms": 1500}]),  # quick, then charged
                ("Orbiting Blades", [{"do": "press", "button": "RB", "ms": 200}]),
                # He takes the stance (5 s long, see sorin_counter_prepare) beside the held boss, then is put into its body: that touch is the hit he catches. Crouching next to
                # it is not enough, in some of its poses the body is above him. God mode is off until it is answered.
                ("Counter Draw", [{"do": "god", "on": False}, {"do": "hold", "button": "Down"}, {"do": "wait", "ms": 500, "game": True}, {"do": "press", "button": "B", "ms": 60, "gap_ms": 20, "game": True},
                                  {"do": "warp_enemy", "dx": -20, "dy": -8, **CH1_ROOM}, {"do": "wait", "ms": 900, "game": True}, {"do": "god"},
                                  {"do": "release", "button": "Down"}, {"do": "wait", "ms": 1500}, {"do": "warp_enemy", "dx": -110, "dy": -20, **CH1_ROOM}, {"do": "wait", "ms": 800}] * 2)]
SORIN_SKILL_POWER = (0.80, 1.28)  # damage at level 1 and level 15 (kPowerFirst, kPowerTop in sorin_skills_core.h)
SORIN_SKILL_ID = 40  # the first of six, in his row of the save's experience


def sorin_skills_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Sorin uses each skill on the Ch1 boss with its level at 1, then at 15, then lands swings while awakened."""
    def level(n: int) -> list[dict]:
        if n == 1:
            return [{"do": "set_mastery", "char": 12, "category": 10, "first": SORIN_SKILL_ID, "count": 6, "level": 1}]
        return [{"do": "skill_level", "char": 12, "category": 10, "id": SORIN_SKILL_ID + k, "level": n, "less": 0} for k in range(6)]
    steps = BOOT + [{"do": "set_char", "char": 12}, {"do": "set_equip", "char": 12, "slot": 0, "gid": 51 + 168},  # strong enough for 0.3 x attack to grow
                    {"do": "unlock_levels", "tier": 2}] + level(1)
    steps += [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
              {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
              {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
              {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
              {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
    ready = [{"do": "god"}, {"do": "boss_hp_set", "frac": 1.0}, {"do": "hp", "delta": 999}, {"do": "sorin", "focus": 0}, {"do": "enemy_hold"},
             {"do": "warp_enemy", "dx": -110, "dy": -20, **CH1_ROOM}, {"do": "wait", "ms": 300}, NOT_TURNING]
    # This boss breaks the floor sooner or later (setting its HP back doesn't stop that) and both fall. So the counter, which needs
    # the boss beside him, comes first at both levels and the blades last.
    def rounds(n: int, names: list[str]) -> list[dict]:
        out = []
        for name in names:
            out += level(n) + ready + [{"do": "log", "text": f"skill {name} at {n}"}] + dict(SORIN_SKILLS)[name] + [{"do": "wait", "ms": 6000}]
        return out
    names = [name for name, _ in SORIN_SKILLS if name != "Counter Draw"]
    steps += rounds(1, ["Counter Draw"]) + rounds(15, ["Counter Draw"]) + rounds(1, names)
    steps += level(1) + ready + [{"do": "log", "text": "skill Awakened Form at 1"}, {"do": "sorin", "focus": 5},
                                 {"do": "wait", "ms": 200}, {"do": "press", "button": "B", "ms": 200},
                                 {"do": "wait", "ms": 2500}, {"do": "warp_enemy", "dx": -70, "dy": -20, **CH1_ROOM},
                                 {"do": "press", "button": "X", "ms": 80, "gap_ms": 700, "count": 5}]
    steps += [{"do": "wait", "ms": 1500}, END_FORM, {"do": "wait", "ms": 1500}] + \
        rounds(15, [n for n in names if n != "Orbiting Blades"] + ["Orbiting Blades"])
    return steps + [{"do": "wait", "ms": 2000}, {"do": "log", "text": "skill end"}, {"do": "state"}]


def sorin_skills_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    parts = re.split(r"skill ([A-Z][A-Za-z ]+) at (\d+)|skill end", logs.get("bot1", ""))
    seen = {(parts[k], int(parts[k + 1])): parts[k + 2] for k in range(1, len(parts) - 2, 3) if parts[k]}
    names = [s[0] for s in SORIN_SKILLS]
    out = []
    for name in names + ["Awakened Form"]:
        text = seen.get((name, 1), "")
        xp = [int(x) for x in re.findall(rf"sorin skill {name} hits \d+ xp (\d+)", text)]
        out.append((bool(xp) and xp == sorted(xp) and xp[-1] > 0, f"{name}: its hits give it XP: {xp}"))
        if name == "Awakened Form":
            continue
        wrong = [o for o in names if o != name and f"sorin skill {o} hits" in text]
        out.append((not wrong, f"{name}: no other skill gains from it {wrong}"))
        # What lands also depends on the boss (the same cut can land at half or double), so only what the hits ask for is
        # compared, and only the same kind of hit: a touch of a circling blade is not a fired one.
        asked = [[(float(a), float(p), int(l)) for a, p, l in
                  re.findall(rf"sorin skill {name} asks \d+: attack ([\d.]+) power ([\d.]+) level (\d+)", seen.get((name, n), ""))] for n in (1, 15)]
        low, high = SORIN_SKILL_POWER
        # The counter's second round has one diamond more, which adds 2%: only a hit that both levels have counts.
        at_low = [p / (low + (high - low) * (l - 1) / 14) for _, p, l in asked[0]]
        both = [v for v in asked[1] if any(abs(v[1] / high - p) < 0.001 for p in at_low)]
        atk, top, level = max(both or asked[1], key=lambda v: v[1], default=(0.0, 0.0, 0))
        same = [(a, p, l) for a, p, l in asked[0] if abs(p / (low + (high - low) * (l - 1) / 14) - top / high) < 0.001]  # he may level up on the way
        out.append((level == 15 and any(l < 9 for _, _, l in same),
                    f"{name}: its hardest hit asks for {top} x attack {atk} at level {level}, the same hit before (attack, power, level): {same[:2]}, want x{high / low:.2f} from level 1"))
        landed = [re.findall(r"sorin landed (\d+)", seen.get((name, n), "")) for n in (1, 15)]
        if name == "Rising Cut":
            out.append((all(len(x) >= 3 for x in landed), f"{name}: all three cuts land at both levels ({[len(x) for x in landed]})"))
        out.append((all(landed), f"{name}: landed at level 1 and 15 (for reading only): {landed}"))
    return out


NINE_ROUNDS = {  # label: skill, buttons, hits below level 9 (the blades: how many fly; the awakened form: bright diamonds), Fx number in sorin_moves_fx.h
    "counter": ("Counter Draw", SORIN_SKILLS[-1][1], 2, 1),
    "dash": ("Dash Cut", SORIN_SKILLS[0][1], 3, 3),
    "rise": ("Rising Cut", SORIN_SKILLS[1][1], 3, 12),
    "far": ("Distant Cut", [{"do": "press", "button": "Y", "ms": 80}], 4, 2),
    "far_big": ("Distant Cut", [{"do": "hold", "button": "Y"}, {"do": "sorin", "charge": 0.9}, {"do": "release", "button": "Y"}], 7, 2),
    "blades": ("Orbiting Blades", [{"do": "press", "button": "RB", "ms": 200}, {"do": "wait", "ms": 1500}, {"do": "press", "button": "RB", "ms": 200}], 4, 4),
    "awaken": ("Awakened Form", [{"do": "sorin", "focus": 5}, {"do": "wait", "ms": 200}, {"do": "press", "button": "B", "ms": 200}], 0, None),
}


def sorin_level9_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Sorin uses each skill once (the counter twice, one may catch nothing) on the held Ch1 boss at level 8, then at level 9; the guest only watches."""
    steps = into_room(role, args.bots)
    if role == "host":
        at = len(BOOT)
        steps[at:at] = [{"do": "roster", "select": 12}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "god"}, {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000}]
    if role == "host":
        steps += [{"do": "sorin", "label": "on", "boxes": bool(args.sorin_boxes)}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
                  {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
        for label, (skill, acts, *_) in NINE_ROUNDS.items():
            for n in (8, 9):
                if n < 9:  # skill_level only takes 9 to 15
                    steps += [{"do": "set_mastery", "char": 12, "category": 10, "first": SORIN_SKILL_ID, "count": 6, "level": n}]
                else:
                    steps += [{"do": "skill_level", "char": 12, "category": 10, "id": SORIN_SKILL_ID + k, "level": n, "less": 0} for k in range(6)]
                steps += [{"do": "god"}, {"do": "boss_hp_set", "frac": 1.0}, {"do": "sorin", "focus": 0}, {"do": "mana_full"}, {"do": "enemy_hold"},
                          {"do": "warp_enemy", "dx": -110, "dy": -20, **CH1_ROOM}, {"do": "wait", "ms": 300}, NOT_TURNING,
                          {"do": "sorin", "label": f"pre_{label}{n}"}] + acts
                steps += [{"do": "wait", "ms": 3000}, {"do": "sorin", "label": f"post_{label}{n}"}]
                if label == "awaken":
                    steps += [END_FORM, {"do": "wait", "ms": 1500}]
                steps += [{"do": "enemy_hold", "on": False}, {"do": "wait", "ms": 700}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 400000}, {"do": "state"}]


def sorin_level9_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Exactly one hit (blade, diamond) more at level 9 than at level 8, and the friend's game is told about it."""
    host, text = next(iter(logs.items()))
    out = []
    for label, (skill, _, below, _) in NINE_ROUNDS.items():
        for n in (8, 9):
            part = text.split(f"sorin pre_{label}{n}:", 1)[-1].split(f"sorin post_{label}{n}:", 1)
            before, after = part[0].split("\n", 1)[0], (part[1:] or [""])[0].split("\n", 1)[0]
            used = re.findall(rf"sorin uses {skill} at level (\d+)", part[0])
            count = lambda key, line: int((re.findall(rf"\b{key} (\d+)", line) or ["-1"])[0])
            if label == "blades":
                got = count("shots", after)  # the counters start over with every line
            elif label == "awaken":
                got = count("bright", after)
            else:
                got = part[0].count("] sorin landed ")  # not the experience: two hits within 0.045 s give it once
            want = (below + (n == 9)) * max(1, len(used))
            out.append((set(used) == {str(n)} and got == want, f"{host}: {label} at level {n}: {got}, want {want} (used at level {used}; before: {before[:60]})"))
    for name, log in list(logs.items())[1:]:
        for kind in sorted({r[3] for r in NINE_ROUNDS.values() if r[3]}):
            got = [int(x) for x in re.findall(rf"sorin effect {kind} received, look \d+ number (\d+)", log)]
            want = [*range(4), *range(5)] if kind == 4 else [0, 1] * (2 if kind == 2 else 1)
            if kind == 1:  # the counter: once or twice at each level
                got = sorted(set(got)) if got == sorted(got) else got
            out.append((got == want, f"{name}: effect {kind} arrives with {got}, want {want}"))
    return out


LEVEL_SHOT = 13  # R. Boomerang
# (label, unlocked tier, level, experience short of it, level its shots should have)
LEVEL_CASTS = [("9", 2, 9, 0, 9), ("12", 2, 12, 0, 12), ("15", 2, 15, 0, 15), ("15 locked", 1, 15, 0, 12), ("12 locked", 0, 12, 0, 9)]
# (label, unlocked tier, level, short, level after hits or None = the experience must not move)
LEVEL_HITS = [("cap 9", 0, 9, 0, None), ("to 10", 1, 10, 5, 10), ("cap 12", 1, 12, 0, None), ("to 15", 2, 15, 5, 15)]


def skill_level_steps_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Richter: the R. Boomerang at level 1, 9, 12 and 15 in an empty room, then hits on the Ch1 boss at each limit."""
    cid, gid = 5, 1551 + LEVEL_SHOT
    steps = BOOT + [{"do": "set_char", "char": cid}, {"do": "set_mastery", "char": cid, "category": 5, "first": 0, "count": 17, "level": 9},
                    {"do": "set_mastery", "char": cid, "category": 5, "first": LEVEL_SHOT, "level": 1},
                    {"do": "set_equip", "char": cid, "slot": 8, "gid": gid},
                    {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
                    {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                    {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}]
    cast = [{"do": "press", "button": "B", "ms": 100, "gap_ms": 2400}]
    whip = [{"do": "press", "button": "X", "ms": 80, "gap_ms": 900}]  # its attack is worked out, and logged when it changed, on a swing
    steps += probe("levels 1", cast, 2500)
    for label, tier, level, less, _ in LEVEL_CASTS:
        steps += [{"do": "unlock_levels", "tier": tier}, {"do": "skill_level", "char": cid, "category": 5, "id": LEVEL_SHOT, "level": level, "less": less},
                  {"do": "wait", "ms": 500}, {"do": "mark", "name": f"cast {label}"}] + whip + probe(f"levels {label.replace(' ', '_')}", cast, 2500)
    steps += [{"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
    for label, tier, level, less, _ in LEVEL_HITS:
        steps += [{"do": "unlock_levels", "tier": tier}, {"do": "skill_level", "char": cid, "category": 5, "id": LEVEL_SHOT, "level": level, "less": less},
                  {"do": "mark", "name": f"hits {label}"}] + (skill_to_boss() + cast) * 2 + whip + [{"do": "wait", "ms": 2000}]
    return steps + [{"do": "mark", "name": "hits end"}, {"do": "state"}]


def skill_level_steps_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "\n".join(logs.values())
    moves = balance_parse(text).get("levels", {})
    dmg = {n: skill_shape(moves.get(n, {}))[0] for n in ("1", *(c[0].replace(" ", "_") for c in LEVEL_CASTS))}
    step = (dmg["9"] - dmg["1"]) / 8
    out = [(0 < dmg["1"] < dmg["9"], f"damage at level 1 and 9: {dmg['1']}, {dmg['9']}")]
    for label, _, _, _, want in LEVEL_CASTS[1:]:
        got, expect = dmg[label.replace(" ", "_")], dmg["1"] + step * (want - 1)
        out.append((abs(got - expect) <= 2, f"{label}: damage {got}, want {expect:.0f} (level {want}, equal steps)"))
    parts = dict(re.findall(r"\[test\] mark ((?:cast|hits) [^\n]*?)(?: t=\d+)?\n(.*?)(?=\[test\] mark (?:cast|hits) |\Z)", text, re.S))
    for label, _, _, _, want in LEVEL_HITS:
        part = parts.get(f"hits {label}", "")
        xp = [(int(a), int(g), int(b)) for a, g, b in re.findall(r"skill xp char=5 id=13 (\d+) \+ (\d+) -> (\d+)", part)]
        ups = [int(n) for n in re.findall(r"Mastery level up: item 1564 -> Lv (\d+)", part)]
        if want is None:
            out.append((bool(xp) and all(g > 0 and a == b for a, g, b in xp) and not ups, f"{label}: {len(xp)} hits move nothing {xp[:2]}, level ups {ups}"))
        else:
            out.append((bool(xp) and ups == [want], f"{label}: {len(xp)} hits {xp[:2]}, level ups {ups}"))
    atk = [float(m) for m in re.findall(r"\[test\] weapon attack char=5 .* now=([\d.]+)", text)]
    late = [float(m) for n, p in parts.items() if n != "cast 9" for m in re.findall(r"\[test\] weapon attack char=5 .* now=([\d.]+)", p)]
    out.append((bool(atk) and max(atk) <= 80.01 and all(abs(a - max(atk)) < 0.01 for a in late), f"whip attack: at most {max(atk, default=0)}, past level 9 {sorted(set(late))}"))
    return out


def level_up_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Julius with every subweapon at level 1 throws them at the Ch1 boss until some level up."""
    steps = BOOT + [{"do": "set_char", "char": 4}]
    steps += [{"do": "set_mastery", "char": 4, "category": 5, "first": s, "level": 1} for s in range(17)]
    steps += [{"do": "set_equip", "char": 4, "slot": 8, "gid": 1563}]  # Javelin
    steps += [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
              {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
              {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
              {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
    for _ in range(6):
        steps += [{"do": "warp_enemy", "dx": -40, "dy": -48}, {"do": "stick", "x": 1, "y": 0, "ms": 80}]
        steps += [{"do": "press", "button": b, "ms": 80, "gap_ms": 700, "count": 2} for b in ("Y", "B", "LB", "RB", "Up+X")]
    return steps + [{"do": "wait", "ms": 3000}, {"do": "state"}]


def level_up_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = logs.get("bot1", "")
    played = re.findall(r"level-up jingle: playing (\S+)", text)
    out = [("level-up jingle: could not" not in text, "no error from the player")]
    if args.no_what:
        out += [(not played and "SE_SYS_LEVELUP is sound" in text, f"clip switched off: the game's own sound plays instead (clip played {len(played)} times)")]
    else:
        out += [(bool(played) and set(played) == {"level_up_what.mp3"}, f"level ups play it: {played}")]
    return out


GROWTH_ATK = re.compile(r"\[test\] weapon attack char=(\d+) weapon=(\d+) atk=(-?\d+)\.\.(-?\d+) extra_levels=([\d.]+) "
                        r"vanilla=([\d.]+) now=([\d.]+)")
GROWTH_XP = re.compile(r"\[test\] mastery xp char=(\d+) category=(\d+) sub=(\d+)")


def mastery_growth_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    results = []
    for text in logs.values():
        for who, cid, _, (xcat, first, count), part, _, _ in growth_runs(args):
            atk = [m for m in GROWTH_ATK.finditer(text) if int(m.group(1)) == cid]
            if cid in GROWTH_MID:
                want_mid = GROWTH_MID[cid]
                got = [tuple(float(m.group(g)) for g in (2, 5, 6, 7)) for m in atk]
                results.append((any(all(abs(a - b) < 0.002 for a, b in zip(g, want_mid)) for g in got),
                                f"{who}: listed skills at level 5, no-XP skill owned at level 1: want (weapon, extra "
                                f"levels, vanilla, now) {want_mid}, seen {sorted(set(got))}"))
            rows = [m for m in atk if abs(float(m.group(5)) - 9 * count) < 0.01]
            if not rows:
                results.append((False, f"{who}: no weapon attack logged with every extra skill at level 9"))
                continue
            weapon, lo, hi, _, vanilla, now = (float(x) for x in rows[-1].groups()[1:])
            want = hi + (hi - lo) * part
            results.append((abs(vanilla - hi) < 0.01 and abs(now - want) < 0.02,
                            f"{who}: weapon {weapon:.0f} attack {lo:.0f}..{hi:.0f}, maximum now {now:.2f} (want {want:.2f})"))
            hit = {int(m.group(3)) for m in GROWTH_XP.finditer(text) if (int(m.group(1)), int(m.group(2))) == (cid, xcat)}
            if who not in ("Jonathan", "Richter", "Simon", "Charlotte"):  # same subweapon code as Julius; spells level by copies
                missing = [s for s in range(first, first + count) if s not in hit and (xcat, s) not in GROWTH_NO_XP]
                results.append((not missing, f"{who}: extra skills that gained XP on the boss: "
                                             f"{sorted(s for s in hit if s >= first)}, not seen: {missing}"))
    return results


# ---- Custom gear ------------------------------------------------------------------------

GEAR_TAPS = (("tap", [{"do": "press", "button": "X", "ms": 80, "gap_ms": 1700}]),
             ("tap2", [{"do": "press", "button": "X", "ms": 80, "gap_ms": 1700}]),  # glyph hands take turns
             ("low", [{"do": "hold", "button": "Down"}, {"do": "wait", "ms": 400},
                      {"do": "press", "button": "X", "ms": 80, "gap_ms": 1500}, {"do": "release", "button": "Down"}]),
             ("air", [{"do": "press", "button": "A", "ms": 200, "gap_ms": 50},
                      {"do": "press", "button": "X", "ms": 80, "gap_ms": 1500}]))
GEAR_SCATTER = {68, 134}  # RPG, Pneuma
GEAR_STATS = re.compile(r"\[gear-stats\] char=(\d+) slot=(\d+) gid=(\d+)((?: \d+=\S+)*)")
# stat block offset of the totals (sub_8245D9A0) -> name; 48..95 = resistances, 96 and up = armour effects
STAT_BLOCK = {8: "hp", 12: "mp", 24: "def", 28: "str", 32: "int", 36: "con", 40: "mnd", 44: "lck"}


# Sorin's upgrades (and the game's swords' upgrades he can hold) -> the sword each is compared with, and his
# armour -> the plain version (None: compared with wearing nothing).
SORIN_GEAR_BASE = {171: 168, 172: 169, 173: 170, 174: 170, **{i + k: i for i in range(175, 180) for k in (5, 10)},
                   149: 19, 161: 141, 162: 142, 163: 135}
SORIN_GUARD_BASE = {288: 282, 289: 283, 290: 284, 291: 285, 292: 286}


def custom_gear_items(args: argparse.Namespace) -> tuple[dict, dict]:
    """(weapon id -> base or None, armour id -> base or None) whose stat totals this run checks."""
    weapons, guards, _, _ = custom_gear_tables()
    if args.weapons:  # ids above 255 are armour
        only = {int(n) for n in args.weapons.replace(";", ",").split(",") if n}
        return {w: b for w, b in weapons.items() if w in only}, {g: b for g, b in guards.items() if g in only and g > 255}
    if parse_chapters(args.cast, 12) != [12]:
        return weapons, guards
    return ({w: SORIN_GEAR_BASE.get(w) for w in range(165, 190)}, {g: SORIN_GUARD_BASE.get(g) for g in range(282, 293)})


def custom_gear_base(cid: int, wid: int) -> int | None:
    return SORIN_GEAR_BASE.get(wid) if cid == 12 else custom_gear_tables()[0].get(wid)


def custom_gear_tables() -> tuple[dict, dict, dict, dict]:
    """(custom weapon id -> base id, custom armour id -> base id, weapon records, armour records)."""
    sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parent.parent)]
    from balance_model import read_table
    from patchers.gear import ALL_GUARDS, ALL_WEAPONS, YAMATO_ID
    recs: dict = {"WEPN": {}, "GURD": {}}
    dlc = SANDBOX / "user_data" / "0000000000000000" / "58410A7A" / "00000002"
    for path in [*(SANDBOX / "game" / "assets" / "data" / "player").glob("*.dat"), *dlc.glob("*/data/item/*.dat")]:
        if path.stat().st_size >= 20:
            magic, start, rows = read_table(path)
            if magic in recs:
                recs[magic].update({start + i: r for i, r in enumerate(rows)})
    return ({c["id"]: c["base_id"] for c in ALL_WEAPONS if c["id"] != YAMATO_ID},
            {c["id"]: c["base_id"] for c in ALL_GUARDS},
            recs["WEPN"], recs["GURD"])


# ---- Miser Ring +1 ------------------------------------------------------------------------

MISER_GOLD = (0, 5_000_000, 10_000_000, 15_000_000, 20_000_000, 40_000_000)
MISER_RINGS = {103: 10, 250: 20}  # ring -> most attack it gives, at +1 per million gold
MISER_PAIRS = ((103, 103), (250, 103), (250, 250))  # both accessory slots: each ring keeps its own cap


def miser_ring_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Solo Soma with Claimh Solais +2 and each Miser Ring: stat totals and real swings at every amount of gold."""
    steps = BOOT + [{"do": "set_char", "char": 1}, {"do": "set_equip", "char": 1, "slot": 0, "gid": 51 + 160},
                    {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
                    {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                    {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}]
    for ring in MISER_RINGS:
        steps += [{"do": "equip_now", "slot": 6, "gid": 551 + ring}]
        for gold in MISER_GOLD:
            steps += [{"do": "set_gold", "gold": gold}, {"do": "log", "text": f"miser {ring} {gold}"},
                      {"do": "gear_stats", "char": 1, "slot": 6, "gid": 551 + ring}, {"do": "wait", "ms": 400}]
            steps += probe(f"ring{ring} gold{gold}", [{"do": "press", "button": "X", "ms": 80, "gap_ms": 1200, "count": 2}])
    for first, second in MISER_PAIRS:
        steps += [{"do": "equip_now", "slot": 6, "gid": 551 + first}, {"do": "equip_now", "slot": 7, "gid": 551 + second}]
        for gold in MISER_GOLD:
            steps += [{"do": "set_gold", "gold": gold}, {"do": "wait", "ms": 300}]
            steps += probe(f"rings{first}+{second} gold{gold}",
                           [{"do": "press", "button": "X", "ms": 80, "gap_ms": 1200, "count": 2}])
    return steps + [{"do": "state"}]


def miser_ring_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "\n".join(logs.values())
    moves, results = balance_parse(text), []
    for ring, most in MISER_RINGS.items():
        swings, bare = {}, None  # bare: the total with no gold, a quarter of STR
        for gold in MISER_GOLD:
            want = min(gold / 1e6, most)
            m = re.search(rf"miser {ring} {gold}\b.*?\[gear-stats\] char=1 slot=6 gid={551 + ring}((?: \d+=\S+)*)", text, re.S)
            total = float(dict(kv.split("=") for kv in m.group(1).split()).get("16", "0")) if m else None
            bare = total if gold == 0 else bare
            got = None if total is None or bare is None else total - bare
            results.append((got is not None and abs(got - want) < 0.01,
                            f"guard {ring}, {gold:,} gold: attack from gold +{got} (want +{want:g}), total {total}"))
            swings[gold] = max((a["dmg"] for a in moves.get(f"ring{ring}", {}).get(f"gold{gold}", {}).get("attacks", [])), default=0)
        low, mid, high, over = (swings[g] for g in (0, 10_000_000, 20_000_000, 40_000_000))
        ok = 0 < low < mid and (high > mid if most > 10 else high == mid) and over == high
        results.append((ok, f"guard {ring}: a swing's power by gold {swings}"))
    for pair in MISER_PAIRS:
        swings = {gold: max((a["dmg"] for a in moves.get(f"rings{pair[0]}+{pair[1]}", {}).get(f"gold{gold}", {})
                             .get("attacks", [])), default=0) for gold in MISER_GOLD}
        gain = {gold: power - swings[0] for gold, power in swings.items()}
        want = {gold: sum(min(gold / 1e6, MISER_RINGS[r]) for r in pair) for gold in MISER_GOLD}
        results.append((swings[0] > 0 and all(abs(gain[g] - want[g]) <= 1 for g in MISER_GOLD),
                        f"guards {pair[0]} and {pair[1]} together: a swing gains {gain} (want {want}), without gold {swings[0]}"))
    return results


# (who, character id, item category, id in it, item)
FLY_CASTS = [("Richter", 5, 5, 13, 1564), ("Shanoa", 6, 9, 5, 2066), ("Yoko", 8, 10, 0, 2161),
             ("Yoko2", 8, 10, 1, 2162), ("Yoko3", 8, 10, 2, 2163), ("Maria", 9, 11, 0, 2211)]
FLY_IN_AIR = (2161, 2162)  # short spirits: cast from the floor they stay below the flies


def fly_casts(args: argparse.Namespace) -> list:
    return [c for c in FLY_CASTS if c[1] in parse_chapters(args.cast, 12)]


def fly_xp_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One solo bot per character casts into Beelzebub's flies."""
    steps = list(BOOT)
    for who, cid, cat, sub, gid in fly_casts(args):
        steps += [{"do": "set_char", "char": cid}, {"do": "set_mastery", "char": cid, "category": cat, "first": sub, "level": 1},
                  {"do": "set_equip", "char": cid, "slot": 8, "gid": gid}, {"do": "mark", "name": f"flies {who}"},
                  {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 9, "hard": False},
                  {"do": "wait_for", "state": "chapter", "n": 9, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
                  {"do": "track_enemy", "name": BOSS_CODE[9]}, {"do": "warp_boss", "chapter": 9}, {"do": "wait", "ms": 6000}]
        for n in range(10):
            steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "warp_enemy", "dx": -150 if n % 2 else -80, "dy": -40, "face": True}]
            if gid in FLY_IN_AIR:
                steps += [{"do": "warp_enemy", "dx": -105 if n % 2 else -80, "dy": -90}]
            steps += [{"do": "press", "button": "B", "ms": 100, "gap_ms": 1800}]
        steps += [{"do": "return_lobby"}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000}, {"do": "wait", "ms": 2500},
                  {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
    return steps + [{"do": "mark", "name": "flies end"}, {"do": "state"}]


def fly_xp_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text, out = "\n".join(logs.values()), []
    for who, cid, cat, sub, _ in fly_casts(args):
        m = re.search(rf"\[test\] mark flies {who}\b(.*?)(?=\[test\] mark flies |\Z)", text, re.S)
        part = m.group(1) if m else ""
        events = re.findall(r"\[test\] fly (cast|hit)(?: char=\d+)? kind=\d+(?: id=\d+ pays=(true|false))?", part)
        casts, hits = sum(e == "cast" for e, _ in events), [p for e, p in events if e == "hit"]
        paid, most, now = hits.count("true"), 0, 0
        for e, p in events:
            now = 0 if e == "cast" else now + (p == "true")
            most = max(most, now)
        given = len(re.findall(rf"pays=true[^\n]*\n(?:(?!\[test\] fly )[^\n]*\n)*?[^\n]*\[test\] mastery xp char={cid} category={cat} ", part))
        out.append((casts > 0 and paid > 0 and most == 1 and given == paid,
                    f"{who}: {casts} casts, {len(hits)} touches of flies, {paid} paid (at most {most} per cast), experience added {given} times"))
    return out


def rafe_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Rafe Harrow (character 13) alone in Ch1: the whip standing, running, off ledges, into a wall and on the boss."""
    whip = lambda n, gap=650: {"do": "press", "button": "X", "ms": 120, "gap_ms": gap, "count": n}
    mark = lambda name: {"do": "mark", "name": "rafe " + name}
    run = lambda side, n: [{"do": "hold", "button": side}, {"do": "wait", "ms": 600}, whip(n), {"do": "release", "button": side}, {"do": "wait", "ms": 900}]
    steps = BOOT + [{"do": "roster", "select": 13}, {"do": "wait", "ms": 1500}, {"do": "roster"},
                    {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False},
                    {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                    {"do": "god"}, {"do": "wait", "ms": 4000}, {"do": "press", "button": "RS", "gap_ms": 1000}]
    steps += [mark("stand"), whip(3, 900), mark("run"), {"do": "probe", "op": "start", "label": "hit_running"}] + run("Right", 6) + run("Left", 6) + [{"do": "probe", "op": "stop"}]
    steps += [mark("air"), {"do": "hold", "button": "Right"}, {"do": "wait", "ms": 400}, {"do": "press", "button": "A", "ms": 250, "gap_ms": 50}, whip(1, 1200),
              {"do": "release", "button": "Right"}, {"do": "wait", "ms": 600}]
    steps += [mark("far")] + run("Right", 12) + run("Left", 4)  # up the stairs, on, and back
    steps += [mark("boss"), {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, {"do": "track_enemy", "name": BOSS_CODE[1]},
              {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}, {"do": "boss_hp_set", "frac": 1.0}, {"do": "enemy_hold"}]
    steps += [{"do": "warp_enemy", "dx": -90, "dy": -20, **CH1_ROOM}, {"do": "wait", "ms": 700}, {"do": "probe", "op": "start", "label": "hit_standing"},
              whip(3), {"do": "wait", "ms": 700}, {"do": "probe", "op": "stop"}]
    steps += [{"do": "track_enemy", "name": ""}, mark("wall")] + run("Left", 8)
    return steps + [mark("end"), {"do": "state"}]


def rafe_pages_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The equipment page of Rafe, Sorin and Jonathan with every row opened, the compendium and the sale; then Rafe wins Ch1 in his
    own clothes, which saves. --keep-save, on a build without him: the same menus with that save. Screenshots at each "shot" mark."""
    shot = lambda name: [{"do": "mark", "name": f"shot {name}"}, {"do": "wait", "ms": 1600}]
    press = lambda b, gap=900, n=1: {"do": "press", "button": b, "gap_ms": gap, "count": n}
    prep = [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 2500}]
    back = [{"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
    book = [press("Down", 500, 2), press("A", 3000)]
    wear = [{"do": "set_equip", "char": 13, "slot": s, "gid": g} for s, g in RAFE_WEARS]

    def pages(who: str, rows: int, opens: tuple[int, ...]) -> list[dict]:
        """opens = the rows where A opens a list, which B closes again."""
        out = [*book, *shot(f"{who} book"), press("A", 3000)]
        for n in range(rows):
            out += [*shot(f"{who} row {n}"), press("A", 1500), *shot(f"{who} row {n} A"), *([press("B", 1500)] if n in opens else []), press("Down", 700)]
        return out + [press("B", 2500), *shot(f"{who} left"), press("B", 2000)]

    def compendium(who: str) -> list[dict]:
        """The end of each list of the Item Compendium: blank records would stand there."""
        out = [*book, press("Down", 700, 4), press("A", 2500)]  # Martial Arts is a row too
        for n in range(8):
            out += [press("Up", 700), *shot(f"{who} items {n}"), press("RB", 1200)]
        return out + [press("B", 2500), *shot(f"{who} items left"), press("B", 2000)]
    steps = list(BOOT) + [{"do": "roster"}]
    if args.keep_save:  # as the save left it: his character is gone
        return steps + [*shot("main"), *prep, *shot("prep"), {"do": "state"}, *pages("kept", 2, (0,)), *compendium("kept"), {"do": "sell_extras", "keep": 2, "seed": False}, {"do": "wait", "ms": 1500},
                        *back, {"do": "roster", "select": 3}, {"do": "wait", "ms": 1500}, *prep, *shot("jonathan"), {"do": "launch", "chapter": 1, "hard": False},
                        {"do": "wait_for", "state": "in_stage", "timeout_ms": 120000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 3000},
                        *shot("stage"), {"do": "mark", "name": "rafe end"}, {"do": "state"}]
    for cid, who in ((12, "sorin"), (3, "jonathan"), (13, "rafe")):
        steps += [{"do": "roster", "select": cid}, {"do": "wait", "ms": 1500}, *(wear if cid == 13 else []), *prep, *pages(who, 6, {12: (0,), 3: (0, 1, 2, 3, 4, 5), 13: (0,)}[cid]), *(compendium(who) if cid == 13 else [])]
        if cid != 13:
            steps += back
    steps += [*shot("prep"), {"do": "launch", "chapter": 1, "hard": False}, {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "god"}, {"do": "wait", "ms": 3000}, *shot("stage"), *beat_gergoth(),
              {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 120000}, {"do": "wait", "ms": 4000},
              *({"do": "equipped", "char": 13, "slot": s} for s, _ in RAFE_WEARS), {"do": "launch", "chapter": 1, "hard": False}, {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "god", "on": False}, {"do": "wait", "ms": 3000}, {"do": "mark", "name": "rafe hurt"},
              {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}, {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_enemy", "dx": 0},
              {"do": "wait_for", "state": "hurt", "timeout_ms": 30000, "required": False}, {"do": "wait", "ms": 2500},
              {"do": "mark", "name": "rafe dead"}, {"do": "hp", "delta": -9999, "until": "dead", "tries": 60}, {"do": "wait", "ms": 6000}]
    return steps + [{"do": "mark", "name": "rafe end"}, {"do": "state"}]


def rafe_pages_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "\n".join(logs.values())
    out = [("mark rafe end" in text, "the game ran to the end")]
    if args.keep_save:
        return out + [("[rafe] character object" not in text, "nobody is Rafe in this build")]
    got = {int(s): int(g) for s, g in re.findall(r"equipped char 13 slot (\d+): (\d+)", text)}
    out.append((got == dict(RAFE_WEARS), f"after a won stage he still wears {got}; want {dict(RAFE_WEARS)}"))
    for part in ("hurt", "dead"):
        rows = re.findall(r"rafe anim (\d+) logical \d+ state (\d+)", (text.split(f"mark rafe {part}", 1) + [""])[1].split("mark rafe ", 1)[0])
        out.append((bool(rows), f"{part}: (animation, state) {list(dict.fromkeys(rows))}"))
    return out


RAFE_WEARS = ((0, 51 + 227), (2, 551 + 403), (3, 551 + 404), (7, 551 + 402))  # Last Trump, his hat, coat and scarf
RAFE_STATES = {"slide": 10, "dive": 22}


def rafe_moves_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Rafe does everything a character can do once: which animations of his sprite file the game plays, in which state."""
    def tap(button: str, after: int = 1500, ms: int = 120) -> list[dict]:
        return [{"do": "press", "button": button, "ms": ms}, {"do": "wait", "ms": after}]
    low, up = [{"do": "hold", "button": "Down"}, {"do": "wait", "ms": 700}], [{"do": "release", "button": "Down"}, {"do": "wait", "ms": 700}]
    jump = [{"do": "press", "button": "A", "ms": 300}]
    tour = [("stand", [{"do": "wait", "ms": 2500}]), ("run", [{"do": "stick", "x": 1, "y": 0, "ms": 1000}, {"do": "wait", "ms": 800}, {"do": "stick", "x": -1, "y": 0, "ms": 900}, {"do": "wait", "ms": 800}]),
            ("jump", jump + [{"do": "wait", "ms": 1500}]), ("double jump", jump + [{"do": "wait", "ms": 60}] + jump + [{"do": "wait", "ms": 1500}]),
            ("backdash", tap("LB")), ("crouch", low + up), ("slide", low + tap("A") + up), ("hold up", [{"do": "stick", "x": 0, "y": 1, "ms": 4000}, {"do": "wait", "ms": 1000}]),
            ("dive", jump + [{"do": "wait", "ms": 60}] + jump + [{"do": "wait", "ms": 60}] + tap("Down+A")),
            ("whip", tap("X")), ("whip low", low + tap("X") + up), ("whip air", jump + tap("X")), ("whip up", tap("Up+X")), ("whip held", tap("X", 1500, 1500)),
            ("whip run", [{"do": "stick", "x": 1, "y": 0}, {"do": "wait", "ms": 500}, *tap("X", 500), *tap("X", 700), {"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 800}])]
    rush = lambda x: [{"do": "stick", "x": x, "y": 0}, {"do": "wait", "ms": 120}, *tap("B", 500), {"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 1500}]
    lash = [*tap("B", 900), *tap("X", 1100), *tap("X", 1300)]
    tour += [("flame lash", [{"do": "mana_full"}, *lash]), ("flame rush", rush(-1)), ("frost lash", [{"do": "mana_full"}, *tap("RB", 600), *lash]), ("frost rush", rush(1))]
    steps = BOOT + [{"do": "roster", "select": 13}, {"do": "wait", "ms": 1500}, {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False}, {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
                    {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 4000}, {"do": "press", "button": "RS", "gap_ms": 1500}]  # camera zoom, for the film
    for name, part in tour:
        steps += [{"do": "mark", "name": "rafe " + name}, *part]
    steps += [{"do": "mark", "name": "rafe hurt"}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}, {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_enemy", "dx": 0},
              {"do": "wait_for", "state": "hurt", "timeout_ms": 30000, "required": False}, {"do": "wait", "ms": 2500},
              {"do": "mark", "name": "rafe dead"}, {"do": "hp", "delta": -9999, "until": "dead", "tries": 60}, {"do": "wait", "ms": 6000}]
    return steps + [{"do": "mark", "name": "rafe end"}, {"do": "state"}]


def rafe_moves_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "\n".join(logs.values())
    parts = re.findall(r"\[test\] mark rafe ([a-z ]+?) t=(.*?)(?=\[test\] mark rafe |\Z)", text, re.S)
    out, seen = [], set()
    for name, part in parts:
        rows = [(int(a), int(s)) for a, s in re.findall(r"rafe anim (\d+) logical \d+ state (\d+)", part)]
        seen |= {a for a, _ in rows}
        want = RAFE_STATES.get(name)
        out.append((want is None or any(s == want for _, s in rows), f"{name}: (animation, state) {list(dict.fromkeys(rows))}"))
    out.append(("mark rafe end" in text and len(seen) > 5, f"animations played: {sorted(seen)}"))
    return out


def rafe_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "\n".join(logs.values())
    out = [("[rafe] character object" in text, "his character object was made with ID 13")]
    parts = dict(re.findall(r"\[test\] mark rafe ([a-z ]+?) t=(.*?)(?=\[test\] mark rafe |\Z)", text, re.S))
    row = re.compile(r"\[test\] rafe st=(\d+) kind=(\d+) ground=(\d+) left=(\d+) x=(\S+) y=(\S+) vx=(\S+) vy=(\S+) run=(\S+) dt=(\S+)")

    def swings(part: str) -> tuple[list[float], float]:
        """(real speed on the ground in each step of a standing swing, his running speed)"""
        rows = [[float(v) for v in m] for m in row.findall(parts.get(part, ""))]
        return ([(b[4] - a[4]) / b[9] for a, b in zip(rows, rows[1:]) if a[0] == b[0] == 23 and b[1] == 0 and a[2] == b[2] == 1 and b[9] > 0],
                max((r[8] for r in rows), default=0.0))
    still, _ = swings("stand")
    moving, speed = swings("run")
    median = sorted(abs(v) for v in moving)[len(moving) // 2] if moving else 0.0
    out.append((len(still) > 5 and max(map(abs, still)) < 5, f"standing: {len(still)} steps of the swing, fastest {max(map(abs, still), default=-1):.0f} px/s"))
    out.append((speed > 0 and len(moving) > 20 and median > 0.9 * speed, f"running: {len(moving)} steps of the swing at {median:.0f} px/s, he runs at {speed:.0f}"))
    for name in ("hit_standing", "hit_running"):
        hits = len(re.findall(rf"\[probe-hit\] {name} ", text))
        out.append((hits > 0, f"{name}: {hits} hits on enemies"))
    out.append(("mark rafe end" in text, "the game ran to the end"))
    return out


# (Suit, MP of The Magician, MP of The Chariot, effect number of its lash) as in rafe_cards_core.h and rafe_net_core.h
RAFE_SUITS = [("flame", 12, 9, 2), ("frost", 12, 9, 3)]


def rafe_cards_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's Rafe plays his first four pairs on the held Ch1 boss; in co-op the guest only watches."""
    play = role == "host" or args.bots == 1
    pick = [{"do": "roster", "select": 13}, {"do": "wait", "ms": 1500}, {"do": "roster"}]
    if args.bots == 1:
        steps = BOOT + pick + [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000}]
    else:
        steps = into_room(role, args.bots)
        steps[len(BOOT):len(BOOT)] = pick if play else [{"do": "roster", "select": 3}, {"do": "wait", "ms": 1500}, {"do": "roster"}]  # the friend: Jonathan, whose code he shares
    if play:
        steps += [{"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "god"}, {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "wait", "ms": 4000}, {"do": "sync", "name": "start", "timeout_ms": 120000}]
    if play:
        note = lambda label: {"do": "rafe", "label": label}
        steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
        for n, (suit, *_) in enumerate(RAFE_SUITS):
            if n:
                steps += [{"do": "press", "button": "RB", "ms": 80, "gap_ms": 600}]
            for move, dx in (("magician", -110), ("chariot", -170)):
                steps += [{"do": "god"}, {"do": "boss_hp_set", "frac": 1.0}, {"do": "mana_full"}, {"do": "enemy_hold"},
                          {"do": "warp_enemy", "dx": dx, "dy": -20, "face": True, **CH1_ROOM}, {"do": "wait", "ms": 700}, note(f"pre_{suit}_{move}")]
                if move == "magician":
                    steps += [{"do": "press", "button": "B", "ms": 80, "gap_ms": 900}, {"do": "press", "button": "X", "ms": 120, "gap_ms": 1100, "count": 3}]
                else:
                    steps += [{"do": "stick", "x": 1, "y": 0, "toward": True}, {"do": "wait", "ms": 120}, {"do": "press", "button": "B", "ms": 80, "gap_ms": 700},
                              {"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 1600}]
                steps += [note(f"post_{suit}_{move}"), {"do": "enemy_hold", "on": False}, {"do": "wait", "ms": 500}]
        steps += [{"do": "press", "button": "Y", "ms": 80, "gap_ms": 600}, note("back")]
    if args.bots > 1:
        steps += [{"do": "sync", "name": "jonathan", "timeout_ms": 400000}]
        if not play:
            steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}, {"do": "enemy_hold"}, {"do": "warp_enemy", "dx": -90, "dy": -20, "face": True, **CH1_ROOM}, {"do": "wait", "ms": 700},
                      {"do": "probe", "op": "start", "label": "jonathan"}, {"do": "press", "button": "X", "ms": 120, "gap_ms": 1100, "count": 3}, {"do": "probe", "op": "stop"},
                      {"do": "probe", "op": "start", "label": "jonathan_run"}, {"do": "stick", "x": -1, "y": 0, "toward": True}, {"do": "wait", "ms": 500},
                      {"do": "press", "button": "X", "ms": 80, "gap_ms": 350}, {"do": "probe", "op": "stop"}, {"do": "stick", "x": 0, "y": 0}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 400000}, {"do": "state"}]


def rafe_cards_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Each pair is played, paid for and lands; RB and Y turn the Suit; the friend's game is told about everything."""
    (_, text), *friends = logs.items()
    out = []
    for suit, *costs, _ in RAFE_SUITS:
        for move, cost in zip(("magician", "chariot"), costs):
            part, rest = (text.split(f"rafe cards pre_{suit}_{move}:", 1)[-1].split(f"rafe cards post_{suit}_{move}:", 1) + [""])[:2]
            line = rest.split("\n", 1)[0]
            count = lambda key: float((re.findall(rf"\b{key} (-?\d+)", line) or ["-1"])[0])
            paid = [float(x) for x in re.findall(r"rafe pays (\S+) MP", part)]
            out.append((part.count(f"rafe plays {move} with {suit}") == 1 and len(paid) == 1 and abs(paid[0] - cost) < 1,
                        f"{move} + {suit}: played {part.count(f'rafe plays {move} with {suit}')} times, paid {paid}, want {cost}"))
            if move == "magician":
                shape = "blast" if suit == "flame" else "slam"
                out.append((count(shape) == 3, f"{move} + {suit}: {count(shape):.0f} of 3 lashes made a {shape} (0 = his body doesn't call rafe_cards::OnWhip)"))
            else:
                out.append((count("way") > 40, f"{move} + {suit}: rushed {count('way'):.0f} units"))
                if suit == "flame":
                    out.append((count("flames") >= 2, f"{move} + {suit}: {count('flames'):.0f} flames on the ground"))
            hits = count(f"{move}_{suit}")
            out.append((hits > 0, f"{move} + {suit}: {hits:.0f} hits on the boss, {count('damage'):.0f} damage"))
    turns = re.findall(r"rafe takes (\w+) in hand", text)
    out.append((turns == ["frost", "flame"], f"RB, then Y: {turns}"))
    for name, log in friends:
        out.append((len(re.findall(r"\[probe-hit\] jonathan ", log)) > 0 and "[rafe] character object" in text, f"{name}: Jonathan's whip hits the boss next to him: {len(re.findall(r'[[]probe-hit[]] jonathan ', log))}"))
        out.append(("rafe st=" not in log and "rafe plays" not in log, f"{name}: Jonathan has nothing of Rafe's"))
        got = {int(k): log.count(f"rafe effect {k} ") for k in range(1, 6)}
        out.append((got[1] == 2 and got[2] == 3 and got[3] == 3 and got[4] == 2 and got[5] >= 2, f"{name}: effects received {got} (1 cards, 2 blast, 3 slam, 4 rush, 5 flame)"))
        for want in ("whip flame", "whip frost", "rush flame", "rush frost"):
            out.append((bool(re.search(rf"rafe of a friend [^\n]*{want}", log)), f"{name}: is told '{want}'"))
    return out


RAFE_KNIFE = 1551


def rafe_subweapon_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Rafe with the Knife: Up + X standing, in the air and right after a lash, then X without Up, then Up + X with nothing worn."""
    wear = lambda gid: {"do": "set_equip", "char": 13, "slot": 9, "gid": gid}
    steps = BOOT + [{"do": "roster", "select": 13}, {"do": "wait", "ms": 1500}, {"do": "give", "gid": RAFE_KNIFE},
                    {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 2500}]
    up, rest = {"do": "stick", "x": 0, "y": 1}, {"do": "stick", "x": 0, "y": 0}
    for gid, parts in ((RAFE_KNIFE, ("stand", "air", "lash", "plain")), (0, ("empty",))):
        steps += [wear(gid), {"do": "launch", "chapter": 1, "hard": False}, {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "god"}, {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "wait", "ms": 4000},
                  {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000}, {"do": "fight_boss", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
        for part in parts:
            steps += [{"do": "god"}, {"do": "boss_hp_set", "frac": 1.0}, {"do": "mana_full"}, {"do": "enemy_hold"},
                      {"do": "warp_enemy", "dx": -110, "dy": -20, "face": True, **CH1_ROOM}, {"do": "wait", "ms": 900}, {"do": "rafe", "label": f"pre_{part}"}]
            if part == "air":
                steps += [{"do": "press", "button": "A", "ms": 150, "gap_ms": 100}]
            if part == "lash":
                steps += [{"do": "press", "button": "X", "ms": 80, "gap_ms": 900}]
            steps += [*([] if part == "plain" else [up, {"do": "wait", "ms": 100}]),
                      {"do": "press", "button": "X", "ms": 80, "gap_ms": 1100, "count": 1 if part == "air" else 2}, rest,
                      {"do": "wait", "ms": 600}, {"do": "rafe", "label": f"post_{part}"}, {"do": "enemy_hold", "on": False}]
        if gid:
            steps += [{"do": "return_lobby"}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000}, {"do": "wait", "ms": 2500}]
    return steps + [{"do": "state"}]


def rafe_subweapon_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    """Thrown by Up + X only, by the game itself (its experience for the Knife counts), and no card is played for it."""
    text, out = "\n".join(logs.values()), []
    for part, want in (("stand", 2), ("air", 1), ("lash", 2), ("plain", 0), ("empty", 0)):
        seen = text.split(f"rafe cards pre_{part}:", 1)[-1].split(f"rafe cards post_{part}:", 1)[0]
        thrown, hits = seen.count("rafe throws his subweapon"), len(re.findall(r"mastery xp char=13 category=5 sub=0 ", seen))
        out.append((thrown == want and (hits > 0) == (want > 0) and "rafe plays" not in seen and "rafe can't play" not in seen,
                    f"{part}: thrown {thrown} times, want {want}; {hits} hits counted for the Knife"))
    return out


SKULL_CLASS = "0x821ed4d8"  # method table of the skull the Yorick ("succ") kicks: a shot that can be destroyed


def ui_pad_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """F6 open, rumble without a break, repaints forced from outside: the three things that froze the whole game."""
    return BOOT + [{"do": "ui_pad_storm", "ms": 30000}]


def ui_pad_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    m = re.search(r"ui pad storm: (\w+) after (\d+) ms, controller (\w+), (\d+) rumbles, (\d+) forced paints, (\d+) got", "\n".join(logs.values()))
    if not m:
        return [(False, "no result of the storm in the log")]
    return [(m[3] == "yes", "a controller is connected (without one the test proves nothing)"),
            (m[1] == "alive", f"the window still answers: {m[1]} after {int(m[2]) / 1000:.1f} s, {m[4]} rumbles, {m[5]} forced paints"),
            (int(m[6]) > 0, f"{m[6]} of the paints took the last reading instead of waiting")]


def yorick_skull_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Soma's sword, then Sorin's rising cut, into the skulls the Yoricks of chapter 2 kick."""
    steps = list(BOOT)
    for cid, button in ((1, "X"), (12, "Up+B")):
        steps += [{"do": "set_char", "char": cid}, {"do": "mark", "name": f"skull {cid}"},
                  {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": 2, "hard": False},
                  {"do": "wait_for", "state": "chapter", "n": 2, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 4000},
                  {"do": "track_enemy", "name": "succ", "hp": 5000}, {"do": "wait", "ms": 500}]
        for n in range(14):
            steps += [{"do": "warp_enemy", "dx": -45 if n % 2 else 45, "dy": -8, "face": True},
                      {"do": "press", "button": button, "ms": 80, "gap_ms": 420, "count": 6}]
        steps += [{"do": "return_lobby"}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000}, {"do": "wait", "ms": 2500},
                  {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
    return steps + [{"do": "mark", "name": "skull end"}, {"do": "state"}]


def yorick_skull_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text, seen, words = "\n".join(logs.values()), 0, []  # the skulls fly where they like: either character's hit will do
    for cid, who in ((1, "Soma"), (12, "Sorin")):
        m = re.search(rf"\[test\] mark skull {cid}\b(.*?)(?=\[test\] mark skull |\Z)", text, re.S)
        hits = re.findall(r"hit on no enemy 0x[0-9a-f]+: class (0x[0-9a-f]+) flags (0x[0-9a-f]+) \+192 (0x[0-9a-f]+)", m.group(1) if m else "")
        skull = [h for h in hits if h[0] == SKULL_CLASS]
        seen += len(skull)
        words.append(f"{who} {len(skull)}, at +192 (no enemy record) {sorted({h[2] for h in skull})[:8]}")
    return [(seen > 0, f"hits on a skull: {'; '.join(words)}"), ("mark skull end" in text, "the game ran to the end")]


PILLAR, PILLAR_ID, GERGOTH_ID = "honeb", 27, 46  # Bone Pillar: stands still, spits fireballs, has a soul and a spell


def card_rewards_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Richter: max HP, damage dealt and taken, subweapon experience, the message. Soma: souls. Charlotte: the Bone Pillar's
    spell. Shanoa: glyphs of Aliorumnas."""
    def enter(cid: int, chapter: int) -> list[dict]:
        return [{"do": "set_char", "char": cid}, {"do": "mark", "name": f"rewards {cid}"},
                {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": chapter, "hard": False},
                {"do": "wait_for", "state": "chapter", "n": chapter, "timeout_ms": 120000},
                {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "god", "on": True}, {"do": "wait", "ms": 5000}]

    def leave() -> list[dict]:
        return [{"do": "return_lobby"}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000}, {"do": "wait", "ms": 2500},
                {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]

    def beside(enemy: str, dx: int = -60) -> list[dict]:
        # Tracked anew every time: the place of one that died stays in the tracker. A Bone Pillar's fireballs pass over
        # the head of someone further away, who stands lower.
        return [{"do": "track_enemy", "name": enemy}, {"do": "warp_enemy", "dx": dx, "dy": -20, "face": True}]

    def hit(enemy: str, times: int) -> list[dict]:
        return [*beside(enemy), {"do": "press", "button": "X", "ms": 80, "gap_ms": 900}] * times

    cast, steps = parse_chapters(args.cast, 12), list(BOOT)
    if 5 in cast:
        steps += [{"do": "set_mastery", "char": 5, "category": 5, "first": LEVEL_SHOT, "level": 1},
                  {"do": "set_equip", "char": 5, "slot": 8, "gid": 1551 + LEVEL_SHOT}] + enter(5, 1)
        for n in (0, 10, 50, 0, 73, 0):
            steps += [{"do": "blue_cards", "n": n}, {"do": "wait", "ms": 700}]
        steps += [{"do": "god", "on": False}]
        for n in (0, 40):  # its fireballs, while there are pillars left
            steps += [{"do": "blue_cards", "n": n}, {"do": "hp", "delta": 9999}]
            steps += [*beside(PILLAR), {"do": "wait", "ms": 7000}] * 6
        steps += [{"do": "god", "on": True}]
        for n, tries in ((0, 2), (60, 2), (73, 6)):  # he may miss the low ones that are left at the end
            steps += [{"do": "blue_cards", "n": n}] + hit(PILLAR, tries)
        steps += [{"do": "god", "on": True}, {"do": "blue_cards", "n": 73, "show": True}, {"do": "wait", "ms": 7000},
                  {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
        steps += (skill_to_boss() + [{"do": "press", "button": "B", "ms": 100, "gap_ms": 2400}]) * 4 + hit(BOSS_CODE[1], 2)
        steps += [{"do": "god", "on": False}, {"do": "hp", "delta": 9999}, {"do": "warp_enemy", "dx": 0, "dy": 0}, {"do": "wait", "ms": 5000}]
        steps += leave()
    if 1 in cast:
        steps += enter(1, 1) + [{"do": "blue_cards", "n": 30}, *hit(PILLAR, 6)] + leave()
    if 7 in cast:
        steps += enter(7, 1) + [{"do": "blue_cards", "n": 30}]
        for dx in (-60, 60) * 2:  # RB holds her book up in front of her; a fireball every five to ten seconds
            steps += [*beside(PILLAR, dx), {"do": "press", "button": "RB", "ms": 3500, "gap_ms": 200, "count": 4}]
        steps += leave()
    if 6 in cast:
        steps += enter(6, 2) + [{"do": "blue_cards", "n": 30}]
        for _ in range(3):  # Up draws in the glyph an Aliorumnas shows while she casts, every ten seconds or so
            steps += [{"do": "track_enemy", "name": "maze"}, {"do": "warp_enemy", "dx": -40, "dy": 0, "face": True},
                      {"do": "press", "button": "Up", "ms": 20000, "gap_ms": 200}]
        steps += leave()
    return steps + [{"do": "blue_cards", "n": -1}, {"do": "state"}]


def card_rewards_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text, cast, out = "\n".join(logs.values()), parse_chapters(args.cast, 12), []
    hits = [(kind, int(blue), int(enemy), float(a), float(b)) for kind, blue, enemy, a, b in
            re.findall(r"\[test\] reward (dealt|taken) blue=(-?\d+) enemy=(\d+) ([\d.]+) -> ([\d.]+)", text)]

    def mult(kind: str, blue: int, enemy: int, want: float, what: str) -> None:
        got = [(a, b) for k, n, e, a, b in hits if (k, n, e) == (kind, blue, enemy) and a > 0]
        out.append((bool(got) and all(abs(b - a * want) < 0.02 for a, b in got), f"{what}, {blue} cards: {got[:3]} ({len(got)} hits), want x{want}"))
    if 5 in cast:
        hp = [(int(n), int(v)) for n, v in re.findall(r"\[test\] reward hp blue=(-?\d+) max=(\d+)", text)]
        bare = next((v for n, v in hp if n == 0), 0)
        for n, more in ((10, 10), (50, 25), (73, 25)):
            got = {v for m, v in hp if m == n}
            out.append((bare > 0 and got == {bare + more}, f"max HP with {n} cards: {sorted(got)}, want {bare} + {more}"))
        for n, want in ((0, 1.0), (60, 1.1), (73, 1.15)):
            mult("dealt", n, PILLAR_ID, want, "damage to a Bone Pillar")
        mult("dealt", 73, GERGOTH_ID, 1.05, "damage to Gergoth")
        for n, want in ((0, 1.0), (40, 0.9)):
            mult("taken", n, PILLAR_ID, want, "damage from a Bone Pillar")
        mult("taken", 73, GERGOTH_ID, 1.0, "damage from Gergoth")
        xp = [(int(t), int(e)) for t, e in re.findall(r"\[test\] reward xp kind=\d+ id=\d+ times=(\d+) extra=(\d+)", text)]
        times, extra = sum(t for t, _ in xp), sum(e for _, e in xp)
        out.append((times >= 4 and extra == times // 4, f"subweapon experience: {times} hits, {extra} extra"))
    if 1 in cast:
        souls = [(int(a), int(b)) for a, b in re.findall(rf"\[test\] reward soul enemy={PILLAR_ID} rate=\d+ chance=(\d+) -> (\d+)", text)]
        out.append((bool(souls) and all(abs(b - 1.25 * a) <= 1.5 for a, b in souls), f"soul chance per thousand: {souls[:4]}"))
    if 7 in cast:
        spells = re.findall(r"\[test\] reward absorb cat=8 percent=(\d+) chance=(\d+) -> (\d+)", text)
        out.append((bool(spells) and all(p == "25" and int(b) == int(a) * 125 // 100 for p, a, b in spells), f"spell chance per ten thousand: {spells[:4]}"))
    if 6 in cast:
        glyphs = re.findall(r"\[test\] reward absorb cat=9 percent=(\d+) chance=(\d+) -> (\d+)", text)
        out.append((bool(glyphs) and all(p == "25" and int(b) == int(a) * 125 // 100 for p, a, b in glyphs), f"glyph chance per ten thousand: {glyphs[:4]}"))
    return out


CRIT_LUCKS = (0, 40, 400)


def crits_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Fuma's sword and subweapon, and Charlotte's spell, on the Ch1 boss held still: no LCK, 40, far past the cap, and at last their own."""
    steps = list(BOOT)
    for cid in parse_chapters(args.cast, 12):
        spell = cid == 7
        gid = SKILL_GID[8] + 11 if spell else SKILL_GID[5] + 17
        steps += [{"do": "set_char", "char": cid}]
        if spell:
            steps += [{"do": "set_mastery", "char": cid, "category": 8, "first": 0, "count": 26, "level": 9}]
        steps += [{"do": "set_equip", "char": cid, "slot": 8, "gid": gid},
                  {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 2500},
                  {"do": "launch", "chapter": 1, "hard": False}, {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000},
                  # Kept at full HP: at half of it he breaks the floor, and a boss held in that fall can't be hit.
                  {"do": "track_enemy", "name": BOSS_CODE[1], "hp": 1200}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
        for luck in CRIT_LUCKS if not spell else (400,):
            steps += [{"do": "crit_luck", "n": luck}, {"do": "mark", "name": f"crit {cid} {luck}"}]
            for _ in range(4 if spell else 5 if luck else 2):
                steps += skill_to_boss() + [{"do": "press", "button": "X", "ms": 80, "gap_ms": 450}] * (0 if spell else 12)
                steps += [{"do": "mana_full"}, {"do": "press", "button": "B", "ms": 100, "gap_ms": 1500}] * (6 if spell else 3)
        steps += [{"do": "crit_luck", "n": -1}, {"do": "mark", "name": f"crit {cid} own"}, *skill_to_boss(), {"do": "mana_full"},
                  *[{"do": "press", "button": "B" if spell else "X", "ms": 80, "gap_ms": 1500}] * 3, {"do": "crit_luck", "n": 0}, {"do": "mark", "name": "crit end"},
                  {"do": "enemy_hold", "on": False}, {"do": "return_lobby"}, {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000},
                  {"do": "wait", "ms": 2500}, {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


CRIT_ROLL = re.compile(r"\[test\] crit roll luck=([\d.]+) chance=([\d.]+) crit=(\d) ([\d.]+) -> ([\d.]+)")


def crits_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text, out = "\n".join(logs.values()), []
    for n in ("digits' sheet", "common sprites"):
        out.append((f'[mod] crits: the "!" is in the {n}' in text, f'the "!" is in the {n}'))
    sounds = re.findall(r"\[test\] crit sound ready=(\d)", text)
    out.append((bool(sounds) and "0" not in sounds, f"the crit sound played {sounds.count('1')} times ({sounds.count('0')} without the file)"))
    for name, part in re.findall(r"\[test\] mark crit (\d+ \w+)(?: t=\d+)?\n(.*?)(?=\[test\] mark crit )", text, re.S):
        rolls = [(float(l), float(c), int(k), float(a), float(b)) for l, c, k, a, b in CRIT_ROLL.findall(part)]
        crits = sum(k for _, _, k, _, _ in rolls)
        want = {c for _, c, _, _, _ in rolls}
        right = all(c == min(l / 4, 25) and abs(b - a * (1.5 if k else 1)) < 0.01 for l, c, k, a, b in rolls)
        p = max(want, default=0) / 100
        near = abs(crits - len(rolls) * p) <= 4 * (len(rolls) * p * (1 - p)) ** 0.5 + 0.01
        some = crits > 0 or not name.endswith(" 400")  # 24 casts of a spell without one: 1 in 1000
        out.append((len(rolls) >= (1 if name.endswith("own") else 4) and right and near and some,
                    f"{name} LCK: {crits} of {len(rolls)} hits critical, chance {sorted(want)}%, LCK {sorted({r[0] for r in rolls})}"))
        numbers = [(int(n), int(d)) for n, d in re.findall(r"\[test\] crit number (-?\d+) dressed=(\d)", part)]
        # The game itself takes 4 times the damage off Gergoth for some hits (normal ones too), after the roll; the number shows that.
        shown = [(int(b), int(4 * b)) for _, _, k, _, b in rolls if k]
        same = len(numbers) == len(shown) and all(n in s for (n, _), s in zip(numbers, shown))
        out.append((all(d for _, d in numbers) and same, f"{name}: gold numbers {numbers[:4]}, crits {shown[:4]} ({len(numbers)} / {len(shown)})"))
    return out


def crits_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The guest hits the held Ch1 boss far past the cap; both read the boss's HP before and after."""
    host = role == "host"
    steps = into_room(role, args.bots)
    steps[len(BOOT):len(BOOT)] = [{"do": "set_char", "char": 1 if host else 11}]
    if host:
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": True}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000}, {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "boss", "timeout_ms": 60000}, {"do": "enemy_hold"}, {"do": "wait", "ms": 1500},
              {"do": "boss_bar", "label": "before"}, {"do": "sync", "name": "hit", "timeout_ms": 60000}]
    if not host:
        steps += [{"do": "crit_luck", "n": 400}, {"do": "warp_enemy", "dx": -60, "dy": -20, "min_x": 3110, "face": True}, {"do": "wait", "ms": 500}]
        steps += [{"do": "press", "button": "X", "ms": 80, "gap_ms": 500}] * 5 + [{"do": "wait", "ms": 1000}]
    return steps + [{"do": "sync", "name": "done", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}, {"do": "boss_bar", "label": "after"},
                    {"do": "sync", "name": "end", "timeout_ms": 60000}, {"do": "state"}]


def crits_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    rolls = [(int(k), float(b)) for _, _, k, _, b in CRIT_ROLL.findall(logs["bot2"])]
    lost = []
    for text in logs.values():
        hp = {m[0]: int(m[1]) for m in re.findall(r"\[test\] boss_bar (\w+): .*? hp=(\d+) ", text)}
        lost.append(hp.get("before", 0) - hp.get("after", 0))
    dealt = sum(b for _, b in rolls)
    return [(any(k for k, _ in rolls), f"the guest's hits: {len(rolls)}, critical {sum(k for k, _ in rolls)}, together {dealt:.1f} damage"),
            (min(lost) > 0 and max(lost) - min(lost) <= 1 and abs(lost[0] - dealt) <= 2, f"boss HP lost, seen by each bot: {lost}"),
            (not CRIT_ROLL.search(logs["bot1"]), "the host's game rolls nothing for the guest's hits")]


def custom_gear_runs(args: argparse.Namespace) -> list[tuple[int, int]]:
    """[(character id, weapon id)], each base weapon right before its custom one. --weapons picks custom ids."""
    weapons, _, recs, _ = custom_gear_tables()
    only = {int(w) for w in args.weapons.replace(";", ",").split(",") if w}
    out = []
    for cid in parse_chapters(args.cast, 12):
        if cid == 12:
            for base in dict.fromkeys(SORIN_GEAR_BASE.values()):
                ups = [w for w, b in SORIN_GEAR_BASE.items() if b == base and (not only or w in only)]
                out += [(12, w) for w in ([base] + ups if ups else [])]
            continue
        for wid, base in weapons.items():
            if int.from_bytes(recs[base][52:56], "big") >> (cid - 1) & 1 and (not only or wid in only):
                out += [(cid, base), (cid, wid)]
    return out


def gear_moves(cid: int, wid: int) -> list[tuple[str, list[dict]]]:
    out = list(GEAR_TAPS)
    if cid == 12:  # his quickdraw: hold until well charged, then let go
        out.append(("draw", [{"do": "hold", "button": "X"}, {"do": "sorin", "charge": round(0.55 * SORIN_CHARGE.get(wid, 1.0) + 0.3, 3)},
                             {"do": "release", "button": "X"}, {"do": "wait", "ms": 1800}]))
    return out


def custom_gear_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One solo bot. First the game's own stat totals for every custom item and its base item, then each
    custom weapon and its base weapon on the same moves in an empty room and on the Ch1 boss held still."""
    _, _, _, grec = custom_gear_tables()
    weapons, guards = custom_gear_items(args)
    steps = list(BOOT)
    for n, (cid, wid) in enumerate(custom_gear_runs(args)):
        steps += [{"do": "set_char", "char": cid}, {"do": "set_equip", "char": cid, "slot": 0, "gid": 51 + wid},
                  {"do": "set_equip", "char": cid, "slot": 1, "gid": 0},
                  {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 2500},
                  {"do": "launch", "chapter": 1, "hard": False},
                  {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000},
                  {"do": "wait", "ms": 5000}]
        if n == 0:
            steps += [{"do": "gear_stats", "char": cid, "slot": 0, "gid": 0}]
            for wid2, base in weapons.items():
                steps += [{"do": "gear_stats", "char": cid, "slot": 0, "gid": 51 + w} for w in (base, wid2) if w is not None]
            for gid2, base in guards.items():
                slot = int.from_bytes(grec[gid2][12:14], "big") + 1
                steps += [{"do": "gear_stats", "char": cid, "slot": slot, "gid": 551 + g} for g in (base, gid2) if g is not None]
            steps += [{"do": "wait", "ms": 1000}]
        who = f"{BALANCE_CHARS[cid]}#{wid}"
        for name, acts in gear_moves(cid, wid):
            steps += probe(f"{who} {name}", acts)
        steps += [{"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000},
                  {"do": "enemy_hold"}]
        for dx in (-40, -90):
            steps += [{"do": "boss_hp_set", "frac": 1.0}, {"do": "warp_enemy", "dx": dx, "dy": -20, "face": True},
                      {"do": "wait", "ms": 700}]
            steps += probe(f"{who} boss{-dx}", [{"do": "press", "button": "X", "ms": 80, "gap_ms": 700, "count": 4}])
        steps += [{"do": "enemy_hold", "on": False}, {"do": "return_lobby"},
                  {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000}, {"do": "wait", "ms": 2500},
                  {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000},
                  {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


def custom_gear_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    _, _, wrec, grec = custom_gear_tables()
    weapons, guards = custom_gear_items(args)
    text = "\n".join(logs.values())
    results = []

    def s16(rec: bytes, off: int) -> int:
        return int.from_bytes(rec[off:off + 2], "big", signed=True)

    block = {}
    for m in GEAR_STATS.finditer(text):
        block[int(m.group(3))] = {int(k): float(v) if not v.startswith("0x") else int(v, 16)
                                  for k, v in (kv.split("=") for kv in m.group(4).split())}
    bare = block.get(0, {})
    fields_w = {"hp": 24, "mp": 26, "def": 32, "str": 14, "int": 16, "con": 18, "mnd": 20, "lck": 22}
    fields_g = {"str": 46, "int": 48, "con": 50, "mnd": 52, "lck": 54, "hp": 56, "mp": 58, "def": 60}
    for items, recs, first, fields in ((weapons, wrec, 51, fields_w), (guards, grec, 551, fields_g)):
        for iid, base in items.items():
            got, old = block.get(first + iid), bare if base is None else block.get(first + base)
            if got is None or old is None:
                results.append((False, f"item {first + iid}: no stats logged"))
                continue
            bad, shown = [], []
            # Sun / moon rings (effect 24 / 25): their value on all five stats while the PC clock says day / night.
            sun_moon = s16(recs[iid], 14) if first == 551 and s16(recs[iid], 14) in (24, 25) else 0
            on = s16(recs[iid], 44) if sun_moon and got.get(44, 0) - bare.get(44, 0) > s16(recs[iid], 54) else 0
            if sun_moon:
                shown.append(f"{'day' if sun_moon == 24 else 'night'} bonus {on} now")
            for off, name in STAT_BLOCK.items():
                want = s16(recs[iid], fields[name]) + ((s16(recs[iid], fields["con"]) + on) / 2 if name == "def" else 0)
                want += on if name in ("str", "int", "con", "mnd", "lck") else 0
                have = got.get(off, 0) - bare.get(off, 0)
                if want:
                    shown.append(f"{name}{have:+g}")
                if abs(want - have) > 0.51:
                    bad.append(f"{name} {have:+g}, table {want:+g}")
            if first == 51 and not got.get(16, 0) > old.get(16, 0):
                bad.append(f"attack {got.get(16, 0):g} not above the base weapon's {old.get(16, 0):g}")
            if first == 551 and base is None:
                shown.append(f"effects { {k: v for k, v in got.items() if k >= 96 and v != bare.get(k, 0)} } for effect "
                             f"{s16(recs[iid], 14)} value {s16(recs[iid], 44)}")
            elif first == 551:
                lines = lambda b, lo, hi: {k: v for k, v in b.items() if lo <= k < hi and v != bare.get(k, 0)}
                if not sun_moon and (s16(recs[iid], 14), s16(recs[iid], 44)) != (s16(recs[base], 14), s16(recs[base], 44)):
                    if lines(got, 96, 320) == lines(old, 96, 320):
                        bad.append(f"effect {s16(recs[iid], 14)} value {s16(recs[iid], 44)} changes nothing")
                if recs[iid][20:44] != recs[base][20:44] and lines(got, 48, 96) == lines(old, 48, 96):
                    bad.append("resistances change nothing")
                shown.append(f"effects {lines(got, 96, 320)} (base {lines(old, 96, 320)})")
            else:
                shown.append(f"attack {old.get(16, 0):g} -> {got.get(16, 0):g}")
            results.append((not bad, f"item {first + iid} {' '.join(shown)}" + (f"; WRONG: {', '.join(bad)}" if bad else "")))

    moves = balance_parse(text)
    for cid, wid in custom_gear_runs(args):
        base_id = custom_gear_base(cid, wid)
        if base_id is None:
            continue
        who, old = (f"{BALANCE_CHARS[cid]}#{w}" for w in (wid, base_id))
        # Per weapon, not per move: Nebula's chain swings high or low from one press to the next. The RPG's blasts
        # and Pneuma's whirl scatter at random, so for those only the presence, the damage and the start count.
        sides = []
        for w in (who, old):
            by_move = {k: moves.get(w, {}).get(k, {}).get("attacks", []) for k, _ in gear_moves(cid, wid)}
            atk = [a for v in by_move.values() for a in v]
            box = [f(a["box"][k] for a in atk) for k, f in enumerate((min, min, max, max))] if atk else [0] * 4
            # tap and tap2 are the same press: a crowded PC sometimes drops one
            sides.append(({"tap" if k == "tap2" else k for k, v in by_move.items() if v}, max((a["dmg"] for a in atk), default=0), box))
        (used, dmg, box), (used0, dmg0, box0) = sides
        # Sorin's 171..174 have their own reach on purpose
        edges = (0,) if base_id in GEAR_SCATTER or (cid == 12 and 171 <= wid <= 174) else range(4)
        ok = bool(used) and used == used0 and dmg > dmg0 and all(abs(box[k] - box0[k]) <= 14 for k in edges)
        results.append((ok, f"{who}: hitboxes on {sorted(used)}, damage {dmg}, area {box} "
                            f"(base #{base_id}: {sorted(used0)}, {dmg0}, {box0})"))
        hits = {w: [h[1] for k in ("boss40", "boss90") for h in moves.get(w, {}).get(k, {}).get("real_hits", [])]
                for w in (who, old)}
        results.append((bool(hits[who]), f"{who} boss: {len(hits[who])} hits {sorted(set(hits[who]))} "
                                         f"(base {len(hits[old])} {sorted(set(hits[old]))})"))
    return results


# (host Soma's weapon, guest Shanoa's), each base pair right before its custom pair
COOP_GEAR = [(72, 133), (146, 155), (68, 134), (152, 156), (60, 137), (147, 157), (124, 138), (148, 158)]


def custom_gear_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Host Soma and guest Shanoa take turns attacking; the other one records what its own game plays."""
    steps = into_room(role, args.bots)
    cid = 1 if role == "host" else 6
    steps[len(BOOT):len(BOOT)] = [{"do": "set_char", "char": cid}]
    for n, pair in enumerate(COOP_GEAR):
        steps += [{"do": "set_equip", "char": cid, "slot": 0, "gid": 51 + pair[role != "host"]},
                  {"do": "set_equip", "char": cid, "slot": 1, "gid": 0}, {"do": "wait", "ms": 1500},
                  {"do": "sync", "name": f"equipped{n}", "timeout_ms": 120000}]
        if role == "host":
            steps += [{"do": "launch", "chapter": 1, "hard": False}]
        steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}]
        for turn, side in enumerate(("host", "guest")):
            mine = (role == "host") == (side == "host")
            steps += [{"do": "sync", "name": f"ready{n}{side}", "timeout_ms": 120000}]
            steps += [{"do": "probe", "op": "start", "label": f"gear#{pair[turn]} {'own' if mine else 'seen'}", "peers": not mine}]
            tap = {"do": "press", "button": "X", "ms": 80, "gap_ms": 1700, "count": 3}
            steps += [{"do": "wait", "ms": 500}, tap if mine else {"do": "wait", "ms": 5400}, {"do": "wait", "ms": 1500},
                      {"do": "sync", "name": f"done{n}{side}", "timeout_ms": 120000}, {"do": "probe", "op": "stop"}]
        if role == "host":
            steps.append({"do": "return_lobby"})
        steps += [{"do": "wait_for", "state": "host_lobby" if role == "host" else "guest_lobby", "timeout_ms": 120000},
                  {"do": "wait", "ms": 4000}, {"do": "sync", "name": f"lobby{n}", "timeout_ms": 120000}]
    return steps + [{"do": "state"}]


def custom_gear_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    got: dict = {}
    for text in logs.values():
        for who, moves in balance_parse(text).items():
            got.setdefault(who, {}).update(moves)
    results = []

    def summary(wid: int, side: str) -> tuple[int, int, int]:
        atk = [a for a in got.get(f"gear#{wid}", {}).get(side, {}).get("attacks", []) if a["dmg"] > 0]  # 0 = the body
        return (len(atk), max((a["box"][2] - a["box"][0] for a in atk), default=0),
                max((a["box"][3] - a["box"][1] for a in atk), default=0))
    for n in range(0, len(COOP_GEAR), 2):
        for base, wid in zip(COOP_GEAR[n], COOP_GEAR[n + 1]):
            own, seen, seen0 = summary(wid, "own"), summary(wid, "seen"), summary(base, "seen")
            ok = own[0] > 0 and seen[0] > 0 and (base in GEAR_SCATTER or all(abs(a - b) <= 20 for a, b in zip(seen[1:], seen0[1:])))
            results.append((ok, f"weapon {wid}: the friend's game plays {seen[0]} attacks {seen[1]}x{seen[2]} "
                                f"(attacker's own {own[0]}, {own[1]}x{own[2]}; base weapon {base} as seen {seen0[0]}, {seen0[1]}x{seen0[2]})"))
    return results


# Soma's gear when the stage starts, then his saved loadouts (slot -> item id): one with a ring in the other slot, one with a two-handed
# weapon and more HP, and one whose weapon he may not own.
BOOK_WORN = {0: 51 + 90, 1: 51 + 90, 3: 551 + 135, 6: 551 + 276, 8: 1651}
BOOK_LOADOUTS = {"One-handed": {0: 51 + 17, 2: 551 + 35, 3: 551 + 135, 7: 551 + 276, 9: 1652},
                 "Two-handed": {0: 51 + 90, 1: 51 + 90, 3: 551 + 305, 6: 551 + 276},
                 "Rare sword": {0: 51 + 160, 2: 551 + 35, 3: 551 + 305, 6: 551 + 276}}
BOOK_RARE = 51 + 160


def book_slots(gear: dict[int, int]) -> list[int]:
    return [gear.get(slot, 0) for slot in range(15)]


def book_loadouts_prepare(bot: Bot, args: argparse.Namespace) -> None:
    """The saved loadouts, only in the bots' own copies."""
    text = "".join(f'[[preset]]\nchar_id = 1\nname = "{name}"\nslots = {book_slots(gear)}\nslot14_qty = 0\n\n'
                   for name, gear in BOOK_LOADOUTS.items())
    (must_be_bot_path(bot.user_data) / "mod_loadouts.toml").write_text(text, encoding="utf-8")


def book_loadouts_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host opens the grimoire's menu and puts on each saved loadout from the list; the guest logs what its own game knows of it once the
    book is closed, which is when the game tells friends (sub_8245F528). --bots 1 plays it in Single Player and first looks at the same page
    on the preparations screen, where X must do nothing."""
    own = {(slot, gid) for gear in BOOK_LOADOUTS.values() for slot, gid in gear.items() if gid != BOOK_RARE}
    gear = [{"do": "set_char", "char": 1}, *({"do": "set_equip", "char": 1, "slot": s, "gid": g} for s, g in sorted(own)),
            *({"do": "set_equip", "char": 1, "slot": s, "gid": g} for s, g in enumerate(book_slots(BOOK_WORN))),
            {"do": "owned", "gid": BOOK_RARE}]
    if args.bots == 1:
        steps = BOOT + gear + [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
                               {"do": "wait", "ms": 2500},
                               {"do": "press", "button": "Down", "count": 2, "gap_ms": 500}, {"do": "press", "button": "A", "gap_ms": 3000},
                               {"do": "menu_page", "label": "lobby_front"}, {"do": "wait", "ms": 2500},
                               {"do": "press", "button": "X", "gap_ms": 1500}, {"do": "menu_page", "label": "lobby_x"},
                               {"do": "press", "button": "B", "gap_ms": 3000},
                               {"do": "wait_for", "state": "solo_prep", "timeout_ms": 10000}]
    else:
        steps = into_room(role, args.bots)
        steps[len(BOOT):len(BOOT)] = gear
    if role == "host":
        steps += [{"do": "launch", "chapter": 1, "hard": False}]
    steps += [{"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 180000},
              {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}]
    both = [{"do": "sync", "name": "book_start", "timeout_ms": 120000}, {"do": "gear_now", "label": "start"}]
    steps += both + ([{"do": "open_book"}, {"do": "wait_for", "state": "book", "timeout_ms": 10000}, {"do": "wait", "ms": 4000},
                      {"do": "press", "button": "X", "gap_ms": 500}, {"do": "wait_for", "state": "mod_page", "timeout_ms": 5000},
                      {"do": "wait", "ms": 4000}, {"do": "menu_page", "close": True, "label": "closed"}] if role == "host" else [])
    for n, name in enumerate(BOOK_LOADOUTS):
        if role == "host":
            if n == 1:
                steps += [{"do": "hp", "delta": -60}, {"do": "wait", "ms": 1000}]
            if n > 0:
                steps += [{"do": "open_book"}, {"do": "wait_for", "state": "book", "timeout_ms": 10000}, {"do": "wait", "ms": 2500}]
            steps += [{"do": "press", "button": "X", "gap_ms": 500}, {"do": "wait_for", "state": "mod_page", "timeout_ms": 5000},
                      {"do": "wait", "ms": 1500}, {"do": "pick_loadout", "n": n},
                      {"do": "wait_for", "state": "mod_page", "not": True, "timeout_ms": 5000}, {"do": "wait", "ms": 2500},
                      *({"do": "equipped", "char": 1, "slot": s} for s in range(15)),
                      {"do": "press", "button": "B", "gap_ms": 2500}, {"do": "wait_for", "state": "book", "not": True, "timeout_ms": 10000},
                      {"do": "wait", "ms": 2500}]
        steps += [{"do": "sync", "name": f"book{n}", "timeout_ms": 120000}, {"do": "wait", "ms": 1000},
                  {"do": "gear_now", "label": name.replace(" ", "_")},
                  {"do": "sync", "name": f"book{n}_logged", "timeout_ms": 120000}]
    if role == "host":
        steps += [{"do": "press", "button": "X", "gap_ms": 1200, "count": 2}, {"do": "menu_page", "label": "after_book"}]
    return steps + [{"do": "state"}, {"do": "sync", "name": "book_end", "timeout_ms": 120000}]


def book_loadouts_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    out = []
    host = logs["bot1"]
    owned = int((re.search(rf"owned gid {BOOK_RARE}: (\d+)", host) or [0, "0"])[1])
    want = {name: book_slots(gear) for name, gear in BOOK_LOADOUTS.items()}
    if not owned:  # he keeps the two-handed weapon he wears
        want["Rare sword"][:2] = want["Two-handed"][:2]
    else:  # two-handed, saved here with one hand only: the game fills both
        want["Rare sword"][1] = BOOK_RARE
    gears = {(bot, label.replace("_", " "), who): [int(g) for g in items.split(",")] for bot, text in logs.items()
             for label, who, items in re.findall(r"\[gear-now\] (\S+) player=\d (own|seen) gear=(\S+)", text)}
    out.append((gears.get(("bot1", "start", "own")) == book_slots(BOOK_WORN), f"start: {gears.get(('bot1', 'start', 'own'))}"))
    parts = re.split(r"\[loadouts\] '", host)[1:]
    out.append((len(parts) == len(want), f"{len(parts)} loadouts put on; want {len(want)}"))
    for (name, items), part in zip(want.items(), parts):
        got = gears.get(("bot1", name, "own"))
        # An empty hand reads as bare hands
        same = got is not None and [0 if g == 172 else g for g in got] == items
        out.append((same, f"{name}: wears {got}; want {items}"))
        saved = [int(g) for g in re.findall(r"equipped char 1 slot \d+: (\d+)", part)][:15]
        out.append((saved == got, f"{name}: the save holds the same: {saved}"))
        m = re.match(rf"{name}' put on at a grimoire: \d+ slots changed, (\d+) missing, (\d+) refused", part)
        out.append((bool(m) and int(m[1]) == (name == "Rare sword" and not owned) and m[2] == "0", f"{name}: {part.splitlines()[0]}"))
        if args.bots > 1:
            seen = gears.get(("bot2", name, "seen"))
            out.append((seen is not None and seen == got, f"{name}: the friend's game knows it once the book is closed: {seen}"))
    pages = dict(re.findall(r"\[test\] menu_page (\S+): (\w+)", host))
    out.append((pages.get("after_book") == "closed", f"X in the stage without a book opens nothing: {pages.get('after_book')}"))
    if args.bots == 1:
        out.append((pages.get("lobby_x") == "closed", f"X on the same page before the stage opens nothing: {pages.get('lobby_x')}"))
    bars = [tuple(map(int, m)) for m in re.findall(r"\[loadouts\] HP (\d+)/(\d+) -> (\d+)/(\d+)", host)]
    out.append((len(bars) == len(want) and all(now == (top if hp >= full else min(hp, top)) for hp, full, now, top in bars)
                and any(hp < full for hp, full, _, _ in bars) and len({b[3] for b in bars}) > 1, f"HP before -> after: {bars}"))
    return out


# item category -> first global item id
SKILL_GID = {5: 1551, 6: 1651, 7: 1851, 8: 1861, 9: 2061, 10: 2161, 11: 2211}
def skill_to_boss() -> list[dict]:
    """Next to the Ch1 boss at full HP. A held boss still drifts out of reach and stays held in the air if he
    jumped: let him move on first."""
    return [{"do": "enemy_hold", "on": False}, {"do": "wait", "ms": 1500}, {"do": "enemy_hold"},
            {"do": "boss_hp_set", "frac": 1.0}, {"do": "warp_enemy", "dx": -60, "dy": -20, "min_x": 3110, "face": True},
            {"do": "wait", "ms": 500}]


def skill_shape(move: dict) -> tuple[int, int, int]:
    """(strongest hit, width, height) of what a probed cast threw."""
    atk = [a for a in move.get("attacks", []) if a["dmg"] > 0 and a["t"] > 0]  # t = 0: still flying from before
    return (max((a["dmg"] for a in atk), default=0), max((a["box"][2] - a["box"][0] for a in atk), default=0),
            max((a["box"][3] - a["box"][1] for a in atk), default=0))


# Characters of the skill_levels check: id -> category, ids that go past 9 (skill_levels_core.h; verify_mod checks it). Soma: bullet
# souls of each make, one of them (39) also Charlotte's Flame Shot, and all that throw another skill's shot (0, 7, 16, 21, 25, 37, 48; 13 =
# Une, whose shot Buer, 37, throws).
LEVEL_CAST = {1: (6, (0, 6, 7, 13, 16, 21, 25, 39, 44, 48, 37)), 2: (7, (1, 2, 3, 4)), 6: (9, (0, 1, 2, 3, 5, 6, 7)), 7: (8, tuple(n for n in range(26) if n != 2)),
              8: (10, (0, 1, 2)), 9: (11, (0, 1, 2, 4)), 11: (5, (17, 18, 19))}
LEVEL_USED = {6: 0, 8: 0, 9: 1, 11: 19}  # one skill each that levels by use; Zhu Que's hits are the Axe's to the game
SKILL_LASTS = {(11, 4), (8, 16), (8, 25), (6, 13), (6, 37), (6, 48)}  # their notes, scythes, plants and gas stay (and she sings) for seconds, into the next probe
KIND_CATEGORY = {0: 6, 1: 5, 2: 7, 3: 9, 6: 10, 7: 11, 8: 8}  # the game's skill kinds -> item category
GIVE_CAPS = ((0, 9), (1, 12), (2, 15))


def level_cast(args: argparse.Namespace) -> list[tuple[int, int, tuple[int, ...]]]:
    only = {int(x) for x in args.skills.split(",")} if args.skills else None
    return [(c, LEVEL_CAST[c][0], tuple(i for i in LEVEL_CAST[c][1] if only is None or i in only))
            for c in sorted(parse_chapters(args.cast, 12)) if c in LEVEL_CAST]


def heal_steps(first: int, ids: list[int]) -> list[dict]:
    """Alucard's Soul Steal (4) and Dark Metamorphosis (0) at the Ch1 boss, at level 9 and 15, with a sword that makes it bleed.
    Below half its HP it would fall through the floor."""
    steps = [{"do": "god"}, {"do": "equip_now", "slot": 0, "gid": 90}, {"do": "track_enemy", "name": BOSS_CODE[1]},
             {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
    near = {"do": "warp_enemy", "dx": -35, "dy": -20, "min_x": 3110, "face": True}
    for iid in ids:
        for level in (9, 15):
            steps += [{"do": "equip_now", "slot": 8, "gid": first + iid}, {"do": "skill_level", "char": 2, "category": 7, "id": iid, "level": level},
                      {"do": "mana_full"}, *skill_to_boss(), {"do": "mark", "name": f"skill heal {iid} {level}"},
                      {"do": "press", "button": "B", "ms": 100, "gap_ms": 2500}]
            for _ in range(0 if iid else 12):
                steps += [{"do": "boss_hp_set", "frac": 1.0}, near, {"do": "wait", "ms": 150}, {"do": "press", "button": "X", "count": 4, "ms": 60, "gap_ms": 300}]
    return steps


def skill_levels_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Per character: every skill once at level 9 and once at 15 in an empty room, then one that levels by use hits the Ch1 boss."""
    steps = list(BOOT)
    prep = [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 2500}]
    for cid, cat, ids in level_cast(args):
        first = SKILL_GID[cat]
        by_copies = cat in (6, 7, 8)
        steps += [{"do": "unlock_levels", "tier": 2}, {"do": "set_char", "char": cid}]
        # the power of copies also grows with the share of all nine-copy stacks owned
        steps += [{"do": "set_mastery", "char": cid, "category": cat, "first": 0, "count": {6: 90, 7: 5, 8: 26}.get(cat, max(ids) + 1), "level": 9}]
        steps += [{"do": "set_equip", "char": cid, "slot": 8, "gid": first + ids[0]}, *prep]
        if by_copies:  # on the preparations screen: the most copies the game takes
            for tier, most in GIVE_CAPS:
                steps += [{"do": "unlock_levels", "tier": tier}, {"do": "log", "text": f"copies up to {most} c{cid}"},
                          {"do": "give", "gid": first + ids[0], "count": 9}, {"do": "wait", "ms": 1500}]
        steps += [{"do": "launch", "chapter": 1, "hard": False}, {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}]
        for iid in ids:
            lasts = (cat, iid) in SKILL_LASTS
            cast = [{"do": "press", "button": "B", "ms": 100, "gap_ms": 4500 if lasts else 1800}]
            steps += [{"do": "equip_now", "slot": 8, "gid": first + iid}, {"do": "wait", "ms": 1000}]
            for level in (9, 15):
                steps += [{"do": "skill_level", "char": cid, "category": cat, "id": iid, "level": level}, {"do": "mana_full"},
                          {"do": "mark", "name": f"skill {cid} {iid} {level}"}]
                steps += probe(f"skill#{cid}_{iid} {level}", cast, 2500) + [{"do": "wait", "ms": 4000 if lasts else 300}]
        if cid in LEVEL_USED:
            iid = LEVEL_USED[cid]
            steps += [{"do": "equip_now", "slot": 8, "gid": first + iid}, {"do": "track_enemy", "name": BOSS_CODE[1]},
                      {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000},
                      {"do": "skill_level", "char": cid, "category": cat, "id": iid, "level": 10, "less": 5}, {"do": "mana_full"},
                      {"do": "mark", "name": f"skill {cid} hits"}]
            steps += (skill_to_boss() + [{"do": "press", "button": "B", "ms": 100, "gap_ms": 2400}]) * 2 + [{"do": "wait", "ms": 1500}]
        if cid == 2:
            steps += heal_steps(first, [iid for iid in (4, 0) if not args.skills or str(iid) in args.skills.split(",")])
        steps += [{"do": "mark", "name": "skill end"}, {"do": "enemy_hold", "on": False}, {"do": "return_lobby"},
                  {"do": "wait_for", "state": "solo_prep", "timeout_ms": 90000}, {"do": "wait", "ms": 2500},
                  {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


def skill_levels_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "\n".join(logs.values())
    moves = balance_parse(text)
    items = {s.gid: s for s in balance_data().skills}
    parts = dict(re.findall(r"\[test\] mark (skill [^\n]*?)(?: t=\d+)?\n(.*?)(?=\[test\] mark skill |\Z)", text, re.S))
    out = []
    for cid, cat, ids in level_cast(args):
        for iid in ids:
            s = items[SKILL_GID[cat] + iid]
            dmg = {lv: skill_shape(moves.get(f"skill#{cid}_{iid}", {}).get(str(lv), {}))[0] for lv in (9, 15)}
            power = {lv: re.findall(rf"skill power char={cid} category={cat} id={iid} level=(\d+) \(asked for kind (\d+) id (\d+)\)",
                                    parts.get(f"skill {cid} {iid} {lv}", "")) for lv in (9, 15)}
            # what calls the shots (Tetra Spirit, Poison Spores) asks too, always for level 1, and hits nothing
            asked = {lv: {int(x) for x, _, _ in p} - {1} for lv, p in power.items()}
            shot = next(((int(k), int(n)) for lv, k, n in power[15] if lv == "15"), None)  # the shot can be another skill's
            a = items[SKILL_GID[KIND_CATEGORY[shot[0]]] + shot[1]] if shot else s
            want = (a.atk1 + (a.atk2 - a.atk1) * 14 / 8) / a.atk2
            got = dmg[15] / dmg[9] if dmg[9] else 0.0
            out.append((asked == {9: {9}, 15: {15}} and abs(got - want) <= 0.06 * want,
                        f"char {cid} {s.name}: damage {dmg[9]} -> {dmg[15]} = x{got:.2f}, want x{want:.2f}; levels {asked[9]}, {asked[15]}"))
        if cat in (6, 7, 8):
            gave = [int(n) for n in re.findall(rf"\[test\] give gid {SKILL_GID[cat] + ids[0]} .*?owned (\d+)", text)]
            out.append((gave == [most for _, most in GIVE_CAPS], f"char {cid}: copies stop at {gave}"))
        for iid in (i for i in (4, 0) if cid == 2 and (not args.skills or str(i) in args.skills.split(","))):
            got = {lv: [(int(a), int(b)) for a, b in re.findall(rf"skill heal id={iid} level={lv} (\d+) -> (\d+)", parts.get(f"skill heal {iid} {lv}", ""))]
                   for lv in (9, 15)}
            out.append((all(got.values()) and all(b == a * (2 if lv == 15 else 1) for lv, hits in got.items() for a, b in hits),
                        f"char 2 {items[SKILL_GID[cat] + iid].name}: heals at level 9 {got[9]}, at 15 {got[15]}, want twice as much"))
        if cid in LEVEL_USED:
            gid = SKILL_GID[cat] + LEVEL_USED[cid]
            ups = re.findall(rf"Mastery level up: item {gid} -> Lv (\d+)", parts.get(f"skill {cid} hits", ""))
            out.append((ups == ["10"], f"char {cid} {items[gid].name}: level ups by use {ups}"))
    return out


# Each character's own achievements (src/hero_achievements_core.h): id -> (item category, skills used in the chapter, the one that must
# hit the boss or None, what clearing Ch1 on Hard with them earns). Charlotte also casts Heal (2).
HERO_CAST = {1: (6, (0, 6, 39, 44), None, {"power_of_dominance"}), 2: (7, (1, 2, 3), None, {"dark_repertoire"}),
             3: (5, (0, 1, 2, 9), 9, {"full_toolbox", "paper_cut"}), 4: (5, (3,), 3, set()), 5: (5, (2,), 2, set()),
             6: (9, (0, 1, 2, 3), 3, {"glyph_scholar", "lights_out"}), 7: (8, (2, 4, 7, 8, 12, 13), None, {"show_off"}),
             8: (10, (0, 1, 2), 2, {"belnades_magic"}), 9: (11, (0, 1, 2, 3), 2, {"four_friends", "here_kitty"}),
             10: (5, (), None, {"nothing_but_the_whip"}), 11: (5, (17, 18, 19), 19, {"star_shower"})}
HERO_FINISH = 3  # Jonathan really kills the boss with it (the Paper Airplane); for the others a hit on the boss is enough


def hero_achievements_cast(args: argparse.Namespace) -> list[int]:
    return [c for c in sorted(parse_chapters(args.cast, 11)) if c in HERO_CAST]


def hero_achievements_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Per character, Ch1 on Hard: every skill of the list once, the finishing one at the boss, then the boss's chest."""
    steps = list(BOOT)
    for cid in hero_achievements_cast(args):
        cat, ids, finish, _ = HERO_CAST[cid]
        first = SKILL_GID[cat]
        press = {"do": "press", "button": "B", "ms": 100, "gap_ms": 2500}
        steps += [{"do": "set_char", "char": cid}]
        if ids:
            steps += [{"do": "set_mastery", "char": cid, "category": cat, "first": 0, "count": max(ids) + 1, "level": 8},
                      {"do": "set_equip", "char": cid, "slot": 8, "gid": first + ids[0]}]
        steps += [{"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 2500},
                  {"do": "launch", "chapter": 1, "hard": True}, {"do": "wait_for", "state": "chapter", "n": 1, "timeout_ms": 120000},
                  {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}, {"do": "god"},
                  {"do": "mark", "name": f"hero {cid}"}]
        for iid in ids:
            steps += [{"do": "equip_now", "slot": 8, "gid": first + iid}, {"do": "wait", "ms": 1000}, {"do": "mana_full"}, press]
        steps += [{"do": "achievements", "label": f"used{cid}"}, {"do": "track_enemy", "name": BOSS_CODE[1]}]
        if finish is not None:
            steps += [{"do": "equip_now", "slot": 8, "gid": first + finish}]
        if cid == HERO_FINISH:
            steps += beat_gergoth()[:-5]  # up to the lock's end, without the finish
            steps += [{"do": "wait", "ms": 5000}, {"do": "enemy_hold"}]
            for _ in range(6):  # the plane turns away: a few throws
                steps += [{"do": "boss_hp_set", "hp": 1}, {"do": "warp_enemy", "dx": -60, "dy": -20, "min_x": 3110, "face": True},
                          {"do": "mana_full"}, press]
            steps += [{"do": "enemy_hold", "on": False}, {"do": "wait", "ms": 3000}]
        else:
            steps += [{"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 4000}]
            if finish is not None:
                steps += (skill_to_boss() + [{"do": "mana_full"}, press]) * 2
                # Once the fight is on, his chest lies below the floor he breaks: fall with him, or it can't be reached.
                steps += [{"do": "enemy_hold", "on": False}, *beat_gergoth()[2:6]]
            steps += [{"do": "enemy_hold", "on": False}, {"do": "kill_boss"}, {"do": "wait", "ms": 3000}]
        steps += [{"do": "warp_boss_chest", "dy": -24}, {"do": "open_boss_chest", "tries": 6},
                  {"do": "wait_for", "state": "results", "timeout_ms": 60000}, {"do": "wait", "ms": 2000},
                  {"do": "mark", "name": "hero end"},
                  {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 120000}, {"do": "wait", "ms": 3000},
                  {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 1500}]
    return steps + [{"do": "state"}]


def hero_achievements_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "\n".join(logs.values())
    parts = {int(c): part for c, part in re.findall(r"\[test\] mark hero (\d+)[^\n]*\n(.*?)(?=\[test\] mark hero |\Z)", text, re.S)}
    out = []
    for cid in hero_achievements_cast(args):
        cat, ids, finish, want = HERO_CAST[cid]
        part = parts.get(cid, "")
        cast = {int(n) for n in re.findall(rf"\[test\] hero cast category={cat} id=(\d+)", part)}
        out.append((cast == set(ids), f"char {cid}: casts seen {sorted(cast)}; want {sorted(ids)}"))
        if finish is not None:
            hits = {int(n) for n in re.findall(rf"\[test\] hero skill hit category={cat} id=(\d+)", part)}
            out.append((finish in hits, f"char {cid}: skill hits seen {sorted(hits)}; want {finish} among them"))
        won = set(re.findall(r"\[achievements\] unlocked (\w+):", part))
        # Finishing the boss is only played by one; the others' boss is beaten by the test driver.
        need = {k for k in want if cid == HERO_FINISH or k not in ("lights_out", "here_kitty", "star_shower")}
        out.append((need <= won, f"char {cid}: won {sorted(won)}; want {sorted(need)}"))
    return out


# The +1 / +2 skills of v3.2.6 to v3.2.8 (src/retired_skills_core.h): (character, category, first id, the normal skills' ids).
OLD_SKILLS = ((11, 5, 20, (17, 18, 19)), (7, 8, 26, (11, 12, 13, 20, 19, 22)), (8, 10, 3, (0, 1, 2)))
OLD_WORN = ((11, 20, 17), (7, 32, 11), (8, 5, 2))  # (character, retired id worn, what is worn afterwards)
COOP_SPELL, COOP_GUARD, COOP_WEAPON = 1861 + 11, 551 + 305, 51 + 243  # Flame Shot, a new armour piece, Longinus +1


def skill_levels_coop_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """The host's save is one of v3.2.8; the guest's Richter throws his R. Boomerang at the Ch1 boss at level 9 and 15; both open the purple
    and the boss chest, the host for copies of a spell past nine, the guest for new gear."""
    host = role == "host"
    cid = 7 if host else 5
    setup = [{"do": "set_char", "char": cid}, {"do": "unlock_levels", "tier": 1 if host else 2}]
    if host:
        for c, cat, first, bases in OLD_SKILLS:
            setup += [{"do": "set_mastery", "char": c, "category": cat, "first": first, "count": 2 * len(bases), "level": 9}]
        for c, old, _ in OLD_WORN:
            cat = next(k for ch, k, _, _ in OLD_SKILLS if ch == c)
            # nothing in the other slots: a normal skill worn already would leave slot 8 empty
            setup += [{"do": "set_equip", "char": c, "slot": s, "gid": 0} for s in (9, 10, 11)]
            setup += [{"do": "set_equip", "char": c, "slot": 8, "gid": SKILL_GID[cat] + old}]
        setup += [{"do": "wait", "ms": 1000}, {"do": "mark", "name": "old skills"}]
        for c, cat, first, bases in OLD_SKILLS:
            setup += [{"do": "owned", "gid": SKILL_GID[cat] + n} for n in (*bases, *range(first, first + 2 * len(bases)))]
        setup += [{"do": "equipped", "char": c, "slot": 8} for c, _, _ in OLD_WORN]
    else:
        setup += [{"do": "set_equip", "char": cid, "slot": 8, "gid": 1551 + LEVEL_SHOT}]
    steps = into_room(role, args.bots)
    steps[len(BOOT):len(BOOT)] = setup
    if host:
        steps += [{"do": "wait", "ms": 2000}, {"do": "launch", "chapter": 1, "hard": True}]
    steps += [{"do": "wait_for", "state": "in_stage", "timeout_ms": 180000}, {"do": "wait_for", "state": "player", "timeout_ms": 60000},
              {"do": "wait", "ms": 5000}]
    px, py = chapter_chests(1, True, "purple")[0]
    dx = -10 if host else 10
    steps += [{"do": "chest_gives", "gid": COOP_SPELL if host else COOP_GUARD}]
    if host:
        steps += [{"do": "skill_level", "char": 7, "category": 8, "id": 11, "level": 9}]
    steps += [{"do": "warp", "x": px + dx, "y": py - 24, "label": "purple chest"}, {"do": "wait", "ms": 2500}, {"do": "sync", "name": "purple"},
              {"do": "mark", "name": "chest1_press"}, {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100}, {"do": "wait", "ms": 5000},
              {"do": "track_enemy", "name": BOSS_CODE[1]}, {"do": "warp_boss", "chapter": 1}, {"do": "wait", "ms": 5000},
              {"do": "sync", "name": "boss", "timeout_ms": 60000}, {"do": "enemy_hold"}, {"do": "wait", "ms": 1500}]
    steps += [{"do": "crit_luck", "n": 0}]  # a critical hit is twice as much
    for level in (9, 15):
        steps += [{"do": "boss_bar", "label": f"before{level}"}, {"do": "sync", "name": f"cast{level}", "timeout_ms": 60000}]
        if not host:
            steps += [{"do": "skill_level", "char": cid, "category": 5, "id": LEVEL_SHOT, "level": level},
                      {"do": "warp_enemy", "dx": -60, "dy": -20, "min_x": 3110, "face": True}, {"do": "wait", "ms": 500},
                      {"do": "press", "button": "B", "ms": 100, "gap_ms": 3500}]
        steps += [{"do": "sync", "name": f"hit{level}", "timeout_ms": 60000}, {"do": "wait", "ms": 1500}, {"do": "boss_bar", "label": f"after{level}"}]
    steps += [{"do": "enemy_hold", "on": False}, {"do": "chest_gives", "gid": COOP_SPELL if host else COOP_WEAPON}]
    if host:
        steps += [{"do": "skill_level", "char": 7, "category": 8, "id": 11, "level": 11}]
    # From the arena floor next to the boss a warp down to the chest fails: both leave first.
    steps += [{"do": "warp", "x": px + dx, "y": py - 24, "label": "clear of the boss"}, {"do": "wait", "ms": 2500},
              {"do": "sync", "name": "boss_down"}, {"do": "kill_boss"}, {"do": "warp_boss_chest", "dx": dx, "dy": -24}, {"do": "sync", "name": "chest"},
              {"do": "mark", "name": "chest2_press"}, {"do": "press", "button": "RT", "ms": 150, "gap_ms": 100},
              {"do": "wait_for", "state": "results", "timeout_ms": 30000, "required": False}, {"do": "wait", "ms": 3000}]
    return steps + [{"do": "sync", "name": "end", "timeout_ms": 60000}, {"do": "state"}]


def skill_levels_coop_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    host, guest = logs["bot1"], logs["bot2"]
    owned = {int(g): int(n) for g, n in re.findall(r"\[test\] owned gid (\d+): (-?\d+)", host)}
    old = [SKILL_GID[cat] + n for _, cat, first, bases in OLD_SKILLS for n in range(first, first + 2 * len(bases))]
    normal = [SKILL_GID[cat] + n for _, cat, _, bases in OLD_SKILLS for n in bases]
    out = [([owned.get(g) for g in old] == [0] * len(old), f"old +1 / +2 skills left in the save: {[g for g in old if owned.get(g) != 0]}"),
           (all(owned.get(g, 0) >= 1 for g in normal), f"copies of the normal skills: {[owned.get(g) for g in normal]}")]
    worn = {int(c): int(g) for c, g in re.findall(r"\[test\] equipped char (\d+) slot 8: (\d+)", host)}
    want = {c: SKILL_GID[next(k for ch, k, _, _ in OLD_SKILLS if ch == c)] + new for c, _, new in OLD_WORN}
    out.append((worn == want, f"worn instead: {worn}, want {want}"))
    lost: dict[int, list[int]] = {}
    for name, text in logs.items():
        hp = {m[0]: int(m[1]) for m in re.findall(r"\[test\] boss_bar (\w+): .*? hp=(\d+) ", text)}
        for level in (9, 15):
            lost.setdefault(level, []).append(hp.get(f"before{level}", 0) - hp.get(f"after{level}", 0))
    # One hit against one hit: how many of a throw land differs, and two at the same moment count as one big one
    throws = re.split(r"\[test\] skill power char=\d+ category=5 [^\n]*level=(\d+)", guest)
    hit: dict[int, int] = {9: 0, 15: 0}
    for level, text in zip(map(int, throws[1::2]), throws[2::2]):
        hit[level] = min(map(int, re.findall(r"meter hit boss (\d+)", text)), default=0)
    out.append((all(min(v) > 0 and max(v) - min(v) <= 1 for v in lost.values()) and hit[15] > hit[9] > 0,
                f"guest's R. Boomerang: a hit {hit[9]} at level 9, {hit[15]} at level 15; boss HP lost, seen by each bot: {lost[9]}, {lost[15]}"))
    got = [[(int(a), int(b), int(c)) for a, b, c in re.findall(r"\[test\] chest item gid (\d+) flag \d+ owned (-?\d+) -> (-?\d+) player \S+ local", t)]
           for t in (host, guest)]
    out.append((got[0] == [(COOP_SPELL, 9, 10), (COOP_SPELL, 10, 11), (COOP_SPELL, 11, 12), (COOP_SPELL, 12, 12)],
                f"host's spell from two chests, twice each (12 is the most with Hard+): {got[0]}"))
    out.append(([g for g, _, _ in got[1]] == [COOP_GUARD] * 2 + [COOP_WEAPON] * 2 and all(b == a + 1 for _, a, b in got[1]), f"guest's new gear: {got[1]}"))
    out += [("Stage ended" in t, f"{n}: played to the end of the stage") for n, t in logs.items()]
    return out


# ---- fps_probe: game logic that counts frames instead of time (tools/fps_probe.py) ----------------

def fps_rates(args: argparse.Namespace) -> list[int]:
    return [int(r) for r in str(args.fps_rates).split(",") if r.strip()]


def fps_spot(args: argparse.Namespace) -> tuple[int, int] | None:
    """Where the bot warps first: --fps-at, else the enemy's first placement in --chapter's stage file
    (None without one: the bot then only looks for it from where it stands)."""
    if args.fps_at:
        x, y = (int(v) for v in args.fps_at.split(","))
        return x, y
    import stage_map
    st = stage_map.CHAPTER_STAGE[args.chapter]
    path = stage_map.find_file(str(SANDBOX / "game"), str(SANDBOX / "user_data"),
                               f"stage00_{st}_set{'_hard' if args.hard else ''}.dat")
    spots = [(x, y) for n, x, y in (stage_map.read_set(path)[0] if path else []) if n == args.fps_enemy]
    return spots[0] if spots else None


def fps_probe_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """1 solo bot next to one enemy (--fps-enemy, a codename) in --chapter: probes it and its shots at each
    rate of --fps-rates, frame rate changed in the same stage."""
    spot = fps_spot(args)
    steps = list(BOOT) + [
        {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000},
        {"do": "wait", "ms": 2500}, {"do": "launch", "chapter": args.chapter, "hard": args.hard},
        {"do": "wait_for", "state": "chapter", "n": args.chapter, "timeout_ms": 120000},
        {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 4000},
        {"do": "god"}, {"do": "track_enemy", "name": args.fps_enemy}]
    if spot is None:
        steps.append({"do": "log", "text": f"fps_probe: no {args.fps_enemy} placed in Ch{args.chapter} "
                                           f"(tools/fps_probe.py where {args.fps_enemy}, then --chapter or --fps-at)"})
    for rate in fps_rates(args):
        steps += [{"do": "fps", "rate": rate}]
        if spot:
            steps += [{"do": "warp", "x": spot[0], "y": spot[1] - 16, "label": "fps_spot"}, {"do": "wait", "ms": 1500}]
        steps += [{"do": "warp_enemy", "dx": -args.fps_dx, "dy": -16, "face": True}, {"do": "wait", "ms": 1000},
                  {"do": "fps_probe", "label": f"r{rate}", "seconds": args.fps_seconds, "name": args.fps_enemy,
                   "motion": args.fps_motion, "hurt_ms": args.fps_hurt_ms}]
    return steps + [{"do": "fps", "rate": 60}, {"do": "state"}]


def fps_probe_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    import io
    import fps_probe
    text = "\n".join(logs.values())
    probes, out = fps_probe.parse(text), []
    for rate in fps_rates(args):
        p = probes.get(f"r{rate}")
        seen = p.fps if p else 0.0
        out.append((p is not None and abs(seen - rate) <= 0.15 * rate,
                    f"probe at {rate} FPS: {'ran at %.0f FPS' % seen if p else 'missing'}"))
        named = [k for k in (p.classes.values() if p else []) if k.name == args.fps_enemy]
        out.append((bool(named), f"{args.fps_enemy} updated during the {rate} FPS probe: {len(named)} class(es)"))
    if "warp_enemy: tracked enemy not seen" in text or "fps_probe: no " in text:
        out.append((False, f"{args.fps_enemy} never came into view: try --fps-at near it (tools/fps_probe.py where)"))
    buf = io.StringIO()
    rows = fps_probe.report(text, out=buf)
    print(buf.getvalue())
    mine = {int(v, 16) for v in args.fps_classes.split(",") if v.strip()}
    watched = [r for r in rows if r.verdict == "FRAMES" and (r.klass.name == args.fps_enemy or r.klass.vt in mine)]
    if args.fps_clean:
        out.append((not watched, f"{args.fps_enemy} and its shots count no frames: "
                                 f"{[fps_probe.fmt_row(r) for r in watched] or 'none left'}"))
    else:
        out.append((True, f"frame-counting fields of {args.fps_enemy}{' and ' + args.fps_classes if mine else ''}: "
                          f"{len(watched)} (the list above; --fps-clean makes them a failure)"))
    return out


def rafe_spread_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """Rafe plays his four pairs, then clears Ch1: the achievement Full Spread. The setting God Mode is off (it blocks achievements)."""
    steps = BOOT + [{"do": "roster", "select": 13}, {"do": "wait", "ms": 1500},
                    {"do": "press_until", "button": "A", "state": "solo_prep", "every_ms": 2500, "timeout_ms": 60000}, {"do": "wait", "ms": 2500},
                    {"do": "launch", "chapter": 1, "hard": False}, {"do": "wait_for", "state": "in_stage", "timeout_ms": 180000},
                    {"do": "wait_for", "state": "player", "timeout_ms": 60000}, {"do": "wait", "ms": 5000}, {"do": "god"}]
    for n in range(2):
        steps += [{"do": "press", "button": "RB", "ms": 80, "gap_ms": 1000}] if n else []
        steps += [{"do": "mana_full"}, {"do": "press", "button": "B", "ms": 80, "gap_ms": 2500}, {"do": "rafe", "label": f"magician{n}"}, {"do": "mana_full"},
                  {"do": "stick", "x": 1, "y": 0}, {"do": "wait", "ms": 120}, {"do": "press", "button": "B", "ms": 80, "gap_ms": 700},
                  {"do": "stick", "x": 0, "y": 0}, {"do": "wait", "ms": 2000}, {"do": "rafe", "label": f"chariot{n}"}]
    return steps + [*beat_gergoth(), {"do": "wait", "ms": 3000}, {"do": "state"}]


def rafe_spread_check(logs: dict[str, str], args: argparse.Namespace) -> list[tuple[bool, str]]:
    text = "".join(logs.values())
    return [("[achievements] unlocked full_spread" in text, "four pairs in one chapter and a clear earn Full Spread")]


SCENARIOS = {
    "sorin_moves": Scenario(
        "sorin_moves", "the host plays Sorin and uses each of his skills on the Ch1 boss (--sorin none: "
                       "no Sorin slot needed, its character gets his moves); checks damage dealt, "
                       "counters and that the guest receives the effects",
        2, sorin_moves_steps, sorin_moves_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_stats": Scenario(
        "sorin_stats", "damage dealt as the MVP card counts it, against the boss's real HP: the host's Sorin "
                       "swings, draws and dive kicks, then a dual crush with the guest, started once by each",
        2, sorin_stats_steps, sorin_stats_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_stats_hurt": Scenario(
        "sorin_stats_hurt", "damage taken as the MVP card counts it, against the HP Sorin and a teammate really lose",
        2, sorin_stats_steps, sorin_stats_check,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_release": Scenario(
        "sorin_release", "one Legend stage before a release: Sorin's whole tour with a friend watching, dive kicks and "
                         "stats, then he kills the boss alone; HP, animations and stats equal on both",
        2, sorin_release_steps, sorin_release_check, timeout_s=5400,
        mod_settings={"god_mode": False, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_dive_legend": Scenario(
        "sorin_dive_legend", "three rounds of Sorin's dive kicks and slide on the Ch1 Legend boss, with every collider in the log",
        2, sorin_dive_legend_steps, sorin_dive_legend_check, timeout_s=2400,
        mod_settings={"god_mode": False, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_counter": Scenario(
        "sorin_counter", "1 solo Sorin, counter draw (user_data/mod_sorin_counter.toml): crouch + B catches the Ch1 "
                         "boss's touch and answers with a perfect draw, an empty stance whiffs, B with a direction dashes; "
                         "--counter off: crouch + B is the dash cut",
        1, sorin_counter_steps, sorin_counter_check,
        mod_settings={"infinite_mana": True, "god_mode": False, "selected_tier": 0, "free_play_unlock_all": True},
        prepare=sorin_counter_prepare),
    "sorin_air": Scenario(
        "sorin_air", "two Sorins: every skill in the air, B pressed while landing, in other moves and right after a hit, and the counter "
                     "against several enemies and the Ch1 boss (front, behind, in the air, free), as host and as guest",
        2, sorin_air_steps, sorin_air_check, timeout_s=3600,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_stance": Scenario(
        "sorin_stance", "two Sorins: the counter's stance shows as long as it catches (ground, air, caught, run out, on the friend's "
                        "screen), the draws in the air hit, and the awakened flame stays on him while the camera scrolls",
        2, sorin_stance_steps, sorin_stance_check,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True},
        prepare=sorin_stance_prepare),
    "sorin_ultimate": Scenario(
        "sorin_ultimate", "the host's Sorin awakens for five diamonds, earns a bright one, spends five on his ultimate inside "
                          "the Ch1 boss (7 hits, unhurt, God Mode off), and leaves a second form with B twice; the "
                          "guest sees it",
        2, sorin_ultimate_steps, sorin_ultimate_check,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_rise": Scenario(
        "sorin_rise", "the host's Sorin does the rising cut (Up + B): height and fall, hits on the Ch1 boss, swing and second "
                      "jump out of it, crouching, awakened, and what the guest sees",
        2, sorin_rise_steps, sorin_rise_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_ult_crush": Scenario(
        "sorin_ult_crush", "the guest starts a dual crush while the host's Sorin is in his ultimate: before its burst the "
                           "five bright diamonds come back and he stays awakened, and he can start it again",
        2, sorin_ult_crush_steps, sorin_ult_crush_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_dive": Scenario(
        "sorin_dive", "the host's Sorin dive kicks the Ch1 boss: plain, while sheathing, letting go of a draw in the "
                      "kick, with a dash before or in it; checks bounces, that no pose hides the kick and what the guest sees",
        2, sorin_dive_steps, sorin_dive_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_colours": Scenario(
        "sorin_colours", "the host's Sorin draws in the colours of every sword (screenshots), and the guest "
                         "receives the right colours",
        2, sorin_colours_steps, sorin_colours_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_taunt": Scenario(
        "sorin_taunt", "the host's Sorin taunts (facepalm and sigh): held, let go at once, run out of, a charge out of it, awakened; "
                       "both players see the hand go up and come down, and the ghost",
        2, sorin_taunt_steps, sorin_taunt_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_charge": Scenario(
        "sorin_charge", "1 solo Sorin charges a draw while running (he must run on), taps attack while running, does quarter "
                        "circle + attack out of a run, gets MP for a perfect draw, and charges Y while running",
        1, sorin_charge_steps, sorin_charge_check,
        mod_settings={"infinite_mana": False, "god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_follow": Scenario(
        "sorin_follow", "the host's Sorin holds X or Y in the middle of a dash cut, a rising cut, the blades and a jump and lets go "
                        "in them or after them: the charge counts from the press, the move plays on, the guest sees glint and draw",
        2, sorin_follow_steps, sorin_follow_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_body": Scenario(
        "sorin_body", "1 solo Sorin goes through every stance and move once: the box he can be hit in, and "
                      "whether each of his animations plays to its end (--sorin-boxes draws the boxes)",
        1, sorin_body_steps, sorin_body_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_yamato": Scenario(
        "sorin_yamato", "Sorin and a Yamato swing in the same room, in three stages and a restart of one session (players swap parts for the third); "
                        "checks no bot crashes when his character object is created again",
        2, sorin_yamato_steps, sorin_yamato_check),
    "sorin_blade": Scenario(
        "sorin_blade", "Sorin with one weapon (--sorin-sword, default the Yamato) next to a Soma with a Muramasa: swing, command "
                       "special on the ground and in the air, quickdraw, distant cut (take screenshots)",
        2, sorin_blade_steps, sorin_blade_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_awake": Scenario(
        "sorin_awake", "two Sorins ask for the same outfit: only the one who awakens changes colour, on every "
                       "screen; also leaving the stage and dying while awakened (--sorin-custom: with the "
                       "host's own colours, which stay)",
        2, sorin_awake_steps, sorin_awake_check,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True},
        palettes=sorin_custom_tables),
    "sorin_gear": Scenario(
        "sorin_gear", "the host plays Sorin, the guest Alucard: every Ch1 brown / purple / boss chest list "
                      "the game builds is the one the data build predicts (--difficulty)",
        2, sorin_gear_steps, sorin_gear_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin": Scenario(
        "sorin", "character 12 (Sorin) in a co-op room: the host picks him (--sorin all: everyone), "
                 "every bot loads him in Ch1, moves, attacks and stays connected",
        2, sorin_steps, sorin_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_skills": Scenario(
        "sorin_skills", "1 solo bot: Sorin's leveling skills gain experience from their own hits and hit harder at level 15",
        1, sorin_skills_steps, sorin_skills_check, prepare=sorin_counter_prepare,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_level9": Scenario(
        "sorin_level9", "the host's Sorin uses each skill on the Ch1 boss at level 8 and 9: one hit, blade or bright diamond more at 9, and the guest is told",
        2, sorin_level9_steps, sorin_level9_check, prepare=sorin_counter_prepare,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "skill_levels": Scenario(
        "skill_levels", "1 solo bot: every skill of everybody but Sorin and the whip users (a few of Soma's souls) at level 9 and 15 deals what equal steps "
                        "give, one per character goes on to level 10 by use, copies stop at 9 / 12 / 15 (--cast, --skills = ids)",
        1, skill_levels_steps, skill_levels_check, timeout_s=2400,
        mod_settings={"god_mode": True, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "hero_achievements": Scenario(
        "hero_achievements", "1 solo bot, Ch1 on Hard with each character: their skills are seen when cast and when they hit, a clear earns their own "
                             "achievement, and Jonathan finishes the boss with the Paper Airplane (--cast)",
        1, hero_achievements_steps, hero_achievements_check, timeout_s=2700, prepare=achievements_prepare,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "skill_level_steps": Scenario(
        "skill_level_steps", "1 solo bot (Richter): R. Boomerang at levels 9 to 15: equal damage steps, locked levels, experience and level ups, whip attack unchanged",
        1, skill_level_steps_steps, skill_level_steps_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "skill_levels_coop": Scenario(
        "skill_levels_coop", "2 bots: old +1 / +2 skills in a save become the normal ones, both games see the same damage at level 9 and 15, "
                             "chests give copies past nine and new gear",
        2, skill_levels_coop_steps, skill_levels_coop_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "chest_dupe_mode": 1, "selected_tier": 0, "free_play_unlock_all": True}),
    "level_up": Scenario(
        "level_up", "1 solo bot levels up subweapons: the bundled \"What!?\" clip plays (--no-what: switched off, the game's own sound plays)",
        1, level_up_steps, level_up_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "mastery_growth": Scenario(
        "mastery_growth", "1 solo bot plays Julius, Shanoa, Maria, Charlotte, Jonathan, Richter and Simon with every skill at level 9: the "
                          "extra skills raise the weapon's maximum attack, and each one that does damage gains XP on the Ch1 boss",
        1, mastery_growth_steps, mastery_growth_check, timeout_s=2700,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "book_loadouts": Scenario(
        "book_loadouts", "Ch1, 2 bots (or --bots 1 in Single Player): the host puts on three saved loadouts with X at a grimoire; gear, save, HP "
                         "and what the friend's game knows of it",
        2, book_loadouts_steps, book_loadouts_check, timeout_s=900, prepare=book_loadouts_prepare,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "miser_ring": Scenario(
        "miser_ring", "1 solo bot: attack from gold with the Miser Ring (up to 10 million) and the +1 (up to 20 million), "
                      "in the stat totals and in real swings",
        1, miser_ring_steps, miser_ring_check, timeout_s=900,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "fps_probe": Scenario(
        "fps_probe", "1 solo bot next to one enemy (--fps-enemy codename, --chapter): which fields of it and of every "
                     "other object step per frame instead of per second, at 60 and 144 FPS (tools/fps_probe.py)",
        1, fps_probe_steps, fps_probe_check, timeout_s=900,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "fly_xp": Scenario(
        "fly_xp", "1 solo bot (Richter, Shanoa, Yoko, Maria) casts into Beelzebub's flies: experience once per cast",
        1, fly_xp_steps, fly_xp_check, timeout_s=1500,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "rafe": Scenario(
        "rafe", "1 solo bot: Rafe Harrow (character 13, needs a HOD_RAFE=1 sandbox) whips standing, running, in the air, into a wall and on the Ch1 boss",
        1, rafe_steps, rafe_check, timeout_s=600,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "rafe_pages": Scenario(
        "rafe_pages", "1 solo bot: equipment page of Rafe, Sorin and Jonathan, then he wins Ch1 in his own clothes; again with --keep-save on a build without him: "
                      "the same save still works (first run needs a HOD_RAFE=1 sandbox; screenshots at the \"shot\" marks)",
        1, rafe_pages_steps, rafe_pages_check, timeout_s=900, mod_settings={"god_mode": False},
    ),
    "rafe_moves": Scenario(
        "rafe_moves", "1 solo bot: Rafe does each ordinary move once; lists the animations of his sprite file the game plays (needs a HOD_RAFE=1 sandbox)",
        1, rafe_moves_steps, rafe_moves_check, timeout_s=600, mod_settings={"god_mode": False},
    ),
    "rafe_spread": Scenario(
        "rafe_spread", "1 solo bot: Rafe plays his four pairs, clears Ch1 and gets the achievement Full Spread (needs a HOD_RAFE=1 sandbox)",
        1, rafe_spread_steps, rafe_spread_check, timeout_s=600, prepare=achievements_prepare,
        mod_settings={"god_mode": False, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "rafe_subweapon": Scenario(
        "rafe_subweapon", "1 solo bot: Rafe throws the Knife with Up + X standing, in the air and after a lash; X alone and an empty slot stay his whip (needs a HOD_RAFE=1 sandbox)",
        1, rafe_subweapon_steps, rafe_subweapon_check, timeout_s=900,
        mod_settings={"god_mode": True, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "rafe_cards": Scenario(
        "rafe_cards", "1 solo bot: Rafe's first four card pairs on the held Ch1 boss: played, paid for, landed (needs a HOD_RAFE=1 sandbox)",
        1, rafe_cards_steps, rafe_cards_check, timeout_s=600,
        mod_settings={"god_mode": True, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "rafe_cards_coop": Scenario(
        "rafe_cards_coop", "the same by the host in co-op: the guest's game is told about every effect, his whip and his rush",
        2, rafe_cards_steps, rafe_cards_check, timeout_s=900,
        mod_settings={"god_mode": True, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "ui_pad": Scenario(
        "ui_pad", "1 solo bot, F6 open, rumble and forced repaints at once for 30 s: the game must not freeze (needs a connected controller)",
        1, ui_pad_steps, ui_pad_check),
    "yorick_skull": Scenario(
        "yorick_skull", "1 solo bot (Soma, then Sorin) hits the skulls the Yoricks kick: a shot with HP, no enemy, must not be read as one",
        1, yorick_skull_steps, yorick_skull_check, timeout_s=600,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 2, "free_play_unlock_all": True}),
    "card_rewards": Scenario(
        "card_rewards", "1 solo bot: what the blue cards give, on a Bone Pillar and Gergoth: max HP, damage dealt and taken, skill "
                        "experience (Richter), souls (Soma), spells (Charlotte), glyphs (Shanoa); --cast 5 = only Richter's part",
        1, card_rewards_steps, card_rewards_check, timeout_s=1500,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "crits": Scenario(
        "crits", "1 solo bot: critical hits of a sword and a subweapon (Fuma) and a spell (Charlotte) on Gergoth: how many at 0, 40 and 400 LCK, "
                 "1.5 times the damage, the gold number (--cast 11 = only Fuma)",
        1, crits_steps, crits_check, timeout_s=900,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "crits_coop": Scenario(
        "crits_coop", "2 bots: the guest's critical hits take the same HP off the boss in both games",
        2, crits_coop_steps, crits_coop_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "custom_gear": Scenario(
        "custom_gear", "1 solo bot: the game's own stat totals for every custom +1/+2 item, then every custom weapon "
                       "against the vanilla weapon it is made from: same hitboxes, more damage, real boss hits "
                       "(--cast 1,2,6; --weapons 146,155 = only these weapons, no stat totals; --cast 12 = Sorin's own items, needs a HOD_SORIN=1 sandbox)",
        1, custom_gear_steps, custom_gear_check, timeout_s=5400,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "custom_gear_coop": Scenario(
        "custom_gear_coop", "host Soma and guest Shanoa attack with custom weapons and their base weapons; checks the "
                            "friend's game plays the same special attack",
        2, custom_gear_coop_steps, custom_gear_coop_check, timeout_s=2400,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "balance": Scenario(
        "balance", "1 solo bot plays every character in --cast in Ch1's first room and records each attack's real "
                   "speed, reach, damage and MP cost (--gear save|start|mid|end|plus|plus2); feeds balance_model.py",
        1, balance_steps, balance_check, timeout_s=5400,
        mod_settings={"god_mode": True, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "lab": Scenario(
        "lab", "1 solo bot, one stage per character in --cast: best weapon of every class and best skills on a boss "
               "held still with endless HP (--live: it moves, and its attacks are recorded); writes lab.json",
        1, lab_steps, lab_check, timeout_s=5400,
        mod_settings={"god_mode": True, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "chest_dupe": Scenario(
        "chest_dupe", "2 bots open 3 Ch1 blue chests (guest +0/+300/+1500 ms after the host) and a "
                      "purple one; checks opener counts, extra drops, items each bot really receives "
                      "and that loot feed packets arrive",
        2, chest_dupe_steps, chest_and_loot_check,
        mod_settings={"god_mode": True, "chest_dupe_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True},
        extras_settings={"loot_feed_enabled": True, "loot_feed_broadcast": True,
                         "loot_feed_min_rarity": 1}),
    "loot_feed": Scenario(
        "loot_feed", "same run as chest_dupe, only checks that loot feed packets arrive",
        2, chest_dupe_steps, loot_feed_check,
        mod_settings={"god_mode": True, "chest_dupe_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True},
        extras_settings={"loot_feed_enabled": True, "loot_feed_broadcast": True,
                         "loot_feed_min_rarity": 1}),
    "dead_loot": Scenario(
        "dead_loot", "the guest dies and stays dead while the host opens Ch1 chests alone: it still gets the item or gold "
                     "of each (the first one while falling, the rest as a skeleton), and nothing from a blue chest",
        2, dead_loot_steps, dead_loot_check,
        mod_settings={"god_mode": False, "skeleton_revive_mode": 0, "chest_dupe_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True}),
    "clean_spawn": Scenario(
        "clean_spawn", "Ch10 on Legend four times with the same party, each stage failed: the packet of a dead player lies where the game reads at the guest's spawn "
                       "(without the fix it starts dead, with it alive), then one start as it comes",
        2, clean_spawn_steps, clean_spawn_check,
        mod_settings={"god_mode": False, "skeleton_revive_mode": 0, "selected_tier": 0, "free_play_unlock_all": True}),
    "boss_chest": Scenario(
        "boss_chest", "2 bots force a boss chest out (--chapter N, default 1; --hard for vanilla Hard), "
                      "the guest presses --boss-offset ms (300) after the host; checks openers, items "
                      "each bot receives, that the stage clear waits for the result and that the "
                      "roll list holds no custom +1/+2 gear",
        2, boss_chest_steps, boss_chest_check,
        mod_settings={"god_mode": True, "boss_chest_sync_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True},
        extras_settings={"loot_feed_enabled": True, "loot_feed_broadcast": True,
                         "loot_feed_min_rarity": 1}),
    "stage_flow": Scenario(
        "stage_flow", "host restarts Ch1 mid-stage, then returns everyone to the lobby; checks every "
                      "bot follows both and the room stays intact",
        2, stage_flow_steps, stage_flow_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "menu_tiers": Scenario(
        "menu_tiers", "1 bot, solo: LB / RB on the game's chapter select go through Normal, Hard, Hard+ and Legend; B saves "
                      "nothing, A does, and Legend starts from the menu",
        1, menu_tiers_steps, menu_tiers_check, timeout_s=400,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "menu_tiers_coop": Scenario(
        "menu_tiers_coop", "the host picks Legend on chapter select from the lobby; the guest's lobby, title card and "
                           "stage follow",
        2, menu_tiers_coop_steps, menu_tiers_coop_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "menu_tiers_locked": Scenario(
        "menu_tiers_locked", "1 bot, solo, Free Play off: LB / RB on chapter select skip the difficulties not earned yet",
        1, menu_tiers_locked_steps, menu_tiers_locked_check, timeout_s=400,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": False, "hard_ch6_cleared": False,
                      "hardplus_ch6_cleared": False, "hardplus_ch11_cleared": False}),
    "menu_survival": Scenario(
        "menu_survival", "a Survival team (Legend picked in F6): chapter select has no Boss Rush / Endless rows and no Hard+ / "
                         "Legend, and the match starts without a run",
        2, menu_survival_steps, menu_survival_check,
        mod_settings={"god_mode": True, "selected_tier": 2, "free_play_unlock_all": True}),
    "survival_flow": Scenario(
        "survival_flow", "a Survival match: the host's Restart and Return to Lobby are refused, both players stay in it, and "
                         "the run stats call it Survival",
        2, survival_flow_steps, survival_flow_check,
        mod_settings={"god_mode": False, "selected_tier": 2, "free_play_unlock_all": True}),
    "tier_records": Scenario(
        "tier_records", "1 bot, solo: Ch1 cleared on Legend, then on Hard: each keeps its own High Score and Best Time, "
                        "chapter select shows them (then run it with --keep-save: they are still there after a restart)",
        1, tier_records_steps, tier_records_check, timeout_s=1500,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "tier_records_coop": Scenario(
        "tier_records_coop", "the host starts Ch1 on Legend; the clear goes into both bots' Legend records, not Hard's",
        2, tier_records_coop_steps, tier_records_coop_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "menu_modes": Scenario(
        "menu_modes", "1 bot, solo: Boss Rush (Legend) and Endless (Hard) start from their rows under the last chapter of the "
                      "game's chapter select, and a chapter picked after them is an ordinary one",
        1, menu_modes_steps, menu_modes_check, timeout_s=900, prepare=menu_modes_prepare,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "menu_modes_coop": Scenario(
        "menu_modes_coop", "the host picks Boss Rush on chapter select from the lobby; the guest's lobby shows it and the "
                           "run starts for both",
        2, menu_modes_coop_steps, menu_modes_coop_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "hard_plus": Scenario(
        "hard_plus", "only the host picks Hard+ (--tier 2: Legend) and starts Ch1 Hard; checks every "
                     "bot loads the tier's stage file and rolls the purple chest from its table (blue = Water of Life online)",
        2, hard_plus_steps, hard_plus_check,
        mod_settings={"god_mode": True, "chest_dupe_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True}),
    "chest_colours": Scenario(
        "chest_colours", "2 bots open every reachable Ch1 blue and brown chest together "
                         "(--difficulty normal|hard|hardplus|legend); checks the co-op rules: every "
                         "blue chest gives Water of Life, brown chests roll their vanilla list",
        2, chest_colours_steps, chest_colours_check,
        mod_settings={"god_mode": True, "chest_dupe_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True}),
    "rando": Scenario(
        "rando", "Loot Randomizer: only the host turns it on (Balanced, seed 123456); 2 bots open "
                 "the Ch1 Normal blue and brown chests; checks both engines build the same map as "
                 "patchers/randomizer.py and every item is the seed's swap of a rolled entry",
        2, chest_colours_steps, rando_check,
        mod_settings={"god_mode": True, "chest_dupe_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True, "bonus_luck": 50, "rando_mode": 0},
        host_mod_settings={"rando_mode": 1, "rando_seed": RANDO_SEED}),
    "boss_hp_probe": Scenario(
        "boss_hp_probe", "RE probe (no PASS criteria beyond dumps taken): both bots dump Ch1's boss "
                         "before and after attacking it next to its live position, for finding the "
                         "boss HP field with tools/re/enemy_hp_diff.py",
        2, boss_hp_probe_steps, boss_hp_probe_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "boss_hp_bar": Scenario(
        "boss_hp_bar", "for every chapter in --chapters (default 1-11) the bots fight the boss for a "
                       "few seconds; checks the boss HP bar tracks the right boss, shows next to it and "
                       "drops when it is hit, with the same max HP on every bot",
        2, boss_hp_bar_steps, boss_hp_bar_check, timeout_s=7200,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True}),
    "results_card": Scenario(
        "results_card", "Ch1 Legend then Ch1 Normal: enemy clock (Legend enemies x1.30, Normal and "
                        "everything else x1.00), then God Mode off: 2 hits each, boss warp, guests die, the boss "
                        "dies; checks the MVP card carries every bot's deaths / damage taken, every "
                        "bot logs the whole party's final run stats (each row equal to that bot's own "
                        "numbers) and writes run_stats.tsv with damage dealt",
        2, results_card_steps, results_card_check, timeout_s=3600,
        mod_settings={"god_mode": False, "boss_chest_sync_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True, "mvp_card": True, "damage_share": True}),
    "meter_alone": Scenario(
        "meter_alone", "1 bot, solo while connected online: the damage meter counts all the HP Ch1's boss loses",
        1, meter_alone_steps, meter_alone_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True, "mvp_card": True, "damage_share": True}),
    "mvp_card": Scenario(
        "mvp_card", "2 bots fight Ch1's boss to the end; checks each bot's own damage count, the totals "
                    "shared over the sideband and that every bot shows the same MVP",
        2, mvp_card_steps, mvp_card_check, timeout_s=3600,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True, "mvp_card": True, "damage_share": True}),
    "boss_rush": Scenario(
        "boss_rush", "host starts Boss Rush (Hard by default) from the lobby; checks the guest "
                     "loads the same chapter and difficulty, and that every bot lands on the "
                     "chapter's arena spot (--rush-chapter 3: the hammer)",
        2, boss_rush_steps, boss_rush_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"rush_auto_warp": True, "rush_auto_advance": False, "rush_warp_into_arena": True}),
    "endless_over": Scenario(
        "endless_over", "End of an Endless run in co-op (Legend, Ch1): the ENDLESS OVER HUD hides after 10 s on "
                        "every bot, the scoreboard card closes after 10 s, the host's Difficulty stays on its Legend "
                        "pick, its Expansion tier goes back to its pre-run Hard and the guest's tier is left alone",
        2, endless_over_steps, endless_over_check, timeout_s=1800,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"endless_card": True, "rush_auto_warp": False, "rush_auto_advance": False}),
    "rush_skip": Scenario(
        "rush_skip", "Boss Rush Ch1 -> Ch2 with \"skip the lobby\" on: after the Ch1 clear every bot goes from Results into "
                     "Ch2 (--want-skip solo|host|guest: roles that must skip the lobby; --bots 1 = solo)",
        2, rush_skip_steps, rush_skip_check, timeout_s=1800,
        mod_settings={"god_mode": True, "boss_chest_sync_mode": 1, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"rush_auto_warp": True, "rush_auto_advance": True, "rush_skip_lobby": True}),
    "endless_leave": Scenario(
        "endless_leave", "a guest leaves the team during the host's Endless run (wave 8) and starts Ch1 alone; "
                         "checks the run ended for it and its enemies have normal HP",
        2, endless_leave_steps, endless_leave_check, timeout_s=1800,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True, "endless_card": True, "rush_auto_warp": False,
                         "rush_auto_advance": False}),
    "endless": Scenario(
        "endless", "Endless on a Ch1-only route from wave 8: boss HP on the 1.1x curve, kill + chest, "
                   "auto-advance relaunches Ch1 as wave 9 on Hard (loot step; boss HP still on the curve, "
                   "enemy clock x1.16 on every bot), then the host ends the run and every bot's scoreboard "
                   "carries the whole party",
        2, endless_steps, endless_check, timeout_s=3600,
        # infinite_mana off: with the sandbox's float soul on RB and endless MP the bots hover over the
        # boss chest and never land to open it (Frank, 2026-12-20).
        mod_settings={"god_mode": True, "boss_chest_sync_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True, "infinite_mana": False},
        extras_settings={"boss_hp_bar": True, "mvp_card": True, "damage_share": True, "endless_card": True,
                         "rush_auto_warp": False, "rush_auto_advance": True}),
    "sell_extras": Scenario(
        "sell_extras", "1 bot on the Single Player prep screen: seeds 9 of a weapon and armor and of protected consumable/"
                       "magic/subweapon/martial art items, runs Sell Extras (keep 2) twice; checks only "
                       "sellable items dropped to 2, protected ones untouched, gold = shop price / 4",
        1, sell_extras_steps, sell_extras_check, timeout_s=300),
    "sell_extras_lobby": Scenario(
        "sell_extras_lobby", "same sales as sell_extras, but every bot (host and guests) runs them in the "
                             "Multiplayer co-op lobby; checks each bot's sales",
        2, sell_extras_lobby_steps, sell_extras_check, timeout_s=600,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "palette_sync": Scenario(
        "palette_sync", "guests wear a custom green Soma palette, the host none; checks the host "
                        "receives it in the lobby and rewrites the game's colour data live (the "
                        "game reads every .COL once at boot)",
        2, palette_sync_steps, palette_sync_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"palettes_sync_enabled": True}, palettes=palette_tables),
    "voice_language": Scenario(
        "voice_language", "the host picks Japanese voices on character select, the guest keeps English: every bot hears "
                          "each player in their own language, in two stages in a row, and a change in the stage",
        2, voice_language_steps, voice_language_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"voice_language": "game"}),
    "pity_ping": Scenario(
        "pity_ping", "v3.1: 2 bots in Ch1 Hard (use --chapter 7 --hard for pity) ping each other (checks every bot shows both pings), "
                     "then open the boss chest with their pity streak at cap - 1 (Strong); checks the "
                     "first roll gives a 5-star item and a converted item really reaches the player",
        2, pity_ping_steps, pity_ping_check,
        mod_settings={"god_mode": True, "boss_chest_sync_mode": 1, "selected_tier": 0,
                      "free_play_unlock_all": True, "pity_mode": PITY_MODE},
        extras_settings={"map_pings": True, "loot_feed_enabled": True, "loot_feed_broadcast": True,
                         "loot_feed_min_rarity": 1}),
    "warp_spots": Scenario(
        "warp_spots", "host boss-warps the party inside each boss arena and outside its door "
                      "(--chapters 1-11); checks every bot settles on the spot, not pushed out of "
                      "the floor or a wall",
        2, warp_spots_steps, warp_spots_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True},
        timeout_s=3600),
    "party_scale": Scenario(
        "party_scale", "v3.2.1: only the host sets Party-Size Boss HP to Standard; every bot in Ch1 "
                       "counts the party, and the boss's max HP is the game's own x(1 + 0.1 per extra "
                       "player) on every bot (also logs the game's own co-op HP scaling; try --bots 3)",
        2, party_scale_steps, party_scale_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True,
                      "party_boss_scaling": 0},
        host_mod_settings={"party_boss_scaling": 2},
        extras_settings={"boss_hp_bar": True}),
    "curses": Scenario(
        "curses", "2 bots, Ch1 Normal twice: first the host alone sets Swift Foes, Cruel Foes and No Healing, then none while the guest "
                  "sets all; checks both bots play by the host's: enemy speed, damage of real hits, a potion, LCK, and no change in the stage",
        2, curses_steps, curses_check,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True, "party_boss_scaling": 0}),
    "curses_page": Scenario(
        "curses_page", "1 bot, solo: X on chapter select opens the curses page; its buttons put curses on, stay hidden from the game, and the stage has them",
        1, curses_page_steps, curses_page_check,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "curses_page_coop": Scenario(
        "curses_page_coop", "the host opens the curses page from the lobby; both play the stage with the curses it put on",
        2, curses_page_coop_steps, curses_page_coop_check,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "daily": Scenario(
        "daily", "1 bot, solo: the daily challenge's row under Endless starts its chapter with the day's curses and without God Mode, "
                 "the clear is kept and shown, and a chapter that isn't there can't be started",
        1, daily_steps, daily_check, timeout_s=900,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "practice": Scenario(
        "practice", "1 bot, solo: the practice row's options page, a boss that can't be beaten, the damage readout, and a save that is the same afterwards",
        1, practice_steps, practice_check, timeout_s=900,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "daily_coop": Scenario(
        "daily_coop", "host and guest have different days on their clocks: both play the host's challenge and each keeps the result",
        2, daily_coop_steps, daily_coop_check,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "rival": Scenario(
        "rival", "solo Ch1, a stage for each character of --rival: it steps in, follows, hits with weapon and skills, can be beaten; "
                 "the extra item, the player's death, leaving for the boss",
        1, rival_steps, rival_check, timeout_s=2400,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True, "party_boss_scaling": 0}),
    "rival_coop": Scenario(
        "rival_coop", "the curse Hunted in a room: the same rival in the same place for everybody, both players' hits count, and each gets the extra item",
        2, rival_coop_steps, rival_coop_check,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True, "party_boss_scaling": 0}),
    "dual_crush": Scenario(
        "dual_crush", "both bots trigger dual crushes on --chapter's boss on --difficulty hardplus|legend (or in an "
                      "Endless run at --crush-wave N): every crush hit is x2 / x4 / the wave curve, against the DEF "
                      "the boss has on the reference difficulty",
        2, dual_crush_steps, dual_crush_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True}),
    "sorin_crush": Scenario(
        "sorin_crush", "Sorin's own dual crush (--sorin host: with Alucard, all: two Sorins; --bots 3: the third only "
                       "watches): hit boxes of every beat, and every player's picture breaks",
        2, sorin_crush_steps, sorin_crush_check,
        mod_settings={"god_mode": True, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True}),
    "sorin_crush_solo": Scenario(
        "sorin_crush_solo", "one player: the screen shatter at Full, Light and Off (still picture, shake, enemies' clock, shield)",
        1, sorin_crush_solo_steps, sorin_crush_solo_check,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "sorin_crush_hurt": Scenario(
        "sorin_crush_hurt", "the same without God Mode: the pair can't be hurt during it",
        2, sorin_crush_steps, sorin_crush_check,
        mod_settings={"god_mode": False, "infinite_mana": True, "selected_tier": 0, "free_play_unlock_all": True},
        extras_settings={"boss_hp_bar": True}),
    "jukebox_sync": Scenario(
        "jukebox_sync", "mini music player + Lobby Sync in the lobby: the host plays its own songs, the "
                        "guest has none and streams them; checks song, time (within 1.5 s), seek, "
                        "auto-next at a song's end, pause, a guest resuming for everyone, the song "
                        "ending while that guest is DJ, Next, a cut-off download finishing in the "
                        "background, and that the guest fetched the next song early (starts within "
                        "1 s of the host); --jb-shuffle with shuffle on",
        2, jukebox_sync_steps, jukebox_sync_check, timeout_s=600, prepare=jukebox_prepare,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "aura": Scenario(
        "aura", "Card auras: 2 bots in Ch1, the host wears all 36 one after the other, the guest a green one; checks what "
        "each draws, nothing in the lobby, the teammates switch, taking it off and dying in one",
        2, aura_steps, aura_check, timeout_s=600,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True}),
    "player_cards": Scenario(
        "player_cards", "Player cards: 2 bots in the lobby, the host wears Frost, the guest the 8-bit castle, then the plain card, then into the stage; checks "
        "that both see both, each on its own place (stops for a screenshot)",
        2, player_cards_steps, player_cards_check, timeout_s=300),
    "lobby_countdown": Scenario(
        "lobby_countdown", "Lobby countdown: 2 bots start it, cancel it, let it run out with the guest in the shop and with the host in the "
        "equipment menu, and start at once; both see the same",
        2, lobby_countdown_steps, lobby_countdown_check, timeout_s=900,
        mod_settings={"god_mode": True, "selected_tier": 0, "free_play_unlock_all": True}),
    "prestige": Scenario(
        "prestige", "Prestige: 1 bot at level 2 opens the main menu's row, is stopped by a missing seal, then prestiges; the save on the disk starts "
        "over with every skill at level 1 and a backup beside it",
        1, prestige_steps, prestige_check, timeout_s=400, prepare=prestige_prepare),
    **{f"prestige_{name}": Scenario(
        f"prestige_{name}", f"Prestige cut short by a power cut {when}",
        1, lambda i, role, args: BOOT + [{"do": "wait", "ms": 3000}, *prestige_look("fresh")], prestige_cut_check(counts), timeout_s=300, prepare=prestige_cut_prepare(counts))
       for name, when, counts in (("cut_early", "before the new level is written: all stays as it was", False), ("cut_late", "after it: the next start finishes it", True))},
    "prestige_seal": Scenario(
        "prestige_seal", "Prestige: 1 bot beats Ch1 on Legend and gets its seal on the results and on chapter select; stats at level 0 and 10",
        1, prestige_seal_steps, prestige_seal_check, timeout_s=700, prepare=prestige_prepare,
        mod_settings={"god_mode": False, "infinite_mana": False, "selected_tier": 0, "free_play_unlock_all": False}),
    "prestige_coop": Scenario(
        "prestige_coop", "Prestige in one lobby: 2 bots, first the guest, then the host; orbs on the cards, the message, and the room falls back to "
        "what everybody has",
        2, prestige_coop_steps, prestige_coop_check, timeout_s=700, prepare=prestige_prepare, mod_settings={"free_play_unlock_all": False}),
    "prestige_gold_coop": Scenario(
        "prestige_gold_coop", "Prestige gold in co-op: 2 bots at level 10 and 1, each opens a red chest of Ch1; both get the gold with their own percent",
        2, prestige_gold_coop_steps, prestige_gold_coop_check, timeout_s=400, prepare=prestige_prepare),
    "prestige_leave": Scenario(
        "prestige_leave", "The Prestige row in the lobby, 2 bots: into every page of the menu, back, and into a stage; the row never shows on another page",
        2, prestige_leave_steps, prestige_leave_check, timeout_s=500, prepare=prestige_prepare),
    "aura_unlock": Scenario(
        "aura_unlock", "Card auras without test cheats: the host's copy owns all 92 cards and wears its aura, the guest's is one "
        "short and wears none; in a test build with HRMOD_TEST_CARD_RATE=1 the guest then wins Gergoth's card and gets its aura",
        2, aura_unlock_steps, aura_unlock_check, timeout_s=1500, prepare=aura_unlock_prepare,
        mod_settings={"god_mode": True, "selected_tier": 2, "free_play_unlock_all": True}),
    "achievements": Scenario(
        "achievements", "Main menu, 1 bot: the names of the game's 12 achievements, the Achievements and Customization pages, a pop-up "
        "(stops at each for a screenshot)",
        1, achievements_steps, achievements_check, prepare=achievements_prepare, mod_settings={"god_mode": False}),
    "database_menu": Scenario(
        "database_menu", "Main menu and the menu with the compendiums, 1 bot: their Database rows open the book, the menus work on after it, and a stage that starts closes it "
        "(stops at each for a screenshot)",
        1, database_menu_steps, database_menu_check),
    "achievements_coop": Scenario(
        "achievements_coop", "Ch1 on Hard, 2 bots, the guest a skeleton when Gergoth dies: Boned for the host only, Tough Blood, no Storm the "
        "Castle after a warp; the aura of Half a Deck shows with 46 cards and not with 45",
        2, achievements_coop_steps, achievements_coop_check, timeout_s=1500, prepare=achievements_coop_prepare,
        mod_settings={"god_mode": False, "skeleton_revive_mode": 0, "selected_tier": 0, "free_play_unlock_all": True}),
    "teammates": Scenario(
        "teammates", "v3.2: 2 bots in Ch1, the guest warps far away; checks each bot's teammate "
                     "locator (distance vs the real gap, arrow only when far, DOWN for the guest's "
                     "skeleton) and that ticking a wishlist item saves mod_extras.toml",
        2, teammates_steps, teammates_check,
        mod_settings={"god_mode": False, "selected_tier": 0, "free_play_unlock_all": True}),
}


def menu_steps(i: int, role: str, args: argparse.Namespace) -> list[dict]:
    if getattr(args, "follow", False):
        # Interactive: after booting, the bot runs steps appended to bots/<bot>/follow.txt
        # (one TOML table body per line, `end` to stop). Used for menu calibration and probes.
        path = BOTS / f"bot{i + 1}" / "follow.txt"
        return BOOT + [{"do": "state"}, {"do": "follow", "path": str(path)}, {"do": "state"}]
    return BOOT + [{"do": "wait", "ms": args.idle_s * 1000}, {"do": "state"}]


# ---- Several scenarios in one session ---------------------------------------------------

LAST_ONLY = {"endless_leave"}  # the guest leaves the team: nothing can follow it
# These count button presses on the game's own menu pages, from the cursor and difficulty of a fresh start.
ALONE = ("menu_", "survival_", "tier_records")


def scenario_args(args: argparse.Namespace, scen: Scenario) -> argparse.Namespace:
    """The arguments as this scenario sees them when it runs alone."""
    return argparse.Namespace(**{**vars(args), "scenario": scen.name})


def scenario_settings(scen: Scenario, args: argparse.Namespace, role: str) -> tuple[dict, dict]:
    """(mod_progress.toml keys, mod_extras.toml keys) one bot starts with."""
    mod, extras = dict(scen.mod_settings), dict(scen.extras_settings)
    if scen.name in ("chest_dupe", "loot_feed"):
        mod |= {"chest_dupe_mode": 1, "chest_dupe_window_ms": args.dupe_window_ms}
    if role == "host":
        mod |= scen.host_mod_settings
    if getattr(args, "no_what", False):
        extras["level_up_what"] = False
    return mod, extras


def split_steps(raw: list[dict], role: str, n: int) -> tuple[list[dict], list[dict]] | None:
    """(what it does at the main menu, what it does after the menus) of a scenario's steps."""
    if raw[:len(BOOT)] != BOOT:
        return None
    if n == 1:
        return [], raw[len(BOOT):]
    room = into_room(role, n)[len(BOOT):]
    for j in range(len(BOOT), len(raw) - len(room) + 1):
        if raw[j:j + len(room)] == room:
            return raw[len(BOOT):j], raw[j + len(room):]
    return None


def why_not_together(scens: list[Scenario], args: argparse.Namespace) -> str:
    """Why these scenarios can't share a session ('' = they can)."""
    if len({s.bots for s in scens}) > 1:
        return "they need different numbers of bots: " + ", ".join(f"{s.name} {s.bots}" for s in scens)
    for s in scens:
        if s.prepare or s.palettes:
            return f"{s.name} changes files the game reads at its start"
        if len(scens) > 1 and s.name.startswith(ALONE):
            return f"{s.name} needs the game's menus as they are after a fresh start"
    for role in ("host", "guest"):
        seen: dict = {}
        for s in scens:
            for part in scenario_settings(s, args, role):
                for k, v in part.items():
                    if seen.setdefault(k, (v, s.name))[0] != v:
                        return f"{k} is {seen[k][0]} for {seen[k][1]} and {v} for {s.name}"
    n = args.bots or scens[0].bots
    rosters = []
    for s in scens:
        a = scenario_args(args, s)
        a.bots = n
        for i in range(n):
            role = "host" if i == 0 else "guest"
            parts = split_steps(s.build_steps(i, role, a), role, n)
            if parts is None:
                return f"{s.name} has its own way through the menus"
            if any(st["do"] == "roster" for st in parts[0]) or (n == 1 and any(st["do"] == "roster" for st in parts[1])):
                rosters.append(s.name)
    if len(set(rosters)) > 1:  # the character picker was only ever used at a fresh main menu
        return "more than one of them uses the character picker: " + ", ".join(dict.fromkeys(rosters))
    if sum(s.name in LAST_ONLY for s in scens) > 1:
        return "only one can be last"
    return ""


def session_order(scens: list[Scenario], args: argparse.Namespace) -> list[Scenario]:
    """The one that picks a character on the roster first, the one that breaks up the team last."""
    def key(s: Scenario) -> int:
        a = scenario_args(args, s)
        a.bots = args.bots or s.bots
        if s.name in LAST_ONLY:
            return 2
        return 0 if any(st["do"] == "roster" for st in s.build_steps(0, "host", a)) else 1
    return sorted(scens, key=key) if len(scens) > 1 else scens


def session_steps(scens: list[Scenario], i: int, role: str, args: argparse.Namespace) -> list[dict]:
    """One bot's script for all of them: menus once, back to the lobby (co-op) or main menu (solo) in between."""
    n = args.bots
    out: list[dict] = []
    for k, scen in enumerate(scens):
        raw = scen.build_steps(i, role, scenario_args(args, scen))
        if len(scens) == 1:
            return raw
        if k == 0:
            out += raw[:len(BOOT)] + [{"do": "mark", "name": f"part_{scen.name}_begin"}] + raw[len(BOOT):]
        else:
            before, body = split_steps(raw, role, n)
            # Barrier files stay until the run ends: two scenarios with a "sync end" must not share one.
            out += [{**st, "name": f"p{k}_{st['name']}"} if st["do"] == "sync" else st for st in before + body]
        out.append({"do": "mark", "name": f"part_{scen.name}_end"})
        if k == len(scens) - 1:
            break
        tier = {"do": "tier", "tier": scens[k + 1].mod_settings.get("selected_tier", 0)}
        stop_rush = [{"do": "rush_stop"}] if role == "host" else []  # a Boss Rush would go on in the next stage
        clean = [*stop_rush, {"do": "release_all"}, {"do": "god", "on": False}, {"do": "dummy", "on": False}, {"do": "enemy_hold", "on": False}]
        leave = [{"do": "wait_for", "state": "in_stage", "not": True, "timeout_ms": 60000},
                 # Already in the lobby: no press. Behind a results screen: A leads there.
                 {"do": "press_until", "button": "A", "state": "lobby", "every_ms": 2500, "timeout_ms": 120000}]
        if n > 1:
            out += [{"do": "sync", "name": f"part{k}_over", "timeout_ms": 180000}, *clean]
            out += [{"do": "return_lobby"}] if role == "host" else []
            out += leave + [{"do": "wait", "ms": 3000},
                            {"do": "wait_for", "state": "peers", "n": n - 1, "timeout_ms": 60000}]
            out += [tier] if role == "host" else []
            out += [{"do": "sync", "name": f"part{k}_next", "timeout_ms": 180000}]
        else:
            # A at the main menu opens the prep screen and B closes it, so this works from anywhere.
            out += [*clean, {"do": "return_lobby"}, *leave, {"do": "wait", "ms": 1500}, tier,
                    {"do": "press_until", "button": "B", "state": "main_menu", "every_ms": 2500, "timeout_ms": 60000},
                    {"do": "wait", "ms": 1500}]
        out.append({"do": "mark", "name": f"part_{scens[k + 1].name}_begin"})
    return out


STATE_LINE = re.compile(r"\[test\] state: (.*)")


def part_log(text: str, name: str) -> str | None:
    """What one bot logged during one scenario of a shared session (with the game's start in front of it), None if it never got to its end."""
    m = re.search(rf"\[test\] mark part_{name}_begin [^\n]*\n(.*?)^[^\n]*\[test\] mark part_{name}_end ", text, re.M | re.S)
    if not m:
        return None
    start = text[:text.rfind("\n", 0, text.index("[test] mark part_")) + 1]
    states = STATE_LINE.findall(m.group(1))  # the driver's closing line shows the state at the end of the script
    return start + m.group(1) + f"[test] DONE ok (its part) {states[-1] if states else ''}\n"


# ---- Checks that already passed ---------------------------------------------------------

LEDGER = "passed.json"


def data_stamp() -> str | None:
    """What game data the sandbox holds; None = unknown (files newer than the last data build)."""
    manifest = SANDBOX / "installed_manifest.json"
    try:
        stamp = json.loads(manifest.read_text(encoding="utf-8"))["data_hash_short"]
        built = manifest.stat().st_mtime
        data = SANDBOX / "game" / "assets" / "data"
        if any(f.stat().st_mtime > built + 120 for ext in ("*.dat", "*.tsv", "*.txrc") for f in data.rglob(ext)):
            return None
        return stamp
    except (OSError, ValueError, KeyError):
        return None


def check_key(scen: Scenario, args: argparse.Namespace, exe_sha: str, data: str) -> str:
    """Same key = the same check on the same build: exe, data, every step, settings and pass rule."""
    a = scenario_args(args, scen)
    a.bots = args.bots or scen.bots
    roles = [(i, "host" if i == 0 else "guest") for i in range(a.bots)]
    what = [scen.name, exe_sha, data, args.delay_ms, getattr(args, "wishlist", ""), os.environ.get("HOD_NODLC", ""),
            inspect.getsource(scen.check), [scen.build_steps(i, r, a) for i, r in roles],
            [scenario_settings(scen, a, r) for _, r in roles],
            [scen.palettes(r, a) if scen.palettes else "" for _, r in roles]]
    return hashlib.sha256(json.dumps(what, sort_keys=True, default=str).encode()).hexdigest()


def ledger(update: dict | None = None) -> dict:
    """{key: when and where it passed}, shared by every worktree on the PC. update: add these."""
    ROOMS_DIR.mkdir(parents=True, exist_ok=True)
    path = ROOMS_DIR / LEDGER
    with open(ROOMS_DIR / "passed.lock", "a+") as fh:
        _lock_blocking(fh)
        try:
            try:
                known = json.loads(path.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                known = {}
            if update:
                known = dict(list({**known, **update}.items())[-500:])
                path.write_text(json.dumps(known, indent=1), encoding="utf-8")
            return known
        finally:
            _unlock(fh)


# ---- Run ----------------------------------------------------------------------------

def driver_in_exe(exe: Path) -> bool:
    data = exe.read_bytes()
    return DRIVER_MARKER in data


def wait_for_bots(bots: list[Bot], procs: dict[str, subprocess.Popen], timeout_s: int) -> dict:
    start = time.monotonic()
    status = {b.name: "running" for b in bots}
    last_report = 0.0
    while time.monotonic() - start < timeout_s:
        for b in bots:
            if status[b.name] != "running":
                continue
            text = b.log.read_text(encoding="utf-8", errors="replace") if b.log.exists() else ""
            if "[test] DONE" in text:
                status[b.name] = "done ok" if "[test] DONE ok" in text else "done failed"
            elif procs[b.name].poll() is not None:
                status[b.name] = f"exited (code {procs[b.name].returncode})"
        if all(s != "running" for s in status.values()):
            break
        if any(s.startswith("done failed") or s.startswith("exited") for s in status.values()):
            # One bot failed: the others would only wait at the next barrier.
            time.sleep(3)
            break
        now = time.monotonic()
        if now - last_report > 30:
            last_report = now
            for b in bots:
                text = b.log.read_text(encoding="utf-8", errors="replace") if b.log.exists() else ""
                tests = [l for l in text.splitlines() if "[test]" in l]
                print(f"  [{int(now - start):4d}s] {b.name}: {tests[-1].split('[test]', 1)[1].strip() if tests else '(starting)'}")
        time.sleep(0.5)
    for b in bots:
        if status[b.name] == "running":
            status[b.name] = "timed out"
    return status


def run(args: argparse.Namespace) -> int:
    if args.scenario == "menu":
        scen = Scenario("menu", "bots boot to the main menu and idle (or follow a step file)",
                        1, menu_steps, lambda logs, a: [],
                        timeout_s=(6 * 3600 if args.follow else args.idle_s + 240),
                        mod_settings={"god_mode": True, "chest_dupe_mode": 1,
                                      "boss_chest_sync_mode": 1, "selected_tier": 0,
                                      "free_play_unlock_all": True})
        scens = [scen]
    else:
        scens = session_order([SCENARIOS[name] for name in args.scenario.split(",")], args)
        reason = why_not_together(scens, args) if len(scens) > 1 else ""
        if reason:
            raise SystemExit(f"[ERROR] these can't share a session: {reason}. Run them one by one, "
                             "or solo ones at the same time in rooms of their own (--room).")
        if getattr(args, "wishlist", "") and len(scens) > 1:
            raise SystemExit("[ERROR] --wishlist works with one scenario at a time")
    n = args.bots or scens[0].bots
    if n > MAX_BOTS_PER_ROOM:
        raise SystemExit(f"[ERROR] at most {MAX_BOTS_PER_ROOM} bots per room")
    args.bots = n
    exe = Path(args.exe) if args.exe else SANDBOX / "game" / "harmonyrecomp.exe"
    if not exe.exists():
        raise SystemExit(f"[ERROR] no exe at {exe}")
    if under(exe, STABLE_GAME.parent / "game"):
        raise SystemExit("[ERROR] bots never use the stable install's exe")
    if not driver_in_exe(exe):
        raise SystemExit(f"[ERROR] {exe} has no test driver (src/testbot.cpp). Build it "
                         "(tools/re/build_exe.ps1) and pass --exe, or install it to the sandbox.")
    if LOOPBACK_MARKER not in exe.read_bytes():
        print("  note: this exe binds the bots' sockets on all interfaces, so Windows Firewall asks "
              "(UAC) once per new bot folder. Rebuild from current main to bind loopback only.")
    if args.sound != "play" and MUTE_MARKER not in exe.read_bytes():
        raise SystemExit(f"[ERROR] {exe} can't silence the mod's own sounds, and tests must not be heard. Build it from "
                         "current main (tools/re/build_exe.ps1); --sound play only if the user wants to hear it.")
    keys: dict[str, str] = {}
    data = data_stamp() if args.scenario != "menu" else None
    if data:
        exe_sha = hashlib.sha256(exe.read_bytes()).hexdigest()
        keys = {s.name: check_key(s, args, exe_sha, data) for s in scens}
        known = {} if args.again or args.keep_open or args.prepare_only else ledger()
        for s in [s for s in scens if keys[s.name] in known]:
            print(f"SKIP {s.name}: passed on this exact build ({known[keys[s.name]]}). Nothing it covers has "
                  "changed since; --again repeats it anyway.")
            scens.remove(s)
        if not scens:
            print("RESULT: PASS   nothing left to test")
            return 0
    ticket, others = None, 0
    if not args.prepare_only:
        refuse_if_game_running()
        stop_recorded()
        ticket, others = wait_for_room_slot(n, args.max_instances, args.queue_timeout)
    try:
        code, lost = run_admitted(args, scens, n, exe, others, keys)
        if lost and not args.safe_menus and not args.keep_open:
            print("The bots got lost in the menus: starting over once at the slow pace (--safe-menus).")
            use_menus(False)
            code, _ = run_admitted(args, scens, n, exe, others, keys)
        return code
    finally:
        if ticket:
            ticket.release()


def wait_for_server(server: subprocess.Popen, server_log: Path, port: int,
                    timeout_s: float = 60.0) -> None:
    """Blocks until the room's server has bound its socket (it logs that line right
    after bind). A blind sleep was not enough: with several rooms starting at once
    Python took over 5 s to start, the bots' first HELLO hit a closed port and the
    host stayed offline ("no answer from server")."""
    deadline = time.monotonic() + timeout_s
    started = time.monotonic()
    while time.monotonic() < deadline:
        if server.poll() is not None:
            raise SystemExit(f"[ERROR] room server exited (code {server.returncode}); see {server_log}")
        try:
            if "bot test server on" in server_log.read_text(encoding="utf-8", errors="replace"):
                waited = time.monotonic() - started
                if waited > 2.0:
                    print(f"  room server took {waited:.1f} s to start listening on {port}")
                return
        except OSError:
            pass
        time.sleep(0.1)
    subprocess.run(["taskkill", "/PID", str(server.pid), "/T", "/F"], capture_output=True)
    raise SystemExit(f"[ERROR] room server did not start listening on {port} within {timeout_s:.0f} s")


def lost_in_menus(logs: dict[str, str]) -> bool:
    """A bot's script failed and no bot ever got as far as the finished team (co-op) or the main menu (solo)."""
    arrived = "sync guests_ready passed" if len(logs) > 1 else "reached main_menu"
    return any("[test] FAIL" in t for t in logs.values()) and not any(arrived in t for t in logs.values())


def run_admitted(args: argparse.Namespace, scens: list[Scenario], n: int, exe: Path, others: int,
                 keys: dict[str, str]) -> tuple[int, bool]:
    """(exit code, whether the bots never got through the menus)"""
    server_port, lobby_base, claim = pick_ports(args, n)
    slow = args.slow if args.slow > 0 else (1.0 if others == 0 else 1.5)
    if slow != 1.0:
        print(f"  timed steps x{slow:g} ({others} other bot instance(s) running)")

    bots = [Bot(f"bot{i + 1}", i, "host" if i == 0 else "guest", []) for i in range(n)]
    for b in bots:
        b.steps = slow_steps(session_steps(scens, b.index, b.role, args), slow)
    for scen in scens:
        print(f"Scenario {scen.name}: {scen.about}")
    print(f"Preparing {n} bot install(s) in {BOTS} from {SANDBOX} (exe {exe})")
    print(f"Room {ROOM or '(default)'}: server 127.0.0.1:{server_port}, lobby ports "
          f"{lobby_base}..{lobby_base + 2 * (n - 1)}")
    wished = {"wishlist": wishlist_pairs(args)} if getattr(args, "wishlist", "") else {}
    if wished:
        print(f"  wishlist: {len(wished['wishlist'])} item(s) {wished['wishlist']}")
    for b in bots:
        settings, extras_settings = {}, dict(wished)
        for scen in scens:
            mod, extras = scenario_settings(scen, args, b.role)
            settings |= mod
            extras_settings |= extras
        scen = scens[0]  # palettes / prepare: only ever alone (why_not_together)
        prepare_bot(b, exe, settings, extras_settings, server_port, lobby_base,
                    scen.palettes(b.role, args) if scen.palettes else None,
                    keep_save=getattr(args, "keep_save", False))
        if scen.prepare:
            scen.prepare(b, args)
    if claim:
        claim.close()
    if args.prepare_only:
        for b in bots:
            print(f"  {b.name} ({b.role}): {b.dir}  script {b.script}")
        return 0, False

    sync_dir = must_be_bot_path(BOTS / "sync")
    if sync_dir.exists():
        shutil.rmtree(sync_dir)
    sync_dir.mkdir(parents=True)
    server_log = BOTS / "server.log"
    server_log.unlink(missing_ok=True)
    entries = []
    server = subprocess.Popen([sys.executable, str(Path(__file__).resolve()), "_serve",
                               "--port", str(server_port), "--delay-ms", str(args.delay_ms),
                               "--log", str(server_log)],
                              creationflags=subprocess.CREATE_NO_WINDOW)
    entries.append({"kind": "server", "pid": server.pid, "port": server_port,
                    "lobby_port_base": lobby_base})
    record_running(entries)
    wait_for_server(server, server_log, server_port)

    procs: dict[str, subprocess.Popen] = {}
    try:
        for b in bots:
            env = os.environ.copy()
            env.update({
                "HRMOD_TEST_SCRIPT": str(b.script),
                "HRMOD_TEST_BOT": b.name,
                "HRMOD_TEST_BOTS": str(n),
                "HRMOD_TEST_SYNC_DIR": str(sync_dir),
                "HRMOD_TEST_FORCE_RELAY": "1" if args.delay_ms > 0 else "0",
                "HRMOD_TEST_DROP_SKIP_ACKS": "1" if getattr(args, "skip_lost_acks", False) else "0",
                "HRMOD_TEST_AUDIO": args.sound,
                "HRMOD_TEST_AUDIO_DIR": str(b.dir / "sound"),
            })
            if (b.dir / "sound").is_dir():
                shutil.rmtree(must_be_bot_path(b.dir / "sound"))
            (b.dir / "sound").mkdir()
            si = subprocess.STARTUPINFO()
            si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            si.wShowWindow = SW_SHOWNOACTIVATE
            cmd = [str(b.game / "harmonyrecomp.exe"),
                   f"--game_data_root={SANDBOX / 'game' / 'assets'}",
                   f"--user_data_root={b.user_data}",
                   f"--log_file={b.log}", "--log_level=info",
                   f"--audio_mute={'false' if args.sound == 'play' else 'true'}"]
            p = subprocess.Popen(cmd, cwd=str(b.game), env=env, startupinfo=si)
            procs[b.name] = p
            entries.append({"kind": "game", "pid": p.pid, "bot": b.name})
            record_running(entries)
            print(f"  started {b.name} ({b.role}) pid {p.pid}")
            time.sleep(args.stagger_s)
        timeout = int((args.timeout or sum(s.timeout_s for s in scens)) * max(1.0, slow))
        status = wait_for_bots(bots, procs, timeout)
        if args.keep_open:
            print("--keep-open: bots stay up; stop them with `bot_test.py stop`.")
    finally:
        if not args.keep_open:
            for b in bots:
                p = procs.get(b.name)
                if p and p.poll() is None:
                    subprocess.run(["taskkill", "/PID", str(p.pid), "/T", "/F"], capture_output=True)
            if server.poll() is None:
                subprocess.run(["taskkill", "/PID", str(server.pid), "/T", "/F"],
                               capture_output=True)
            (BOTS / "running.json").unlink(missing_ok=True)
    if args.sound == "record" and not args.keep_open:
        for b in bots:
            print("  sound: " + mix_sound(b))
    lost = args.scenario != "menu" and lost_in_menus({b.name: b.whole_log() for b in bots})
    return report(scens, bots, status, args, keys), lost


def wishlist_pairs(args) -> list[list[int]]:
    """--wishlist: 'boss' = every item of --chapter's boss chest (any character) from the loot
    catalog, on Hard when --hard or pity_ping's Ch1 (always Hard), else Normal; or 'T:ID,T:ID'."""
    spec = args.wishlist.strip()
    if spec != "boss":
        return [[int(t), int(i)] for t, i in (p.split(":") for p in spec.split(",") if p.strip())]
    mode = 1 if args.hard or (args.scenario == "pity_ping" and args.chapter == 1) else 0
    tsv = SANDBOX / "game" / "assets" / "data" / "hrmod" / "loot_catalog.tsv"
    pairs: set[tuple[int, int]] = set()
    for line in tsv.read_text(encoding="utf-8").splitlines():
        f = line.split("\t")
        if len(f) >= 8 and f[0] == "C" and f[1] == str(args.chapter) and f[2] == str(mode) \
                and f[3] == "boss" and 2 <= int(f[6]) <= 15:
            pairs.add((int(f[6]), int(f[7])))
    return [list(p) for p in sorted(pairs)]


WISH_LOCAL = re.compile(r"\[test\] wishlist drop: You got (.+?) \(local")
WISH_REMOTE = re.compile(r"\[test\] wishlist drop: (.+?) got (.+?) \(remote\)")


def wishlist_check(bots: list[Bot], logs: dict[str, str]) -> list[tuple[bool, str]]:
    """With --wishlist: each bot logs its own wished drop, the other bots log it as a remote
    drop from the loot feed, the wishlist survives in mod_extras.toml and parses cleanly."""
    results = []
    local = {n: WISH_LOCAL.findall(t) for n, t in logs.items()}
    for b in bots:
        text = logs[b.name]
        results.append((bool(local[b.name]), f"{b.name}: local wishlist drop(s) {local[b.name]}"))
        remote = WISH_REMOTE.findall(text)
        others = {n: items for n, items in local.items() if n != b.name and items}
        want = {(n, i) for n, items in others.items() for i in items}
        got = {(n, i) for n, i in remote}
        results.append((want <= got, f"{b.name}: remote wishlist drop(s) {sorted(got)}; want {sorted(want)}"))
        toml = b.user_data / "mod_extras.toml"
        wl = [l for l in toml.read_text(encoding="utf-8").splitlines() if l.startswith("wishlist =")] \
            if toml.exists() else []
        results.append((bool(wl) and wl[0] != "wishlist = []",
                        f"{b.name}: mod_extras.toml wishlist line after the run: {wl[0][:80] if wl else 'missing'}"))
        bad = "failed to parse mod_extras.toml" in text
        results.append((not bad, f"{b.name}: no mod_extras.toml parse warning"))
    return results


def report(scens: list[Scenario], bots: list[Bot], status: dict | None, args, keys: dict[str, str] | None = None) -> int:
    """PASS / FAIL of every scenario of the run. What passed goes into the ledger (keys)."""
    whole = {b.name: b.whole_log() for b in bots}
    codes = []
    shared = len(scens) > 1 or any("[test] mark part_" in t for t in whole.values())
    for scen in scens:
        logs = whole
        if shared:
            parts = {name: part_log(text, scen.name) for name, text in whole.items()}
            missing = [name for name, text in parts.items() if text is None]
            if missing:
                began = any(f"[test] mark part_{scen.name}_begin" in t for t in whole.values())
                fails = [f"{name}: {line.split('[test]', 1)[1].strip()}" for name, text in whole.items()
                         for line in text.splitlines() if "[test] FAIL" in line] if began else []
                codes.append(write_report(scen, bots, args, [(False, m) for m in fails or [
                    f"{', '.join(missing)}: {'did not finish it' if began else 'not run, the session ended before it'}"]]))
                continue
            logs = parts
        codes.append(report_one(scen, bots, logs, None if shared else status, args))
        if codes[-1] == 0 and keys and scen.name in keys:
            ledger({keys[scen.name]: f"{time.strftime('%Y-%m-%d %H:%M')}, {BOTS / f'report_{scen.name}.txt'}"})
    if len(scens) > 1:
        print("SESSION: " + ", ".join(f"{s.name} {'PASS' if c == 0 else 'FAIL'}" for s, c in zip(scens, codes)))
        if any(codes):
            print("The same command again repeats only what has not passed.")
    return max(codes)


def report_one(scen: Scenario, bots: list[Bot], logs: dict[str, str], status: dict | None, args) -> int:
    args = scenario_args(args, scen)
    checks: list[tuple[bool, str]] = []
    for b in bots:
        st = status.get(b.name) if status else None
        text = logs[b.name]
        if st is not None:
            checks.append((st == "done ok", f"{b.name}: script {st}"))
        else:
            checks.append(("[test] DONE ok" in text, f"{b.name}: script finished ok"))
        for line in text.splitlines():
            if "[test] FAIL" in line:
                checks.append((False, f"{b.name}: {line.split('[test]', 1)[1].strip()}"))
    checks += scen.check(logs, args)
    if getattr(args, "wishlist", ""):
        checks += wishlist_check(bots, logs)
    return write_report(scen, bots, args, checks)


def write_report(scen: Scenario, bots: list[Bot], args, checks: list[tuple[bool, str]]) -> int:
    lines = [f"Scenario {scen.name}  ({time.strftime('%Y-%m-%d %H:%M:%S')}, {len(bots)} bots, "
             f"delay {args.delay_ms} ms)"]
    for ok, msg in checks:
        lines.append(f"  {'PASS' if ok else 'FAIL'}  {msg}")
    passed = all(ok for ok, _ in checks) and bool(checks)
    lines.append(f"RESULT: {'PASS' if passed else 'FAIL'}   logs: {BOTS}\\<bot>\\bot.log")
    text = "\n".join(lines)
    print(text)
    (BOTS / f"report_{scen.name}.txt").write_text(text + "\n", encoding="utf-8")
    return 0 if passed else 1


def mix_sound(bot: Bot) -> str:
    """Lays the game's sound and the mod's (one file per sound engine) over each other: <bot>/sound.wav."""
    files = [f for f in sorted((bot.dir / "sound").glob("*.wav")) if f.with_name(f.name + ".start").exists()]
    try:
        import wave

        import numpy as np
    except ImportError:
        return f"{bot.name}: recorded in {bot.dir / 'sound'} (one file per source; numpy would mix them)"
    tracks = []
    for f in files:
        rate = int.from_bytes(f.read_bytes()[24:28], "little")
        pcm = np.fromfile(f, dtype="<f4", offset=44)
        pcm = pcm[:len(pcm) // 2 * 2].reshape(-1, 2)
        if len(pcm) and np.abs(pcm).max() > 0:
            if rate != 48000:
                at = np.arange(int(len(pcm) * 48000 / rate)) * rate / 48000
                pcm = np.stack([np.interp(at, np.arange(len(pcm)), pcm[:, c]) for c in (0, 1)], axis=1)
            tracks.append((int(f.with_name(f.name + ".start").read_text()), pcm))
    if not tracks:
        return f"{bot.name}: nothing but silence was played"
    first = min(t for t, _ in tracks)
    offsets = [(t - first) * 48 for t, _ in tracks]
    mix = np.zeros((max(o + len(p) for o, (_, p) in zip(offsets, tracks)), 2), dtype=np.float32)
    for o, (_, pcm) in zip(offsets, tracks):
        mix[o:o + len(pcm)] += pcm
    out = bot.dir / "sound.wav"
    with wave.open(str(out), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(48000)
        w.writeframes((np.clip(mix, -1, 1) * 32767).astype("<i2").tobytes())
    return f"{bot.name}: {out} ({len(mix) / 48000:.0f} s, starts at {time.strftime('%H:%M:%S', time.localtime(first / 1000))})"


def scenario_names(value: str) -> str:
    names = [v.strip() for v in value.split(",") if v.strip()]
    bad = [v for v in names if v not in SCENARIOS]
    if bad or not names:
        raise argparse.ArgumentTypeError(f"unknown scenario {', '.join(bad) or '(none)'}; see `list`")
    return ",".join(dict.fromkeys(names))


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    room_opts = argparse.ArgumentParser(add_help=False)
    room_opts.add_argument("--room", help="parallel room name: own bots-<room>/ folder and free ports")
    sub = ap.add_subparsers(dest="cmd", required=True)

    def port_opts(p):
        p.add_argument("--max-instances", type=int,
                       default=int(os.environ.get("HOD_BOT_MAX_INSTANCES", DEFAULT_MAX_INSTANCES)),
                       help="queue until at most this many bot games run on the PC (all rooms; "
                            "a run alone always starts). Default 4 or HOD_BOT_MAX_INSTANCES")
        p.add_argument("--sound", choices=("mute", "record", "play"), default="mute",
                       help="mute (default): silent; record: silent, but written to <bot folder>/sound.wav; play: out loud, "
                            "only when the user asks to hear it")
        p.add_argument("--safe-menus", action="store_true", help="go through the menus at the old, slow pace")
        p.add_argument("--queue-timeout", type=int, default=7200, help="seconds to wait in the queue")
        p.add_argument("--slow", type=float, default=0,
                       help="stretch waits/gaps/timeouts (default: 1, or 1.5 when other bots run)")
        p.add_argument("--server-port", type=int, default=0,
                       help="private server UDP port (default 47670, or a free one with --room)")
        p.add_argument("--lobby-port-base", type=int, default=0,
                       help="bot i's lobby port = base + 2*i (default 47700, or server+30)")

    def scenario_opts(p):
        p.add_argument("--bots", type=int, default=0, help="number of bots (default: scenario's)")
        p.add_argument("--dupe-window-ms", type=int, choices=range(100, 501, 10), default=500,
                       metavar="100..500",
                       help="Co-op Chest Dupe window for chest scenarios (10 ms steps, default 500)")
        p.add_argument("--rush-chapter", type=int, default=1)
        p.add_argument("--no-what", action="store_true", help="level_up: the \"What!?\" jingle switched off")
        p.add_argument("--sorin-sword", type=int, default=0, metavar="ID",
                       help="sorin_moves: weapon id he holds, 165..194 or 240 (0: what the save has)")
        p.add_argument("--sorin-outfit", type=int, default=0, help="sorin_moves: his outfit colour, 0..7")
        p.add_argument("--sorin-custom", action="store_true",
                       help="sorin_awake: the host wears its own colours, the guest the next outfit")
        p.add_argument("--counter", choices=("on", "off"), default="on",
                       help="sorin_counter: the counter draw on or switched off (mod_sorin_counter.toml)")
        p.add_argument("--sorin-boxes", action="store_true",
                       help="sorin_moves: outline his live damage boxes on screen")
        p.add_argument("--sorin", choices=("host", "all", "none"), default="host",
                       help="sorin: who picks character 12 (none: whatever the save holds)")
        p.add_argument("--rival", default="2-12", help="rival: who comes, a stage each (default 2-12: everybody; the player is Soma)")
        p.add_argument("--partner", type=int, default=2, help="sorin_crush: who does it with Sorin (6 = Shanoa; default 2, Alucard)")
        p.add_argument("--keep-save", action="store_true",
                       help="bots keep the profile and save of their last run instead of a fresh sandbox copy")
        p.add_argument("--pal-slot", type=int, choices=range(-1, 8), default=-1,
                       help="palette_sync: pin the guests' green palette to this outfit colour (0..7, -1 = worn)")
        p.add_argument("--pal-skin", choices=["", "yuki"], default="",
                       help="palette_sync: guests wear the Yuki Terumi skin (green hair sheet fx) "
                            "instead of the plain green palette")
        p.add_argument("--pal-hair", action="store_true",
                       help="palette_sync: guests also split Soma's hair from the coat (red hair); "
                            "checks the host rewrites Soma's sprite sheets for it")
        p.add_argument("--pal-same", action="store_true",
                       help="palette_sync: host and guest pick the same Soma outfit")
        p.add_argument("--pal-scan", action="store_true",
                       help="palette_sync: log where guest memory holds Soma's palettes (dev, ~40 s)")
        p.add_argument("--chapters", default="1-11",
                       help="boss_hp_bar / warp_spots: chapters to visit, e.g. 1-11 or 1,3,7")
        p.add_argument("--warp-after-ms", type=int, default=5000,
                       help="warp_spots: wait this long after the player appears before the first warp")
        p.add_argument("--sink-px", type=int, default=0,
                       help="warp_spots: the host's boss warps land this many px lower, like a "
                            "character whose feet reach further down than the bots' (Alucard ~25)")
        p.add_argument("--next-form", dest="next_form_chapters", type=lambda v: parse_chapters(v),
                       default=[], help="boss_hp_bar: chapters (6) where the bots also beat the first form")
        p.add_argument("--fight-ms", type=int, default=60000,
                       help="boss_hp_bar: how long the bots attack a boss before giving up")
        p.add_argument("--rush-tier", type=int, choices=(0, 1, 2, 3), default=1)
        p.add_argument("--jb-shuffle", action="store_true",
                       help="jukebox_sync: the host shuffles its songs (checks compare host vs guest)")
        p.add_argument("--chest-dy", type=int, default=0,
                       help="endless: warp this many px off the boss chest's resting y (0 = on the ground "
                            "where it landed; -24 left the Normal run's bots hovering over it, 2026-12-20)")
        p.add_argument("--want-skip", default="",
                       help="rush_skip: comma list of roles (solo, host, guest) that must skip the lobby")
        p.add_argument("--skip-lost-acks", action="store_true",
                       help="rush_skip: the host never hears its guests' \"Results saved\", so everyone must give up the "
                            "skip and still get to the next stage through the lobby")
        p.add_argument("--skip-endless", action="store_true",
                       help="rush_skip: Endless on Ch1 from wave 8 (loot tier step in the skip) instead of Boss Rush Ch1 -> Ch2")
        p.add_argument("--menu-mode", choices=tuple(MENU_ROW), default="boss_rush",
                       help="menu_modes_coop: the row the host picks")
        p.add_argument("--endless-tier", type=int, choices=(0, 1, 2, 3), default=0,
                       help="endless: the Difficulty the run starts on (0 Normal .. 3 Legend)")
        p.add_argument("--tier", type=int, choices=(1, 2), default=1,
                       help="hard_plus: tier the host picks, 1 Hard+ / 2 Legend")
        p.add_argument("--difficulty", choices=sorted(DIFFICULTY), default="normal",
                       help="chest_colours: Ch1 difficulty (hardplus/legend: the host picks the tier)")
        p.add_argument("--chapter", type=int, default=1, choices=range(1, 12),
                       help="boss_chest: chapter whose boss chest the bots open")
        p.add_argument("--crush-wave", type=int, default=0,
                       help="dual_crush: start an Endless run at this wave instead (start tier: --endless-tier)")
        p.add_argument("--hard", action="store_true",
                       help="boss_chest: play the chapter on vanilla Hard (tier 0)")
        p.add_argument("--boss-offset", type=int, default=300,
                       help="boss_chest: guest's RT press after the host's, ms")
        p.add_argument("--aura-cast", default="", metavar="IDS",
                       help='aura: these characters wear a few auras instead, one bot each, e.g. "12,2,7" (set --bots to match), in --chapter')
        p.add_argument("--fps-enemy", default="oferia", help="fps_probe: enemy codename (oferia = Frozen Shade)")
        p.add_argument("--fps-rates", default="60,144", help="fps_probe: frame rate limits to probe at, lowest first")
        p.add_argument("--fps-at", default="", metavar="X,Y", help="fps_probe: warp here first (default: its first placement)")
        p.add_argument("--fps-dx", type=int, default=96, help="fps_probe: stand this far left of the enemy")
        p.add_argument("--fps-seconds", type=float, default=8.0, help="fps_probe: length of each probe")
        p.add_argument("--fps-classes", default="", metavar="VTS",
                       help="fps_probe: classes (vtables, e.g. 0x821E1234) of the enemy's shots to watch too")
        p.add_argument("--fps-motion", action="store_true",
                       help="fps_probe: also write every object's place per frame (tools/fps_probe.py motion)")
        p.add_argument("--fps-hurt-ms", type=int, default=0,
                       help="fps_probe: the enemy reacts to a hit every so many ms (0 = never; Ectoplasm charges after one)")
        p.add_argument("--fps-clean", action="store_true",
                       help="fps_probe: fail if the enemy or --fps-classes still count frames (after the fix)")
        p.add_argument("--cast", default="1-11", help="balance, mastery_growth, fly_xp: character ids, e.g. 1-11 or 4,12")
        p.add_argument("--skills", default="", help="skill_levels: only these skill ids, e.g. 3,16")
        p.add_argument("--weapons", default="",
                       help='balance: only the attack button, one run per weapon id, e.g. "1:18,6;2:16"; '
                            '"auto" = the strongest of every class for each --cast character ("auto;1:17" adds more)')
        p.add_argument("--probe-chapter", type=int, default=1, choices=range(1, 12), help="balance: stage to use")
        p.add_argument("--vs-boss", action="store_true", help="balance: also mash on that stage's boss (real hits)")
        p.add_argument("--both-hands", action="store_true", help="lab: only the weapons, X alone against X and Y in turn")
        p.add_argument("--arena", action="store_true", help="lab --live: also log where the boss and its attacks are (big log)")
        p.add_argument("--live", action="store_true", help="lab: the boss moves and fights back")
        p.add_argument("--gear", choices=("save", "start", "mid", "end", "plus", "plus2"), default="save",
                       help="balance: gear stage from balance_model.py, or what the sandbox save wears")
        p.add_argument("--delay-ms", type=int, default=0,
                       help="one-way delay on every relayed packet (forces relay)")
        p.add_argument("--wishlist", default="",
                       help="start every bot with this wishlist and check its drops: 'boss' = every item "
                            "of --chapter's boss chest, or 'T:ID,T:ID' (catalog type:id)")

    p_run = sub.add_parser("run", help="run a scenario", parents=[room_opts])
    p_run.add_argument("scenario", type=scenario_names, help="one, or several in one session: a,b,c")
    p_run.add_argument("--again", action="store_true", help="also run what already passed on this exact build")
    p_run.add_argument("--exe", help="harmonyrecomp.exe with the test driver (default: sandbox)")
    p_run.add_argument("--timeout", type=int, default=0, help="seconds (default: scenario's)")
    p_run.add_argument("--stagger-s", type=float, default=4.0, help="seconds between launches")
    p_run.add_argument("--keep-open", action="store_true", help="leave the bots running")
    p_run.add_argument("--prepare-only", action="store_true",
                       help="build the bot installs and scripts, launch nothing")
    scenario_opts(p_run)
    port_opts(p_run)

    p_menu = sub.add_parser("menu", help="one bot boots to the main menu and idles (calibration)", parents=[room_opts])
    p_menu.add_argument("--keep-save", action="store_true", help="keep the save of this bot's last run")
    p_menu.add_argument("--exe")
    p_menu.add_argument("--idle-s", type=int, default=120)
    p_menu.add_argument("--keep-open", action="store_true")
    p_menu.add_argument("--prepare-only", action="store_true")
    p_menu.add_argument("--bots", type=int, default=1)
    p_menu.add_argument("--follow", action="store_true",
                        help="after booting, run steps appended to bots/<bot>/follow.txt")
    p_menu.add_argument("--stagger-s", type=float, default=4.0)
    p_menu.add_argument("--delay-ms", type=int, default=0)
    port_opts(p_menu)

    p_check = sub.add_parser("check", help="re-check the logs of the last run", parents=[room_opts])
    p_check.add_argument("scenario", type=scenario_names, help="what the last run ran, e.g. a,b,c")
    scenario_opts(p_check)

    sub.add_parser("list", help="list scenarios")
    sub.add_parser("stop", help="stop the bots and server this tool started", parents=[room_opts])
    sub.add_parser("clean", help="delete the bot installs and logs (bots/ or bots-<room>/)",
                   parents=[room_opts])

    p_serve = sub.add_parser("_serve")
    p_serve.add_argument("--port", type=int, default=SERVER_PORT)
    p_serve.add_argument("--delay-ms", type=int, default=0)
    p_serve.add_argument("--log", default=str(BOTS / "server.log"))

    return ap


def main() -> int:
    args = build_parser().parse_args()
    use_room(getattr(args, "room", None))
    use_menus(not getattr(args, "safe_menus", False))
    if args.cmd == "_serve":
        serve(args.port, args.delay_ms, args.log)
        return 0
    if args.cmd == "list":
        for s in SCENARIOS.values():
            print(f"{s.name:12s} {s.bots} bots  {s.about}")
        return 0
    if args.cmd == "stop":
        print(f"stopped {stop_recorded()} process(es)")
        return 0
    if args.cmd == "clean":
        stop_recorded()
        if any(p and under(Path(p), BOTS) for _pid, p in running_game_pids()):
            raise SystemExit(f"[ABORT] bots under {BOTS} are still running; not deleting it")
        if BOTS.exists():
            shutil.rmtree(must_be_bot_path(BOTS))
        print(f"removed {BOTS}")
        return 0
    if args.cmd == "check":
        scens = session_order([SCENARIOS[name] for name in args.scenario.split(",")], args)
        args.bots = args.bots or scens[0].bots
        bots = [Bot(f"bot{i + 1}", i, "host" if i == 0 else "guest", []) for i in range(args.bots)]
        return report(scens, bots, None, args)
    if args.cmd == "menu":
        args.scenario = "menu"
        args.timeout = (args.idle_s + 240) if not args.follow else 6 * 3600
        if args.follow:
            for i in range(args.bots):  # fresh, empty step files
                f = must_be_bot_path(BOTS / f"bot{i + 1}" / "follow.txt")
                f.parent.mkdir(parents=True, exist_ok=True)
                f.write_text("", encoding="utf-8")
    return run(args)


if __name__ == "__main__":
    sys.exit(main())
