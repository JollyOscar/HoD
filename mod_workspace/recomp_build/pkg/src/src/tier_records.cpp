// High Score and Best Time of Hard+ and Legend: see tier_records.h.
//
// Only three functions of the game touch the records in the save (SaveManager +4120, tier_records_core.h): the
// save's first values (sub_82224608), the rows of chapter select (sub_82415780, hooked in menu_modes) and the end
// of a stage (sub_82479998). That one compares and stores between its calls of sub_82223F00 (first part of the
// score) and sub_82476960 (results), reaching the save through r29. For a stage loaded with Hard+ or Legend, r29
// points at a table of our own in between: the game's rules decide what a record is, and its save, which
// another thread may be writing, never holds a value of ours.

#include "generated/default/harmonyrecomp_init.h"

#include "tier_records.h"

#include <mutex>

#include <toml++/toml.hpp>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "menu_modes.h"
#include "menu_tiers.h"
#include "menu_tiers_core.h"
#include "mod_tiers.h"
#include "notice.h"
#include "safe_file.h"

extern "C" REX_FUNC(__imp__sub_82223F00);
extern "C" REX_FUNC(__imp__sub_82476960);

namespace harmony::tier_records {
namespace {

using mod_tiers::HardTier;

constexpr uint32_t kSave = 0x82933588u, kSaveIsHard = 4036u, kSaveData = kSave + 4120u;
// Where sub_82479998 goes on after its calls
constexpr uint32_t kBeforeRecords = 0x8247B5E4u, kAfterRecords = 0x8247B71Cu;

std::mutex g_mutex;
Records g_records;
std::filesystem::path g_path;

// The record update that is on, on the game's thread
struct Update {
  uint32_t table = 0;  // guest address, 0 = none
  int chapter = 0, step = 0;
};
thread_local Update g_update;

void Load(const toml::table& file, const char* name, Table& table) {
  const auto* scores = file[name]["score"].as_array();
  const auto* times = file[name]["time"].as_array();
  for (size_t i = 0; i < table.size(); ++i) {
    if (scores && i < scores->size()) table[i].score = SaneScore((*scores)[i].value_or(int64_t{kNoScore}));
    if (times && i < times->size()) table[i].time = SaneTime((*times)[i].value_or(int64_t{kNoTime}));
  }
}

void Begin(PPCContext& ctx, uint8_t* base) {
  g_update = {};
  const int chapter = ctx.r28.s32;
  if (ctx.r29.u32 != kSaveData || REX_LOAD_U8(kSave + kSaveIsHard) == 0 || menu_tiers::Survival(base)) return;
  const int step = menu_tiers::StepOf(true, static_cast<int>(mod_tiers::LoadedTier(chapter)));
  Record now;
  {
    std::lock_guard lock(g_mutex);
    const Record* record = g_records.Find(step, chapter);
    if (!record) return;
    now = *record;
  }
  static const uint32_t table = REX_KERNEL_MEMORY()->SystemHeapAlloc(kTablesEnd);
  if (!table) return;
  REX_STORE_U32(table + ScoreOffset(chapter, 1), static_cast<uint32_t>(now.score));
  REX_STORE_U32(table + TimeOffset(chapter, 1), static_cast<uint32_t>(now.time));
  g_update = {table, chapter, step};
  ctx.r29.u64 = table;
}

void End(PPCContext& ctx, uint8_t* base) {
  const Update update = g_update;
  if (update.table == 0u) return;
  g_update = {};
  ctx.r29.u64 = kSaveData;
  const Record now{static_cast<int32_t>(REX_LOAD_U32(update.table + ScoreOffset(update.chapter, 1))),
                   static_cast<int32_t>(REX_LOAD_U32(update.table + TimeOffset(update.chapter, 1)))};
  bool saved = true;
  {
    std::lock_guard lock(g_mutex);
    Record& record = *g_records.Find(update.step, update.chapter);
    if (record == now) return;
    record = now;
    if (!g_path.empty()) saved = safe_file::Write(g_path, FileText(g_records));
  }
  REXLOG_INFO("[mod] New record: Chapter {} on {}, High Score {}, Best Time {}", update.chapter,
              mod_tiers::TierName(static_cast<HardTier>(update.step - menu_tiers::kHard)), ScoreText(now.score),
              TimeText(now.time));
  if (!saved) notice::Post("Your record could not be saved: is mod_records.toml read-only?", 10.0);
}

}  // namespace

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(g_mutex);
  g_path = user_data_root / "mod_records.toml";
  std::error_code ec;
  if (!std::filesystem::exists(g_path, ec)) return;
  try {
    const auto file = toml::parse_file(g_path.string());
    Load(file, "hard_plus", g_records.hard_plus);
    Load(file, "legend", g_records.legend);
  } catch (...) {
    safe_file::KeepUnreadable(g_path);
  }
}

Record Best(uint8_t* base, int chapter, int step) {
  if (chapter < 1 || chapter > kChapters) return {};
  {
    std::lock_guard lock(g_mutex);
    if (const Record* record = g_records.Find(step, chapter)) return *record;
  }
  const int hard = step == menu_tiers::kNormal ? 0 : 1;
  return {static_cast<int32_t>(REX_LOAD_U32(kSaveData + ScoreOffset(chapter, hard))),
          static_cast<int32_t>(REX_LOAD_U32(kSaveData + TimeOffset(chapter, hard)))};
}

std::string TestDescribe(int chapter) {
  uint8_t* base = REX_KERNEL_MEMORY()->virtual_membase();
  std::string out = "chapter=" + std::to_string(chapter);
  const char* names[] = {"normal", "hard", "hard_plus", "legend"};
  for (int step = 0; step < 4; ++step) {
    const Record r = Best(base, chapter, step);
    out += std::string(" ") + names[step] + "=" + std::to_string(r.score) + "/" + std::to_string(r.time);
  }
  return out;
}

void TestSetHard(int chapter, int32_t score, int32_t time) {
  if (chapter < 1 || chapter > kChapters) return;
  uint8_t* base = REX_KERNEL_MEMORY()->virtual_membase();
  REX_STORE_U32(kSaveData + ScoreOffset(chapter, 1), static_cast<uint32_t>(score));
  REX_STORE_U32(kSaveData + TimeOffset(chapter, 1), static_cast<uint32_t>(time));
}

}  // namespace harmony::tier_records

REX_HOOK_RAW(sub_82223F00) {
  const bool records = static_cast<uint32_t>(ctx.lr) == harmony::tier_records::kBeforeRecords;
  __imp__sub_82223F00(ctx, base);
  if (records) harmony::tier_records::Begin(ctx, base);
}

REX_HOOK_RAW(sub_82476960) {
  if (static_cast<uint32_t>(ctx.lr) == harmony::tier_records::kAfterRecords) {
    harmony::tier_records::End(ctx, base);
    harmony::menu_modes::OnStageRecords(base, ctx.r21.u32, ctx.r27.s32);
  }
  __imp__sub_82476960(ctx, base);
}
