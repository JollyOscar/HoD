# Typing with a controller: text boxes and the on-screen keyboard

2026-12-25, main at v3.2.11 (`5d3c0e4`), SDK pin `1bd0a6a` (Dear ImGui 1.92.5). Read in the code of this repo and the
pinned SDK, and checked headless against that Dear ImGui (`tools/imgui_checks/run_osk_harness.py`). Not run in the game yet.

## Where text is asked for

Every text box the player meets is a Dear ImGui `InputText`:

| Where | Code | Box |
| --- | --- | --- |
| F6 > Online | `online_menu.cpp` | player name, online server, your address, a new peer, room code (`CharsUppercase`) |
| F6 > Loot | `mod_extras.cpp` | Loot viewer search, palette name, loadout preset name |
| F6 > randomizer | `randomizer.cpp` | seed |
| Jukebox | `jukebox.cpp` | custom, built-in and lobby searches |
| The game's own "type a name" box | SDK `src/kernel/xam/xam_ui.cpp` `KeyboardInputDialog` | opens when the game calls `XamShowKeyboardUI`; one field, OK, Cancel |

Whether HoD ever calls `XamShowKeyboardUI` is not known from here: the game code (`generated/`) is only on the PC.
The README's known issue ("text input in system dialogs, e.g. naming something, still needs a keyboard") is about that box.

## Why a controller could not type

- The SDK feeds the controller to Dear ImGui while a window that takes input is open (SDK change 16, `FeedGamepad`):
  D-pad moves, A activates, B cancels.
- Dear ImGui 1.92: **A on a text box does not start editing**; with a gamepad it only does for Y ("text input")
  (`InputTextEx`: `input_requested_by_nav` needs `ImGuiActivateFlags_PreferInput` or a keyboard nav source).
- Once a box is edited, the pad can still not type: **A confirms** the box (`is_gamepad_validate`) and **B reverts** it
  (`is_cancel` with `NavGamepadCancel`), and the D-pad moves the nav cursor away. Nothing turns buttons into characters.
- The SDK's name box starts focused (`SetKeyboardFocusHere`), so a pad player saw the box but could only press OK or Cancel.

## The fix in this branch (`osk.{h,cpp}`, `osk_core.h`)

An invisible window, `OnScreenKeyboardDialog`, created at startup right after `GameDialogNavDialog`, so it is drawn before
F6 and before any game box. Each frame:

1. **Is a box being edited?** `g.ActiveId == g.InputTextState.ID` (and not read-only). If not, nothing happens.
2. **Keep the pad from everyone else.** `SetKeyOwner(key, owner, ImGuiInputFlags_LockUntilRelease)` on every gamepad key,
   every frame. A claim on a key that is up carries into the next frame (`OwnerNext`), and LockUntilRelease keeps the lock
   through `NewFrame` when it goes down, so Dear ImGui's navigation (owner `NoOwner` checks) and the box's own A / B checks
   (owner `Any`, blocked by the lock) never see a press, whatever order the windows draw in. Held keys stay locked until
   released after the box closes, so the B or Start that closed it cannot reach F6 or the game box.
3. **Read the pad raw** (`GetKeyData(key)->Down`) and step the keyboard (`osk_core.h`, no ImGui, offline-tested).
4. **Type** through Dear ImGui's own input queue: `io.AddInputCharacter`, and Backspace / Left / Right / Enter as key
   down+up (Dear ImGui trickles them over two frames). The box applies its own filters (upper case, length).
   B = stop editing and keep the text: `ClearActiveID()` one frame later (Escape would revert it).
5. **Draw** on the foreground draw list (over modals, never takes focus or the mouse): the box's text with a cursor bar,
   four rows of keys plus Shift / Space / Delete / Done, and the button hints.

Opening: at once if the box became active with a pad button down or after a pad nav move (A or Y in F6), else on the first pad
press (the game's box opens focused, and SDK change 16 hides the A still held from the game's menu); that press types
nothing. A keyboard player who never touches the pad sees only a one-line hint, and only if a pad is connected.
A box that opens with all its text selected (Dear ImGui does that on focus) gets End first, so the first key adds to the
name instead of replacing it.

Controls: D-pad move, A type, X delete, Y space, LB / RB cursor, Back = Shift (once, twice = caps lock), Start = Done (Enter),
B = close and keep. Shift starts on for an empty box. The left stick is not used: Dear ImGui scrolls the window with it
(`GetKeyMagnitude2d` ignores key ownership).

Setting: `onscreen_keyboard` (default on), F6 > Controls > Controller, local only, nothing host-synced.

No SDK change: the SDK's own box is a Dear ImGui `InputText` too, so the same window serves it. That keeps the SDK patch
hash (and with it the SDK rebuild and codegen) unchanged; the PC needs an incremental exe build only.

## A on a text box (follow-up, branch `claude/controller-text-input-a`)

Dear ImGui keeps no record of which kind of widget has the nav cursor, so A cannot simply ask for text input
(`PreferInput` on A would turn sliders and drags into number boxes). But `InputTextEx` also starts editing on a plain nav
activation when `g.NavInputSource == ImGuiInputSource_Keyboard` (Space or Enter on a box), and no other widget treats a
keyboard activation differently from a pad one in that frame (buttons, checkboxes, combos, selectables and sliders check
`ActiveIdSource` for "keyboard or gamepad" alike, sliders and drags only take text input with `PreferInput`).

So `osk.cpp` adds two Dear ImGui context hooks (`AddContextHook`, installed once per context from the keyboard window):

- `NewFramePost`: if the setting is on, nothing is active, the nav source is the pad, the pad's A went down this frame and
  Dear ImGui is activating the selected widget the A way (`NavActivateFlags == PreferTweak`), set the nav source to the
  keyboard for this frame (`osk_core.h` `EditOnA`, offline-tested).
- `EndFramePre`: put the pad back as the nav source, and as the `ActiveIdSource` of a widget started this frame.

The box then starts editing like with Y (text selected, `ActiveIdIsJustActivated` keeps that A from confirming it), and the
keyboard opens the next frame with A held (the press that opened it types nothing). Hooks run outside the windows, so the
order in which windows draw does not matter. No menu file changes: the 12 text boxes (and the randomizer's seed, an
`InputScalar`, which is a text box too) work as they are. With the setting off, A does what it did before.

## Other ways looked at

- **An SDK hook in `FeedGamepad`** (a filter that eats the pad before Dear ImGui sees it): works, but changes the SDK patch
  hash, which forces an SDK rebuild and a full codegen run on the PC. Key ownership does the same from the mod.
- **Steam's keyboard**: on Steam Deck or in Big Picture, Steam's own keyboard (Steam + X) types real key presses, which
  already reach an edited box. `ShowGamepadTextInput` (Steamworks) needs the game to run as a Steam app with the Steamworks
  library loaded, which this build is not. Turning `onscreen_keyboard` off leaves the Steam path as it was.
- **A opens the keyboard too, by a call after each box**: a small call after each of the 12 `InputText` calls (4 files, one
  of them `mod_extras.cpp`). Not needed: the hooks above do it from `osk.cpp` alone.

## Checked here

- `tools/tests/osk_core_test.cpp` (g++ and clang++): layout, Shift, repeat timing (0.35 s, then 0.08 s), action row, when it
  opens and closes, event list bounds.
- `tools/imgui_checks/run_osk_harness.py` with the SDK's Dear ImGui 1.92.5, pad fed like `FeedGamepad`:
  without the keyboard, B reverts and nothing can be typed (the bug); with it, "Alex" typed and submitted with Start, X and
  Y, B keeps the text, D-pad + A does nothing on a box while Y opens it (setting off), and the SDK's `KeyboardInputDialog` (as build.py
  patches it) with `GameDialogNavDialog` drawn first: a press opens the keyboard without answering the box, A types, B
  keeps the text, D-pad to OK and A answers it with the typed name.
- Follow-up (A on a box), harness scenario 5, run with the keyboard window drawn before and after the menu: D-pad + A on a
  box starts editing and opens the keyboard (that A neither types nor confirms), "X" typed, Start submits; A on a button
  clicks it once, A ticks a checkbox, A on a slider starts tweaking it (no number box), and after every A frame Dear ImGui's
  nav source and active source are the pad again.

## Left for the PC

- Whether and where the game calls `XamShowKeyboardUI` (grep `generated/` for `__imp__XamShowKeyboardUI`, find the caller
  with `ppcgrep.py`); if it does, open that box once with a pad.
- One incremental exe build, `smoke_test.ps1`, and a look with a real controller in F6 > Online (screenshot with the
  keyboard up), and once with keyboard only (nothing changes).
- Follow-up (A on a box): with a real pad, A on F6 > Online "Player name" opens the keyboard; A on F6's buttons,
  checkboxes, sliders and combos does what it did before.
