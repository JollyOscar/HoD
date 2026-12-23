# Put the new modes in chapter select

> **Status.** Researched 2026-12-23 against `main` at `14fa5e9` (v3.2.5), before anything was built. Test builds made the same day answer step 0:
> "Legend" and "Hard+" fit on chapter select in the game's own font without flicker, and the list (`sub_82415AF8`) is built once each time the screen opens.
> **Built and merged in [PR 119](https://github.com/JollyOscar/HoD/pull/119):** the four-way switch, the right tier names, the Boss Rush and Endless rows, and separate Hard+ and Legend records.
> The code is in `menu_tiers`, `menu_modes` and `tier_records` (`.cpp`, `.h`, `_core.h`); trust it over this plan. Not in that PR: the randomizer button, the Create a Team row and the main menu shortcut.
> One correction: the game sets `SaveManager +4040` only in solo, so it does not detect an online Survival match.
>
> Background notes: [chapter select, difficulty and lobbies](chapter_difficulty_lobby_screens.md), [main menu, text and input](main_menu_internals.md),
> [the mod's modes and hooks](mod_side_modes_and_hooks.md), [other projects and the menu flow](precedents_and_game_menu_flow.md).

**Build it into the game's own chapter select screen, not into a new menu.** That screen already has a Normal/Hard switch and a scrolling list, and solo players and online hosts use the same one. The switch becomes Normal / Hard / Hard+ / Legend, and Boss Rush and Endless become two rows below the last chapter. They take their difficulty from the same switch. The Loot Randomizer needs no start step, so it fits as an extra button on that screen, with seed entry left in F6. All of this can be done with code hooks alone, without changing the game's data files. The key rule is that the game must keep seeing only "Normal" or "Hard" and a real chapter number, while the mod remembers the tier and mode, as it does today. Do it in this order: one probe build, correct difficulty names everywhere, the four-way switch, the mode rows, then the randomizer and Create a Team. A main menu shortcut is optional and comes last. **Nothing was run for this report:** the plan rests on reading code, and whether the new text looks right on the page is the first thing to test.

*How sure each claim is:* **[Read]** = seen in the game's recompiled code or the mod's source. **[Inferred]** = a conclusion from that code. **[Test]** = needs the running game. Mod claims link to the source at commit `14fa5e9`. The recompiled game code is not public, so those claims point to functions in the technical section.

## Chapter select does most of the work

The game builds its menus as numbered pages of one book, and chapter select is a single page shared by solo, host and guest. **[Read]** The other candidate screens are each used by only some players, or have a fixed number of rows.

| Feature | Where it goes | What the player sees | Feasibility |
| --- | --- | --- | --- |
| Hard+ and Legend | Chapter select, on the existing LB/RB difficulty switch | Normal → Hard → Hard+ → Legend, skipping locked tiers | High |
| Correct tier names | Chapter select, solo and online preparation screens, chapter title card, Create a Team | "Legend" where the game now says "Hard" | High |
| Boss Rush, Endless | Chapter select, two rows after the last chapter | Pick it like a chapter, return, then Start the Game | Medium to high |
| Loot Randomizer | Chapter select, X button (solo and host) | Off / Balanced / Chaos, shown in the prompt line | Medium; button and text spot need a test |
| Hard+ and Legend when making a room | Create a Team, existing Difficulty row | Same four values with Left/Right | High to medium |
| Shortcut to the modes | Main menu, by reusing a row (optional) | "Expansion Modes" in place of the download row | High, but only a shortcut |

*The feasibility ratings are judgements from the code, not test results.*

The first gain is honesty. The tier is a saved mod setting that only applies when the room is on Hard, and the mod already warns when a tier is set in a Normal room ([mod_tiers.cpp](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/mod_tiers.cpp#L656-L670)). The game's own screens can only print "Normal" or "Hard", so **a Legend room is labelled "Hard" today**. **[Read]**

The four-way switch also solves Boss Rush's difficulty setting. Boss Rush and Endless already use the same four steps, Normal to Legend, as their difficulty pick ([mod_extras.cpp](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/mod_extras.cpp#L2891-L2908)). One control therefore serves chapters and modes alike.

Three places look tempting and are worse. New rows in the preparation menus mean reworking fixed cursor numbers and layouts. **[Read]** A new page of our own means hooking the game's page builder, the riskiest route for no visible gain. **[Inferred]** A tenth main menu row is possible, but the row count is hardcoded in four functions. **[Read]** It would also break the bot scripts if it pushed existing rows around, because they count Down presses ([bot_test.py](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/tools/bot_test.py#L699-L748)).

Other projects support a native entry point. Ship of Harkinian offers Boss Rush and Randomizer as choices [inside the game's file select](https://github.com/HarbourMasters/Shipwright/blob/426b6115476505916ba7a707e68aee3f6489d20d/soh/src/overlays/gamestates/ovl_file_choose/z_file_choose.c). UnleashedRecomp, also an Xbox 360 recompilation, [adds a row to the native pause menu](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/UnleashedRecomp/patches/CHudPause_patches.cpp) and opens its own lookalike screen behind it. For us, F6 should stay as the detail page: route, auto-warp, seed and sliders.

## How each piece would be built

**Tier names.** After each screen writes its difficulty text, the mod overwrites it with the real tier. Guests are the easy case, because their preparation screen redraws that text every frame **[Read]** and the mod already knows the host's tier ([mod_tiers.cpp](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/mod_tiers.cpp#L1404-L1410)). The host's screen writes it only on entry, so a tier changed there through F6 needs an explicit refresh. If the room is on Normal, the label must say Normal whatever tier is saved.

**The four-way switch.** Going between Normal and Hard, the game's own switch runs as usual, which also changes the chapter list. Between Hard, Hard+ and Legend, the mod hides the button press from the game, changes the name and plays the normal sound. The new tier is saved only when the player confirms with A, so backing out changes nothing. LB/RB comes from the game's default button table **[Read]**; behaviour with remapped controls is unverified. **[Test]**

**Boss Rush and Endless rows.** The list has reserved space for 32 entries per difficulty and shows two at a time with scrolling, so 11 chapters plus two modes fit. **[Read]** Each new row points at a real chapter underneath, and the mod replaces its text. The mod must catch the A press before the game does, or a made-up chapter number would go into the save and the online room listing.

Picking a mode only *chooses* it. The run begins at Start the Game, where the mod takes over and uses the launcher behind the F6 button. Picking a normal chapter, disbanding the team or returning to the main menu must clear the choice. For version one, use the route currently set in F6, and later let Left/Right on the row cycle 1–6, 7–11 and 1–11.

**Loot Randomizer.** The setting is read [each time something drops](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/randomizer.cpp#L262-L286) and is already sent to guests. The native part is therefore just a control and a label. The chapter select update never checks X **[Read]**, though a shared handler could still use it, and the line "Select the chapter you want to take on." could show the current setting. **[Test]** Offer it only before a stage, because a change applies immediately.

**Main menu shortcut, if wanted.** The safest version reuses the "Download additional content" row, whose only job is to open the Xbox marketplace. **[Read]** It would lead to single-player preparation. The storage row is the other candidate, but check first whether either does anything useful in HarmonyRecomp. **[Test]**

## The main risks are fake values and guests

**Never store a third difficulty.** The game treats the setting as yes/no almost everywhere. A raw 2 or 3 would make chapter select read outside its list, probably crashing; Create a Team would treat it as Normal; and the room's search setting already uses 3 for "Any". **[Read; crash inferred]** One consequence stays as it is today: Hard, Hard+ and Legend share one clear flag, best score, best time and leaderboard.

**Never store a fake chapter.** The last chosen chapter is part of the save. **[Read]** An invalid number there falls back to the first row, so it is survivable, but online it would make the room disappear from other players' searches. **[Read]**

Four weaknesses in the present launch code matter more once the modes are easy to reach. All four were read in the source and not reproduced in play.

| Weakness | Effect | Fix with the mode rows |
| --- | --- | --- |
| A start that can't launch from the current screen deliberately stays "armed" (the F6 toast says so), which leaves the run [marked active](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/mod_extras.cpp#L2808-L2835) with its clock already running | The next chapter started is adopted as a Boss Rush | Check first, start second |
| Boss Rush saves its tier over the player's own; [only Endless restores it](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/mod_extras.cpp#L2915-L2921) | The player's normal games change tier afterwards | Restore for both modes |
| If a chapter isn't installed, the launcher [skips setting it but still presses Start](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/stage_flow.cpp#L2069-L2091) | The previously chosen chapter starts instead | Limit routes to installed chapters |
| The online launcher sets the room's difficulty but [not a second copy](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/stage_flow.cpp#L1833-L1848) used for the start message | Guests may first be told the wrong difficulty; the mod's own messages correct it | Write both copies |

**Guests need a read-only version.** A guest can open chapter select too, but their choice is only a wish shown to the team. **[Read]** They should see the host's tier and mode and be unable to change either. Tier and randomizer settings already travel to guests, so steps 1 and 2 need no new network message. A *chosen but not started* Boss Rush does not reach them. Showing "Boss Rush" in the guest's lobby would be a host-synced change and needs a new build tag.

Survival uses the same chapter select, so the extra tiers and modes must be switched off there. Text is the remaining visual risk: the names may not fit, and other languages need their own strings or an English fallback.

## Build it in six steps, each with a check

| Step | Work | Size | Done when | Host-synced |
| --- | --- | --- | --- | --- |
| 0. Probe build | Overwrite one difficulty label; log list rebuilds and button presses; take screenshots | Small | "Legend" stays on screen, fits and doesn't flicker | No |
| 1. Tier names | Six screens, display only | Small | Host and guest both read the right tier, including after a change | No |
| 2. Four-way switch | Chapter select, solo and host | Medium | Each tier loads its own stage file; B cancels; locked tiers are skipped | No new message |
| 3. Mode rows | Shared start function, two rows, start from solo and lobby, the four fixes above | Large | Solo and two-bot runs of both modes start from the native screen, and a normal chapter afterwards is normal | Yes, if guests see the pending mode |
| 4. Randomizer and Create a Team | X button; four-way Difficulty row | Medium | A guest's drops match the host's seed; a new room opens at the chosen tier | No new message |
| 5. Main menu shortcut | Reuse one row | Small to medium | Opens the right screen; no text left behind | No |

*Sizes are relative to each other, not time estimates.*

Steps 1 and 2 are worth releasing alone: they put Hard+ and Legend in the game proper and prove the technique before the harder step 3. If step 0 fails because the text flickers or doesn't fit, use the fallback: a button on the same screen that opens a mod-drawn panel styled like the book. That needs careful input blocking so presses don't reach the game underneath, a problem [MarathonRecomp handles explicitly](https://github.com/sonicnext-dev/MarathonRecomp/blob/92474e65ffa4d7987ba520920af8b224262a1c5f/MarathonRecomp/patches/MainMenuTask_patches.cpp).

The existing bots can check launches and guest sync. They start modes through a test shortcut, not through chapter select, so step 3 needs a new scenario that presses the real buttons. Bots cannot judge how the page looks; that takes screenshots or your own play.

Three choices are yours. I recommend showing mode rows from the start, as F6 has no visible unlock for them; showing the pending mode to guests, despite the new build tag; and skipping the main menu shortcut until the rest has been played.

## Technical section for whoever writes the hooks

Everything in these tables was read in the recompiled TU2 2.04 code unless marked. Offsets are decimal. SAVE is the save manager at `0x82933588`; LN is the lobby object whose pointer is at SAVE+19228.

| Page | Screen | Function to hook | Difficulty text widget |
| --- | --- | --- | --- |
| 32 | Chapter select | update `sub_82414908`, init `sub_82414380`, list `sub_82415AF8`, row text `sub_82415780`, preview `sub_824159E0` | +12 |
| 12 | Host preparation | update `sub_824077B8`*, stage text `sub_82408DC0` (on entry only) | +12 |
| 13 | Guest preparation | update `sub_82405AD0`*, stage text `sub_82406C80` (every frame) | +16 |
| 40 | Solo preparation | update `sub_8243CE40`*, text `sub_8243D358` | +8 |
| 36 | Chapter title card | text `sub_82422420` | +0 |
| 7 | Create a Team | update `sub_82403560`, value text `sub_82404280` | +64 |
| 39 | Main menu | update `sub_8243DEE8`*, texts `sub_8243EAD0`, cursor `sub_8243EE30` | – |

*\* Already hooked in `stage_flow.cpp`. Extend that hook; a function can't have two.*

| Value | Location | Rule |
| --- | --- | --- |
| Is Hard | SAVE+4036, LN+208 | 0 or 1 only; write both online |
| Room difficulty | LN+2353 | 1 Normal, 2 Hard, 3 Any; keep 2 for every tier |
| Stage index | SAVE+4035, LN+200 | 0-based index from `sub_825926B0(chapter)`; negative = not installed. The "1..11" comment in `stage_flow.cpp` is misleading |
| Chapter number | SAVE+18196 (saved), LN+2356 | Real chapters 1–11 only |
| Page 32 state | row +92, Hard tab +96, row count +100, Hard unlocked +112 | Keep +96 at 0/1; +888+16×2 overlaps the page pointer at +920 |
| Page 32 lists | vectors at +888 (Normal) and +904 (Hard) of {chapter, stage index} | 32 entries reserved in each |

**Switch.** Hook `sub_82414908`. Buttons 7/8 are LB/RB, 13 is A and 14 is B; 3/4 are Left/Right and unused here. Let the native flip run on Normal↔Hard. Otherwise mask the press through the existing `sub_82445228` hook, play `sub_823DC270(2)` and set widget +12 after the native call. Hold the tier in a local variable and call `SetSelectedTier` on A. On page 7, cycle when the cursor (+128) is 3 and keep +148 at 0/1.

**Mode rows.** After `sub_82415AF8`, append `{31, index}` and `{32, index}` to both vectors, using the first route chapter's real index, and raise +100. Numbers above 32 would run past the score tables. Replace the text after `sub_82415780` and `sub_824159E0`. On A, swap in the real chapter number before the native confirm, or do its writes in the mod. Start on page 12 at A with +92 = 1 and +113 = 1, and on page 40 at A with +80 = 4: swallow that press and call the shared start. The launcher already handles a host who is Ready, but this hand-over is untested.

**Shared start function.** Boss Rush setup, start and stop are private to `mod_extras.cpp`, apart from test-only versions. Expose `CanStartRush`, `StartRush`, `StopRush` and a snapshot, and have F6, the test driver and the native rows all call them. Don't hold the extras lock while calling the tier, stage-flow, session or notice modules. Save and restore the PPC context around extra guest calls.

**Text.** Labels accept plain guest-memory strings. For screens that ask by text id, the mod already [supplies strings of its own](https://github.com/JollyOscar/HoD/blob/14fa5e919685d54adc8a0051703bb5ca4823cf92/mod_workspace/recomp_build/pkg/src/src/sorin_slot.cpp#L177-L188) when a lookup fails. Avoid replacing the "Hard" text id (`0x100067`) globally: the room search screen should still say Hard.

**Still open.** Check these in step 0:

| Question | How to answer it |
| --- | --- |
| Is page 32's list ever rebuilt after opening, dropping the added rows? Unlikely: the only direct call to `sub_82415AF8` is in the page's init `sub_82414380` | Log calls to `sub_82415AF8` |
| Do old saves hold odd scores in slots 31/32? (New saves hold blanks.) | Dump savedata +13020..13531 |
| Does the missing LN+208 write reach guests? | Log the start packet for a Hard Boss Rush from a Normal lobby |
| How fast does a tier change reach a guest already in the lobby? | Time it with two bots |
| Is there room for a tenth main menu row? | Read the layout tables at `0x828FDD58` and `0x821CA7CC` from a memory dump. The research found conflicting evidence on whether a usable dump already exists; `HRMOD_DUMP_IMAGE` makes one |

## Conclusion

The game already separates choosing a stage from starting it, and that is the split the mod's modes need. Boss Rush and Endless then behave like chapters with a different ending, and Hard+ and Legend like two more notches on a switch players already know.

The larger lesson is about the launch code. F6 users forgive a mode that arms itself oddly or leaves the tier changed; players using the game's own menu will read the same behaviour as a bug. Step 3 should be judged on the four fixes as much as on the two new rows.
