// How the rows of a database entry are shared out over the pages of the book (database_view.cpp), kept free of Dear ImGui so it
// can be tested offline (mod_workspace/tools/tests/page_flow_core_test.cpp, plain g++).
//
// A row needs: h (height), keep (stays with the next one), head (in a table: the row with its headings, else -1) and part (a part
// of the entry begins here).
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace harmony::database::flow {

struct Leaf {
  size_t from, to;  // rows [from, to)
  int head;         // a table goes on here: the row with its headings
};

// A table up to this share of a page is never split; it moves to the next page whole.
constexpr float kShortTable = 0.4f;

template <class Rows>
float High(const Rows& rows, size_t from, size_t to, int head) {
  float h = head >= 0 ? rows[static_cast<size_t>(head)].h : 0.0f;
  for (size_t i = from; i < to; ++i) h += rows[i].h;
  return h;
}

// Fills one page of height `high` after the other.
template <class Rows>
std::vector<Leaf> Share(const Rows& rows, float high) {
  std::vector<Leaf> pages;
  size_t from = 0;
  while (from < rows.size()) {
    const int head = rows[from].head;
    float used = head >= 0 ? rows[static_cast<size_t>(head)].h : 0.0f;
    size_t to = from;
    while (to < rows.size() && used + rows[to].h <= high) used += rows[to++].h;
    if (to == from) ++to;  // higher than a page: on a page of its own
    if (to < rows.size()) {
      size_t cut = to;
      // In the middle of a short table that begins on this page: all of it goes to the next one.
      if (const int table = rows[to].head; table >= 0 && static_cast<size_t>(table) > from) {
        const size_t begin = static_cast<size_t>(table);
        size_t end = to;
        while (end < rows.size() && rows[end].head == table) ++end;
        if (High(rows, begin, end, -1) <= high * kShortTable) cut = begin;
      }
      while (cut > from + 1 && rows[cut - 1].keep) --cut;
      if (cut > from + 1) to = cut;
    }
    pages.push_back({from, to, head});
    from = to;
  }
  // Two last pages side by side, the right one nearly empty: let a whole part begin there instead.
  if (pages.empty() || pages.size() % 2u != 0u) return pages;
  Leaf &l = pages[pages.size() - 2u], &r = pages.back();
  float best = High(rows, r.from, r.to, r.head);
  if (best > high * 0.45f) return pages;
  size_t cut = 0;
  for (size_t i = l.from + 1u; i < l.to; ++i) {
    if (!rows[i].part) continue;
    const float right = High(rows, i, r.to, -1), lower = std::min(High(rows, l.from, i, l.head), right);
    if (right <= high && lower > best) best = lower, cut = i;
  }
  if (cut != 0u) l.to = r.from = cut, r.head = -1;
  return pages;
}

}  // namespace harmony::database::flow
