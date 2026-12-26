# Boss Rush and Endless without the lobby: how a stage clear can go straight to the next stage

> Planned 2026-12-25 in a cloud session from the mod's code and `docs/research/native_menus/`. **Built and tested 2026-12-26** on a PC with the game code, for all three kinds of player (solo, host, guest). Setting: F6 > Boss Rush > "Skip the lobby between bosses", off by default.

**Ask (JollyOscar, 2026-12-25):** in Boss Rush and Endless a stage clear should go straight to the next stage, without the lobby, and it has to work in co-op (the host leads, guests follow).

**What stays:** the Results screen after a boss clear. The game saves the boss chest, gold, souls, mastery and clear flags there (page 38's SaveTask, states 2 → 3 → 7), and `stage_flow.cpp` never skips it after a clear. The skip starts where Results would hand over to the preparation screen.

## 1. The path from a boss clear to the next stage with the skip off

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
| `src/stage_flow.cpp` | Results hook `sub_8241E600`, two blocks around the game's update | Before it, in state 7: wait, ack, start the session. After it: the page the game just asked for (40 / 12 / 13) becomes 34 |
| `src/stage_flow.cpp` | `WriteNextStage`, `StartSession`, `SessionInPlay`, `GoToLoadingPage`; `kStartStepBuilt[3]` | The start step. A role set to false there goes through the lobby |
| `src/stage_flow.cpp` | `[test] prep screen 12/13/40 entered`, `[test] lobby skip: <role> fallback / gave up / skipped to chapter N` | For the bot check. `[test] stage start: chapter N hard H seed X` (co-op) is the seed proof |
| `src/lobby_skip_core.h` | `LobbyPageOf`, `ShouldSkip`, `HostMayStart`, `GiveUp` (host 6 s, guest 8 s) | Decisions, offline test `tools/tests/lobby_skip_core_test.cpp` |
| `tools/bot_test.py` | scenario `rush_skip` (`--want-skip solo,host,guest`, `--bots 1` = solo, `--skip-endless`, `--skip-lost-acks`) | Checks the stage, the seed, the enemies and the chest's loot after the skip |

## 4. How it works

1. **Results saves first**, exactly as before (page 38, states 2 → 3 → 7). Nothing is skipped until state 7.
2. **Waiting in state 7** is a frame in which the hook doesn't run the page's own update. In that state the update only picks the next page and asks for it, so nothing else stops.
3. **Solo:** writes the next chapter and difficulty, lets the game ask for page 40 and turns that into 34.
4. **Guest:** once the last session has ended, sends "my Results has saved" (packet type 6) every 0.25 s. When the host's session is in play, writes the chapter and goes to 34.
5. **Host:** waits until the last session has ended and every member of the session has answered, then calls the game's own session start, writes the chapter (LN+208 too) and goes to 34.
6. **The seed is the game's own.** The host arrives in the stage without one (LN+235 = 0), and the stage scene then makes the seed and sends the stage-start packet itself; the guests' scenes wait there for it. The mod makes and sends no seed.
7. **Giving up:** the host after 6 s, a guest after 8 s. The page then goes to the lobby as it does with the skip off, and the lobby pass (section 1, steps 9 to 11) starts the stage. The host's repeated command says that it gave up, so its guests don't wait on.

The host never starts without an answer from every guest that is still in the session. A guest on its own lobby page would have its "seed arrived" flag cleared by that page, and could then wait in the stage for good.

## 5. What the game code does

Addresses only; LN = the lobby object (pointer at SAVE+19228), SAVE = `0x82933588`.

| # | Question | Answer |
| --- | --- | --- |
| 1 | What does page 12's Start do? | `sub_824077B8`: with everybody ready, and more than one player or LN+4 set (a private room may start alone), it starts the online session (`sub_82441970`, does nothing unless this is the host and the session is in its lobby state), makes a seed, sends the 21-byte type 4 packet, stores seed and random bytes in LN (`sub_82401E90`; LN+240, LN+264, LN+235 = 1), clears a flag of every member (`sub_82402560`) and goes to page 34. It isn't one function that can be called from elsewhere. The session start is |
| 2 | Where is the seed? | LN+240, copied when the stage is built. **The stage scene can do it alone:** `sub_82479998` in state 1 makes the seed, sends the packet and sets LN+235 when the host arrives with LN+235 = 0. A guest stays in state 1 until LN+235 = 1. Stage cleanup (`sub_8247C4E0`) clears LN+235 |
| 3 | What is "session state 4..6"? | The state of the game's own session object: 3 lobby, 4 registering, 5 starting, 6 playing, 7 ending. `sub_82441FB0` returns 1 when there is no session or it isn't in play. `sub_82441970` on the host moves everyone to it, and XSessionStart happens there. The constructor of Results (`sub_8241E538`) ends the session |
| 4 | Does a guest need page 13? | No. `sub_82405AD0` only waits for the session, hides its widgets, clears the member flags and goes to 34. But its constructor (`sub_824057E0`) **clears LN+235**. The packet handler `sub_8247CA48` is always registered, so it also works on Results; it ignores a packet when LN+235 is already 1 |
| 5 | What does page 40's Start do? | Only the fade, the sound and page 34. No seed, no writes to SAVE |
| 6 | Can Results be held at state 7? | Yes: don't run its update |
| 7 | Do pages 34 to 36 need the lobby? | No. The per-member "loaded" flags belong to page 37, and setting the seed resets them |
| 8 | Does the packet carry Hard? | Only from LN+208. The skip writes it. The lobby pass doesn't (section 7) |

## 6. Co-op risks

1. **Seed.** Every player must load the stage with the host's seed, or enemies, drops and chests drift apart. Proof: `rush_skip` compares the seed, chapter, difficulty and the full enemy list between the bots.
2. **Guest still saving.** The host waits for every guest's answer, which a guest only sends after its save.
3. **The last session's rest.** "In play" could still be the stage that just ended. Host and guests only believe it after they saw the session not in play.
4. **A guest that leaves or freezes.** It holds the others until the room drops it (3 s in the tests), then the host goes on with the rest. A frozen game that comes back is on its own in a lobby.
5. **Mixed builds.** An older guest ignores flags bit 2 and packet type 6 and goes to its lobby. Not tested. Host-synced: the build tag must change at the release that ships it.
6. **What the lobby did on the side.** Page 12 init recomputes the team table (LN+72) and the difficulty; menu_tiers, sell extras and `menu_modes::OnStart` run from the lobby hooks. During a run the chapter route was already checked at the start, and `menu_modes` forgets its pick when a stage is on. Guests take the host's tier before the stage loads, not in the lobby (`SyncHostTierBeforeStageLoad`).
7. **LN+208.** The lobby pass writes LN+2353 but not LN+208; the skip path writes both (question 8).
8. **Ch6 credits (solo).** Results asks for page 62 after a solo Ch6 clear. The mod turns that into 40 first, and the skip then takes 40. Not run by a bot.
9. **Survival, Quick Farm, F5 restart, return to lobby:** never armed (only a Boss Rush / Endless advance with the setting on).
10. **Players lose the lobby between bosses**, where they could change character or gear, and where new players could join. It is a setting (off by default), so they can turn it off.

## 7. Tests and what is left

Bot runs on 2026-12-26 (local server, sandbox): `rush_skip` solo, 2 and 3 players, and 2 players with 120 ms delay; Endless wave 8 → 9 with the Normal → Hard step (`--skip-endless`), solo and co-op; the boss chest's item still owned after a restart of the game; a guest whose game was closed or frozen on Results; and `--skip-lost-acks`, where everybody has to go back to the lobby and start from there. With the skip off: `endless`, `boss_rush`, `stage_flow`, `menu_modes_coop`. The wait after Results was 0.0 to 0.3 s.

- **Not tested:** real internet play, four or more players, mixed mod versions, a whole Boss Rush over all chapters, the solo Ch6 credits.
- **Old and unchanged:** with the skip off the lobby pass still doesn't write LN+208, so on a Normal → Hard loot step the host's packet says Normal. The guests' own mod writes Hard on page 13, which is why it works.
