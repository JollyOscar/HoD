# Precedents for native-looking mode entries, and the Harmony of Despair menu flow

> Researched 2026-12-23 against `main` at `14fa5e9` (v3.2.5). Line numbers are for that commit. Written before anything was built; [report.md](report.md) has the update.

Method note. Code claims were read in shallow clones made 2026-12-23 at the pinned commits in the URLs. Web pages were read through a summarising fetch tool, so short quotes from them are second-hand. GitHub issues/PRs marked "title only" were seen in search results and NOT opened. Items marked [local repo] come from the mod's own source and test notes, not a public source.

## 1. What are the screens and options in the game's own flow?

### Takeaway
The menus are pages of an open book: headings top left, a short vertical list with a hand cursor bottom left, a second list on the right page. Public sources barely document the option tree; the best evidence is an upstream screenshot plus the mod's own calibrated bot script. The tree already has a mode level (Multiplayer > Co-op / Survival) and a Difficulty + Chapter pair in room creation.

### Cited Findings
**Title and book look**
- Title screen: key art, logo, "Press the START button". [HarmonyRecomp screenshot 1](https://github.com/Wrexxial/HarmonyRecomp/blob/0a2916d15035fb34e79ae5a16a3efe225c90f742/1-titel.jpg)
- Co-op room screen (viewed directly): prompt "Please make whatever preparations you see fit." on top; six gamer-card slots on the left; open book in the middle. Left page is a breadcrumb "Multiplayer / Co-op Mode / Create a Team", an engraving, then "Preparations / Form a team / Disband This Team". Right page: "Xbox LIVE Party / Invite a Friend" and "(A) OK". The selected line is red with a pointing-hand cursor; other lines are black serif text, slightly tilted to follow the page. [HarmonyRecomp screenshot 2](https://github.com/Wrexxial/HarmonyRecomp/blob/0a2916d15035fb34e79ae5a16a3efe225c90f742/2-lobby.jpg)
- The book is the fiction too: the castle comes to life in a cursed book, the Grimoire. [Castlevania Wiki](https://castlevania.fandom.com/wiki/Castlevania:_Harmony_of_Despair)

**Option tree** [local repo: comments above MENU_HOST in `mod_workspace/tools/bot_test.py`, "calibrated 2026-12-18 with screenshots"]
- Main menu: Single Player / Multiplayer / Leaderboards / ... (the comment does not list the rest)
- Multiplayer: Co-op Mode / Survival Mode / Xbox LIVE Party
- Co-op Mode: Quick Match / Custom Match / Create a Team
- Create a Team: Player Max / Private Slots / Country / Difficulty / Chapter / Create Team
- Host room: Invite to Team / Finalize Team / Disband, then Preparations / Ready / Start the Game / Disband This Team. Guest room: Preparations / Ready / Redo Preparations / Leave This Team
- Wording conflict: the screenshot says "Form a team" where the bot comment says "Finalize Team". Use the game's text file for exact strings.
- Page numbers the mod already hooks [local repo: `stage_flow.cpp`, function names for TU2 2.04]: 39 main menu `sub_8243DEE8`; 40 solo chapter prep `sub_8243CE40`; 12 co-op host lobby `sub_824077B8`; 13 guest lobby `sub_82405AD0`; 38 results `sub_8241E600`; menu button test `sub_82445228(button, pad)`. Save manager fields: chapter index +4035, is_hard +4036, solo +4038, is_survival +4040 (each a u8).

**Preparations / Main Menu / shop**
- Between chapters, "Simply choose Preparations and then Main Menu" to reach the equipment menus. [CheatCodes guide](https://www.cheatcodes.com/guide/achievement-guide-castlevania-harmony-of-despair-xbox-360-97176/)
- Reviewers found this confusing: equipping needs "Main Menu", which does not back out of the lobby as players expect; menus called "ridiculously unintuitive". [Destructoid](https://vip-develop.destructoid.com/?p=87901). "Grossly archaic menus". [Game Rant](https://gamerant.com/castlevania-harmony-despair-ps3-reviews-vivas-107286/). "Menus are confusing - often unhelpful". [GamesRadar](https://gamesradar.com/castlevania-harmony-of-despair-review)
- Items are bought and sold in the main menu. [WorthPlaying](https://worthplaying.com/article/2010/8/5/reviews/76005-xbla-review-castlevania-harmony-of-despair/)

**Chapters and Hard**
- Only Chapter 1 is open at first; clearing it in single- or multiplayer opens the next. A party can only pick the highest chapter every member has unlocked. Clearing Chapter 6 on Normal unlocks Chapter 1 on Hard, then Hard unlocks one by one. [CheatCodes guide](https://www.cheatcodes.com/guide/achievement-guide-castlevania-harmony-of-despair-xbox-360-97176/)

**Survival**
- A multiplayer deathmatch arena. [GameSpot](https://gamespot.com/reviews/castlevania-harmony-of-despair-review/1900-6272152/). "Last-man-standing challenge". [WorthPlaying](https://worthplaying.com/article/2010/8/5/reviews/76005-xbla-review-castlevania-harmony-of-despair/)
- It has a Hard version and a 3-minute timer. [TV Tropes](https://tvtropes.org/pmwiki/pmwiki.php/VideoGame/CastlevaniaHarmonyOfDespair) (weak source). Its data is `survival_set.dat` / `_hard.dat` [local repo: `MODDING_CONTEXT.md`].

**DLC and PS3**
- Chapters 7-11 were paid DLC, Oct 2010 to Feb 2011; the PS3 release (Sept 2011) includes Chapter 7, Julius and Yoko, and adds local play for up to four. [Wikipedia](https://en.wikipedia.org/wiki/Castlevania:_Harmony_of_Despair), [Giant Bomb](https://giantbomb.com/wiki/Games/Castlevania_Harmony_of_Despair). Exact Chapter 7 date conflicts: 29 Sept (Giant Bomb) vs early October (Wikipedia).
- PS3 local co-op has everyone on one zoomed screen, no split-screen. [GamingBolt](https://gamingbolt.com/castlevania-harmony-of-despair-ps3-review/amp). Offline co-op uses player 1's account for items and experience. [TV Tropes](https://tvtropes.org/pmwiki/pmwiki.php/VideoGame/CastlevaniaHarmonyOfDespair)

### Inferences
- DLC arrived as more chapters, not as new top-level modes. So the chapter list probably already copes with a variable number of entries, which would make it a candidate for extra rows. This must be confirmed in the code.
- Natural homes: Hard+/Legend as extra Difficulty values; Boss Rush/Endless as entries beside Co-op / Survival, or in single-player as chapter-like rows; randomizer as one more row in Create a Team / prep.
- Survival is the nearest precedent inside the game: a mode flag plus its own stage file, with its own menu entry.

### Gaps
- No public source found for: the full main menu list, the single-player chapter/difficulty screen, Survival's sub-menu, how locked or unowned DLC chapters look, whether DLC chapters appear before purchase, or the PS3 local-play entry point. StrategyWiki failed to load; GameFAQs was not reached. Screenshots of the owner's running game will answer all but the PS3 one.

## 2. What do ReXGlue / HarmonyRecomp docs say about hooks?

### Takeaway
ReXGlue documents three kinds of hook (function hook, detour, mid function hook), host-to-guest calls and guest stack storage. That is the same toolset UnleashedRecomp used to add native rows. Caveat: the docs are for current upstream; HarmonyRecomp pins an older fork.

### Cited Findings
All from [ReXGlue hooks.md](https://github.com/rexglue/rexglue-sdk/blob/0a5135fadf3befbf7782a7417cef68c730c5b443/docs/site/pages/codegen/hooks.md) unless noted.
- Each generated function has a body `__imp__name` and a weak symbol `name`. Defining `name` replaces it for direct and indirect calls; the original stays callable as `__imp__name`.
- `REX_HOOK` translates arguments; `REX_HOOK_RAW` gives `ctx` and `base`; `REX_DETOUR` wraps and must call `original` on every path; `REX_STUB*` stubs; `REX_IMPORT` lets host code call a guest function.
- Pointer arguments need guest memory: `rex::ppc::StackFrame` pushes values and strings on the guest stack, big endian.
- Hooks built into a static library are silently never called; use an OBJECT library.
- Do not detour a function that can switch fibers.
- Mid function hooks run before or after one instruction, and can continue, branch or return. Declared in C++ (`REX_MIDASM_AT`) or in the manifest as `[[midasm_hook]]` with `address`, `name`, `registers`, `return_on_true`, `jump_address_on_true`, `after_instruction` and so on. [manifest.md](https://github.com/rexglue/rexglue-sdk/blob/0a5135fadf3befbf7782a7417cef68c730c5b443/docs/site/pages/reference/manifest.md). A source hook and a manifest hook at one address is an error.
- UI: `DialogBase::WantsExclusiveInput` returning true blocks game input. [ui.md](https://github.com/rexglue/rexglue-sdk/blob/0a5135fadf3befbf7782a7417cef68c730c5b443/docs/site/pages/devices/ui.md)
- HarmonyRecomp already uses manifest mid-asm hooks (back buffer size, UI projection, frame step). [harmonyrecomp_config_tu2.toml](https://github.com/Wrexxial/HarmonyRecomp/blob/0a2916d15035fb34e79ae5a16a3efe225c90f742/harmonyrecomp_config_tu2.toml). Its README has no modding or hook guide.
- XenonRecomp (UnleashedRecomp's tool) has the same weak-symbol and mid-asm design. [XenonRecomp README](https://github.com/hedge-dev/XenonRecomp/blob/ddd128bcca99fe8bfbb99bea583c972351fa6ace/README.md)

### Inferences
- HarmonyRecomp pins `birabittoh/rexglue-sdk` at `1bd0a6a` [local repo: `sdk-pin.txt`]. `REX_HOOK_RAW` and TOML `[[midasm_hook]]` are in use there; do not assume `REX_DETOUR`, `REX_MIDASM_AT`, `StackFrame` or `WantsExclusiveInput` exist in that pin. Check the headers first.
- Function hooks need only an incremental build; a new TOML mid-asm hook needs codegen to run again (HarmonyRecomp's README says codegen reruns when a `harmonyrecomp_*.toml` changes).

### Gaps
- No ReXGlue doc covers adding entries to a guest menu.

## 3. How did comparable projects add native-looking entries?

### Takeaway
The recurring pattern is a hybrid: put the entry into the game's own menu so it is found naturally, then open a mod-drawn screen in the game's style for anything complex. Projects with source-level access (decomp or patches) go fully native. Pure overlay is used for global settings.

### Cited Findings
| Project | Entry point | Screen behind it |
|---|---|---|
| UnleashedRecomp | Native row in pause menu; reused/added rows on title | ImGui lookalike |
| MarathonRecomp | Native "Options" row, action intercepted | ImGui lookalike + the game's own transition animations |
| Zelda64Recomp | Native extra button in file select (Rewind) | Separate RmlUi launcher/config |
| Ship of Harkinian | Native file-select "quest" choice | Native file-select option list; ImGui menu for settings |
| HarmonyRecomp upstream | F6 key | Plain ImGui tabs |

**UnleashedRecomp (Xbox 360, closest match)**
- Pause menu: a mid-asm hook in each of five pause-menu variants calls the game's own "add item" function with names "TopMenu" / "option". More hooks raise the item count by one, fix wrap-around, and handle Accept by cursor index. [CHudPause_patches.cpp](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/UnleashedRecomp/patches/CHudPause_patches.cpp), addresses in [SWA.toml](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/UnleashedRecompLib/config/SWA.toml)
- Title: the update function is hooked. Cursor index 2 opens the custom Options, index 3 the DLC install prompt; while either is open the original update is not called. Mid-asm hooks force the "Install" row on and the storage-device row off. [CTitleStateMenu_patches.cpp](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/UnleashedRecomp/patches/CTitleStateMenu_patches.cpp)
- The custom menus are Dear ImGui, aiming for "an unprecedented level of fidelity to the game's design language", with full controller navigation, localised in the game's six languages. A named contributor supervised "game accurate design philosophy". [README](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/README.md)

**MarathonRecomp (another Xbox 360 recomp, Sonic '06)**
- Hooks `MainMenuTask::Update`; on index 3 it swallows the press, keeps the native state on MainMenu, opens an ImGui options menu, and sends the game's own HUD messages to play the cursor-out and page transitions. It hides the original title text and moves the original button guide off screen. [MainMenuTask_patches.cpp](https://github.com/sonicnext-dev/MarathonRecomp/blob/92474e65ffa4d7987ba520920af8b224262a1c5f/MarathonRecomp/patches/MainMenuTask_patches.cpp)

**Zelda64Recomp**
- Not only an overlay: it patches the native file select to add a third "Rewind" button (new vertices, own texture, cursor wrap for three items, press handling) and turns the Options button into Quit. [patches/options.c](https://github.com/Zelda64Recomp/Zelda64Recomp/blob/b65c482ed672258eb684ab94a4e8c8aa662615ee/patches/options.c)
- Launcher and settings use RmlUi, usable by mouse, controller or keyboard. [README](https://github.com/Zelda64Recomp/Zelda64Recomp/blob/b65c482ed672258eb684ab94a4e8c8aa662615ee/README.md)

**Ship of Harkinian (best precedent for *modes*)**
- An empty save slot opens a "quest" page inside the file select: Original, Master Quest, Randomizer, Boss Rush, Speedrun. Stick left/right switches; each has its own logo texture. Speedrun has no texture, so its name is drawn as text instead. Boss Rush and Randomizer then go to an options page in the same window. [z_file_choose.c](https://github.com/HarbourMasters/Shipwright/blob/426b6115476505916ba7a707e68aee3f6489d20d/soh/src/overlays/gamestates/ovl_file_choose/z_file_choose.c)
- The Boss Rush page is a list of 12 options (bosses, hearts, ammo, heal, timer...), up to 6 visible with scroll arrows; left/right cycles values, A/Start begins, B goes back, using the game's own sounds and text drawing. [BossRush.cpp](https://github.com/HarbourMasters/Shipwright/blob/426b6115476505916ba7a707e68aee3f6489d20d/soh/soh/Enhancements/boss-rush/BossRush.cpp)
- Later requests asked to hide these choices for a vanilla experience ([#6052](https://github.com/HarbourMasters/Shipwright/issues/6052), title only); the current code skips hidden quests (`NextVisibleQuest`).

**Romhacks**
- One Castlevania GBA boss-rush hack adds no menu entry; its readme bundles a save file that starts as the needed character. [readme mirror](https://otakon273.duckdns.org/Consoles/RomHacking.net/rhdn_20240801/hacks/gba/patches/8010readme.txt)

### Inferences (trade-offs)
- **Native row, native screen**: best look, and scaling, sound and navigation come free. Highest reverse-engineering cost; every list has its own count, wrap and index checks (Unleashed needed separate hooks for five pause variants).
- **Native row, lookalike screen**: moderate cost, most flexible, proven twice on Xbox 360 recomps. Needs input gating, own art/fonts, own localisation and scaling.
- **Repurpose an existing row or value** (Marathon Options, Zelda Quit): cheapest native result, no list growth.
- **Overlay only**: cheapest, least discoverable. This is the present F6 state.
- Why: the sources do not state a reason for choosing ImGui over native widgets. The likely one is that rich pages are far easier in host code than through guest UI objects.
- For HoD, the hybrid fits: native rows for the modes (or extra Difficulty values), then a book-styled page. Keep F6 for sliders and detail.

### Gaps
- Other ReXGlue game ports were not surveyed. The romhack search was shallow and found no hack that adds a boss-rush entry to a title menu.

## 4. What pitfalls are documented?

### Takeaway
Input leaking is the most consistently handled problem, and at both open and close. The other real traps are per-screen item counts, text encodings and languages, aspect-ratio scaling, and players running different builds.

### Cited Findings
**Input leak**
- ReXGlue: during a UI block the game reads a neutral pad; buttons held when the block ends stay masked until released, "so the press that closed the dialog does not reach the game". [input.md](https://github.com/rexglue/rexglue-sdk/blob/0a5135fadf3befbf7782a7417cef68c730c5b443/docs/site/pages/devices/input.md)
- Marathon zeroes the pressed buttons while its menu is open and keeps doing so until the cursor animation ends: "Prevent inputs leaking from the options menu to the main menu." [MainMenuTask_patches.cpp](https://github.com/sonicnext-dev/MarathonRecomp/blob/92474e65ffa4d7987ba520920af8b224262a1c5f/MarathonRecomp/patches/MainMenuTask_patches.cpp)
- Unleashed skips the original update instead, with a commented HACK timer so a transition can finish first. [CHudPause_patches.cpp](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/UnleashedRecomp/patches/CHudPause_patches.cpp)
- Zelda64Recomp disables game input while any UI context captures input. [input.cpp](https://github.com/Zelda64Recomp/Zelda64Recomp/blob/b65c482ed672258eb684ab94a4e8c8aa662615ee/src/game/input.cpp)
- The mod already has a held-button mask for system dialogs: `FilterPadForGameDialog` in `game_dialog_nav.cpp` [local repo].

**Controller navigation**
- Open upstream request: "Make to F6 menu accessible via controller" ([HarmonyRecomp #31](https://github.com/Wrexxial/HarmonyRecomp/issues/31), title only). The README says a pad works inside F6, but on Steam Deck F6 itself must be mapped to a back button. [README](https://github.com/Wrexxial/HarmonyRecomp/blob/0a2916d15035fb34e79ae5a16a3efe225c90f742/README.md)
- Zelda64Recomp: repeated Down changes the last highlighted option ([#366](https://github.com/Zelda64Recomp/Zelda64Recomp/issues/366), title only).

**Localisation**
- Unleashed keeps a per-language string table and shifts text for Japanese in its layout. [locale.cpp](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/UnleashedRecomp/locale/locale.cpp), [options_menu.cpp](https://github.com/hedge-dev/UnleashedRecomp/blob/4d0ca156021e67ff9412d0ec3c1beb34bcee5b8a/UnleashedRecomp/ui/options_menu.cpp)
- Ship of Harkinian's Boss Rush list falls back to English when the game is Japanese. [BossRush.cpp](https://github.com/HarbourMasters/Shipwright/blob/426b6115476505916ba7a707e68aee3f6489d20d/soh/soh/Enhancements/boss-rush/BossRush.cpp). A fix titled "boss rush name being garbage with non-PAL encoding" exists ([#7304](https://github.com/HarbourMasters/Shipwright/pull/7304), title only).

**Widescreen / scaling**
- HarmonyRecomp keeps HUD and menus in the middle 16:9 area at other ratios, as an experimental feature, by hooking the UI projections. [README](https://github.com/Wrexxial/HarmonyRecomp/blob/0a2916d15035fb34e79ae5a16a3efe225c90f742/README.md), [widescreen.cpp](https://github.com/Wrexxial/HarmonyRecomp/blob/0a2916d15035fb34e79ae5a16a3efe225c90f742/src/widescreen.cpp). Open issue: "Ultrawide player lobby persists when in game" ([#27](https://github.com/Wrexxial/HarmonyRecomp/issues/27), title only).
- Unleashed's lookalike runs every size through a `Scale()` helper plus aspect offsets.

**Netplay mismatch**
- HarmonyRecomp hides rooms of other versions and shows why; different DLC is allowed and the game points it out. [README](https://github.com/Wrexxial/HarmonyRecomp/blob/0a2916d15035fb34e79ae5a16a3efe225c90f742/README.md)
- None of the menu precedents above is an online co-op game, so none shows how to sync a mode picked in a menu.

**Mode wiring**
- Ship of Harkinian: "Boss Rush Crashes at File Select if No Rando Seed is Generated" ([#5286](https://github.com/HarbourMasters/Shipwright/issues/5286)), "Hiding Original and Boss Rush defaults to Original" ([#7204](https://github.com/HarbourMasters/Shipwright/issues/7204)), "Quest selection prompt can be seen for a few milliseconds" ([#2209](https://github.com/HarbourMasters/Shipwright/issues/2209)); all title only.

### Inferences
- An overlay page must follow the centred 16:9 area and window scale, not the window edges, or it drifts from the book at 21:9.
- Do not write a new value (2, 3) into the game's is_hard byte: it may be used as an index or go over the network. Keep the game's Hard and carry the tier in the mod's own lobby property, as today. Needs a code check.
- A native row that only changes the picker need not change the build tag; anything that alters what is synced does.
- Skipping a page's update online could stall session handling if that page also pumps the lobby. Prefer masking input and still calling the original in rooms; skipping is safer on the main menu.

### Gaps
- Issue bodies were not read: the GitHub API refused those repositories in this session.
