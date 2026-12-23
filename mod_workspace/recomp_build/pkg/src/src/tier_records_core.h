// harmonyrecomp - High Score and Best Time of Hard+ and Legend: the table, its file and its words.
// No game code in here (tools/tests/tier_records_core_test.cpp).

#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace harmony::tier_records {

constexpr int kChapters = 11;
constexpr int32_t kNoScore = -1, kNoTime = 600000;  // the game's own "nothing yet"; times are 1/100 s

struct Record {
  int32_t score = kNoScore, time = kNoTime;
  bool operator==(const Record&) const = default;
};
using Table = std::array<Record, kChapters>;  // chapter 1 first
struct Records {
  Table hard_plus, legend;
  // Steps as in menu_tiers: 2 Hard+, 3 Legend. Null = the game keeps that one itself.
  Record* Find(int step, int chapter) {
    if (chapter < 1 || chapter > kChapters || (step != 2 && step != 3)) return nullptr;
    return &(step == 2 ? hard_plus : legend)[static_cast<size_t>(chapter - 1)];
  }
};

// Byte offsets in the game's save of a chapter's score and time (hard: 0 / 1); it has room for 32 chapters.
constexpr uint32_t ScoreOffset(int chapter, int hard) { return 4u * (3255u + 2u * static_cast<uint32_t>(chapter - 1) + static_cast<uint32_t>(hard)); }
constexpr uint32_t TimeOffset(int chapter, int hard) { return ScoreOffset(chapter, hard) + 4u * 64u; }
constexpr uint32_t kTablesEnd = 4u * (3319u + 64u);

// Values from the file: anything odd counts as nothing yet.
constexpr int32_t SaneScore(int64_t v) { return v >= 0 && v <= INT32_MAX ? static_cast<int32_t>(v) : kNoScore; }
constexpr int32_t SaneTime(int64_t v) { return v >= 0 && v < kNoTime ? static_cast<int32_t>(v) : kNoTime; }

inline std::string FileText(const Records& records) {
  std::string out = "# High Score and Best Time (1/100 s) of chapters 1 to 11 on Hard+ and Legend.\n"
                    "# -1 and 600000 = nothing yet. Normal and Hard are in the game's own save.\n";
  const auto add = [&](const char* name, const Table& table) {
    std::string scores, times;
    for (const Record& r : table) {
      const char* comma = scores.empty() ? "" : ", ";
      scores += comma + std::to_string(r.score);
      times += comma + std::to_string(r.time);
    }
    out += std::string("\n[") + name + "]\nscore = [" + scores + "]\ntime = [" + times + "]\n";
  };
  add("hard_plus", records.hard_plus);
  add("legend", records.legend);
  return out;
}

// As chapter select writes them
inline std::string ScoreText(int32_t score) { return score < 0 ? "---------" : std::to_string(score); }
inline std::string TimeText(int32_t time) {
  if (time < 0 || time >= kNoTime) return "--:--.--";
  char text[16];
  std::snprintf(text, sizeof(text), "%d:%02d.%02d", time / 6000, time / 100 % 60, time % 100);
  return text;
}

}  // namespace harmony::tier_records
