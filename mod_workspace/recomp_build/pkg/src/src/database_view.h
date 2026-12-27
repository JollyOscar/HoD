// The in-game database as an open book in the game's own look (book_canvas.h): Dear ImGui only, no engine (looked at headless with
// mod_workspace/tools/imgui_checks/run_database_view.py). What is on the pages: database_pages.h.
//
// Closed entry: the list on the left page, the picked entry's first page on the right. Open entry (A): it fills both pages, and
// more of them if it is long.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "book_canvas.h"
#include "database_pages.h"

namespace harmony::database {

// What the view needs from the running game. Everything may be empty.
struct Live {
  int playing = 0;  // the character in use, 1..12
  std::function<int(uint32_t gid)> owned;                      // -1 = unknown
  std::function<bool(int type, int id)> wished;
  std::function<void(int type, int id, bool on)> set_wished;
  std::vector<std::pair<std::string, std::string>> options;
  bool counter = true;
  std::function<void()> typing;  // called while the search box is written in
};

// The game's picture file for an "enemy:" or "char:" page; empty for others.
std::string PictureFile(const Book& book, const std::string& key);

class Viewer {
 public:
  // Fills the window it is called in, which has to cover the screen. True: the player wants to leave.
  bool Draw(const Book& book, const Live& live, book::Art& art);
  // A page, from outside too.
  void Open(const std::string& key);
  int pages() const { return static_cast<int>(columns_.size()); }  // of the open entry
  int turned() const { return spread_; }
  const char* search() const { return search_; }

 private:
  // A piece of a page that is never split.
  struct Row {
    float h = 0.0f;
    std::string link;   // where it leads, if anywhere
    bool keep = false;  // stays with the next one
    int head = -1;      // in a table: the row with its headings
    bool part = false;  // a part of the page begins here
    std::function<void(book::Canvas&, float x, float y, bool picked)> draw;
  };
  struct Input;

  void Make(const Book& book, const Live& live, book::Canvas& c);
  void Header(const Book& book, const Entry& entry, book::Canvas& c);
  static bool Shown(const Entry& entry, const Block& b);
  void Add(float h, std::function<void(book::Canvas&, float, float, bool)> draw, std::string link = {}, bool keep = false);
  void Paragraph(book::Canvas& c, const std::string& text, ImU32 colour, float indent, const char* mark);
  void BlockRows(const Book& book, const Block& b, book::Canvas& c);
  void TableRows(const Book& book, const Block& b, book::Canvas& c);
  void Flow();
  float High(size_t from, size_t to, int head) const;

  void List(const Book& book, const Live& live, book::Canvas& c, const Input& in);
  void Column(book::Canvas& c, size_t column, const book::Box& at, const Input& in);
  void Entry_(const Book& book, const Live& live, book::Canvas& c, const Input& in);
  void Prompt(book::Canvas& c, float& x, float y, char button, const char* text);
  bool Clicked(const book::Canvas& c, const book::Box& at, const Input& in) const;
  void Step(int by);
  void Go(const std::string& key);

  int section_ = 0;     // 0 = the contents, -1 = all
  int character_ = 0;   // 0 = everybody
  char search_[64] = {};
  bool typing_ = false, type_now_ = false, was_busy_ = false;
  bool changed_ = true;  // the list has to be made again
  std::vector<const Entry*> found_;
  int row_ = 0, first_ = 0;  // in the list
  bool open_ = false;        // the entry fills the book
  std::string key_ = "section:1", next_;
  struct Place {
    std::string key;
    int spread, picked;
  };
  std::vector<Place> back_;
  std::string made_for_;
  std::vector<Row> rows_;
  struct Leaf {
    size_t from, to;  // rows [from, to)
    int head;         // a table goes on here: the row with its headings
  };
  std::vector<Leaf> columns_;  // one per page
  int spread_ = 0, picked_ = -1;                    // the two pages in view, and the row the pen points at
};

}  // namespace harmony::database
