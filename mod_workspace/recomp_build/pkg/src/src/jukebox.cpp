// harmonyrecomp - In-Game Jukebox (Built-in HoD/DLC + Local Custom Music + Opt-in Lobby Sync)

#include "jukebox.h"
#include "card_sound.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "../third_party/miniaudio.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

#include "test_audio.h"  // after miniaudio.h and its options

#include <imgui.h>
#include <toml++/toml.hpp>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/types.h>

#include "level_up.h"
#include "weapon_sound.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "ui_layout.h"
#include "notice.h"
#include "run_stats.h"
#include "safe_file.h"

// ReXGlue strong guest audio symbols (TU2 2.04)
extern "C" REX_FUNC(__imp__sub_82599E00);  // PlayStageBGM(stage_id, boss1_id, boss2_id, clear, over)
extern "C" REX_FUNC(__imp__sub_825994D0);  // UpdateBGM() - main game loop heartbeat
extern "C" REX_FUNC(__imp__sub_82591D00);  // SetCategoryVolume(cat_id, vol_0_127)
extern "C" REX_FUNC(__imp__sub_8259A0D0);  // ApplyAudioVolumes() - restores user BGM/SFX/Voice
extern "C" REX_FUNC(__imp__sub_82591AB8);  // StopCueHandle(cue_handle, fade_ms)
extern "C" REX_FUNC(__imp__sub_825912B8);  // LoadBgmBank(guest_cstr_bank_path)
extern "C" REX_FUNC(__imp__sub_82591728);  // IsBankLoading() -> bool
extern "C" REX_FUNC(__imp__sub_82591818);  // PlayBgmCue(guest_cstr_cue_name, fade_ms) -> cue_handle
extern "C" REX_FUNC(__imp__sub_82591BF0);  // IsCuePlaying(cue_handle) -> bool

namespace harmony::jukebox {
namespace {

using SteadyClock = std::chrono::steady_clock;

// Verified TU2 2.04 BgmManager & StageManager guest pointers (harmonyrecomp_recomp.33.cpp):
constexpr uint32_t kBgmManagerPtrAddr = 0x8291D9D0u;
constexpr uint32_t kStageManagerPtrAddr = 0x8291D9C8u;

// XACT3 category IDs from DHD_Sound.xgs / sub_8259A0D0:
constexpr uint32_t kCatMusic = 1u;      // Parent Music category (Stage + System + FullVolume)
constexpr uint32_t kCatSystemBgm = 3u;  // Menu / Lobby / Title BGM

// Dedicated virtual UDP port on HarmonyRecomp's P2P/relay tunnel (separate from 1000 & 47658).
constexpr uint16_t kJukeboxNetPort = 47659u;
constexpr uint32_t kJbMagic = 0x48524A42u;  // "HRJB"
constexpr uint8_t kJbProtoVer = 1u;
constexpr uint32_t kChunkBytes = 1024u;
constexpr uint32_t kMaxSharedFileBytes = 25u * 1024u * 1024u;  // 25 MB safety cap
constexpr uint64_t kMaxCacheTotalBytes = 250ull * 1024ull * 1024ull;  // 250 MB LRU cache cap
constexpr uint16_t kReqWindowChunks = 16u;
constexpr uint16_t kCatalogEntriesPerPage = 10u;
constexpr uint16_t kMaxCatalogPages = 64u;

enum : uint8_t {
  kMsgState = 1,
  kMsgChunkReq = 2,
  kMsgChunkData = 3,
  kMsgHelloReq = 4,
  kMsgCatalogReq = 5,
  kMsgCatalogChunk = 6,
  kMsgFileReq = 7,
  kMsgFileMeta = 8,
  kMsgHostRules = 9,
  kMsgNextHint = 10,  // DJ: the song that plays next (guests fetch it into their cache early)
  kMsgSongEnded = 11, // guest DJ without the song's file: "it ended, please play the next one"
};

enum : uint8_t {
  kStateKindGameDefault = 0,
  kStateKindBuiltin = 1,
  kStateKindCustom = 2,
};

constexpr int kNumChapters = 11;

constexpr const char* kChapterLabels[kNumChapters] = {
    "Ch.1 - The Silent Ruins (Gergoth)",
    "Ch.2 - Lord of the Flies (Puppet Master)",
    "Ch.3 - The End of Chaos (Menace)",
    "Ch.4 - Eschatology (Brauner)",
    "Ch.5 - Lord of the Shadow (Death)",
    "Ch.6 - The One Who Is Many (Dracula)",
    "Ch.7 - Beauty, Desire, Situation Dire (Astarte)",
    "Ch.8 - The One Who Is Many II (Legion)",
    "Ch.9 - Lord of the Flies II (Beelzebub)",
    "Ch.10 - Origins (R. The Count)",
    "Ch.11 - The Legend Fades (Ryukotsuki)",
};

enum class PlayMode : int {
  kDefaultAndOverrides = 0,
  kLockSelected = 1,
  kShuffleCustom = 2,
  kShuffleBuiltin = 3,
  kShuffleCombined = 4,
};

enum class ActiveSource : int {
  kGameDefault = 0,
  kCustomFile = 1,
  kBuiltinTrack = 2,
};

enum class MenuPreviewState : int {
  kIdle = 0,
  kStoppingOld = 1,
  kLoadingBank = 2,
  kPlaying = 3,
};

struct BuiltinTrack {
  int vec_index = 0;
  uint32_t bgm_id = 0;
  uint32_t dlc_pkg_id = 0;
  uint32_t cue_guest_ptr = 0;
  uint32_t bank_guest_ptr = 0;
  std::string title;
  std::string cue_name;
  std::string display_label;
};

struct CustomTrack {
  std::string rel_key;       // e.g. "SotN/Tragic_Prince.mp3"
  std::string display_name;  // filename without extension (plus subfolder if nested)
  std::string ext;           // lowercase ".mp3", ".wav", ".flac", ".ogg"
  uint32_t file_size = 0;
  uint64_t content_hash = 0;  // computed lazily (FNV-1a 64-bit)
  bool has_hash = false;
  std::filesystem::path full_path;
};

struct ContextInfo {
  bool in_stage = false;
  int chapter = 0;  // 1..11 when in stage
  bool is_boss = false;
  bool is_jingle = false;

  bool SameSlot(const ContextInfo& o) const {
    return in_stage == o.in_stage && chapter == o.chapter && is_boss == o.is_boss;
  }
};

struct RemoteStateMsg {
  uint32_t src_vip = 0;
  uint64_t action_id = 0;
  uint8_t kind = 0;
  bool paused = false;
  uint32_t pos_ms = 0;
  uint32_t file_size = 0;
  uint64_t track_hash = 0;
  std::string sender_name;
  std::string track_id;      // cue_name (builtin) or ext ".mp3" (custom)
  std::string display_name;
  std::string room_code;     // optional trailing room code for room-bound sync
  SteadyClock::time_point recv_time{};
};

struct SharedDownload {
  bool active = false;
  bool ready_to_finalize = false;
  uint32_t src_vip = 0;
  uint64_t action_id = 0;
  uint64_t track_hash = 0;
  uint32_t file_size = 0;
  uint32_t sender_pos_ms = 0;
  bool sender_paused = false;
  SteadyClock::time_point sender_pos_anchor{};  // time when sender_pos_ms was valid (RTT/2 compensated)
  std::string ext;
  std::string display_name;
  std::string sender_name;
  uint32_t num_chunks = 0;
  uint32_t chunks_received = 0;
  std::vector<uint8_t> bitmap;
  std::vector<uint8_t> bytes;
  SteadyClock::time_point started_at{};
  SteadyClock::time_point last_progress_at{};
  SteadyClock::time_point last_req_at{};
  uint32_t in_flight_remaining = 0;
};

enum class AudioCmdKind {
  kPlayFile,
  kStop,
  kSetPaused,
  kSeek,
  kSetVolume,
  kSetLooping,
  kFinalizeSyncDl,
  kFinalizeSaveDl,
  kFinalizePrefetch,
};

struct AudioCmd {
  AudioCmdKind kind = AudioCmdKind::kStop;
  uint64_t play_gen = 0;
  std::filesystem::path path;
  std::string display_name;
  std::string ext;
  std::string sender_name;
  uint64_t track_hash = 0;
  uint32_t file_size = 0;
  uint32_t anchor_pos_ms = 0;
  SteadyClock::time_point anchor_time{};
  float float_arg = 0.0f;
  bool bool_arg = false;
  bool bool_arg2 = false;
  bool bool_arg3 = false;
  std::vector<uint8_t> raw_bytes;
};

struct ServeChunkJob {
  uint32_t dst_vip = 0;
  uint64_t track_hash = 0;
  uint32_t file_size = 0;
  uint32_t chunk_index = 0;
};

struct PeerCatalogTrack {
  uint16_t track_idx = 0;
  uint32_t file_size = 0;
  std::string ext;
  std::string display_name;
};

struct PeerCatalog {
  uint32_t vip = 0;
  std::string sender_name;
  uint32_t catalog_gen = 0;
  uint16_t total_pages = 0;
  std::vector<uint8_t> page_mask;
  std::vector<PeerCatalogTrack> tracks;
  SteadyClock::time_point updated_at{};
};

struct PendingFileReq {
  uint32_t src_vip = 0;
  uint16_t track_idx = 0;
  uint32_t expected_size = 0;
};

struct RemoteCustomOffer {
  bool valid = false;
  uint32_t src_vip = 0;
  uint64_t track_hash = 0;
  uint32_t file_size = 0;
  std::string ext;
  std::string display_name;
  std::string sender_name;
};

struct SaveQueueItem {
  uint32_t src_vip = 0;
  uint16_t track_idx = 0;
  uint32_t file_size = 0;
  uint64_t track_hash = 0;  // 0 => send kMsgFileReq first; non-zero => chunk download directly
  std::string ext;
  std::string display_name;
  std::string sender_name;
};

struct SaveDownload {
  bool active = false;
  bool waiting_meta = false;
  bool ready_to_finalize = false;
  uint32_t src_vip = 0;
  uint16_t track_idx = 0;
  uint64_t track_hash = 0;
  uint32_t file_size = 0;
  std::string ext;
  std::string display_name;
  std::string sender_name;
  uint32_t num_chunks = 0;
  uint32_t chunks_received = 0;
  std::vector<uint8_t> bitmap;
  std::vector<uint8_t> bytes;
  SteadyClock::time_point started_at{};
  SteadyClock::time_point last_progress_at{};
  SteadyClock::time_point last_req_at{};
  uint32_t in_flight_remaining = 0;
};

struct State {
  std::mutex mutex;
  bool initialized = false;
  bool net_listening = false;
  std::filesystem::path config_path;
  std::filesystem::path music_dir;
  std::filesystem::path cache_dir;

  // Persisted settings
  PlayMode play_mode = PlayMode::kDefaultAndOverrides;
  int custom_volume = 75;
  // After a custom song ends: false = play the next one (in order, or random with `shuffle`),
  // true = repeat it. Songs set by a Stage/Boss override or "Lock Selected" always repeat.
  bool repeat_one = false;
  bool shuffle = false;  // Next / Prev / end of song pick a random song (shuffle pool)
  int mini_player_mode = 2;  // MiniPlayerMode
  bool lobby_sync = false;          // Opt-in Lobby Jukebox Sync (OFF by default)
  bool lobby_share_custom = true;   // Receive/stream friends' custom songs when opted in
  std::string locked_spec;
  std::string menu_override;
  std::string global_boss_override;
  std::array<std::string, kNumChapters> ch_stage_overrides{};
  std::array<std::string, kNumChapters> ch_boss_overrides{};
  std::unordered_set<std::string> shuffle_excluded;  // "custom:<rel_key>" or "builtin:<cue>"
  // Shuffle plays every song once before any repeats: songs played this round (same keys).
  std::unordered_set<std::string> shuffle_played;
  // Player source (mini player / F6 buttons): 0 custom music/, 1 HoD + DLC soundtrack, 2 both.
  int music_source = 0;
  // HoD songs loop inside the game's own player; the jukebox moves on after this many seconds
  // (0 = keep looping). Only for songs the player picked (not overrides, Lock or a DJ's pick).
  int builtin_song_sec = 180;
  SteadyClock::time_point builtin_next_at{};

  // Discovered catalogs
  std::vector<CustomTrack> custom_tracks;
  std::vector<BuiltinTrack> builtin_tracks;
  size_t last_harvested_bgm_count = 0;

  // Native custom audio state (miniaudio runs EXCLUSIVELY on our dedicated native host worker thread!)
  std::thread worker_thread;
  std::condition_variable worker_cv;
  bool worker_running = false;
  bool worker_stop = false;
  std::deque<AudioCmd> audio_cmds;
  uint64_t play_gen = 0;

  bool ma_sound_loaded = false;
  float cached_cursor_sec = 0.0f;
  float cached_length_sec = 0.0f;
  SteadyClock::time_point cached_cursor_at{};
  bool worker_track_ended = false;

  bool custom_playing = false;
  bool custom_paused = false;
  int active_custom_index = -1;       // >= 0 when playing from local music/
  std::string active_custom_key;
  std::string active_custom_display;  // display name for both local and cached shared tracks
  std::string active_custom_ext;
  std::filesystem::path active_custom_path;
  bool active_custom_is_shared_cache = false;
  std::string shared_from_sender;     // e.g. "Dennis" when synced from a lobby peer

  // Built-in HoD track playback state
  ActiveSource active_source = ActiveSource::kGameDefault;
  std::string active_builtin_cue;
  int pending_builtin_switch_idx = -1;
  bool pending_stop_builtin_preview = false;
  bool pending_restore_game_music = false;

  // Menu built-in preview state machine
  MenuPreviewState preview_state = MenuPreviewState::kIdle;
  int preview_target_idx = -1;
  int32_t preview_cue_handle = -1;
  int preview_stop_wait_frames = 0;

  // XACT volume mute tracking
  std::atomic<bool> want_mute_music{false};
  std::atomic<bool> want_mute_system_bgm{false};
  bool applied_mute_music = false;
  bool applied_mute_system_bgm = false;

  // Live context tracking
  ContextInfo current_ctx{};
  bool have_ctx = false;
  bool force_reapply_context = false;
  std::string game_native_now_playing;

  // Room-Tied Lobby Jukebox Sync & P2P Custom Track Sharing state
  std::string active_room_code;
  bool room_is_host = false;
  bool we_are_dj = false;
  uint32_t room_dj_vip = 0;
  uint64_t current_action_id = 0;
  uint64_t last_applied_action_id = 0;
  std::string last_dj_summary;
  bool has_sync_lock = false;
  int last_drift_ms = 0;
  bool pending_broadcast_state = false;
  bool pending_send_hello = false;
  int hello_retries_left = 0;
  SteadyClock::time_point next_hello_retry_at{};
  int last_reachable_peers = 0;
  std::unordered_set<uint32_t> known_peer_vips;
  std::deque<std::pair<uint32_t, SteadyClock::time_point>> delayed_state_unicasts;
  uint32_t pending_reply_hello_vip = 0;
  SteadyClock::time_point last_heartbeat_at{};
  SteadyClock::time_point last_serve_tick_at{};

  // Active file bytes cached in RAM while we are DJ serving a custom track (<= 25 MB)
  uint64_t serving_hash = 0;
  uint32_t serving_size = 0;
  std::string serving_ext;
  std::string serving_display;
  std::vector<uint8_t> serving_bytes;

  // Separate serving buffer for on-demand Lobby Songs downloads (never disrupts live DJ stream!)
  uint64_t dl_serve_hash = 0;
  uint32_t dl_serve_size = 0;
  std::vector<uint8_t> dl_serve_bytes;
  std::deque<ServeChunkJob> serve_queue;

  // P2P Lobby Song Catalog & Save-to-music/ downloader
  uint32_t local_catalog_gen = 1;
  bool pending_req_catalogs = false;
  std::deque<uint32_t> pending_catalog_reply_vips;
  std::deque<PendingFileReq> pending_file_reqs;
  std::unordered_map<uint32_t, PeerCatalog> peer_catalogs;
  RemoteCustomOffer last_remote_custom_offer{};
  SaveDownload save_dl{};
  std::deque<SaveQueueItem> save_queue;

  // Incoming remote state (processed safely on game thread inside sub_825994D0)
  bool has_pending_remote_state = false;
  RemoteStateMsg pending_remote_state{};

  // Active P2P download from a peer
  SharedDownload dl{};
  uint64_t finalizing_hash = 0;
  uint32_t finalizing_size = 0;

  // Live mid-stage Host QoL rules broadcast state (port 47659 kMsgHostRules)
  std::vector<uint8_t> last_sent_host_rules;
  SteadyClock::time_point last_host_rules_sent_at{};
  bool has_pending_host_rules = false;
  std::vector<uint8_t> pending_host_rules_payload;
  std::string pending_host_rules_name;

  // Cached file count for UI display
  int cached_shared_count = 0;

  // Early download of the DJ's next song (kMsgNextHint).
  // DJ side: the song queued to play next, its bytes served to guests that ask for them.
  int queued_next_idx = -1;
  int queued_next_builtin = -1;     // the queued next song is a HoD song (nothing to advertise)
  uint64_t queued_for_gen = 0;      // play_gen the queue was picked for (0 = pick again)
  bool queued_shuffle = false;      // shuffle setting the queue was picked with
  uint64_t pf_serve_hash = 0;
  uint32_t pf_serve_size = 0;
  std::string pf_serve_ext;
  std::string pf_serve_display;
  std::vector<uint8_t> pf_serve_bytes;
  SteadyClock::time_point last_hint_at{};
  // Guest side: the newest hint, and the background download into jukebox_cache/.
  bool has_pending_hint = false;
  RemoteCustomOffer pending_hint{};
  uint64_t last_hint_hash = 0;      // already handled (cached, local, or downloading)
  SharedDownload pf{};
  SteadyClock::time_point last_foreign_hint_at{};  // another player advertised a next song
  // Downloads a song change cut off keep going in the background into jukebox_cache/.
  std::deque<SharedDownload> bg;
  // Sender side: songs streamed recently, kept so those background downloads can finish.
  struct RecentServe {
    uint64_t hash = 0;
    uint32_t size = 0;
    std::vector<uint8_t> bytes;
  };
  std::deque<RecentServe> recent_serve;
  // Song-end handback: a guest DJ playing someone else's song asks its owner for the next one.
  uint64_t song_owner_hash = 0;     // song the owner below first shared with us
  uint32_t song_owner_vip = 0;
  uint64_t ended_req_action = 0;    // guest: asked at this action id (0 = not waiting)
  SteadyClock::time_point ended_req_at{};
  bool pending_end_req_send = false;
  bool has_pending_end_req = false; // owner: a guest's request to handle on the game thread
  uint64_t pending_end_req_hash = 0;
  uint32_t pending_end_req_vip = 0;
  uint64_t end_hold_gen = 0;        // owner: own song ended while a guest is DJ; wait for its request
  SteadyClock::time_point end_hold_until{};
  int queued_after_idx = -1;        // song the queued next was picked after

  // Mini player + transport
  bool active_is_pinned = false;    // current custom song came from an override / lock (loops)
  bool next_play_pinned = false;    // set around ApplyTrackSpecLocked's play call
  bool navigating_back = false;     // Prev is replaying history: don't push it again
  std::deque<int> custom_history;   // previously played local song indices (Prev in shuffle)
  SteadyClock::time_point poked_at{};  // last song change / transport action (pop-up mode)
  std::atomic<bool> menu_open{false};   // F6 open: the mini player always shows
  std::atomic<bool> mouse_mode{false};  // Numpad +: the mouse is handed to the mini player

  // RNG for shuffle & action IDs
  std::mt19937_64 rng{std::random_device{}()};
};

State& S() {
  static State state;
  return state;
}

// ---- Wire Helpers (Big-Endian) -------------------------------------------------

class PktWriter {
 public:
  void u8(uint8_t v) { buf_.push_back(v); }
  void u16(uint16_t v) {
    u8(static_cast<uint8_t>(v >> 8));
    u8(static_cast<uint8_t>(v));
  }
  void u32(uint32_t v) {
    u16(static_cast<uint16_t>(v >> 16));
    u16(static_cast<uint16_t>(v));
  }
  void u64(uint64_t v) {
    u32(static_cast<uint32_t>(v >> 32));
    u32(static_cast<uint32_t>(v));
  }
  void bytes(const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    buf_.insert(buf_.end(), b, b + n);
  }
  void str(std::string_view s, size_t max_len) {
    const size_t n = std::min(s.size(), max_len);
    u8(static_cast<uint8_t>(n));
    if (n > 0) bytes(s.data(), n);
  }
  std::vector<uint8_t> take() { return std::move(buf_); }

 private:
  std::vector<uint8_t> buf_;
};

class PktReader {
 public:
  PktReader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
  bool ok() const { return ok_; }
  size_t remaining() const { return (ok_ && pos_ <= n_) ? (n_ - pos_) : 0u; }
  uint8_t u8() { return need(1) ? p_[pos_++] : 0; }
  uint16_t u16() {
    uint16_t hi = u8();
    return static_cast<uint16_t>((hi << 8) | u8());
  }
  uint32_t u32() {
    uint32_t hi = u16();
    return (hi << 16) | u16();
  }
  uint64_t u64() {
    uint64_t hi = u32();
    return (hi << 32) | u32();
  }
  std::string str() {
    const size_t len = u8();
    if (!need(len)) return {};
    std::string out(reinterpret_cast<const char*>(p_ + pos_), len);
    pos_ += len;
    return out;
  }
  bool read_bytes(void* dst, size_t len) {
    if (!need(len)) return false;
    std::memcpy(dst, p_ + pos_, len);
    pos_ += len;
    return true;
  }

 private:
  bool need(size_t n) {
    if (!ok_ || pos_ + n > n_) {
      ok_ = false;
      return false;
    }
    return true;
  }
  const uint8_t* p_;
  size_t n_;
  size_t pos_ = 0;
  bool ok_ = true;
};

uint64_t Fnv1a64(const uint8_t* data, size_t len) {
  uint64_t h = 14695981039346656037ull;
  for (size_t i = 0; i < len; ++i) {
    h ^= static_cast<uint64_t>(data[i]);
    h *= 1099511628211ull;
  }
  return h ? h : 1ull;
}

bool ReadWholeFileCapped(const std::filesystem::path& p, uint32_t max_bytes,
                         std::vector<uint8_t>* out) {
  if (!out) return false;
  std::error_code ec;
  const auto sz = std::filesystem::file_size(p, ec);
  if (ec || sz == 0 || sz > max_bytes) return false;
  std::ifstream in(p, std::ios::binary);
  if (!in) return false;
  out->resize(static_cast<size_t>(sz));
  in.read(reinterpret_cast<char*>(out->data()), static_cast<std::streamsize>(sz));
  return static_cast<uint64_t>(in.gcount()) == sz;
}

std::string ToLowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool ContainsCaseInsensitive(std::string_view hay, std::string_view needle) {
  if (needle.empty()) return true;
  const std::string h = ToLowerAscii(hay);
  const std::string n = ToLowerAscii(needle);
  return h.find(n) != std::string::npos;
}

std::string PathToUtf8(const std::filesystem::path& p) {
  try {
    auto u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
  } catch (...) {
    return {};
  }
}

bool IsAllowedExtString(std::string_view ext) {
  return ext == ".mp3" || ext == ".wav" || ext == ".flac" || ext == ".ogg";
}

bool IsSupportedAudioExt(const std::filesystem::path& p) {
  return IsAllowedExtString(ToLowerAscii(PathToUtf8(p.extension())));
}

std::string SanitizeAsciiTitle(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char c : raw) {
    if (c >= 0x20 && c < 0x7F) {
      out.push_back(static_cast<char>(c));
    } else if (c == '\t') {
      out.push_back(' ');
    }
  }
  while (!out.empty() && out.front() == ' ') out.erase(out.begin());
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::string SanitizeFilenameStem(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char c : raw) {
    if (std::isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '(' || c == ')') {
      out.push_back(static_cast<char>(c));
    } else if (c == '/' || c == '\\') {
      out.push_back('_');
    }
  }
  while (!out.empty() && (out.front() == ' ' || out.front() == '.')) out.erase(out.begin());
  while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
  if (out.empty()) out = "Shared_Track";
  if (out.size() > 64) out.resize(64);
  return out;
}

std::filesystem::path CacheFilePathFor(const std::filesystem::path& cache_dir, uint64_t hash,
                                       uint32_t size, std::string_view ext) {
  char name[64];
  std::snprintf(name, sizeof(name), "%016llx_%u", static_cast<unsigned long long>(hash), size);
  std::string s(name);
  s += IsAllowedExtString(ext) ? ext : std::string_view(".mp3");
  return cache_dir / s;
}

void PruneSharedCacheLocked(State& s) {
  if (s.cache_dir.empty()) return;
  std::error_code ec;
  if (!std::filesystem::is_directory(s.cache_dir, ec)) {
    s.cached_shared_count = 0;
    return;
  }
  struct Entry {
    std::filesystem::path path;
    uint64_t size;
    std::filesystem::file_time_type mtime;
  };
  std::vector<Entry> items;
  uint64_t total = 0;
  for (const auto& de : std::filesystem::directory_iterator(s.cache_dir, ec)) {
    if (!de.is_regular_file(ec)) continue;
    const uint64_t sz = de.file_size(ec);
    const auto mt = de.last_write_time(ec);
    total += sz;
    items.push_back({de.path(), sz, mt});
  }
  if (total > kMaxCacheTotalBytes) {
    std::sort(items.begin(), items.end(),
              [](const Entry& a, const Entry& b) { return a.mtime < b.mtime; });
    for (const auto& it : items) {
      if (total <= kMaxCacheTotalBytes) break;
      if (it.path == s.active_custom_path) continue;
      if (std::filesystem::remove(it.path, ec)) {
        total = (total > it.size) ? (total - it.size) : 0;
      }
    }
  }
  int cnt = 0;
  for (const auto& de : std::filesystem::directory_iterator(s.cache_dir, ec)) {
    if (de.is_regular_file(ec)) ++cnt;
  }
  s.cached_shared_count = cnt;
}

// Clean fallback English titles if BgmEntry+8 is empty or non-ASCII.
const char* FallbackTitleForCue(std::string_view cue) {
  static const std::unordered_map<std::string_view, const char*> kMap = {
      {"BGM_1_1", "Ruined Castle Corridor (Ch.1)"},
      {"BGM_1_2", "Gaze Up at the Darkness (Ch.1)"},
      {"BGM_1_3", "Phantom of Fear (Ch.1)"},
      {"BGM_1_B1", "Piercing Silence (Boss)"},
      {"BGM_1_B2", "Dance of Illusions (Dracula)"},
      {"BGM_2_1", "Jail of Jewel (Ch.2)"},
      {"BGM_2_2", "Pitch Black Intrusion (Ch.2)"},
      {"BGM_2_3", "Ebony Wings (Ch.2)"},
      {"BGM_2_B1", "Heart of Fire (Boss)"},
      {"BGM_2_B2", "Crimson Blood (Boss)"},
      {"BGM_3_1", "Into the Dark Night (Ch.3)"},
      {"BGM_3_2", "Invitation of a Crazed Moon (Ch.4)"},
      {"BGM_3_3", "Victorian Fear (Ch.5)"},
      {"BGM_3_B1", "Piercing Battle Fury (Boss)"},
      {"BGM_3_B2", "Esquisse of Violence (Brauner)"},
      {"BGM_3_B3", "Dance of Death (Death)"},
      {"BGM_3_B4", "Illusionary Dance (Dracula Final)"},
      {"BGM_DLC01_01", "Hail from the Past (Ch.7)"},
      {"BGM_DLC01_02", "The Hidden Curse (Ch.7 Boss)"},
      {"BGM_DLC01_03", "Dracula's Castle (Ch.8)"},
      {"BGM_DLC01_04", "Death Ballad (Ch.8 Boss)"},
      {"BGM_DLC01_05", "Vampire Killer (BGM Pack 1)"},
      {"BGM_DLC01_06", "Nothing to Lose (BGM Pack 1)"},
      {"BGM_DLC01_07", "Bloody Tears (BGM Pack 1)"},
      {"BGM_DLC01_08", "Simon's Theme (BGM Pack 1)"},
      {"BGM_DLC01_09", "Divine Bloodlines (BGM Pack 1)"},
      {"BGM_DLC01_10", "Wicked Child (Ch.10)"},
      {"BGM_DLC01_11", "Poison Mind / Black Night (Ch.10 Boss)"},
      {"BGM_DLC02_02", "Vampire Killer 8-bit (Ch.10)"},
      {"BGM_DLC02_03", "Stalker 8-bit (Ch.10)"},
      {"BGM_DLC02_04", "Wicked Child 8-bit (Ch.10)"},
      {"BGM_DLC02_05", "Walking on the Edge 8-bit (Ch.10)"},
      {"BGM_DLC02_06", "Heart of Fire 8-bit (Ch.10)"},
      {"BGM_DLC02_07", "Out of Time 8-bit (Ch.10)"},
      {"BGM_DLC02_08", "Nothing to Lose 8-bit (Ch.10)"},
      {"BGM_DLC02_09", "Poison Mind 8-bit (Ch.10)"},
      {"BGM_DLC02_10", "Black Night 8-bit (Ch.10)"},
      {"BGM_DLC3_01", "Beginning (Music Pack 2)"},
      {"BGM_DLC3_02", "Aquarius (Music Pack 2)"},
      {"BGM_DLC3_03", "Slash (Music Pack 2)"},
      {"BGM_DLC3_04", "Twilight Stigmata (Music Pack 2)"},
      {"BGM_DLC3_05", "Tragic Prince (Music Pack 2)"},
      {"BGM_DLC04_01", "Go! Getsu Fuma (Ch.11)"},
      {"BGM_DLC04_02", "Ryukotsuki (Ch.11 Boss)"},
  };
  auto it = kMap.find(cue);
  return (it != kMap.end()) ? it->second : nullptr;
}

std::string EscapeTomlString(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 4);
  for (char c : s) {
    if (c == '\\') {
      out += "\\\\";
    } else if (c == '"') {
      out += "\\\"";
    } else if (c == '\n' || c == '\r') {
      out += ' ';
    } else {
      out.push_back(c);
    }
  }
  return out;
}

void SaveConfigLocked(const State& s) {
  if (s.config_path.empty()) return;
  std::ostringstream out;
  out << "# HarmonyRecomp Expansion Mod - Local Jukebox Settings\n";
  out << "play_mode = " << static_cast<int>(s.play_mode) << "\n";
  out << "custom_volume = " << s.custom_volume << "\n";
  out << "repeat_one = " << (s.repeat_one ? "true" : "false") << "\n";
  out << "shuffle = " << (s.shuffle ? "true" : "false") << "\n";
  out << "music_source = " << s.music_source << "\n";
  out << "builtin_song_sec = " << s.builtin_song_sec << "\n";
  out << "mini_player = " << s.mini_player_mode << "\n";
  out << "lobby_sync = " << (s.lobby_sync ? "true" : "false") << "\n";
  out << "lobby_share_custom = " << (s.lobby_share_custom ? "true" : "false") << "\n";
  out << "locked_spec = \"" << EscapeTomlString(s.locked_spec) << "\"\n";
  out << "menu_override = \"" << EscapeTomlString(s.menu_override) << "\"\n";
  out << "global_boss_override = \"" << EscapeTomlString(s.global_boss_override) << "\"\n";
  for (int i = 0; i < kNumChapters; ++i) {
    if (!s.ch_stage_overrides[i].empty()) {
      out << "ch" << (i + 1) << "_stage = \"" << EscapeTomlString(s.ch_stage_overrides[i])
          << "\"\n";
    }
    if (!s.ch_boss_overrides[i].empty()) {
      out << "ch" << (i + 1) << "_boss = \"" << EscapeTomlString(s.ch_boss_overrides[i])
          << "\"\n";
    }
  }
  if (!s.shuffle_excluded.empty()) {
    std::vector<std::string> sorted_ex(s.shuffle_excluded.begin(), s.shuffle_excluded.end());
    std::sort(sorted_ex.begin(), sorted_ex.end());
    out << "shuffle_excluded = [\n";
    for (const auto& k : sorted_ex) {
      out << "  \"" << EscapeTomlString(k) << "\",\n";
    }
    out << "]\n";
  }
  if (!harmony::safe_file::Write(s.config_path, out.str())) {
    REXLOG_WARN("[jukebox] could not write {}", PathToUtf8(s.config_path));
  }
}

void LoadConfigLocked(State& s) {
  std::error_code ec;
  if (s.config_path.empty() || !std::filesystem::exists(s.config_path, ec)) return;
  try {
    std::ifstream in(s.config_path, std::ios::binary);
    if (!in) return;
    auto tbl = toml::parse(in, PathToUtf8(s.config_path));
    if (auto v = tbl["play_mode"].value<int64_t>()) {
      s.play_mode = static_cast<PlayMode>(std::clamp<int64_t>(*v, 0, 4));
    }
    if (auto v = tbl["custom_volume"].value<int64_t>()) {
      s.custom_volume = static_cast<int>(std::clamp<int64_t>(*v, 0, 100));
    }
    // loop_single_custom (before v3.2) defaulted to true, which made every song loop forever;
    // it is not carried over: songs now move on unless "Repeat song" is on.
    if (auto v = tbl["repeat_one"].value<bool>()) s.repeat_one = *v;
    if (auto v = tbl["shuffle"].value<bool>()) s.shuffle = *v;
    if (auto v = tbl["music_source"].value<int64_t>()) {
      s.music_source = static_cast<int>(std::clamp<int64_t>(*v, 0, 2));
    }
    if (auto v = tbl["builtin_song_sec"].value<int64_t>()) {
      s.builtin_song_sec = static_cast<int>(std::clamp<int64_t>(*v, 0, 900));
    }
    if (auto v = tbl["mini_player"].value<int64_t>()) {
      s.mini_player_mode = static_cast<int>(std::clamp<int64_t>(*v, 0, 3));
    }
    if (auto v = tbl["lobby_sync"].value<bool>()) s.lobby_sync = *v;
    if (auto v = tbl["lobby_share_custom"].value<bool>()) s.lobby_share_custom = *v;
    if (auto v = tbl["locked_spec"].value<std::string>()) s.locked_spec = *v;
    if (auto v = tbl["menu_override"].value<std::string>()) s.menu_override = *v;
    if (auto v = tbl["global_boss_override"].value<std::string>()) s.global_boss_override = *v;
    for (int i = 0; i < kNumChapters; ++i) {
      const std::string sk = "ch" + std::to_string(i + 1) + "_stage";
      const std::string bk = "ch" + std::to_string(i + 1) + "_boss";
      if (auto v = tbl[sk].value<std::string>()) s.ch_stage_overrides[i] = *v;
      if (auto v = tbl[bk].value<std::string>()) s.ch_boss_overrides[i] = *v;
    }
    s.shuffle_excluded.clear();
    if (auto* arr = tbl["shuffle_excluded"].as_array()) {
      for (const auto& elem : *arr) {
        if (auto k = elem.value<std::string>(); k && !k->empty()) {
          s.shuffle_excluded.insert(*k);
        }
      }
    }
  } catch (const std::exception& err) {
    REXLOG_WARN("[jukebox] failed to parse {}: {}", PathToUtf8(s.config_path), err.what());
  }
}

void EnsureMusicFolderReadme(const std::filesystem::path& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) return;
  const auto readme = dir / "README_MUSIC.txt";
  if (std::filesystem::exists(readme, ec)) return;
  std::ofstream out(readme, std::ios::trunc);
  if (!out) return;
  out << "Castlevania: Harmony of Despair - Custom Jukebox Music Folder\n"
      << "=============================================================\n\n"
      << "Drop any .mp3, .wav, .flac, or .ogg files into this folder (subfolders work too!).\n"
      << "Then open F6 -> Jukebox in-game and click Rescan.\n\n"
      << "Features:\n"
      << "  - Auto-mutes game BGM while your custom music plays (SFX & character voices stay ON!)\n"
      << "  - Play, pause, seek, shuffle, or assign custom songs per Chapter / Boss / Menu\n"
      << "  - Opt into 'Sync Jukebox with Lobby' in F6 -> Jukebox to DJ for your friends and\n"
      << "    automatically share/hear each other's custom songs P2P (files up to 25 MB)!\n"
      << "  - Press F10 anytime to skip to the next track\n";
}

void ScanMusicFolderLocked(State& s) {
  s.custom_tracks.clear();
  if (s.music_dir.empty()) return;
  std::error_code ec;
  if (!std::filesystem::is_directory(s.music_dir, ec)) return;

  for (auto it = std::filesystem::recursive_directory_iterator(
           s.music_dir, std::filesystem::directory_options::skip_permission_denied, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    try {
      if (!it->is_regular_file(ec) || ec) continue;
      const auto& p = it->path();
      if (!IsSupportedAudioExt(p)) continue;
      auto rel = std::filesystem::relative(p, s.music_dir, ec);
      if (ec) continue;
      const auto fsz = it->file_size(ec);
      if (ec || fsz == 0) continue;

      std::string rel_utf8 = PathToUtf8(rel);
      if (rel_utf8.empty()) continue;
      std::filesystem::path rel_no_ext = rel;
      rel_no_ext.replace_extension();
      std::string disp = PathToUtf8(rel_no_ext);
      if (disp.empty()) disp = rel_utf8;

      CustomTrack ct;
      ct.rel_key = std::move(rel_utf8);
      ct.display_name = std::move(disp);
      ct.ext = ToLowerAscii(PathToUtf8(p.extension()));
      ct.file_size = (fsz <= 0xFFFFFFFFull) ? static_cast<uint32_t>(fsz) : 0xFFFFFFFFu;
      ct.full_path = p;
      s.custom_tracks.push_back(std::move(ct));
    } catch (...) {
      continue;
    }
  }

  std::sort(s.custom_tracks.begin(), s.custom_tracks.end(),
            [](const CustomTrack& a, const CustomTrack& b) {
              return ToLowerAscii(a.rel_key) < ToLowerAscii(b.rel_key);
            });

  s.active_custom_index = -1;
  if (!s.active_custom_key.empty()) {
    for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) {
      if (s.custom_tracks[i].rel_key == s.active_custom_key) {
        s.active_custom_index = i;
        break;
      }
    }
  }
  ++s.local_catalog_gen;
}

std::filesystem::path PickUniqueMusicDestPath(const std::filesystem::path& music_dir,
                                              std::string_view display_name, std::string_view ext,
                                              uint32_t file_size, uint64_t content_hash,
                                              bool* out_already_identical = nullptr) {
  if (out_already_identical) *out_already_identical = false;
  const std::string stem = SanitizeFilenameStem(display_name);
  const std::string safe_ext = IsAllowedExtString(ext) ? std::string(ext) : std::string(".mp3");
  std::error_code ec;

  for (int suffix = 1; suffix <= 99; ++suffix) {
    const std::string fname =
        (suffix == 1) ? (stem + safe_ext) : (stem + " (" + std::to_string(suffix) + ")" + safe_ext);
    const auto cand = music_dir / fname;
    if (!std::filesystem::exists(cand, ec)) {
      return cand;
    }
    if (file_size > 0u && std::filesystem::file_size(cand, ec) == file_size) {
      if (content_hash == 0u) {
        if (out_already_identical) *out_already_identical = true;
        return cand;
      }
      std::vector<uint8_t> tmp;
      if (ReadWholeFileCapped(cand, kMaxSharedFileBytes, &tmp) &&
          Fnv1a64(tmp.data(), tmp.size()) == content_hash) {
        if (out_already_identical) *out_already_identical = true;
        return cand;
      }
    }
  }
  return music_dir / (stem + "_" + std::to_string(file_size) + safe_ext);
}

bool SaveBytesToMusicFolderLocked(State& s, const uint8_t* data, size_t size, uint64_t hash,
                                  std::string_view display_name, std::string_view ext,
                                  std::string* out_saved_name) {
  if (!data || size == 0 || s.music_dir.empty()) return false;
  std::error_code ec;
  std::filesystem::create_directories(s.music_dir, ec);
  bool identical = false;
  const auto dst = PickUniqueMusicDestPath(s.music_dir, display_name, ext,
                                           static_cast<uint32_t>(size), hash, &identical);
  if (!identical) {
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out.good()) return false;
  }
  if (out_saved_name) *out_saved_name = PathToUtf8(dst.filename());
  ScanMusicFolderLocked(s);
  return true;
}

bool SaveCachedFileToMusicFolderLocked(State& s, const std::filesystem::path& src_path,
                                       std::string_view display_name, std::string_view ext,
                                       std::string* out_saved_name) {
  std::vector<uint8_t> data;
  if (!ReadWholeFileCapped(src_path, kMaxSharedFileBytes, &data)) return false;
  const uint64_t h = Fnv1a64(data.data(), data.size());
  if (!SaveBytesToMusicFolderLocked(s, data.data(), data.size(), h, display_name, ext,
                                    out_saved_name)) {
    return false;
  }
  if (src_path == s.active_custom_path) {
    s.active_custom_is_shared_cache = false;
  }
  return true;
}

bool HasLocalMatchingTrackLocked(const State& s, std::string_view display_name,
                                 std::string_view ext, uint32_t file_size) {
  const std::string want_stem = ToLowerAscii(SanitizeFilenameStem(display_name));
  const std::string want_ext = ToLowerAscii(ext);
  for (const auto& ct : s.custom_tracks) {
    if (ct.file_size != file_size) continue;
    if (ct.ext != want_ext) continue;
    const std::string have_stem = ToLowerAscii(SanitizeFilenameStem(ct.display_name));
    if (have_stem == want_stem) return true;
  }
  return false;
}

bool IsTrackDownloadingOrQueuedLocked(const State& s, uint32_t vip, uint16_t track_idx,
                                      uint32_t file_size, bool* out_is_active = nullptr) {
  if (out_is_active) *out_is_active = false;
  if (s.save_dl.active && s.save_dl.src_vip == vip && s.save_dl.track_idx == track_idx &&
      s.save_dl.file_size == file_size) {
    if (out_is_active) *out_is_active = true;
    return true;
  }
  for (const auto& q : s.save_queue) {
    if (q.src_vip == vip && q.track_idx == track_idx && q.file_size == file_size) return true;
  }
  return false;
}

// Exact native-sample-rate seek helper (MUST only be called from AudioWorkerMain!).
// Fixes the 48kHz/96kHz WASAPI vs 44.1kHz MP3 seek drift bug and clamps inside EOF.
void SeekSoundToSecondsWorker(ma_sound* snd, float target_sec) {
  if (!snd || !std::isfinite(target_sec) || target_sec < 0.0f) return;
  float len_sec = 0.0f;
  ma_sound_get_length_in_seconds(snd, &len_sec);
  if (len_sec > 0.5f) {
    target_sec = std::fmod(target_sec, len_sec);
    if (target_sec < 0.0f) target_sec += len_sec;
  }
  ma_uint32 snd_sr = 0;
  if (ma_sound_get_data_format(snd, nullptr, nullptr, &snd_sr, nullptr, 0) == MA_SUCCESS &&
      snd_sr > 0) {
    ma_uint64 target_frame =
        static_cast<ma_uint64>(static_cast<double>(target_sec) * static_cast<double>(snd_sr));
    ma_uint64 total_frames = 0;
    if (ma_sound_get_length_in_pcm_frames(snd, &total_frames) == MA_SUCCESS && total_frames > 0) {
      if (target_frame >= total_frames) target_frame = target_frame % total_frames;
    }
    ma_sound_seek_to_pcm_frame(snd, target_frame);
  }
}

void PushAudioCmdLocked(State& s, AudioCmd cmd) {
  s.audio_cmds.push_back(std::move(cmd));
  s.worker_cv.notify_one();
}

// A synced song ended here: start it again until the DJ changes the music.
void LoopSyncedSongLocked(State& s) {
  AudioCmd seek_cmd;
  seek_cmd.kind = AudioCmdKind::kSeek;
  seek_cmd.play_gen = s.play_gen;
  seek_cmd.float_arg = 0.0f;
  PushAudioCmdLocked(s, std::move(seek_cmd));
  AudioCmd play_cmd;
  play_cmd.kind = AudioCmdKind::kSetPaused;
  play_cmd.play_gen = s.play_gen;
  play_cmd.bool_arg = false;
  PushAudioCmdLocked(s, std::move(play_cmd));
  s.cached_cursor_sec = 0.0f;
  s.cached_cursor_at = SteadyClock::now();
}

// Runs EXCLUSIVELY on a dedicated clean native host thread!
// Owns ma_engine & ma_sound single-threaded so neither Xbox 360 guest threads nor the UI
// render thread ever touch WASAPI COM init, dr_mp3 decoders, or multi-megabyte cache I/O.
void AudioWorkerMain() {
  bool eng_ready = false;
  ma_engine eng{};
  bool snd_loaded = false;
  ma_sound snd{};
  uint64_t loaded_gen = 0;

  auto ensure_engine = [&]() -> bool {
    if (eng_ready) return true;
    ma_engine_config cfg = ma_engine_config_init();
    const ma_result res = test_audio::InitEngine(&cfg, &eng, "jukebox");
    if (res != MA_SUCCESS) {
      REXLOG_ERROR("[jukebox] ma_engine_init failed (code={})", static_cast<int>(res));
      return false;
    }
    eng_ready = true;
    REXLOG_INFO("[jukebox] miniaudio WASAPI engine initialized (host audio worker)");
    return true;
  };

  auto unload_sound = [&]() {
    if (snd_loaded) {
      ma_sound_stop(&snd);
      ma_sound_uninit(&snd);
      snd_loaded = false;
    }
    loaded_gen = 0;
  };

  auto open_and_play = [&](const std::filesystem::path& file_path, uint64_t cmd_gen,
                           uint32_t anchor_pos_ms, SteadyClock::time_point anchor_time,
                           bool start_paused, bool should_loop, float vol_0_1,
                           const std::string& display_name, const std::string& sender_name,
                           bool is_shared_cache, const std::string& ext) -> bool {
    // Discard stale load if a newer Play/Stop superseded this command while queued.
    {
      std::lock_guard lock(S().mutex);
      if (cmd_gen != S().play_gen) return false;
    }

    if (!ensure_engine()) {
      std::lock_guard lock(S().mutex);
      if (cmd_gen == S().play_gen) {
        S().ma_sound_loaded = false;
        S().custom_playing = false;
        S().custom_paused = false;
        S().want_mute_music.store(false, std::memory_order_release);
      }
      return false;
    }

    unload_sound();

    const ma_uint32 flags = MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION;
#if defined(_WIN32)
    const ma_result res =
        ma_sound_init_from_file_w(&eng, file_path.wstring().c_str(), flags, nullptr, nullptr, &snd);
#else
    const ma_result res = ma_sound_init_from_file(&eng, PathToUtf8(file_path).c_str(), flags,
                                                  nullptr, nullptr, &snd);
#endif
    if (res != MA_SUCCESS) {
      REXLOG_WARN("[jukebox] failed to open '{}' (code={})", PathToUtf8(file_path),
                  static_cast<int>(res));
      std::lock_guard lock(S().mutex);
      if (cmd_gen == S().play_gen) {
        S().ma_sound_loaded = false;
        S().custom_playing = false;
        S().custom_paused = false;
        S().want_mute_music.store(false, std::memory_order_release);
      }
      return false;
    }

    snd_loaded = true;
    loaded_gen = cmd_gen;
    ma_sound_set_looping(&snd, should_loop ? MA_TRUE : MA_FALSE);
    ma_sound_set_volume(&snd, vol_0_1);

    // Measure exact live elapsed ms RIGHT AFTER decoder init so file-open latency is 100% absorbed!
    float target_sec = 0.0f;
    if (anchor_pos_ms > 0u || anchor_time != SteadyClock::time_point{}) {
      int64_t extra_ms = 0;
      if (!start_paused && anchor_time != SteadyClock::time_point{}) {
        extra_ms = std::max<int64_t>(
            0, std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() -
                                                                     anchor_time)
                   .count());
      }
      target_sec = static_cast<float>(static_cast<int64_t>(anchor_pos_ms) + extra_ms) / 1000.0f;
    }

    float len_sec = 0.0f;
    ma_sound_get_length_in_seconds(&snd, &len_sec);
    if (target_sec > 0.05f) {
      SeekSoundToSecondsWorker(&snd, target_sec);
    }

    if (!start_paused) {
      ma_sound_start(&snd);
    }

    float cur_sec = 0.0f;
    ma_sound_get_cursor_in_seconds(&snd, &cur_sec);
    const auto now_t = SteadyClock::now();

    {
      std::lock_guard lock(S().mutex);
      auto& s = S();
      if (cmd_gen != s.play_gen) {
        // Superseded mid-open; unload cleanly without overwriting newer state.
        unload_sound();
        return false;
      }
      s.ma_sound_loaded = true;
      s.cached_cursor_sec = std::isfinite(cur_sec) ? cur_sec : 0.0f;
      s.cached_length_sec = std::isfinite(len_sec) ? len_sec : 0.0f;
      s.cached_cursor_at = now_t;
      s.worker_track_ended = false;
      s.custom_playing = !start_paused;
      s.custom_paused = start_paused;
      s.active_custom_display = display_name;
      s.active_custom_ext = ext;
      s.active_custom_path = file_path;
      s.active_custom_is_shared_cache = is_shared_cache;
      s.shared_from_sender = sender_name;
      s.active_source = ActiveSource::kCustomFile;
      s.active_builtin_cue.clear();
      s.pending_builtin_switch_idx = -1;
      s.pending_stop_builtin_preview = true;
      s.want_mute_system_bgm.store(false, std::memory_order_release);
      s.want_mute_music.store(!start_paused, std::memory_order_release);
    }
    return true;
  };

  for (;;) {
    std::deque<AudioCmd> batch;
    bool stopping = false;
    {
      std::unique_lock lock(S().mutex);
      S().worker_cv.wait_for(lock, std::chrono::milliseconds(20), [&] {
        return S().worker_stop || !S().audio_cmds.empty();
      });
      stopping = S().worker_stop;
      batch.swap(S().audio_cmds);
    }

    for (auto& cmd : batch) {
      if (stopping) break;
      switch (cmd.kind) {
        case AudioCmdKind::kPlayFile: {
          open_and_play(cmd.path, cmd.play_gen, cmd.anchor_pos_ms, cmd.anchor_time, cmd.bool_arg,
                        cmd.bool_arg2, cmd.float_arg, cmd.display_name, cmd.sender_name,
                        cmd.bool_arg3, cmd.ext);
          break;
        }
        case AudioCmdKind::kStop: {
          unload_sound();
          std::lock_guard lock(S().mutex);
          S().ma_sound_loaded = false;
          S().cached_cursor_sec = 0.0f;
          S().cached_length_sec = 0.0f;
          S().worker_track_ended = false;
          break;
        }
        case AudioCmdKind::kSetPaused: {
          if (snd_loaded && loaded_gen == cmd.play_gen) {
            if (cmd.bool_arg) {
              ma_sound_stop(&snd);
            } else {
              ma_sound_start(&snd);
            }
          }
          break;
        }
        case AudioCmdKind::kSeek: {
          if (snd_loaded && (cmd.play_gen == 0 || loaded_gen == cmd.play_gen)) {
            SeekSoundToSecondsWorker(&snd, cmd.float_arg);
            float cur = 0.0f;
            ma_sound_get_cursor_in_seconds(&snd, &cur);
            std::lock_guard lock(S().mutex);
            // A song that is not set to repeat stops for good once it reaches its end; seeking it
            // back (dragging the time bar to the end and back) left it silent while the player
            // still said PLAYING. Start it again unless it is meant to be paused.
            if (loaded_gen == S().play_gen && S().custom_playing && !S().custom_paused &&
                ma_sound_is_playing(&snd) == MA_FALSE) {
              ma_sound_start(&snd);
            }
            if (cmd.play_gen == 0 || loaded_gen == S().play_gen) {
              S().cached_cursor_sec = std::isfinite(cur) ? cur : cmd.float_arg;
              S().cached_cursor_at = SteadyClock::now();
            }
          }
          break;
        }
        case AudioCmdKind::kSetVolume: {
          if (snd_loaded) {
            ma_sound_set_volume(&snd, cmd.float_arg);
          }
          break;
        }
        case AudioCmdKind::kSetLooping: {
          if (snd_loaded) {
            ma_sound_set_looping(&snd, cmd.bool_arg ? MA_TRUE : MA_FALSE);
          }
          break;
        }
        case AudioCmdKind::kFinalizePrefetch: {
          // The DJ's next song, fetched early: verify and keep it in jukebox_cache/ so the
          // song change finds it there and plays at once.
          const uint64_t actual_hash = Fnv1a64(cmd.raw_bytes.data(), cmd.raw_bytes.size());
          if (actual_hash != cmd.track_hash) {
            REXLOG_WARN("[jukebox] Early download of '{}' hash mismatch", cmd.display_name);
            break;
          }
          std::filesystem::path cache_dir;
          {
            std::lock_guard lock(S().mutex);
            cache_dir = S().cache_dir;
          }
          std::error_code ec;
          std::filesystem::create_directories(cache_dir, ec);
          const auto cache_path = CacheFilePathFor(cache_dir, cmd.track_hash, cmd.file_size, cmd.ext);
          std::filesystem::path tmp_path = cache_path;
          tmp_path += ".tmp";
          bool wrote_ok = false;
          {
            std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
            if (out) {
              out.write(reinterpret_cast<const char*>(cmd.raw_bytes.data()),
                        static_cast<std::streamsize>(cmd.raw_bytes.size()));
              wrote_ok = out.good();
            }
          }
          if (wrote_ok) {
            std::filesystem::rename(tmp_path, cache_path, ec);
            if (ec) {
              ec.clear();
              if (!std::filesystem::exists(cache_path, ec)) {
                std::filesystem::copy_file(tmp_path, cache_path,
                                           std::filesystem::copy_options::overwrite_existing, ec);
              }
              std::filesystem::remove(tmp_path, ec);
            }
            if (cmd.bool_arg) {
              REXLOG_INFO("[jukebox] Finished background download of '{}' from {} ({} bytes)",
                          cmd.display_name, cmd.sender_name, cmd.file_size);
            } else {
              REXLOG_INFO("[jukebox] Prefetched next song '{}' from {} ({} bytes)", cmd.display_name,
                          cmd.sender_name, cmd.file_size);
            }
          } else {
            std::filesystem::remove(tmp_path, ec);
            REXLOG_WARN("[jukebox] Failed to write shared cache file {}", PathToUtf8(cache_path));
          }
          std::lock_guard lock(S().mutex);
          PruneSharedCacheLocked(S());
          break;
        }
        case AudioCmdKind::kFinalizeSyncDl: {
          const uint64_t actual_hash = Fnv1a64(cmd.raw_bytes.data(), cmd.raw_bytes.size());
          if (actual_hash != cmd.track_hash) {
            REXLOG_WARN("[jukebox] Shared track '{}' hash mismatch (expected {:016x}, got {:016x})",
                        cmd.display_name, cmd.track_hash, actual_hash);
            break;
          }
          std::filesystem::path cache_dir;
          {
            std::lock_guard lock(S().mutex);
            cache_dir = S().cache_dir;
          }
          std::error_code ec;
          std::filesystem::create_directories(cache_dir, ec);
          const auto cache_path =
              CacheFilePathFor(cache_dir, cmd.track_hash, cmd.file_size, cmd.ext);
          // Write atomically via temp file + rename so an open reader never sees partial bytes!
          std::filesystem::path tmp_path = cache_path;
          tmp_path += ".tmp";
          bool wrote_ok = false;
          {
            std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
            if (out) {
              out.write(reinterpret_cast<const char*>(cmd.raw_bytes.data()),
                        static_cast<std::streamsize>(cmd.raw_bytes.size()));
              wrote_ok = out.good();
            }
          }
          if (wrote_ok) {
            std::filesystem::rename(tmp_path, cache_path, ec);
            if (ec) {
              ec.clear();
              if (!std::filesystem::exists(cache_path, ec)) {
                std::filesystem::copy_file(tmp_path, cache_path,
                                           std::filesystem::copy_options::overwrite_existing, ec);
              }
              std::filesystem::remove(tmp_path, ec);
            }
          } else {
            std::filesystem::remove(tmp_path, ec);
            REXLOG_WARN("[jukebox] Failed to write shared cache file {}", PathToUtf8(cache_path));
            std::lock_guard lock(S().mutex);
            if (S().finalizing_hash == cmd.track_hash && S().finalizing_size == cmd.file_size) {
              S().finalizing_hash = 0;
              S().finalizing_size = 0;
            }
            break;
          }

          bool still_wanted = false;
          bool should_loop = true;
          float vol = 0.75f;
          {
            std::lock_guard lock(S().mutex);
            PruneSharedCacheLocked(S());
            still_wanted = (cmd.play_gen == S().play_gen && S().lobby_sync);
            should_loop = S().repeat_one;
            vol = static_cast<float>(S().custom_volume) / 100.0f;
          }
          if (still_wanted) {
            if (open_and_play(cache_path, cmd.play_gen, cmd.anchor_pos_ms, cmd.anchor_time,
                              cmd.bool_arg, should_loop, vol, cmd.display_name, cmd.sender_name,
                              /*is_shared_cache=*/true, cmd.ext)) {
              REXLOG_INFO("[jukebox] Playing synced track: {} (shared by {})", cmd.display_name,
                          cmd.sender_name);
              harmony::notice::Post(
                  "Lobby Jukebox (" + cmd.sender_name + "): " + cmd.display_name, 4.0);
            }
          }
          {
            std::lock_guard lock(S().mutex);
            if (S().finalizing_hash == cmd.track_hash && S().finalizing_size == cmd.file_size) {
              S().finalizing_hash = 0;
              S().finalizing_size = 0;
            }
          }
          break;
        }
        case AudioCmdKind::kFinalizeSaveDl: {
          const uint64_t actual_hash = Fnv1a64(cmd.raw_bytes.data(), cmd.raw_bytes.size());
          if (actual_hash != cmd.track_hash) {
            REXLOG_WARN("[jukebox] Saved track '{}' hash mismatch (expected {:016x}, got {:016x})",
                        cmd.display_name, cmd.track_hash, actual_hash);
            harmony::notice::Post("Jukebox: Download corrupted for '" + cmd.display_name + "'",
                                  3.5);
            break;
          }
          std::string saved_name;
          bool ok = false;
          {
            std::lock_guard lock(S().mutex);
            ok = SaveBytesToMusicFolderLocked(S(), cmd.raw_bytes.data(), cmd.raw_bytes.size(),
                                              actual_hash, cmd.display_name, cmd.ext, &saved_name);
          }
          if (ok) {
            REXLOG_INFO("[jukebox] Saved '{}' from {} to music/", saved_name, cmd.sender_name);
            harmony::notice::Post(
                "Saved '" + saved_name + "' from " + cmd.sender_name + " to your music/ folder!",
                4.0);
          } else {
            harmony::notice::Post("Jukebox: Could not write downloaded file to music/", 3.5);
          }
          break;
        }
      }
    }

    if (stopping) break;

    if (snd_loaded) {
      float cur_sec = 0.0f;
      float len_sec = 0.0f;
      ma_sound_get_cursor_in_seconds(&snd, &cur_sec);
      ma_sound_get_length_in_seconds(&snd, &len_sec);
      const bool at_end = (ma_sound_at_end(&snd) == MA_TRUE);
      const auto now_t = SteadyClock::now();

      std::lock_guard lock(S().mutex);
      auto& s = S();
      if (loaded_gen == s.play_gen) {
        if (std::isfinite(cur_sec) && cur_sec >= 0.0f) {
          s.cached_cursor_sec = cur_sec;
          s.cached_cursor_at = now_t;
        }
        if (std::isfinite(len_sec) && len_sec > 0.0f) {
          s.cached_length_sec = len_sec;
        }
        if (at_end && s.custom_playing && !s.custom_paused) {
          s.worker_track_ended = true;
        }
      }
    }
  }

  unload_sound();
  if (eng_ready) {
    ma_engine_uninit(&eng);
    eng_ready = false;
  }
}

float CurrentCustomPosSecLocked(const State& s) {
  if (!s.ma_sound_loaded && s.active_source != ActiveSource::kCustomFile) return 0.0f;
  float cur = s.cached_cursor_sec;
  if (s.custom_playing && !s.custom_paused && s.cached_cursor_at != SteadyClock::time_point{}) {
    const float dt =
        std::chrono::duration<float>(SteadyClock::now() - s.cached_cursor_at).count();
    cur += std::clamp(dt, 0.0f, 0.35f);
    if (s.cached_length_sec > 0.5f && cur >= s.cached_length_sec) {
      cur = std::fmod(cur, s.cached_length_sec);
    }
  }
  return (std::isfinite(cur) && cur >= 0.0f) ? cur : 0.0f;
}

uint32_t CurrentCustomPosMsLocked(const State& s) {
  return static_cast<uint32_t>(CurrentCustomPosSecLocked(s) * 1000.0f);
}

void CancelDownloadLocked(State& s) {
  s.dl = SharedDownload{};
}

// Sync or sharing switched off / shutdown: drop every download (live, early, background).
void CancelAllDownloadsLocked(State& s) {
  s.dl = SharedDownload{};
  s.pf = SharedDownload{};
  s.bg.clear();
  s.last_hint_hash = 0;
}

int FindCustomByHashLocked(State& s, uint64_t hash, uint32_t size);

// A song change cut a download off: keep fetching it in the background into jukebox_cache/
// (the song is then there at once if anyone plays it again).
void ParkLocked(State& s, SharedDownload&& d) {
  if (!d.active || d.track_hash == 0u) return;
  if (s.dl.active && s.dl.track_hash == d.track_hash) return;
  if (s.pf.active && s.pf.track_hash == d.track_hash) return;
  for (const auto& b : s.bg) {
    if (b.track_hash == d.track_hash && b.file_size == d.file_size) return;
  }
  if (FindCustomByHashLocked(s, d.track_hash, d.file_size) >= 0) return;
  std::error_code ec;
  const auto cache_path = CacheFilePathFor(s.cache_dir, d.track_hash, d.file_size, d.ext);
  if (std::filesystem::exists(cache_path, ec) && std::filesystem::file_size(cache_path, ec) == d.file_size) {
    return;
  }
  d.last_progress_at = SteadyClock::now();
  d.last_req_at = SteadyClock::time_point{};
  d.in_flight_remaining = 0;
  REXLOG_INFO("[jukebox] Song changed; '{}' keeps downloading in the background ({}/{} chunks)",
              d.display_name, d.chunks_received, d.num_chunks);
  s.bg.push_back(std::move(d));
  while (s.bg.size() > 3u) s.bg.pop_front();
}

void ParkDownloadLocked(State& s) {
  if (!s.dl.active) return;
  SharedDownload d = std::move(s.dl);
  s.dl = SharedDownload{};
  ParkLocked(s, std::move(d));
}

// Takes a background (or early) download of this song out of its slot, or returns an inactive one.
SharedDownload TakeParkedLocked(State& s, uint64_t hash, uint32_t size) {
  if (s.pf.active && s.pf.track_hash == hash && s.pf.file_size == size) {
    SharedDownload d = std::move(s.pf);
    s.pf = SharedDownload{};
    return d;
  }
  for (auto it = s.bg.begin(); it != s.bg.end(); ++it) {
    if (it->track_hash == hash && it->file_size == size) {
      SharedDownload d = std::move(*it);
      s.bg.erase(it);
      return d;
    }
  }
  return SharedDownload{};
}

// Sender side: keep a song we stop serving for a while, so downloads of it can still finish.
void RememberServeLocked(State& s, uint64_t hash, uint32_t size, std::vector<uint8_t>&& bytes) {
  if (hash == 0u || size == 0u || bytes.size() != size) return;
  for (const auto& r : s.recent_serve) {
    if (r.hash == hash && r.size == size) return;
  }
  State::RecentServe r;
  r.hash = hash;
  r.size = size;
  r.bytes = std::move(bytes);
  s.recent_serve.push_back(std::move(r));
  size_t total = 0;
  for (const auto& e : s.recent_serve) total += e.bytes.size();
  while (s.recent_serve.size() > 4u || (total > 64u * 1024u * 1024u && s.recent_serve.size() > 1u)) {
    total -= s.recent_serve.front().bytes.size();
    s.recent_serve.pop_front();
  }
}

const std::vector<uint8_t>* FindRecentServeLocked(const State& s, uint64_t hash, uint32_t size) {
  for (const auto& r : s.recent_serve) {
    if (r.hash == hash && r.size == size && r.bytes.size() == size) return &r.bytes;
  }
  return nullptr;
}

void StopCustomLocked(State& s) {
  ++s.play_gen;
  if (s.ma_sound_loaded || s.active_source == ActiveSource::kCustomFile) {
    AudioCmd cmd;
    cmd.kind = AudioCmdKind::kStop;
    cmd.play_gen = s.play_gen;
    PushAudioCmdLocked(s, std::move(cmd));
  }
  s.ma_sound_loaded = false;
  s.cached_cursor_sec = 0.0f;
  s.cached_length_sec = 0.0f;
  s.worker_track_ended = false;
  s.custom_playing = false;
  s.custom_paused = false;
  s.active_custom_index = -1;
  s.active_custom_key.clear();
  s.active_custom_display.clear();
  s.active_custom_ext.clear();
  s.active_custom_path.clear();
  s.active_custom_is_shared_cache = false;
  s.active_is_pinned = false;
  s.want_mute_music.store(false, std::memory_order_release);
}

uint64_t NextActionIdLocked(State& s) {
  uint64_t id = s.rng();
  if (id == 0 || id == s.current_action_id) id ^= 0x9E3779B97F4A7C15ull;
  return id;
}

void PrepareServingBytesLocked(State& s, const std::filesystem::path& full_path,
                               std::string_view ext, std::string_view display_name,
                               CustomTrack* maybe_track) {
  RememberServeLocked(s, s.serving_hash, s.serving_size, std::move(s.serving_bytes));
  s.serving_bytes.clear();
  s.serving_hash = 0;
  s.serving_size = 0;
  s.serving_ext.clear();
  s.serving_display.clear();
  s.serve_queue.clear();

  if (!s.lobby_sync) return;
  std::vector<uint8_t> data;
  if (!ReadWholeFileCapped(full_path, kMaxSharedFileBytes, &data)) {
    REXLOG_WARN("[jukebox] '{}' exceeds 25 MB share cap or unreadable; local playback only",
                display_name);
    return;
  }
  const uint64_t h = Fnv1a64(data.data(), data.size());
  if (maybe_track) {
    maybe_track->content_hash = h;
    maybe_track->has_hash = true;
    maybe_track->file_size = static_cast<uint32_t>(data.size());
  }
  s.serving_hash = h;
  s.serving_size = static_cast<uint32_t>(data.size());
  s.serving_ext = std::string(ext);
  s.serving_display = std::string(display_name);
  s.serving_bytes = std::move(data);
}

void MarkLocalDjBroadcastLocked(State& s) {
  if (!s.lobby_sync) return;
  if (s.active_source == ActiveSource::kCustomFile) {
    if (s.serving_hash == 0u && !s.active_custom_path.empty()) {
      CustomTrack* ct_ptr =
          (s.active_custom_index >= 0 &&
           s.active_custom_index < static_cast<int>(s.custom_tracks.size()))
              ? &s.custom_tracks[s.active_custom_index]
              : nullptr;
      PrepareServingBytesLocked(s, s.active_custom_path, s.active_custom_ext,
                                s.active_custom_display, ct_ptr);
    }
    if (s.serving_hash == 0u || s.serving_size == 0u) {
      // Track exceeded the 25 MB share cap or couldn't be read; keep playback local-only.
      return;
    }
  }
  s.we_are_dj = true;
  s.current_action_id = NextActionIdLocked(s);
  s.last_applied_action_id = s.current_action_id;
  s.shared_from_sender.clear();
  s.last_dj_summary = "You (Lobby DJ)";
  s.pending_broadcast_state = true;
  s.last_heartbeat_at = SteadyClock::now();
}

bool PlayCustomFileDirectLocked(State& s, const std::filesystem::path& full_path,
                                std::string_view display_name, std::string_view ext,
                                int local_index, std::string_view local_rel_key,
                                bool is_shared_cache, std::string_view shared_sender,
                                uint32_t anchor_pos_ms, SteadyClock::time_point anchor_time,
                                bool start_paused, bool show_toast, bool broadcast_to_lobby) {
  ++s.play_gen;
  const uint64_t gen = s.play_gen;

  // Prev/Next history of local songs (Prev in shuffle goes back to what really played).
  if (!s.navigating_back && s.active_source == ActiveSource::kCustomFile &&
      s.active_custom_index >= 0 && s.active_custom_index != local_index) {
    s.custom_history.push_back(s.active_custom_index);
    while (s.custom_history.size() > 50) s.custom_history.pop_front();
  }
  s.active_is_pinned = s.next_play_pinned;
  s.poked_at = SteadyClock::now();
  const bool should_loop = s.repeat_one || s.active_is_pinned;

  s.ma_sound_loaded = true;
  s.cached_cursor_sec = static_cast<float>(anchor_pos_ms) / 1000.0f;
  s.cached_cursor_at = (anchor_time != SteadyClock::time_point{}) ? anchor_time : SteadyClock::now();
  s.worker_track_ended = false;
  s.custom_playing = !start_paused;
  s.custom_paused = start_paused;
  s.active_custom_index = local_index;
  s.active_custom_key = std::string(local_rel_key);
  if (local_index >= 0 && !local_rel_key.empty()) {
    s.shuffle_played.insert("custom:" + std::string(local_rel_key));
  }
  s.active_custom_display = std::string(display_name);
  s.active_custom_ext = std::string(ext);
  s.active_custom_path = full_path;
  s.active_custom_is_shared_cache = is_shared_cache;
  s.shared_from_sender = std::string(shared_sender);
  s.active_source = ActiveSource::kCustomFile;
  s.active_builtin_cue.clear();
  s.pending_builtin_switch_idx = -1;
  s.pending_stop_builtin_preview = true;
  s.want_mute_system_bgm.store(false, std::memory_order_release);
  s.want_mute_music.store(!start_paused, std::memory_order_release);

  AudioCmd cmd;
  cmd.kind = AudioCmdKind::kPlayFile;
  cmd.play_gen = gen;
  cmd.path = full_path;
  cmd.display_name = std::string(display_name);
  cmd.ext = std::string(ext);
  cmd.sender_name = std::string(shared_sender);
  cmd.anchor_pos_ms = anchor_pos_ms;
  cmd.anchor_time = anchor_time;
  cmd.bool_arg = start_paused;
  cmd.bool_arg2 = should_loop;
  cmd.bool_arg3 = is_shared_cache;
  cmd.float_arg = static_cast<float>(s.custom_volume) / 100.0f;
  PushAudioCmdLocked(s, std::move(cmd));

  if (broadcast_to_lobby) {
    ParkDownloadLocked(s);
    CustomTrack* ct_ptr = (local_index >= 0 && local_index < static_cast<int>(s.custom_tracks.size()))
                              ? &s.custom_tracks[local_index]
                              : nullptr;
    PrepareServingBytesLocked(s, full_path, ext, display_name, ct_ptr);
    MarkLocalDjBroadcastLocked(s);
  }

  REXLOG_INFO("[jukebox] Playing custom track: {}{}", display_name,
              shared_sender.empty() ? "" : (" (shared by " + std::string(shared_sender) + ")"));
  if (show_toast) {
    if (!shared_sender.empty()) {
      harmony::notice::Post("Lobby Jukebox (" + std::string(shared_sender) + "): " +
                                std::string(display_name),
                            4.0);
    } else {
      harmony::notice::Post("Jukebox: " + std::string(display_name), 3.5);
    }
  }
  return true;
}

bool PlayCustomIndexLocked(State& s, int idx, bool show_toast, bool broadcast_to_lobby) {
  if (idx < 0 || idx >= static_cast<int>(s.custom_tracks.size())) return false;
  const auto path = s.custom_tracks[idx].full_path;
  const auto disp = s.custom_tracks[idx].display_name;
  const auto ext = s.custom_tracks[idx].ext;
  const auto key = s.custom_tracks[idx].rel_key;
  return PlayCustomFileDirectLocked(s, path, disp, ext, idx, key, /*is_shared_cache=*/false,
                                    /*shared_sender=*/"", /*anchor_pos_ms=*/0u,
                                    /*anchor_time=*/SteadyClock::time_point{},
                                    /*start_paused=*/false, show_toast, broadcast_to_lobby);
}

int FindCustomByKeyLocked(const State& s, std::string_view key) {
  for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) {
    if (s.custom_tracks[i].rel_key == key) return i;
  }
  return -1;
}

int FindCustomByHashLocked(State& s, uint64_t hash, uint32_t size) {
  for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) {
    auto& ct = s.custom_tracks[i];
    if (ct.file_size != size) continue;
    if (!ct.has_hash) {
      std::vector<uint8_t> tmp;
      if (ReadWholeFileCapped(ct.full_path, kMaxSharedFileBytes, &tmp)) {
        ct.content_hash = Fnv1a64(tmp.data(), tmp.size());
        ct.has_hash = true;
      }
    }
    if (ct.has_hash && ct.content_hash == hash) return i;
  }
  return -1;
}

int FindBuiltinByCueLocked(const State& s, std::string_view cue) {
  for (int i = 0; i < static_cast<int>(s.builtin_tracks.size()); ++i) {
    if (s.builtin_tracks[i].cue_name == cue) return i;
  }
  return -1;
}

void QueueBuiltinIndexLocked(State& s, int builtin_idx, bool show_toast, bool broadcast_to_lobby,
                             std::string_view shared_sender = "") {
  if (builtin_idx < 0 || builtin_idx >= static_cast<int>(s.builtin_tracks.size())) return;
  StopCustomLocked(s);
  const auto& bt = s.builtin_tracks[builtin_idx];
  s.active_source = ActiveSource::kBuiltinTrack;
  s.active_builtin_cue = bt.cue_name;
  s.shuffle_played.insert("builtin:" + bt.cue_name);
  // The game loops HoD songs itself: move on after a while, like a custom song ending, unless
  // an override/Lock picked it or it follows the lobby DJ.
  s.builtin_next_at = (s.next_play_pinned || !shared_sender.empty() || s.builtin_song_sec <= 0)
                          ? SteadyClock::time_point{}
                          : SteadyClock::now() + std::chrono::seconds(s.builtin_song_sec);
  s.shared_from_sender = std::string(shared_sender);
  s.pending_builtin_switch_idx = bt.vec_index;
  s.pending_restore_game_music = false;
  s.poked_at = SteadyClock::now();

  if (broadcast_to_lobby) {
    ParkDownloadLocked(s);
    RememberServeLocked(s, s.serving_hash, s.serving_size, std::move(s.serving_bytes));
    s.serving_bytes.clear();
    s.serving_hash = 0;
    s.serving_size = 0;
    s.serve_queue.clear();
    MarkLocalDjBroadcastLocked(s);
  }

  REXLOG_INFO("[jukebox] Queued built-in track: {} ({})", bt.display_label, bt.cue_name);
  if (show_toast) {
    if (!shared_sender.empty()) {
      harmony::notice::Post(
          "Lobby Jukebox (" + std::string(shared_sender) + "): " + bt.display_label, 4.0);
    } else {
      harmony::notice::Post("Jukebox: " + bt.display_label, 3.5);
    }
  }
}

void ReturnToGameMusicLocked(State& s, bool broadcast_to_lobby,
                             std::string_view shared_sender = "") {
  StopCustomLocked(s);
  ParkDownloadLocked(s);
  s.active_source = ActiveSource::kGameDefault;
  s.active_builtin_cue.clear();
  s.shared_from_sender = std::string(shared_sender);
  s.pending_builtin_switch_idx = -1;
  s.pending_stop_builtin_preview = true;
  s.pending_restore_game_music = true;
  s.want_mute_music.store(false, std::memory_order_release);
  s.want_mute_system_bgm.store(false, std::memory_order_release);

  if (broadcast_to_lobby) {
    RememberServeLocked(s, s.serving_hash, s.serving_size, std::move(s.serving_bytes));
    s.serving_bytes.clear();
    s.serving_hash = 0;
    s.serving_size = 0;
    s.serve_queue.clear();
    MarkLocalDjBroadcastLocked(s);
  }
}

int PickRandomIndexLocked(State& s, int count, int avoid) {
  if (count <= 0) return -1;
  if (count == 1) return 0;
  std::uniform_int_distribution<int> dist(0, count - 1);
  for (int tries = 0; tries < 6; ++tries) {
    int r = dist(s.rng);
    if (r != avoid) return r;
  }
  return (avoid + 1) % count;
}

std::string CustomShuffleKey(std::string_view rel_key) {
  return std::string("custom:") + std::string(rel_key);
}

std::string BuiltinShuffleKey(std::string_view cue_name) {
  return std::string("builtin:") + std::string(cue_name);
}

bool IsCustomInShuffleLocked(const State& s, int idx) {
  if (idx < 0 || idx >= static_cast<int>(s.custom_tracks.size())) return false;
  return s.shuffle_excluded.find(CustomShuffleKey(s.custom_tracks[idx].rel_key)) ==
         s.shuffle_excluded.end();
}

bool IsBuiltinInShuffleLocked(const State& s, int idx) {
  if (idx < 0 || idx >= static_cast<int>(s.builtin_tracks.size())) return false;
  return s.shuffle_excluded.find(BuiltinShuffleKey(s.builtin_tracks[idx].cue_name)) ==
         s.shuffle_excluded.end();
}

// Shuffle round: songs of the pool not played yet this round (never `avoid`, the one playing).
// When every song has played, a new round starts (the current song stays marked, so it can't
// come straight back).
template <typename KeyFn>
std::vector<int> UnplayedThisRoundLocked(State& s, const std::vector<int>& pool, int avoid, KeyFn key) {
  std::vector<int> left;
  for (int i : pool) {
    if (i != avoid && !s.shuffle_played.count(key(i))) left.push_back(i);
  }
  if (left.empty()) {
    for (int i : pool) {
      if (i != avoid) s.shuffle_played.erase(key(i));
    }
    for (int i : pool) {
      if (i != avoid) left.push_back(i);
    }
  }
  return left;
}

int PickShuffledCustomIndexLocked(State& s, int avoid) {
  std::vector<int> pool;
  pool.reserve(s.custom_tracks.size());
  for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) {
    if (IsCustomInShuffleLocked(s, i)) pool.push_back(i);
  }
  if (pool.empty()) {
    // Fallback if user excluded every custom track so shuffle never stalls.
    return PickRandomIndexLocked(s, static_cast<int>(s.custom_tracks.size()), avoid);
  }
  if (pool.size() == 1) return pool[0];
  const auto left = UnplayedThisRoundLocked(
      s, pool, avoid, [&](int i) { return "custom:" + s.custom_tracks[i].rel_key; });
  if (left.empty()) return pool[0];
  std::uniform_int_distribution<size_t> dist(0, left.size() - 1);
  return left[dist(s.rng)];
}

int PickShuffledBuiltinIndexLocked(State& s, int avoid) {
  std::vector<int> pool;
  pool.reserve(s.builtin_tracks.size());
  for (int i = 0; i < static_cast<int>(s.builtin_tracks.size()); ++i) {
    if (IsBuiltinInShuffleLocked(s, i)) pool.push_back(i);
  }
  if (pool.empty()) {
    return PickRandomIndexLocked(s, static_cast<int>(s.builtin_tracks.size()), avoid);
  }
  if (pool.size() == 1) return pool[0];
  const auto left = UnplayedThisRoundLocked(
      s, pool, avoid, [&](int i) { return "builtin:" + s.builtin_tracks[i].cue_name; });
  if (left.empty()) return pool[0];
  std::uniform_int_distribution<size_t> dist(0, left.size() - 1);
  return left[dist(s.rng)];
}

struct MusicChoice {
  bool valid = false;
  bool is_custom = false;
  int idx = -1;
};

bool PlayChoiceLocked(State& s, const MusicChoice& c, bool show_toast, bool broadcast_to_lobby) {
  if (!c.valid) return false;
  if (c.is_custom) return PlayCustomIndexLocked(s, c.idx, show_toast, broadcast_to_lobby);
  if (c.idx < 0 || c.idx >= static_cast<int>(s.builtin_tracks.size())) return false;
  QueueBuiltinIndexLocked(s, c.idx, show_toast, broadcast_to_lobby);
  return true;
}

// Custom + HoD songs in one shuffle pool (every song once per round).
MusicChoice PickShuffledCombinedLocked(State& s) {
  std::vector<MusicChoice> pool;
  pool.reserve(s.custom_tracks.size() + s.builtin_tracks.size());
  for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) {
    if (IsCustomInShuffleLocked(s, i)) pool.push_back({true, true, i});
  }
  for (int i = 0; i < static_cast<int>(s.builtin_tracks.size()); ++i) {
    if (IsBuiltinInShuffleLocked(s, i)) pool.push_back({true, false, i});
  }
  if (pool.empty()) {
    for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) pool.push_back({true, true, i});
    for (int i = 0; i < static_cast<int>(s.builtin_tracks.size()); ++i) pool.push_back({true, false, i});
  }
  if (pool.empty()) return MusicChoice{};

  const int cur_builtin = FindBuiltinByCueLocked(s, s.active_builtin_cue);
  auto is_current = [&](const MusicChoice& c) {
    if (c.is_custom) {
      return s.active_source == ActiveSource::kCustomFile && c.idx == s.active_custom_index;
    }
    return s.active_source == ActiveSource::kBuiltinTrack && c.idx == cur_builtin;
  };

  MusicChoice chosen = pool[0];
  if (pool.size() > 1) {
    std::vector<int> all(pool.size());
    int cur = -1;
    for (int i = 0; i < static_cast<int>(pool.size()); ++i) {
      all[i] = i;
      if (is_current(pool[i])) cur = i;
    }
    const auto left = UnplayedThisRoundLocked(s, all, cur, [&](int i) {
      const MusicChoice& c = pool[i];
      return c.is_custom ? "custom:" + s.custom_tracks[c.idx].rel_key
                         : "builtin:" + s.builtin_tracks[c.idx].cue_name;
    });
    if (!left.empty()) {
      std::uniform_int_distribution<size_t> dist(0, left.size() - 1);
      chosen = pool[left[dist(s.rng)]];
    }
  }
  return chosen;
}

bool PlayShuffledCombinedLocked(State& s, bool show_toast, bool broadcast_to_lobby) {
  return PlayChoiceLocked(s, PickShuffledCombinedLocked(s), show_toast, broadcast_to_lobby);
}

enum : int { kSrcCustom = 0, kSrcBuiltin = 1, kSrcBoth = 2 };

// Which songs Play / Next / Prev / Shuffle / auto-next use. A shuffle Play Mode in F6 decides it;
// otherwise the player's source buttons. Falls back to the other list when the chosen one is empty.
int EffectiveSourceLocked(const State& s) {
  int src = s.music_source;
  if (s.play_mode == PlayMode::kShuffleCustom) src = kSrcCustom;
  if (s.play_mode == PlayMode::kShuffleBuiltin) src = kSrcBuiltin;
  if (s.play_mode == PlayMode::kShuffleCombined) src = kSrcBoth;
  if (src == kSrcCustom && s.custom_tracks.empty()) src = kSrcBuiltin;
  if (src == kSrcBuiltin && s.builtin_tracks.empty()) src = kSrcCustom;
  return src;
}

bool ShuffleOnLocked(const State& s);

// The song after (delta > 0) or before (delta < 0) the current one in the player's source, or a
// shuffled one. Picks only; nothing plays.
MusicChoice PickNextLocked(State& s, int delta) {
  const int src = EffectiveSourceLocked(s);
  const int nc = static_cast<int>(s.custom_tracks.size());
  const int nb = static_cast<int>(s.builtin_tracks.size());
  const bool on_custom = s.active_source == ActiveSource::kCustomFile && s.active_custom_index >= 0;
  const int cur_b = s.active_source == ActiveSource::kBuiltinTrack ? FindBuiltinByCueLocked(s, s.active_builtin_cue) : -1;
  const bool shuffle = ShuffleOnLocked(s);
  auto step = [&](int cur, int n) { return cur >= 0 ? (cur + delta % n + n) % n : (delta >= 0 ? 0 : n - 1); };
  if (src == kSrcCustom) {
    if (nc == 0) return MusicChoice{};
    const int cur = on_custom ? s.active_custom_index : -1;
    return {true, true, shuffle ? PickShuffledCustomIndexLocked(s, cur) : step(cur, nc)};
  }
  if (src == kSrcBuiltin) {
    if (nb == 0) return MusicChoice{};
    return {true, false, shuffle ? PickShuffledBuiltinIndexLocked(s, cur_b) : step(cur_b, nb)};
  }
  if (nc + nb == 0) return MusicChoice{};
  if (shuffle) return PickShuffledCombinedLocked(s);
  // Both, in order: the custom songs, then the HoD songs.
  const int cur = on_custom ? s.active_custom_index : (cur_b >= 0 ? nc + cur_b : -1);
  const int pos = step(cur, nc + nb);
  return pos < nc ? MusicChoice{true, true, pos} : MusicChoice{true, false, pos - nc};
}

int64_t LookupPeerOneWayMs(const std::vector<harmony::netplay::online::PeerInfo>& peers,
                           uint32_t vip) {
  for (const auto& p : peers) {
    if (p.vip == vip) {
      if (p.ping_ms >= 0) {
        return std::clamp<int64_t>(p.ping_ms / 2, 0, 500);
      }
      return p.direct ? 12 : 40;
    }
  }
  return 15;
}

// ---- Lobby Jukebox Packet Builders & Handlers ----------------------------------

std::vector<uint8_t> BuildStatePacketLocked(const State& s) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgState);
  w.u64(s.current_action_id);

  uint8_t kind = kStateKindGameDefault;
  uint8_t paused = 0u;
  uint32_t pos_ms = 0u;
  uint32_t file_size = 0u;
  uint64_t track_hash = 0u;
  std::string track_id;
  std::string display_name;

  if (s.active_source == ActiveSource::kCustomFile && s.ma_sound_loaded && s.serving_hash != 0u &&
      s.serving_size > 0u) {
    kind = kStateKindCustom;
    paused = s.custom_paused ? 1u : 0u;
    pos_ms = CurrentCustomPosMsLocked(s);
    file_size = s.serving_size;
    track_hash = s.serving_hash;
    track_id = s.serving_ext;
    display_name = s.serving_display;
  } else if (s.active_source == ActiveSource::kBuiltinTrack && !s.active_builtin_cue.empty()) {
    kind = kStateKindBuiltin;
    track_id = s.active_builtin_cue;
    const int bi = FindBuiltinByCueLocked(s, s.active_builtin_cue);
    display_name = (bi >= 0) ? s.builtin_tracks[bi].display_label : s.active_builtin_cue;
  }

  w.u8(kind);
  w.u8(paused);
  w.u32(pos_ms);
  w.u32(file_size);
  w.u64(track_hash);
  w.str(harmony::netplay::Gamertag(), 32);
  w.str(track_id, 32);
  std::string wire_disp = SanitizeAsciiTitle(display_name);
  if (wire_disp.empty() && kind == kStateKindCustom) wire_disp = "Custom Track";
  w.str(wire_disp, 64);
  w.str(s.active_room_code, 16);  // Room-bound sync tag (backward-compatible trailing field)
  return w.take();
}

std::vector<uint8_t> BuildHostRulesPacket(const std::vector<uint8_t>& payload,
                                          std::string_view host_name) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgHostRules);
  w.str(host_name, 32);
  const uint8_t plen = static_cast<uint8_t>(std::min<size_t>(payload.size(), 64u));
  w.u8(plen);
  if (plen > 0u) w.bytes(payload.data(), plen);
  return w.take();
}

std::vector<uint8_t> BuildNextHintPacketLocked(const State& s) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgNextHint);
  w.u64(s.pf_serve_hash);
  w.u32(s.pf_serve_size);
  w.str(s.pf_serve_ext, 8);
  w.str(s.pf_serve_display, 64);
  w.str(harmony::netplay::Gamertag(), 32);
  return w.take();
}

std::vector<uint8_t> BuildSongEndedPacket(uint64_t hash) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgSongEnded);
  w.u64(hash);
  return w.take();
}

std::vector<uint8_t> BuildHelloPacket() {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgHelloReq);
  return w.take();
}

std::vector<uint8_t> BuildChunkReqPacket(uint64_t hash, uint32_t file_size,
                                         const std::vector<uint32_t>& indices) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgChunkReq);
  w.u64(hash);
  w.u32(file_size);
  const uint16_t cnt = static_cast<uint16_t>(std::min<size_t>(indices.size(), kReqWindowChunks));
  w.u16(cnt);
  for (uint16_t i = 0; i < cnt; ++i) {
    w.u32(indices[i]);
  }
  return w.take();
}

std::vector<uint8_t> BuildChunkDataPacket(uint64_t hash, uint32_t file_size, uint32_t chunk_index,
                                          const uint8_t* data, uint16_t len) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgChunkData);
  w.u64(hash);
  w.u32(file_size);
  w.u32(chunk_index);
  w.u16(len);
  if (len > 0) w.bytes(data, len);
  return w.take();
}

std::vector<uint8_t> BuildCatalogReqPacket() {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgCatalogReq);
  return w.take();
}

std::vector<std::vector<uint8_t>> BuildCatalogPagePacketsLocked(const State& s) {
  std::vector<std::vector<uint8_t>> pkts;
  const std::string sender = harmony::netplay::Gamertag();

  std::vector<uint16_t> shareable;
  if (s.lobby_share_custom) {
    const size_t lim = std::min<size_t>(s.custom_tracks.size(),
                                        static_cast<size_t>(kCatalogEntriesPerPage) * kMaxCatalogPages);
    shareable.reserve(lim);
    for (size_t i = 0; i < lim; ++i) {
      const auto& ct = s.custom_tracks[i];
      if (ct.file_size > 0u && ct.file_size <= kMaxSharedFileBytes && IsAllowedExtString(ct.ext)) {
        shareable.push_back(static_cast<uint16_t>(i));
      }
    }
  }

  if (shareable.empty()) {
    PktWriter w;
    w.u32(kJbMagic);
    w.u8(kJbProtoVer);
    w.u8(kMsgCatalogChunk);
    w.u32(s.local_catalog_gen);
    w.u16(0u);
    w.u16(0u);
    w.str(sender, 32);
    w.u8(0u);
    pkts.push_back(w.take());
    return pkts;
  }

  const uint16_t total_pages = static_cast<uint16_t>(
      (shareable.size() + kCatalogEntriesPerPage - 1u) / kCatalogEntriesPerPage);
  pkts.reserve(total_pages);
  for (uint16_t page = 0; page < total_pages; ++page) {
    const size_t start = static_cast<size_t>(page) * kCatalogEntriesPerPage;
    const size_t end = std::min<size_t>(shareable.size(), start + kCatalogEntriesPerPage);
    PktWriter w;
    w.u32(kJbMagic);
    w.u8(kJbProtoVer);
    w.u8(kMsgCatalogChunk);
    w.u32(s.local_catalog_gen);
    w.u16(page);
    w.u16(total_pages);
    w.str(sender, 32);
    w.u8(static_cast<uint8_t>(end - start));
    for (size_t k = start; k < end; ++k) {
      const uint16_t idx = shareable[k];
      const auto& ct = s.custom_tracks[idx];
      w.u16(idx);
      w.u32(ct.file_size);
      w.str(ct.ext, 8);
      std::string wire_disp = SanitizeAsciiTitle(ct.display_name);
      if (wire_disp.empty()) wire_disp = "Custom Track " + std::to_string(idx + 1);
      w.str(wire_disp, 64);
    }
    pkts.push_back(w.take());
  }
  return pkts;
}

std::vector<uint8_t> BuildFileReqPacket(uint16_t track_idx, uint32_t expected_size) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgFileReq);
  w.u16(track_idx);
  w.u32(expected_size);
  return w.take();
}

std::vector<uint8_t> BuildFileMetaPacket(uint16_t track_idx, bool ok, uint32_t file_size,
                                         uint64_t track_hash, std::string_view sender,
                                         std::string_view ext, std::string_view display_name) {
  PktWriter w;
  w.u32(kJbMagic);
  w.u8(kJbProtoVer);
  w.u8(kMsgFileMeta);
  w.u16(track_idx);
  w.u8(ok ? 1u : 0u);
  w.u32(file_size);
  w.u64(track_hash);
  w.str(sender, 32);
  w.str(ext, 8);
  w.str(display_name, 64);
  return w.take();
}

// Runs on harmony::netplay::online's network thread. NEVER touches ImGui/miniaudio/disk directly!
void OnNetPacket(uint32_t src_vip, uint16_t src_port, const uint8_t* data, size_t size) {
  (void)src_port;
  if (!data || size < 6) return;
  PktReader r(data, size);
  if (r.u32() != kJbMagic) return;
  if (r.u8() != kJbProtoVer) return;
  const uint8_t type = r.u8();

  std::lock_guard lock(S().mutex);
  auto& s = S();
  if (!s.initialized) return;

  if (type == kMsgHelloReq) {
    if (s.lobby_sync) {
      if (s.we_are_dj && s.current_action_id != 0u) {
        s.pending_reply_hello_vip = src_vip;
      } else if (s.room_is_host && s.active_source != ActiveSource::kGameDefault) {
        // Room Host already has music playing -> tie it to the room & answer immediately!
        s.pending_reply_hello_vip = src_vip;
      }
    }
    return;
  }

  if (type == kMsgState) {
    if (!s.lobby_sync) return;
    RemoteStateMsg msg;
    msg.src_vip = src_vip;
    msg.action_id = r.u64();
    msg.kind = r.u8();
    msg.paused = (r.u8() != 0u);
    msg.pos_ms = r.u32();
    msg.file_size = r.u32();
    msg.track_hash = r.u64();
    msg.sender_name = SanitizeAsciiTitle(r.str());
    msg.track_id = r.str();
    msg.display_name = SanitizeAsciiTitle(r.str());
    if (r.remaining() > 0u) {
      msg.room_code = SanitizeAsciiTitle(r.str());
    }
    if (!r.ok() || msg.action_id == 0u) return;
    if (!msg.room_code.empty() && !s.active_room_code.empty() &&
        msg.room_code != s.active_room_code) {
      return;  // Ignore stale cross-room state packets!
    }
    if (msg.sender_name.empty()) msg.sender_name = "Teammate";
    msg.recv_time = SteadyClock::now();

    // Always accept latest state (including 2s heartbeats for same action_id) so we maintain
    // live RTT/2-compensated timestamp lock and refresh active downloads mid-transfer!
    s.pending_remote_state = std::move(msg);
    s.has_pending_remote_state = true;
    return;
  }

  if (type == kMsgCatalogReq) {
    if (s.pending_catalog_reply_vips.size() < 16u) {
      if (std::find(s.pending_catalog_reply_vips.begin(), s.pending_catalog_reply_vips.end(),
                    src_vip) == s.pending_catalog_reply_vips.end()) {
        s.pending_catalog_reply_vips.push_back(src_vip);
      }
    }
    return;
  }

  if (type == kMsgCatalogChunk) {
    const uint32_t gen = r.u32();
    const uint16_t page_idx = r.u16();
    const uint16_t total_pages = r.u16();
    std::string sender = SanitizeAsciiTitle(r.str());
    const uint8_t cnt = r.u8();
    if (!r.ok() || total_pages > kMaxCatalogPages || cnt > kCatalogEntriesPerPage) return;
    if (sender.empty()) sender = "Teammate";

    auto& cat = s.peer_catalogs[src_vip];
    cat.vip = src_vip;
    cat.sender_name = sender;
    cat.updated_at = SteadyClock::now();

    if (total_pages == 0u) {
      cat.catalog_gen = gen;
      cat.total_pages = 0u;
      cat.page_mask.clear();
      cat.tracks.clear();
      return;
    }
    if (page_idx >= total_pages) return;

    if (cat.catalog_gen != gen || cat.total_pages != total_pages) {
      cat.catalog_gen = gen;
      cat.total_pages = total_pages;
      cat.page_mask.assign(total_pages, 0u);
      cat.tracks.clear();
    }
    if (cat.page_mask[page_idx] != 0u) return;  // Duplicate page

    std::vector<PeerCatalogTrack> parsed;
    parsed.reserve(cnt);
    for (uint8_t i = 0; i < cnt; ++i) {
      PeerCatalogTrack t;
      t.track_idx = r.u16();
      t.file_size = r.u32();
      t.ext = ToLowerAscii(r.str());
      t.display_name = SanitizeAsciiTitle(r.str());
      if (!r.ok()) return;
      if (t.display_name.empty()) {
        t.display_name = "Track " + std::to_string(t.track_idx + 1);
      }
      if (t.file_size > 0u && t.file_size <= kMaxSharedFileBytes && IsAllowedExtString(t.ext)) {
        parsed.push_back(std::move(t));
      }
    }
    cat.page_mask[page_idx] = 1u;
    for (auto& t : parsed) {
      cat.tracks.push_back(std::move(t));
    }
    std::sort(cat.tracks.begin(), cat.tracks.end(),
              [](const PeerCatalogTrack& a, const PeerCatalogTrack& b) {
                return a.track_idx < b.track_idx;
              });
    return;
  }

  if (type == kMsgFileReq) {
    const uint16_t track_idx = r.u16();
    const uint32_t expected_size = r.u32();
    if (!r.ok() || expected_size == 0u || expected_size > kMaxSharedFileBytes) return;
    if (s.pending_file_reqs.size() < 16u) {
      s.pending_file_reqs.push_back({src_vip, track_idx, expected_size});
    }
    return;
  }

  if (type == kMsgFileMeta) {
    const uint16_t track_idx = r.u16();
    const uint8_t ok_flag = r.u8();
    const uint32_t fsize = r.u32();
    const uint64_t hash = r.u64();
    const std::string sender = SanitizeAsciiTitle(r.str());
    const std::string ext = ToLowerAscii(r.str());
    const std::string disp = SanitizeAsciiTitle(r.str());
    if (!r.ok()) return;

    auto& sd = s.save_dl;
    if (!sd.active || !sd.waiting_meta || sd.src_vip != src_vip || sd.track_idx != track_idx) {
      return;
    }
    if (ok_flag == 0u || fsize == 0u || fsize > kMaxSharedFileBytes || hash == 0u ||
        !IsAllowedExtString(ext)) {
      sd = SaveDownload{};
      return;
    }
    sd.waiting_meta = false;
    sd.ready_to_finalize = false;
    sd.track_hash = hash;
    sd.file_size = fsize;
    sd.ext = ext;
    if (!disp.empty()) sd.display_name = disp;
    if (!sender.empty()) sd.sender_name = sender;
    sd.num_chunks = (fsize + kChunkBytes - 1u) / kChunkBytes;
    sd.chunks_received = 0u;
    sd.bitmap.assign(sd.num_chunks, 0u);
    sd.bytes.resize(fsize);
    sd.last_progress_at = SteadyClock::now();
    sd.last_req_at = SteadyClock::time_point{};
    sd.in_flight_remaining = 0u;
    return;
  }

  if (type == kMsgHostRules) {
    std::string hname = SanitizeAsciiTitle(r.str());
    const uint8_t plen = r.u8();
    if (!r.ok() || plen == 0u || plen > 64u) return;
    std::vector<uint8_t> payload(plen);
    if (!r.read_bytes(payload.data(), plen)) return;
    s.pending_host_rules_payload = std::move(payload);
    s.pending_host_rules_name = std::move(hname);
    s.has_pending_host_rules = true;
    return;
  }

  if (type == kMsgNextHint) {
    if (!s.lobby_sync || !s.lobby_share_custom) return;
    RemoteCustomOffer h;
    h.valid = true;
    h.src_vip = src_vip;
    h.track_hash = r.u64();
    h.file_size = r.u32();
    h.ext = ToLowerAscii(r.str());
    h.display_name = SanitizeAsciiTitle(r.str());
    h.sender_name = SanitizeAsciiTitle(r.str());
    if (!r.ok() || h.track_hash == 0u || h.file_size == 0u || h.file_size > kMaxSharedFileBytes ||
        !IsAllowedExtString(h.ext)) {
      return;
    }
    s.pending_hint = std::move(h);
    s.has_pending_hint = true;
    s.last_foreign_hint_at = SteadyClock::now();
    return;
  }

  if (type == kMsgSongEnded) {
    if (!s.lobby_sync) return;
    const uint64_t hash = r.u64();
    if (!r.ok() || hash == 0u) return;
    s.pending_end_req_hash = hash;
    s.pending_end_req_vip = src_vip;
    s.has_pending_end_req = true;
    return;
  }

  if (type == kMsgChunkReq) {
    if (!s.lobby_share_custom && !s.lobby_sync) return;
    const uint64_t hash = r.u64();
    const uint32_t fsize = r.u32();
    const uint16_t cnt = r.u16();
    if (!r.ok() || cnt == 0 || cnt > 32u) return;
    const bool match_dj =
        (s.serving_hash == hash && s.serving_size == fsize && s.serving_bytes.size() == fsize);
    const bool match_dl = (s.lobby_share_custom && s.dl_serve_hash == hash &&
                           s.dl_serve_size == fsize && s.dl_serve_bytes.size() == fsize);
    const bool match_pf = (s.pf_serve_hash == hash && s.pf_serve_size == fsize &&
                           s.pf_serve_bytes.size() == fsize);
    const bool match_recent = FindRecentServeLocked(s, hash, fsize) != nullptr;
    if (!match_dj && !match_dl && !match_pf && !match_recent) return;

    const uint32_t num_chunks = (fsize + kChunkBytes - 1u) / kChunkBytes;
    for (uint16_t i = 0; i < cnt; ++i) {
      const uint32_t cidx = r.u32();
      if (!r.ok() || cidx >= num_chunks) break;
      if (s.serve_queue.size() < 256u) {
        s.serve_queue.push_back({src_vip, hash, fsize, cidx});
      }
    }
    return;
  }

  if (type == kMsgChunkData) {
    const uint64_t hash = r.u64();
    const uint32_t fsize = r.u32();
    const uint32_t cidx = r.u32();
    const uint16_t dlen = r.u16();
    if (!r.ok() || dlen == 0 || dlen > kChunkBytes) return;

    uint8_t chunk_buf[kChunkBytes];
    if (!r.read_bytes(chunk_buf, dlen)) return;

    auto apply_chunk = [&](auto& dl_obj) {
      if (!dl_obj.active || dl_obj.ready_to_finalize || dl_obj.track_hash != hash ||
          dl_obj.file_size != fsize || cidx >= dl_obj.num_chunks) {
        return;
      }
      const uint32_t off = cidx * kChunkBytes;
      const uint32_t expected = std::min<uint32_t>(kChunkBytes, fsize - off);
      if (dlen != expected) return;
      if (dl_obj.bitmap[cidx] == 0u) {
        std::memcpy(dl_obj.bytes.data() + off, chunk_buf, dlen);
        dl_obj.bitmap[cidx] = 1u;
        ++dl_obj.chunks_received;
        dl_obj.last_progress_at = SteadyClock::now();
        if (dl_obj.in_flight_remaining > 0u) --dl_obj.in_flight_remaining;
        if (dl_obj.chunks_received >= dl_obj.num_chunks) {
          dl_obj.ready_to_finalize = true;
        }
      }
    };

    apply_chunk(s.dl);
    apply_chunk(s.pf);
    for (auto& b : s.bg) apply_chunk(b);
    if (!s.save_dl.waiting_meta) {
      apply_chunk(s.save_dl);
    }
  }
}

void ApplyIncomingRemoteStateLocked(State& s, const RemoteStateMsg& msg, int64_t one_way_ms) {
  const bool same_action = (msg.action_id == s.last_applied_action_id);
  const auto recv_t = (msg.recv_time != SteadyClock::time_point{}) ? msg.recv_time : SteadyClock::now();
  const uint32_t compensated_pos_ms =
      msg.paused ? msg.pos_ms
                 : static_cast<uint32_t>(std::max<int64_t>(0, static_cast<int64_t>(msg.pos_ms) +
                                                                  one_way_ms));

  // Any received room DJ state satisfies initial room-join hello retries!
  s.hello_retries_left = 0;
  s.we_are_dj = false;
  s.room_dj_vip = msg.src_vip;
  s.current_action_id = msg.action_id;
  s.last_applied_action_id = msg.action_id;
  s.last_dj_summary = msg.sender_name + ": " +
                      (msg.kind == kStateKindGameDefault ? "Game Music" : msg.display_name);

  if (msg.kind == kStateKindGameDefault) {
    if (same_action) return;
    s.has_sync_lock = false;
    s.last_remote_custom_offer = RemoteCustomOffer{};
    ReturnToGameMusicLocked(s, /*broadcast=*/false, msg.sender_name);
    harmony::notice::Post("Lobby Jukebox (" + msg.sender_name + "): Game Music", 3.5);
    return;
  }

  if (msg.kind == kStateKindBuiltin) {
    if (same_action) return;
    s.has_sync_lock = false;
    s.last_remote_custom_offer = RemoteCustomOffer{};
    ParkDownloadLocked(s);
    const int bi = FindBuiltinByCueLocked(s, msg.track_id);
    if (bi >= 0) {
      QueueBuiltinIndexLocked(s, bi, /*show_toast=*/true, /*broadcast=*/false, msg.sender_name);
    } else {
      harmony::notice::Post("Lobby Jukebox (" + msg.sender_name + "): Missing DLC track " +
                                msg.display_name,
                            4.0);
    }
    return;
  }

  if (msg.kind == kStateKindCustom) {
    const std::string ext = ToLowerAscii(msg.track_id);
    if (!IsAllowedExtString(ext) || msg.file_size == 0u || msg.file_size > kMaxSharedFileBytes ||
        msg.track_hash == 0u) {
      return;
    }
    if (msg.track_hash != s.song_owner_hash) {
      // Whoever shares a song with us first is its owner (a guest DJ may pass it on later).
      s.song_owner_hash = msg.track_hash;
      s.song_owner_vip = msg.src_vip;
    }
    s.last_remote_custom_offer.valid = true;
    s.last_remote_custom_offer.src_vip = msg.src_vip;
    s.last_remote_custom_offer.track_hash = msg.track_hash;
    s.last_remote_custom_offer.file_size = msg.file_size;
    s.last_remote_custom_offer.ext = ext;
    s.last_remote_custom_offer.display_name =
        msg.display_name.empty() ? "Shared Track" : msg.display_name;
    s.last_remote_custom_offer.sender_name = msg.sender_name;

    // 0. If we are currently downloading or finalizing this exact song, refresh anchor & wait!
    if (s.finalizing_hash == msg.track_hash && s.finalizing_size == msg.file_size) {
      return;
    }
    if (s.dl.active && s.dl.track_hash == msg.track_hash && s.dl.file_size == msg.file_size) {
      s.dl.action_id = msg.action_id;
      s.dl.sender_pos_ms = compensated_pos_ms;
      s.dl.sender_pos_anchor = recv_t;
      s.dl.sender_paused = msg.paused;
      return;
    }

    // 1. Already playing this exact shared/local track? Perform sub-200ms continuous drift lock!
    if (s.active_source == ActiveSource::kCustomFile && s.ma_sound_loaded &&
        s.active_custom_ext == ext && !s.active_custom_path.empty()) {
      std::error_code ec;
      if (std::filesystem::file_size(s.active_custom_path, ec) == msg.file_size) {
        bool same = false;
        if (s.active_custom_index >= 0 &&
            s.active_custom_index < static_cast<int>(s.custom_tracks.size())) {
          auto& ct = s.custom_tracks[s.active_custom_index];
          if (ct.has_hash && ct.content_hash == msg.track_hash) same = true;
        }
        const auto expected_cache = CacheFilePathFor(s.cache_dir, msg.track_hash, msg.file_size, ext);
        if (s.active_custom_path == expected_cache) same = true;
        if (same) {
          const int64_t elapsed_ms =
              msg.paused ? 0
                         : std::max<int64_t>(
                               0, std::chrono::duration_cast<std::chrono::milliseconds>(
                                      SteadyClock::now() - recv_t)
                                      .count());
          float expected_sec =
              static_cast<float>(static_cast<int64_t>(compensated_pos_ms) + elapsed_ms) / 1000.0f;
          const float len_sec = s.cached_length_sec;
          if (len_sec > 0.5f) {
            expected_sec = std::fmod(expected_sec, len_sec);
            if (expected_sec < 0.0f) expected_sec += len_sec;
          }
          const float local_sec = CurrentCustomPosSecLocked(s);
          float drift_sec = expected_sec - local_sec;
          if (len_sec > 1.0f) {
            if (drift_sec > len_sec * 0.5f) drift_sec -= len_sec;
            if (drift_sec < -len_sec * 0.5f) drift_sec += len_sec;
          }
          s.has_sync_lock = true;
          s.last_drift_ms = static_cast<int>(std::round(drift_sec * 1000.0f));

          // Snap-seek if drifted > 200ms (or on explicit seek/pause toggle); keep smooth below 200ms!
          const float snap_thresh = same_action ? 0.20f : 0.12f;
          if (std::fabs(drift_sec) > snap_thresh) {
            AudioCmd cmd;
            cmd.kind = AudioCmdKind::kSeek;
            cmd.play_gen = s.play_gen;
            cmd.float_arg = expected_sec;
            PushAudioCmdLocked(s, std::move(cmd));
            s.cached_cursor_sec = expected_sec;
            s.cached_cursor_at = SteadyClock::now();
          }

          if (msg.paused && !s.custom_paused) {
            AudioCmd cmd;
            cmd.kind = AudioCmdKind::kSetPaused;
            cmd.play_gen = s.play_gen;
            cmd.bool_arg = true;
            PushAudioCmdLocked(s, std::move(cmd));
            s.custom_paused = true;
            s.custom_playing = false;
            s.want_mute_music.store(false, std::memory_order_release);
          } else if (!msg.paused && s.custom_paused) {
            AudioCmd cmd;
            cmd.kind = AudioCmdKind::kSetPaused;
            cmd.play_gen = s.play_gen;
            cmd.bool_arg = false;
            PushAudioCmdLocked(s, std::move(cmd));
            s.custom_paused = false;
            s.custom_playing = true;
            s.want_mute_music.store(true, std::memory_order_release);
          }
          return;
        }
      }
    }

    // Ignore duplicate heartbeats if we declined downloading (custom sharing off).
    if (same_action && !s.lobby_share_custom) return;

    // 2. Check if we already own an identical copy in local music/ folder (0 bytes transferred!)
    const int local_idx = FindCustomByHashLocked(s, msg.track_hash, msg.file_size);
    if (local_idx >= 0) {
      ParkDownloadLocked(s);
      const auto path = s.custom_tracks[local_idx].full_path;
      const auto disp = s.custom_tracks[local_idx].display_name;
      const auto key = s.custom_tracks[local_idx].rel_key;
      s.has_sync_lock = true;
      s.last_drift_ms = 0;
      PlayCustomFileDirectLocked(s, path, disp, ext, local_idx, key, /*is_shared_cache=*/false,
                                 msg.sender_name, compensated_pos_ms, recv_t, msg.paused,
                                 /*show_toast=*/!same_action, /*broadcast=*/false);
      return;
    }

    // 3. Check if already cached in user_data/jukebox_cache/ (0 bytes transferred!)
    const auto cache_path = CacheFilePathFor(s.cache_dir, msg.track_hash, msg.file_size, ext);
    std::error_code ec;
    if (std::filesystem::exists(cache_path, ec) &&
        std::filesystem::file_size(cache_path, ec) == msg.file_size) {
      ParkDownloadLocked(s);
      const std::string disp = msg.display_name.empty() ? "Shared Track" : msg.display_name;
      s.has_sync_lock = true;
      s.last_drift_ms = 0;
      PlayCustomFileDirectLocked(s, cache_path, disp, ext, -1, "", /*is_shared_cache=*/true,
                                 msg.sender_name, compensated_pos_ms, recv_t, msg.paused,
                                 /*show_toast=*/!same_action, /*broadcast=*/false);
      return;
    }

    // 4. Not cached locally -> start automatic P2P chunk download from sender!
    if (!s.lobby_share_custom) {
      if (!same_action) {
        harmony::notice::Post("Lobby Jukebox (" + msg.sender_name + "): " + msg.display_name +
                                  " (custom sharing off)",
                              3.5);
      }
      return;
    }

    SharedDownload dl;
    dl.active = true;
    dl.ready_to_finalize = false;
    dl.src_vip = msg.src_vip;
    dl.action_id = msg.action_id;
    dl.track_hash = msg.track_hash;
    dl.file_size = msg.file_size;
    dl.sender_pos_ms = compensated_pos_ms;
    dl.sender_pos_anchor = recv_t;
    dl.sender_paused = msg.paused;
    dl.ext = ext;
    dl.display_name = msg.display_name.empty() ? "Shared Track" : msg.display_name;
    dl.sender_name = msg.sender_name;
    dl.num_chunks = (msg.file_size + kChunkBytes - 1u) / kChunkBytes;
    dl.chunks_received = 0;
    SharedDownload parked = TakeParkedLocked(s, msg.track_hash, msg.file_size);
    if (parked.active && parked.bitmap.size() == dl.num_chunks && parked.bytes.size() == msg.file_size) {
      // An early or background download of this song is still running: carry on from there.
      dl.bitmap = std::move(parked.bitmap);
      dl.bytes = std::move(parked.bytes);
      dl.chunks_received = parked.chunks_received;
      dl.ready_to_finalize = parked.ready_to_finalize;
      REXLOG_INFO("[jukebox] '{}' was {}/{} pre-fetched; finishing it now", dl.display_name,
                  dl.chunks_received, dl.num_chunks);
    } else {
      dl.bitmap.assign(dl.num_chunks, 0u);
      dl.bytes.resize(msg.file_size);
    }
    const auto now = SteadyClock::now();
    dl.started_at = now;
    dl.last_progress_at = now;
    dl.last_req_at = SteadyClock::time_point{};
    dl.in_flight_remaining = 0;
    ParkDownloadLocked(s);  // a different song was still downloading: finish it in the background
    s.dl = std::move(dl);

    const float mb = static_cast<float>(msg.file_size) / (1024.0f * 1024.0f);
    char mb_buf[32];
    std::snprintf(mb_buf, sizeof(mb_buf), "%.1f MB", mb);
    REXLOG_INFO("[jukebox] Downloading shared track '{}' ({}) from {}...", s.dl.display_name,
                mb_buf, msg.sender_name);
    harmony::notice::Post("Lobby Jukebox: Syncing '" + s.dl.display_name + "' (" + mb_buf +
                              ") from " + msg.sender_name + "...",
                          4.0);
  }
}

void FinalizeDownloadLocked(State& s) {
  auto& dl = s.dl;
  if (!dl.active || !dl.ready_to_finalize) return;

  // Hand off hash verification, cache disk write, and miniaudio open+seek+play to the
  // dedicated native host worker thread — NEVER stalls or crashes an Xbox 360 guest thread!
  ++s.play_gen;
  AudioCmd cmd;
  cmd.kind = AudioCmdKind::kFinalizeSyncDl;
  cmd.play_gen = s.play_gen;
  cmd.track_hash = dl.track_hash;
  cmd.file_size = dl.file_size;
  cmd.ext = dl.ext;
  cmd.display_name = dl.display_name;
  cmd.sender_name = dl.sender_name;
  cmd.anchor_pos_ms = dl.sender_pos_ms;
  cmd.anchor_time =
      (dl.sender_pos_anchor != SteadyClock::time_point{}) ? dl.sender_pos_anchor : dl.started_at;
  cmd.bool_arg = dl.sender_paused;
  cmd.raw_bytes = std::move(dl.bytes);

  s.finalizing_hash = dl.track_hash;
  s.finalizing_size = dl.file_size;
  s.has_sync_lock = true;
  s.last_drift_ms = 0;
  CancelDownloadLocked(s);
  PushAudioCmdLocked(s, std::move(cmd));
}

void FinalizeSaveDownloadLocked(State& s) {
  auto& sd = s.save_dl;
  if (!sd.active || !sd.ready_to_finalize) return;

  AudioCmd cmd;
  cmd.kind = AudioCmdKind::kFinalizeSaveDl;
  cmd.track_hash = sd.track_hash;
  cmd.file_size = sd.file_size;
  cmd.ext = sd.ext;
  cmd.display_name = sd.display_name;
  cmd.sender_name = sd.sender_name;
  cmd.raw_bytes = std::move(sd.bytes);

  sd = SaveDownload{};
  PushAudioCmdLocked(s, std::move(cmd));
}

void RefreshNextQueueLocked(State& s);  // DJ side of the early next-song download (below)
void AdvanceAfterSongEndLocked(State& s);

// Pumps Room-Tied P2P Jukebox sync & Lobby Songs catalog/download packets safely OUTSIDE S().mutex.
void PumpLobbySyncOnGameThread() {
  if (!harmony::netplay::online::Connected()) return;

  // Query live room + peers + hosting status outside S().mutex!
  const std::string host_room = harmony::netplay::online::RoomCode();
  const std::string joined_room = harmony::netplay::online::JoinedRoom();
  const std::string room_code = !host_room.empty() ? host_room : joined_room;
  const bool is_room_host = !host_room.empty();
  const bool is_session_host = harmony::netplay::sessions::IsHosting();
  const std::vector<uint8_t> local_mod_rules =
      is_session_host ? harmony::mod_tiers::EncodeLocalModSettings() : std::vector<uint8_t>{};
  const auto peers = harmony::netplay::online::Peers();

  int reachable_count = 0;
  for (const auto& p : peers) {
    if (p.reachable) ++reachable_count;
  }

  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> outbox;
  bool apply_host_rules = false;
  std::vector<uint8_t> apply_host_rules_payload;
  std::string apply_host_rules_name;
  const auto now = SteadyClock::now();

  {
    std::lock_guard lock(S().mutex);
    auto& s = S();
    if (!s.initialized) {
      s.last_reachable_peers = reachable_count;
      return;
    }

    // ---- 0. Room-Tied Lifecycle Tracking ----
    if (room_code != s.active_room_code || is_room_host != s.room_is_host) {
      s.active_room_code = room_code;
      s.room_is_host = is_room_host;
      s.delayed_state_unicasts.clear();
      if (room_code.empty()) {
        // Left the room cleanly.
        s.we_are_dj = false;
        s.room_dj_vip = 0u;
        s.last_applied_action_id = 0u;
        s.has_sync_lock = false;
        s.last_drift_ms = 0;
        s.hello_retries_left = 0;
        s.shared_from_sender.clear();
        s.known_peer_vips.clear();
        s.peer_catalogs.clear();
        s.last_remote_custom_offer = RemoteCustomOffer{};
      } else if (is_room_host) {
        // Hosted a new room: automatically bind whatever music the host is already playing!
        if (s.lobby_sync && s.active_source != ActiveSource::kGameDefault && !s.we_are_dj) {
          MarkLocalDjBroadcastLocked(s);
        }
      } else {
        // Joined a friend's room: immediately pull the room's active song & timestamp!
        s.we_are_dj = false;
        s.room_dj_vip = 0u;
        s.last_applied_action_id = 0u;
        s.has_sync_lock = false;
        s.last_drift_ms = 0;
        s.pending_req_catalogs = true;
        if (s.lobby_sync) {
          s.pending_send_hello = true;
          s.hello_retries_left = 4;
          s.next_hello_retry_at = now + std::chrono::milliseconds(650);
        }
      }
    }

    if (peers.empty()) {
      s.last_reachable_peers = 0;
      s.known_peer_vips.clear();
      s.peer_catalogs.clear();
      s.last_remote_custom_offer = RemoteCustomOffer{};
      return;
    }

    // Prune peer catalogs & known VIPs belonging to peers who left the online room.
    std::unordered_set<uint32_t> cur_vips;
    cur_vips.reserve(peers.size());
    for (const auto& p : peers) cur_vips.insert(p.vip);

    for (auto it = s.peer_catalogs.begin(); it != s.peer_catalogs.end();) {
      if (cur_vips.find(it->first) == cur_vips.end()) {
        it = s.peer_catalogs.erase(it);
      } else {
        ++it;
      }
    }

    // Detect brand-new peers joining the room (even before direct P2P finishes — relay works immediately!).
    std::vector<uint32_t> new_peer_vips;
    for (const auto& p : peers) {
      if (s.known_peer_vips.find(p.vip) == s.known_peer_vips.end()) {
        new_peer_vips.push_back(p.vip);
      }
    }
    s.known_peer_vips = std::move(cur_vips);

    if (!new_peer_vips.empty()) {
      s.pending_req_catalogs = true;
      if (s.lobby_sync) {
        // If we are Room Host with music already playing, auto-bind it to the room for the joiner!
        if (s.room_is_host && !s.we_are_dj && s.active_source != ActiveSource::kGameDefault) {
          MarkLocalDjBroadcastLocked(s);
        }
        if (s.we_are_dj && s.current_action_id != 0u) {
          const auto pkt = BuildStatePacketLocked(s);
          for (uint32_t vip : new_peer_vips) {
            outbox.emplace_back(vip, pkt);
            // Schedule a 600ms follow-up unicast in case hole-punching just settled!
            if (s.delayed_state_unicasts.size() < 16u) {
              s.delayed_state_unicasts.emplace_back(vip, now + std::chrono::milliseconds(600));
            }
          }
        } else {
          s.pending_send_hello = true;
          s.hello_retries_left = std::max(s.hello_retries_left, 4);
          s.next_hello_retry_at = now + std::chrono::milliseconds(650);
        }
      }
    }
    s.last_reachable_peers = reachable_count;

    // ---- A0. Live Mid-Stage Host Rules Sync (God Mode, Infinite Mana, QoL Sliders) ----
    if (is_session_host && !local_mod_rules.empty()) {
      const bool rules_changed = (local_mod_rules != s.last_sent_host_rules);
      const bool rules_periodic =
          (now - s.last_host_rules_sent_at >= std::chrono::seconds(3));
      if (rules_changed || !new_peer_vips.empty() || rules_periodic) {
        s.last_sent_host_rules = local_mod_rules;
        s.last_host_rules_sent_at = now;
        const auto pkt = BuildHostRulesPacket(local_mod_rules, harmony::netplay::Gamertag());
        for (const auto& p : peers) {
          outbox.emplace_back(p.vip, pkt);
        }
      }
    } else if (s.has_pending_host_rules) {
      apply_host_rules = true;
      apply_host_rules_payload = std::move(s.pending_host_rules_payload);
      apply_host_rules_name = std::move(s.pending_host_rules_name);
      s.has_pending_host_rules = false;
    }

    // ---- A. Opt-In Room-Tied Live Jukebox Sync ----
    if (s.lobby_sync) {
      if (s.has_pending_remote_state) {
        RemoteStateMsg msg = std::move(s.pending_remote_state);
        s.has_pending_remote_state = false;
        const int64_t one_way_ms = LookupPeerOneWayMs(peers, msg.src_vip);
        ApplyIncomingRemoteStateLocked(s, msg, one_way_ms);
      }

      if (s.dl.active && s.dl.ready_to_finalize) {
        FinalizeDownloadLocked(s);
      }

      const bool retry_hello =
          (!s.we_are_dj && s.hello_retries_left > 0 && now >= s.next_hello_retry_at);
      if (s.pending_send_hello || retry_hello) {
        s.pending_send_hello = false;
        if (retry_hello) {
          --s.hello_retries_left;
          s.next_hello_retry_at = now + std::chrono::milliseconds(700);
        }
        const auto pkt = BuildHelloPacket();
        for (const auto& p : peers) {
          outbox.emplace_back(p.vip, pkt);
        }
      }

      // Send any scheduled 600ms follow-up unicast for recently joined peers.
      while (!s.delayed_state_unicasts.empty() && now >= s.delayed_state_unicasts.front().second) {
        const uint32_t dst = s.delayed_state_unicasts.front().first;
        s.delayed_state_unicasts.pop_front();
        if (s.we_are_dj && s.current_action_id != 0u) {
          outbox.emplace_back(dst, BuildStatePacketLocked(s));
        }
      }

      // 2.0-second live DJ sync heartbeat keeps every opted-in client locked within ±200ms!
      const bool due_heartbeat =
          s.we_are_dj && s.current_action_id != 0u &&
          (now - s.last_heartbeat_at >= std::chrono::seconds(2));
      if (s.pending_broadcast_state || due_heartbeat) {
        s.pending_broadcast_state = false;
        s.last_heartbeat_at = now;
        const auto pkt = BuildStatePacketLocked(s);
        for (const auto& p : peers) {
          outbox.emplace_back(p.vip, pkt);
        }
      }

      if (s.pending_reply_hello_vip != 0u) {
        const uint32_t dst = s.pending_reply_hello_vip;
        s.pending_reply_hello_vip = 0u;
        if (s.room_is_host && !s.we_are_dj && s.active_source != ActiveSource::kGameDefault) {
          MarkLocalDjBroadcastLocked(s);
        }
        if (s.we_are_dj && s.current_action_id != 0u) {
          outbox.emplace_back(dst, BuildStatePacketLocked(s));
        }
      }

      if (s.dl.active && !s.dl.ready_to_finalize) {
        if (now - s.dl.last_progress_at > std::chrono::seconds(15)) {
          const std::string name = s.dl.display_name;
          CancelDownloadLocked(s);
          harmony::notice::Post("Lobby Jukebox: Transfer timed out for '" + name + "'", 3.5);
        } else {
          const bool window_done = (s.dl.in_flight_remaining == 0u);
          const bool retry_due =
              (s.dl.last_req_at == SteadyClock::time_point{}) ||
              (now - s.dl.last_req_at >= std::chrono::milliseconds(175));
          if (window_done || retry_due) {
            std::vector<uint32_t> missing;
            missing.reserve(kReqWindowChunks);
            for (uint32_t i = 0; i < s.dl.num_chunks && missing.size() < kReqWindowChunks; ++i) {
              if (s.dl.bitmap[i] == 0u) missing.push_back(i);
            }
            if (!missing.empty()) {
              s.dl.last_req_at = now;
              s.dl.in_flight_remaining = static_cast<uint32_t>(missing.size());
              outbox.emplace_back(
                  s.dl.src_vip, BuildChunkReqPacket(s.dl.track_hash, s.dl.file_size, missing));
            }
          }
        }
      }

      // ---- Early download of the DJ's next song ----
      RefreshNextQueueLocked(s);
      if (s.pf_serve_hash != 0u &&
          (s.last_hint_at == SteadyClock::time_point{} || now - s.last_hint_at >= std::chrono::seconds(6))) {
        s.last_hint_at = now;
        const auto pkt = BuildNextHintPacketLocked(s);
        for (const auto& p : peers) {
          outbox.emplace_back(p.vip, pkt);
        }
      }
      if (s.has_pending_hint) {
        RemoteCustomOffer h = std::move(s.pending_hint);
        s.has_pending_hint = false;
        // A guest DJ playing someone else's song still takes the owner's hints.
        const bool takes_hints = !s.we_are_dj || s.active_custom_index < 0;
        if (takes_hints && s.lobby_share_custom && h.track_hash != s.last_hint_hash) {
          s.last_hint_hash = h.track_hash;
          std::error_code ec;
          const auto cache_path = CacheFilePathFor(s.cache_dir, h.track_hash, h.file_size, h.ext);
          const bool cached = std::filesystem::exists(cache_path, ec) &&
                              std::filesystem::file_size(cache_path, ec) == h.file_size;
          const bool live = s.dl.active && s.dl.track_hash == h.track_hash;
          if (!cached && !live && FindCustomByHashLocked(s, h.track_hash, h.file_size) < 0) {
            SharedDownload pf = TakeParkedLocked(s, h.track_hash, h.file_size);
            if (s.pf.active) {  // the hint changed (skip, shuffle): finish the old one in the background
              SharedDownload old = std::move(s.pf);
              s.pf = SharedDownload{};
              ParkLocked(s, std::move(old));
            }
            if (pf.active && pf.bytes.size() == h.file_size) {
              pf.src_vip = h.src_vip;
              pf.last_progress_at = now;
              pf.last_req_at = SteadyClock::time_point{};
              pf.in_flight_remaining = 0;
              s.pf = std::move(pf);
              REXLOG_INFO("[jukebox] Next song '{}' was already {}/{} downloaded in the background",
                          s.pf.display_name, s.pf.chunks_received, s.pf.num_chunks);
            } else {
              pf = SharedDownload{};
              pf.active = true;
              pf.src_vip = h.src_vip;
              pf.track_hash = h.track_hash;
              pf.file_size = h.file_size;
              pf.ext = h.ext;
              pf.display_name = h.display_name.empty() ? "Shared Track" : h.display_name;
              pf.sender_name = h.sender_name;
              pf.num_chunks = (h.file_size + kChunkBytes - 1u) / kChunkBytes;
              pf.bitmap.assign(pf.num_chunks, 0u);
              pf.bytes.resize(h.file_size);
              pf.started_at = now;
              pf.last_progress_at = now;
              s.pf = std::move(pf);
              REXLOG_INFO("[jukebox] Prefetching next song '{}' ({} bytes) from {}", s.pf.display_name,
                          h.file_size, h.sender_name);
            }
          }
        }
      }
      if (s.pf.active && s.pf.ready_to_finalize) {
        AudioCmd cmd;
        cmd.kind = AudioCmdKind::kFinalizePrefetch;
        cmd.track_hash = s.pf.track_hash;
        cmd.file_size = s.pf.file_size;
        cmd.ext = s.pf.ext;
        cmd.display_name = s.pf.display_name;
        cmd.sender_name = s.pf.sender_name;
        cmd.raw_bytes = std::move(s.pf.bytes);
        s.pf = SharedDownload{};
        PushAudioCmdLocked(s, std::move(cmd));
      } else if (s.pf.active && !s.dl.active) {  // the live song always goes first
        if (now - s.pf.last_progress_at > std::chrono::seconds(20)) {
          REXLOG_INFO("[jukebox] Early download of '{}' stalled; it will stream when it plays",
                      s.pf.display_name);
          s.pf = SharedDownload{};
          s.last_hint_hash = 0;  // the next hint may try again
        } else {
          const bool window_done = (s.pf.in_flight_remaining == 0u);
          const bool retry_due = (s.pf.last_req_at == SteadyClock::time_point{}) ||
                                 (now - s.pf.last_req_at >= std::chrono::milliseconds(175));
          if (window_done || retry_due) {
            std::vector<uint32_t> missing;
            missing.reserve(kReqWindowChunks);
            for (uint32_t i = 0; i < s.pf.num_chunks && missing.size() < kReqWindowChunks; ++i) {
              if (s.pf.bitmap[i] == 0u) missing.push_back(i);
            }
            if (!missing.empty()) {
              s.pf.last_req_at = now;
              s.pf.in_flight_remaining = static_cast<uint32_t>(missing.size());
              outbox.emplace_back(s.pf.src_vip,
                                  BuildChunkReqPacket(s.pf.track_hash, s.pf.file_size, missing));
            }
          }
        }
      }
    }

    // ---- A2. Downloads a song change cut off, finished one at a time in the background ----
    if (s.lobby_sync && s.lobby_share_custom) {
      for (auto it = s.bg.begin(); it != s.bg.end();) {
        if (it->ready_to_finalize) {
          AudioCmd cmd;
          cmd.kind = AudioCmdKind::kFinalizePrefetch;
          cmd.bool_arg = true;  // background, not the next song
          cmd.track_hash = it->track_hash;
          cmd.file_size = it->file_size;
          cmd.ext = it->ext;
          cmd.display_name = it->display_name;
          cmd.sender_name = it->sender_name;
          cmd.raw_bytes = std::move(it->bytes);
          it = s.bg.erase(it);
          PushAudioCmdLocked(s, std::move(cmd));
        } else {
          ++it;
        }
      }
      if (!s.bg.empty() && !s.dl.active && !s.pf.active) {  // live song and next song go first
        auto& b = s.bg.front();
        if (now - b.last_progress_at > std::chrono::seconds(30)) {
          REXLOG_INFO("[jukebox] Background download of '{}' stalled; dropped", b.display_name);
          s.bg.pop_front();
        } else {
          const bool window_done = (b.in_flight_remaining == 0u);
          const bool retry_due = (b.last_req_at == SteadyClock::time_point{}) ||
                                 (now - b.last_req_at >= std::chrono::milliseconds(175));
          if (window_done || retry_due) {
            std::vector<uint32_t> missing;
            missing.reserve(kReqWindowChunks);
            for (uint32_t i = 0; i < b.num_chunks && missing.size() < kReqWindowChunks; ++i) {
              if (b.bitmap[i] == 0u) missing.push_back(i);
            }
            if (!missing.empty()) {
              b.last_req_at = now;
              b.in_flight_remaining = static_cast<uint32_t>(missing.size());
              outbox.emplace_back(b.src_vip, BuildChunkReqPacket(b.track_hash, b.file_size, missing));
            }
          }
        }
      }
    }

    // ---- A3. Song-end handback between a guest DJ and the song's owner ----
    if (s.lobby_sync) {
      if (s.pending_end_req_send) {
        s.pending_end_req_send = false;
        if (s.song_owner_vip != 0u) {
          outbox.emplace_back(s.song_owner_vip, BuildSongEndedPacket(s.song_owner_hash));
        }
      }
      if (s.ended_req_action != 0u) {
        if (s.last_applied_action_id != s.ended_req_action || s.we_are_dj) {
          s.ended_req_action = 0u;  // the owner (or someone) changed the music
        } else if (now - s.ended_req_at > std::chrono::seconds(3)) {
          s.ended_req_action = 0u;
          REXLOG_INFO("[jukebox] No answer from the song's owner; carrying on here");
          AdvanceAfterSongEndLocked(s);
        }
      }
      if (s.has_pending_end_req) {
        s.has_pending_end_req = false;
        const int idx = s.active_custom_index;
        const bool mine = !s.we_are_dj && s.active_source == ActiveSource::kCustomFile &&
                          s.ma_sound_loaded && idx >= 0 && idx < static_cast<int>(s.custom_tracks.size()) &&
                          s.custom_tracks[idx].has_hash &&
                          s.custom_tracks[idx].content_hash == s.pending_end_req_hash;
        if (mine) {
          REXLOG_INFO("[jukebox] '{}' ended for the lobby DJ; playing the next song for everyone",
                      s.custom_tracks[idx].display_name);
          s.end_hold_gen = 0u;
          AdvanceAfterSongEndLocked(s);
        }
      }
      if (s.end_hold_gen != 0u) {
        if (s.end_hold_gen != s.play_gen || s.we_are_dj) {
          s.end_hold_gen = 0u;
        } else if (now >= s.end_hold_until) {
          s.end_hold_gen = 0u;
          LoopSyncedSongLocked(s);  // nobody asked for the next song: the DJ keeps this one
        }
      }
    } else {
      s.ended_req_action = 0u;
      s.end_hold_gen = 0u;
      s.has_pending_end_req = false;
    }

    // ---- B. P2P Lobby Song Catalog Exchange ----
    if (s.pending_req_catalogs) {
      s.pending_req_catalogs = false;
      const auto pkt = BuildCatalogReqPacket();
      for (const auto& p : peers) {
        outbox.emplace_back(p.vip, pkt);
      }
    }

    if (!s.pending_catalog_reply_vips.empty()) {
      const uint32_t dst = s.pending_catalog_reply_vips.front();
      s.pending_catalog_reply_vips.pop_front();
      auto pages = BuildCatalogPagePacketsLocked(s);
      for (auto& pkt : pages) {
        outbox.emplace_back(dst, std::move(pkt));
      }
    }

    // ---- C. Handle Incoming On-Demand File Requests (on game thread, never recv thread) ----
    if (!s.pending_file_reqs.empty()) {
      const auto req = s.pending_file_reqs.front();
      s.pending_file_reqs.pop_front();
      const std::string sender = harmony::netplay::Gamertag();
      if (!s.lobby_share_custom || req.track_idx >= s.custom_tracks.size()) {
        outbox.emplace_back(req.src_vip,
                            BuildFileMetaPacket(req.track_idx, false, 0u, 0u, sender, "", ""));
      } else {
        auto& ct = s.custom_tracks[req.track_idx];
        std::vector<uint8_t> data;
        if (ct.file_size != req.expected_size ||
            !ReadWholeFileCapped(ct.full_path, kMaxSharedFileBytes, &data)) {
          outbox.emplace_back(req.src_vip,
                              BuildFileMetaPacket(req.track_idx, false, 0u, 0u, sender, "", ""));
        } else {
          const uint64_t h = Fnv1a64(data.data(), data.size());
          ct.content_hash = h;
          ct.has_hash = true;
          ct.file_size = static_cast<uint32_t>(data.size());
          s.dl_serve_hash = h;
          s.dl_serve_size = ct.file_size;
          s.dl_serve_bytes = std::move(data);
          outbox.emplace_back(req.src_vip,
                              BuildFileMetaPacket(req.track_idx, true, s.dl_serve_size,
                                                  s.dl_serve_hash, sender, ct.ext, ct.display_name));
        }
      }
    }

    // ---- D. Background Save-to-music/ Downloader (independent of live playback!) ----
    if (s.save_dl.active && s.save_dl.ready_to_finalize) {
      FinalizeSaveDownloadLocked(s);
    }

    if (!s.save_dl.active && !s.save_queue.empty()) {
      const auto item = s.save_queue.front();
      s.save_queue.pop_front();
      SaveDownload sd;
      sd.active = true;
      sd.src_vip = item.src_vip;
      sd.track_idx = item.track_idx;
      sd.file_size = item.file_size;
      sd.ext = item.ext;
      sd.display_name = item.display_name;
      sd.sender_name = item.sender_name;
      sd.started_at = now;
      sd.last_progress_at = now;
      if (item.track_hash != 0u && item.file_size > 0u && item.file_size <= kMaxSharedFileBytes) {
        sd.waiting_meta = false;
        sd.track_hash = item.track_hash;
        sd.num_chunks = (item.file_size + kChunkBytes - 1u) / kChunkBytes;
        sd.bitmap.assign(sd.num_chunks, 0u);
        sd.bytes.resize(item.file_size);
      } else {
        sd.waiting_meta = true;
        sd.last_req_at = now;
        outbox.emplace_back(item.src_vip, BuildFileReqPacket(item.track_idx, item.file_size));
      }
      s.save_dl = std::move(sd);
    }

    if (s.save_dl.active && !s.save_dl.ready_to_finalize) {
      if (s.save_dl.waiting_meta) {
        if (now - s.save_dl.started_at > std::chrono::seconds(6)) {
          const std::string name = s.save_dl.display_name;
          s.save_dl = SaveDownload{};
          harmony::notice::Post("Jukebox: Could not fetch '" + name + "' from peer", 3.5);
        } else if (now - s.save_dl.last_req_at >= std::chrono::milliseconds(1500)) {
          s.save_dl.last_req_at = now;
          outbox.emplace_back(s.save_dl.src_vip,
                              BuildFileReqPacket(s.save_dl.track_idx, s.save_dl.file_size));
        }
      } else {
        if (now - s.save_dl.last_progress_at > std::chrono::seconds(15)) {
          const std::string name = s.save_dl.display_name;
          s.save_dl = SaveDownload{};
          harmony::notice::Post("Jukebox: Download timed out for '" + name + "'", 3.5);
        } else {
          const bool window_done = (s.save_dl.in_flight_remaining == 0u);
          const bool retry_due =
              (s.save_dl.last_req_at == SteadyClock::time_point{}) ||
              (now - s.save_dl.last_req_at >= std::chrono::milliseconds(175));
          if (window_done || retry_due) {
            std::vector<uint32_t> missing;
            missing.reserve(kReqWindowChunks);
            for (uint32_t i = 0; i < s.save_dl.num_chunks && missing.size() < kReqWindowChunks;
                 ++i) {
              if (s.save_dl.bitmap[i] == 0u) missing.push_back(i);
            }
            if (!missing.empty()) {
              s.save_dl.last_req_at = now;
              s.save_dl.in_flight_remaining = static_cast<uint32_t>(missing.size());
              outbox.emplace_back(
                  s.save_dl.src_vip,
                  BuildChunkReqPacket(s.save_dl.track_hash, s.save_dl.file_size, missing));
            }
          }
        }
      }
    }

    // ---- E. Gently pace outbound chunk serving (DJ stream + Lobby Songs downloads) ----
    if (!s.serve_queue.empty()) {
      const uint32_t first_vip = s.serve_queue.front().dst_vip;
      bool is_direct = false;
      for (const auto& p : peers) {
        if (p.vip == first_vip) {
          is_direct = p.direct;
          break;
        }
      }
      const auto pace_ms = std::chrono::milliseconds(is_direct ? 15 : 25);
      const int max_burst = is_direct ? 8 : 4;
      if (now - s.last_serve_tick_at >= pace_ms) {
        s.last_serve_tick_at = now;
        for (int sent = 0; sent < max_burst && !s.serve_queue.empty(); ++sent) {
          const auto job = s.serve_queue.front();
          s.serve_queue.pop_front();
          const std::vector<uint8_t>* src_buf = nullptr;
          if (job.track_hash == s.serving_hash && job.file_size == s.serving_size &&
              s.serving_bytes.size() == job.file_size) {
            src_buf = &s.serving_bytes;
          } else if (s.lobby_share_custom && job.track_hash == s.dl_serve_hash &&
                     job.file_size == s.dl_serve_size &&
                     s.dl_serve_bytes.size() == job.file_size) {
            src_buf = &s.dl_serve_bytes;
          } else if (job.track_hash == s.pf_serve_hash && job.file_size == s.pf_serve_size &&
                     s.pf_serve_bytes.size() == job.file_size) {
            src_buf = &s.pf_serve_bytes;
          } else {
            src_buf = FindRecentServeLocked(s, job.track_hash, job.file_size);
          }
          if (!src_buf) continue;
          const uint32_t off = job.chunk_index * kChunkBytes;
          if (off >= job.file_size) continue;
          const uint16_t len = static_cast<uint16_t>(
              std::min<uint32_t>(kChunkBytes, job.file_size - off));
          outbox.emplace_back(job.dst_vip,
                              BuildChunkDataPacket(job.track_hash, job.file_size, job.chunk_index,
                                                   src_buf->data() + off, len));
        }
      }
    }
  }

  if (apply_host_rules && harmony::mod_tiers::HostOverrideSettings().has_value()) {
    harmony::mod_tiers::ModSettings ms;
    if (harmony::mod_tiers::DecodeModSettings(apply_host_rules_payload, &ms)) {
      harmony::mod_tiers::SetHostOverride(ms, std::move(apply_host_rules_name));
    }
  }

  for (const auto& [dst_vip, pkt] : outbox) {
    harmony::netplay::online::Send(dst_vip, kJukeboxNetPort, kJukeboxNetPort, pkt.data(),
                                   pkt.size());
  }
}

// ---- Context Resolution & Override Helpers -------------------------------------

std::string ResolveOverrideSpecLocked(const State& s, const ContextInfo& ctx) {
  if (!ctx.in_stage) {
    return s.menu_override;
  }
  const int ch_idx = ctx.chapter - 1;
  if (ctx.is_boss) {
    if (ch_idx >= 0 && ch_idx < kNumChapters && !s.ch_boss_overrides[ch_idx].empty()) {
      return s.ch_boss_overrides[ch_idx];
    }
    return s.global_boss_override;
  }
  if (ch_idx >= 0 && ch_idx < kNumChapters) {
    return s.ch_stage_overrides[ch_idx];
  }
  return {};
}

void ApplyTrackSpecLocked(State& s, const std::string& spec, bool allow_same_custom_keep) {
  if (spec.empty()) {
    if (s.active_source != ActiveSource::kGameDefault) {
      ReturnToGameMusicLocked(s, /*broadcast=*/false);
    }
    return;
  }
  constexpr std::string_view kCustomPrefix = "custom:";
  constexpr std::string_view kBuiltinPrefix = "builtin:";
  if (spec.size() > kCustomPrefix.size() &&
      spec.compare(0, kCustomPrefix.size(), kCustomPrefix) == 0) {
    const std::string key = spec.substr(kCustomPrefix.size());
    if (allow_same_custom_keep && s.custom_playing && !s.custom_paused &&
        s.active_custom_key == key) {
      return;
    }
    const int idx = FindCustomByKeyLocked(s, key);
    if (idx >= 0) {
      // An override / locked song is that place's theme: it repeats like the game's own music.
      s.next_play_pinned = true;
      PlayCustomIndexLocked(s, idx, /*show_toast=*/false, /*broadcast=*/false);
      s.next_play_pinned = false;
    } else if (s.active_source != ActiveSource::kGameDefault) {
      ReturnToGameMusicLocked(s, /*broadcast=*/false);
    }
    return;
  }
  if (spec.size() > kBuiltinPrefix.size() &&
      spec.compare(0, kBuiltinPrefix.size(), kBuiltinPrefix) == 0) {
    const std::string cue = spec.substr(kBuiltinPrefix.size());
    const int idx = FindBuiltinByCueLocked(s, cue);
    if (idx >= 0) {
      QueueBuiltinIndexLocked(s, idx, /*show_toast=*/false, /*broadcast=*/false);
    } else if (s.active_source != ActiveSource::kGameDefault) {
      ReturnToGameMusicLocked(s, /*broadcast=*/false);
    }
    return;
  }
}

void ApplyContextPolicyLocked(State& s, const ContextInfo& ctx) {
  // While opted into Lobby Sync with an active synced lobby track (either ours or a teammate's),
  // keep the lobby's synced track playing across stage/menu transitions!
  if (s.lobby_sync && (s.we_are_dj || !s.shared_from_sender.empty() || s.dl.active)) {
    return;
  }
  switch (s.play_mode) {
    case PlayMode::kDefaultAndOverrides: {
      const std::string spec = ResolveOverrideSpecLocked(s, ctx);
      ApplyTrackSpecLocked(s, spec, /*allow_same_custom_keep=*/true);
      break;
    }
    case PlayMode::kLockSelected: {
      if (!s.locked_spec.empty()) {
        ApplyTrackSpecLocked(s, s.locked_spec, /*allow_same_custom_keep=*/true);
      }
      break;
    }
    case PlayMode::kShuffleCustom: {
      if (!s.custom_tracks.empty() && !s.custom_playing && !s.custom_paused) {
        const int idx = PickShuffledCustomIndexLocked(s, s.active_custom_index);
        if (idx >= 0) {
          PlayCustomIndexLocked(s, idx, /*show_toast=*/true, /*broadcast=*/s.lobby_sync);
        }
      }
      break;
    }
    case PlayMode::kShuffleBuiltin: {
      if (!s.builtin_tracks.empty()) {
        const int cur = FindBuiltinByCueLocked(s, s.active_builtin_cue);
        const int idx = PickShuffledBuiltinIndexLocked(s, cur);
        if (idx >= 0) {
          QueueBuiltinIndexLocked(s, idx, /*show_toast=*/true, /*broadcast=*/s.lobby_sync);
        }
      }
      break;
    }
    case PlayMode::kShuffleCombined: {
      if (!s.custom_playing && !s.custom_paused) {
        PlayShuffledCombinedLocked(s, /*show_toast=*/true, /*broadcast=*/s.lobby_sync);
      } else if (s.active_source == ActiveSource::kBuiltinTrack) {
        PlayShuffledCombinedLocked(s, /*show_toast=*/true, /*broadcast=*/s.lobby_sync);
      }
      break;
    }
  }
}

// ---- Guest Memory Readers (Xbox 360 Big-Endian MSVC std::string) ---------------

bool ReadGuestMsvcString(rex::memory::Memory* mem, uint32_t str_obj_addr, std::string* out_text,
                         uint32_t* out_cstr_guest_ptr = nullptr) {
  if (!mem || !str_obj_addr) return false;
  const auto* len_p = mem->TranslateVirtual<const uint8_t*>(str_obj_addr + 20u);
  const auto* cap_p = mem->TranslateVirtual<const uint8_t*>(str_obj_addr + 24u);
  if (!len_p || !cap_p) return false;
  const uint32_t len = rex::memory::load_and_swap<uint32_t>(len_p);
  const uint32_t cap = rex::memory::load_and_swap<uint32_t>(cap_p);
  if (len > 256u) return false;

  uint32_t data_addr = str_obj_addr + 4u;
  if (cap >= 16u) {
    const auto* ptr_p = mem->TranslateVirtual<const uint8_t*>(str_obj_addr + 4u);
    if (!ptr_p) return false;
    data_addr = rex::memory::load_and_swap<uint32_t>(ptr_p);
  }
  if (!data_addr) return false;
  if (out_cstr_guest_ptr) *out_cstr_guest_ptr = data_addr;
  if (out_text) {
    if (len == 0u) {
      out_text->clear();
    } else {
      const char* chars = mem->TranslateVirtual<const char*>(data_addr);
      if (!chars) return false;
      out_text->assign(chars, len);
      while (!out_text->empty() && out_text->back() == '\0') out_text->pop_back();
    }
  }
  return true;
}

uint32_t ReadBgmManagerAddr(rex::memory::Memory* mem) {
  if (!mem) return 0u;
  const auto* p = mem->TranslateVirtual<const uint8_t*>(kBgmManagerPtrAddr);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

int ReadCurrentStageChapter(rex::memory::Memory* mem) {
  const int from_tiers = harmony::mod_tiers::ActiveChapter();
  if (from_tiers >= 1 && from_tiers <= kNumChapters) return from_tiers;
  if (!mem) return 0;
  const auto* sm_ptr_p = mem->TranslateVirtual<const uint8_t*>(kStageManagerPtrAddr);
  if (!sm_ptr_p) return 0;
  const uint32_t sm = rex::memory::load_and_swap<uint32_t>(sm_ptr_p);
  if (!sm) return 0;
  const auto* idx_p = mem->TranslateVirtual<const uint8_t*>(sm + 16u);
  if (!idx_p) return 0;
  const uint32_t idx = rex::memory::load_and_swap<uint32_t>(idx_p);
  return (idx < static_cast<uint32_t>(kNumChapters)) ? static_cast<int>(idx + 1u) : 0;
}

void HarvestBuiltinTracksFromGuest(rex::memory::Memory* mem, uint32_t bgm_mgr) {
  if (!mem || !bgm_mgr) return;
  const auto* begin_p = mem->TranslateVirtual<const uint8_t*>(bgm_mgr + 12u);
  const auto* end_p = mem->TranslateVirtual<const uint8_t*>(bgm_mgr + 16u);
  if (!begin_p || !end_p) return;
  const uint32_t vec_begin = rex::memory::load_and_swap<uint32_t>(begin_p);
  const uint32_t vec_end = rex::memory::load_and_swap<uint32_t>(end_p);
  if (!vec_begin || vec_end <= vec_begin) return;
  const size_t count = std::min<size_t>((vec_end - vec_begin) / 4u, 256u);

  {
    std::lock_guard lock(S().mutex);
    if (count == S().last_harvested_bgm_count && !S().builtin_tracks.empty()) {
      return;
    }
  }

  std::vector<BuiltinTrack> found;
  found.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const auto* slot_p =
        mem->TranslateVirtual<const uint8_t*>(vec_begin + static_cast<uint32_t>(i * 4u));
    if (!slot_p) continue;
    const uint32_t entry_addr = rex::memory::load_and_swap<uint32_t>(slot_p);
    if (!entry_addr) continue;

    const auto* dlc_p = mem->TranslateVirtual<const uint8_t*>(entry_addr + 0u);
    const auto* id_p = mem->TranslateVirtual<const uint8_t*>(entry_addr + 4u);
    if (!dlc_p || !id_p) continue;

    BuiltinTrack bt;
    bt.vec_index = static_cast<int>(i);
    bt.dlc_pkg_id = rex::memory::load_and_swap<uint32_t>(dlc_p);
    bt.bgm_id = rex::memory::load_and_swap<uint32_t>(id_p);

    std::string raw_title;
    ReadGuestMsvcString(mem, entry_addr + 8u, &raw_title);
    if (!ReadGuestMsvcString(mem, entry_addr + 36u, &bt.cue_name, &bt.cue_guest_ptr) ||
        bt.cue_name.empty()) {
      continue;
    }
    if (!ReadGuestMsvcString(mem, entry_addr + 64u, nullptr, &bt.bank_guest_ptr) ||
        !bt.bank_guest_ptr) {
      continue;
    }

    const std::string clean_title = SanitizeAsciiTitle(raw_title);
    if (!clean_title.empty()) {
      bt.title = clean_title;
    } else if (const char* fb = FallbackTitleForCue(bt.cue_name)) {
      bt.title = fb;
    } else {
      bt.title = bt.cue_name;
    }

    bt.display_label = bt.title;
    if (bt.dlc_pkg_id != 0u) {
      bt.display_label += " [DLC]";
    }
    found.push_back(std::move(bt));
  }

  if (found.empty()) return;
  {
    std::lock_guard lock(S().mutex);
    S().last_harvested_bgm_count = count;
    S().builtin_tracks = std::move(found);
    REXLOG_INFO("[jukebox] Discovered {} built-in HoD + DLC BGM tracks from BgmManager",
                S().builtin_tracks.size());
  }
}

void OpenMusicFolderInExplorer(const std::filesystem::path& dir) {
#if defined(_WIN32)
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  // IMPORTANT: Never call ShellExecuteW on the DX12/ImGui render thread — it pumps Win32/COM
  // messages synchronously, which can re-enter ImGui::Draw() or stall focus transitions!
  // Launching explorer.exe via CreateProcessW is completely out-of-process and non-blocking.
  wchar_t win_dir[MAX_PATH] = {};
  std::wstring explorer_exe = L"explorer.exe";
  const UINT n = GetWindowsDirectoryW(win_dir, MAX_PATH);
  if (n > 0 && n < MAX_PATH) {
    explorer_exe = std::wstring(win_dir, n) + L"\\explorer.exe";
  }
  std::wstring cmd = L"\"" + explorer_exe + L"\" \"" + dir.wstring() + L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(explorer_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                     CREATE_DEFAULT_ERROR_MODE, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
#else
  (void)dir;
#endif
}

std::string FormatTimeSec(float sec) {
  if (sec < 0.0f || !std::isfinite(sec)) sec = 0.0f;
  const int total = static_cast<int>(sec);
  const int mins = total / 60;
  const int secs = total % 60;
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%d:%02d", mins, secs);
  return std::string(buf);
}

std::string SpecToFriendlyLabelLocked(const State& s, const std::string& spec) {
  if (spec.empty()) return "(Game Default)";
  constexpr std::string_view kCustomPrefix = "custom:";
  constexpr std::string_view kBuiltinPrefix = "builtin:";
  if (spec.size() > kCustomPrefix.size() &&
      spec.compare(0, kCustomPrefix.size(), kCustomPrefix) == 0) {
    const std::string key = spec.substr(kCustomPrefix.size());
    const int idx = FindCustomByKeyLocked(s, key);
    if (idx >= 0) return "[Custom] " + s.custom_tracks[idx].display_name;
    return "[Custom - missing] " + key;
  }
  if (spec.size() > kBuiltinPrefix.size() &&
      spec.compare(0, kBuiltinPrefix.size(), kBuiltinPrefix) == 0) {
    const std::string cue = spec.substr(kBuiltinPrefix.size());
    const int idx = FindBuiltinByCueLocked(s, cue);
    if (idx >= 0) return "[HoD] " + s.builtin_tracks[idx].display_label;
    return "[HoD] " + cue;
  }
  return "(Game Default)";
}

bool DrawOverridePickerLocked(const char* combo_id, State& s, std::string* spec_in_out) {
  bool changed = false;
  const std::string preview = SpecToFriendlyLabelLocked(s, *spec_in_out);
  if (ImGui::BeginCombo(combo_id, preview.c_str())) {
    if (ImGui::Selectable("(Game Default)", spec_in_out->empty())) {
      spec_in_out->clear();
      changed = true;
    }
    if (!s.custom_tracks.empty()) {
      ImGui::Separator();
      ImGui::TextDisabled("-- Custom music/ Tracks --");
      for (const auto& ct : s.custom_tracks) {
        const std::string spec = "custom:" + ct.rel_key;
        const bool sel = (*spec_in_out == spec);
        const std::string label = "[Custom] " + ct.display_name + "##" + ct.rel_key;
        if (ImGui::Selectable(label.c_str(), sel)) {
          *spec_in_out = spec;
          changed = true;
        }
        if (sel) ImGui::SetItemDefaultFocus();
      }
    }
    if (!s.builtin_tracks.empty()) {
      ImGui::Separator();
      ImGui::TextDisabled("-- Built-in HoD + DLC Tracks --");
      for (const auto& bt : s.builtin_tracks) {
        const std::string spec = "builtin:" + bt.cue_name;
        const bool sel = (*spec_in_out == spec);
        const std::string label = "[HoD] " + bt.display_label + "##" + bt.cue_name;
        if (ImGui::Selectable(label.c_str(), sel)) {
          *spec_in_out = spec;
          changed = true;
        }
        if (sel) ImGui::SetItemDefaultFocus();
      }
    }
    ImGui::EndCombo();
  }
  return changed;
}

const char* PlayModeLabel(PlayMode m) {
  switch (m) {
    case PlayMode::kDefaultAndOverrides: return "Game Default + Stage/Boss Overrides";
    case PlayMode::kLockSelected: return "Lock Selected Track (Everywhere)";
    case PlayMode::kShuffleCustom: return "Shuffle Custom music/ Only";
    case PlayMode::kShuffleBuiltin: return "Shuffle Built-in HoD + DLC Only";
    case PlayMode::kShuffleCombined: return "Shuffle All (Custom + Built-in)";
  }
  return "Game Default + Stage/Boss Overrides";
}

// The song the DJ already picked (and advertised to the lobby) to play after this one.
MusicChoice TakeQueuedNextLocked(State& s) {
  if (s.queued_for_gen == 0 || s.queued_for_gen != s.play_gen) return MusicChoice{};
  const int idx = s.queued_next_idx;
  const int bidx = s.queued_next_builtin;
  s.queued_for_gen = 0;
  s.queued_next_idx = -1;
  s.queued_next_builtin = -1;
  if (bidx >= 0 && bidx < static_cast<int>(s.builtin_tracks.size())) return {true, false, bidx};
  if (idx < 0 || idx >= static_cast<int>(s.custom_tracks.size()) || idx == s.active_custom_index) {
    return MusicChoice{};
  }
  return {true, true, idx};
}

void StepTrackLocked(State& s, int delta, bool show_toast) {
  MusicChoice c = (delta > 0) ? TakeQueuedNextLocked(s) : MusicChoice{};  // what the lobby fetched early
  if (!c.valid) c = PickNextLocked(s, delta);
  if (!PlayChoiceLocked(s, c, show_toast, /*broadcast=*/s.lobby_sync)) {
    if (show_toast) {
      harmony::notice::Post("Jukebox: No tracks available yet (wait for title screen or add music/)",
                            3.0);
    }
    return;
  }
  if (s.play_mode == PlayMode::kLockSelected) {
    s.locked_spec = c.is_custom ? "custom:" + s.custom_tracks[c.idx].rel_key
                                : "builtin:" + s.builtin_tracks[c.idx].cue_name;
    SaveConfigLocked(s);
  }
}


// ---- Transport shared by the F6 tab, the mini player and the hotkeys ------------------------

enum class MiniPlayerMode : int {
  kOff = 0,
  kAlways = 1,
  kWhilePlaying = 2,  // a jukebox song (custom or picked HoD track) is on, or F6 is open
  kPopUp = 3,         // a few seconds after each song change / button, or F6 is open
};

constexpr const char* kMiniPlayerModeLabels[] = {
    "Off",
    "Always",
    "While jukebox music plays",
    "Pop up on song change",
};

bool ShuffleOnLocked(const State& s) {
  return s.shuffle || s.play_mode == PlayMode::kShuffleCustom ||
         s.play_mode == PlayMode::kShuffleBuiltin || s.play_mode == PlayMode::kShuffleCombined;
}

bool LoopWantedLocked(const State& s) { return s.repeat_one || s.active_is_pinned; }

void PushLoopingLocked(State& s) {
  if (!s.ma_sound_loaded) return;
  AudioCmd cmd;
  cmd.kind = AudioCmdKind::kSetLooping;
  cmd.bool_arg = LoopWantedLocked(s);
  PushAudioCmdLocked(s, std::move(cmd));
}


// DJ: pick the song that plays after this one now, load it for serving, and tell the lobby so
// guests fetch it into their cache while this one plays (no silence at the song change).
void RefreshNextQueueLocked(State& s) {
  const int n = static_cast<int>(s.custom_tracks.size());
  // A guest took over our song (pause/play/seek): keep queuing and advertising the next one,
  // unless another player who has the songs already does.
  const auto now = SteadyClock::now();
  const bool owner_listening =
      !s.we_are_dj && s.has_sync_lock &&
      (s.last_foreign_hint_at == SteadyClock::time_point{} ||
       now - s.last_foreign_hint_at > std::chrono::seconds(8));
  const bool custom_queue = s.lobby_sync && (s.we_are_dj || owner_listening) &&
                            s.active_source == ActiveSource::kCustomFile &&
                            s.ma_sound_loaded && !LoopWantedLocked(s) && s.active_custom_index >= 0 &&
                            (n > 1 || !s.builtin_tracks.empty());
  // A HoD song we picked (it moves on by itself): queue the next song too, so a custom song
  // after it is already on the guests' side.
  const int cur_hod = s.active_source == ActiveSource::kBuiltinTrack
                          ? FindBuiltinByCueLocked(s, s.active_builtin_cue)
                          : -1;
  const bool hod_queue = s.lobby_sync && s.we_are_dj && cur_hod >= 0 && !s.repeat_one &&
                         s.builtin_next_at != SteadyClock::time_point{} && n > 0;
  const bool can_queue = custom_queue || hod_queue;
  const int cur_key = custom_queue ? s.active_custom_index : -2 - cur_hod;  // what the queue follows
  auto clear_serve = [&]() {
    RememberServeLocked(s, s.pf_serve_hash, s.pf_serve_size, std::move(s.pf_serve_bytes));
    s.pf_serve_hash = 0;
    s.pf_serve_size = 0;
    s.pf_serve_bytes.clear();
    s.pf_serve_ext.clear();
    s.pf_serve_display.clear();
  };
  if (!can_queue) {
    s.queued_for_gen = 0;
    s.queued_next_idx = -1;
    s.queued_next_builtin = -1;
    s.queued_after_idx = -1;
    if (s.pf_serve_hash != 0u) clear_serve();
    return;
  }
  if (s.queued_for_gen == s.play_gen && s.queued_shuffle == ShuffleOnLocked(s)) return;
  if (s.queued_after_idx == cur_key && s.queued_shuffle == ShuffleOnLocked(s) &&
      ((s.queued_next_idx >= 0 && s.pf_serve_hash != 0u) || s.queued_next_builtin >= 0)) {
    s.queued_for_gen = s.play_gen;  // same song re-synced (a guest took over): keep its next song
    return;
  }
  s.queued_for_gen = s.play_gen;
  s.queued_after_idx = cur_key;
  s.queued_shuffle = ShuffleOnLocked(s);
  const MusicChoice next = PickNextLocked(s, +1);
  s.queued_next_idx = (next.valid && next.is_custom) ? next.idx : -1;
  s.queued_next_builtin = (next.valid && !next.is_custom) ? next.idx : -1;
  clear_serve();
  if (s.queued_next_idx < 0 || s.queued_next_idx == s.active_custom_index) return;  // HoD songs need no download
  auto& ct = s.custom_tracks[s.queued_next_idx];
  std::vector<uint8_t> data;
  if (!ReadWholeFileCapped(ct.full_path, kMaxSharedFileBytes, &data)) return;  // too big to share
  ct.content_hash = Fnv1a64(data.data(), data.size());
  ct.has_hash = true;
  ct.file_size = static_cast<uint32_t>(data.size());
  s.pf_serve_hash = ct.content_hash;
  s.pf_serve_size = ct.file_size;
  s.pf_serve_ext = ct.ext;
  s.pf_serve_display = ct.display_name;
  s.pf_serve_bytes = std::move(data);
  s.last_hint_at = SteadyClock::time_point{};  // advertise it on this pump
  REXLOG_INFO("[jukebox] Next song queued for the lobby: '{}'", ct.display_name);
}

// Toasts only when the mini player can't show the change itself.
bool ToastsWantedLocked(const State& s) {
  return s.mini_player_mode == static_cast<int>(MiniPlayerMode::kOff);
}

void SeekCustomLocked(State& s, float sec) {
  if (!s.ma_sound_loaded) return;
  // Never exactly at the end: the worker wraps the length to 0:00, and a song's last frame ends it.
  if (s.cached_length_sec > 1.0f) sec = std::clamp(sec, 0.0f, s.cached_length_sec - 0.5f);
  sec = std::max(sec, 0.0f);
  s.cached_cursor_sec = sec;
  s.cached_cursor_at = SteadyClock::now();
  AudioCmd cmd;
  cmd.kind = AudioCmdKind::kSeek;
  cmd.play_gen = s.play_gen;
  cmd.float_arg = sec;
  PushAudioCmdLocked(s, std::move(cmd));
  if (s.lobby_sync) MarkLocalDjBroadcastLocked(s);
}

void SetCustomPausedLocked(State& s, bool paused) {
  if (!s.ma_sound_loaded) return;
  if (paused) s.cached_cursor_sec = CurrentCustomPosSecLocked(s);
  s.cached_cursor_at = SteadyClock::now();
  AudioCmd cmd;
  cmd.kind = AudioCmdKind::kSetPaused;
  cmd.play_gen = s.play_gen;
  cmd.bool_arg = paused;
  PushAudioCmdLocked(s, std::move(cmd));
  s.custom_paused = paused;
  s.custom_playing = !paused;
  s.want_mute_music.store(!paused, std::memory_order_release);
  s.poked_at = SteadyClock::now();
  if (s.lobby_sync) MarkLocalDjBroadcastLocked(s);
}

// Play/Pause: pauses or resumes a custom song; with nothing loaded, starts one.
void TogglePlayPauseLocked(State& s, bool show_toast) {
  if (s.ma_sound_loaded) {
    const bool pause = !s.custom_paused;
    SetCustomPausedLocked(s, pause);
    if (show_toast) {
      harmony::notice::Post(pause ? "Jukebox: Paused (Game BGM restored)" : "Jukebox: Resumed", 2.5);
    }
    return;
  }
  // Nothing of ours loaded: start the player's source (from the top, or shuffled).
  if (s.active_source == ActiveSource::kBuiltinTrack) {
    StepTrackLocked(s, +1, show_toast);
    return;
  }
  s.active_custom_index = -1;
  StepTrackLocked(s, +1, show_toast);
}

// Prev: more than 3 s into a custom song restarts it (like any music player); otherwise the
// song that played before it (shuffle history), else the previous one in the list.
void PrevTrackLocked(State& s, bool show_toast) {
  if (s.ma_sound_loaded && CurrentCustomPosSecLocked(s) > 3.0f) {
    SeekCustomLocked(s, 0.0f);
    s.poked_at = SteadyClock::now();
    return;
  }
  if (s.active_source == ActiveSource::kCustomFile && ShuffleOnLocked(s)) {
    while (!s.custom_history.empty()) {
      const int idx = s.custom_history.back();
      s.custom_history.pop_back();
      if (idx < 0 || idx >= static_cast<int>(s.custom_tracks.size()) || idx == s.active_custom_index) {
        continue;
      }
      s.navigating_back = true;
      PlayCustomIndexLocked(s, idx, show_toast, /*broadcast=*/s.lobby_sync);
      s.navigating_back = false;
      return;
    }
  }
  StepTrackLocked(s, -1, show_toast);
}

// A custom song reached its end (it only ends when it is not set to repeat).
void AdvanceAfterSongEndLocked(State& s) {
  const bool toast = ToastsWantedLocked(s);
  if (s.custom_tracks.empty()) {
    SeekCustomLocked(s, 0.0f);  // a shared song with no local list: play it again
    SetCustomPausedLocked(s, false);
    return;
  }
  StepTrackLocked(s, +1, toast);  // the queued (early-fetched) song, else the source's next one
}

// A custom song reached its end on this machine (worker flag, game thread).
void OnCustomSongEndedLocked(State& s) {
  if (!s.lobby_sync) {
    AdvanceAfterSongEndLocked(s);
    return;
  }
  const bool own_file = s.active_custom_index >= 0;
  if (s.we_are_dj) {
    if (!own_file && s.song_owner_vip != 0u && s.serving_hash != 0u &&
        s.serving_hash == s.song_owner_hash) {
      // We took over a friend's song (pause/play/seek) and don't have their list: the owner picks
      // the next song (and has already sent it to us early). Stop being DJ and ask for it.
      s.ended_req_action = s.current_action_id != 0u ? s.current_action_id : 1u;
      s.ended_req_at = SteadyClock::now();
      s.we_are_dj = false;
      s.pending_end_req_send = true;
      REXLOG_INFO("[jukebox] '{}' ended; asking its owner to play the next song",
                  s.active_custom_display);
      return;
    }
    AdvanceAfterSongEndLocked(s);
    return;
  }
  if (own_file) {
    // Our song while a friend is DJ: wait a moment for their "play the next one" before looping.
    s.end_hold_gen = s.play_gen;
    s.end_hold_until = SteadyClock::now() + std::chrono::milliseconds(1500);
    return;
  }
  LoopSyncedSongLocked(s);
}

constexpr const char* kMusicSourceLabels[] = {"Custom", "HoD + DLC", "Both"};

// Player source buttons: which songs Play / Next / Prev / Shuffle / auto-next use. The song that
// plays now keeps playing; the next one comes from the new source.
void SetMusicSourceLocked(State& s, int src, bool show_toast) {
  src = std::clamp(src, 0, 2);
  const bool changed = (src != s.music_source);
  s.music_source = src;
  // A shuffle Play Mode (F6) follows the buttons too.
  if (s.play_mode == PlayMode::kShuffleCustom || s.play_mode == PlayMode::kShuffleBuiltin ||
      s.play_mode == PlayMode::kShuffleCombined) {
    s.play_mode = src == kSrcCustom ? PlayMode::kShuffleCustom
                : src == kSrcBuiltin ? PlayMode::kShuffleBuiltin
                                     : PlayMode::kShuffleCombined;
  }
  // Pick (and advertise) the next song again from the new source; the "same song re-synced"
  // shortcut in RefreshNextQueueLocked must not keep the old pick.
  s.queued_for_gen = 0;
  s.queued_after_idx = -1;
  s.queued_next_idx = -1;
  s.queued_next_builtin = -1;
  s.poked_at = SteadyClock::now();
  SaveConfigLocked(s);
  if (show_toast) {
    harmony::notice::Post(std::string("Jukebox: playing from ") + kMusicSourceLabels[src], 2.5);
  }
  // A new source changes the song at once (its next song, or a random one with Shuffle).
  // Pressing the source already lit only starts music when none of it is playing (or resumes it).
  const bool on_custom = s.active_source == ActiveSource::kCustomFile && s.ma_sound_loaded;
  const bool on_hod = s.active_source == ActiveSource::kBuiltinTrack;
  const bool fits = (on_custom && src != kSrcBuiltin) || (on_hod && src != kSrcCustom);
  if (!changed && fits) {
    if (on_custom && s.custom_paused) SetCustomPausedLocked(s, false);
    return;
  }
  StepTrackLocked(s, +1, show_toast);
}

// The three source buttons (lit = chosen).
bool DrawMusicSourceButtonsLocked(State& s, const char* id_suffix, bool compact) {
  const int cur = std::clamp(s.music_source, 0, 2);
  bool clicked = false;
  for (int i = 0; i < 3; ++i) {
    if (i > 0) ImGui::SameLine();
    const bool on = (i == cur);
    if (on) {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.28f, 0.90f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.65f, 0.36f, 0.95f));
    }
    const std::string lbl = std::string(kMusicSourceLabels[i]) + "##src" + std::to_string(i) + id_suffix;
    if (compact ? ImGui::SmallButton(lbl.c_str()) : ImGui::Button(lbl.c_str())) {
      SetMusicSourceLocked(s, i, /*show_toast=*/false);
      clicked = true;
    }
    if (on) ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) {
      static const char* kTips[] = {
          "Play, Next, Prev, Shuffle and the next song use only your music/ folder.",
          "Play, Next, Prev, Shuffle and the next song use only HoD's own soundtrack + DLC songs.\n"
          "HoD songs loop in the game's player; the jukebox moves on after the time set in\n"
          "the mini player settings (F6 > Jukebox).",
          "Your music/ folder and HoD's soundtrack + DLC together (in order: your songs, then\n"
          "HoD's; with Shuffle, one mixed pool)."};
      ImGui::SetTooltip("%s", kTips[i]);
    }
  }
  return clicked;
}

void ToggleShuffleLocked(State& s, bool show_toast) {
  s.shuffle = !s.shuffle;
  s.queued_for_gen = 0;  // pick (and advertise) the next song again
  s.poked_at = SteadyClock::now();
  SaveConfigLocked(s);
  if (show_toast) harmony::notice::Post(s.shuffle ? "Jukebox: Shuffle ON" : "Jukebox: Shuffle OFF", 2.5);
}

void ToggleRepeatLocked(State& s, bool show_toast) {
  s.repeat_one = !s.repeat_one;
  s.poked_at = SteadyClock::now();
  PushLoopingLocked(s);
  SaveConfigLocked(s);
  if (show_toast) {
    harmony::notice::Post(s.repeat_one ? "Jukebox: Repeat song ON" : "Jukebox: Repeat song OFF (next song plays)",
                          2.5);
  }
}

void SetVolumeLocked(State& s, int pct) {
  s.custom_volume = std::clamp(pct, 0, 100);
  s.poked_at = SteadyClock::now();
  if (s.ma_sound_loaded) {
    AudioCmd cmd;
    cmd.kind = AudioCmdKind::kSetVolume;
    cmd.float_arg = static_cast<float>(s.custom_volume) / 100.0f;
    PushAudioCmdLocked(s, std::move(cmd));
  }
  SaveConfigLocked(s);
}

// F6 > Jukebox and F6 > HUD: the mini player's own settings.
bool DrawMiniPlayerSettingsLocked(State& s, const char* id_suffix) {
  bool changed = false;
  int mode = std::clamp(s.mini_player_mode, 0, 3);
  ImGui::SetNextItemWidth(220.0f);
  const std::string label = std::string("Mini music player##mini_player") + id_suffix;
  if (ImGui::Combo(label.c_str(), &mode, kMiniPlayerModeLabels, 4)) {
    s.mini_player_mode = mode;
    s.poked_at = SteadyClock::now();
    SaveConfigLocked(s);
    changed = true;
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "A small now-playing box: song, time, shuffle / repeat / volume.\n"
        "Click its buttons with the mouse (keyboard/mouse players: Numpad + hands the mouse\n"
        "to the player and back, or open F6). Keys:\n"
        "  Numpad 5 play/pause, Numpad 4 / 6 previous / next (F10 next too),\n"
        "  Numpad 8 / 2 volume up / down, Numpad 7 shuffle, Numpad 9 repeat song,\n"
        "  Numpad 0 show / hide this box, Numpad + mouse to the player.\n"
        "Keys can be changed in harmonyrecomp.toml (bind_music_*). Move or resize it with\n"
        "F6 > HUD > Unlock layout. Only on your screen.");
  }
  int mins = s.builtin_song_sec;
  ImGui::SetNextItemWidth(220.0f);
  const std::string hod_label = std::string("HoD songs: next song after##hod_sec") + id_suffix;
  const std::string hod_fmt = mins <= 0 ? std::string("never (loop)")
                                    : std::to_string(mins / 60) + ":" + (mins % 60 < 10 ? "0" : "") +
                                          std::to_string(mins % 60);
  if (ImGui::SliderInt(hod_label.c_str(), &mins, 0, 600, hod_fmt.c_str())) {
    s.builtin_song_sec = mins <= 0 ? 0 : std::max(mins / 15 * 15, 30);
    SaveConfigLocked(s);
    changed = true;
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("HoD's own songs loop inside the game's player and never end by themselves.\n"
                      "The jukebox moves on to the next song after this long (0 = keep looping).\n"
                      "Songs picked by a Stage/Boss override or Lock Selected always loop.");
  }
  return changed;
}

}  // namespace

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& exe_dir) {
  std::lock_guard lock(S().mutex);
  auto& s = S();
  s.config_path = user_data_root / "jukebox.toml";
  s.cache_dir = user_data_root / "jukebox_cache";

  std::filesystem::path mdir = exe_dir / "music";
  if (!exe_dir.empty() && ToLowerAscii(PathToUtf8(exe_dir.filename())) == "game" &&
      exe_dir.has_parent_path()) {
    mdir = exe_dir.parent_path() / "music";
  }
  std::error_code ec;
  auto canon = std::filesystem::weakly_canonical(mdir, ec);
  s.music_dir = ec ? mdir : canon;

  EnsureMusicFolderReadme(s.music_dir);
  std::filesystem::create_directories(s.cache_dir, ec);
  LoadConfigLocked(s);
  ScanMusicFolderLocked(s);
  PruneSharedCacheLocked(s);
  s.initialized = true;
  s.force_reapply_context = true;
  if (s.lobby_sync) {
    s.pending_send_hello = true;
  }

  if (!s.worker_running) {
    s.worker_stop = false;
    s.worker_running = true;
    s.worker_thread = std::thread(&AudioWorkerMain);
  }

  REXLOG_INFO(
      "[jukebox] Initialized (music_dir={}, custom_tracks={}, cached_shared={}, lobby_sync={}, "
      "mode={}, vol={}%)",
      PathToUtf8(s.music_dir), s.custom_tracks.size(), s.cached_shared_count,
      s.lobby_sync ? "on" : "off", static_cast<int>(s.play_mode), s.custom_volume);
}

void StartNetSync() {
  {
    std::lock_guard lock(S().mutex);
    if (S().net_listening) return;
    S().net_listening = true;
  }
  harmony::netplay::online::Listen(kJukeboxNetPort, &OnNetPacket);
  REXLOG_INFO("[jukebox] Lobby Sync P2P channel listening on virtual UDP port {}", kJukeboxNetPort);
}

void Shutdown() {
  bool was_listening = false;
  {
    std::lock_guard lock(S().mutex);
    was_listening = S().net_listening;
    S().net_listening = false;
  }
  if (was_listening) {
    harmony::netplay::online::Unlisten(kJukeboxNetPort);
  }

  std::thread worker_to_join;
  {
    std::lock_guard lock(S().mutex);
    auto& s = S();
    CancelAllDownloadsLocked(s);
    s.recent_serve.clear();
    StopCustomLocked(s);
    s.serving_bytes.clear();
    s.dl_serve_bytes.clear();
    s.serve_queue.clear();
    s.peer_catalogs.clear();
    s.save_dl = SaveDownload{};
    s.save_queue.clear();
    s.pending_catalog_reply_vips.clear();
    s.pending_file_reqs.clear();
    s.audio_cmds.clear();
    s.worker_stop = true;
    s.worker_running = false;
    s.worker_cv.notify_all();
    worker_to_join = std::move(s.worker_thread);
    s.initialized = false;
  }
  if (worker_to_join.joinable()) {
    worker_to_join.join();
  }
}

namespace {
// The music keys sit on the numpad: typing digits into a text box (Loot viewer search, palette
// name, jukebox filter) must not change the music.
bool TypingInUi() { return ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput; }
}  // namespace

void NextTrackHotkey() {
  std::lock_guard lock(S().mutex);
  StepTrackLocked(S(), +1, /*show_toast=*/ToastsWantedLocked(S()));
}

void PrevTrackHotkey() {
  if (TypingInUi()) return;
  std::lock_guard lock(S().mutex);
  PrevTrackLocked(S(), /*show_toast=*/ToastsWantedLocked(S()));
}

void TogglePlayPauseHotkey() {
  if (TypingInUi()) return;
  std::lock_guard lock(S().mutex);
  TogglePlayPauseLocked(S(), /*show_toast=*/ToastsWantedLocked(S()));
}

void VolumeStepHotkey(int delta_pct) {
  if (TypingInUi()) return;
  std::lock_guard lock(S().mutex);
  auto& s = S();
  SetVolumeLocked(s, s.custom_volume + delta_pct);
  if (ToastsWantedLocked(s)) {
    harmony::notice::Post("Jukebox volume: " + std::to_string(s.custom_volume) + "%", 1.5);
  }
}

void ToggleShuffleHotkey() {
  if (TypingInUi()) return;
  std::lock_guard lock(S().mutex);
  ToggleShuffleLocked(S(), /*show_toast=*/ToastsWantedLocked(S()));
}

void ToggleRepeatHotkey() {
  if (TypingInUi()) return;
  std::lock_guard lock(S().mutex);
  ToggleRepeatLocked(S(), /*show_toast=*/ToastsWantedLocked(S()));
}

void ToggleMiniPlayerHotkey() {
  if (TypingInUi()) return;
  std::lock_guard lock(S().mutex);
  auto& s = S();
  // Off <-> the last shown mode (While jukebox music plays by default).
  static int last_on = static_cast<int>(MiniPlayerMode::kWhilePlaying);
  if (s.mini_player_mode != static_cast<int>(MiniPlayerMode::kOff)) {
    last_on = s.mini_player_mode;
    s.mini_player_mode = static_cast<int>(MiniPlayerMode::kOff);
    harmony::notice::Post("Mini music player hidden (Numpad 0 shows it)", 2.5);
  } else {
    s.mini_player_mode = last_on;
    // "While playing" with nothing playing would show nothing: show it for sure.
    if (s.active_source == ActiveSource::kGameDefault &&
        s.mini_player_mode == static_cast<int>(MiniPlayerMode::kWhilePlaying)) {
      s.mini_player_mode = static_cast<int>(MiniPlayerMode::kAlways);
    }
  }
  s.poked_at = SteadyClock::now();
  SaveConfigLocked(s);
}

void SetMenuOpen(bool open) { S().menu_open.store(open, std::memory_order_relaxed); }

void SetMouseMode(bool on) {
  S().mouse_mode.store(on, std::memory_order_relaxed);
  std::lock_guard lock(S().mutex);
  S().poked_at = SteadyClock::now();
}

std::string DescribeForTest() {
  std::lock_guard lock(S().mutex);
  auto& s = S();
  const char* src = s.active_source == ActiveSource::kCustomFile    ? "custom"
                    : s.active_source == ActiveSource::kBuiltinTrack ? "builtin"
                                                                     : "game";
  std::string title = s.active_source == ActiveSource::kCustomFile ? s.active_custom_display
                      : s.active_source == ActiveSource::kBuiltinTrack ? s.active_builtin_cue
                                                                       : std::string("-");
  for (auto& c : title) {
    if (c == ' ') c = '_';
  }
  return fmt::format(
      "src={} title={} playing={} paused={} pos={:.2f} len={:.2f} idx={} shared={} from={} "
      "sync={} dj={} lock={} drift_ms={} room={} dl={} dl_chunks={}/{} tracks={} repeat={} shuffle={} "
      "next={} pf={} pf_chunks={}/{} bg={} music_src={} next_hod={}",
      src, title.empty() ? "-" : title, s.custom_playing ? 1 : 0, s.custom_paused ? 1 : 0,
      CurrentCustomPosSecLocked(s), s.cached_length_sec, s.active_custom_index,
      s.active_custom_is_shared_cache ? 1 : 0, s.shared_from_sender.empty() ? "-" : s.shared_from_sender,
      s.lobby_sync ? 1 : 0, s.we_are_dj ? 1 : 0, s.has_sync_lock ? 1 : 0, s.last_drift_ms,
      s.active_room_code.empty() ? "-" : s.active_room_code, s.dl.active ? 1 : 0, s.dl.chunks_received,
      s.dl.num_chunks, s.custom_tracks.size(), s.repeat_one ? 1 : 0, ShuffleOnLocked(s) ? 1 : 0,
      s.pf_serve_hash != 0u ? s.queued_next_idx : -1, s.pf.active ? 1 : 0, s.pf.chunks_received,
      s.pf.num_chunks, s.bg.size(), s.music_source, s.queued_next_builtin);
}

std::string TestCommand(const std::string& op, float arg) {
  std::lock_guard lock(S().mutex);
  auto& s = S();
  // Same calls as the mini player's buttons (and the F6 sync checkbox for sync_on).
  if (op == "play") {
    const int idx = static_cast<int>(arg);
    if (!PlayCustomIndexLocked(s, idx, false, /*broadcast=*/s.lobby_sync)) return "no such track";
  } else if (op == "play_pause") {
    TogglePlayPauseLocked(s, false);
  } else if (op == "next") {
    StepTrackLocked(s, +1, false);
  } else if (op == "prev") {
    PrevTrackLocked(s, false);
  } else if (op == "seek") {
    SeekCustomLocked(s, arg);
  } else if (op == "shuffle") {
    ToggleShuffleLocked(s, false);
  } else if (op == "source") {
    SetMusicSourceLocked(s, static_cast<int>(arg), false);
  } else if (op == "repeat") {
    ToggleRepeatLocked(s, false);
  } else if (op == "volume") {
    SetVolumeLocked(s, static_cast<int>(arg));
  } else if (op == "rescan") {
    ScanMusicFolderLocked(s);
  } else {
    return "unknown op";
  }
  return "ok";
}

bool DrawMiniPlayerSettings() {
  std::lock_guard lock(S().mutex);
  return DrawMiniPlayerSettingsLocked(S(), "_hud");
}


// ---- Mini music player overlay (F6 > HUD / Jukebox; movable with F6 > HUD > Unlock layout) ----

namespace {

constexpr const char* kMiniPlayerId = "##hrmod_music_player";
constexpr float kMiniPopUpSec = 4.0f;
constexpr float kMiniFadeSec = 0.6f;

enum class MiniAction { kNone, kPrev, kPlayPause, kNext, kShuffle, kRepeat, kVolume, kSeek, kGameMusic, kSource };

struct MiniSnapshot {
  std::string title;
  std::string sub;  // second line when there is no seek bar
  ImVec4 title_col{0.75f, 0.85f, 0.95f, 1.0f};
  bool custom = false;
  bool paused = false;
  bool jukebox_on = false;  // a custom song or a picked HoD track
  float pos = 0.0f;
  float len = 0.0f;
  int volume = 75;
  bool shuffle = false;
  bool repeat = false;
  bool pinned = false;
  int source = 0;
  std::string sync;  // lobby sync line
  int mode = 2;
  float since_poke = 1e9f;
};

std::string Ellipsize(const std::string& text, size_t max_chars) {
  if (text.size() <= max_chars) return text;
  size_t cut = max_chars - 3;
  while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0u) == 0x80u) --cut;  // UTF-8
  return text.substr(0, cut) + "...";
}

MiniSnapshot TakeMiniSnapshotLocked(State& s) {
  MiniSnapshot m;
  m.mode = s.mini_player_mode;
  m.volume = s.custom_volume;
  m.shuffle = ShuffleOnLocked(s);
  m.repeat = s.repeat_one;
  m.pinned = s.active_is_pinned;
  m.source = std::clamp(s.music_source, 0, 2);
  if (s.poked_at != SteadyClock::time_point{}) {
    m.since_poke = std::chrono::duration<float>(SteadyClock::now() - s.poked_at).count();
  }
  if (s.active_source == ActiveSource::kCustomFile && !s.active_custom_display.empty()) {
    m.custom = true;
    m.jukebox_on = true;
    m.title = s.active_custom_display;
    m.paused = s.custom_paused;
    m.title_col = ImVec4(0.50f, 0.95f, 0.65f, 1.0f);
    if (s.ma_sound_loaded) {
      m.len = s.cached_length_sec;
      m.pos = std::clamp(CurrentCustomPosSecLocked(s), 0.0f, std::max(m.len, 0.0f));
    }
  } else if (s.active_source == ActiveSource::kBuiltinTrack && !s.active_builtin_cue.empty()) {
    m.jukebox_on = true;
    const int bi = FindBuiltinByCueLocked(s, s.active_builtin_cue);
    m.title = (bi >= 0) ? s.builtin_tracks[bi].display_label : s.active_builtin_cue;
    if (s.builtin_next_at != SteadyClock::time_point{} && !s.repeat_one) {
      const float left = std::chrono::duration<float>(s.builtin_next_at - SteadyClock::now()).count();
      m.sub = "HoD soundtrack (next song in " + FormatTimeSec(std::max(left, 0.0f)) + ")";
    } else {
      m.sub = "HoD soundtrack (loops in the game's player)";
    }
    m.title_col = ImVec4(0.98f, 0.84f, 0.42f, 1.0f);
  } else {
    m.title = s.game_native_now_playing.empty() ? std::string("Game music")
                                                : s.game_native_now_playing;
    m.sub = "Game music (Numpad 5 starts the jukebox)";
  }
  if (s.lobby_sync) {
    if (s.we_are_dj) {
      m.sync = "Lobby sync: you are the DJ";
    } else if (!s.shared_from_sender.empty()) {
      m.sync = "Lobby sync: " + s.shared_from_sender + "'s music";
    }
  }
  return m;
}

}  // namespace

void DrawMiniPlayer(ImGuiIO& io) {
  MiniSnapshot m;
  {
    std::lock_guard lock(S().mutex);
    if (!S().initialized) return;
    m = TakeMiniSnapshotLocked(S());
  }
  const bool menu_open = S().menu_open.load(std::memory_order_relaxed) ||
                         S().mouse_mode.load(std::memory_order_relaxed);
  const auto mode = static_cast<MiniPlayerMode>(std::clamp(m.mode, 0, 3));
  const bool poked = m.since_poke < kMiniPopUpSec + kMiniFadeSec;
  float alpha = 1.0f;
  switch (mode) {
    case MiniPlayerMode::kOff:
      return;
    case MiniPlayerMode::kAlways:
      break;
    case MiniPlayerMode::kWhilePlaying:
      if (!m.jukebox_on && !menu_open && !poked) return;
      break;
    case MiniPlayerMode::kPopUp:
      if (!menu_open) {
        if (!poked) return;
        alpha = std::clamp(1.0f - (m.since_poke - kMiniPopUpSec) / kMiniFadeSec, 0.0f, 1.0f);
      }
      break;
  }

  // Always clickable (a controller player's mouse is free; in keyboard/mouse mode the game holds
  // the mouse until F6 is open or Numpad + hands it to the player), except while the layout
  // editor owns the mouse for dragging.
  const bool mouse_mode = S().mouse_mode.load(std::memory_order_relaxed);
  const bool interactive = !harmony::ui_layout::Editing();
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                           ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove;
  if (!interactive) flags |= ImGuiWindowFlags_NoInputs;

  const float scale = harmony::ui_layout::Scale(kMiniPlayerId);
  const float width = 270.0f * scale;
  MiniAction action = MiniAction::kNone;
  float action_value = 0.0f;

  ImGui::SetNextWindowBgAlpha(0.72f * alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 6.0f * scale));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * scale, 3.0f * scale));
  // Default: bottom-left corner, clear of the notices (bottom centre) and patch notes (bottom right).
  if (harmony::ui_layout::Begin(kMiniPlayerId, ImVec2(14.0f, io.DisplaySize.y - 14.0f),
                                ImVec2(0.0f, 1.0f), flags)) {
    ImGui::Dummy(ImVec2(width, 0.0f));
    const char* state = !m.jukebox_on ? "GAME" : (m.custom && m.paused) ? "PAUSED" : "PLAYING";
    ImGui::TextDisabled("%s", state);
    ImGui::SameLine();
    ImGui::TextColored(m.title_col, "%s", Ellipsize(m.title, 34).c_str());

    if (m.custom && m.len > 0.1f) {
      const std::string overlay = FormatTimeSec(m.pos) + " / " + FormatTimeSec(m.len);
      if (interactive) {
        // The song only jumps when the bar is let go: no burst of seeks (and lobby sync packets)
        // while dragging.
        static bool dragging = false;
        static float drag_pos = 0.0f;
        float seek = dragging ? drag_pos : m.pos;
        const std::string shown =
            dragging ? FormatTimeSec(seek) + " / " + FormatTimeSec(m.len) : overlay;
        ImGui::SetNextItemWidth(width);
        ImGui::SliderFloat("##mini_seek", &seek, 0.0f, m.len, shown.c_str());
        if (ImGui::IsItemActive()) {
          dragging = true;
          drag_pos = seek;
        } else if (dragging) {
          dragging = false;
          action = MiniAction::kSeek;
          action_value = drag_pos;
        }
      } else {
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.40f, 0.80f, 0.55f, 0.90f));
        ImGui::ProgressBar(m.pos / m.len, ImVec2(width, 14.0f * scale), overlay.c_str());
        ImGui::PopStyleColor();
      }
    } else {
      ImGui::TextDisabled("%s", m.sub.c_str());
    }

    // Status line: lit = on.
    const ImVec4 on(0.55f, 0.92f, 1.0f, 1.0f);
    const ImVec4 off(0.50f, 0.50f, 0.55f, 1.0f);
    ImGui::TextColored(m.shuffle ? on : off, "Shuffle");
    ImGui::SameLine();
    if (m.pinned) {
      ImGui::TextColored(on, "Repeat (override)");
    } else {
      ImGui::TextColored(m.repeat ? on : off, m.repeat ? "Repeat song" : "Then: next song");
    }
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.85f, 0.85f, 0.90f, 1.0f), "Vol %d%%", m.volume);
    if (!m.sync.empty()) ImGui::TextDisabled("%s", m.sync.c_str());
    if (mouse_mode) {
      ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.35f, 1.0f), "Mouse on the player (Numpad + gives it back)");
    }

    if (interactive) {
      if (ImGui::SmallButton("|<##mini")) action = MiniAction::kPrev;
      ImGui::SameLine();
      const char* pp = (m.custom && !m.paused) ? "Pause##mini" : "Play##mini";
      if (ImGui::SmallButton(pp)) action = MiniAction::kPlayPause;
      ImGui::SameLine();
      if (ImGui::SmallButton(">|##mini")) action = MiniAction::kNext;
      ImGui::SameLine();
      if (ImGui::SmallButton(m.shuffle ? "Shuffle: on##mini" : "Shuffle: off##mini")) {
        action = MiniAction::kShuffle;
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(m.repeat ? "Repeat: on##mini" : "Repeat: off##mini")) {
        action = MiniAction::kRepeat;
      }
      // Source: which songs the buttons above play.
      for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine();
        const bool on_src = (i == m.source);
        if (on_src) {
          ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.28f, 0.90f));
          ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.65f, 0.36f, 0.95f));
        }
        const std::string lbl = std::string(kMusicSourceLabels[i]) + "##mini_src" + std::to_string(i);
        if (ImGui::SmallButton(lbl.c_str())) {
          action = MiniAction::kSource;
          action_value = static_cast<float>(i);
        }
        if (on_src) ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip(i == 0   ? "Play only your music/ folder."
                            : i == 1 ? "Play only HoD's soundtrack + DLC songs."
                                     : "Play your music/ folder and HoD's soundtrack together.");
        }
      }
      int vol = m.volume;
      ImGui::SetNextItemWidth(width * 0.62f);
      if (ImGui::SliderInt("##mini_vol", &vol, 0, 100, "Volume %d%%")) {
        action = MiniAction::kVolume;
        action_value = static_cast<float>(vol);
      }
      if (m.jukebox_on) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Game music##mini")) action = MiniAction::kGameMusic;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stop the jukebox and go back to HoD's own music.");
      }
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(5);

  if (action == MiniAction::kNone) return;
  std::lock_guard lock(S().mutex);
  auto& s = S();
  switch (action) {
    case MiniAction::kPrev: PrevTrackLocked(s, false); break;
    case MiniAction::kPlayPause: TogglePlayPauseLocked(s, false); break;
    case MiniAction::kNext: StepTrackLocked(s, +1, false); break;
    case MiniAction::kShuffle: ToggleShuffleLocked(s, false); break;
    case MiniAction::kSource: SetMusicSourceLocked(s, static_cast<int>(action_value), false); break;
    case MiniAction::kRepeat: ToggleRepeatLocked(s, false); break;
    case MiniAction::kVolume: SetVolumeLocked(s, static_cast<int>(action_value)); break;
    case MiniAction::kSeek: SeekCustomLocked(s, action_value); break;
    case MiniAction::kGameMusic:
      s.play_mode = PlayMode::kDefaultAndOverrides;
      ReturnToGameMusicLocked(s, /*broadcast=*/s.lobby_sync);
      SaveConfigLocked(s);
      break;
    case MiniAction::kNone: break;
  }
}

void JukeboxTab::Draw() {
  // Query live online room + peers outside S().mutex!
  const bool online_connected = harmony::netplay::online::Connected();
  const std::string host_room = online_connected ? harmony::netplay::online::RoomCode() : "";
  const std::string joined_room = online_connected ? harmony::netplay::online::JoinedRoom() : "";
  const std::string active_room = !host_room.empty() ? host_room : joined_room;
  const auto online_peers = online_connected ? harmony::netplay::online::Peers()
                                             : std::vector<harmony::netplay::online::PeerInfo>{};
  int reachable_peers = 0;
  for (const auto& p : online_peers) {
    if (p.reachable) ++reachable_peers;
  }

  // Defer any external process launch (Explorer) until AFTER S().mutex is released!
  std::filesystem::path open_dir_after_unlock;

  {
  std::lock_guard lock(S().mutex);
  auto& s = S();

  // ---- Top Now-Playing & Context Header --------------------------------------
  std::string ctx_str = "Menus / Lobby";
  if (s.current_ctx.in_stage) {
    ctx_str = "Chapter " + std::to_string(s.current_ctx.chapter) +
              (s.current_ctx.is_boss ? " (Boss Fight)" : " (Stage)");
  }

  std::string now_playing = "(Game Default)";
  ImVec4 status_col(0.75f, 0.85f, 0.95f, 1.0f);
  if (s.active_source == ActiveSource::kCustomFile && !s.active_custom_display.empty()) {
    now_playing = s.active_custom_display;
    if (!s.shared_from_sender.empty()) {
      now_playing += " [Shared by " + s.shared_from_sender + "]";
    }
    if (s.custom_paused) now_playing += " [PAUSED]";
    status_col = ImVec4(0.50f, 0.95f, 0.65f, 1.0f);
  } else if (s.active_source == ActiveSource::kBuiltinTrack && !s.active_builtin_cue.empty()) {
    const int bi = FindBuiltinByCueLocked(s, s.active_builtin_cue);
    now_playing = (bi >= 0) ? s.builtin_tracks[bi].display_label : s.active_builtin_cue;
    if (!s.shared_from_sender.empty()) {
      now_playing += " [from " + s.shared_from_sender + "]";
    }
    status_col = ImVec4(0.98f, 0.84f, 0.42f, 1.0f);
  } else if (!s.game_native_now_playing.empty()) {
    now_playing = s.game_native_now_playing + " (Game)";
  }

  ImGui::TextColored(status_col, "Now Playing: %s", now_playing.c_str());
  if (s.active_custom_is_shared_cache && !s.active_custom_path.empty()) {
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.28f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.65f, 0.36f, 0.95f));
    if (ImGui::SmallButton("Save Song to music/")) {
      std::string saved_name;
      if (SaveCachedFileToMusicFolderLocked(s, s.active_custom_path, s.active_custom_display,
                                            s.active_custom_ext, &saved_name)) {
        harmony::notice::Post("Saved '" + saved_name + "' to your music/ folder!", 3.5);
      } else {
        harmony::notice::Post("Jukebox: Failed to save song to music/", 3.0);
      }
    }
    ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Permanently save this shared track into your local music/ folder.");
    }
  } else if (s.lobby_sync && s.last_remote_custom_offer.valid && !s.active_custom_is_shared_cache &&
             !HasLocalMatchingTrackLocked(s, s.last_remote_custom_offer.display_name,
                                          s.last_remote_custom_offer.ext,
                                          s.last_remote_custom_offer.file_size) &&
             !s.dl.active) {
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.45f, 0.62f, 0.90f));
    if (ImGui::SmallButton("Download Current Song")) {
      const auto& o = s.last_remote_custom_offer;
      SaveQueueItem q;
      q.src_vip = o.src_vip;
      q.track_idx = 0u;
      q.file_size = o.file_size;
      q.track_hash = o.track_hash;
      q.ext = o.ext;
      q.display_name = o.display_name;
      q.sender_name = o.sender_name;
      s.save_queue.push_back(std::move(q));
      harmony::notice::Post("Downloading '" + o.display_name + "' to your music/ folder...", 3.5);
    }
    ImGui::PopStyleColor();
  }
  ImGui::TextDisabled("Context: %s  |  SFX & Voices: Always ON%s", ctx_str.c_str(),
                      s.want_mute_music.load(std::memory_order_relaxed)
                          ? "  |  Game BGM Auto-Muted"
                          : "");

  // ---- Active P2P Shared Track Download Progress Bar -------------------------
  if (s.dl.active && s.dl.num_chunks > 0u) {
    const float frac =
        static_cast<float>(s.dl.chunks_received) / static_cast<float>(s.dl.num_chunks);
    const float recv_mb =
        static_cast<float>(s.dl.chunks_received * kChunkBytes) / (1024.0f * 1024.0f);
    const float tot_mb = static_cast<float>(s.dl.file_size) / (1024.0f * 1024.0f);
    char dl_lbl[128];
    std::snprintf(dl_lbl, sizeof(dl_lbl), "Syncing '%s' from %s (%.1f / %.1f MB)",
                  s.dl.display_name.c_str(), s.dl.sender_name.c_str(),
                  std::min(recv_mb, tot_mb), tot_mb);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.35f, 0.78f, 0.95f, 0.90f));
    ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), dl_lbl);
    ImGui::PopStyleColor();
  }

  // ---- Active Background Save-to-music/ Progress Bar -------------------------
  if (s.save_dl.active) {
    const float frac = (!s.save_dl.waiting_meta && s.save_dl.num_chunks > 0u)
                           ? (static_cast<float>(s.save_dl.chunks_received) /
                              static_cast<float>(s.save_dl.num_chunks))
                           : 0.0f;
    const float recv_mb =
        static_cast<float>(s.save_dl.chunks_received * kChunkBytes) / (1024.0f * 1024.0f);
    const float tot_mb = static_cast<float>(s.save_dl.file_size) / (1024.0f * 1024.0f);
    char sv_lbl[160];
    if (s.save_dl.waiting_meta) {
      std::snprintf(sv_lbl, sizeof(sv_lbl), "Requesting '%s' from %s...",
                    s.save_dl.display_name.c_str(), s.save_dl.sender_name.c_str());
    } else if (!s.save_queue.empty()) {
      std::snprintf(sv_lbl, sizeof(sv_lbl), "Saving '%s' (%.1f/%.1f MB | +%zu queued)",
                    s.save_dl.display_name.c_str(), std::min(recv_mb, tot_mb), tot_mb,
                    s.save_queue.size());
    } else {
      std::snprintf(sv_lbl, sizeof(sv_lbl), "Saving '%s' to music/ (%.1f/%.1f MB)",
                    s.save_dl.display_name.c_str(), std::min(recv_mb, tot_mb), tot_mb);
    }
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.28f, 0.78f, 0.45f, 0.90f));
    ImGui::ProgressBar(frac, ImVec2(ImGui::GetContentRegionAvail().x - 62.0f, 0.0f), sv_lbl);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::SmallButton("Cancel##sv_cancel")) {
      s.save_dl = SaveDownload{};
      s.save_queue.clear();
    }
  }

  // ---- Custom Audio Seek / Progress Bar --------------------------------------
  if (s.ma_sound_loaded && s.cached_length_sec > 0.1f) {
    const float length_sec = s.cached_length_sec;
    float seek_val = std::clamp(CurrentCustomPosSecLocked(s), 0.0f, length_sec);
    const std::string time_overlay = FormatTimeSec(seek_val) + " / " + FormatTimeSec(length_sec);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##jukebox_seek", &seek_val, 0.0f, length_sec, time_overlay.c_str())) {
      s.cached_cursor_sec = seek_val;
      s.cached_cursor_at = SteadyClock::now();
      AudioCmd cmd;
      cmd.kind = AudioCmdKind::kSeek;
      cmd.play_gen = s.play_gen;
      cmd.float_arg = seek_val;
      PushAudioCmdLocked(s, std::move(cmd));
      if (s.lobby_sync) {
        MarkLocalDjBroadcastLocked(s);
      }
    }
  }

  // ---- Transport Controls ----------------------------------------------------
  if (ImGui::Button("|< Prev")) {
    PrevTrackLocked(s, /*show_toast=*/false);
  }
  ImGui::SameLine();
  if (s.ma_sound_loaded && !s.custom_paused) {
    if (ImGui::Button("Pause")) {
      s.cached_cursor_sec = CurrentCustomPosSecLocked(s);
      s.cached_cursor_at = SteadyClock::now();
      AudioCmd cmd;
      cmd.kind = AudioCmdKind::kSetPaused;
      cmd.play_gen = s.play_gen;
      cmd.bool_arg = true;
      PushAudioCmdLocked(s, std::move(cmd));
      s.custom_paused = true;
      s.custom_playing = false;
      s.want_mute_music.store(false, std::memory_order_release);
      if (s.lobby_sync) MarkLocalDjBroadcastLocked(s);
    }
  } else if (s.ma_sound_loaded && s.custom_paused) {
    if (ImGui::Button("Resume")) {
      s.cached_cursor_at = SteadyClock::now();
      AudioCmd cmd;
      cmd.kind = AudioCmdKind::kSetPaused;
      cmd.play_gen = s.play_gen;
      cmd.bool_arg = false;
      PushAudioCmdLocked(s, std::move(cmd));
      s.custom_paused = false;
      s.custom_playing = true;
      s.want_mute_music.store(true, std::memory_order_release);
      if (s.lobby_sync) MarkLocalDjBroadcastLocked(s);
    }
  } else {
    if (ImGui::Button("Play")) {
      if (s.play_mode == PlayMode::kShuffleCombined) {
        PlayShuffledCombinedLocked(s, /*show_toast=*/false, /*broadcast=*/s.lobby_sync);
      } else if (!s.custom_tracks.empty()) {
        PlayCustomIndexLocked(s, 0, /*show_toast=*/false, /*broadcast=*/s.lobby_sync);
      } else if (!s.builtin_tracks.empty()) {
        QueueBuiltinIndexLocked(s, 0, /*show_toast=*/false, /*broadcast=*/s.lobby_sync);
      }
    }
  }
  ImGui::SameLine();
  if (ImGui::Button(">| Next (F10)")) {
    StepTrackLocked(s, +1, /*show_toast=*/false);
  }
  ImGui::SameLine();
  {
    // Shuffle (was "Random"): same switch as the mini player's. Every song plays once before
    // any repeats. A shuffle Play Mode always shuffles; then the button picks a new song.
    const bool mode_shuffles = s.play_mode == PlayMode::kShuffleCustom ||
                               s.play_mode == PlayMode::kShuffleBuiltin ||
                               s.play_mode == PlayMode::kShuffleCombined;
    const bool on = ShuffleOnLocked(s);
    if (on) {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.28f, 0.90f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.65f, 0.36f, 0.95f));
    }
    const bool clicked = ImGui::Button(on ? "Shuffle: On##jb_shuffle" : "Shuffle: Off##jb_shuffle");
    if (on) ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip(mode_shuffles
                            ? "This Play Mode always shuffles. Click to skip to another song.\n"
                              "Shuffle plays every song once before any song repeats."
                            : "Shuffle the songs: every song plays once before any song repeats.\n"
                              "Same switch as the mini player's Shuffle button.");
    }
    if (clicked) {
      if (mode_shuffles) {
        StepTrackLocked(s, +1, /*show_toast=*/false);
      } else {
        ToggleShuffleLocked(s, /*show_toast=*/false);
        // Turned on with nothing of ours playing: start a shuffled song right away.
        const bool playing_custom = s.ma_sound_loaded && s.active_source == ActiveSource::kCustomFile;
        if (s.shuffle && !playing_custom && !(s.lobby_sync && !s.we_are_dj && !s.shared_from_sender.empty())) {
          if (sub_tab_ == 1 && !s.builtin_tracks.empty()) {
            const int cur = FindBuiltinByCueLocked(s, s.active_builtin_cue);
            const int idx = PickShuffledBuiltinIndexLocked(s, cur);
            if (idx >= 0) QueueBuiltinIndexLocked(s, idx, /*show_toast=*/false, /*broadcast=*/s.lobby_sync);
          } else if (!s.custom_tracks.empty()) {
            const int idx = PickShuffledCustomIndexLocked(s, s.active_custom_index);
            if (idx >= 0) PlayCustomIndexLocked(s, idx, /*show_toast=*/false, /*broadcast=*/s.lobby_sync);
          }
        }
      }
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Game Music")) {
    s.play_mode = PlayMode::kDefaultAndOverrides;
    ReturnToGameMusicLocked(s, /*broadcast=*/s.lobby_sync);
    SaveConfigLocked(s);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Stop custom/jukebox playback and restore HoD's built-in game music.");
  }

  // ---- Opt-In Room-Tied Co-op Lobby Jukebox Sync -----------------------------
  ImGui::Spacing();
  if (ImGui::Checkbox("Sync Jukebox with Lobby (Opt-In)", &s.lobby_sync)) {
    if (s.lobby_sync) {
      if (s.room_is_host && s.active_source != ActiveSource::kGameDefault) {
        MarkLocalDjBroadcastLocked(s);
      } else {
        s.pending_send_hello = true;
        s.hello_retries_left = 4;
        s.next_hello_retry_at = SteadyClock::now() + std::chrono::milliseconds(650);
        if (s.active_source == ActiveSource::kCustomFile && !s.active_custom_path.empty()) {
          CustomTrack* ct_ptr =
              (s.active_custom_index >= 0 &&
               s.active_custom_index < static_cast<int>(s.custom_tracks.size()))
                  ? &s.custom_tracks[s.active_custom_index]
                  : nullptr;
          PrepareServingBytesLocked(s, s.active_custom_path, s.active_custom_ext,
                                    s.active_custom_display, ct_ptr);
        }
      }
      harmony::notice::Post("Lobby Jukebox Sync ON: synced to room music!", 3.5);
    } else {
      CancelAllDownloadsLocked(s);
      s.recent_serve.clear();
      s.we_are_dj = false;
      s.has_sync_lock = false;
      s.hello_retries_left = 0;
      s.shared_from_sender.clear();
      s.serving_bytes.clear();
      s.serving_hash = 0;
      s.serve_queue.clear();
      s.force_reapply_context = true;
      harmony::notice::Post("Lobby Jukebox Sync OFF: back to local client music.", 3.0);
    }
    SaveConfigLocked(s);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "Opt-in Room-Tied Jukebox Sync! Joining a room automatically drops you into\n"
        "the room's active song at the exact live timestamp (RTT/2 compensated + 2s\n"
        "drift lock). Any opted-in player can change music for everyone opted in.");
  }

  ImGui::SameLine();
  if (ImGui::Checkbox("Share/Download Custom Songs", &s.lobby_share_custom)) {
    if (!s.lobby_share_custom) {
      CancelAllDownloadsLocked(s);
      s.dl_serve_bytes.clear();
      s.dl_serve_hash = 0u;
    } else if (online_connected) {
      s.pending_req_catalogs = true;
    }
    SaveConfigLocked(s);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "Allows P2P sharing & downloading of custom .mp3/.wav/.flac/.ogg tracks (up to 25 MB)\n"
        "with lobby teammates — both for live Lobby Sync playback and the 'Lobby Songs' tab!\n"
        "Uncheck to keep your local music/ folder private.");
  }

  if (s.lobby_sync || (online_connected && (!active_room.empty() || !online_peers.empty()))) {
    if (online_connected && !active_room.empty()) {
      if (s.lobby_sync && s.we_are_dj) {
        ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.65f, 1.0f),
                           "  Room %s (You are Room DJ | %d peer%s | %d cached)",
                           active_room.c_str(), reachable_peers, reachable_peers == 1 ? "" : "s",
                           s.cached_shared_count);
      } else if (s.lobby_sync && s.has_sync_lock && !s.shared_from_sender.empty()) {
        ImGui::TextColored(ImVec4(0.50f, 0.90f, 1.0f, 1.0f),
                           "  Room %s | Synced to %s (%+dms | %d cached)", active_room.c_str(),
                           s.shared_from_sender.c_str(), s.last_drift_ms, s.cached_shared_count);
      } else {
        ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.65f, 1.0f),
                           "  Room %s (%s | %d peer%s | %d cached)", active_room.c_str(),
                           s.lobby_sync ? "Sync Ready" : "Sync Off", reachable_peers,
                           reachable_peers == 1 ? "" : "s", s.cached_shared_count);
      }
    } else if (online_connected) {
      ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.65f, 1.0f),
                         "  Online (%d peer%s | %d cached song%s)", reachable_peers,
                         reachable_peers == 1 ? "" : "s", s.cached_shared_count,
                         s.cached_shared_count == 1 ? "" : "s");
    } else {
      ImGui::TextDisabled("  Room Sync ready (host or join a room in F6 > Settings > Online)");
    }
    if (s.cached_shared_count > 0) {
      ImGui::SameLine();
      if (ImGui::SmallButton("Clear Cache")) {
        std::error_code ec;
        for (const auto& de : std::filesystem::directory_iterator(s.cache_dir, ec)) {
          if (de.is_regular_file(ec) && de.path() != s.active_custom_path) {
            std::filesystem::remove(de.path(), ec);
          }
        }
        PruneSharedCacheLocked(s);
      }
    }
  }

  // ---- Mode & Volume ---------------------------------------------------------
  ImGui::Spacing();
  ImGui::PushItemWidth(260.0f);
  if (ImGui::BeginCombo("Playback Mode", PlayModeLabel(s.play_mode))) {
    for (int m = 0; m < 5; ++m) {
      const auto pm = static_cast<PlayMode>(m);
      const bool sel = (s.play_mode == pm);
      if (ImGui::Selectable(PlayModeLabel(pm), sel)) {
        s.play_mode = pm;
        if (pm == PlayMode::kLockSelected) {
          if (s.active_source == ActiveSource::kCustomFile && !s.active_custom_key.empty()) {
            s.locked_spec = "custom:" + s.active_custom_key;
          } else if (s.active_source == ActiveSource::kBuiltinTrack &&
                     !s.active_builtin_cue.empty()) {
            s.locked_spec = "builtin:" + s.active_builtin_cue;
          }
        }
        s.force_reapply_context = true;
        SaveConfigLocked(s);
      }
      if (sel) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
  }

  if (ImGui::SliderInt("Custom Volume", &s.custom_volume, 0, 100, "%d%%")) {
    if (s.ma_sound_loaded) {
      AudioCmd cmd;
      cmd.kind = AudioCmdKind::kSetVolume;
      cmd.float_arg = static_cast<float>(s.custom_volume) / 100.0f;
      PushAudioCmdLocked(s, std::move(cmd));
    }
    SaveConfigLocked(s);
  }
  ImGui::PopItemWidth();
  ImGui::SameLine();
  if (ImGui::Checkbox("Shuffle", &s.shuffle)) {
    s.poked_at = SteadyClock::now();
    SaveConfigLocked(s);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Next / Prev and the end of a song pick a random song from the shuffle pool\n"
                      "(the 'In shuffle' ticks in the lists). Numpad 7.");
  }
  ImGui::SameLine();
  bool repeat = s.repeat_one;
  if (ImGui::Checkbox("Repeat song", &repeat)) {
    s.repeat_one = !repeat;  // ToggleRepeatLocked flips it back to the ticked value
    ToggleRepeatLocked(s, /*show_toast=*/false);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("On: a custom song plays again when it ends.\n"
                      "Off: the next song starts (random with Shuffle). Numpad 9.\n"
                      "Songs from a Stage/Boss override or Lock Selected always repeat.");
  }
  ImGui::TextUnformatted("Play from:");
  ImGui::SameLine();
  DrawMusicSourceButtonsLocked(s, "_tab", /*compact=*/false);
  DrawMiniPlayerSettingsLocked(s, "_tab");

  ImGui::Separator();

  // ---- Sub-tabs: Custom Music / Built-in HoD+DLC / Stage & Boss Overrides / Lobby Songs ----
  if (ImGui::BeginTabBar("##jukebox_subtabs")) {
    const std::string custom_tab_lbl =
        "Custom music/ (" + std::to_string(s.custom_tracks.size()) + ")###jb_custom";
    if (ImGui::BeginTabItem(custom_tab_lbl.c_str())) {
      sub_tab_ = 0;
      if (ImGui::SmallButton("Open music/ Folder")) {
        open_dir_after_unlock = s.music_dir;
      }
      ImGui::SameLine();
      if (ImGui::SmallButton("Rescan")) {
        ScanMusicFolderLocked(s);
        harmony::notice::Post(
            "Jukebox: Found " + std::to_string(s.custom_tracks.size()) + " custom track(s)", 3.0);
      }
      if (!s.custom_tracks.empty()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("All On##c_all")) {
          for (const auto& ct : s.custom_tracks) {
            s.shuffle_excluded.erase(CustomShuffleKey(ct.rel_key));
          }
          SaveConfigLocked(s);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("All Off##c_none")) {
          for (const auto& ct : s.custom_tracks) {
            s.shuffle_excluded.insert(CustomShuffleKey(ct.rel_key));
          }
          SaveConfigLocked(s);
        }
      }
      ImGui::SameLine();
      ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x));
      ImGui::InputTextWithHint("##custom_filter", "Search custom...", custom_filter_,
                               sizeof(custom_filter_));

      int custom_in_shuf = 0;
      for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) {
        if (IsCustomInShuffleLocked(s, i)) ++custom_in_shuf;
      }
      ImGui::TextDisabled("Folder: %s  |  In Shuffle: %d/%zu", PathToUtf8(s.music_dir).c_str(),
                          custom_in_shuf, s.custom_tracks.size());

      const float list_h = std::max(120.0f, ImGui::GetContentRegionAvail().y);
      if (ImGui::BeginChild("##jb_custom_list", ImVec2(0.0f, list_h), true)) {
        if (s.custom_tracks.empty()) {
          ImGui::PushTextWrapPos(0.0f);
          ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f),
                             "No custom music files found yet!");
          ImGui::Spacing();
          ImGui::TextWrapped(
              "Click 'Open music/ Folder' above and drop in any .mp3, .wav, .flac, or .ogg "
              "tracks (subfolders & Unicode filenames supported!), then click 'Rescan'.");
          ImGui::Spacing();
          ImGui::TextDisabled(
              "Enable 'Sync Jukebox with Lobby' above to share tracks P2P, or browse friends' "
              "songs under the 'Lobby Songs' tab!");
          ImGui::PopTextWrapPos();
        } else {
          for (int i = 0; i < static_cast<int>(s.custom_tracks.size()); ++i) {
            const auto& ct = s.custom_tracks[i];
            if (!ContainsCaseInsensitive(ct.display_name, custom_filter_) &&
                !ContainsCaseInsensitive(ct.rel_key, custom_filter_)) {
              continue;
            }
            ImGui::PushID(i);
            const std::string skey = CustomShuffleKey(ct.rel_key);
            bool in_shuf = (s.shuffle_excluded.find(skey) == s.shuffle_excluded.end());
            if (ImGui::Checkbox("##shuf_c", &in_shuf)) {
              if (in_shuf) {
                s.shuffle_excluded.erase(skey);
              } else {
                s.shuffle_excluded.insert(skey);
              }
              SaveConfigLocked(s);
            }
            if (ImGui::IsItemHovered()) {
              ImGui::SetTooltip("Include this custom track in Shuffle modes");
            }
            ImGui::SameLine();
            const bool is_active =
                (s.active_source == ActiveSource::kCustomFile && s.active_custom_index == i);
            const std::string row =
                (is_active ? "> " : "  ") + ct.display_name + "##c_" + ct.rel_key;
            if (ImGui::Selectable(row.c_str(), is_active)) {
              if (PlayCustomIndexLocked(s, i, /*show_toast=*/false,
                                        /*broadcast=*/s.lobby_sync)) {
                if (s.play_mode == PlayMode::kLockSelected) {
                  s.locked_spec = "custom:" + ct.rel_key;
                  SaveConfigLocked(s);
                }
              }
            }
            ImGui::PopID();
          }
        }
      }
      ImGui::EndChild();
      ImGui::EndTabItem();
    }

    const std::string builtin_tab_lbl =
        "Built-in HoD + DLC (" + std::to_string(s.builtin_tracks.size()) + ")###jb_builtin";
    if (ImGui::BeginTabItem(builtin_tab_lbl.c_str())) {
      sub_tab_ = 1;
      if (!s.builtin_tracks.empty()) {
        if (ImGui::SmallButton("All On##b_all")) {
          for (const auto& bt : s.builtin_tracks) {
            s.shuffle_excluded.erase(BuiltinShuffleKey(bt.cue_name));
          }
          SaveConfigLocked(s);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("All Off##b_none")) {
          for (const auto& bt : s.builtin_tracks) {
            s.shuffle_excluded.insert(BuiltinShuffleKey(bt.cue_name));
          }
          SaveConfigLocked(s);
        }
        ImGui::SameLine();
      }
      ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x));
      ImGui::InputTextWithHint("##builtin_filter", "Search Castlevania tracks...", builtin_filter_,
                               sizeof(builtin_filter_));

      int builtin_in_shuf = 0;
      for (int i = 0; i < static_cast<int>(s.builtin_tracks.size()); ++i) {
        if (IsBuiltinInShuffleLocked(s, i)) ++builtin_in_shuf;
      }
      ImGui::TextDisabled("Checkbox = Include in Shuffle (%d/%zu enabled)", builtin_in_shuf,
                          s.builtin_tracks.size());

      const float list_h = std::max(120.0f, ImGui::GetContentRegionAvail().y);
      if (ImGui::BeginChild("##jb_builtin_list", ImVec2(0.0f, list_h), true)) {
        if (s.builtin_tracks.empty()) {
          ImGui::TextDisabled(
              "Waiting for the game to finish loading its BGM catalog (advance past boot)...");
        } else {
          for (int i = 0; i < static_cast<int>(s.builtin_tracks.size()); ++i) {
            const auto& bt = s.builtin_tracks[i];
            if (!ContainsCaseInsensitive(bt.display_label, builtin_filter_) &&
                !ContainsCaseInsensitive(bt.cue_name, builtin_filter_)) {
              continue;
            }
            ImGui::PushID(i);
            const std::string skey = BuiltinShuffleKey(bt.cue_name);
            bool in_shuf = (s.shuffle_excluded.find(skey) == s.shuffle_excluded.end());
            if (ImGui::Checkbox("##shuf_b", &in_shuf)) {
              if (in_shuf) {
                s.shuffle_excluded.erase(skey);
              } else {
                s.shuffle_excluded.insert(skey);
              }
              SaveConfigLocked(s);
            }
            if (ImGui::IsItemHovered()) {
              ImGui::SetTooltip("Include this built-in track in Shuffle modes");
            }
            ImGui::SameLine();
            const bool is_active = (s.active_source == ActiveSource::kBuiltinTrack &&
                                    s.active_builtin_cue == bt.cue_name);
            const std::string row = (is_active ? "> " : "  ") + bt.display_label + "  [" +
                                    bt.cue_name + "]##b_" + bt.cue_name;
            if (ImGui::Selectable(row.c_str(), is_active)) {
              QueueBuiltinIndexLocked(s, i, /*show_toast=*/false, /*broadcast=*/s.lobby_sync);
              if (s.play_mode == PlayMode::kLockSelected) {
                s.locked_spec = "builtin:" + bt.cue_name;
                SaveConfigLocked(s);
              }
            }
            ImGui::PopID();
          }
        }
      }
      ImGui::EndChild();
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Stage & Boss Overrides###jb_overrides")) {
      sub_tab_ = 2;
      bool any_changed = false;

      const float list_h = std::max(120.0f, ImGui::GetContentRegionAvail().y);
      if (ImGui::BeginChild("##jb_override_scroll", ImVec2(0.0f, list_h), true)) {
        ImGui::TextDisabled("Assign any Built-in HoD/DLC track or Custom music/ file per context.");
        ImGui::TextDisabled("Active when Playback Mode = 'Game Default + Stage/Boss Overrides'.");
        ImGui::Spacing();

        ImGui::PushItemWidth(265.0f);
        if (DrawOverridePickerLocked("Menus / Lobby / Title", s, &s.menu_override)) {
          any_changed = true;
        }
        if (DrawOverridePickerLocked("All Bosses (Fallback)", s, &s.global_boss_override)) {
          any_changed = true;
        }
        ImGui::Separator();

        for (int i = 0; i < kNumChapters; ++i) {
          ImGui::PushID(i);
          ImGui::TextColored(ImVec4(0.92f, 0.84f, 0.52f, 1.0f), "%s", kChapterLabels[i]);
          ImGui::Indent(8.0f);
          if (DrawOverridePickerLocked("Stage BGM", s, &s.ch_stage_overrides[i])) {
            any_changed = true;
          }
          if (DrawOverridePickerLocked("Boss BGM", s, &s.ch_boss_overrides[i])) {
            any_changed = true;
          }
          ImGui::Unindent(8.0f);
          ImGui::PopID();
        }
        ImGui::PopItemWidth();

        ImGui::Spacing();
        if (ImGui::SmallButton("Clear All Overrides")) {
          s.menu_override.clear();
          s.global_boss_override.clear();
          for (int i = 0; i < kNumChapters; ++i) {
            s.ch_stage_overrides[i].clear();
            s.ch_boss_overrides[i].clear();
          }
          any_changed = true;
        }
      }
      ImGui::EndChild();

      if (any_changed) {
        s.force_reapply_context = true;
        SaveConfigLocked(s);
      }
      ImGui::EndTabItem();
    }

    // ---- Sub-tab 4: Lobby Songs (Browse & Download Friends' Custom Tracks) ----
    size_t total_lobby_tracks = 0;
    for (const auto& [vip, cat] : s.peer_catalogs) {
      (void)vip;
      total_lobby_tracks += cat.tracks.size();
    }
    const std::string lobby_tab_lbl =
        "Lobby Songs (" + std::to_string(total_lobby_tracks) + ")###jb_lobby";
    if (ImGui::BeginTabItem(lobby_tab_lbl.c_str())) {
      if (sub_tab_ != 3 && online_connected && reachable_peers > 0) {
        s.pending_req_catalogs = true;
      }
      sub_tab_ = 3;

      if (ImGui::SmallButton("Refresh List")) {
        s.pending_req_catalogs = true;
      }
      ImGui::SameLine();

      // Count how many lobby songs we don't already own or have queued.
      int missing_cnt = 0;
      for (const auto& [vip, cat] : s.peer_catalogs) {
        for (const auto& t : cat.tracks) {
          if (!HasLocalMatchingTrackLocked(s, t.display_name, t.ext, t.file_size) &&
              !IsTrackDownloadingOrQueuedLocked(s, vip, t.track_idx, t.file_size)) {
            ++missing_cnt;
          }
        }
      }
      if (missing_cnt == 0) ImGui::BeginDisabled();
      char dl_all_lbl[48];
      std::snprintf(dl_all_lbl, sizeof(dl_all_lbl), "Download All Missing (%d)", missing_cnt);
      if (ImGui::SmallButton(dl_all_lbl)) {
        int added = 0;
        for (const auto& [vip, cat] : s.peer_catalogs) {
          for (const auto& t : cat.tracks) {
            if (!HasLocalMatchingTrackLocked(s, t.display_name, t.ext, t.file_size) &&
                !IsTrackDownloadingOrQueuedLocked(s, vip, t.track_idx, t.file_size)) {
              SaveQueueItem q;
              q.src_vip = vip;
              q.track_idx = t.track_idx;
              q.file_size = t.file_size;
              q.track_hash = 0u;
              q.ext = t.ext;
              q.display_name = t.display_name;
              q.sender_name = cat.sender_name;
              s.save_queue.push_back(std::move(q));
              ++added;
            }
          }
        }
        if (added > 0) {
          harmony::notice::Post(
              "Queued " + std::to_string(added) + " lobby song(s) to save into your music/ folder!",
              3.5);
        }
      }
      if (missing_cnt == 0) ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::SetNextItemWidth(150.0f);
      ImGui::InputTextWithHint("##lobby_filter", "Search friends...", lobby_filter_,
                               sizeof(lobby_filter_));

      const float list_h = std::max(120.0f, ImGui::GetContentRegionAvail().y);
      if (ImGui::BeginChild("##jb_lobby_list", ImVec2(0.0f, list_h), true)) {
        if (!online_connected || reachable_peers == 0) {
          ImGui::TextDisabled("Join an online co-op room to browse & download friends' custom songs.");
        } else if (total_lobby_tracks == 0) {
          ImGui::TextDisabled(
              "No shared custom songs found from connected teammates yet. Click 'Refresh List'!");
        } else {
          int row_id = 0;
          for (const auto& [vip, cat] : s.peer_catalogs) {
            if (cat.tracks.empty()) continue;
            for (const auto& t : cat.tracks) {
              if (!ContainsCaseInsensitive(t.display_name, lobby_filter_) &&
                  !ContainsCaseInsensitive(cat.sender_name, lobby_filter_)) {
                continue;
              }
              ImGui::PushID(row_id++);
              const bool owned = HasLocalMatchingTrackLocked(s, t.display_name, t.ext, t.file_size);
              bool is_active_dl = false;
              const bool queued = IsTrackDownloadingOrQueuedLocked(s, vip, t.track_idx, t.file_size,
                                                                   &is_active_dl);
              const float mb = static_cast<float>(t.file_size) / (1024.0f * 1024.0f);

              if (owned) {
                ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.55f, 1.0f), "[Owned]");
              } else if (is_active_dl) {
                ImGui::TextColored(ImVec4(0.35f, 0.80f, 0.98f, 1.0f), "[Saving]");
              } else if (queued) {
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.42f, 1.0f), "[Queued]");
              } else {
                if (ImGui::SmallButton("Download")) {
                  SaveQueueItem q;
                  q.src_vip = vip;
                  q.track_idx = t.track_idx;
                  q.file_size = t.file_size;
                  q.track_hash = 0u;
                  q.ext = t.ext;
                  q.display_name = t.display_name;
                  q.sender_name = cat.sender_name;
                  s.save_queue.push_back(std::move(q));
                }
              }
              ImGui::SameLine();
              ImGui::Text("[%s] %s  (%.1f MB)", cat.sender_name.c_str(), t.display_name.c_str(), mb);
              ImGui::PopID();
            }
          }
        }
      }
      ImGui::EndChild();
      ImGui::EndTabItem();
    }

    ImGui::EndTabBar();
  }
  }  // release S().mutex BEFORE launching Explorer!

  if (!open_dir_after_unlock.empty()) {
    OpenMusicFolderInExplorer(open_dir_after_unlock);
  }
}

}  // namespace harmony::jukebox

// ================================================================================
// Guest PPC Audio / BGM Hooks (TU2 2.04)
// ================================================================================

// sub_82591D00(cat_id, vol_0_127) -> SetCategoryVolume
REX_HOOK_RAW(sub_82591D00) {
  const uint32_t cat = ctx.r3.u32;
  if (cat == harmony::jukebox::kCatMusic &&
      harmony::jukebox::S().want_mute_music.load(std::memory_order_acquire)) {
    ctx.r4.u64 = 0u;
  } else if (cat == harmony::jukebox::kCatSystemBgm &&
             harmony::jukebox::S().want_mute_system_bgm.load(std::memory_order_acquire)) {
    ctx.r4.u64 = 0u;
  }
  harmony::card_sound::OnCategoryVolume(cat, ctx.r4.u32);
  harmony::weapon_sound::OnCategoryVolume(cat, ctx.r4.u32);
  __imp__sub_82591D00(ctx, base);
}

// sub_82599E00(stage_bgm_id, boss1_bgm_id, boss2_bgm_id, clear_jingle, gameover_jingle)
REX_HOOK_RAW(sub_82599E00) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t bgm_mgr = harmony::jukebox::ReadBgmManagerAddr(mem);
  if (mem && bgm_mgr) {
    harmony::jukebox::HarvestBuiltinTracksFromGuest(mem, bgm_mgr);
  }

  int32_t stop_preview_cue = -1;
  uint32_t override_stage_id = 0u;
  uint32_t override_boss_id = 0u;
  bool unmute_sys = false;

  {
    std::lock_guard lock(harmony::jukebox::S().mutex);
    auto& s = harmony::jukebox::S();
    if (s.preview_cue_handle != -1) {
      stop_preview_cue = s.preview_cue_handle;
      s.preview_cue_handle = -1;
    }
    s.preview_state = harmony::jukebox::MenuPreviewState::kIdle;
    s.preview_target_idx = -1;
    if (s.want_mute_system_bgm.exchange(false, std::memory_order_acq_rel)) {
      unmute_sys = true;
    }

    const int chapter = harmony::jukebox::ReadCurrentStageChapter(mem);
    auto resolve_builtin_bgm_id = [&s](const std::string& spec) -> uint32_t {
      constexpr std::string_view kPrefix = "builtin:";
      if (spec.size() <= kPrefix.size() || spec.compare(0, kPrefix.size(), kPrefix) != 0) {
        return 0u;
      }
      const int idx = harmony::jukebox::FindBuiltinByCueLocked(s, spec.substr(kPrefix.size()));
      return (idx >= 0) ? s.builtin_tracks[idx].bgm_id : 0u;
    };

    // If Lobby Sync has an active built-in track, carry it seamlessly into the stage!
    if (s.lobby_sync && s.active_source == harmony::jukebox::ActiveSource::kBuiltinTrack &&
        !s.active_builtin_cue.empty()) {
      const int idx = harmony::jukebox::FindBuiltinByCueLocked(s, s.active_builtin_cue);
      if (idx >= 0) {
        override_stage_id = s.builtin_tracks[idx].bgm_id;
        override_boss_id = s.builtin_tracks[idx].bgm_id;
      }
    } else if (s.play_mode == harmony::jukebox::PlayMode::kLockSelected) {
      const uint32_t bid = resolve_builtin_bgm_id(s.locked_spec);
      if (bid != 0u) {
        override_stage_id = bid;
        override_boss_id = bid;
      }
    } else if (s.play_mode == harmony::jukebox::PlayMode::kDefaultAndOverrides) {
      const int ch_idx = chapter - 1;
      if (ch_idx >= 0 && ch_idx < harmony::jukebox::kNumChapters) {
        override_stage_id = resolve_builtin_bgm_id(s.ch_stage_overrides[ch_idx]);
        override_boss_id = resolve_builtin_bgm_id(s.ch_boss_overrides[ch_idx]);
      }
      if (override_boss_id == 0u) {
        override_boss_id = resolve_builtin_bgm_id(s.global_boss_override);
      }
    } else if (s.play_mode == harmony::jukebox::PlayMode::kShuffleBuiltin &&
               !s.builtin_tracks.empty()) {
      const int sidx = harmony::jukebox::PickShuffledBuiltinIndexLocked(s, -1);
      const int bidx = harmony::jukebox::PickShuffledBuiltinIndexLocked(s, sidx);
      if (sidx >= 0) override_stage_id = s.builtin_tracks[sidx].bgm_id;
      if (bidx >= 0) override_boss_id = s.builtin_tracks[bidx].bgm_id;
    }
  }

  if (stop_preview_cue != -1 || unmute_sys) {
    const PPCContext saved_ctx = ctx;
    if (stop_preview_cue != -1) {
      ctx.r3.s64 = stop_preview_cue;
      ctx.r4.s64 = 0;
      __imp__sub_82591AB8(ctx, base);
    }
    if (unmute_sys) {
      ctx.r3.u64 = harmony::jukebox::kCatSystemBgm;
      ctx.r4.u64 = 127u;
      __imp__sub_82591D00(ctx, base);
      std::lock_guard lock(harmony::jukebox::S().mutex);
      harmony::jukebox::S().applied_mute_system_bgm = false;
    }
    ctx = saved_ctx;
  }

  if (override_stage_id != 0u) {
    ctx.r3.u64 = override_stage_id;
  }
  if (override_boss_id != 0u) {
    ctx.r4.u64 = override_boss_id;
    ctx.r5.u64 = override_boss_id;
  }

  __imp__sub_82599E00(ctx, base);
}

// sub_825994D0() -> UpdateBGM
// Called every single frame from main loop (sub_82220960) in BOTH menus and stages.
REX_HOOK_RAW(sub_825994D0) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t bgm_mgr = harmony::jukebox::ReadBgmManagerAddr(mem);

  // Pump P2P Lobby Jukebox sync + chunk streaming safely outside S().mutex!
  harmony::jukebox::PumpLobbySyncOnGameThread();

  if (mem && bgm_mgr) {
    harmony::jukebox::HarvestBuiltinTracksFromGuest(mem, bgm_mgr);

    const auto* active_p = mem->TranslateVirtual<const uint8_t*>(bgm_mgr + 80u);
    const auto* state_p = mem->TranslateVirtual<const uint8_t*>(bgm_mgr + 4u);
    const auto* slot_p = mem->TranslateVirtual<const uint8_t*>(bgm_mgr + 52u);
    const auto* loaded_p = mem->TranslateVirtual<const uint8_t*>(bgm_mgr + 76u);

    harmony::jukebox::ContextInfo ctx_now{};
    ctx_now.in_stage = (active_p && *active_p != 0u);
    const uint32_t bgm_state = state_p ? rex::memory::load_and_swap<uint32_t>(state_p) : 0u;
    const int32_t active_slot =
        slot_p ? static_cast<int32_t>(rex::memory::load_and_swap<uint32_t>(slot_p)) : -1;
    const int32_t loaded_idx =
        loaded_p ? static_cast<int32_t>(rex::memory::load_and_swap<uint32_t>(loaded_p)) : -1;

    ctx_now.is_jingle = ctx_now.in_stage && (bgm_state >= 7u && bgm_state <= 13u);
    ctx_now.is_boss = ctx_now.in_stage && (active_slot >= 0);
    ctx_now.chapter = ctx_now.in_stage ? harmony::jukebox::ReadCurrentStageChapter(mem) : 0;

    bool do_apply_mute_music = false;
    bool target_mute_music = false;
    bool do_apply_mute_sys = false;
    bool target_mute_sys = false;
    int stage_switch_vec_idx = -1;
    bool stop_preview_now = false;
    int32_t stop_preview_handle = -1;
    int start_menu_preview_idx = -1;
    harmony::jukebox::MenuPreviewState cur_preview_state =
        harmony::jukebox::MenuPreviewState::kIdle;
    int32_t cur_preview_handle = -1;
    uint32_t preview_bank_ptr = 0u;
    uint32_t preview_cue_ptr = 0u;

    {
      std::lock_guard lock(harmony::jukebox::S().mutex);
      auto& s = harmony::jukebox::S();

      if (ctx_now.in_stage && loaded_idx >= 0 &&
          loaded_idx < static_cast<int>(s.builtin_tracks.size())) {
        s.game_native_now_playing = s.builtin_tracks[loaded_idx].display_label;
      } else if (!ctx_now.in_stage) {
        s.game_native_now_playing = "Menu / Lobby Theme";
      }

      // 1. Custom audio end-of-track auto-advance (flagged cleanly by AudioWorkerMain).
      if (s.ma_sound_loaded && s.custom_playing && !s.custom_paused && s.worker_track_ended) {
        s.worker_track_ended = false;
        harmony::jukebox::OnCustomSongEndedLocked(s);
      }
      // 1b. HoD songs loop in the game's player: after builtin_song_sec, the next song.
      if (s.active_source == harmony::jukebox::ActiveSource::kBuiltinTrack &&
          s.builtin_next_at != harmony::jukebox::SteadyClock::time_point{} &&
          harmony::jukebox::SteadyClock::now() >= s.builtin_next_at) {
        if (s.repeat_one || (s.lobby_sync && !s.we_are_dj)) {
          s.builtin_next_at = harmony::jukebox::SteadyClock::now() + std::chrono::seconds(
                                                                       std::max(s.builtin_song_sec, 30));
        } else {
          s.builtin_next_at = {};
          harmony::jukebox::StepTrackLocked(s, +1, harmony::jukebox::ToastsWantedLocked(s));
        }
      }

      // 2. Context transition detection & override policy.
      const bool ctx_changed = !s.have_ctx || !ctx_now.SameSlot(s.current_ctx);
      if (ctx_changed || s.force_reapply_context) {
        s.current_ctx = ctx_now;
        s.have_ctx = true;
        s.force_reapply_context = false;
        if (!ctx_now.is_jingle) {
          harmony::jukebox::ApplyContextPolicyLocked(s, ctx_now);
        }
      }

      // 3. Consume pending built-in track switch request.
      if (s.pending_builtin_switch_idx >= 0) {
        const int req = s.pending_builtin_switch_idx;
        s.pending_builtin_switch_idx = -1;
        if (ctx_now.in_stage && !ctx_now.is_jingle) {
          stage_switch_vec_idx = req;
          if (s.preview_cue_handle != -1) {
            stop_preview_now = true;
            stop_preview_handle = s.preview_cue_handle;
            s.preview_cue_handle = -1;
            s.preview_state = harmony::jukebox::MenuPreviewState::kIdle;
          }
          s.want_mute_system_bgm.store(false, std::memory_order_release);
        } else if (!ctx_now.in_stage) {
          start_menu_preview_idx = req;
        }
      }

      if (s.pending_stop_builtin_preview) {
        s.pending_stop_builtin_preview = false;
        if (s.preview_cue_handle != -1) {
          stop_preview_now = true;
          stop_preview_handle = s.preview_cue_handle;
          s.preview_cue_handle = -1;
        }
        s.preview_state = harmony::jukebox::MenuPreviewState::kIdle;
        s.preview_target_idx = -1;
        s.want_mute_system_bgm.store(false, std::memory_order_release);
      }

      if (s.pending_restore_game_music) {
        s.pending_restore_game_music = false;
        s.applied_mute_music = true;  // force ApplyAudioVolumes() below
      }

      if (start_menu_preview_idx >= 0 &&
          start_menu_preview_idx < static_cast<int>(s.builtin_tracks.size())) {
        if (s.preview_cue_handle != -1) {
          stop_preview_now = true;
          stop_preview_handle = s.preview_cue_handle;
        }
        s.preview_target_idx = start_menu_preview_idx;
        s.preview_state = (s.preview_cue_handle != -1)
                              ? harmony::jukebox::MenuPreviewState::kStoppingOld
                              : harmony::jukebox::MenuPreviewState::kLoadingBank;
        s.preview_stop_wait_frames = 0;
        s.want_mute_system_bgm.store(true, std::memory_order_release);
        if (s.preview_state == harmony::jukebox::MenuPreviewState::kLoadingBank) {
          preview_bank_ptr = s.builtin_tracks[start_menu_preview_idx].bank_guest_ptr;
        }
      }

      cur_preview_state = s.preview_state;
      cur_preview_handle = s.preview_cue_handle;
      if (s.preview_target_idx >= 0 &&
          s.preview_target_idx < static_cast<int>(s.builtin_tracks.size())) {
        if (preview_bank_ptr == 0u) {
          preview_bank_ptr = s.builtin_tracks[s.preview_target_idx].bank_guest_ptr;
        }
        preview_cue_ptr = s.builtin_tracks[s.preview_target_idx].cue_guest_ptr;
      }

      const bool wm = s.want_mute_music.load(std::memory_order_acquire);
      if (wm != s.applied_mute_music) {
        s.applied_mute_music = wm;
        do_apply_mute_music = true;
        target_mute_music = wm;
      }
      const bool ws = s.want_mute_system_bgm.load(std::memory_order_acquire);
      if (ws != s.applied_mute_system_bgm) {
        s.applied_mute_system_bgm = ws;
        do_apply_mute_sys = true;
        target_mute_sys = ws;
      }
    }

    const bool need_guest_calls =
        do_apply_mute_music || do_apply_mute_sys || stage_switch_vec_idx >= 0 ||
        stop_preview_now || start_menu_preview_idx >= 0 ||
        cur_preview_state == harmony::jukebox::MenuPreviewState::kStoppingOld ||
        cur_preview_state == harmony::jukebox::MenuPreviewState::kLoadingBank;

    if (need_guest_calls) {
      const PPCContext saved_ctx = ctx;

      if (do_apply_mute_music) {
        if (target_mute_music) {
          ctx.r3.u64 = harmony::jukebox::kCatMusic;
          ctx.r4.u64 = 0u;
          __imp__sub_82591D00(ctx, base);
        } else {
          __imp__sub_8259A0D0(ctx, base);
        }
      }

      if (do_apply_mute_sys) {
        ctx.r3.u64 = harmony::jukebox::kCatSystemBgm;
        ctx.r4.u64 = target_mute_sys ? 0u : 127u;
        __imp__sub_82591D00(ctx, base);
      }

      if (stop_preview_now && stop_preview_handle != -1) {
        ctx.r3.s64 = stop_preview_handle;
        ctx.r4.s64 = 0;
        __imp__sub_82591AB8(ctx, base);
      }

      if (stage_switch_vec_idx >= 0) {
        auto* cue_p = mem->TranslateVirtual<uint8_t*>(bgm_mgr + 68u);
        auto* st_p = mem->TranslateVirtual<uint8_t*>(bgm_mgr + 4u);
        auto* slot0_p = mem->TranslateVirtual<uint8_t*>(bgm_mgr + 40u);
        auto* slot1_p = mem->TranslateVirtual<uint8_t*>(bgm_mgr + 44u);
        auto* slot2_p = mem->TranslateVirtual<uint8_t*>(bgm_mgr + 48u);
        if (cue_p && st_p && slot0_p && slot1_p && slot2_p) {
          const uint32_t idx_u32 = static_cast<uint32_t>(stage_switch_vec_idx);
          const uint32_t cur_slot_val = rex::memory::load_and_swap<uint32_t>(
              active_slot < 0 ? slot0_p : (active_slot == 0 ? slot1_p : slot2_p));
          const bool already_active =
              (cur_slot_val == idx_u32) &&
              (bgm_state == 1u || bgm_state == 2u || bgm_state == 4u || bgm_state == 5u);
          if (!already_active) {
            const int32_t old_cue =
                static_cast<int32_t>(rex::memory::load_and_swap<uint32_t>(cue_p));
            if (old_cue != -1) {
              ctx.r3.s64 = old_cue;
              ctx.r4.s64 = 0;
              __imp__sub_82591AB8(ctx, base);
            }
            bool lock_all_slots = false;
            {
              std::lock_guard lock(harmony::jukebox::S().mutex);
              lock_all_slots =
                  (harmony::jukebox::S().play_mode == harmony::jukebox::PlayMode::kLockSelected) ||
                  harmony::jukebox::S().lobby_sync;
            }
            if (lock_all_slots) {
              rex::memory::store_and_swap<uint32_t>(slot0_p, idx_u32);
              rex::memory::store_and_swap<uint32_t>(slot1_p, idx_u32);
              rex::memory::store_and_swap<uint32_t>(slot2_p, idx_u32);
            } else if (active_slot < 0) {
              rex::memory::store_and_swap<uint32_t>(slot0_p, idx_u32);
            } else if (active_slot == 0) {
              rex::memory::store_and_swap<uint32_t>(slot1_p, idx_u32);
            } else {
              rex::memory::store_and_swap<uint32_t>(slot2_p, idx_u32);
            }
            rex::memory::store_and_swap<uint32_t>(st_p, 3u);
          }
        }
      }

      if (start_menu_preview_idx >= 0 &&
          cur_preview_state == harmony::jukebox::MenuPreviewState::kLoadingBank &&
          preview_bank_ptr != 0u) {
        ctx.r3.u64 = preview_bank_ptr;
        __imp__sub_825912B8(ctx, base);
      } else if (cur_preview_state == harmony::jukebox::MenuPreviewState::kStoppingOld) {
        bool still_playing = false;
        if (cur_preview_handle != -1) {
          ctx.r3.s64 = cur_preview_handle;
          __imp__sub_82591BF0(ctx, base);
          still_playing = ((ctx.r3.u32 & 0xFFu) != 0u);
        }
        bool ready_to_load = !still_playing;
        {
          std::lock_guard lock(harmony::jukebox::S().mutex);
          auto& s = harmony::jukebox::S();
          if (++s.preview_stop_wait_frames > 25) ready_to_load = true;
          if (ready_to_load) {
            s.preview_cue_handle = -1;
            s.preview_state = harmony::jukebox::MenuPreviewState::kLoadingBank;
          }
        }
        if (ready_to_load && preview_bank_ptr != 0u) {
          ctx.r3.u64 = preview_bank_ptr;
          __imp__sub_825912B8(ctx, base);
        }
      } else if (cur_preview_state == harmony::jukebox::MenuPreviewState::kLoadingBank &&
                 start_menu_preview_idx < 0) {
        __imp__sub_82591728(ctx, base);
        const bool loading = ((ctx.r3.u32 & 0xFFu) != 0u);
        if (!loading && preview_cue_ptr != 0u) {
          ctx.r3.u64 = preview_cue_ptr;
          ctx.r4.u64 = 0u;
          __imp__sub_82591818(ctx, base);
          const int32_t new_cue = ctx.r3.s32;
          std::lock_guard lock(harmony::jukebox::S().mutex);
          harmony::jukebox::S().preview_cue_handle = new_cue;
          harmony::jukebox::S().preview_state = harmony::jukebox::MenuPreviewState::kPlaying;
        }
      }

      ctx = saved_ctx;
    }
  }

  harmony::extras::OnMainLoopTick(ctx, base);
  harmony::level_up::OnMainLoopTick(ctx, base);
  harmony::run_stats::Tick();
  __imp__sub_825994D0(ctx, base);
}
