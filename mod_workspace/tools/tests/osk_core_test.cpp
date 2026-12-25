// Offline test for the controller on-screen keyboard (src/osk_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/osk_core_test.cpp -o /tmp/t && /tmp/t
#include "osk_core.h"

#include <cstdio>
#include <string>

using namespace harmony::osk::core;

static int g_fail = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_fail;                                                    \
    }                                                              \
  } while (0)

namespace {

constexpr float kFrame = 1.0f / 60.0f;

// A text box as Dear ImGui would edit it: characters at the cursor, Backspace, Left/Right.
struct Box {
  std::string text;
  size_t cursor = 0;
  bool active = true;
  bool submitted = false;
  void Apply(const Event& e) {
    switch (e.out) {
      case Out::kChar: text.insert(cursor++, 1, e.ch); break;
      case Out::kBackspace:
        if (cursor) text.erase(--cursor, 1);
        break;
      case Out::kLeft:
        if (cursor) --cursor;
        break;
      case Out::kRight:
        if (cursor < text.size()) ++cursor;
        break;
      case Out::kEnter: submitted = true; active = false; break;
      case Out::kClose: active = false; break;
    }
  }
};

struct Rig {
  Session s;
  Box box;
  bool pad = true;
  bool enabled = true;
  bool nav_from_pad = false;
  Result last;
  int frames = 0;
  Result Frame(uint16_t buttons, float dt = kFrame) {
    harmony::osk::core::Frame f;
    f.enabled = enabled;
    f.text_active = box.active;
    f.pad_connected = pad;
    f.buttons = buttons;
    f.nav_from_pad = nav_from_pad;
    f.text_empty = box.text.empty();
    f.dt = dt;
    last = s.Update(f);
    for (int i = 0; i < last.count; ++i) box.Apply(last.events[i]);
    ++frames;
    return last;
  }
  // Press and release one button (two frames).
  void Tap(uint16_t b) {
    Frame(b);
    Frame(0);
  }
  // Move the highlight to a character and type it.
  void Type(char c) {
    for (int guard = 0; guard < 200; ++guard) {
      const Keyboard& k = s.keyboard();
      for (int row = 0; row < kCharRows; ++row) {
        for (int col = 0; col < kCols; ++col) {
          if ((k.upper() ? kUpper : kLower)[row][col] != c) continue;
          if (k.row() != row) {
            Tap(kDown);
          } else if (k.col() != col) {
            Tap(col > k.col() ? kRight : kLeft);
          } else {
            Tap(kA);
            return;
          }
          goto next;
        }
      }
      Tap(kBack);  // not on this layer: switch Shift
    next:;
    }
    CHECK(!"character not reachable");
  }
};

}  // namespace

int main() {
  // Layout: ten columns, every printable needed for names and addresses is somewhere.
  for (const char* need : {"abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0123456789", ".:/-_"}) {
    for (const char* c = need; *c; ++c) {
      bool found = false;
      for (int r = 0; r < kCharRows; ++r) {
        for (int col = 0; col < kCols; ++col) {
          if (kLower[r][col] == *c || kUpper[r][col] == *c) found = true;
        }
      }
      CHECK(found);
    }
  }
  CHECK(CellAt(kActionRow, 0, false).key == Key::kShift);
  CHECK(CellAt(kActionRow, 5, false).key == Key::kSpace);
  CHECK(CellAt(kActionRow, 5, false).first_col == 2 && CellAt(kActionRow, 5, false).span == 4);
  CHECK(CellAt(kActionRow, 7, false).key == Key::kDelete);
  CHECK(CellAt(kActionRow, 9, false).key == Key::kDone);
  CHECK(CellAt(0, 3, true).ch == '$' && CellAt(2, 9, false).ch == ':');

  // 1) Selected with A: the keyboard opens, the held A types nothing; the box then gets
  //    "Alex" (empty box: Shift once, so only the A is a capital) and Start submits it.
  {
    Rig t;
    Result r = t.Frame(kA);
    CHECK(r.claim && r.opened && r.keyboard && r.count == 0);
    r = t.Frame(kA);  // still held
    CHECK(r.count == 0);
    t.Frame(0);
    CHECK(t.s.keyboard().shift() == ShiftMode::kOnce);
    t.Type('A');
    CHECK(t.s.keyboard().shift() == ShiftMode::kOff);
    t.Type('l');
    t.Type('e');
    t.Type('x');
    CHECK(t.box.text == "Alex");
    t.Frame(kStart);
    CHECK(t.box.submitted && !t.box.active);
    CHECK(!t.last.keyboard);
    // The box is no longer edited: nothing is claimed, Start reaches the menu again later.
    r = t.Frame(kStart);
    CHECK(!r.claim && !r.keyboard && r.count == 0);
  }

  // 2) A keyboard player with a controller plugged in: nothing opens until a pad button is
  //    pressed, then that press only opens the keyboard. Without a controller: never.
  {
    Rig t;
    Result r = t.Frame(0);
    CHECK(r.claim && !r.keyboard && r.hint);
    r = t.Frame(0);
    CHECK(!r.keyboard && r.hint);
    r = t.Frame(kB);  // B would have thrown the edit away in Dear ImGui
    CHECK(r.opened && r.keyboard && r.count == 0);
    t.Frame(0);
    Rig k;
    k.pad = false;
    r = k.Frame(0);
    CHECK(r.claim && !r.keyboard && !r.hint);
  }

  // 3) The last menu move came from the controller (the SDK's own name box opens focused,
  //    and SDK change 16 hides the A that opened it): the keyboard opens at once.
  {
    Rig t;
    t.nav_from_pad = true;
    Result r = t.Frame(0);
    CHECK(r.opened && r.keyboard);
  }

  // 4) Delete, space, cursor and B: X deletes, Y adds a space, LB moves left, B stops
  //    editing and keeps the text, then the keyboard stays away for this box.
  {
    Rig t;
    t.box.text = "Sorin";
    t.box.cursor = 5;
    t.Frame(kA);
    t.Frame(0);
    CHECK(t.s.keyboard().shift() == ShiftMode::kOff);  // box not empty: no capital
    t.Tap(kX);
    CHECK(t.box.text == "Sori");
    t.Tap(kY);
    CHECK(t.box.text == "Sori ");
    t.Tap(kLB);
    t.Tap(kLB);
    t.Type('x');
    CHECK(t.box.text == "Sorxi ");
    t.Frame(kB);
    CHECK(!t.box.active && t.box.text == "Sorxi ");
    CHECK(!t.last.keyboard && !t.last.hint);
  }

  // 5) Held X repeats after 0.35 s, every 0.08 s; a held direction too.
  {
    Rig t;
    t.box.text = "abcdefghij";
    t.box.cursor = 10;
    t.Frame(kA);
    t.Frame(0);
    t.Frame(kX);  // 1 at once
    CHECK(t.box.text.size() == 9);
    t.Frame(kX, 0.30f);  // not yet
    CHECK(t.box.text.size() == 9);
    t.Frame(kX, 0.06f);  // 0.36 s: repeat
    CHECK(t.box.text.size() == 8);
    t.Frame(kX, 0.05f);
    CHECK(t.box.text.size() == 8);
    t.Frame(kX, 0.04f);  // 0.08 s later
    CHECK(t.box.text.size() == 7);
    t.Frame(0);
    const int col = t.s.keyboard().col();
    t.Frame(kRight);
    t.Frame(kRight, 0.40f);
    CHECK(t.s.keyboard().col() == (col + 2) % kCols);
  }

  // 6) Moving: rows wrap, the action row steps by action and returns to the column it came from.
  {
    Rig t;
    t.Frame(kA);
    t.Frame(0);
    CHECK(t.s.keyboard().row() == 1 && t.s.keyboard().col() == 0);
    for (int i = 0; i < 7; ++i) t.Tap(kRight);  // 'o' column 7
    t.Tap(kDown);
    t.Tap(kDown);
    t.Tap(kDown);
    CHECK(t.s.keyboard().row() == kActionRow);
    CHECK(t.s.keyboard().Selected().key == Key::kDelete);
    t.Tap(kRight);
    CHECK(t.s.keyboard().Selected().key == Key::kDone);
    t.Tap(kRight);
    CHECK(t.s.keyboard().Selected().key == Key::kShift);
    t.Tap(kLeft);
    CHECK(t.s.keyboard().Selected().key == Key::kDone);
    t.Tap(kUp);
    CHECK(t.s.keyboard().row() == 3 && t.s.keyboard().col() == 7);
    t.Tap(kUp);
    t.Tap(kUp);
    t.Tap(kUp);
    t.Tap(kUp);  // wraps to the action row
    CHECK(t.s.keyboard().row() == kActionRow);
    t.Tap(kDown);  // and back to row 0
    CHECK(t.s.keyboard().row() == 0);
    // Space and Delete keys of the action row.
    t.box.text = "ab";
    t.box.cursor = 2;
    t.Tap(kUp);  // action row
    while (t.s.keyboard().Selected().key != Key::kSpace) t.Tap(kRight);
    t.Tap(kA);
    CHECK(t.box.text == "ab ");
    t.Tap(kRight);
    t.Tap(kA);
    CHECK(t.box.text == "ab");
    t.Tap(kRight);  // Done
    t.Tap(kA);
    CHECK(t.box.submitted);
  }

  // 7) Shift: once = one capital, twice = caps lock, three times = off. Back does the same.
  {
    Rig t;
    t.box.text = "x";
    t.box.cursor = 1;
    t.Frame(kA);
    t.Frame(0);
    t.Tap(kBack);
    CHECK(t.s.keyboard().shift() == ShiftMode::kOnce);
    t.Tap(kBack);
    CHECK(t.s.keyboard().shift() == ShiftMode::kLock);
    t.Type('Q');
    t.Type('W');
    CHECK(t.box.text == "xQW" && t.s.keyboard().shift() == ShiftMode::kLock);
    t.Tap(kBack);
    CHECK(t.s.keyboard().shift() == ShiftMode::kOff);
    t.Type('1');
    t.Type('!');
    CHECK(t.box.text == "xQW1!");
  }

  // 8) Off in F6, or the box stops being edited by mouse or keyboard: no claim, no keyboard.
  {
    Rig t;
    t.enabled = false;
    Result r = t.Frame(kA);
    CHECK(!r.claim && !r.keyboard && !r.hint);
    Rig u;
    u.Frame(kA);
    u.Frame(0);
    CHECK(u.last.keyboard);
    u.box.active = false;
    r = u.Frame(0);
    CHECK(!r.claim && !r.keyboard);
    // Selecting a box again later opens the keyboard again.
    u.box.active = true;
    r = u.Frame(kA);
    CHECK(r.opened && r.keyboard);
  }

  // 9) Several buttons in one frame never write past the event list.
  {
    Rig t;
    t.Frame(kA);
    t.Frame(0);
    Result r = t.Frame(0xFFFF);
    CHECK(r.count >= 1 && r.count <= 8);
  }

  // 10) Done on a box that keeps being edited after Enter (multi-line, or Dear ImGui's
  //     ConfigInputTextEnterKeepActive): a new press opens the keyboard again, the held
  //     Start does not, so the controller is never claimed with no keyboard to use it.
  {
    Rig t;
    t.Frame(kA);
    t.Frame(0);
    Result r = t.Frame(kStart);
    CHECK(!r.keyboard && r.count == 1 && r.events[0].out == Out::kEnter);
    t.box.active = true;  // Enter did not stop the editing
    t.box.submitted = false;
    r = t.Frame(kStart);  // still held
    CHECK(r.claim && !r.keyboard && !r.opened);
    r = t.Frame(0);
    CHECK(r.claim && !r.keyboard);
    r = t.Frame(kA);
    CHECK(r.opened && r.keyboard && r.count == 0);
  }

  // 11) The preview of the box (UTF-8 text, cursor as a byte offset): the bar never lands inside
  //     a character, a password box shows one star per character, and cutting to fit drops
  //     whole characters ("\xC3\xA9" is e acute, two bytes).
  {
    const std::string jose = "Jos\xC3\xA9";
    CHECK(PreviewText(jose, 5, false) == "Jos\xC3\xA9|");
    CHECK(PreviewText(jose, 3, false) == "Jos|\xC3\xA9");
    CHECK(PreviewText(jose, 4, false) == "Jos|\xC3\xA9");  // inside the e acute: before it
    CHECK(PreviewText(jose, 99, false) == "Jos\xC3\xA9|");
    CHECK(PreviewText(jose, -1, false) == "|Jos\xC3\xA9");
    CHECK(PreviewText(jose, 5, true) == "****|");
    CHECK(PreviewText(jose, 3, true) == "***|*");
    CHECK(PreviewText("", 0, false) == "|" && PreviewText("", 0, true) == "|");
    std::string s = "\xC3\xA9t\xC3\xA9|";
    DropFirstChar(s);
    CHECK(s == "t\xC3\xA9|");
    s = "|\xE2\x82\xAC\xC3\xA9";  // euro sign (3 bytes), e acute
    DropLastChar(s);
    CHECK(s == "|\xE2\x82\xAC");
    DropLastChar(s);
    CHECK(s == "|");
    std::string empty;
    DropFirstChar(empty);
    DropLastChar(empty);
    CHECK(empty.empty());
  }

  // 12) A on a text box: only a fresh A from the controller, with the setting on, while Dear
  //     ImGui activates the selected widget and nothing is being edited.
  {
    ActivateFrame a;
    a.pad_nav = a.activate = a.a_pressed = true;
    CHECK(EditOnA(a));
    ActivateFrame off = a;
    off.enabled = false;  // setting off: A behaves as before
    CHECK(!EditOnA(off));
    ActivateFrame kb = a;
    kb.pad_nav = false;  // a keyboard player: Space and Enter already edit the box
    CHECK(!EditOnA(kb));
    ActivateFrame held = a;
    held.a_pressed = false;  // A held from before (another widget took it): no new start
    CHECK(!EditOnA(held));
    ActivateFrame none = a;
    none.activate = false;  // no activation this frame (a box already edited, or Y)
    CHECK(!EditOnA(none));
  }

  if (g_fail) return 1;
  std::printf("osk_core: all checks passed\n");
  return 0;
}
