# Main menu internals and shared menu/text/input code (HoD, recompiled TU2 2.04 code)

> Researched 2026-12-23 against `main` at `14fa5e9` (v3.2.5). Line numbers are for that commit. Written before anything was built; [report.md](report.md) has the update.

Sources, all read statically (nothing was run or changed):
- **G20** = `HoD/mod_workspace/recomp_build/pkg/src/generated/default/harmonyrecomp_recomp.20.cpp` on the owner's PC. **G0, G12, G16, G18, G33, G34, G35, G37, G39, G40, G49** = the same folder, `harmonyrecomp_recomp.N.cpp`. Line numbers are the `DEFINE_REX_FUNC` line.
- **TXT** = `HoD/vanilla_backup/base_data/text/textres_en.txrc`, decoded in memory with the format in `mod_workspace/tools/txrc_tool.py`.
- **MOD** = `mod_workspace/recomp_build/pkg/src/src/`. **BOT** = `mod_workspace/tools/bot_test.py`.

"Cited Findings" = read directly in code or data. "Inferences" = deduced. **No constant from the data sections (row positions, scales, table contents) could be read**: the only image on the PC is `default.xex`, whose header says encrypted (enc=1) and compressed (comp=2). I did not decrypt it. No `guest_image.bin` or other memory dump was found.

## 1. Main menu: constructor, update, draw, rows, confirm, next screen

### Takeaway
The main menu is "page 39" of a paged book: 9 rows (0..8), wrapped by hardcoded immediates in `sub_8243DEE8`. The selected row goes through a hardcoded branch chain, and the next screen is requested by writing `{page id, direction}` to page +136 and setting page +153.

### Cited Findings
**Functions** ([G20])

| Function | Line | Role | Evidence |
| --- | --- | --- | --- |
| `sub_8243D938` | 5355 | Page constructor (160-byte page, 144-byte menu object at page +156) | `li r4,144; bl 825fc4b0`; stores menu at +156, page at menu +136 |
| `sub_8243DD10` | 5963 | Menu setup: texts, hand cursor, start row | calls `8243ead0`, `823dc9a0`, `8243ee30` |
| `sub_8243EAD0` | 8066 | Creates the 21 text objects | loop `cmplwi cr6,r28,168` (21 x 8 bytes) |
| `sub_8243DB80` | 5707 | Virtual step: skips if menu +133 set, else tail-jumps to the update | `lbz r11,133(r3); bnelr; b 8243dee8` |
| `sub_8243DEE8` | 6245 | Update: input, wrap, confirm, state machine | see below; already hooked in MOD `stage_flow.cpp` ("Page 39: Main Menu Update") |
| `sub_8243DB98` | 5728 | Per-frame tick: page flat? sets +104/+105 | compares book page +44/+52 |
| `sub_8243DC88` -> `sub_8243E8F8` | 5878 / 7770 | Draw step: visibility, logo, hand, highlighted row | loops of 21 and 9 |
| `sub_8243EE30` | 8569 | Cursor moved: places the hand, sets the description text | `cmpwi cr6,r31,9; bge` |
| `sub_8243EFC8` | 8801 | Opens a message box (menu, text id, button type, state to go to) | stores to +108/+112, state 3 |
| `sub_8243DA68` | 5534 | Destructor: frees box, hand, 21 texts, menu object | `li r29,21` loop calling `82370798` |

**Menu object layout (144 bytes)** ([G20], constructor/setup/update/destructor)

| Offset | Meaning |
| --- | --- |
| +0..+80 | 21 text widget pointers |
| +84 | hand cursor holder (-> struct: +0/+4 position, +16 confirm animation on, +17 animation done) |
| +88 / +92 | page drawing id / its texture |
| +96 | selected row 0..8 |
| +100 | state (0 = normal input, 1 trial exit, 2 storage, 3 message box, 4/5/6 waits) |
| +104 / +105 | page shown / page flat and usable |
| +106 | confirmed: waiting for the hand animation, then leave |
| +108 / +112 | message box / state to go to afterwards |
| +116 | 20-byte helper object with a sub-dialog |
| +120, +124, +128 | trial exit helper data |
| +132, +133 | flag from setup / "step off" flag |
| +136 | owning page (the book page) |
| +140 | saved storage device |

**Wrap** ([G20] `sub_8243DEE8`)
- Up: `lwz r11,96(r31); addic. r11,r11,-1; ... bge ...; li r11,8; stw r11,96(r31)`.
- Down: `addi r11,r11,1; stw r11,96(r31); cmpwi cr6,r11,8; ble ...; stw r28,96(r31)` (r28 = 0).
- Confirm guard: `cmplwi cr6,r11,8; bgt` -> resets the row to 0 and plays the "blocked" sound (3). So 9 in the row field is not a crash, but it is not usable either.
- When the row changed, `sub_8243EE30(menu, row)` runs and sound 1 plays.

**Rows and what confirm does** ([G20] `sub_8243DEE8` branch chain at 8243E4A8; description ids in `sub_8243EE30`; strings from [TXT] category 16)

| Row | Description text (id) | Confirm action |
| --- | --- | --- |
| 0 | "Play solo." (422) | page 40, `sub_82223E18(1)` (solo flag) |
| 1 | "Play with other people." (453) | needs sign-in (`sub_824420F0`); page 2, `sub_82223E18(0)` |
| 2 | "View the leaderboards." (438) | needs sign-in; page 48 |
| 3 | "View saved films." (439) | page 45 |
| 4 | "Check achievements." (440) | `sub_826564E8` = `XamShowAchievementsUI` ([G40]) |
| 5 | "Change settings or learn how to play the game." (442) | page 52 |
| 6 | "Select a storage device." (447) | `sub_8259E7B8(...,1,3)`, state 2 |
| 7 | "Download additional content for this game." (441); trial: "Unlock the full game." (571) | `sub_826564F0` = `XamShowMarketplaceUI` ([G40]) |
| 8 | "Exit game." (572) | confirm box 401 "Any unsaved data will be lost. Are you sure?", state 4 |

- BOT's `MENU_HOST` comment independently gives "Main menu: Single Player / Multiplayer / Leaderboards / ..." and one Down + A for Multiplayer.
- B opens box 609 "Return to the title screen?" ([G20], `li r6,5; li r5,2; ori r4,r4,609`; [TXT]).
- Start row depends on the page we came from: page 2 -> row 1, 48 -> 2, 45 -> 3, 52 -> 5, else 0 ([G20] `sub_8243DD10`, reads page +132).

**Next screen** ([G18], [G16], [G20])
- On confirm: menu +106 = 1, `sub_823DCA50` starts the hand animation, `{40, 0}` is stored as one 64-bit value: `li r11,40; stw r28,84(r1); ... std r10,136(r11)` (page +136 = next page id, +140 = direction; 0 forward, 1 back).
- Next frames: when hand struct +17 is set, the menu writes page +153 = 1 ("leaving") and plays sound 6 (page turn).
- Book manager `sub_82417A60` (G18) calls the page's virtual step, and when +153 is set reads +136: value 1 ends the menu scene (`cmpwi cr6,r4,1` -> returns 0), anything else calls the page factory `sub_82417E48(book, page id, direction, first)`.
- Page factory `sub_82417E48` (G18, called from 63011, 64461, 64669): `addi r11,r15,-2; cmplwi cr6,r11,61; bgt 82419488` + jump table, so ids **2..63**. 39 = main menu (`sub_8243D938`), 40 = Single Player preparations (`sub_8243CAD0`), 2 = Multiplayer (`sub_82409320`), 12/13 = co-op lobbies (`sub_824073A0`/`sub_82405928` setup). Out-of-range ids build a default item page (`sub_823ED5A8`), not nothing.
- Page fields: +132 previous page id (as passed to the page constructor `sub_823D9DE8`, G16), +136/+140 next page/direction, +152 active, +153 leaving, +156 page's own object, +8 / +64 left and right book sheets.

### Inferences
- The code reads "previous page id" from +132, while MOD notes use it only indirectly. The restore-row logic makes this reading very likely.
- `sub_8243DEE8` runs on the game thread, like the other page updates the mod already hooks for guest calls (`OnSellMenuTick` comment in `mod_extras.cpp`).

### Gaps
- Exact visible labels of rows 3, 6 and 7 (the label ids are in a data table, see section 4). TXT has "Saved Films" (16/265), "Help & Options" (273), "Unlock Full Game" (274), "Exit Game" (275), "Achievements" (278), "Leaderboards" (279). Probe in section 4.

## 2. Text widget: creation, text ids, raw strings

### Takeaway
There is no generic list class. Each screen has an array of text objects and its own copy of the cursor code. Text objects take a **plain guest C string**, so custom text works directly. Private text ids can also be served through an existing mod hook.

### Cited Findings
- `sub_823DC188(buffer, size, text id)` ([G16]) copies a text. It splits the id into `id >> 22`, `(id >> 16) & 63`, `id & 0xFFFF` and calls `sub_825B3890`. Id -1 or any error gives an empty string.
- `sub_825B3890` ([G34]) bounds-checks file, category, index and output size (`cmplw cr6,r10,r5; ble`), returning 1/2/3 on error. A bad id is safe.
- `sub_82370628(string, font, flag)` ([G12]) creates a 20-byte text widget (`sub_825CAF50`, vtable 0x821F4E5C), adds it to a growing queue and to a draw list (`sub_825C8CC8`), and returns it. The first argument is a string pointer: menu code passes its 256-byte stack buffer `addi r3,r1,96`.
- `sub_82370798(widget)` ([G12]) removes and destroys one.
- Widget virtual methods, by use in `sub_8243EAD0` / `sub_8243EE30` ([G20]): +0 SetPosition(f1 x, f2 y), +8 SetText(string, 1), +12 SetColour(pointer to 4 bytes RGBA).
- Widget +14 = visible. +16 -> holder -> text object -> +4 attributes: +16 colour, +28 alpha, +48/+52 position, +60/+64 scale, +68/+72 spacing, +120 / +124 horizontal / vertical alignment, +84..+96 outline (MOD `card_icons.cpp`, `special_items.cpp`; scale/alignment writes in [G20] `sub_8243EAD0`).
- `sub_82636BA8` = SetText on the inner text object ([G39]; MOD `special_items.cpp`). Text is copied into resizable vectors, not a fixed array ([G39] `sub_82637C68`, `sub_82633C98`).
- Proven pattern for private ids: MOD `sorin_slot.cpp` hooks `sub_825B3890` and writes its own string when the lookup failed, after checking `strlen(text) < room`.
- Description line: widget 0, reset by `sub_8243EE30` through SetText on every cursor move; `sub_823DC8B8` then re-centres it for one or more lines ([G16]).
- Message box ([G20] `sub_8243EFC8`, [G16] `sub_823DCC50`, `sub_823DDC70`): takes a **text id** (box +0) and button type (box +24): 1 = A closes; 2 = A gives 1, B gives 2; 3 = B closes. A custom message therefore needs a private id through the `sub_825B3890` hook.

### Inferences
- `sub_823DC628` / `sub_823DC5C0` adjust letter spacing/position per label and language. A hook-made label should copy the position and spacing of a neighbour instead of calling the first with odd values (it divides by scale).
- All page texts share one draw list, so an extra widget from `sub_82370628` should be drawn on the page like the others if its +14 is driven the same way. Not run.

### Gaps
- Font index and flag used for row labels (table 0x821CA868). Simplest runtime answer: copy the attributes of widget 1.

## 3. Input

### Takeaway
Menus call small helpers with a button number and pad index; hooks can call the same ones. Main menu ignores Left/Right, so a left/right selector on a row conflicts with nothing.

### Cited Findings
- `sub_82445228(button, pad)` = pressed this frame; `sub_824451B0` = held; `sub_824452A0` = auto-repeat pulse ([G20]). All read the block at `[0x8291D964]`: +0 pressed, +4 released, +8 held, +12 repeat, bit mask for a button at `(button + 22) * 4`.
- Block is filled once per frame by `sub_82445050` (`pressed = (old ^ new) & new`) ([G20] line 22869).
- Active pad index = `[sub_82223348() + 4]` ([G20], every call site; [G0]).
- Buttons: 13 = A (confirm), 14 = B (back), 15 = third button used in the trial screen, 1/17 = Up (pad/stick), 2/18 = Down ([G20] `sub_8243DEE8`; MOD `stage_flow.cpp` `kBtnA`).
- `sub_823DC490(dir)` (held) and `sub_823DC528(dir)` (repeat) combine pad and stick for directions 1..4 = buttons 1..4 plus 17..20 ([G16]).
- `sub_82445228` is already hooked in MOD `stage_flow.cpp` (fake A press, Sorin buttons).
- Menu sounds: `sub_823DC270(n)`, n clamped to 0..9 ([G16]); 1 = move, 3 = blocked, 4 = confirm, 6 = page turn, 7 = "return to title?" box ([G20] usage).
- XInput wrapper `sub_82765810` is used lower down in the pad layer (`sub_8260BD10`, [G37]). No menu code calls it.

### Inferences
- Directions 3/4 are Left/Right. Which is which was not settled.

### Gaps
- Probe: log `sub_823DC528(3)` and `(4)` while tapping Left on the main menu.

## 4. Is the row count data or code, and does a tenth row fit?

### Takeaway
Row count is hardcoded in code (immediates in four functions); positions, label ids and row->widget maps are static tables. Whether a tenth row fits visually could not be determined without the data values.

### Cited Findings
- Count in code ([G20]): 8 in `sub_8243DEE8` (three places), 9 in `sub_8243EE30`, 9 in `sub_8243E8F8` (highlight loop), 36 bytes / 9 in `sub_8243EAD0`; 21 widgets in the constructor, `sub_8243EAD0`, `sub_8243E8F8` and `sub_8243DA68`.
- Tables ([G20] `sub_8243EAD0`, `sub_8243EE30`, `sub_8243E8F8`):

| Address | Content |
| --- | --- |
| 0x821CA7CC | 9 ints: row -> normal label widget |
| 0x821CA7F0 | 21 text ids |
| 0x821CA844 | 9 ints: row -> highlighted (red) label widget |
| 0x821CA868 | 21 font numbers |
| 0x821CA8C0 / 0x821CA918 | 21 alignment values / 21 spacing values |
| 0x828FDD58 | 21 x,y float pairs (positions) |
| 0x828FDE00 | 21 scale pairs |

- Each row has two labels in place, normal and red (255,0,0,255); draw shows the red one only for the selected row ([G20] `sub_8243EAD0` colours, `sub_8243E8F8` `cntlzw` test -> widget +14).
- Hand position comes from the same position table via 0x821CA7CC ([G20] `sub_8243EE30`), so moving a table entry moves label and hand together.
- Description text ids are built on the stack as 9 words (r1+96..+131) ([G20] `sub_8243EE30`).
- Multiplayer page (page 2, `sub_82409320`, 68-byte object) is the same design with 3 rows and 11 widgets: update `sub_824095F0`, draw `sub_82409800`, build `sub_82409AB0`, cursor `sub_82409CC0`; row field +56, maps 0x821D1238 / 0x821D1244, positions 0x828FB308 ([G18]). Row 2 (Xbox LIVE Party) calls `sub_827548E0` ([G49]). Rows 0/1 go to page 3 with a co-op flag.
- Compendium list shows the same style with 11 visible rows on one page (MOD `card_icons.cpp`).

### Inferences
- Map contents: normal = row + 1 (widgets 1..9), red = row + 10 (widgets 10..18), 0 = description, 19/20 = other texts. Support: trial mode replaces widgets 8 and 17 with "Unlock Full Game" (row 7) and greys 11, 13, 16, exactly the rows blocked in trial (1, 3, 6).
- Layout is authored in 1920x1080 and multiplied by 2/3 (constant 0x821DB770): the compendium's measured 906.67 / 189.33 are 1360 / 284 x 2/3.
- Position table 0x828FDD58 has no other reference found in the generated code, and lies next to variables the game writes, so it looks like initialised, writable data. A hook could close up the rows before `sub_8243DD10` runs to make room for a tenth.
- 11 compendium rows on one page suggests a page has height for 10 rows at a smaller pitch, but the menu page also carries a logo sprite and description line.

### Gaps
- Real y pitch, page bottom and widgets 19/20. **Probe:** start any existing test build once with `HRMOD_DUMP_IMAGE=<folder>` (writes `guest_image.bin` after 4 s, MOD `mod_extras.cpp`), then `python tools/re/img.py u32 0x828fdd58 42`, `u32 0x828fde00 42` and `u32 0x821ca7cc 104`; plus one main menu screenshot.

## 5. What a hook needs, risks, feasibility

### Takeaway
Feasible with hooks alone, no game data changes. Cheapest and safest: take over a row that is useless on PC (7, marketplace; or 6, storage). A real tenth row is moderate work. The submenu behind it is a bigger job than the row.

### Cited Findings
- Object is allocated at exactly 144 bytes and +84 directly follows the 21 widget pointers: an extra widget pointer must **not** be stored in the menu object ([G20] `sub_8243D938`).
- Draw re-sets +14 on exactly 21 widgets, and the destructor frees exactly 21 ([G20]): the hook must drive and free its own.
- Row 9 passed to `sub_8243EE30` skips the hand move, then reads the word after the 9-entry stack table as a text id ([G20]).
- `sub_8243DEE8` already has a `REX_HOOK_RAW` in `stage_flow.cpp`: extend it rather than defining a second.

### Inferences
**Option A, reuse row 7 (recommended first step)**
1. After `sub_8243EAD0`: SetText on widgets 8 and 17 ("Expansion Modes").
2. After `sub_8243EE30` with row 7: SetText on widget 0 with our description, then `sub_823DC8B8`. Or serve text id 0x1001B9 (16/441) from the `sub_825B3890` hook.
3. Before `sub_8243DEE8`: if state +100 == 0, +106 == 0, row == 7 and A pressed, do our action and skip the original that frame.
No new widget, wrap or layout change. Loses the marketplace link only.

**Option B, tenth row**
1. Before `sub_8243DD10`: optionally tighten the y values in 0x828FDD58 (idempotently: it runs on every return to the menu).
2. After it: create two widgets (normal, red) with `sub_82370628`, copy attributes of widgets 9 / 18, keep pointers on the host side keyed by menu address.
3. Update: keep an "on extra row" flag outside +96. In state 0, catch Down on row 8 and Up on row 0 and enter it; while on it handle Up/Down/Left/Right/A/B ourselves and don't run the original. Never store 9 in +96.
4. Draw (`sub_8243E8F8`): after the original, set +14 of ours from +104, and hide the red label of the game's row while ours is selected.
5. Hand: write x,y to `[[menu+84]+0]` +0/+4, then `sub_823DC940`.
6. Before `sub_8243DA68`: `sub_82370798` on both widgets. Missing this leaves text on later screens and a dangling pointer.

**Opening a mode screen**
- Launch directly: set the chosen mode, then write `{40, 0}` to page +136 with +106 = 1 as row 0 does (also `sub_82223E18(1)`, and clear the game-state field +4024 as row 0 does), or use the mod's existing Boss Rush launch.
- Selector on the row itself: rewrite the label with SetText on Left/Right (e.g. "Mode: < Boss Rush >"). Lowest effort native-looking UI.
- Submenu on the same page: hide the game's labels and show our own set while our own state is active. No new page id needed.
- New page id: requires hooking the 2..63 factory `sub_82417E48` and building a full page object with vtable. Highest risk, not needed.

**Crash risks**
- Storing in or past the 144-byte object; freeing a widget twice; using widgets after the page was destroyed.
- Acting while +100 != 0, +106 != 0 or +105 == 0 (message box open, page turning).
- Guest strings must live in guest memory; save/restore `ctx` round guest calls, as `stage_flow.cpp` does.
- A label row launching co-op modes from Single Player's path would bypass the sign-in check of row 1.

**Feasibility (my judgement):** Option A high; Option B good, pending layout values; same-page submenu good; new native page low value for the risk. All of it is local UI, so not host-synced in itself; the modes it switches on are.

### Gaps
- Nothing was run. Runtime checks before building on this: (1) dump + screenshot above; (2) log menu +96/+100/+104..+106 in the existing `sub_8243DEE8` hook while moving and confirming; (3) SetText on widgets 8/17 and look; (4) create one extra widget and check it appears on the page, turns with it, and is gone after leaving.
- Behaviour of rows 4, 6 and 7 in HarmonyRecomp (do the Xam calls do anything?) was not checked. Probe: select each once.
