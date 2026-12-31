// The lobby countdown in the game: see lobby_countdown.h.
//
// Pages (docs/research/native_menus): sub_82417A60 steps the page that is up: manager +832 its place, +800 + 8 x place the page; page +128 its number,
// +136 / +140 the next page and the way it turns, +152 active, +153 leaving. Host lobby (12): +100 where the hand is (0 the left page, 1 the right one,
// 2 a question), +108 shown, +110 leaving, +113 ready. Guest lobby (13): +100, +104, +106, +109.

#include "generated/default/harmonyrecomp_init.h"

#include "lobby_countdown.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>

#include "card_sound.h"
#include "curses_page_view.h"
#include "database.h"
#include "guest_mem.h"
#include "lobby_countdown_core.h"
#include "menu_pages.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "png_core.h"
#include "stage_flow.h"
#include "ui_layout.h"
#include "widescreen.h"

// After the mod's headers: they bring in windows.h.
#include <rex/ui/immediate_drawer.h>

extern "C" REX_FUNC(__imp__sub_82417A60);

namespace harmony::lobby_countdown {
namespace {

using Texture = std::unique_ptr<rex::ui::ImmediateTexture>;
using harmony::guest::IsGuestPtr;
using harmony::guest::U32;
inline uint32_t U8(uint32_t address) { return U32(address & ~3u) >> (24u - 8u * (address & 3u)) & 0xFFu; }

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u, kSaveLobby = 19228u, kLobbyPrivate = 4u;
constexpr uint32_t kFriendsPanel = 0x8291D950u;  // -> -> object: +28 there, +36 open
constexpr uint32_t kButtonB = 14u, kButtonX = 15u, kConfirmSound = 4u, kBackSound = 0u;
constexpr uint32_t kManagerPlace = 832u, kManagerPages = 800u, kPlaces = 4u;
constexpr uint32_t kPageNumber = 128u, kPageNext = 136u, kPageWay = 140u, kPageActive = 152u, kPageLeaving = 153u;
constexpr double kTell = 0.25, kTellIdle = 1.0, kSendAgain = 0.2, kGiveUpPress = 2.0, kSilent = 3.0;  // seconds
constexpr double kBackEvery = 0.2, kForceBack = 5.0;

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Offer {  // the line with X in the lobby
  double at = -100.0;
  bool now = false;  // "Start now"
};

struct Shared {
  std::mutex mutex;
  Host host{static_cast<uint32_t>(std::chrono::system_clock::now().time_since_epoch() / std::chrono::seconds(1)) << 8};
  bool hosting = false;
  bool launch = false;                      // host: the start is due, for the game thread
  double told = -100.0;                     // host: the last state sent
  std::map<uint32_t, uint32_t> last_press;  // host: by guest
  Count heard;                              // guest: what the host says
  double heard_at = -100.0;
  uint32_t host_vip = 0;
  Packet press;  // guest: sent until the host's state shows it
  double pressed_at = -100.0, sent_at = -100.0;
  bool pressing = false;
  Offer offer;
  uint32_t page = 0;
  bool here = false;  // in the lobby or one of its menus
};
Shared& S() {
  static Shared s;
  return s;
}

// What the game may see of the buttons during the step it takes now. Game thread.
enum class Keep : uint8_t { kAll, kNoBack, kNothing, kOnlyBack };
thread_local Keep g_keep = Keep::kAll;
double g_back_at = -100.0, g_pull_since = -1.0;

const Count& NowLocked(Shared& s) {
  static const Count none;
  if (!s.here) return none;
  if (s.hosting) return s.host.count();
  return Now() - s.heard_at < kSilent ? s.heard : none;
}

void Broadcast(const Packet& p) {
  if (!netplay::online::Connected()) return;
  const uint32_t self = netplay::online::VirtualIp();
  for (const auto& peer : netplay::online::Peers()) {
    if (peer.vip != 0u && peer.vip != self) netplay::online::Send(peer.vip, kPort, kPort, &p, sizeof(p));
  }
}

template <class... Args>
uint32_t Call(PPCContext& ctx, uint8_t* base, PPCFunc* function, Args... args) {
  const PPCContext saved = ctx;
  const uint32_t values[] = {static_cast<uint32_t>(args)..., 0u};
  ctx.r3.u64 = values[0];
  if constexpr (sizeof...(args) > 1) ctx.r4.u64 = values[1];
  function(ctx, base);
  const uint32_t result = ctx.r3.u32;
  ctx = saved;
  return result;
}

bool Pressed(PPCContext& ctx, uint8_t* base, uint32_t button) {
  return (Call(ctx, base, sub_82445228, button, U32(kSave + kSavePad)) & 0xFFu) != 0u;
}

bool FriendsPanelOpen() {
  const uint32_t holder = U32(kFriendsPanel), panel = IsGuestPtr(holder) ? U32(holder) : 0u;
  return IsGuestPtr(panel) && U32(panel + 28u) != 0u && U32(panel + 36u) != 0u;
}

void OnNetPacket(uint32_t from, uint16_t, const uint8_t* data, size_t size) {
  Packet p;
  if (!Read(data, size, &p)) return;
  const uint64_t session = netplay::sessions::CurrentSessionId();
  // A search connects to every public room: only our own one counts.
  if (session == 0u || p.session != session) return;
  const bool hosting = netplay::sessions::IsHosting();
  const double now = Now();
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  if (static_cast<Kind>(p.kind) == Kind::kState) {
    if (hosting) return;
    s.heard = FromState(p, now);
    s.heard_at = now;
    s.host_vip = from;
    return;
  }
  if (!hosting || !s.here) return;
  if (const auto it = s.last_press.find(from); it != s.last_press.end() && it->second == p.press) return;
  s.last_press[from] = p.press;
  const std::string name = NameOf(p);
  bool done = false;
  switch (static_cast<Kind>(p.kind)) {
    case Kind::kStart: done = s.host.Start(now, name); break;
    case Kind::kStartNow: done = s.launch = s.host.StartNow(p.id); break;
    case Kind::kCancel: done = s.host.Cancel(p.id, now, name); break;
    default: break;
  }
  if (done) s.told = -100.0;
  REXLOG_INFO("[countdown] {} pressed {}{}", name, p.kind == 2 ? "start" : p.kind == 3 ? "start now" : "cancel", done ? "" : " (too late)");
}

// A press of this player.
void Press(Kind kind) {
  const std::string name = netplay::Gamertag();
  const uint64_t session = netplay::sessions::CurrentSessionId();
  const double now = Now();
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  const uint32_t id = NowLocked(s).id;
  REXLOG_INFO("[countdown] own press: {}", kind == Kind::kStart ? "start" : kind == Kind::kStartNow ? "start now" : "cancel");
  if (s.hosting) {
    if (kind == Kind::kStart) s.host.Start(now, name);
    else if (kind == Kind::kStartNow) s.launch = s.host.StartNow(id);
    else s.host.Cancel(id, now, name);
    s.told = -100.0;
    return;
  }
  static uint32_t press = static_cast<uint32_t>(std::chrono::system_clock::now().time_since_epoch() / std::chrono::milliseconds(1));
  s.press = {};
  s.press.kind = static_cast<uint8_t>(kind);
  s.press.id = id;
  s.press.press = ++press;
  s.press.session = session;
  SetName(s.press, name);
  s.pressing = true;
  s.pressed_at = now;
  s.sent_at = -100.0;
}

// The host's state shows what the press was for, or it has taken too long.
bool PressDone(const Shared& s, double now) {
  if (now - s.pressed_at > kGiveUpPress) return true;
  if (static_cast<Kind>(s.press.kind) == Kind::kStart) return s.heard.id != s.press.id;
  return s.heard.id != s.press.id || s.heard.phase != Phase::kCounting;
}

void Sounds(const Count& c, double now) {
  static uint32_t rung = 0;
  static int ticked = 0;
  if (c.phase != Phase::kCounting) return;
  const int second = c.Second(now);
  if (rung != c.id) {
    rung = c.id;
    ticked = 0;
    if (second > kLastSeconds) card_sound::PlayCountdown(false);
    REXLOG_INFO("[countdown] {} started it, {:.1f} s left", c.name, c.until - now);
  }
  if (second <= kLastSeconds && second != ticked) {
    ticked = second;
    card_sound::PlayCountdown(true);
  }
}

// Each step of the game's menus, before the page that is up takes it.
void OnPages(uint8_t* base, uint32_t manager) {
  const uint32_t place = U32(manager + kManagerPlace);
  const uint32_t page = place < kPlaces ? U32(manager + kManagerPages + 8u * place) : 0u;
  if (!IsGuestPtr(page)) return;
  const uint32_t number = U32(page + kPageNumber);
  const uint64_t session = netplay::sessions::CurrentSessionId();
  const bool hosting = netplay::sessions::IsHosting();
  const bool here = session != 0u && (IsLobbyPage(number) || IsPreparing(number)) && netplay::online::Connected();
  const bool starting = stage_flow::LobbyStarting();
  const double now = Now();

  Shared& s = S();
  Packet state, press;
  bool tell = false, send = false, launch = false, drop = false;
  uint32_t host_vip = 0;
  Count count;
  {
    std::lock_guard lock(s.mutex);
    if (s.here && !here) {
      REXLOG_INFO("[countdown] left the lobby (page {})", number);
      s.pressing = false;
      s.heard = {};
      s.heard_at = -100.0;
      s.last_press.clear();
      s.launch = false;
      if (s.hosting) {
        s.host.Clear();
        s.told = -100.0;
        state = StateOf(s.host.count(), now, session);
        tell = session != 0u;
      }
    }
    s.here = here;
    s.hosting = hosting;
    s.page = number;
    if (here && hosting) {
      if (s.host.Tick(now)) s.launch = true;
      launch = std::exchange(s.launch, false);
      // The start didn't happen in time (stage_flow says so): back to a lobby at rest.
      if (!launch && !starting && s.host.count().phase == Phase::kStarting) s.host.Clear();
      if (launch || now - s.told >= (s.host.count().phase == Phase::kNone ? kTellIdle : kTell)) {
        s.told = now;
        state = StateOf(s.host.count(), now, session);
        tell = true;
      }
    } else if (here && s.pressing) {
      if (PressDone(s, now)) s.pressing = false;
      else if (now - s.sent_at >= kSendAgain) {
        s.sent_at = now;
        press = s.press;
        host_vip = s.host_vip;
        send = host_vip != 0u;
      }
    }
    count = NowLocked(s);
    // The host gave up (or is gone): this player's buttons are their own again.
    drop = starting && !hosting && (now - s.heard_at > kSilent || (s.heard.phase == Phase::kNone && now - s.heard_at < kTellIdle));
  }
  if (drop) {
    REXLOG_INFO("[countdown] the host isn't starting any more");
    stage_flow::DropLobbyStart();
  }
  if (tell) Broadcast(state);
  if (send) netplay::online::Send(host_vip, kPort, kPort, &press, sizeof(press));
  if (launch) {
    REXLOG_INFO("[countdown] the stage starts");
    if (!stage_flow::RequestLobbyStart()) REXLOG_WARN("[countdown] the stage could not be started from here");
  }
  Sounds(count, now);

  // The time is up and this player is still in the shop or the like: back to the lobby, the way B goes. So every menu closes as it does by hand.
  if (!here || !stage_flow::LobbyStarting() || IsLobbyPage(number)) {
    g_pull_since = -1.0;
    return;
  }
  stage_flow::RepeatHostCommand();
  if (g_pull_since < 0.0) {
    g_pull_since = now;
    REXLOG_INFO("[countdown] bringing the player back from page {}", number);
  }
  if (menu_pages::IsOpen()) menu_pages::Close();
  g_keep = Keep::kNothing;
  if (U8(page + kPageActive) == 0u || U8(page + kPageLeaving) != 0u) return;
  if (now - g_pull_since > kForceBack) {
    REXLOG_WARN("[countdown] page {} doesn't close by itself: turned back", number);
    REX_STORE_U32(page + kPageNext, hosting ? 12u : 13u);
    REX_STORE_U32(page + kPageWay, 1u);
    REX_STORE_U8(page + kPageLeaving, 1u);
    g_pull_since = now;
  } else if (now - g_back_at >= kBackEvery) {
    g_back_at = now;
    g_keep = Keep::kOnlyBack;
  }
}

// ---- Drawing (UI thread) ---------------------------------------------------------------------

struct Ui {
  bool read = false;
  std::vector<uint8_t> pictures[10];  // kW x kH RGBA
  Letters letters;
  Texture glow[2];
  int glow_w = 0, glow_h = 0;
  Texture banner;
  std::string key;
};
Ui g_ui;
rex::ui::ImmediateDrawer* g_drawer = nullptr;
std::filesystem::path g_dir;

std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return {bytes.begin(), bytes.end()};
}

bool ReadArt() {
  if (g_ui.read) return !g_ui.pictures[0].empty();
  g_ui.read = true;
  std::vector<uint8_t> pictures[10];
  for (int n = 1; n <= 10; ++n) {
    const auto bytes = ReadFile(g_dir / ("countdown-" + std::string(n < 10 ? "0" : "") + std::to_string(n) + ".png"));
    png::Picture p = png::Read(bytes.data(), bytes.size());
    if (p.w != static_cast<uint32_t>(kW) || p.h != static_cast<uint32_t>(kH)) {
      REXLOG_WARN("[countdown] no picture for {} in {}", n, g_dir.string());
      return false;
    }
    pictures[n - 1] = std::move(p.rgba);
  }
  const auto letters = ReadFile(g_dir / "letters.bin");
  if (!g_ui.letters.Load(letters.data(), letters.size())) {
    REXLOG_WARN("[countdown] no letters in {}", g_dir.string());
    return false;
  }
  const auto bytes = ReadFile(g_dir / "glow.png");
  if (const png::Picture p = png::Read(bytes.data(), bytes.size()); p.w != 0u) {
    for (size_t k = 0; k < 2; ++k) {
      std::vector<uint8_t> white(p.rgba.size(), 255u);
      for (size_t i = 0; i < white.size(); i += 4) white[i + 3u] = p.rgba[i + k];
      g_ui.glow[k] = g_drawer->CreateTexture(p.w, p.h, rex::ui::ImmediateTextureFilter::kLinear, false, white.data());
    }
  }
  for (int i = 0; i < 10; ++i) g_ui.pictures[i] = std::move(pictures[i]);
  return true;
}

// A name with letters the banner's typefaces don't have (Japanese, symbols): in one of Windows' own. Empty: none has them all.
Mask SystemName(const std::vector<uint32_t>& name) {
  ImVector<ImWchar> ranges;
  for (const uint32_t c : name) {
    if (c > 0xFFFFu) return {};
    ranges.push_back(static_cast<ImWchar>(c)), ranges.push_back(static_cast<ImWchar>(c));
  }
  ranges.push_back(0);
  for (const char* file : {"segoeui.ttf", "meiryo.ttc", "msgothic.ttc", "malgun.ttf", "msyh.ttc", "seguisym.ttf"}) {
    std::vector<uint8_t> bytes = ReadFile(std::filesystem::path("C:\\Windows\\Fonts") / file);
    if (bytes.size() < 1024) continue;
    ImFontAtlas atlas;
    atlas.Flags |= ImFontAtlasFlags_NoMouseCursors | ImFontAtlasFlags_NoBakedLines;
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.OversampleH = 1;
    constexpr float kSize = 28.0f;
    ImFont* font = atlas.AddFontFromMemoryTTF(bytes.data(), static_cast<int>(bytes.size()), kSize, &config, ranges.Data);
    unsigned char* pixels = nullptr;
    int w = 0, h = 0;
    atlas.GetTexDataAsAlpha8(&pixels, &w, &h);
    ImFontBaked* baked = font ? font->GetFontBaked(kSize) : nullptr;
    if (!pixels || !baked) continue;
    bool all = true;
    for (const uint32_t c : name) all = all && baked->FindGlyphNoFallback(static_cast<ImWchar>(c)) != nullptr;
    if (!all) continue;
    Mask mask(static_cast<size_t>(kW * kH), 0u);
    float x = static_cast<float>(kTextX);
    const float top = static_cast<float>(kNameLine + 1) - std::round(baked->Ascent);
    for (const uint32_t c : name) {
      const ImFontGlyph& g = *baked->FindGlyphNoFallback(static_cast<ImWchar>(c));
      if (x + g.AdvanceX > static_cast<float>(kTextX + kSmallNameWide)) break;
      const int gx = static_cast<int>(std::lround(g.U0 * static_cast<float>(w))), gy = static_cast<int>(std::lround(g.V0 * static_cast<float>(h)));
      const int gw = static_cast<int>(std::lround((g.U1 - g.U0) * static_cast<float>(w))), gh = static_cast<int>(std::lround((g.V1 - g.V0) * static_cast<float>(h)));
      for (int j = 0; j < gh; ++j) {
        for (int i = 0; i < gw; ++i) {
          const int to_x = static_cast<int>(std::lround(x + g.X0)) + i, to_y = static_cast<int>(std::lround(top + g.Y0)) + j;
          if (to_x >= 0 && to_x < kW && to_y >= 0 && to_y < kH && pixels[(gy + j) * w + gx + i] >= 110) mask[static_cast<size_t>(to_y * kW + to_x)] = 1;
        }
      }
      x += g.AdvanceX;
    }
    return mask;
  }
  return {};
}

// The words lie on every second's picture alike.
void MakeBanner(int second, const std::string& name, const char* line, int w, int h) {
  const std::string key = std::to_string(second) + "|" + name + "|" + line + "|" + std::to_string(w) + "x" + std::to_string(h);
  if (key == g_ui.key && g_ui.banner) return;
  static std::string masked;
  static Mask mask;
  if (masked != name || mask.empty()) {
    const std::vector<uint32_t> codes = Codes(name);
    mask = g_ui.letters.Has(codes) ? Mask{} : SystemName(codes);
    if (mask.empty()) mask = NameMask(g_ui.letters, codes);
    masked = name;
  }
  std::vector<uint8_t> rgba = g_ui.pictures[second - 1];
  PaintLetters(rgba, mask, false);
  Mask words(static_cast<size_t>(kW * kH), 0u);
  g_ui.letters.Put(words, Letters::kSmall, Codes(line), kTextX, kSecondLine);
  PaintLetters(rgba, words, true);
  const std::vector<uint8_t> sized = Resized(rgba, kW, kH, w, h);
  g_ui.banner = g_drawer->CreateTexture(static_cast<uint32_t>(w), static_cast<uint32_t>(h), rex::ui::ImmediateTextureFilter::kLinear, false, sized.data());
  g_ui.key = key;
}

ImTextureID IdOf(const Texture& t) { return reinterpret_cast<ImTextureID>(t.get()); }

}  // namespace

void Draw(ImGuiIO& io) {
  if (!g_drawer || io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) return;
  const double now = Now();
  Count count;
  Offer offer;
  {
    std::lock_guard lock(S().mutex);
    count = NowLocked(S());
    offer = S().offer;
  }
  if (now - offer.at < 0.15) {
    if (book::Art* art = database::GameArt()) {
      curses_page::DrawPrompt(*art, ImGui::GetBackgroundDrawList(), io.DisplaySize, 'X', 868.0f, 598.0f, offer.now ? "Start now" : "Start countdown");
    }
  }
  if (count.phase == Phase::kNone) {
    g_ui.banner.reset();
    return;
  }
  const widescreen::core::Frame frame = widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y);
  if (!frame.ui.Valid() || !ReadArt()) return;
  constexpr const char* kId = "##hrmod_countdown";
  const float unit_x = frame.ui.w / 1280.0f, unit_y = frame.ui.h / 720.0f, scale = ui_layout::Scale(kId);
  const ImVec2 size(std::round(kWide * unit_x * scale), std::round(kHigh * unit_y * scale));
  const int second = count.Second(now);
  MakeBanner(second, count.name, count.phase == Phase::kCancelled ? "cancelled" : "started the countdown", std::max(1, static_cast<int>(size.x)), std::max(1, static_cast<int>(size.y)));
  if (!g_ui.banner) return;
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
  if (ui_layout::Begin(kId, ImVec2(frame.ui.x + kPlaceX * unit_x, frame.ui.y + kPlaceY * unit_y), ImVec2(0.0f, 0.0f), kFlags)) {
    const ImVec2 pos = ImGui::GetWindowPos(), at(std::round(pos.x), std::round(pos.y)), to(at.x + size.x, at.y + size.y);
    // Over the mod's other small windows in that corner, which lie in windows of their own
    ImDrawList* draw = ui_layout::Editing() ? ImGui::GetWindowDrawList() : ImGui::GetForegroundDrawList();
    draw->PushClipRectFullScreen();
    if (count.phase != Phase::kCancelled && g_ui.glow[0] && g_ui.glow[1]) {
      const bool hot = count.phase == Phase::kStarting || second <= kLastSeconds;
      const float strong = count.phase == Phase::kStarting ? 1.0f : Pulse(1.0 - (count.until - now - std::floor(count.until - now)));
      const ImU32 colour = hot ? IM_COL32(255, 44, 28, static_cast<int>(255.0f * strong)) : IM_COL32(255, 206, 92, static_cast<int>(255.0f * strong));
      const ImVec2 round(size.x * 70.0f / 440.0f, size.y * 70.0f / 110.0f);
      for (const Texture& glow : g_ui.glow) draw->AddImage(IdOf(glow), {at.x - round.x, at.y - round.y}, {to.x + round.x, to.y + round.y}, {0.0f, 0.0f}, {1.0f, 1.0f}, colour);
    }
    draw->AddImage(IdOf(g_ui.banner), at, to);
    draw->PopClipRect();
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
}

void Init(const std::filesystem::path& game_data_root) { g_dir = game_data_root / "data" / "hrmod" / "countdown"; }
void InitUi(rex::ui::ImmediateDrawer* drawer) { g_drawer = drawer; }
void Shutdown() {
  g_ui = {};
  g_drawer = nullptr;
}
void StartNetSync() { netplay::online::Listen(kPort, &OnNetPacket); }

bool OnButton(PPCContext& ctx) {
  if (g_keep == Keep::kAll) return false;
  const uint32_t button = ctx.r3.u32;
  if (g_keep == Keep::kNoBack && button != kButtonB) return false;
  ctx.r3.u64 = g_keep == Keep::kOnlyBack && button == kButtonB ? 1u : 0u;
  return true;
}

LobbyStep::LobbyStep(PPCContext& ctx, uint8_t* base, uint32_t lobby, uint32_t page) {
  const bool host = page == 12u;
  const bool leaving = U8(lobby + (host ? 110u : 106u)) != 0u, shown = U8(lobby + (host ? 108u : 104u)) != 0u, ready = U8(lobby + (host ? 113u : 109u)) != 0u;
  const uint32_t hand = U32(lobby + 100u);
  if (leaving) return;
  if (stage_flow::LobbyStarting()) {
    // Nobody steps out of line now. stage_flow presses Ready and Start, with the hand on the left page.
    g_keep = Keep::kNothing;
    if (hand != 0u && Now() - g_back_at >= kBackEvery) {
      g_back_at = Now();
      g_keep = Keep::kOnlyBack;
    }
    return;
  }
  if (!shown || hand != 0u || FriendsPanelOpen() || menu_pages::IsOpen()) return;
  bool counting = false, offered = false;
  {
    Shared& s = S();
    const uint32_t net = U32(kSave + kSaveLobby);
    // Alone the game starts only a private room. A guest's host has to know the countdown.
    const bool enough = host ? netplay::sessions::HostedMemberCount() > 1 || (IsGuestPtr(net) && U8(net + kLobbyPrivate) != 0u) : true;
    std::lock_guard lock(s.mutex);
    counting = NowLocked(s).phase == Phase::kCounting;
    offered = ready && s.here && enough && (host ? s.hosting : Now() - s.heard_at < kSilent);
    if (offered) s.offer = {Now(), counting};
  }
  if (counting && Pressed(ctx, base, kButtonB)) {
    Press(Kind::kCancel);
    Call(ctx, base, sub_823DC270, kBackSound);
    g_keep = Keep::kNoBack;  // the player stays ready
  } else if (offered && Pressed(ctx, base, kButtonX)) {
    Press(counting ? Kind::kStartNow : Kind::kStart);
    Call(ctx, base, sub_823DC270, kConfirmSound);
  }
}

LobbyStep::~LobbyStep() { g_keep = Keep::kAll; }

std::string DescribeForTest() {
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  const Count& c = NowLocked(s);
  constexpr const char* kPhases[] = {"none", "counting", "cancelled", "starting"};
  const bool offered = Now() - s.offer.at < 0.2;
  return std::string(kPhases[static_cast<int>(c.phase)]) + " second " + std::to_string(c.phase == Phase::kNone ? 0 : c.Second(Now())) + " by '" + c.name + "' prompt '" +
         (offered ? s.offer.now ? "Start now" : "Start countdown" : "") + "' page " + std::to_string(s.page);
}

namespace {
void Step(PPCContext& ctx, uint8_t* base) {
  OnPages(base, ctx.r3.u32);
  __imp__sub_82417A60(ctx, base);
  g_keep = Keep::kAll;
}
}  // namespace

}  // namespace harmony::lobby_countdown

// sub_82417A60(r3 page manager): the page that is up takes a step
REX_HOOK_RAW(sub_82417A60) { harmony::lobby_countdown::Step(ctx, base); }
