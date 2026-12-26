// Co-op map pings: see map_ping.h.

#include "map_ping.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/logging.h>

#include "map_ping_core.h"
#include "mod_extras.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "stage_flow.h"
#include "testbot.h"
#include "widescreen.h"

namespace harmony::map_ping {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint8_t kPktMapPing = 9;  // extras sideband packet type (8 = run_stats)
constexpr double kShowSeconds = 8.0;
constexpr double kFadeSeconds = 2.0;
constexpr auto kSendGap = std::chrono::milliseconds(1000);
constexpr float kMaxCoord = 1.0e6f;  // castle maps are a few thousand units; anything past this is junk

#pragma pack(push, 1)
struct MapPingPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chapter;
  uint8_t kind;  // 0 = here, 1 = help (sent as a skeleton)
  float x;
  float y;
  uint64_t session_id;  // the sender's XSession: pings from another party are dropped
  uint32_t seq;
  char player_name[28];
};
#pragma pack(pop)

struct Ping {
  uint32_t from = 0;  // sender's virtual IP, 0 = this client
  std::string name;
  float x = 0.0f, y = 0.0f;
  int chapter = 0;
  int kind = 0;
  uint32_t seq = 0;
  Clock::time_point at{};
};

struct State {
  std::mutex mutex;
  std::atomic<bool> enabled{true};
  std::atomic<bool> pad_combo{true};
  bool have_local = false;
  float lx = 0.0f, ly = 0.0f;
  bool skeleton = false;
  Clock::time_point local_at{};
  Clock::time_point last_send{};
  uint32_t seq = 0;
  std::vector<Ping> pings;  // one per sender, newest replaces older
  uint16_t last_buttons = 0;
};

State& St() {
  static State s;
  return s;
}

std::string LocalName() {
  std::string n = harmony::netplay::Gamertag();
  return n.empty() ? std::string("You") : n;
}

void StoreLocked(State& s, Ping p) {
  auto it = std::find_if(s.pings.begin(), s.pings.end(),
                         [&](const Ping& q) { return q.from == p.from; });
  if (it != s.pings.end()) {
    *it = std::move(p);
  } else {
    s.pings.push_back(std::move(p));
  }
}

}  // namespace

bool Enabled() { return St().enabled.load(std::memory_order_relaxed); }
void SetEnabled(bool on) { St().enabled.store(on, std::memory_order_relaxed); }
bool PadCombo() { return St().pad_combo.load(std::memory_order_relaxed); }
void SetPadCombo(bool on) { St().pad_combo.store(on, std::memory_order_relaxed); }

void SetLocalState(float x, float y, bool skeleton) {
  if (!std::isfinite(x) || !std::isfinite(y)) return;
  auto& s = St();
  std::lock_guard lock(s.mutex);
  s.have_local = true;
  s.lx = x;
  s.ly = y;
  s.skeleton = skeleton;
  s.local_at = Clock::now();
}

bool SendPing() {
  auto& s = St();
  if (!Enabled() || !harmony::stage_flow::IsInStage()) return false;
  MapPingPacket pkt{};
  {
    std::lock_guard lock(s.mutex);
    const auto now = Clock::now();
    if (!s.have_local || now - s.local_at > std::chrono::seconds(1)) return false;
    if (s.last_send != Clock::time_point{} && now - s.last_send < kSendGap) return false;
    s.last_send = now;
    pkt.magic = harmony::extras::ExtrasNetMagic();
    pkt.version = harmony::extras::ExtrasNetWireVersion();
    pkt.type = kPktMapPing;
    pkt.chapter = static_cast<uint8_t>(
        std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 255));
    pkt.kind = s.skeleton ? 1u : 0u;
    pkt.x = s.lx;
    pkt.y = s.ly;
    pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
    pkt.seq = ++s.seq;
    const std::string n = LocalName();
    std::memcpy(pkt.player_name, n.data(), std::min(n.size(), sizeof(pkt.player_name) - 1));
    // Your own ping shows too, so you see what the party sees.
    StoreLocked(s, Ping{0u, n, pkt.x, pkt.y, pkt.chapter, pkt.kind, pkt.seq, now});
  }
  if (harmony::netplay::online::Connected()) {
    harmony::extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
  }
  REXLOG_INFO("[ping] sent {} at ({:.0f}, {:.0f}) ch {}", pkt.kind ? "help" : "here", pkt.x, pkt.y,
              pkt.chapter);
  return true;
}

void OnPadButtons(uint16_t buttons) {
  auto& s = St();
  constexpr uint16_t kCombo = 0x0040u | 0x0080u;  // left + right stick press
  const bool now_down = (buttons & kCombo) == kCombo;
  const bool was_down = (s.last_buttons & kCombo) == kCombo;
  s.last_buttons = buttons;
  if (now_down && !was_down && PadCombo()) SendPing();
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(MapPingPacket)) return;
  MapPingPacket pkt{};
  std::memcpy(&pkt, data, sizeof(pkt));
  pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
  if (!std::isfinite(pkt.x) || !std::isfinite(pkt.y) || std::fabs(pkt.x) > kMaxCoord ||
      std::fabs(pkt.y) > kMaxCoord) {
    return;
  }
  // Only pings from our own party: once we are in a session the sender must be in the same one.
  const uint64_t my_session = harmony::netplay::sessions::CurrentSessionId();
  if (my_session != 0u && pkt.session_id != my_session) return;
  const std::string name = pkt.player_name[0] ? std::string(pkt.player_name) : "Teammate";
  REXLOG_INFO("[ping] received from {} ({:08X}) {} at ({:.0f}, {:.0f}) ch {}", name, from_vip,
              pkt.kind ? "help" : "here", pkt.x, pkt.y, pkt.chapter);
  if (!Enabled()) return;
  auto& s = St();
  std::lock_guard lock(s.mutex);
  const uint32_t from = from_vip ? from_vip : 1u;
  // UDP can reorder: a ping older than (or the same as) the one still shown is dropped, so the
  // marker never jumps back or restarts its timer. Expired markers are gone, so a sender whose
  // counter restarted (new game) is accepted again after 8 s at most.
  for (const auto& p : s.pings) {
    if (p.from == from && pkt.seq <= p.seq &&
        std::chrono::duration<double>(Clock::now() - p.at).count() <= kShowSeconds) {
      return;
    }
  }
  StoreLocked(s, Ping{from, name, pkt.x, pkt.y, pkt.chapter, pkt.kind, pkt.seq, Clock::now()});
}

void Draw(ImGuiIO& io) {
  if (!Enabled() || !harmony::stage_flow::IsInStage()) return;
  const int chapter = harmony::stage_flow::CurrentStageChapter();
  std::vector<Ping> live;
  float lx = 0.0f, ly = 0.0f;
  bool have_local = false;
  const auto now = Clock::now();
  {
    auto& s = St();
    std::lock_guard lock(s.mutex);
    s.pings.erase(std::remove_if(s.pings.begin(), s.pings.end(),
                                 [&](const Ping& p) {
                                   return std::chrono::duration<double>(now - p.at).count() >
                                          kShowSeconds;
                                 }),
                  s.pings.end());
    for (const auto& p : s.pings) {
      if (p.chapter == chapter) live.push_back(p);
    }
    lx = s.lx;
    ly = s.ly;
    have_local = s.have_local;
  }
  if (live.empty() || !have_local) return;

  ImDrawList* dl = ImGui::GetForegroundDrawList();
  // Around the game's picture, not the window: at another aspect ratio, or a 16:9 picture on an
  // ultrawide screen, the window has black bars the arrows would sit in.
  const harmony::widescreen::core::Rect pic =
      harmony::widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y).picture;
  if (!pic.Valid()) return;
  const float w = pic.w, h = pic.h;
  const ImVec2 centre(pic.CentreX(), pic.CentreY());
  const float t = static_cast<float>(
      std::chrono::duration<double>(now.time_since_epoch()).count());
  for (const auto& p : live) {
    const double age = std::chrono::duration<double>(now - p.at).count();
    const float alpha = static_cast<float>(
        std::clamp((kShowSeconds - age) / kFadeSeconds, 0.0, 1.0));
    const bool help = p.kind == 1;
    const bool mine = p.from == 0u;
    const ImU32 col = help ? ImGui::GetColorU32(ImVec4(1.0f, 0.35f, 0.30f, alpha))
                           : mine ? ImGui::GetColorU32(ImVec4(0.65f, 0.96f, 0.65f, alpha))
                                  : ImGui::GetColorU32(ImVec4(0.60f, 0.88f, 1.0f, alpha));
    const ImU32 shadow = ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.75f * alpha));
    const Marker m = PlaceMarkerIn(p.x - lx, p.y - ly, pic.x, pic.y, w, h);
    const float pulse = 1.0f + 0.15f * std::sin(t * 6.0f);
    char label[96];
    if (m.here) {
      // Teammate (or your own ping) right where you are: a pulsing ring above your head.
      const ImVec2 at(centre.x, centre.y - h * 0.12f);
      dl->AddCircle(at, 18.0f * pulse, shadow, 0, 5.0f);
      dl->AddCircle(at, 18.0f * pulse, col, 0, 3.0f);
      std::snprintf(label, sizeof(label), "%s%s: here", p.name.c_str(), help ? " HELP" : "");
      const ImVec2 ts = ImGui::CalcTextSize(label);
      const ImVec2 tp(at.x - ts.x * 0.5f, at.y - 26.0f - ts.y);
      dl->AddText(ImVec2(tp.x + 1, tp.y + 1), shadow, label);
      dl->AddText(tp, col, label);
      continue;
    }
    // Arrow on a ring around the screen centre, pointing at the spot.
    const ImVec2 tip(m.x, m.y);
    const float s = 16.0f * pulse;
    const ImVec2 back(tip.x - m.dir_x * s * 1.6f, tip.y - m.dir_y * s * 1.6f);
    const ImVec2 left(back.x - m.dir_y * s, back.y + m.dir_x * s);
    const ImVec2 right(back.x + m.dir_y * s, back.y - m.dir_x * s);
    dl->AddTriangleFilled(tip, left, right, shadow);
    dl->AddTriangleFilled(ImVec2(tip.x - m.dir_x * 2.0f, tip.y - m.dir_y * 2.0f),
                          ImVec2(left.x + m.dir_x * 1.5f, left.y + m.dir_y * 1.5f),
                          ImVec2(right.x + m.dir_x * 1.5f, right.y + m.dir_y * 1.5f), col);
    std::snprintf(label, sizeof(label), "%s%s %dm", p.name.c_str(), help ? " HELP" : "",
                  m.metres);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    // Label on the inner side of the arrow, kept on screen.
    ImVec2 tp(back.x - m.dir_x * (ts.x * 0.5f + 10.0f) - ts.x * 0.5f,
              back.y - m.dir_y * (ts.y + 10.0f) - ts.y * 0.5f);
    tp.x = std::clamp(tp.x, pic.x + 4.0f, std::max(pic.x + 4.0f, pic.Right() - ts.x - 4.0f));
    tp.y = std::clamp(tp.y, pic.y + 4.0f, std::max(pic.y + 4.0f, pic.Bottom() - ts.y - 4.0f));
    dl->AddText(ImVec2(tp.x + 1, tp.y + 1), shadow, label);
    dl->AddText(tp, col, label);
  }
}

std::string DescribeForTest() {
  auto& s = St();
  std::lock_guard lock(s.mutex);
  std::string out;
  for (const auto& p : s.pings) {
    if (!out.empty()) out += "; ";
    out += p.name + " " + std::to_string(static_cast<int>(p.x)) + " " +
           std::to_string(static_cast<int>(p.y)) + " ch" + std::to_string(p.chapter) +
           (p.kind ? " help" : "");
  }
  return out;
}

}  // namespace harmony::map_ping
