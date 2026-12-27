// The in-game database's window contents: Dear ImGui only, no engine (looked at headless with
// mod_workspace/tools/imgui_checks/run_database_view.py). What it shows: database_pages.h.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "database_pages.h"

struct ImVec4;

namespace harmony::database {

// What the view needs from the running game. Everything may be empty.
struct Live {
  int playing = 0;  // the character in use, 1..12
  std::function<int(uint32_t gid)> owned;                      // -1 = unknown
  std::function<bool(int type, int id)> wished;
  std::function<void(int type, int id, bool on)> set_wished;
  std::vector<std::pair<std::string, std::string>> options;
  bool counter = true;
};

class Viewer {
 public:
  void Draw(const Book& book, const Live& live);
  // A page, from outside too.
  void Open(const std::string& key);

 private:
  void Filters(const Book& book, const Live& live, bool wide);
  void Sections();
  void List(const Book& book);
  void PageOf(const Book& book, const Live& live);
  void DrawBlock(const Book& book, const Block& block, int id);
  void DrawTable(const Block& block, int id);
  void Go(const std::string& key) { next_ = key; }

  int section_ = 0;     // -1 = all
  int character_ = 0;   // 0 = everybody
  std::string group_;
  char search_[64] = {};
  bool changed_ = true;  // the list has to be made again
  std::vector<const Entry*> found_;
  std::string key_ = "topic:start", next_;
  std::vector<std::string> back_;
  Page page_;
  std::string page_for_;  // key and character the page was made for
  bool top_ = false;      // a new page starts at its top
  bool focus_ = false;    // and takes the controller along
};

}  // namespace harmony::database
