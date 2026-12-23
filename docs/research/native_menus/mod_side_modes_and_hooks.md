# Mod-side modes, launch code and native-screen hooks (HoD Expansion Mod)

> Researched 2026-12-23 against `main` at `14fa5e9` (v3.2.5). Line numbers are for that commit. Written before anything was built; [report.md](report.md) has the update.

Source state: `origin/main` = HEAD = `14fa5e9` (Miser Ring +1, #109), build tag `2.04-ExMod3.2.5` (harmonyrecomp_app.h:177). Read-only reading; nothing was built or run.
Path shorthand: a bare `file.cpp:N` = `mod_workspace/recomp_build/pkg/src/src/file.cpp`; `tools/...`, `patchers/...` = under `mod_workspace/`.
"Cited Findings" = read directly in the mod's code or its comments. Meanings of guest offsets are the mod authors' (names/comments or how the code uses them); they could not be re-checked because the recompiled game code is not in this clone (`generated/` holds only `rexglue.cmake`). "Inferences" = my reasoning.

## 1. For each mode: settings, who may change them, how it starts, sync, end, solo/online

### Takeaway
All four modes work solo and online, host-only online. Only Boss Rush and Endless have a "start"; both go through one call, `stage_flow::RequestAdvanceToChapter(chapter, is_hard)`, which works only while a prep screen (page 40), host lobby (page 12), Results (page 38) or a running stage is up. It refuses on the main menu. Hard+/Legend and the Randomizer are persisted settings that take effect at stage load / on each drop; they need no launch.

### Cited Findings

**Summary**

| Mode | Settings (persisted in) | Setter | Start | Guest sync | End |
|---|---|---|---|---|---|
| Boss Rush | start_ch, end_ch, tier 0..3, auto_warp, auto_advance, warp_into_arena (`mod_extras.toml`; start/end ch not saved) | none: F6 writes `E().rush` directly | `BeginBossRushLocked` + `LaunchBossRush` | extras type 4 (UDP 47662), stage_flow type 3 (UDP 47661), TIER | last chapter's boss cleared, or Stop |
| Endless | same + `endless` flag | same | same + `RememberPreRunTier` / `SyncEndlessStartTier` | same packets, wave > 0 | failed stage or host End |
| Hard+/Legend | `selected_tier`, unlock flags (`mod_progress.toml`) | `SetSelectedTier` | none: pick Hard and start normally | TIER property + rules packet | n/a |
| Randomizer | mode 0..2, u32 seed (`mod_progress.toml`) | `SetRando` | none | TIER bytes [22..26] | n/a |

**Boss Rush**
- State struct `BossRushState`: `tier_mode` 0 Normal, 1 Hard, 2 Hard+, 3 Legend; `tier_pick` is the saved pick, `tier_mode` the live value (mod_extras.cpp:767-816). Saved keys: rush_auto_warp, rush_auto_advance, rush_warp_into_arena, rush_endless, rush_tier_mode, personal bests (mod_extras.cpp:1803-1840; loaded 1890-1933).
- UI lives in `BossRushTab::Draw` (mod_extras.cpp:6262). Presets 1-11 / 1-6 / 7-11 (6437-6441), Difficulty combo (6444), Start/End Ch sliders (6450-6455), Endless checkbox (6461). The setup controls are disabled when `is_guest = !solo && !hosting && Connected()` (6266, 6432, 6506).
- Start sequence, F6 button: under the `E()` lock `BeginBossRushLocked(E())` (6485); after releasing it `RememberPreRunTier(); LaunchBossRush(ch, tier>0, tier); SyncEndlessStartTier(tier)` (6563-6567).
- `BeginBossRushLocked` marks the run active, zeroes timers/deaths/splits, and broadcasts state (2808-2835). `LaunchBossRush` maps tier 1/2/3 to `SetSelectedTier`, then calls `RequestAdvanceToChapter(start_ch, is_hard)`; if refused it posts "Boss Rush armed! Enter Solo Chapter Select or Host a Co-op Lobby to launch." and returns false (2891-2908).
- The run is already `active` (clock running) when the launch is refused; nothing rolls it back (2808-2819, 2905-2907). Any chapter started later is adopted: the stage-start event sets `current_ch = chapter` and schedules the warp (4483-4491).
- These functions sit in an anonymous namespace (closes at 2940). The only public equivalent is the dev entry `TestStartBossRush(start,end,tier,endless,wave)` (6857-6881; mod_extras.h:123), "same code paths as the F6 buttons" (mod_extras.h:112), and `TestStopBossRush` (6883).
- In a stage: auto-warp 1.5 s after gameplay begins (4488-4491). Boss cleared: next chapter, or finished + personal best when chapter >= end_ch (4495-4560). Results screen: auto-advance after 1.4 s if on (4568-4574), executed in `OnMainLoopTick` via `RequestAdvanceToChapter` (4351-4400).
- A failed stage ends only Endless; the event_type 3 branch requires `rush.endless` (4563-4567).
- Stop: `StopBossRushLocked` (2879-2889), then `stage_flow::CancelPendingTransition()` (6553-6561).

**Endless**
- It is the Boss Rush with `r.endless = true`: random chapter from the route, wave 1, start tier = Difficulty pick, `endless::OnRunStarted()` (2824-2833). Curve in endless_core.h: HP +10%, damage +5%, speed +2% per wave, cap x1.30 (endless_core.h:22-27); loot tier steps `LootTier` (80-89).
- `RememberPreRunTier` stores the host's Expansion tier before the launch overwrites it (2915-2921); restored after the run (2864, 4345-4349, 4383-4385). `SyncEndlessStartTier` corrects the run if the requested tier was locked and clamped (2923-2938).
- Always auto-advances and always warps, regardless of the options (4488, 4571). Ends on a failed stage not ended by the mod (4563-4567) or host End -> `EndEndlessRunLocked` (2839-2875), scoreboard after a 6 s grace (endless.cpp:37, 334-347).
- Scaling is set every main-loop tick from the local or mirrored run (4325-4336), read lock-free by hooks (endless.h SetScaling/EnemyHpMult).

**Hard+ / Legend**
- Not a new difficulty value in the game. The game knows Normal/Hard only (`SaveManager+4036`, 0/1); the mod keeps `HardTier {0 Hard, 1 Hard+, 2 Legend}` (mod_tiers.h:30-34) and redirects the open of `stage00_XX_set_hard.dat` to `_set_hardplus.dat` / `_set_legend.dat` (mod_tiers.cpp:578-678). The game preloads both the Normal and Hard file on every load (mod_tiers.cpp:575-577).
- A tier pick does nothing in a Normal room; the mod posts "only applies on Hard" (mod_tiers.cpp:656-670).
- API: `SetSelectedTier` clamps to unlocked tiers and saves (1461-1470); clamp rules 254-265; `IsTierSelectable` (1435-1443); `LocalTier` (1277); `EffectiveTier` = host's if a guest, else local (1404-1410).
- Unlocks: Hard+ = Ch6 cleared on Hard; Legend = Ch6 or Ch11 cleared on Hard+; Free Play bypasses (254-265, 1435-1443). Clears are recorded when savedata.dat is written with result 2, is_hard, not survival (714-766).
- F6 locks the section for guests (`is_guest = host_override.has_value()`, 2384, 2428); radio buttons call `SetSelectedTier` (2435-2463).

**Loot Randomizer**
- `SetRando(mode, seed)` (mod_tiers.cpp:1751-1760), mode 0 Off / 1 Balanced / 2 Chaos. UI `rando::DrawMenuSection` picks a random seed 1..999999 when first enabled (randomizer.cpp:297-351), drawn inside the guest-disabled block (mod_tiers.cpp:2428, 2480).
- Applied live per drop: chests (mod_tiers.cpp:3395, 3405), enemy items `sub_82242F18` (randomizer.cpp:365), souls `sub_82239560` (380), each reading `EffectiveRando` (262-286). So no launch step exists.

**Sync to guests**
- TIER property id `0x54494552` (netplay/lobby.h:23). `EncodeLocalModSettings` = 29 bytes, wire v12: [0] tier, [1] version, [20] free play, [22] rando mode, [23..26] seed big-endian, [27] dupe window, [28] party scaling (mod_tiers.cpp:1287-1328). Decode rejects tier > 2 (1331) and clamps the rest.
- Stamped live onto each search answer (netplay/lobby.cpp:303-314, 379-380) and stripped before the game sees session properties (netplay/sessions.cpp:278-292).
- Guest applies it on join (sessions.cpp:382-399), again right before the stage file opens via `SyncHostTierBeforeStageLoad` (mod_tiers.cpp:606-620; sessions.cpp:615-635, 600 ms query timeout), and from a "host rules" packet the host sends on change, on a new peer, and every 3 s on the jukebox channel (jukebox.cpp:2907-2909, 3026-3035, 3479-3483). Cleared on leaving (sessions.cpp:420).
- Boss Rush/Endless state: `BossRushStatePacket` type 4 on UDP 47662: active, current/start/end ch, tier_mode, finished, deaths, endless_wave (0 = plain Boss Rush), times, splits, endless_start_tier (mod_extras.cpp:299-316). Sent on every change plus every 0.5 s by the host (4294-4299). Guests drop it unless from their own host (2222-2225, 2328-2330) and keep a mirror (`is_remote_mirror`, 2353-2370).
- Chapter/difficulty move: `StageFlowPacket` on UDP 47661, magic 'HRSF', 24 bytes: type, stage_idx, is_hard, seq_id, flags (bit0 save, bit1 Boss Rush override), session_id (stage_flow.cpp:72-96). Rebroadcast every 250 ms during a transition (657-678). Guests accept only with a session of their own (590). Guest then rewrites its own chapter/difficulty in the lobby (1917-1922, 1967-1984), and mod_tiers forces is_hard again before the file opens (mod_tiers.cpp:622-637).

**Solo/online**
- `RequestAdvanceToChapter` accepts Results, host lobby, solo prep, or stage state 11; in co-op it needs `IsHosting()` unless on solo prep (stage_flow.cpp:924-938). The F6 tooltip states "Solo Chapter Select, Co-op Host Lobby, or mid-stage" (mod_extras.cpp:6494).
- A public room with only 1 member pauses the auto-launch (stage_flow.cpp:1761-1765); private/alone rooms launch after 0.9 s (1800-1802).
- Bot scenarios cover co-op Boss Rush, Endless, end-of-run and guest leaving (tools/bot_test.py:1326, 1363, 1503, 1561).

### Inferences
- Behaviours a native menu would inherit: (a) a plain Boss Rush overwrites and saves the Expansion tier and never restores it, because `RememberPreRunTier` returns when `!r.endless` (2919); (b) a plain Boss Rush with a locked tier shows the requested tier on the HUD while a lower one loads, because only Endless is corrected (2931). Read from code, not observed in play.
- Since "armed" has no cancel, a native entry on the main menu must hold its choice in a separate pending state and call Begin only once a prep/lobby screen is up.
- Randomizer changes mid-stage take effect at once, so a native menu should offer it on prep/lobby only.

### Gaps
- No bot scenario named for a solo Boss Rush start was checked; solo support is from the code path and UI text.

## 2. Screens, guest offsets, functions and native menu order

### Takeaway
The mod recognises screens by hooking each page's Update and treating it as "on screen" if it ticked in the last 450 ms. It starts chapters by writing the game's own chapter/difficulty bytes, moving the page's cursor, and faking one A press inside that page's Update. It already owns the first line of the main menu, solo prep and both lobby updates. Team setup, multiplayer sub-menus, Quick/Custom Match and the solo chapter picker are not hooked or identified.

### Cited Findings

**Pages known**

| Page | Screen | Update function | Evidence |
|---|---|---|---|
| 12 | Co-op host lobby | `sub_824077B8(lobby)` | stage_flow.cpp:1339, 1674 |
| 13 | Co-op guest lobby | `sub_82405AD0(lobby)` | 1340, 1868 |
| 34 | where the host lobby fades to on launch | not hooked | comment 1759 |
| 38 | Results & auto-save | `sub_8241E600(page, dt)` | 1338, 1554 |
| 39 | Main menu | `sub_8243DEE8(page)` | 1342, 2101 |
| 40 | Single Player prep | `sub_8243CE40(prep)` | 1341, 2010 |
| 62 | Credits (after solo Ch6) | not hooked | 1662-1667 |

- Freshness window `kScreenFreshSec = 0.45` (stage_flow.cpp:118). Public queries: `IsInStage`, `IsInLobby`, `IsOnResultsScreen`, `IsOnMainMenu`, `LobbyKind` (1 host, 2 guest, 3 solo prep) (stage_flow.h:45-55; .cpp:975-1019).
- **Entering the main menu resets any pending transition** every frame it updates (stage_flow.cpp:2101-2111).

**Page object offsets**

| Object | Offset | Meaning as used |
|---|---|---|
| Page 38 | +352 u32 | state: 0 waiting for A, 2/3 saving, 7 leaving (1564, 1609-1617, 483) |
| Page 38 | +336 u32 | pointer to the parent page manager (1664) |
| parent | +136 u32 | next page number; mod rewrites 62 -> 40 (1666-1667) |
| parent | +153 u8 | 1 = a page change is pending (1665) |
| Lobby 12/13 | +92 u32 | cursor; 1 = "Ready" (1852, 1994) |
| Lobby 12/13 | +100 u32 | modal state, 0 = no box open (1688, 1879) |
| Lobby 13 | +109 u8 | guest is ready (1880, 2003) |
| Lobby 12 | +110 u8 | leaving (1685, 1758) |
| Lobby 12 | +112 u8 | ready allowed (1686) |
| Lobby 12 | +113 u8 | host is ready (1687, 1861) |
| Solo prep 40 | +80 u32 | cursor; 4 = "Start Game" (2085) |
| Solo prep 40 | +86 u8 | leaving (2021, 2094) |

**SaveManager `0x82933588`**

| Offset | Meaning |
|---|---|
| +4028 u32 | stage result: 0 abort, 1 fail, 2 boss clear (stage_flow.cpp:43-44) |
| +4032 u8 / +4033 u8 / +4034 u8 | roster index / character id / outfit; what the select screen `sub_82411980` stores (mod_extras.cpp:6658-6664, 126-127) |
| +4035 u8 / +4036 u8 | stage index / is_hard (stage_flow.cpp:45-46) |
| +4038 u8 / +4040 u8 | offline solo / survival (47-48) |
| +4120, 0x3B00 bytes | savedata.dat image (mod_tiers.cpp:115, 123) |
| +13452, +4160, +5120, +17120 | gold, equipment, item counts, outfit per character (mod_extras.cpp:123-130) |
| +18196 u8 | chosen chapter number 1..11 (stage_flow.cpp:1841, 2079) |
| +19228 u32 | pointer to the lobby network object (1715) |

- Lobby network object: +4 u8 may launch alone; +200 u32 stage index; +2353 u8 difficulty (1 Normal, 2 Hard); +2356 u8 chapter (1716-1717, 1843-1847).
- StageMgr pointer `0x8291D9C8`: +16 chapter, +76 end reason (0 running, 1 cleared, <0 fail). InputMgr pointer `0x8291D964`: +0 edge-pressed bitmask, +(id+22)*4 mask for button id 13 A, 14 B, 15 X, 16 Y (stage_flow.cpp:49-54).
- CSceneGame: +32 state (11 = gameplay), +140 ending flag, +148 reason (1366, 1483-1484, 1529-1530).
- Other pointers: roster `kRosterPtrAddr`, begin +4 / end +8, fixed-stride records (mod_extras.cpp:6637-6651); player list `0x8291D968`, world `0x8291D9F0` (party_scale.cpp:23-24).

**Functions**
- `sub_82445228(button_id, pad)` = menu edge-press check; hooked, returns 1 for A while a thread-local flag is set (1349-1357). Same hook forwards to Sorin's in-stage buttons (1355), so the game uses it outside menus too.
- `sub_825926B0(chapter)` -> stage index, negative if unavailable (1344, 1833-1839).
- `sub_82479998` CSceneGame::Update; `sub_8247C050` stage-end check; `sub_8247D3A0` guest's native packet 7 (1335-1337).
- `sub_822251E0(save, ch, hard)` IsChapterCleared, described as gating Hard Mode via (6,0); `sub_82225238` IsStagePlayable; `sub_822252D0` = hard/normal chapter masks for lobby metadata. All three are overridden by Free Play (mod_tiers.cpp:2873-2902).
- `sub_825994D0` UpdateBGM = per-frame game-thread heartbeat in menus and stages; drives `extras::OnMainLoopTick` (jukebox.cpp:5614-5616, 5893).
- `sub_82224B48` add/remove save item, `sub_82224DD0` validate loadout, `sub_823C9C98` price: guest functions called safely from page 12/13/40 updates or the main loop (mod_extras.cpp:3865-3881, 4362-4366).

**Launch recipe**
1. `RequestAdvanceToChapter` arms mode kQuickFarmReplay, override flag, relaunch flag; resets lobby/prep counters (stage_flow.cpp:939-968).
2. From a stage: inject reason 0 in `sub_8247C050` (native packet 7 moves guests) (1508-1538). From Results: fake A, native auto-save, never skipped after a clear (1609-1617).
3. Host lobby: each frame from frame 2 write stage index, chapter, is_hard to SaveManager and the lobby object (1750-1754, 1833-1848). From frame 12: cursor = 1 + fake A = Ready (1773-1783, 1851-1857). Wait for every guest's ack + 0.3 s, or 8 s (1784-1811), then fake A again every 0.65 s to launch (1813-1821). Times out after 15 s (1766-1771).
4. Guest lobby: same writes, auto-ready up to 4 presses, ack packet type 5 (1912-1957, 1967-2006).
5. Solo prep: same three SaveManager writes; from frame 8 cursor = 4 + fake A (2049-2097). Times out after 6 s (2061).

**Native menu order** (tools/bot_test.py:699-748, "Calibrated 2026-12-18 with screenshots")
- BOOT: Start on the title until main menu.
- Main menu: Single Player / Multiplayer / Leaderboards / ... (707). A on Single Player leads to the "Make preparations" screen, page 40 (2276-2278).
- Multiplayer: Co-op Mode / Survival Mode / Xbox LIVE Party. Co-op Mode: Quick Match / Custom Match / Create a Team (708-709).
- Create a Team: Player Max / Private Slots / Country / Difficulty / Chapter / Create Team (710).
- Host lobby: Invite to Team / Finalize Team / Disband; after Finalize: Preparations / Ready / Start the Game / Disband This Team (711-712). Guest lobby: Preparations / Ready / Redo Preparations / Leave This Team (713).
- MENU_HOST = Down, A, A, Down x2, A, Down x5, A. MENU_GUEST = Down, A, A, A (Quick Match).
- testbot supplies pad input by hooking the XInput wrappers `sub_82765818` / `sub_82765810` (testbot.cpp:1125-1196). `launch` = `RequestAdvanceToChapter`, `boss_rush` = `TestStartBossRush` (481-512).

### Inferences
- `parent+136/+153` is the best proven lead to native page navigation (it changes where a page goes next), but only shown for redirecting an already pending change from page 38. Whether pages 39/12/40 keep the parent pointer at the same offset is unknown.
- Solo prep's cursor 4 = Start Game means at least 5 rows (0..4). The names of rows 0..3 are not in the repo.
- SaveManager +18196 falls inside the savedata.dat image: 18196 - 4120 = 14076 < 0x3B00 (15104). +4035/+4036 do not. So the chosen chapter is probably saved to disk; the current difficulty flag is not.
- The lobby object's +2353 (1/2) shows the game encodes difficulty with more than one representation; writing 3 or 4 for Hard+/Legend is unproven everywhere.

### Gaps
- Page numbers and functions for Multiplayer, Co-op Mode, Create a Team, Quick/Custom Match, the solo chapter/difficulty picker, title, options: none in the mod.
- Row counts, row text ids and widget pointers of pages 12/13/39/40: not recorded.
- Create a Team is where a native Difficulty row lives, and nothing in the mod touches it.

## 3. What existing hooks prove is possible on native screens

### Takeaway
Proven: replace or supply native text, recolour/outline native text, move native text widgets, call a native UI window with the mod's own text, add icons to a native sheet, add a real entry to a native list (12th character), fake or hide input per screen, and draw ImGui aligned to native widgets. Not proven anywhere: adding a row to a native text menu, adding a new page, or opening a native dialog from the mod.

### Cited Findings

| Technique | Where | Proves |
|---|---|---|
| Text by id: `sub_825B3890(texts, buffer, size, id>>22, category, index)`; the hook writes its own string when the lookup fails | sorin_slot.cpp:177-188; sorin_text.h:29-38 | The mod can serve text ids that exist in no file, with no data patch |
| Text id layout: package << 26, category << 16, index | patchers/sorin_gear.py:87; sorin_text.h:34-38 | How to form ids |
| Copy text `sub_823DC188(buffer, size, id)`; SetText `sub_82636BA8(object, text, encoding)`; draw `sub_82636618`; destroy `sub_826365A0` | special_items.cpp:4-9, 213-288 | Every native text object can be intercepted, renamed or restyled |
| Text attributes at object+4: colour +16, outline dirs/width/colour +84/+88/+96 | special_items.cpp:112-118 | Native highlight styles |
| Text widget: +14 visible, +16 -> text object -> +4 attributes (+28 alpha, +48/+52 position, 1280x720 units) | card_icons.cpp:103-116 | Read and move native labels; `ShiftName` moves compendium names 30 units (118-126) |
| Native list internals: compendium list `sub_823F9790`, 11 row widgets at +8+4i, first row +100, entries +108; detail `sub_823F7C40`; draw steps `sub_823F9C58`, `sub_823F7640` | card_icons.cpp:3-14, 223-277 | The best worked example of decoding one native list screen |
| ImGui drawn on the background list at widget positions, letterbox-corrected, hidden after 150 ms without an update | card_icons.cpp:87-89, 199-218 | Overlay rows that look attached to a native screen |
| Pickup bubble opened with mod text: `sub_825A6AF8`, `sub_825A0128`, `sub_825A1AC8` | cards.cpp:55-60, 324-350 | The mod can call a native UI window. The text buffer is taken from the guest stack |
| Icons drawn into empty cells of `icon00_weapon.dds` as it is read | asset_patch.cpp:25-62, 84-91; NtReadFile hook mod_tiers.cpp:899-940 | New native icons with no shipped art; any .dds/.def the game reads can be edited in memory |
| File redirect for paths that don't exist | asset_patch.cpp:93-98; mod_tiers.cpp:774-776 | New asset names can be served |
| 12th character: record appended to `player_default.def`, menu pictures `chara_SEL11.dds`, `ui_chara11.dds`, `ui_face11.dds`, `g_face11.dds` | sorin_slot.cpp:3-6; patchers/sorin.py:30, 83-107 | An extra native list entry, but only because that list is data-driven and growable |
| Copied method table + host function as guest function (`AllocateThunk`) | sorin_slot.cpp:138-175 | One native object can get mod-written methods; usable to subclass a page object |
| `SetFunction` replaces a guest function at runtime | game_fixes.cpp:69-76; yamato_wave.cpp:114 | Alternative to link-time hooks |
| Fake A inside one page's Update | stage_flow.cpp:98-114, 1349, 1856 | Per-screen, per-frame input injection |
| Hide held pad buttons from the game while a box is open and until release | game_dialog_nav.cpp:42-65; testbot.cpp:1139-1149 | Input capture for a mod panel over a native screen |
| Read Y on native Results from InputMgr | stage_flow.cpp:1636-1650 | A new button action on a native page |
| Page redirect | stage_flow.cpp:1662-1670 | Changing which page opens next |
| TXRC read/write/append, 6 languages in lockstep | tools/txrc_tool.py:1-21, 30-48; patchers/gear.py:12, 516-567 | New native strings by data patch |
| Category 12 "stages_and_menus", 11 "ui_prompts", 16 "system_messages" | tools/txrc_tool.py:30-48 | Where menu strings are |
| Base text cat 16 index 103 = "Hard"; 201 = "You have completed Hard Mode." | patchers/difficulty.py:209-222 | Exact id of the native Hard label |

- `patch_difficulty_ui_text` has no caller in the repo (grep over mod_workspace *.py finds only its definition), so the Hard label is currently not patched. It covers English only (difficulty.py:212-213).
- `notice.cpp` is an ImGui toast, not native: display-only, NoInputs, max 4 messages (notice.cpp:21-22, 40-81). `Post` is mutex-guarded and hands off to the UI thread, so it may be called from any thread (117-132).
- `game_dialog_nav.cpp` handles the SDK's rendering of the game's own message boxes, which are ImGui popups named `###xam_dialog_` (game_dialog_nav.cpp:15-16, 67-127). It opens none.
- Netplay lobby code changes no native screen; it answers the game's XSession calls and hides the TIER property (sessions.cpp:278-292).
- `OnSellMenuTick` is the existing "do mod work on pages 12/13/40 on the game thread" pattern (mod_extras.cpp:4079-4128; called at stage_flow.cpp:1682, 1876, 2018).

### Inferences
- Changing "Hard" to "Hard+"/"Legend" at run time looks cheapest via the `sub_825B3890` hook (package 0, category 16, index 103), returning the effective tier's name. That needs no data-file change and works per language. Unproven: which screens use that id, and whether they re-read it after creation or cache it.
- That hook today only fills in after a failed lookup; overriding a successful one is the same mechanism but untested.
- Lowest-risk route: keep native rows, relabel or add an X/Y action on pages 40 and 12 that opens a mod panel styled like the game, with input held back via the `FilterPadForGameDialog` approach. True extra rows need reverse engineering of each page's row array, bounds checks and A-press switch.

### Gaps
- No evidence of row-count limits, widget creation functions, or a native yes/no dialog function.
- SDK source is not in this clone, so the message-box API and which button ids page updates poll could not be checked.

## 4. Smallest shared API, and risks

### Takeaway
Extract one small `mode_launch` interface from `BossRushTab::Draw` and `TestStartBossRush`, which already duplicate the same start sequence. Tier, Randomizer and the launcher are already public. Main risks: calling it from the wrong screen, lock order, guests, and writing values above 1 for difficulty.

### Cited Findings
- Already public and usable as is: `mod_tiers::SetSelectedTier / LocalTier / EffectiveTier / IsTierSelectable / SetRando / RandoMode / RandoSeed / HostOverrideSettings` (mod_tiers.h:100-170, 232-238); `stage_flow::RequestAdvanceToChapter / CancelPendingTransition / LobbyKind / IsOnMainMenu`; `netplay::sessions::IsHosting / HostedMemberCount / CurrentSessionId`.
- Missing publicly: Boss Rush/Endless setup, start, stop, snapshot (only `Test*` versions, mod_extras.h:111-127).
- Locks: module mutexes are plain `std::mutex` (stage_flow.cpp:190, mod_extras.cpp:820, notice.cpp:34). Tier functions are deliberately called outside the extras lock (mod_extras.cpp:801-804, 2910-2914, 4246). `sessions::Delete` calls `mod_tiers::ClearHostOverride` while holding the sessions mutex (sessions.cpp:405, 420).
- Threads: F6 and hotkeys enter through ImGui/RegisterBind (harmonyrecomp_app.h:225-290); page hooks run in guest code; network handlers run on a thread started at online.cpp:542.
- `SetSelectedTier` / `SetRando` write the settings file on the calling thread while holding the lock (mod_tiers.cpp:1461-1468, 1751-1760).
- Page hooks save and restore `PPCContext` around extra guest calls (stage_flow.cpp:1834-1838).
- Build isolation: searches ignore hosts with a different build string (netplay/lobby.cpp:604, 676). Tag literal at harmonyrecomp_app.h:177. CLAUDE.md rule: the tag must change when host-synced behaviour changes.

### Inferences

**Proposed API** (new header, e.g. `mode_launch.h`; bodies stay in mod_extras.cpp)
```cpp
struct RushSetup { int start_ch, end_ch, tier /*0..3*/; bool endless, auto_warp, auto_advance; };
RushSetup GetRushSetup();              void SetRushSetup(const RushSetup&);   // clamps + saves
enum class CanStart { kOk, kGuest, kWrongScreen, kNeedTwoPlayers, kTierLocked, kBusy };
CanStart CanStartRush(const RushSetup&);   // checks before any state changes
bool StartRush(const RushSetup&);          // Begin + RememberPreRunTier + Launch + SyncEndlessStartTier
std::string StopRush();                    // Stop + CancelPendingTransition + toast text
RushSnapshot GetRushSnapshot();            // for F6, native labels, testbot
bool CanEditHostRules();                   // one shared "am I a guest" test
```
F6, `TestStartBossRush` and a native menu would then all call `StartRush`. Two "is guest" tests exist today: Boss Rush uses `!solo && !hosting && Connected()`, Expansion uses `host_override.has_value()`; unify them.

**Pending start from the main menu.** Keep the choice in its own variable and consume it on the first fresh tick of page 40 or 12. Do not arm stage_flow on page 39: it refuses there, and page 39 clears transitions each frame.

**Risks**
1. *Difficulty value.* Native difficulty must stay 0/1 at SaveManager+4036 and 1/2 at lobby+2353. A tier is `is_hard = 1` plus `SetSelectedTier`. A third value would reach untested game code, and possibly session metadata and leaderboards.
2. *Chapter value.* +18196 appears to be inside the save image, so a fake "chapter 12 = Boss Rush" could be written to disk and break vanilla loads. Always pass a real chapter 1..11 that `sub_825926B0` accepts.
3. *DLC route.* If `sub_825926B0` returns negative (chapter not installed), the launcher skips the write but still presses A, so the previously chosen chapter would start. A native menu should limit routes to installed chapters. Read from stage_flow.cpp:1839-1856 and 2077-2091; not observed.
4. *Locks/threads.* Never hold the extras lock while calling mod_tiers, stage_flow, sessions or notice; never call sessions while holding the mod_tiers lock (reverse order exists in `Delete`). `StartRush` is callable from either thread as today; anything touching guest memory/functions should run inside a page hook or `OnMainLoopTick`.
5. *Guests.* Show rows read-only for guests, using Effective values. Guests without the same build cannot join, so unmodded guests are not a practical case; a guest on the same tag but with different menu code is, only if the tag is not bumped.
6. *Host-sync.* Menu-only changes that reuse the existing packets need no wire change. Any new synced field, or advertising a mode in session properties, needs a TIER/packet version step and a new tag.
7. *One hook per function.* `sub_824077B8`, `sub_82405AD0`, `sub_8243CE40`, `sub_8243DEE8`, `sub_82445228`, `sub_825B3890` are already hooked. New menu code must be called from those hooks, as `OnSellMenuTick` is, not defined as second hooks.
8. *Test bed.* `MENU_HOST`/`MENU_GUEST` count Down presses. Extra native rows on the main menu, Co-op Mode, Create a Team or lobby would break every bot scenario; append rows at the end or update the scripts. The auto-launcher also hard-codes cursor 1 (lobby Ready) and 4 (solo Start Game).

### Gaps
- Whether +18196 really is persisted needs a save diff.
- Which page reads `sub_82225238` / `sub_822251E0`, and where rows are built, needs the generated PPC code (owner's machine; `tools/re/ppcgrep.py`).
- No runtime test was made; nothing here shows how a native row behaves with a guest present.
