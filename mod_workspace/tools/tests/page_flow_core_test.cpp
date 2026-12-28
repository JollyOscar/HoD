// Offline test for how a database entry is shared out over its pages (src/page_flow_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/page_flow_core_test.cpp -o /tmp/t && /tmp/t
#include "page_flow_core.h"

#include <cstdio>

namespace flow = harmony::database::flow;

static int g_fail = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_fail;                                                    \
    }                                                              \
  } while (0)

struct Row {
  float h = 0.0f;
  bool keep = false;
  int head = -1;
  bool part = false;
};
using Rows = std::vector<Row>;

static void Text(Rows& r, int lines) {
  for (int i = 0; i < lines; ++i) r.push_back({20.0f});
}
// A space, the part's title, the table's headings and its lines. Returns the row of the title.
static size_t Table(Rows& r, int lines) {
  r.push_back({8.0f});
  r.push_back({34.0f, true, -1, true});
  const size_t title = r.size() - 1u;
  r.push_back({24.0f, true});
  const int head = static_cast<int>(r.size()) - 1;
  for (int i = 0; i < lines; ++i) r.push_back({20.0f, false, head});
  return title;
}
static bool Whole(const std::vector<flow::Leaf>& pages, const Rows& r) {
  size_t at = 0;
  for (const auto& p : pages) {
    if (p.from != at || p.to <= p.from) return false;
    if (flow::High(r, p.from, p.to, p.head) > 580.0f && p.to > p.from + 1u) return false;
    at = p.to;
  }
  return at == r.size();
}

int main() {
  constexpr float kHigh = 580.0f;
  {  // The last line of a short table doesn't fit: title and table go over together (Dracula's second form).
    Rows r;
    Text(r, 23);
    const size_t title = Table(r, 3);
    Text(r, 20);
    const auto p = flow::Share(r, kHigh);
    CHECK(Whole(p, r) && p.size() == 2u && p[0].to == title && p[1].head == -1);
  }
  {  // It fits: nothing moves.
    Rows r;
    Text(r, 22);
    Table(r, 3);
    Text(r, 20);
    const auto p = flow::Share(r, kHigh);
    CHECK(Whole(p, r) && p[0].to == r.size() - 20u);
  }
  {  // A long table goes on over the page, under its headings again.
    Rows r;
    Text(r, 10);
    Table(r, 30);
    const auto p = flow::Share(r, kHigh);
    CHECK(Whole(p, r) && p.size() == 2u && p[1].head == 12 && flow::High(r, p[0].from, p[0].to, -1) > kHigh - 20.0f);
  }
  {  // Three pages, a short table at the end of the second.
    Rows r;
    Text(r, 29 + 25);
    const size_t title = Table(r, 6);
    Text(r, 15);
    const auto p = flow::Share(r, kHigh);
    CHECK(Whole(p, r) && p.size() == 3u && p[1].to == title);
  }
  {  // A row higher than a page, and nothing at all.
    Rows r = {{700.0f}, {20.0f}};
    CHECK(Whole(flow::Share(r, kHigh), r));
    CHECK(flow::Share(Rows{}, kHigh).empty());
  }
  if (g_fail) return 1;
  std::printf("page_flow_core: all checks passed\n");
  return 0;
}
