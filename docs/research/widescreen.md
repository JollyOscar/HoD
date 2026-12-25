# Other aspect ratios (16:10, 21:9, 32:9): what works, what breaks, what is left

2026-12-25, main `5d3c0e4` (v3.2.11) and branch `claude/wide-screen`. **Read in the code and calculated; nothing here was
seen in the game.** No game code or game files were used. Every "breaks" below is what the code does, worked out on
paper; the PC session checks it with the screenshot list at the end.

## How the setting works today

- **F6 > Graphics > Aspect ratio (experimental)**, cvar `aspect_ratio`: Auto (16:9; a Steam Deck gets 1280x800), 16:9,
  16:10, Steam Deck native (1280x800), 21:9, 32:9. Takes effect after a restart. Any `W:H` or exact `WxH` also works in
  the config file. Local only, not host-synced.
- `src/widescreen.cpp` (an upstream HarmonyRecomp file, now also changed by the mod) hooks the one place the game picks its
  back buffer size at startup (`sub_825C7210`, toml hooks at `0x825C729C` and `0x825C72BC`) and swaps in a wider or
  taller size. It then turns on `present_guest_aspect` (SDK change 31 in `scripts/build.py`), so the presenter draws the
  picture in its own shape inside the window: pillarboxed (bars at the sides) or letterboxed (bars top and bottom).
- The window's size never changes the game's video mode (SDK change 30), so the picture is always fitted into the window.
- The world layers are projected with the real back buffer size, so the world shows more to the sides (per the
  upstream comment; not checked). The UI layers have fixed 16:9 projections; with `aspect_ratio_ui_fix` (on by default,
  config file only, no menu entry) two more hooks (`0x82471D8C`, `0x82471E1C`) keep the game's HUD and menus 16:9 and
  centred. Off: they stretch over the whole picture.
- The Xbox 360's 10 MB of EDRAM limits the picture: each of the two screen strips must fit at 8 bytes a pixel. So the
  setting asks for the biggest picture of that shape that fits, starting from the game's own size:

| Setting | 1080p video mode (default) | 720p video mode |
| --- | --- | --- |
| 16:10 | 1920x1200 | 1280x800 |
| Steam Deck native | 1280x800 | 1280x800 |
| 21:9 | 2400x1032 (2.33:1) | 1600x688 |
| 32:9 | **2880x808** (3.56:1) | 2560x720 |
| exact 2400x1080 | fits | fits |
| exact 2560x1080 | too big: bottom rows show a copy of the top | same |

Two things follow from the table. A "21:9" monitor is really 2.37:1 (2560x1080) or 2.39:1 (3440x1440), so the 21:9
picture gets thin bars at the sides (about 24 px on 2560x1080). And 32:9 has only 808 rows at 1080p, scaled up to the
window, so it looks softer than 16:9; at 720p it gets 720 rows.

## Three rectangles

Until now the mod's overlays all placed themselves against the window (`io.DisplaySize`). That is right only when the
window, the game's picture and the game's HUD are the same rectangle, which is true at 16:9 in a 16:9 window and nowhere
else:

- **window**: the whole client area;
- **picture**: where the game's picture is in it (smaller when there are bars);
- **UI area**: where the game draws its HUD and menus (with the UI fix, the 16:9 middle of a wider picture, or a
  full-width 16:9 band in a taller one).

`src/widescreen_core.h` (new, tested offline) computes all three; `harmony::widescreen::FrameFor(w, h)` (new,
`src/widescreen.h`) gives them to any overlay.

## The mod's own overlays, case by case

Cases: **A** 16:9 picture on a 16:9 screen (most players). **B** 16:9 picture on an ultrawide screen (Auto, a
3440x1440 screen: bars at the sides). **C** 21:9 or 32:9 picture filling an ultrawide screen. **D** 21:9 picture in a
16:9 window (bars top and bottom). **E** 16:10 picture on a 16:10 screen (Steam Deck, 1920x1200).

| Overlay | File | Before this branch | On this branch |
| --- | --- | --- | --- |
| Ping arrows and labels | `map_ping.cpp` | B, D: ring and labels can sit in the black bars | ring around the picture: fixed |
| Teammate arrows | `teammates.cpp` | same | fixed |
| Sorin's screen break (crush) | `sorin_crush.cpp` | C, D, E: always a 16:9 frame, so at 21:9 it covers only the middle, in D it spills over the bars | the picture's own frame and shape: fixed |
| Sorin's move effects | `sorin_moves.cpp` | D: the view fitted to the window, effects off vertically | fitted to the picture: fixed for D; C waits on the world view question |
| Card auras around players | `card_aura.cpp` | same as Sorin's effects | same, and logs the world view size once (see below) |
| Dropped card sprites | `cards.cpp` | same | **not changed**: PR #148 changes this file. One-line change after it merges, same as `card_aura.cpp` |
| Card icons on the Monster Compendium | `card_icons.cpp` | D, and UI fix off: fitted as a 16:9 window, so in the wrong place | **not changed** (#148). Should use the UI area: `FrameFor(...).ui` in place of the window, scale `ui.h / 720` |
| Corner and edge overlays (host settings, tier badge, boss HP bar, loot feed, notices, stage banner, Endless and Boss Rush cards, run stats, jukebox player, level up, damage meter, achievement pop-up) | `ui_layout.cpp` and their callers | B, D: anchored to window edges, so in the black bars; C: at the far corners, away from the game's HUD | **not changed** (#148 changes `ui_layout.cpp`). A choice for Alex, below |
| F6 menu, Customization and Achievements pages, graphics menu | `graphics_menu.cpp`, `menu_pages.cpp` | sized from the window: fine at every shape | unchanged |

Nothing on this branch changes anything at 16:9 in a 16:9 window: the offline test proves each new frame equals the old
window math there.

## The open questions only the game can answer

1. **Does the game widen its world view?** Cards, auras and Sorin's effects read the view size from `0x8291CFB8` /
   `0x8291CFAC` and fit it into the picture by height, centred. The new `[widescreen] world view WxH zoom Z, picture PxQ`
   log line (once per change, from `card_aura.cpp`) shows the size in one stage at 21:9, and screenshot 7 shows whether a
   card sits on its drop. Three outcomes: the view grows with the picture (2400 wide): already right. It stays 1920 and
   the game adds the extra world evenly on both sides: also already right. It stays 1920 and the extra world is added
   on the right only: effects sit too far right, and `core::FitView` must put the origin at the picture's left edge
   (a one-line change, with a test).
2. **Game side at the edges**: the camera at room edges (seeing past walls or into unpainted space), background layers
   too narrow, enemies that only wake up inside the 16:9 area (frozen at the sides, or popping in), the lobby staying
   on screen in a stage (upstream issue Wrexxial/HarmonyRecomp#27, "Ultrawide player lobby persists when in game"),
   title and loading pictures (a stretched "Loading" at press-start was a past bug), boss intros, the map screen, results.
3. **Co-op with mixed screens.** The setting is local. If a wider view wakes enemies earlier, a 21:9 host and a 16:9
   guest could see different things. One 2-bot run with the host at 21:9 and the guest at 16:9 settles it.

## Choices for Alex (not built)

- **Where corner overlays go at other shapes**: at the window's edges as now (more room, but in the bars or far from the
  game's HUD), on the picture, or on the game's HUD area. A setting in F6 > HUD with the picture as default is a small
  change in `ui_layout.cpp`'s default positions once #148 merges; saved positions stay as they are (fractions of the window).
- **A "Match my screen" choice** that takes the shape from the monitor (2.37 or 2.39 for most ultrawides) instead of
  the fixed 21:9, so the side bars go away.
- Whether to keep the label "experimental" once the screenshot list below passes.

## Screenshot checklist for the PC

Per shape: set it in F6 > Graphics, restart, and take each screenshot with the sandbox build. Windowed sizes are fine
when no such monitor is at hand (`window_width` / `window_height`).

| # | What | 16:9 (control) | 16:10 1920x1200 | 21:9 2560x1080 | 21:9 in a 16:9 window | 32:9 3840x1080 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Title screen and press-start "Loading" | x | x | x | x | x |
| 2 | Chapter select and lobby | x | x | x | x | x |
| 3 | In a stage: HUD, player in the middle, a room edge with the camera stopped | x | x | x | x | x |
| 4 | Enemies at the far left and right of the view (awake or frozen?) |  |  | x |  | x |
| 5 | A boss intro and the boss HP bar |  | x | x |  | x |
| 6 | Pause menu and the map screen |  | x | x | x | x |
| 7 | A dropped card and a card aura (where they sit on the player and the drop) | x |  | x | x | x |
| 8 | A ping arrow and a teammate arrow (co-op, both off screen) | x |  | x | x | x |
| 9 | Sorin's crush (screen break) and one move effect | x | x | x | x | x |
| 10 | Monster Compendium card icons | x | x | x | x | x |
| 11 | Corner overlays: tier badge, loot feed, Boss Rush timer | x |  | x | x | x |
| 12 | Stage results | x | x | x |  | x |
| 13 | The `[widescreen] world view` log line | x |  | x | x | x |

Plus one co-op run with a 21:9 host and a 16:9 guest (question 3).
