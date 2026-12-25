# Boss Rush and Endless without the lobby: how a stage clear can go straight to the next stage

> 2026-12-25, `main` at `5d3c0e4` (v3.2.11). Written in a cloud session **without** the recompiled game code (`generated/default/*.cpp`), the game or the toolchain. Everything here was **read** in the mod's code and in `docs/research/native_menus/`, nothing was run. Game functions are named from those notes and still have to be read on a PC with the game code (`tools/re/ppcgrep.py`). Branch `claude/rush-skip-lobby` has the mod-side groundwork; it was not compiled here.

**Ask (JollyOscar, 2026-12-25):** in Boss Rush and Endless a stage clear should go straight to the next stage, without the lobby, and it has to work in co-op (the host leads, guests follow).

**What stays:** the Results screen after a boss clear. The game saves the boss chest, gold, souls, mastery and clear flags there (page 38's SaveTask, states 2 → 3 → 7), and `stage_flow.cpp` never skips it after a clear. The skip starts where Results would hand over to the preparation screen.

## 1. Today's path from a boss clear to the next stage

All read in the mod's code. Times are the mod's own constants, not measurements.

| Step | Who | Where | What happens |
| --- | --- | --- | --- |
| 1 | everyone | `sub_8247C050` hook (stage_flow.cpp, Hook 3) + `mod_tiers::ShouldHoldBossClear` | Boss chest opened: the stage end is held for the chest-sync window, then the stage ends (reason 1) |
| 2 | everyone | `sub_82479998` hook (Hook 2) | `[stage_flow] Stage ended: boss clear`, `extras::OnStageLifecycleEvent(2)`: next chapter (Boss Rush) or random next wave (Endless) |
| 3 | everyone | `sub_8241E600` hook (Hook 5, page 38) | Results opens, `OnStageLifecycleEvent(4, result 2)` |
| 4 | host / solo | `mod_extras.cpp` `OnStageLifecycleEvent` | `pending_auto_advance`, due 1.4 s later (always for Endless, `auto_advance` for Boss Rush) |
| 5 | host / solo | `mod_extras.cpp` `OnMainLoopTick` | `stage_flow::RequestAdvanceToChapter(ch, hard)`; Endless loot step first (`ApplyRushTier`) |
| 6 | host | `RequestAdvanceToChapter` + `MaybeRebroadcastHostCmd` | `StageFlowPacket` type 3 (kPktQuickFarmReplay) with flags bit 1 (Boss Rush override), UDP 47661, every 250 ms |
| 7 | guest | `OnNetPacket` | Same mode, `override_chapter_in_lobby`, `rush_guest_ch` (mismatch warning later) |
| 8 | everyone | Results hook | Fake A after 0.25 s: SaveTask 2 → 3 → 7, then the game's page change to 40 (solo), 12 (host) or 13 (guest) |
| 9 | host | `sub_824077B8` hook (Hook 6, page 12) | From frame 2: writes SAVE+4035 / +4036 / +18196 and LN+200 / +2356 / +2353 (**not LN+208**). Frame 12: cursor 1 + fake A = Ready. Waits for every guest's ack + 0.3 s (or 8 s), then fake A every 0.65 s until the page leaves for 34. Gives up after 15 s (45 s in test builds) |
| 10 | guest | `sub_82405AD0` hook (Hook 7, page 13) | Same writes from frame 2. Frame 10: auto-Ready (at most 4 presses, 0.5 s apart), ack (type 5) every 0.22 s. The **game's own code** takes page 13 to 34 when the host's session starts (state 4..6, research notes) |
| 11 | solo | `sub_8243CE40` hook (Hook 8, page 40) | Same SAVE writes from frame 2; frame 8: cursor 4 + fake A = Start the Game. Gives up after 6 s |
| 12 | everyone | page 34 → 35 → 36 (title card, 2 s) → stage | `menu_modes::OnStart` runs as 40 / 12 leave (forgets a pending menu pick; no run starts, `by_player` is false) |

So the lobby costs at least 12 frames, the guests' Ready round trip and 0.3 s, plus the page fades, and up to 8 s when a guest's ack is lost.

## 2. What the native lobby does on Start (from the research notes)

- **Host, page 12** (`sub_824077B8`, A with cursor +92 = 1 and +113 = 1): checks every member is Ready and that it is co-op or more than one player, **sends the stage-start packet and starts the online session the guests follow**, goes to page 34. The packet is native type 4, 21 bytes: a 4-byte **seed**, 1 byte `chapter | 0x80 if Hard`, 16 random bytes, built from LN+200 / LN+208 and sent with `sub_82441518(type, buffer, size, target)`. (`chapter_difficulty_lobby_screens.md` §1, §4)
- **Guest, receiving it** (`sub_8247CA48`): SAVE+4035 = `sub_825926B0(b & 0x7F)`, SAVE+4036 = bit 7, LN+235 = 1. Page 13 leaves for 34 when the session state is 4..6. (§4)
- **Solo, page 40** (`sub_8243CE40`, A with cursor +80 = 4): goes to page 34. What it writes on the way (a seed?) is not in the notes.
- **Page init** of 12 (`sub_824073A0`) also combines every member's playable mask into LN+72, lowers the difficulty if the team lacks Ch6 Normal and rewrites LN+2353 / LN+208. A skip never runs it.
- The mod answers the game's XSession calls itself (`netplay/sessions.cpp`): XSessionStart (0x000B0014) sets `kInGame`, XSessionEnd (0x000B0015) sets `kReporting`, both logged as `[netplay] XSessionStart obj …` / `XSessionEnd obj …`. The "state 4..6" that page 13 waits for is **not** this enum (it has 0..4): it is the game's own state, still to be found.

## 3. Code map

| File | Function / place | Role in the skip |
| --- | --- | --- |
| `src/mod_extras.cpp` | `BossRushState` (`skip_lobby`, new), config `rush_skip_lobby` (new), F6 Boss Rush tab checkbox (new, shown only when `stage_flow::LobbySkipBuilt()`), `OnStageLifecycleEvent` (event 4 schedules the advance), `OnMainLoopTick` (calls `RequestAdvanceToChapter(ch, hard, skip)`) | The setting and the advance |
| `src/stage_flow.h/.cpp` | `RequestAdvanceToChapter(int, bool, bool skip_lobby = false)`, `LobbySkipBuilt()` | Arms the skip with the advance (only from Results or a stage) |
| `src/stage_flow.cpp` | `StageFlowPacket.flags` bit 2 = `lobby_skip::kFlagSkipLobby`; `MakeHostPacketLocked`, `OnNetPacket` | Host tells guests (host-synced: new build tag at release) |
| `src/stage_flow.cpp` | `kPktGuestResultsSaved = 6` | Guest → host: its Results has saved (sent at state 7 while a skip is armed); a guest's lobby Ready ack counts too |
| `src/stage_flow.cpp` | Results hook `sub_8241E600`, block "Boss Rush / Endless lobby skip" after the game's update | Sees the pending page change (parent +153 = 1, +136 = 40 / 12 / 13) and calls `StartStage` |
| `src/stage_flow.cpp` | `StartStage(...)` **stub, returns false**; `kStartStepBuilt[3]` all false | The one piece to build on the PC, per role |
| `src/stage_flow.cpp` | `[test] prep screen 12/13/40 entered`, `[test] lobby skip: <role> fallback / gave up / skipped to chapter N` | For the bot check |
| `src/lobby_skip_core.h` | `LobbyPageOf`, `ShouldSkip`, `HostMayStart` (4 s ack wait), `GiveUp` (6 s) | Decisions, offline test `tools/tests/lobby_skip_core_test.cpp` |
| `tools/bot_test.py` | scenario `rush_skip` (`--want-skip solo,host,guest`, `--bots 1` = solo) | Drafted, never run |

With the branch as it is, nothing changes in play: the setting is hidden, and an armed skip only logs `fallback` and goes through the lobby as today.

## 4. Plan (on the PC)

1. **Timeline first, no code.** Run `bot_test.py run endless --room skip` once on the current build. In each bot's log, line up `[stage_flow] Stage ended`, `[test] results`, the `[netplay] XSessionEnd / XSessionStart` lines and `[stage_flow] Stage started`. That shows which session calls the lobby's Start makes.
2. **Read the game code** (`python mod_workspace\tools\re\ppcgrep.py --func sub_X --lines 600`) and answer §5.
3. **Solo first.** Fill in `StartStage` for `Role::kSolo` (what page 40's Start does, after writing the target chapter), set `kStartStepBuilt[0] = true`. Test: `bot_test.py run rush_skip --bots 1 --want-skip solo`.
4. **Host next, guests on the native follow.** Fill in `Role::kHost`: wait for `HostMayStart`, write the chapter bytes including LN+208, call the game's own start (seed packet + session start), then page 34. Guests still take page 13 for a moment and the game's own code there follows the host. Test: `rush_skip --want-skip host`, then `--bots 3`, then `--delay-ms 120`.
5. **Guests last, if page 13 is still seen.** `Role::kGuest`: hold Results until LN+235 = 1 (the host's start packet arrived), do what page 13 does on its way to 34, then 34. Test: `rush_skip --want-skip host,guest`.
6. **Regression:** `endless`, `boss_rush`, `stage_flow`, `menu_modes_coop` (what `test_plan.py` lists, plus `endless`, which is the existing test of auto-advance). Then add `rush_skip` to `test_plan.py`'s `stage_flow.*` rule.
7. **PR:** "host-synced: yes" (packet flag + new packet type: the netplay build tag must change at the next release, which is the owner's job). Changelog line tagged with the next version.

Stop at any step that doesn't pass and keep that role unbuilt: the lobby path still works for it.

## 5. Questions for the game code

| # | Question | Read |
| --- | --- | --- |
| 1 | What exactly does page 12's Start branch do between "all Ready" and "next page 34"? Is there one function (call it "begin stage") that builds the type 4 packet, sends it and starts the session? Is it safe to call outside page 12 (which object does it take: the page, LN, SAVE)? | `sub_824077B8` |
| 2 | Where is the seed made, and is it written anywhere the next stage reads (SAVE, LN, StageMgr)? | `sub_824077B8`, `sub_82441518` callers, `sub_8247CA48` |
| 3 | What is "session state 4..6" that page 13 waits for, and what sets it on host and guest? Does XSessionStart happen there? | `sub_82405AD0`, step 1's timeline |
| 4 | Does the guest need page 13 for anything on its way to 34 (reads LN+235, resets something)? Does `sub_8247CA48` run while the guest is on Results (page 38)? | `sub_82405AD0`, `sub_8247CA48` callers |
| 5 | What does page 40's Start do besides going to 34 (seed, SAVE+4038, music)? | `sub_8243CE40` |
| 6 | Can Results be held at state 7: does clearing parent +153 keep it there, and does setting +153 = 1 later leave cleanly? | `sub_8241E600` |
| 7 | Do pages 34 / 35 need anything the lobby set (LN+72 team table from page 12 init, member Ready flags)? | `sub_82422A10`, `sub_824073A0` |
| 8 | Does the start packet carry Hard when only LN+2353 was written (the lobby pass never writes LN+208)? | type 4 builder; or log byte 4 of the packet in a test build |

## 6. Co-op risks

1. **Seed.** Every player must load the stage with the host's seed, or enemies, drops and chests drift apart. Never make or send a seed of the mod's own: call the game's own start code. Proof: both bots log the same stage and the chest-sync and loot checks of `endless` still pass.
2. **Guest still saving.** The host could start while a guest is still on Results. The branch has the barrier: guests send `kPktGuestResultsSaved`, and `HostMayStart` waits up to 4 s for all of them. Check what a guest on page 38 does with an early start packet (question 4).
3. **Guest follow.** Guests reach 34 today through the game's page 13 code. Keeping that (step 4 of the plan) is the safe first version; a full guest skip depends on question 4.
4. **Disconnect or late guest.** A guest that drops during the skip must not leave the host waiting: the ack wait is capped (4 s) and the skip gives up after 6 s, back to the lobby pass and its 15 s watchdog. A guest whose packet was lost goes through its lobby and still follows the host's session. Test with `--delay-ms 120` and `--bots 3`.
5. **Mixed builds.** An older guest ignores flags bit 2 and packet type 6, waits in its lobby and may or may not follow. Host-synced: the build tag must change at the release that ships it.
6. **What the lobby did on the side.** Page 12 init recomputes the team table (LN+72) and the difficulty; menu_tiers, sell extras and `menu_modes::OnStart` run from the lobby hooks. During a run the chapter route was already checked at the start, and `menu_modes` forgets its pick when a stage is on, so none of them should matter, but question 7 has to confirm it.
7. **LN+208.** The lobby pass writes LN+2353 but not LN+208; the skip path must write both (question 8).
8. **Ch6 credits (solo).** Results goes to page 62 after a solo Ch6 clear; the skip leaves that alone (`ShouldSkip` only takes the role's own preparation page), so the credits redirect to 40 and the lobby pass still runs there.
9. **Survival, Quick Farm, F5 restart, return to lobby:** never armed (only a Boss Rush / Endless advance with the setting on).
10. **Players lose the lobby between bosses**, where they could change character or gear. It is a setting (off by default), so they can turn it off.

## 7. What was not done here

- No build, no game, no bot run: the branch was not compiled. `test_plan.py --run-offline` passed (`lobby_skip_core_test.cpp`), and `tests/test_plan_test.py` passes.
- The `rush_skip` scenario's steps and check were dry-run on fake logs only.
