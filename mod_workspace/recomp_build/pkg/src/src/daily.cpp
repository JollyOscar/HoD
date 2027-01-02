// Daily challenge: see daily.h.

#include "daily.h"

#include <atomic>
#include <chrono>
#include <mutex>

#include <toml++/toml.hpp>

#include <rex/logging.h>

#include "notice.h"
#include "safe_file.h"

namespace harmony::daily {
namespace {
std::mutex g_mutex;
std::vector<Best> g_best;
std::filesystem::path g_path;
std::atomic<int> g_test_day{0};
std::atomic<bool> g_test_locked{false};
}  // namespace

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(g_mutex);
  g_path = user_data_root / "mod_daily.toml";
  g_best.clear();
  std::error_code ec;
  if (!std::filesystem::exists(g_path, ec)) return;
  try {
    const auto file = toml::parse_file(g_path.string());
    const auto* list = file["best"].as_array();
    for (size_t i = 0; list && i < list->size(); ++i) {
      const auto* t = (*list)[i].as_table();
      if (!t) continue;
      const Best b{(*t)["day"].value_or(0), (*t)["step"].value_or(-1), (*t)["coop"].value_or(false),
                   {tier_records::SaneScore((*t)["score"].value_or(int64_t{tier_records::kNoScore})),
                    tier_records::SaneTime((*t)["time"].value_or(int64_t{tier_records::kNoTime}))}};
      if (b.day > 0 && b.step >= 0 && b.step <= 3) g_best.push_back(b);
    }
  } catch (...) {
    safe_file::KeepUnreadable(g_path);
  }
}

int Today() {
  if (const int day = g_test_day.load()) return day;
  return DayOfUnix(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

tier_records::Record BestOf(int day, int step, bool coop) {
  std::lock_guard lock(g_mutex);
  return Find(g_best, day, step, coop);
}

void Save(int day, int step, bool coop, tier_records::Record now) {
  bool better = false, saved = true;
  {
    std::lock_guard lock(g_mutex);
    better = Add(g_best, day, step, coop, now);
    if (better && !g_path.empty()) saved = safe_file::Write(g_path, FileText(g_best));
  }
  REXLOG_INFO("[mod] Daily challenge cleared: day {} chapter {} step {} {} score {} time {}{}", day, Of(day).chapter, step,
              coop ? "co-op" : "solo", now.score, tier_records::TimeText(now.time), better ? ", a new best" : "");
  if (better) notice::Post("Daily challenge: your best today, " + tier_records::TimeText(now.time) + ".", 6.0);
  if (!saved) notice::Post("Your result could not be saved: is mod_daily.toml read-only?", 10.0);
}

int TestDay(int chapter, int skip) {
  int day = Today() + 1;
  for (int tries = 0; tries < 1000 && (Of(day).chapter != chapter || skip-- > 0); ++tries) ++day;
  g_test_day.store(day);
  return day;
}

void TestLock(bool locked) { g_test_locked.store(locked); }
bool TestLocked() { return g_test_locked.load(); }

}  // namespace harmony::daily
