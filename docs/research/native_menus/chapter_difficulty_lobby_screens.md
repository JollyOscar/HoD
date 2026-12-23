# Native chapter select, difficulty select and lobby screens (HoD, recompiled TU2 code): can Hard+ / Legend / Boss Rush / Endless live there?

> Researched 2026-12-23 against `main` at `14fa5e9` (v3.2.5). Line numbers are for that commit. Written before anything was built; [report.md](report.md) has the update.

**How to read the sources.** `[RC sub_X]` = function `sub_X` in the recompiled game code, `mod_workspace/recomp_build/pkg/src/generated/default/harmonyrecomp_recomp.*.cpp` (on the PC, gitignored; the function name is the key, use `ppcgrep.py`). `[IMG 0x…]` = constant read from a local guest memory image. `[TXT]` = English text table `text/textres_en.txrc` (pristine copy). `[MOD file]` = mod source in `mod_workspace/recomp_build/pkg/src/src/`. `[BOT]` = `mod_workspace/tools/bot_test.py`. All offsets are decimal unless written 0x. Everything under "Cited Findings" was read in the code; nothing was run. Everything under "Inferences" is judgement.

**Short names.** SAVE = the SaveManager global 0x82933588 (returned by `sub_82223348`). savedata = SAVE+4120. LN = the lobby-net object, pointer at SAVE+19228. StageMgr = pointer at 0x8291D9C8. Pages = the game's numbered menu screens.

## 1. Which functions build, update and draw these screens, what are the page numbers, and how does the lobby move between pages?

### Takeaway
Every menu screen is a numbered page (2..63) made by one factory, `sub_82417E48`. Chapter select, including the Normal/Hard switch, is **page 32**; Create a Team is **page 7**; host and guest lobbies are **12 and 13**; solo preparation is **40**. A page changes screen by writing the next page number and setting a "leave" byte.

### Cited Findings

**Page system**
- Factory `sub_82417E48(menuMgr, pageId, direction)`: `addi r11,r15,-2; cmplwi r11,61`, then a jump table at 0x821DF3B0, so ids 2..63. Callers: `sub_82416FC8`, `sub_82417900`, `sub_82417A60`. [RC sub_82417E48]
- Page object: +128 own id, +132 previous page id, +136 next page id, +140 direction (136 and 140 are written together as one 8-byte store), +152 active, **+153 = 1 "leave page"**, +156 or +160 the screen object. [RC sub_82417E48, sub_82414908, sub_824047A0]
- Example of leaving: `li r11,1 … stb r11,153(r10)`. [RC sub_824047A0]
- Vtable slot 3 of a page is its update. Page vtables: p7 0x821E8594, p12 0x821E85EC, p13 0x821E85D0, p14 0x821E8640, p32 0x821E8798, p39 0x821E9168, p40 0x821E914C, p36 0x821E8EC8. [RC, IMG]
- Page 40's builder puts its cursor back from the previous page id at +132: 17→2, 30→0, 32/33→1, 59→3. [RC sub_8243CAD0]
- Sounds: `sub_823DC270(n)`: 0 back, 1 move, 2 value changed, 3 refused, 4 confirm, 6 page turn. [RC, by use in sub_82414908, sub_82403560, sub_824047A0]

**Page map**

| Page | Functions | Meaning |
| --- | --- | --- |
| 39 | build `sub_8243D938`, update `sub_8243DEE8` | main menu |
| 40 | build `sub_8243CAD0`, update `sub_8243CE40`, text `sub_8243D358` | **single-player preparations** |
| 2 | build `sub_82409320`, update `sub_824095F0` | multiplayer menu |
| 3 | build `sub_8240CC50`, update `sub_8240CFD0` | co-op / survival match menu: rows go to 5, 6, 7 (quick, custom, create); B goes to 2 |
| 4, 5, 8 | shared state machine `sub_8240FDA8` | searching (4, 5 = quick match, 8 = custom match) |
| 6 | build `sub_82404480`, ctor `sub_82404698`, update `sub_824047A0` | Custom Match search options |
| **7** | build `sub_824031D8`, ctor `sub_824033C8`, widgets `sub_82403D68`, update `sub_82403560`, draw `sub_82403AF8`, value text `sub_82404280` | **Create a Team** |
| 9 | `sub_8240D7B8`, `sub_8240D890`, update `sub_8240DBD8` | search results |
| 10 | – | joining |
| 11 | `sub_8240F870`, update `sub_8240FA38` | creating the session |
| 14 | `sub_8240B2A0`, ctor `sub_8240B550`, update `sub_8240B700` | host recruiting (Invite / Finalize / Disband) |
| 15 | `sub_82409DD0`, ctor `sub_8240A058`, update `sub_8240A1F0` | guest recruiting |
| **12** | ctor `sub_82407260`, init `sub_824073A0`, update `sub_824077B8`, stage text `sub_82408DC0` | **host preparation lobby** |
| **13** | ctor `sub_824057E0`, init `sub_82405928`, update `sub_82405AD0`, draw `sub_82406478`, stage text `sub_82406C80` | **guest preparation lobby** |
| **32** | ctor `sub_824142B0`, init `sub_82414380`, update `sub_82414908`, list `sub_82415AF8`, widgets `sub_824153B0`, row fill `sub_82415780`, preview `sub_824159E0`, hand `sub_82415678`, textures `sub_82415568` | **chapter select** |
| 30 | `sub_824115A8`, `sub_82411668`, update `sub_82411980` | character select |
| 17 / 59 / 62 | – | equipment / shop / credits |
| 33 | `sub_824163F8` | stage info (uses LN+204 online, SAVE+4035 solo) |
| 34, 35 | `sub_82422A10` | loading and launch |
| 36 | `sub_82421E78`, `sub_824220C0`, text `sub_82422420` | chapter title card, closes after 2 s |
| 38 | – | results |

**Flow (page numbers)**
- Solo: 39 → 40; 40's rows go to 30, 32, 17, 59, 34 (Start the Game); 32 returns to 40. [RC sub_8243CE40, sub_82414908]
- Host: 39 → 2 → 3 → 7 → 11 → 14 → (Finalize) 12 → submenu 30 / 32 / 17 / 59 and back → 34. [RC sub_82403560, sub_8240FA38, sub_8240B700, sub_824077B8]
- Guest: … → 10 → 15 → 13 (when session property 8 changes) → same four submenu pages → 34 when the session state is 4..6. [RC sub_8240A1F0, sub_82405AD0]
- The bot calibration shows the same order on screen: "Co-op Mode: Quick Match / Custom Match / Create a Team", "Create a Team: Player Max / Private Slots / Country / Difficulty / Chapter / Create Team", then after Finalize "Preparations / Ready / Start the Game / Disband This Team". [BOT, comments above `MENU_HOST`]

**Page 32 object (924 bytes)**
- **+92 selected row, +96 difficulty tab (0 Normal, 1 Hard), +100 row count, +104 first visible row**, +110 leaving, +111 list empty, **+112 Hard unlocked**, +116 scrollbar, +120 onward 32 preview entries of 24 bytes, **+888 + 16×difficulty = two vectors of {u32 chapter, u32 stageIndex}** (begin +892, end +896 in the first), +920 page pointer. Vectors reserve 32 entries. [RC sub_824142B0, sub_82414380, sub_82415AF8]
- Two rows are visible at a time (`min(2,count)` loop, widget table 0x821D079C); the list scrolls. [RC sub_82415780]
- Static text ids at 0x821D06C0: 0x10005D "Select the chapter you want to take on.", 0x100200 "Select a Chapter", 0x100106 "Difficulty", High Score, Best Time, OK, Back. [IMG, TXT]
- Input: A (13) confirm, B (14) back, Up 1/17, Down 2, **LB/RB (ids 7/8) flip the difficulty**, LT/RT (ids 9/10) jump a page of rows. [RC sub_82414908]
- Evidence for the button names: the default id→mask table at 0x82103390 gives id 7 = 0x400, 8 = 0x800, 9 = 0x1000, 10 = 0x2000, 13 = 0x80, 14 = 0x200, 3 = 0x4, 4 = 0x8. The raw-index table at 0x82103468 maps raw index 10→8, 11→9, 7→0xC, 9→0xD. These are the standard XInput bit numbers (8 LB, 9 RB, 12 A, 13 B), and A/B agree with the known ids 13/14. Raw 12 and 13 take the analog trigger path. [IMG; RC sub_825C4588, sub_825C3670]
- By the same table, menu ids 3 and 4 are **Left and Right** (bits 2 and 3). [IMG]
- The flip itself: only `if +112`: `+96 = !(+96)`, `+92 = 0`, `sub_82415780(0)`; then the label comes from a two-entry stack array {0x100068, 0x100067} into widget +12, sound 2. [RC sub_82414908]
- Confirm writes: always SAVE+18196 = chapter. Solo: SAVE+4035 = stage index, SAVE+4036 = (+96 ≠ 0), next page 40. Online: LN+200 = index, LN+208 = hard; host only also SAVE+4036, LN+2353 = 2 or 1, LN+2356 = chapter; then `sub_8247D6C8(1, colour)` broadcast and next page = the old LN+0 (12 or 13). [RC sub_82414908]
- Init selects the row whose chapter equals SAVE+18196, else row 0 (and rewrites SAVE+18196). [RC sub_82414380]

**Page 7 object**
- +128 cursor 0..5 = Player Max, Private Slots, Country, **Difficulty (3)**, **Chapter (4)**, Create Team (5). Values at +136 + 4×row: +136 max−2, +140 private, +144 country, **+148 difficulty 0/1, +152 stage index**. +164 Hard unlocked, +165 number of stages. In survival row 4 is skipped. [RC sub_824033C8, sub_82403560]
- Row option counts at 0x821D1900 = {5,6,2,2,6,1}: row 3 is 2, minus 1 while Hard is locked; row 4 uses +165 instead. [IMG; RC sub_82403560]
- Label table 0x821D1938 = {0x100068, 0x100067}, directly followed by unrelated floats. The difficulty value widget pointer is at object+64, the chapter value widget at +76. [IMG 0x821D1918, 0x821D1938; RC sub_82404280]
- Confirm: LN+2353 = (difficulty == 1) ? 2 : 1, LN+2356 = chapter number from `sub_82592710(index)`, LN+2352 / 212 / 216 / 220 / 2354, next page 11. [RC sub_82403560]

**Page 6 (Custom Match) object**
- +92 cursor 0..3 = Country, Difficulty, Chapter, Search. Values +100, **+104 difficulty 0 Any / 1 Normal / 2 Hard**, **+108 chapter 0 Any, else stage index + 1**. Option counts at 0x821D16FC = {2,3,6,1}; difficulty has one fewer if +120 (Hard unlocked) is 0; chapter count = +121 + 1. Left/Right change values. In survival (LN+4 = 0) the chapter row is skipped. [RC sub_824047A0; IMG]
- Confirm: LN+2353 = 3 (Any), 1 or 2; LN+2356 = 0 or `sub_82592710(value-1)`; LN+2354 country; next page 8. [RC sub_824047A0]

**Page 12 / 13 objects**
- 12: +92 main cursor (0 Preparations, 1 Ready or Start, 3 Disband; 2 is skipped), +96 submenu cursor, +100 focus (0 main, 1 submenu, 2 message box), +112 chapter chosen, +113 host is ready, +114 disbanded, +132 page. [RC sub_82407260, sub_824077B8]
- With +113 set, A on the main row checks that every member is ready and that the mode is co-op or there is more than one player, sends the start packet and goes to page 34. With +112 = 0 it shows 0x100061 "No chapter has been selected." [RC sub_824077B8; TXT]
- 13: +92, +96, +100 as above, +109 ready, +106 leaving, +124 page. [RC sub_824057E0, sub_82405AD0]

**Page 40 object (100 bytes)**
- +80 cursor 0..4 (pages 30, 32, 17, 59, 34), +86 leaving, +88 page, +92/+96 message box. Init clamps SAVE+4035 to the stage count − 1. [RC sub_8243CAD0, sub_8243CE40]

### Inferences
- "Difficulty select" is not a screen of its own. It is a tab in page 32 and a row in pages 7 and 6.
- Page vtable slots after update are the draw/animate calls (sub_82403AF8 and sub_82406478 behave that way), but the exact slot roles were not proven.

### Gaps
- Pages 10, 31, 37 and the label drawing of pages 14/15 (`sub_8240C2B8` reads LN+2353 and LN+2356) were not read in detail.
- Whether a player's remapped buttons also affect menu ids 7/8: the default table is copied per pad and can be replaced. Probe: log page 32 +96 while the test bot presses LB, RB, Left, Right.

## 2. Where are the chapter and difficulty stored, what checks apply, who else reads them, and what breaks if difficulty becomes 2 or 3?

### Takeaway
The live values are SAVE+4035 (stage **index**) and SAVE+4036 (is-hard byte), mirrored in LN+200/208 and LN+2353/2356. Every reader treats difficulty as yes/no, so 2 or 3 gains nothing, gets normalised away, and is read as **Normal** in page 7 and in session search. Keep the game at 1 (Hard) and keep the tier in the mod.

### Cited Findings

**Storage**

| Where | Meaning |
| --- | --- |
| SAVE+4024 | mode: 0 solo, 1 co-op, 2 survival |
| **SAVE+4035** (u8) | stage **index**, 0-based, into StageMgr's list |
| **SAVE+4036** (u8) | is hard |
| SAVE+4038, +4040 | offline solo; survival |
| **SAVE+18196** (= savedata+14076) | last chosen chapter **number**, part of the save; a new save starts at 1 |
| SAVE+19280 | trial flag |
| LN+0 | current lobby page id |
| LN+4 | 1 co-op, 0 survival |
| LN+72 | 32 pointers, one per chapter, to {normal unlocked, hard unlocked} for the whole team |
| **LN+200 / LN+208** | stage index / is hard |
| LN+224, +228, +229 | search pick and quick-search flags |
| LN+284/+288 | member vector, 40-byte entries: +5 wished chapter, +6 wished hard, +16 u64 playable mask |
| **LN+2353** (u8) | difficulty setting: 1 Normal, 2 Hard, 3 Any |
| LN+2354 | country filter |
| **LN+2356** (u8) | chapter number, 0 = any |

  [RC sub_82223348, sub_82401DE8, sub_82414908, sub_82403560, sub_824047A0, sub_82401F10, sub_82224608]
- The comments at the top of `stage_flow.cpp` (lines 46-47) call SAVE+4035 "stage_idx (1..11)". The game uses a 0-based index, and the mod's own code converts correctly with `sub_825926B0`. Only the comment is misleading. [MOD stage_flow.cpp; RC sub_82414908]
- `sub_825926B0(chapterNumber)` returns the index or −1. `sub_82592710(index)` returns the chapter number, 0 if out of range. [RC]

**Stage list (data-driven)**
- StageMgr: +12 current index, +16 chapter, **+204/+208 begin/end of a vector of pointers to stage records**. Record: +0 chapter number, +4 DLC package index (−1 = base game), +12 name, +16 file base name such as "stage00_00", +20 map texture path, +24/+26 map position. [RC sub_82593EB0, sub_82594168]
- `sub_82594168` builds it: 6 base records from an in-exe table at 0x821040F8 (152 bytes each), then `%s:\data\stage\stage%02d_def.dat` from every installed DLC package. [RC sub_82594168, sub_82593EB0]

**Unlock checks**
- `sub_822251E0(savedata, ch, hard, teamTable)` = is cleared. `ch-1 < 32` else 0; `hard` is turned into 0/1; reads the team table or savedata+14012 + 2×(ch−1) + hard. [RC]
- `sub_82225238(savedata, ch, hard, teamTable)` = may play. Ch1 Normal always. Ch1 Hard needs Ch6 Normal cleared. Ch2-6 need the previous chapter on the same difficulty. Ch>6 (DLC): Normal always, Hard needs Ch6 Normal. With a team table it uses the table. ch>32 is refused. [RC]
- `sub_822252D0(savedata)` packs a u64 mask (low half Normal, high half Hard) that is sent to other players. [RC]
- The "Hard unlocked" flag shown by pages 6, 7 and 32 is just "Ch6 Normal cleared" (SAVE+18142). [RC sub_82414380, sub_824033C8]
- The mod already hooks all three functions for its unlock-all option. [MOD mod_tiers.cpp ~2845-2912]

**Who reads the difficulty**
- About 67 functions read or write SAVE+4036. In the scan every reader compares with zero or first normalises to 0/1 (`addic/subfe`, `cntlzw`), and every game writer stores a normalised value. None uses the raw value as an index or multiplier. [RC scan of all users reached through sub_82223348]
- **Files**: `sub_82592B18` loads both `<stage>_set_hard.dat` and `<stage>_set.dat` (survival: `stage/survival_set[_hard].dat`); `sub_82594CA8` picks one by the flag. The mod redirects `stage00_XX_set_hard.dat` to `_hardplus` / `_legend`. [RC; MOD mod_tiers.cpp `MaybeRedirectHardStage`]
- **Enemies**: many boss and enemy functions switch attacks and timers on it (address ranges 0x8226…-0x8239…, 0x824A…, 0x8253…). [RC scan]
- **Save**: clear flag, best score and best time, all in `sub_82479998` with a normalised flag and two slots per chapter. The clear flag is skipped for ch>32: `cmplwi cr6,r10,32 … bge`. A new clear flag is also put in the team table. [RC sub_82479998]
- **Leaderboards**: `sub_824443E0(mode, board, hard, stageIdx & 15)`: solo Normal 3+idx, solo Hard 19+idx, co-op Hard 37+idx, co-op Normal 53+idx. Uploaded in `sub_82420590` / `sub_82420700`. [RC]
- **Replays**: `sub_82477D00` / `sub_82478148` store chapter number and hard flag as bytes, normalised. [RC]
- **Session**: `sub_82442168` publishes property 0x10000005 = difficulty (0/1) and 0x1000000B = chapter number. [RC]
- **Search filter** `sub_82410388`: treats a room as Hard only if the value `== 1`. It hides Hard rooms if the searcher has not cleared Ch6 Normal, and rooms whose chapter the searcher does not own (`sub_825926B0 < 0`) or may not play. [RC]
- **Pages**: page 7 confirm tests `== 1` exactly. Page 12 init (`sub_824073A0`) rewrites LN+2353 to 1 or 2 and LN+208 = (setting == 2) **every time the page is entered**, also on return from chapter select. [RC]
- **Mod readers** use `ReadInGameIsHard() != 0`; the StageFlow packet sends is_hard as 0/1. [MOD mod_tiers.cpp, stage_flow.cpp]

**What 2 or 3 would do, place by place**

| Place | Result of a raw 2 or 3 |
| --- | --- |
| SAVE+4036 in a stage | same as Hard |
| Page 32 +96 | vector at +888+16×2 = +920 overlaps the page pointer: out-of-bounds read, most likely a crash |
| Page 7 +148 | label read past a 2-entry table; confirm treats it as **Normal** |
| LN+2353 | 3 already means "Any" |
| Page 12 re-entry | rewritten to 1 or 2 |
| Session property 0x10000005 | 2/3 is not `== 1`, so searchers see **Normal**; 2 is "any" when searching |
| Packets | one bit only (section 4) |

  [RC functions named above; the overlap and the label overrun follow from the layouts; the crash itself was not run]

### Inferences
- Right design: SAVE+4036 = 1, LN+208 = 1, LN+2353 = 2 for Hard, Hard+ and Legend alike; the tier lives in `mod_tiers` as today.
- Consequence to accept or handle separately: Hard+ and Legend clears share the Hard clear flag, best score, best time and leaderboard, as they do now.
- If anything ever wrote raw 2 through an un-normalised path to the save tables, it would land in the next chapter's Normal slot. The game itself normalises, so this is only a warning for new mod code.

### Gaps
- The scan of SAVE+4036 users covers access through `sub_82223348`. A cached copy of the flag in another object could exist unseen. Probe: put a memory watch on 0x8293454C (SAVE 0x82933588 + 4036) and list reading functions during a Hard stage.

## 3. Can the difficulty row become 4-way, can an extra "chapter" stand for Boss Rush or Endless, and where is confirm intercepted?

### Takeaway
A four-way difficulty is very doable in page 32 and page 7: keep the native value at 0/1, cycle the tier in the mod, and overwrite the label text after the game's update. Extra Boss Rush / Endless rows are also possible in page 32, by adding list entries that point at a **real** stage index, but the row text and the A press must then be handled by the mod.

### Cited Findings
- Page 32 reads input only in `sub_82414908`; the difficulty flip is guarded by +112 and the label is one text widget at +12. [RC]
- Text is set through widget → +16 → first pointer → vtable+8 `(string, 1)`, taking a plain string; id to string is `sub_823DC188(buffer, 256, id)`. [RC sub_82408DC0, sub_8240D3C8]
- Page 32's list is built by looping over every StageMgr record and difficulty 0..1 (`cmplwi r28,2`), adding `{chapter, stageIndex}` when `sub_82225238` allows it. Survival lists chapter 1 only. Both vectors reserve 32 entries. [RC sub_82415AF8, sub_824142B0]
- Row text is `sub_823DC200(buf, 256, chapterNumber)`, a "Chapter N" formatter. The chapter name and preview come from the stage index, which is bounds-checked. [RC sub_82415780, sub_824159E0]
- Row score and time are read at savedata + 4×(3255 + 2×(ch−1) + diff) and savedata + 4×(3319 + 2×(ch−1) + diff). A new save fills all 32 chapters with score −1 and time 600000 (0x927C0), and the row shows dashes for score < 0 and "--:--.--" for time ≥ 600000. [RC sub_82415780, sub_82224608]
- The game starts a stage from the **index** (SAVE+4035) and sends the chapter number of that index to guests. File names come from the record at that index. [RC sub_824077B8, sub_8247CA48, sub_82592B18]
- The mod can already start modes from these pages: `LaunchBossRush(start_ch, is_hard, tier_mode)` calls `SetSelectedTier`, then `stage_flow::RequestAdvanceToChapter(ch, hard)`, which accepts chapters 1..11 only and works from results, host lobby, solo preparation or a stage. [MOD mod_extras.cpp 2891-2899; stage_flow.cpp 924]
- `stage_flow.cpp` already wraps the update functions of pages 12, 13, 38, 39 and 40, and fakes an A press through `sub_82445228`. In the lobby it writes LN+200, LN+2356 and LN+2353 but **not LN+208**. [MOD stage_flow.cpp 1835-1852, 1980]
- `mod_tiers::IsTierSelectable(tier)` and `SetSelectedTier(tier)` exist. [MOD mod_tiers.cpp 1435, 1461]
- Places that print the difficulty from a two-entry {Normal, Hard} table:

| Page | Function | Difficulty widget | Table |
| --- | --- | --- | --- |
| 32 | `sub_82414380` (init), `sub_82414908` (flip) | +12 | stack array |
| 7 | `sub_82404280(row 3)` | +64 | 0x821D1938 |
| 12 | `sub_82408DC0` (set at page init) | +12 | 0x821D13C4 |
| 13 | `sub_82406C80` (every frame) | +16 | 0x821D155C |
| 40 | `sub_8243D358` | +8 | 0x821CAAD4 |
| 36 | `sub_82422420` | +0 | – |

  [RC, IMG]

### Inferences

**Feasibility ratings**

| Integration point | Rating | Why |
| --- | --- | --- |
| Tier name instead of "Hard" on pages 12, 13, 32, 36, 40 | **High** | One post-hook per function above; display only |
| 4-way difficulty on **page 32** | **High** | One update function, one label, native value stays 0/1. Shared by solo and host |
| 4-way difficulty on **page 7** | **High to medium** | Same idea, multiplayer only; +148 must stay 0/1 |
| Boss Rush / Endless rows on **page 32** | **Medium to high** | Native list scrolls and has room; needs own text, preview and confirm |
| Extra button on page 32, 12 or 40 opening a mod picker | **Medium** | Little layout work, but less native |
| New rows in page 12 or 40 menus | **Medium to low** | Fixed cursor numbers, fixed page tables and layout |
| Mode as an extra chapter value on **page 7** | **Medium to low** | Value is a stage index with a count check; past the end becomes chapter 0 = "Any" |
| Tier filter on page 6 (search) | **Low value** | Native property cannot hold it; needs the mod's own session property |
| Fake StageMgr record for a mode | **Not advised** | Touches packets, search, leaderboards (`idx & 15`), DLC count and stage file loading |
| Raw difficulty 2/3 | **Not advised** | See section 2 |

**4-way on page 32, recipe**
1. Hook `sub_82414908` (object in r3). Before the native call, if LB (7) or RB (8) was pressed and +112 is set, compute the next step in Normal → Hard → Hard+ → Legend (skip tiers `IsTierSelectable` refuses).
2. Crossing between Normal and a Hard tier: let the native flip run. Moving between Hard tiers: hide the press from the native code (the `sub_82445228` hook already exists for this kind of thing) and play sound 2.
3. After the native call, set widget +12 to the tier name whenever +96 = 1.
4. On A, store the tier with `SetSelectedTier` before the native confirm runs. On B, restore the old one.
5. Do this for solo and host. For a guest the page is only a wish (section 4), so show plain Normal/Hard or the host's tier.
- Left/Right (3/4) are free on this page and could be added as a second way to change it.

**4-way on page 7, recipe.** Hook `sub_82403560`; when +128 = 3 and Left/Right is pressed, cycle the mod tier and keep +148 at 0 or 1. When the native code does change +148 it also calls `sub_824043D8(-1)` to fix the chapter, so let it run on Normal↔Hard. Overwrite widget +64 after the call.

**Mode rows on page 32, recipe**
1. After `sub_82415AF8`, append entries `{31, realIndex}` and `{32, realIndex}` to both vectors, using the stage index of the mode's first real chapter, and raise +100 (row count). Never use a chapter number above 32: the score read would run into the next table.
2. After `sub_82415780` and `sub_824159E0`, replace the row text ("Chapter 31") and the name with "Boss Rush" / "Endless".
3. Intercept A **before** the native code when the selected entry is a mode. Otherwise 31 or 32 is stored in SAVE+18196 (saved to disk), LN+2356 and session property 0x1000000B, and rooms would vanish from search (`sub_825926B0` = −1). Either swap the entry's chapter to the real one for that frame, or do the writes in the mod.
4. Selecting should only *choose* the mode and return to page 12 or 40, like a chapter. Arm the run when the player really starts: page 12 A with +113 = 1, or page 40 A with cursor 4. Picking a normal chapter must clear the pending mode.
5. The native preview would show the real first chapter's map; fine as a first version.
- No missing stage is loaded with this scheme, because the launch uses the index and that index is real.
- A bad SAVE+18196 is survivable: page 32 init falls back to row 0.

**Where confirm is intercepted**: page 32 `sub_82414908` button 13; page 7 `sub_82403560` button 13 with +128 = 5; page 12 `sub_824077B8` button 13 with +92 = 1 and +113 = 1; page 40 `sub_8243CE40` button 13 with +80 = 4.

**Possible existing weakness to check**: the start packet is built from LN+200 and LN+208, and the Boss Rush lobby override does not write LN+208. Page 12 init recalculates it from LN+2353 only on page entry. Guests are corrected by the mod's own packets, but a native-menu version should write LN+208 as well.

### Gaps
- Does overwritten text stay without flicker, and do "Hard+", "Legend", "Boss Rush" fit the widget? Probe: one test build that sets widget +12 after `sub_82414908`, plus a screenshot.
- Does any page rebuild the page-32 vectors after init (which would drop added rows)? Only init was seen calling `sub_82415AF8`. Probe: log calls of `sub_82415AF8`.
- Do older or edited saves hold something in the chapter 31/32 score and time slots? New saves hold −1 / 600000. Probe: dump savedata + 13020..13531.
- Does the missing LN+208 write matter in practice? Probe: log byte 4 of packet type 4 when a Hard Boss Rush starts from a lobby set to Normal.

## 4. What do guests see in the lobby, and how do chapter and difficulty reach them?

### Takeaway
Guests see difficulty, chapter number and chapter name, redrawn every frame from their own SAVE copy, which host packets keep up to date. The native packets carry only 7 bits of chapter and 1 bit of difficulty, so tiers and modes must keep travelling through the mod's own `'TIER'` property and side channels.

### Cited Findings
- Send function: `sub_82441518(type, buffer, size, target)`, target −1 = everyone. [RC]
- **Lobby state**: message type 5, subtype 0, 14 bytes, includes one byte `chapter | 0x80 if Hard`. Built in `sub_8247D6C8`, received in `sub_8247CB18`. [RC]
  - From the **host**: the receiver sets LN+200 and SAVE+4035, and SAVE+4036 = hard **and** own Ch6 Normal cleared.
  - From a **guest**: stored as that member's wished chapter and difficulty (member +5/+6, `sub_82401F10`) and shown on the team panel (`sub_82400140`).
- **Room info**: type 5, subtype 5, 9 bytes, carries LN+2352 and LN+2353. The receiver sets SAVE+4036 = (LN+2353 > 1) and own Ch6 Normal. [RC sub_8247CB18]
- Other subtypes: 1 = hello with the playable mask, 2/3 = join check and answer, 4 = join request. [RC sub_8247CB18]
- **Stage start**: type 4, 21 bytes: 4-byte seed, **1 byte chapter | 0x80**, 16 random bytes. The receiver (`sub_8247CA48`) sets SAVE+4035 = `sub_825926B0(b & 0x7F)`, SAVE+4036 = bit 7, LN+235 = 1. [RC]
- **Session properties** for search: 0x10000005 difficulty, 0x1000000B chapter, 0x10000006 country, 0x2000000F owned-DLC mask. [RC sub_82442168]
- The mod adds property `'TIER'` (0x54494552) to the session and removes it before the guest's game sees the result. [MOD netplay/sessions.cpp]
- Page 13 redraws the stage text every frame with `sub_82406C80` from SAVE+4035/4036. Page 12 sets it at page init with `sub_82408DC0`. [RC sub_82406478, sub_824073A0]
- **Guests can open page 32 as well**: page 13's Preparations submenu has the same four rows. Their confirm only writes LN+200/208 locally and broadcasts a wish. Related texts: 0x10005C "Display your preferred chapter.", 0x100063 "Select your preferred chapter." [RC sub_82405AD0, sub_82414908; TXT]
- On Finalize the host combines every member's playable mask (`sub_8240CB68`) into LN+72, then lowers the difficulty to Normal if the team lacks Ch6 Normal and steps the chapter down until playable. Page 12 init repeats this. Related text: 0x100051 "Not all players have access to this chapter…". [RC sub_8240B700, sub_824073A0; TXT]
- Bit 7 for Hard means chapter numbers above 127 are impossible on the wire. [RC sub_8247D6C8]

### Inferences
- Guest labels are easy: a post-hook on `sub_82406C80` that prints the host's synced tier is refreshed every frame by itself.
- Host label: after a tier change while standing on page 12, the native code will not redraw. The mod should call `sub_82408DC0(lobbyObject, LN+200)` again or set the widget text each frame.
- A pending Boss Rush or Endless choice is not known to guests natively. If they should see "Boss Rush" in the lobby, the mod must send it (host-synced change, new netplay build tag).
- Making page 32 four-way is display plus the existing tier sync, so it needs no new packet. A guest's tier wish would need one.

### Gaps
- When exactly the host's `'TIER'` value reaches a guest already in the lobby after a change was not measured here. Probe: change the tier on page 12 and log the time the guest's effective tier changes.

## 5. Which screens are shared between single player and multiplayer?

### Takeaway
Chapter select (page 32), character select, equipment, shop, loading, title card and results are the same pages in both. The preparation menus (40 solo, 12 host, 13 guest) are separate code, and Create a Team (7) and Custom Match (6) exist only online. One hook on page 32 therefore serves everyone.

### Cited Findings
- Page 32 is opened from page 40 row 1, page 12 submenu row 1 and page 13 submenu row 1. [RC sub_8243CE40, sub_824077B8, sub_82405AD0]
- Its confirm branches on SAVE+4038 (offline solo): solo writes SAVE+4035/4036 and returns to 40; online writes LN and returns to the old LN+0. [RC sub_82414908]
- Pages 30, 17, 59 and 34 are targets of all three preparation menus. [RC same functions]
- Unlock checks differ by one argument: solo passes no team table, online passes LN+72. [RC sub_82414380, sub_82415AF8, sub_82225238]
- Page 36 (title card) reads SAVE only. [RC sub_82422420]
- Survival shares pages 2, 3, 6, 7, 12, 13 and 32, with LN+4 = 0: no chapter row in 6 and 7, only chapter 1 in 32. [RC sub_824047A0, sub_82403560, sub_82415AF8]

| Page | Solo | Host | Guest |
| --- | --- | --- | --- |
| 32 chapter select | yes, decides | yes, decides | yes, wish only |
| 40 / 12 / 13 preparations | 40 | 12 | 13 |
| 7 Create a Team, 6 Custom Match | no | 7 | 6 (search) |
| 30, 17, 59 | yes | yes | yes |
| 34, 36, 38 | yes | yes | yes |

### Inferences
- Best order of work: (1) tier names on all labels, (2) four-way switch on page 32, (3) mode rows on page 32, (4) page 7 four-way so a room can be created at a tier.
- Mod features on page 32 must check the role: solo and host act; a guest gets display only.
- Survival should keep the native two-way choice and get no mode rows.

### Gaps
- Pages 33 and 35 in online play were not traced end to end.
- None of the hooks proposed here has been built or tested.
