// Teammate locator arrows: see teammates.h.

#include "teammates.h"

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
#include "stage_flow.h"
#include "teammate_core.h"
#include "widescreen.h"

namespace harmony::teammates {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint8_t kPktTeammatePos = 10;  // extras sideband packet type (9 = map pings)

#pragma pack(push, 1)
struct TeammatePosPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chapter;
  uint8_t flags;  // bit 0 = down (skeleton)
  float x;
  float y;
  uint64_t session_id;  // the sender's XSession: positions from another party are dropped
  uint32_t seq;
  char player_name[28];
};
#pragma pack(pop)

struct Mate {
  uint32_t from = 0;  // sender's virtual IP
  std::string name;
  float x = 0.0f, y = 0.0f;
  int chapter = 0;
  bool down = false;
  uint32_t seq = 0;
  int colour = 0;  // index into kColours, kept for the session so a friend keeps their colour
  Clock::time_point at{};
};

constexpr ImVec4 kColours[] = {
    {0.60f, 0.88f, 1.00f, 1.0f},  // light blue (same as map pings from teammates)
    {1.00f, 0.72f, 0.30f, 1.0f},  // orange
    {0.85f, 0.60f, 1.00f, 1.0f},  // violet
};
constexpr int kColourCount = static_cast<int>(sizeof(kColours) / sizeof(kColours[0]));

struct State {
  std::mutex mutex;
  std::atomic<bool> enabled{true};
  std::atomic<bool> menu_open{false};
  bool have_local = false;
  float lx = 0.0f, ly = 0.0f;
  Clock::time_point last_send{};
  uint32_t seq = 0;
  int next_colour = 0;
  std::vector<Mate> mates;
};

State& St() {
  static State s;
  return s;
}

double AgeSeconds(Clock::time_point at, Clock::time_point now) {
  return std::chrono::duration<double>(now - at).count();
}

}  // namespace

bool Enabled() { return St().enabled.load(std::memory_order_relaxed); }
void SetEnabled(bool on) { St().enabled.store(on, std::memory_order_relaxed); }
void SetMenuOpen(bool open) { St().menu_open.store(open, std::memory_order_relaxed); }

void SetLocalState(float x, float y, bool skeleton) {
  if (!ValidCoord(x, y)) return;
  auto& s = St();
  TeammatePosPacket pkt{};
  {
    std::lock_guard lock(s.mutex);
    s.have_local = true;
    s.lx = x;
    s.ly = y;
    const auto now = Clock::now();
    if (s.last_send != Clock::time_point{} && AgeSeconds(s.last_send, now) < kSendSeconds) return;
    if (!harmony::stage_flow::IsInStage() || !harmony::netplay::online::Connected()) return;
    const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
    if (session == 0u) return;  // not in a co-op session: nobody to show us to
    s.last_send = now;
    pkt.magic = harmony::extras::ExtrasNetMagic();
    pkt.version = harmony::extras::ExtrasNetWireVersion();
    pkt.type = kPktTeammatePos;
    pkt.chapter = static_cast<uint8_t>(
        std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 255));
    pkt.flags = skeleton ? 0x01u : 0x00u;
    pkt.x = x;
    pkt.y = y;
    pkt.session_id = session;
    pkt.seq = ++s.seq;
    std::string n = harmony::netplay::Gamertag();
    if (n.empty()) n = "Teammate";
    std::memcpy(pkt.player_name, n.data(), std::min(n.size(), sizeof(pkt.player_name) - 1));
  }
  harmony::extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(TeammatePosPacket)) return;
  TeammatePosPacket pkt{};
  std::memcpy(&pkt, data, sizeof(pkt));
  pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
  if (!ValidCoord(pkt.x, pkt.y)) return;
  const uint64_t my_session = harmony::netplay::sessions::CurrentSessionId();
  // Only our own party: after leaving co-op the transport can still carry old peers' packets.
  if (my_session == 0u || pkt.session_id != my_session) return;
  const uint32_t from = from_vip ? from_vip : 1u;
  const auto now = Clock::now();
  auto& s = St();
  std::lock_guard lock(s.mutex);
  auto it = std::find_if(s.mates.begin(), s.mates.end(), [&](const Mate& m) { return m.from == from; });
  if (it == s.mates.end()) {
    Mate m;
    m.from = from;
    m.colour = s.next_colour++ % kColourCount;
    s.mates.push_back(m);
    it = s.mates.end() - 1;
    it->seq = 0;
    it->at = Clock::time_point{};
  } else if (!AcceptUpdate(true, it->seq, AgeSeconds(it->at, now), pkt.seq)) {
    return;
  }
  it->name = pkt.player_name[0] ? std::string(pkt.player_name) : "Teammate";
  it->x = pkt.x;
  it->y = pkt.y;
  it->chapter = pkt.chapter;
  it->down = (pkt.flags & 0x01u) != 0;
  it->seq = pkt.seq;
  it->at = now;
}

void Draw(ImGuiIO& io) {
  if (!Enabled() || !harmony::stage_flow::IsInStage()) return;
  if (St().menu_open.load(std::memory_order_relaxed)) return;  // never over the F6 window
  const int chapter = harmony::stage_flow::CurrentStageChapter();
  const auto now = Clock::now();
  std::vector<Mate> live;
  float lx = 0.0f, ly = 0.0f;
  {
    auto& s = St();
    std::lock_guard lock(s.mutex);
    if (!s.have_local) return;
    lx = s.lx;
    ly = s.ly;
    for (const auto& m : s.mates) {
      if (m.chapter == chapter && AgeSeconds(m.at, now) <= kStaleSeconds) live.push_back(m);
    }
  }
  if (live.empty()) return;

  ImDrawList* dl = ImGui::GetForegroundDrawList();
  // Around the game's picture, like the ping arrows (map_ping.cpp).
  const harmony::widescreen::core::Rect pic =
      harmony::widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y).picture;
  if (!pic.Valid()) return;
  const float w = pic.w, h = pic.h;
  const float t = static_cast<float>(std::chrono::duration<double>(now.time_since_epoch()).count());
  std::vector<ImVec2> placed;  // arrow spots already used: teammates the same way get stacked
  for (const auto& m : live) {
    const float dx = m.x - lx, dy = m.y - ly;
    if (!ShouldShow(dx, dy, m.down)) continue;
    const harmony::map_ping::Marker mk = harmony::map_ping::PlaceMarkerIn(dx, dy, pic.x, pic.y, w, h);
    if (mk.here) continue;
    ImVec4 c = m.down ? ImVec4(1.0f, 0.35f, 0.30f, 1.0f) : kColours[m.colour % kColourCount];
    c.w = 0.85f;
    const ImU32 col = ImGui::GetColorU32(c);
    const ImU32 shadow = ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.65f));
    // Smaller than a ping arrow and a little further out, so pings stay the loud ones.
    const float pulse = m.down ? 1.0f + 0.15f * std::sin(t * 6.0f) : 1.0f;
    const float sz = 11.0f * pulse;
    int stack = 0;
    for (const auto& p : placed) {
      if (std::hypot(p.x - mk.x, p.y - mk.y) < 30.0f) ++stack;
    }
    placed.push_back(ImVec2(mk.x, mk.y));
    // Each further teammate the same way moves 30 px along the ring (sideways to the arrow) and
    // its label one line further in, so no arrow or name hides another.
    const float side = 30.0f * static_cast<float>(stack);
    const ImVec2 tip(mk.x + mk.dir_x * 10.0f - mk.dir_y * side, mk.y + mk.dir_y * 10.0f + mk.dir_x * side);
    const ImVec2 back(tip.x - mk.dir_x * sz * 1.6f, tip.y - mk.dir_y * sz * 1.6f);
    const ImVec2 left(back.x - mk.dir_y * sz, back.y + mk.dir_x * sz);
    const ImVec2 right(back.x + mk.dir_y * sz, back.y - mk.dir_x * sz);
    dl->AddTriangleFilled(tip, left, right, shadow);
    dl->AddTriangleFilled(ImVec2(tip.x - mk.dir_x * 2.0f, tip.y - mk.dir_y * 2.0f),
                          ImVec2(left.x + mk.dir_x * 1.5f, left.y + mk.dir_y * 1.5f),
                          ImVec2(right.x + mk.dir_x * 1.5f, right.y + mk.dir_y * 1.5f), col);
    char label[80];
    std::snprintf(label, sizeof(label), "%s%s %dm", m.name.c_str(), m.down ? " DOWN" : "", mk.metres);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    ImVec2 tp(back.x - mk.dir_x * (ts.x * 0.5f + 8.0f) - ts.x * 0.5f,
              back.y - mk.dir_y * (ts.y + 8.0f) - ts.y * 0.5f + stack * (ts.y + 2.0f));
    tp.x = std::clamp(tp.x, pic.x + 4.0f, std::max(pic.x + 4.0f, pic.Right() - ts.x - 4.0f));
    tp.y = std::clamp(tp.y, pic.y + 4.0f, std::max(pic.y + 4.0f, pic.Bottom() - ts.y - 4.0f));
    dl->AddText(ImVec2(tp.x + 1, tp.y + 1), shadow, label);
    dl->AddText(tp, col, label);
  }
}

std::string DescribeForTest() {
  // Same conditions as Draw, so "arrow" means one is really drawn.
  const bool drawing = Enabled() && harmony::stage_flow::IsInStage() &&
                       !St().menu_open.load(std::memory_order_relaxed);
  const int chapter = harmony::stage_flow::CurrentStageChapter();
  auto& s = St();
  std::lock_guard lock(s.mutex);
  const auto now = Clock::now();
  std::string out;
  for (const auto& m : s.mates) {
    if (AgeSeconds(m.at, now) > kStaleSeconds) continue;
    if (!out.empty()) out += "; ";
    const float dx = m.x - s.lx, dy = m.y - s.ly;
    out += m.name + " " + std::to_string(static_cast<int>(m.x)) + " " +
           std::to_string(static_cast<int>(m.y)) + " ch" + std::to_string(m.chapter) +
           " dist " + std::to_string(static_cast<int>(std::hypot(dx, dy))) + (m.down ? " down" : "") +
           (drawing && s.have_local && m.chapter == chapter && ShouldShow(dx, dy, m.down) ? " arrow" : "");
  }
  return out;
}

}  // namespace harmony::teammates
