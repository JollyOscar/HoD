// On-screen keyboard logic for osk.cpp, kept free of ImGui so it can be tested offline
// (mod_workspace/tools/tests/osk_core_test.cpp, plain g++).
//
// Text boxes (F6 > Settings > Online player name, server and room code, palette and preset names,
// searches, the randomizer seed, and the SDK's own "type a name" box for the game) are
// Dear ImGui InputText fields. A controller can select one (A), but then had no way to
// type: A again only confirmed and B threw the edit away. While a text box is being
// edited, this keyboard takes the controller: the D-pad moves over the keys, A types the
// key, and the result reaches the box as if typed on a real keyboard.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace harmony::osk::core {

// XInput button bits (the SDK feeds Dear ImGui's gamepad keys from these).
inline constexpr uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008;
inline constexpr uint16_t kStart = 0x0010, kBack = 0x0020, kLB = 0x0100, kRB = 0x0200;
inline constexpr uint16_t kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;
inline constexpr uint16_t kDirs = kUp | kDown | kLeft | kRight;
// Buttons that repeat while held: moving, deleting, moving the text cursor.
inline constexpr uint16_t kRepeating = kDirs | kX | kLB | kRB;
inline constexpr float kRepeatDelay = 0.35f;  // s before a held button repeats
inline constexpr float kRepeatEvery = 0.08f;  // s between repeats

// Four rows of characters and one row of actions, ten columns. Lower case / with Shift.
// ':' '.' and '/' are on the plain layer for server addresses ("1.2.3.4:47670").
inline constexpr int kCols = 10;
inline constexpr int kCharRows = 4;
inline constexpr int kRows = kCharRows + 1;
inline constexpr int kActionRow = kCharRows;
inline constexpr char kLower[kCharRows][kCols + 1] = {"1234567890", "qwertyuiop", "asdfghjkl:", "zxcvbnm-./"};
inline constexpr char kUpper[kCharRows][kCols + 1] = {"!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL;", "ZXCVBNM_,'"};

enum class Key : uint8_t { kChar, kShift, kSpace, kDelete, kDone };

struct Cell {
  Key key = Key::kChar;
  char ch = 0;        // kChar only
  int first_col = 0;  // the cell's left column (action keys span several)
  int span = 1;
};

// Action row: Shift (2 columns), Space (4), Delete (2), Done (2).
struct ActionSpan {
  Key key;
  int first_col;
  int span;
};
inline constexpr ActionSpan kActions[] = {
    {Key::kShift, 0, 2}, {Key::kSpace, 2, 4}, {Key::kDelete, 6, 2}, {Key::kDone, 8, 2}};
inline constexpr int kActionCount = 4;

inline int ActionIndexAt(int col) {
  for (int i = 0; i < kActionCount; ++i) {
    if (col >= kActions[i].first_col && col < kActions[i].first_col + kActions[i].span) return i;
  }
  return 0;
}

inline Cell CellAt(int row, int col, bool upper) {
  Cell c;
  if (col < 0 || col >= kCols || row < 0 || row >= kRows) return c;
  if (row < kCharRows) {
    c.ch = upper ? kUpper[row][col] : kLower[row][col];
    c.first_col = col;
    return c;
  }
  const ActionSpan& a = kActions[ActionIndexAt(col)];
  c.key = a.key;
  c.first_col = a.first_col;
  c.span = a.span;
  return c;
}

// What the box gets. kChar: the character; the others are keys of a real keyboard
// (Backspace, Left, Right, Enter), or kClose: stop editing and keep the text.
enum class Out : uint8_t { kChar, kBackspace, kLeft, kRight, kEnter, kClose };
struct Event {
  Out out = Out::kChar;
  char ch = 0;
};

// Shift: one letter (kOnce), then off; pressed again while on once = caps lock (kLock).
enum class ShiftMode : uint8_t { kOff, kOnce, kLock };

class Keyboard {
 public:
  // Buttons already held when the keyboard opens (the A that selected the box) only
  // count after they are released, so they cannot type the first key by themselves.
  // An empty box starts with Shift on once: names start with a capital.
  void Open(uint16_t held, bool empty_box) {
    open_ = true;
    shift_ = empty_box ? ShiftMode::kOnce : ShiftMode::kOff;
    prev_ = held;
    repeat_button_ = 0;
    repeat_wait_ = 0.0f;
  }
  void Close() { open_ = false; }
  bool open() const { return open_; }
  int row() const { return row_; }
  int col() const { return col_; }
  ShiftMode shift() const { return shift_; }
  bool upper() const { return shift_ != ShiftMode::kOff; }
  Cell Selected() const { return CellAt(row_, col_, upper()); }

  // One frame: the buttons down now and the seconds since the last frame. Writes up to
  // `max` events into `out` and returns how many.
  int Step(uint16_t buttons, float dt, Event* out, int max) {
    if (!open_) return 0;
    n_ = 0;
    out_ = out;
    max_ = max;
    const uint16_t pressed = static_cast<uint16_t>(buttons & ~prev_);
    prev_ = buttons;
    // Repeat: the repeating button pressed last, as long as it stays down.
    uint16_t fire = pressed;
    const uint16_t new_repeat = static_cast<uint16_t>(pressed & kRepeating);
    if (new_repeat) {
      repeat_button_ = LowestBit(new_repeat);
      repeat_wait_ = kRepeatDelay;
    } else if (repeat_button_ && (buttons & repeat_button_)) {
      repeat_wait_ -= dt;
      if (repeat_wait_ <= 0.0f) {
        fire |= repeat_button_;
        repeat_wait_ += kRepeatEvery;
        if (repeat_wait_ <= 0.0f) repeat_wait_ = kRepeatEvery;
      }
    } else {
      repeat_button_ = 0;
    }
    if (fire & kUp) Move(-1, 0);
    if (fire & kDown) Move(+1, 0);
    if (fire & kLeft) Move(0, -1);
    if (fire & kRight) Move(0, +1);
    if (fire & kA) Activate(Selected());
    if (fire & kX) Emit(Out::kBackspace);
    if (fire & kY) Emit(Out::kChar, ' ');
    if (fire & kLB) Emit(Out::kLeft);
    if (fire & kRB) Emit(Out::kRight);
    if (fire & kBack) PressShift();
    if (fire & kStart) Emit(Out::kEnter);
    if (fire & kB) Emit(Out::kClose);
    return n_;
  }

 private:
  static uint16_t LowestBit(uint16_t v) { return static_cast<uint16_t>(v & (~v + 1)); }

  void Emit(Out o, char ch = 0) {
    if (n_ < max_) out_[n_++] = Event{o, ch};
  }

  void Move(int dr, int dc) {
    if (dr) {
      row_ = (row_ + dr + kRows) % kRows;
      // Leaving the action row goes back to the column it was entered from.
      if (row_ != kActionRow) col_ = char_col_;
      return;
    }
    if (row_ == kActionRow) {
      const int i = (ActionIndexAt(col_) + dc + kActionCount) % kActionCount;
      col_ = kActions[i].first_col;
      return;
    }
    col_ = (col_ + dc + kCols) % kCols;
    char_col_ = col_;
  }

  void PressShift() {
    shift_ = shift_ == ShiftMode::kOff ? ShiftMode::kOnce
             : shift_ == ShiftMode::kOnce ? ShiftMode::kLock
                                           : ShiftMode::kOff;
  }

  void Activate(const Cell& c) {
    switch (c.key) {
      case Key::kChar:
        Emit(Out::kChar, c.ch);
        if (shift_ == ShiftMode::kOnce) shift_ = ShiftMode::kOff;
        break;
      case Key::kShift: PressShift(); break;
      case Key::kSpace: Emit(Out::kChar, ' '); break;
      case Key::kDelete: Emit(Out::kBackspace); break;
      case Key::kDone: Emit(Out::kEnter); break;
    }
  }

  bool open_ = false;
  int row_ = 1;       // starts on 'q'
  int col_ = 0;
  int char_col_ = 0;  // column in the character rows, kept while in the action row
  ShiftMode shift_ = ShiftMode::kOff;
  uint16_t prev_ = 0;
  uint16_t repeat_button_ = 0;
  float repeat_wait_ = 0.0f;
  Event* out_ = nullptr;
  int n_ = 0;
  int max_ = 0;
};

// The keyboard's preview of the box: its text (UTF-8, as Dear ImGui keeps it) with a bar at
// the cursor (a byte offset), one star per character for a password box. Cut from the left
// or right a whole character at a time (DropFirstChar / DropLastChar), so a name with e.g.
// "\xC3\xA9" (e acute) never shows half of it.
inline bool IsUtf8Continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

inline std::string PreviewText(std::string_view text, int cursor, bool password) {
  size_t at = cursor < 0 ? 0 : static_cast<size_t>(cursor);
  if (at > text.size()) at = text.size();
  while (at > 0 && at < text.size() && IsUtf8Continuation(text[at])) --at;  // never inside a character
  std::string out;
  if (!password) {
    out.reserve(text.size() + 1);
    out.append(text.substr(0, at)).append(1, '|').append(text.substr(at));
    return out;
  }
  for (size_t i = 0; i <= text.size(); ++i) {
    if (i == at) out += '|';
    if (i < text.size() && !IsUtf8Continuation(text[i])) out += '*';
  }
  return out;
}

inline void DropFirstChar(std::string& s) {
  size_t n = s.empty() ? 0 : 1;
  while (n < s.size() && IsUtf8Continuation(s[n])) ++n;
  s.erase(0, n);
}

inline void DropLastChar(std::string& s) {
  size_t n = s.size();
  while (n > 0 && IsUtf8Continuation(s[n - 1])) --n;
  s.erase(n > 0 ? n - 1 : 0);
}

// A on a text box starts editing it, like Y. Dear ImGui keeps no record of which kind of widget
// the menu cursor is on, and A is its "activate" button (Y is "text input"), so a text box
// ignores A from a controller. osk.cpp shows Dear ImGui that one A press as a keyboard press
// instead, for that frame only: a text box then starts editing (as it does for Space or Enter),
// and buttons, checkboxes, sliders and the rest act exactly as they do for A.
struct ActivateFrame {
  bool enabled = true;     // F6 > Settings > Controls > Controller, "On-screen keyboard"
  bool pad_nav = false;    // the menu is driven by a controller (Dear ImGui's nav source)
  bool activate = false;   // Dear ImGui is activating the selected widget the A way, nothing else active
  bool a_pressed = false;  // the controller's A went down this frame
};
inline bool EditOnA(const ActivateFrame& f) { return f.enabled && f.pad_nav && f.activate && f.a_pressed; }

// When the keyboard takes the controller. Once a frame, with what Dear ImGui knew after
// the last frame.
struct Frame {
  bool enabled = true;        // F6 > Settings > Controls > Controller, "On-screen keyboard"
  bool text_active = false;   // a text box is being edited
  bool pad_connected = false;
  uint16_t buttons = 0;       // controller buttons down now
  bool nav_from_pad = false;  // the last menu move came from a controller
  bool text_empty = false;    // the box holds no text yet
  float dt = 0.0f;
};

struct Result {
  bool claim = false;     // keep the controller from Dear ImGui's own navigation this frame
  bool keyboard = false;  // draw the keyboard
  bool hint = false;      // draw "press any button for the keyboard"
  bool opened = false;    // the keyboard opened this frame
  int count = 0;
  Event events[8];
};

class Session {
 public:
  Result Update(const Frame& f) {
    Result r;
    if (!f.enabled || !f.text_active) {
      kb_.Close();
      dismissed_ = false;
      was_active_ = false;
      prev_ = f.buttons;
      return r;
    }
    // While a box is edited the controller never reaches Dear ImGui: its A would confirm
    // the box and its B would throw the edit away.
    r.claim = true;
    const bool just_activated = !was_active_;
    if (!kb_.open() && f.pad_connected) {
      const uint16_t pressed = static_cast<uint16_t>(f.buttons & ~prev_);
      const bool by_pad = !dismissed_ && just_activated && (f.buttons != 0 || f.nav_from_pad);
      // After Done or B a new press opens it again: a box that is still being edited
      // (one where Enter keeps editing) would otherwise leave the controller claimed and dead.
      if (by_pad || pressed) {
        kb_.Open(f.buttons, f.text_empty);  // the press that opened it types nothing
        dismissed_ = false;
        r.opened = true;
      }
    }
    if (kb_.open()) {
      r.count = kb_.Step(f.buttons, f.dt, r.events, 8);
      for (int i = 0; i < r.count; ++i) {
        if (r.events[i].out == Out::kClose || r.events[i].out == Out::kEnter) {
          // Done or B: the box stops being edited (a frame later); the keyboard stays away
          // until the next box (or this one again) is selected, or a new press.
          kb_.Close();
          dismissed_ = true;
          r.count = i + 1;
          break;
        }
      }
    }
    r.keyboard = kb_.open();
    r.hint = !kb_.open() && !dismissed_ && f.pad_connected;
    was_active_ = true;
    prev_ = f.buttons;
    return r;
  }

  const Keyboard& keyboard() const { return kb_; }

 private:
  Keyboard kb_;
  bool was_active_ = false;
  bool dismissed_ = false;
  uint16_t prev_ = 0;
};

}  // namespace harmony::osk::core
