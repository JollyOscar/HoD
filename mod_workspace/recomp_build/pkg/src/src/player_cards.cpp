// Player cards in the game: see player_cards.h.

#include "generated/default/harmonyrecomp_init.h"

#include "player_cards.h"

#include <algorithm>
#include <array>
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

#include <rex/hook.h>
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
#include "prestige.h"
#include "prestige_page.h"
#include "menu_pages.h"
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

// The team panel at the left of every lobby page (sub_82400140 fills it, every frame): six cards from +4, a pointer to a pointer each. In a card
// the name on it is a string: letters or a pointer to them at +4, their number at +20, the room for them at +24 (less than 16 = in the string).
// At +76 is how far the card has slid (SlideOf), in units of a picture 1920 wide: -512 = away. The panel lives on in a stage, with every card away.
constexpr uint32_t kPanelCards = 4u, kCardSlide = 76u, kCardName = 120u, kNameText = 4u, kNameSize = 20u, kNameRoom = 24u;
constexpr uint32_t kLongestName = 15;
constexpr float kAwayAt = 512.0f / 1.5f;
constexpr size_t kMostMates = 8;
constexpr size_t kPictureLate = 3;  // a frame of the game is on the screen this many frames after its panel was filled
constexpr double kResend = 2.0, kForget = 10.0, kPanelGone = 0.5;  // seconds

ImTextureID IdOf(const Texture& t) { return reinterpret_cast<ImTextureID>(t.get()); }

// ---- Shared by the threads -----------------------------------------------------------------

struct Mate {
  Said said;
  uint64_t session = 0;
  uint32_t vip = 0;
  Clock::time_point at{};
};

struct Shared {
  std::mutex mutex;
  std::condition_variable cv;  // for the thread that looks at the picture
  bool stop = false;

  std::filesystem::path file, art;
  Choice choice;
  int test = -1;

  std::map<uint32_t, Mate> mates;           // by their address
  std::array<std::string, kRows> on_cards;  // the names the game wrote on them
  std::array<float, kRows> slide{};         // where they are, see SlideOf
  Clock::time_point panel_at{};             // when the game last filled its team panel

  bool look = false;  // there are cards on the screen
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
std::thread g_worker;
rex::ui::Presenter* g_presenter = nullptr;
rex::ui::ImmediateDrawer* g_drawer = nullptr;

bool Has(achievements::Id id) { return harmony::achievements::Has(id); }

// Not under the mutex: asks the achievements.
int WornNow(const Choice& c, int test) { return test >= 0 ? (Find(test) ? test : kPlain) : Worn(c, Has, harmony::prestige::Level()); }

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
    for (size_t i = 0; i < seen.size(); ++i) {  // one that slides can't be read: it keeps what was read when it lay still
      const Slide slide = SlideOf(s.slide[i]);
      if (slide != Slide::kRest) seen[i] = slide == Slide::kMoving ? s.seen[i] : nullptr;
    }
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

// A Prestige level's card: all its frames on one sheet.
struct Moving {
  std::shared_ptr<const prestige_page::CardSheet> sheet;
  Texture sharp, smooth;
};
std::map<int, Moving> g_moving;

int FrameNow(int frames) {
  return static_cast<int>(static_cast<int64_t>(std::chrono::duration<double>(Clock::now().time_since_epoch()).count() * kFrames) % frames);
}

constexpr int kArtW = 213, kArtH = 84;

// What a card shows right now. frame = -1: nothing to show (its file is missing or it is still being read).
struct Shown {
  int frame = -1;
  Picture sharp, smooth;
};
Shown LookOf(const Card& card) {
  if (card.level == 0) {
    const Art& a = ArtOf(card);
    return a.sharp && a.smooth ? Shown{0, {IdOf(a.sharp)}, {IdOf(a.smooth)}} : Shown{};
  }
  Moving& m = g_moving[card.id];
  if (!m.sheet) {
    m.sheet = prestige_page::Card(card.level);
    if (!m.sheet || m.sheet->frames == 0 || !g_drawer) return {};
    const game_art::Picture& p = m.sheet->picture;
    m.sharp = g_drawer->CreateTexture(static_cast<uint32_t>(p.w), static_cast<uint32_t>(p.h), rex::ui::ImmediateTextureFilter::kNearest, false, p.rgba.data());
    m.smooth = g_drawer->CreateTexture(static_cast<uint32_t>(p.w), static_cast<uint32_t>(p.h), rex::ui::ImmediateTextureFilter::kLinear, false, p.rgba.data());
  }
  if (!m.sharp || !m.smooth) return {};
  Shown look;
  look.frame = FrameNow(m.sheet->frames);
  const float w = static_cast<float>(kArtW) / static_cast<float>(m.sheet->picture.w), h = static_cast<float>(kArtH) / static_cast<float>(m.sheet->picture.h);
  const float x = static_cast<float>(look.frame % m.sheet->columns) * w, y = static_cast<float>(look.frame / m.sheet->columns) * h;
  look.sharp = {IdOf(m.sharp), {x, y}, {x + w, y + h}};
  look.smooth = {IdOf(m.smooth), {x, y}, {x + w, y + h}};
  return look;
}

// Its pixels, for Paint().
std::vector<uint8_t> PixelsOf(const Card& card, int frame) {
  if (card.level == 0) return ArtOf(card).picture.rgba;
  std::vector<uint8_t> out;
  const auto& sheet = g_moving[card.id].sheet;
  if (!sheet || frame < 0) return out;
  const int x = frame % sheet->columns * kArtW, y = frame / sheet->columns * kArtH;
  for (int line = 0; line < kArtH; ++line) {
    const auto from = sheet->picture.rgba.begin() + static_cast<ptrdiff_t>(((y + line) * sheet->picture.w + x) * 4);
    out.insert(out.end(), from, from + kArtW * 4);
  }
  return out;
}

struct Row {  // one place for a card on the screen
  int card = kPlain, frame = -1;
  int orb = 0;  // the level whose orb is there
  float orb_alpha = 0.0f;
  uint64_t key = 0;
  Texture letters;
  float light = 1.0f, alpha = 0.0f;
};
std::array<Row, kRows> g_rows;

// Everybody who may lie there: this player first.
std::vector<Player> Players(Shared& s, bool* show_team) {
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
      if (session != 0u && m.session == session && Since(m.at) < kForget) players.push_back({m.said.name, m.said.xuid, m.said.card, harmony::prestige::LevelOf(m.vip)});
    }
  }
  players[0].card = WornNow(choice, test);
  players[0].prestige = harmony::prestige::Level();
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
  std::array<float, kRows> slide{};
  {
    std::lock_guard lock(s.mutex);
    s.game = {(frame.ui.x - frame.picture.x) / frame.picture.w, (frame.ui.y - frame.picture.y) / frame.picture.h,
              frame.ui.w / frame.picture.w, frame.ui.h / frame.picture.h};
    if (s.look && Since(s.seen_at) < 1.5) seen = s.seen;
    texts = s.on_cards;
    slide = s.slide;
  }
  for (size_t i = 0; i < seen.size(); ++i) {
    if (SlideOf(slide[i]) == Slide::kAway) seen[i] = nullptr;
  }
  std::array<bool, kRows> up{};
  std::transform(seen.begin(), seen.end(), up.begin(), [](const auto& p) { return p != nullptr; });
  const bool any = std::find(up.begin(), up.end(), true) != up.end();
  if (!any && std::all_of(g_rows.begin(), g_rows.end(), [](const Row& r) { return r.alpha <= 0.0f && r.orb_alpha <= 0.0f; })) return;

  bool show_team = true;
  const std::vector<Player> players = Players(s, &show_team);
  const std::array<int, kRows> whose = Whose(up, players, texts);

  const ImVec2 unit(frame.ui.w / 1280.0f, frame.ui.h / 720.0f);
  const float step = std::min(io.DeltaTime, 0.1f);
  std::string drawn, orbs;
  for (int i = 0; i < kRows; ++i) {
    const auto k = static_cast<size_t>(i);
    Row& r = g_rows[k];
    const Seen* now = seen[k].get();
    const int who = whose[k];
    const Card* card = who == kNobody || (who != 0 && !show_team) ? nullptr : Find(players[static_cast<size_t>(who)].card);
    const Shown look = card ? LookOf(*card) : Shown{};
    if (now && card) {
      if (r.key != now->key || r.card != card->id || r.frame != look.frame) {
        const std::vector<uint8_t> art = PixelsOf(*card, look.frame);
        const std::vector<uint8_t> letters = Paint(*now, *card, art.empty() ? nullptr : art.data(), kArtW, kArtH);
        r.letters = g_drawer->CreateTexture(static_cast<uint32_t>(now->w), static_cast<uint32_t>(now->h),
                                         rex::ui::ImmediateTextureFilter::kLinear, false, letters.data());
        r.key = now->key;
        r.card = card->id;
        r.frame = look.frame;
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
    const Shown shown = LookOf(*style);
    if (shown.frame < 0) continue;  // its file is missing: the game's own card stays
    const bool whole = std::abs(unit.x - std::round(unit.x)) < 0.01f && std::abs(unit.y - std::round(unit.y)) < 0.01f;
    OverGame o;
    o.art = whole ? shown.sharp : shown.smooth;
    o.letters = IdOf(r.letters);
    o.card = style;
    o.light = r.light;
    o.alpha = r.alpha;
    const ImVec2 at(frame.ui.x + (kCard.x + slide[k]) * unit.x, frame.ui.y + CardTop(i) * unit.y);
    DrawOverGame(ImGui::GetBackgroundDrawList(), at, unit, o);  // over the game, under the mod's own windows
    drawn += (drawn.empty() ? "" : "; ") + std::string("place ") + std::to_string(i + 1) + " card " + std::to_string(r.card) + (who == 0 ? " own" : "");
  }
  for (int i = 0; i < kRows; ++i) {  // the orbs, over the cards
    const auto k = static_cast<size_t>(i);
    Row& r = g_rows[k];
    const Seen* now = seen[k].get();
    const int level = whose[k] == kNobody ? 0 : players[static_cast<size_t>(whose[k])].prestige;
    if (level > 0) r.orb = level;
    r.orb_alpha = !now ? 0.0f : level > 0 ? std::min(1.0f, r.orb_alpha + step / 0.15f) : std::max(0.0f, r.orb_alpha - step / 0.15f);
    if (r.orb_alpha <= 0.0f) continue;
    const ImVec2 middle(frame.ui.x + (kCard.x + slide[k] + kOrb.x + kOrb.w * 0.5f) * unit.x, frame.ui.y + (CardTop(i) + kOrb.y + kOrb.h * 0.5f) * unit.y);
    harmony::prestige_page::DrawOrb(ImGui::GetBackgroundDrawList(), r.orb, middle, kOrb.h * unit.y, r.orb_alpha * std::min(1.0f, now->light));
    orbs += " orb " + std::to_string(i + 1) + ":" + std::to_string(r.orb);
  }
  // Once per change, so that a log from a real lobby shows how the cards found their players.
  std::string note = std::to_string(std::count(up.begin(), up.end(), true)) + " cards, " + std::to_string(players.size()) + " players known, " +
                     std::to_string(std::count_if(texts.begin(), texts.end(), [](const std::string& t) { return !t.empty(); })) + " names read, matched:";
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
    s.drawn = drawn + orbs;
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
  tab.art = [](const Card& c) { return LookOf(c).smooth; };
  tab.prestige = harmony::prestige::Level();
  tab.orb = [](ImDrawList* draw, int level, ImVec2 middle, float high) { harmony::prestige_page::DrawOrb(draw, level, middle, high, 1.0f); };
  if (!harmony::menu_pages::IsOpen()) tab.seals = harmony::prestige_page::OpenToLook;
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

void OnPanel(uint32_t panel) {
  using namespace harmony::guest;
  std::array<std::string, kRows> names;
  std::array<float, kRows> slide;
  slide.fill(-kAwayAt);
  for (uint32_t i = 0; i < static_cast<uint32_t>(kRows); ++i) {
    const uint32_t holder = U32(panel + kPanelCards + 4u * i), card = IsGuestPtr(holder) ? U32(holder) : 0u;
    if (!IsGuestPtr(card)) continue;
    slide[i] = F32(card + kCardSlide) / 1.5f;
    const uint32_t name = card + kCardName, size = U32(name + kNameSize);
    const uint32_t text = U32(name + kNameRoom) < 16u ? name + kNameText : U32(name + kNameText);
    if (size <= kLongestName && IsGuestPtr(text)) names[i].assign(reinterpret_cast<const char*>(At(text)), size);
  }
  static std::array<std::array<float, kRows>, kPictureLate> later{};
  static size_t turn = 0;
  std::swap(slide, later[turn++ % kPictureLate]);
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  s.on_cards = std::move(names);
  s.slide = slide;
  s.panel_at = Clock::now();
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  Said said;
  if (!ReadPacket(data, len, session, &said)) return;
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  std::erase_if(s.mates, [&](const auto& m) { return m.second.session != session || Since(m.second.at) > kForget; });
  if (s.mates.size() < kMostMates || s.mates.count(from_vip)) s.mates[from_vip] = {std::move(said), session, from_vip, Clock::now()};
}

void OnMainLoopTick() {
  static int sent = kPlain;
  static Clock::time_point sent_at{};
  Shared& s = S();
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  const bool menus = harmony::stage_flow::IsInMenusOrLobby();
  const std::string mine = harmony::netplay::Gamertag();
  Choice choice;
  int test;
  bool look;
  {
    std::lock_guard lock(s.mutex);
    choice = s.choice;
    test = s.test;
    // Every page with the cards, also those where the team is still being put together and those shown while a stage loads.
    look = g_presenter != nullptr && Since(s.panel_at) < kPanelGone &&
           std::any_of(s.slide.begin(), s.slide.end(), [](float x) { return SlideOf(x) != Slide::kAway; });
    if (look != s.look) {
      s.look = look;
      s.hurry = Clock::now() + std::chrono::seconds(1);
      s.cv.notify_one();
    }
  }

  // The others in the lobby are told every 2 s, so one who joins late learns it too.
  if (session == 0u || !(menus || look) || !harmony::netplay::online::Connected()) return;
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
  g_moving.clear();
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

// sub_82400140(r3 team panel): fills the six cards, each frame
REX_HOOK_RAW(sub_82400140) {
  const uint32_t panel = ctx.r3.u32;
  __imp__sub_82400140(ctx, base);
  harmony::player_cards::OnPanel(panel);
}
