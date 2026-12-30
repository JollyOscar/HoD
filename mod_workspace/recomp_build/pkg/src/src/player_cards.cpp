// Player cards in the game: see player_cards.h.

#include "player_cards.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/logging.h>

#include "achievements.h"
#include "database.h"
#include "extras_packet.h"
#include "guest_mem.h"
#include "mod_extras.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "player_cards_core.h"
#include "player_cards_view.h"
#include "png_core.h"
#include "safe_file.h"
#include "stage_flow.h"
#include "testbot.h"
#include "widescreen.h"

// After the mod's headers: they bring in windows.h, whose macros (near, far) break names in them.
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/presenter.h>

namespace harmony::player_cards {
namespace {

using Clock = std::chrono::steady_clock;
using Texture = std::unique_ptr<rex::ui::ImmediateTexture>;
using std::chrono::milliseconds;

double Since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

// The lobby object: a pointer to it in the save object, and in it the list of its members, 40 bytes each with the player's XUID in them.
constexpr uint32_t kSaveLobby = 0x82933588u + 19228u, kMembers = 284u, kMembersEnd = 288u, kMemberSize = 40u;
constexpr uint32_t kTextX = 48u, kTextY = 52u;  // in a text object's attributes (+4)
constexpr size_t kMostTexts = 512, kLongestName = 15;
constexpr size_t kMostMates = 8;
constexpr double kResend = 2.0, kForget = 10.0, kStillThere = 0.5;  // seconds

ImTextureID IdOf(const Texture& t) { return reinterpret_cast<ImTextureID>(t.get()); }

// ---- Shared by the threads -----------------------------------------------------------------

struct Mate {
  Said said;
  uint64_t session = 0;
  Clock::time_point at{};
};

struct Text {  // a text object of the game with a text as short as a name
  std::string text;
  int row = kNobody;  // the card it was last drawn on
  Clock::time_point drawn{};
};

struct Shared {
  std::mutex mutex;
  std::condition_variable cv;  // for the thread that looks at the picture
  bool stop = false;

  std::filesystem::path file, art;
  Choice choice;
  int test = -1;

  std::map<uint32_t, Mate> mates;           // by their address
  std::map<uint32_t, Text> texts;           // by their object
  std::array<std::string, kRows> on_cards;  // what the game wrote where the names are
  std::vector<uint64_t> members;            // XUIDs in the order of the game's list, 0 = one we don't know

  bool look = false;  // a lobby may be up
  Box game{0.0f, 0.0f, 1.0f, 1.0f};  // where the game's menus lie in its picture, as parts of it
  Clock::time_point hurry{};         // look often until then
  std::array<std::shared_ptr<const Seen>, kRows> seen{};
  Clock::time_point seen_at{};

  std::string drawn;  // for the test bed
};
Shared& S() {
  static Shared s;
  return s;
}
std::atomic<bool> g_no_texts{true};  // `texts` is empty: nothing to do when an object goes
std::atomic<bool> g_looking{false};  // as Shared::look
std::atomic<bool> g_menus{true};     // not in a stage or on the results; kept here, so that the hooks ask no other module
std::thread g_worker;
rex::ui::Presenter* g_presenter = nullptr;
rex::ui::ImmediateDrawer* g_drawer = nullptr;

bool Has(achievements::Id id) { return harmony::achievements::Has(id); }

// Not under the mutex: asks the achievements.
int WornNow(const Choice& c, int test) { return test >= 0 ? (Find(test) ? test : kPlain) : Worn(c, Has); }

// ---- Looking at the game's picture -----------------------------------------------------------

void Worker() {
  Shared& s = S();
  std::unique_lock lock(s.mutex);
  int failed = 0;
  while (!s.stop) {
    if (!s.look) {
      s.seen.fill(nullptr);
      s.cv.wait(lock, [&] { return s.stop || s.look; });
      continue;
    }
    const Box part = s.game;
    lock.unlock();
    const auto start = Clock::now();
    rex::ui::RawImage raw;
    std::array<std::shared_ptr<const Seen>, kRows> seen{};
    const bool ok = g_presenter->CaptureGuestOutput(raw) && raw.width && raw.height && raw.stride >= size_t{raw.width} * 4u &&
                    raw.data.size() >= raw.stride * (raw.height - 1u) + size_t{raw.width} * 4u;
    if (ok) {
      const Pixels px{raw.data.data(), static_cast<int>(raw.width), static_cast<int>(raw.height), raw.stride};
      const auto w = static_cast<float>(raw.width), h = static_cast<float>(raw.height);
      for (int row = 0; row < kRows; ++row) {
        Seen one = Look(px, {part.x * w, part.y * h, part.w * w, part.h * h}, row);
        if (one.up) seen[static_cast<size_t>(row)] = std::make_shared<const Seen>(std::move(one));
      }
      failed = 0;
    } else if (++failed == 5) {
      REXLOG_WARN("[cards] player cards: no picture of the game, so the lobby keeps its own cards");
    }
    lock.lock();
    if (!s.look) continue;
    bool changed = false;
    for (size_t i = 0; i < seen.size(); ++i) {
      const Seen *a = s.seen[i].get(), *b = seen[i].get();
      changed |= !a != !b || (a && b && (a->key != b->key || std::abs(a->light - b->light) > 0.02f));
    }
    const auto now = Clock::now();
    if (changed) s.hurry = now + std::chrono::seconds(1);
    s.seen = std::move(seen);
    s.seen_at = now;
    // A page that turns or a player who joins is followed closely, a lobby that rests costs little.
    const auto pause = now < s.hurry ? milliseconds(60) : failed ? milliseconds(1000) : milliseconds(220);
    s.cv.wait_until(lock, start + pause, [&] { return s.stop || !s.look; });
  }
}

// ---- Drawing (UI thread) -------------------------------------------------------------------------

struct Art {
  bool read = false;
  png::Picture picture;
  Texture sharp, smooth;
};
std::map<int, Art> g_art;
Texture g_figure;  // the player's character, for the tab

const Art& ArtOf(const Card& card) {
  Art& a = g_art[card.id];
  if (a.read || !g_drawer) return a;
  a.read = true;
  std::filesystem::path path;
  {
    std::lock_guard lock(S().mutex);
    path = S().art / (std::string(card.file) + ".png");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const png::Picture p = png::Read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
  if (p.w == 0) {
    REXLOG_WARN("[cards] player cards: no picture for {} ({})", card.name, path.string());
    return a;
  }
  a.picture = p;
  a.sharp = g_drawer->CreateTexture(p.w, p.h, rex::ui::ImmediateTextureFilter::kNearest, false, p.rgba.data());
  a.smooth = g_drawer->CreateTexture(p.w, p.h, rex::ui::ImmediateTextureFilter::kLinear, false, p.rgba.data());
  return a;
}

struct Row {  // one place for a card on the screen
  int card = kPlain;
  uint64_t key = 0;
  Texture letters;
  float light = 1.0f, alpha = 0.0f;
};
std::array<Row, kRows> g_rows;

// Everybody who may lie there: this player first.
std::vector<Player> Players(Shared& s, bool* show_team, std::vector<int>* members) {
  Choice choice;
  int test;
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  Player me{harmony::netplay::Gamertag(), harmony::netplay::OnlineXuid(), kPlain};
  std::vector<Player> players;
  {
    std::lock_guard lock(s.mutex);
    choice = s.choice;
    test = s.test;
    players.push_back(me);
    for (const auto& [from, m] : s.mates) {
      if (session != 0u && m.session == session && Since(m.at) < kForget) players.push_back({m.said.name, m.said.xuid, m.said.card});
    }
    for (const uint64_t xuid : s.members) {
      const auto it = std::find_if(players.begin(), players.end(), [&](const Player& p) { return xuid != 0u && p.xuid == xuid; });
      members->push_back(it == players.end() ? kNobody : static_cast<int>(it - players.begin()));
    }
  }
  players[0].card = WornNow(choice, test);
  *show_team = choice.show_team;
  return players;
}

}  // namespace

void Draw(ImGuiIO& io) {
  if (!g_drawer || io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) return;
  Shared& s = S();
  const harmony::widescreen::core::Frame frame = harmony::widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y);
  if (!frame.picture.Valid() || !frame.ui.Valid()) return;
  std::array<std::shared_ptr<const Seen>, kRows> seen{};
  std::array<std::string, kRows> texts;
  {
    std::lock_guard lock(s.mutex);
    s.game = {(frame.ui.x - frame.picture.x) / frame.picture.w, (frame.ui.y - frame.picture.y) / frame.picture.h,
              frame.ui.w / frame.picture.w, frame.ui.h / frame.picture.h};
    if (s.look && Since(s.seen_at) < 1.5) seen = s.seen;
    texts = s.on_cards;
  }
  std::array<bool, kRows> up{};
  std::transform(seen.begin(), seen.end(), up.begin(), [](const auto& p) { return p != nullptr; });
  const bool any = std::find(up.begin(), up.end(), true) != up.end();
  if (!any && std::all_of(g_rows.begin(), g_rows.end(), [](const Row& r) { return r.alpha <= 0.0f; })) return;

  bool show_team = true;
  std::vector<int> members;
  const std::vector<Player> players = Players(s, &show_team, &members);
  const std::array<int, kRows> whose = Whose(up, players, texts, members);

  const ImVec2 unit(frame.ui.w / 1280.0f, frame.ui.h / 720.0f);
  const float step = std::min(io.DeltaTime, 0.1f);
  std::string drawn;
  for (int i = 0; i < kRows; ++i) {
    const auto k = static_cast<size_t>(i);
    Row& r = g_rows[k];
    const Seen* now = seen[k].get();
    const int who = whose[k];
    const Card* card = who == kNobody || (who != 0 && !show_team) ? nullptr : Find(players[static_cast<size_t>(who)].card);
    if (now && card) {
      if (r.key != now->key || r.card != card->id) {
        const png::Picture& art = ArtOf(*card).picture;
        const std::vector<uint8_t> letters = Paint(*now, *card, art.rgba.data(), static_cast<int>(art.w), static_cast<int>(art.h));
        r.letters = g_drawer->CreateTexture(static_cast<uint32_t>(now->w), static_cast<uint32_t>(now->h),
                                         rex::ui::ImmediateTextureFilter::kLinear, false, letters.data());
        r.key = now->key;
        r.card = card->id;
      }
      r.light = r.alpha > 0.0f ? r.light + (now->light - r.light) * std::min(1.0f, step * 14.0f) : now->light;
      r.alpha = std::min(1.0f, r.alpha + step / 0.15f);
    } else {
      // Its paper is gone from the picture: nothing may stay behind. Another player's or the plain card: a soft change.
      r.alpha = now ? std::max(0.0f, r.alpha - step / 0.15f) : 0.0f;
    }
    if (r.alpha <= 0.0f) {
      r.letters.reset();
      r.key = 0;
      r.card = kPlain;
      continue;
    }
    const Card* style = Find(r.card);
    if (!style || !r.letters) continue;
    const Art& art = ArtOf(*style);
    if (!art.sharp || !art.smooth) continue;  // its file is missing: the game's own card stays
    const bool whole = std::abs(unit.x - std::round(unit.x)) < 0.01f && std::abs(unit.y - std::round(unit.y)) < 0.01f;
    OverGame o;
    o.art = IdOf(whole ? art.sharp : art.smooth);
    o.letters = IdOf(r.letters);
    o.card = style;
    o.light = r.light;
    o.alpha = r.alpha;
    const ImVec2 at(frame.ui.x + kCard.x * unit.x, frame.ui.y + CardTop(i) * unit.y);
    DrawOverGame(ImGui::GetBackgroundDrawList(), at, unit, o);  // over the game, under the mod's own windows
    drawn += (drawn.empty() ? "" : "; ") + std::string("place ") + std::to_string(i + 1) + " card " + std::to_string(r.card) + (who == 0 ? " own" : "");
  }
  // Once per change, so that a log from a real lobby shows how the cards found their players.
  std::string note = std::to_string(std::count(up.begin(), up.end(), true)) + " cards, " + std::to_string(players.size()) + " players known, " +
                     std::to_string(std::count_if(texts.begin(), texts.end(), [](const std::string& t) { return !t.empty(); })) + " names read, " +
                     std::to_string(members.size()) + " in the game's list (" +
                     std::to_string(std::count_if(members.begin(), members.end(), [](int m) { return m != kNobody; })) + " known), matched:";
  for (int i = 0; i < kRows; ++i) {
    if (up[static_cast<size_t>(i)]) note += " " + (whose[static_cast<size_t>(i)] == kNobody ? std::string("-") : std::to_string(whose[static_cast<size_t>(i)]));
  }
  static std::string noted;
  if (any && note != noted) {
    noted = note;
    REXLOG_INFO("[cards] player cards: {}", note);
  }
  if (harmony::testbot::Active()) {
    std::lock_guard lock(s.mutex);
    s.drawn = std::move(drawn);
  }
}

void DrawPanel() {
  Shared& s = S();
  Tab tab;
  {
    std::lock_guard lock(s.mutex);
    tab.choice = s.choice;
  }
  tab.name = harmony::netplay::Gamertag();
  const int hero = harmony::extras::ActiveCharId();
  tab.hero = kHeroes[hero > 0 && hero < static_cast<int>(std::size(kHeroes)) ? hero : 0];
  tab.has = Has;
  tab.goal = [](achievements::Id id) {
    const achievements::Row row = achievements::RowOf(id);
    return Tab::Goal{row.name, row.goal, row.progress, row.part};
  };
  tab.art = [](const Card& c) { return IdOf(ArtOf(c).smooth); };
  tab.game = harmony::database::GameArt();
  // The character as they stand, in the colours they wear
  static harmony::extras::StandingPicture shown;
  harmony::extras::StandingPicture pic;
  if (g_drawer && harmony::extras::GetStandingPicture(0.0, &pic) && pic.w > 0 && pic.h > 0 &&
      pic.rgb.size() >= static_cast<size_t>(pic.w) * static_cast<size_t>(pic.h)) {
    if (!g_figure || pic.w != shown.w || pic.h != shown.h || pic.rgb != shown.rgb) {
      std::vector<uint8_t> rgba;
      rgba.reserve(pic.rgb.size() * 4u);
      for (const uint32_t c : pic.rgb) {
        rgba.insert(rgba.end(), {static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c), static_cast<uint8_t>(c ? 255 : 0)});
      }
      g_figure = g_drawer->CreateTexture(static_cast<uint32_t>(pic.w), static_cast<uint32_t>(pic.h), rex::ui::ImmediateTextureFilter::kNearest, false, rgba.data());
      shown = std::move(pic);
    }
    tab.figure = IdOf(g_figure);
    tab.figure_size = ImVec2(static_cast<float>(shown.w), static_cast<float>(shown.h));
  }
  if (!DrawTab(tab)) return;
  std::filesystem::path file;
  {
    std::lock_guard lock(s.mutex);
    s.choice = tab.choice;
    file = s.file;
  }
  if (!file.empty() && !harmony::safe_file::Write(file, ToText(tab.choice))) REXLOG_ERROR("[cards] could not save {}", file.string());
}

// ---- Game and network threads ----------------------------------------------------------------------

void OnSetText(uint32_t object, uint32_t text) {
  const uint8_t* at = harmony::guest::At(text);
  if (!object || !at) return;
  // Letters of one byte, or two with the high one first
  const size_t wide = at[0] == 0u && at[1] != 0u ? 2u : 1u;
  std::string name;
  bool plain = true;
  while (name.size() <= kLongestName) {
    const uint8_t* c = at + name.size() * wide;
    const uint8_t low = c[wide - 1u];
    if (low == 0u && (wide == 1u || c[0] == 0u)) break;
    plain = plain && (wide == 1u || c[0] == 0u);
    name += static_cast<char>(low);
  }
  plain = plain && !name.empty() && name.size() <= kLongestName && g_menus.load(std::memory_order_relaxed);
  if (!plain && g_no_texts.load(std::memory_order_relaxed)) return;
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  if (s.texts.size() >= kMostTexts) std::erase_if(s.texts, [](const auto& t) { return Since(t.second.drawn) > kStillThere; });
  if (plain && s.texts.size() < kMostTexts) s.texts[object] = {std::move(name), kNobody, {}};
  else s.texts.erase(object);
  g_no_texts.store(s.texts.empty(), std::memory_order_relaxed);
}

void OnTextDrawn(uint32_t object) {
  if (!g_looking.load(std::memory_order_relaxed) || g_no_texts.load(std::memory_order_relaxed)) return;
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  const auto it = s.texts.find(object);
  const uint32_t attributes = it == s.texts.end() ? 0u : harmony::guest::U32(object + 4u);
  if (!harmony::guest::IsGuestPtr(attributes)) return;
  it->second.row = RowOfName(harmony::guest::F32(attributes + kTextX), harmony::guest::F32(attributes + kTextY));
  it->second.drawn = Clock::now();
}

void OnTextGone(uint32_t object) {
  if (g_no_texts.load(std::memory_order_relaxed)) return;
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  s.texts.erase(object);
  g_no_texts.store(s.texts.empty(), std::memory_order_relaxed);
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  Said said;
  if (!ReadPacket(data, len, session, &said)) return;
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  std::erase_if(s.mates, [&](const auto& m) { return m.second.session != session || Since(m.second.at) > kForget; });
  if (s.mates.size() < kMostMates || s.mates.count(from_vip)) s.mates[from_vip] = {std::move(said), session, Clock::now()};
}

void OnMainLoopTick() {
  using namespace harmony::guest;
  static int lobby_before = 0;
  static bool been_in_lobby = false;
  static int sent = kPlain;
  static Clock::time_point sent_at{};
  Shared& s = S();
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  const bool menus = harmony::stage_flow::IsInMenusOrLobby();
  g_menus.store(menus, std::memory_order_relaxed);
  const int lobby = harmony::stage_flow::LobbyKind();
  if (lobby != 0) been_in_lobby = true;
  if (!menus || harmony::stage_flow::IsOnMainMenu()) been_in_lobby = false;

  // The game's list of the players in the lobby
  std::vector<uint64_t> members;
  if (const uint32_t net = lobby != 0 ? U32(kSaveLobby) : 0u; IsGuestPtr(net)) {
    const uint32_t from = U32(net + kMembers), to = U32(net + kMembersEnd);
    if (IsGuestPtr(from) && to >= from && (to - from) % kMemberSize == 0u && (to - from) / kMemberSize <= static_cast<uint32_t>(kRows)) {
      std::vector<uint64_t> known{harmony::netplay::OnlineXuid()};
      {
        std::lock_guard lock(s.mutex);
        for (const auto& [vip, m] : s.mates) known.push_back(m.said.xuid);
      }
      for (uint32_t at = from; at != to; at += kMemberSize) {
        uint64_t who = 0;
        for (uint32_t i = 0; i + 8u <= kMemberSize; i += 4u) {
          const uint64_t v = uint64_t{U32(at + i)} << 32 | U32(at + i + 4u);
          if (v != 0u && std::find(known.begin(), known.end(), v) != known.end()) who = v;
        }
        members.push_back(who);
      }
    }
  }

  const std::string mine = harmony::netplay::Gamertag();
  Choice choice;
  int test;
  {
    std::lock_guard lock(s.mutex);
    choice = s.choice;
    test = s.test;
    const bool look = g_presenter != nullptr && menus && been_in_lobby;
    if (look != s.look || lobby != lobby_before) {
      s.look = look;
      g_looking.store(look, std::memory_order_relaxed);
      s.hurry = Clock::now() + std::chrono::seconds(1);
      s.cv.notify_one();
    }
    lobby_before = lobby;
    s.members = std::move(members);
    s.on_cards = {};
    if (look) {
      for (const auto& [object, text] : s.texts) {
        if (text.row == kNobody || Since(text.drawn) > kStillThere) continue;
        // More than one short text may lie there: only a player's name helps.
        const bool name = text.text == mine || std::any_of(s.mates.begin(), s.mates.end(), [&](const auto& m) { return m.second.said.name == text.text; });
        if (name) s.on_cards[static_cast<size_t>(text.row)] = text.text;
      }
    }
  }

  // The others in the lobby are told every 2 s, so one who joins late learns it too.
  if (session == 0u || !menus || !harmony::netplay::online::Connected()) return;
  const int worn = WornNow(choice, test);
  if (Since(sent_at) < (worn == sent ? kResend : 0.2)) return;
  sent = worn;
  sent_at = Clock::now();
  CardPacket pkt;
  pkt.magic = harmony::extras::ExtrasNetMagic();
  pkt.version = harmony::extras::ExtrasNetWireVersion();
  pkt.type = kPktPlayerCard;
  pkt.card = static_cast<uint8_t>(worn);
  pkt.session_id = session;
  pkt.xuid = harmony::netplay::OnlineXuid();
  harmony::extras_packet::CopyName(pkt.name, mine);
  harmony::extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

// ---- Set-up ------------------------------------------------------------------------------------------

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  s.file = user_data_root / "mod_player_cards.toml";
  s.art = game_data_root / "data" / "hrmod" / "player_cards";
  std::ifstream in(s.file, std::ios::binary);
  s.choice = FromText(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
}

void InitUi(rex::ui::ImmediateDrawer* drawer, rex::ui::Presenter* presenter) {
  if (!drawer || !presenter || g_worker.joinable()) return;
  g_drawer = drawer;
  g_presenter = presenter;
  g_worker = std::thread(Worker);
}

void Shutdown() {
  {
    std::lock_guard lock(S().mutex);
    S().stop = true;
    S().look = false;
  }
  S().cv.notify_one();
  if (g_worker.joinable()) g_worker.join();
  g_rows = {};
  g_art.clear();
  g_figure.reset();
  g_drawer = nullptr;
}

void TestSet(int card) {
  std::lock_guard lock(S().mutex);
  S().test = card;
}

std::string DescribeForTest() {
  std::lock_guard lock(S().mutex);
  return S().drawn.empty() ? "nothing drawn" : S().drawn;
}

}  // namespace harmony::player_cards
