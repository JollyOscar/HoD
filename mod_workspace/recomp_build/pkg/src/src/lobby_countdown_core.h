// The lobby countdown without the game in it: its rules, its packet, and the letters on its banner (lobby_countdown.h).
// Offline test: mod_workspace/tools/tests/lobby_countdown_core_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace harmony::lobby_countdown {

// ---- Rules. Times in seconds of one clock that never goes back.

constexpr double kLength = 10.0, kShowCancelled = 3.0;
constexpr int kLastSeconds = 3;  // red, with a tick each

enum class Phase : uint8_t { kNone = 0, kCounting = 1, kCancelled = 2, kStarting = 3 };

struct Count {
  Phase phase = Phase::kNone;
  uint32_t id = 0;     // of this countdown: a late "start now" or "cancel" for the last one doesn't touch the next
  double until = 0.0;  // counting: 0 is reached; cancelled: the banner goes
  int stopped_at = 0;  // cancelled: the second it showed
  std::string name;    // who started it, or cancelled it

  // 10 .. 1 while it counts
  int Second(double now) const {
    if (phase == Phase::kCounting) return std::clamp(static_cast<int>(std::ceil(until - now)), 1, static_cast<int>(kLength));
    return phase == Phase::kCancelled ? std::clamp(stopped_at, 1, static_cast<int>(kLength)) : 1;
  }
};

// The host's countdown; the others show what the host says.
class Host {
 public:
  explicit Host(uint32_t first_id = 0) { count_.id = first_id; }
  const Count& count() const { return count_; }

  bool Start(double now, std::string name) {
    if (count_.phase == Phase::kCounting || count_.phase == Phase::kStarting) return false;
    count_ = {Phase::kCounting, count_.id + 1u, now + kLength, 0, std::move(name)};
    return true;
  }
  bool StartNow(uint32_t id) {
    if (count_.phase != Phase::kCounting || id != count_.id) return false;
    count_.phase = Phase::kStarting;
    return true;
  }
  bool Cancel(uint32_t id, double now, std::string name) {
    if (count_.phase != Phase::kCounting || id != count_.id) return false;
    count_ = {Phase::kCancelled, count_.id, now + kShowCancelled, count_.Second(now), std::move(name)};
    return true;
  }
  // The lobby is left, or the start didn't happen.
  void Clear() { count_ = {Phase::kNone, count_.id, 0.0, 0, {}}; }
  // True once, when the time is up.
  bool Tick(double now) {
    if (count_.phase == Phase::kCancelled && now >= count_.until) Clear();
    if (count_.phase != Phase::kCounting || now < count_.until) return false;
    count_.phase = Phase::kStarting;
    return true;
  }

 private:
  Count count_;
};

// ---- Packet: virtual UDP port kPort, little endian as all of the mod's.

constexpr uint16_t kPort = 47663u;
constexpr uint32_t kMagic = 0x48524344u;  // 'HRCD'
constexpr uint8_t kVersion = 1u;
constexpr size_t kNameRoom = 32;

enum class Kind : uint8_t { kState = 1 /* host to all */, kStart = 2, kStartNow = 3, kCancel = 4 /* guest to host */ };

#pragma pack(push, 1)
struct Packet {
  uint32_t magic = kMagic;
  uint8_t version = kVersion;
  uint8_t kind = 0;
  uint8_t phase = 0;       // kState
  uint8_t stopped_at = 0;  // kState, cancelled
  uint32_t id = 0;         // of the countdown it is about
  uint32_t press = 0;      // of a guest's press: it is sent until the host's state shows it, and counts once
  uint32_t left_ms = 0;    // kState
  uint64_t session = 0;
  char name[kNameRoom] = {};
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 60);

inline void SetName(Packet& p, std::string_view name) {
  std::memset(p.name, 0, sizeof(p.name));
  std::memcpy(p.name, name.data(), std::min(name.size(), kNameRoom - 1u));
}
inline std::string NameOf(const Packet& p) {
  std::string s(p.name, strnlen(p.name, kNameRoom));
  std::erase_if(s, [](char c) { return static_cast<unsigned char>(c) < 0x20u; });
  return s;
}
inline bool Read(const uint8_t* data, size_t size, Packet* out) {
  if (!data || size < sizeof(Packet)) return false;
  std::memcpy(out, data, sizeof(Packet));
  return out->magic == kMagic && out->version == kVersion && out->kind >= 1u && out->kind <= 4u && out->phase <= 3u;
}
inline Packet StateOf(const Count& c, double now, uint64_t session) {
  Packet p;
  p.kind = static_cast<uint8_t>(Kind::kState);
  p.phase = static_cast<uint8_t>(c.phase);
  p.stopped_at = static_cast<uint8_t>(c.stopped_at);
  p.id = c.id;
  p.left_ms = static_cast<uint32_t>(std::clamp(c.until - now, 0.0, kLength) * 1000.0);
  p.session = session;
  SetName(p, c.name);
  return p;
}
inline Count FromState(const Packet& p, double now) {
  const double left = std::min(p.left_ms / 1000.0, kLength);
  return {static_cast<Phase>(p.phase), p.id, now + left, p.stopped_at, NameOf(p)};
}

// ---- The game's pages. In the lobby itself 12 (host) or 13 (guest); from there: characters, chapters, equipment, shop and what those open.

constexpr bool IsLobbyPage(uint32_t page) { return page == 12u || page == 13u; }
constexpr bool IsPreparing(uint32_t page) {
  return page >= 16u && page <= 61u && !(page >= 34u && page <= 40u);  // 2..11, 14, 15: before the lobby; 34..38: to the stage and its end; 39, 40, 62: alone
}

// ---- Banner: 344 x 86, the pictures of mod_assets/countdown with two lines of letters on them.

constexpr int kW = 344, kH = 86;
constexpr float kPlaceX = 65.0f, kPlaceY = 26.0f, kWide = 220.0f, kHigh = 55.0f;  // on the screen, in 1280 x 720 units
constexpr int kTextX = 86, kNameLine = 38, kSmallNameLine = 36, kSecondLine = 58, kNameWide = 150, kSmallNameWide = 158;

using Mask = std::vector<uint8_t>;  // kW x kH, 1 = letter

inline std::vector<uint32_t> Codes(std::string_view s) {  // UTF-8; a broken byte becomes '?'
  std::vector<uint32_t> out;
  for (size_t i = 0; i < s.size();) {
    const auto b = static_cast<uint8_t>(s[i]);
    const int more = b < 0x80 ? 0 : (b >> 5) == 6 ? 1 : (b >> 4) == 14 ? 2 : (b >> 3) == 30 ? 3 : -1;
    uint32_t code = more == 0 ? b : more > 0 ? b & (0x3Fu >> more) : '?';
    bool good = more >= 0 && i + static_cast<size_t>(more) < s.size();
    for (int k = 1; good && k <= more; ++k) {
      const auto c = static_cast<uint8_t>(s[i + static_cast<size_t>(k)]);
      good = (c >> 6) == 2;
      code = code << 6 | (c & 0x3Fu);
    }
    out.push_back(good ? code : '?');
    i += good ? static_cast<size_t>(more) + 1u : 1u;
  }
  return out;
}

class Letters {  // letters.bin: tools/gen_countdown.py
 public:
  enum Face { kBig = 0, kSmall = 1 };

  bool Load(const uint8_t* data, size_t size) {
    for (auto& f : faces_) f.clear();
    size_t at = 4;
    if (size < 4 || std::memcmp(data, "HCL1", 4) != 0) return false;
    for (auto& face : faces_) {
      if (at + 2 > size) return false;
      const int count = data[at] | data[at + 1] << 8;
      at += 2;
      for (int i = 0; i < count; ++i) {
        if (at + 10 > size) return false;
        const uint8_t* p = data + at;
        Letter l{static_cast<int8_t>(p[4]), static_cast<int8_t>(p[5]), p[6], p[7], p[8] | p[9] << 8, {}};
        const size_t bytes = static_cast<size_t>((l.w + 7) / 8 * l.h);
        at += 10;
        if (at + bytes > size) return false;
        l.bits.assign(data + at, data + at + bytes);
        at += bytes;
        face[p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24] = std::move(l);
      }
    }
    return !faces_[0].empty() && !faces_[1].empty();
  }
  bool Has(const std::vector<uint32_t>& text) const {
    return std::all_of(text.begin(), text.end(), [&](uint32_t c) { return faces_[kBig].count(c) && faces_[kSmall].count(c); });
  }
  float Width(Face face, const std::vector<uint32_t>& text) const {
    int w = 0;
    for (const uint32_t c : text) w += Of(face, c).step;
    return static_cast<float>(w) / 64.0f;
  }
  // x = where it begins, line = where the letters stand
  void Put(Mask& mask, Face face, const std::vector<uint32_t>& text, int x, int line) const {
    int pen = x * 64;
    for (const uint32_t c : text) {
      const Letter& l = Of(face, c);
      for (int j = 0; j < l.h; ++j) {
        for (int i = 0; i < l.w; ++i) {
          const int to_x = (pen + 32) / 64 + l.x + i, to_y = line + l.y + j;
          if (to_x < 0 || to_x >= kW || to_y < 0 || to_y >= kH) continue;
          if (l.bits[static_cast<size_t>(j * ((l.w + 7) / 8) + i / 8)] >> (7 - i % 8) & 1) mask[static_cast<size_t>(to_y * kW + to_x)] = 1;
        }
      }
      pen += l.step;
    }
  }

 private:
  struct Letter {
    int x = 0, y = 0, w = 0, h = 0, step = 0;
    std::vector<uint8_t> bits;
  };
  const Letter& Of(Face face, uint32_t code) const {
    static const Letter none;
    const auto& f = faces_[face];
    auto it = f.find(code);
    if (it == f.end()) it = f.find('?');
    return it == f.end() ? none : it->second;
  }
  std::map<uint32_t, Letter> faces_[2];
};

// The name in the large letters; a long one in the small ones, cut with dots where it has to be.
inline Mask NameMask(const Letters& letters, std::vector<uint32_t> name) {
  Mask mask(static_cast<size_t>(kW * kH), 0u);
  if (letters.Width(Letters::kBig, name) <= static_cast<float>(kNameWide)) {
    letters.Put(mask, Letters::kBig, name, kTextX, kNameLine);
    return mask;
  }
  if (letters.Width(Letters::kSmall, name) > static_cast<float>(kSmallNameWide)) {
    const std::vector<uint32_t> dots(3, '.');
    const float room = static_cast<float>(kSmallNameWide) - letters.Width(Letters::kSmall, dots);
    while (!name.empty() && letters.Width(Letters::kSmall, name) > room) name.pop_back();
    name.insert(name.end(), dots.begin(), dots.end());
  }
  letters.Put(mask, Letters::kSmall, name, kTextX, kSmallNameLine);
  return mask;
}

// Letters as the design has them: light above, gold round them, and a dark edge with a shadow. Into a kW x kH RGBA picture.
inline void PaintLetters(std::vector<uint8_t>& rgba, const Mask& letters, bool small) {
  static constexpr int kDither[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  static constexpr uint32_t kFill[4] = {0xFFFFFF, 0xFFF3D6, 0xEBCF9A, 0xC99A5A};
  const auto on = [](const Mask& m, int x, int y) { return x >= 0 && x < kW && y >= 0 && y < kH && m[static_cast<size_t>(y * kW + x)] != 0; };
  int top = kH, low = -1;
  for (int i = 0; i < kW * kH; ++i) {
    if (letters[static_cast<size_t>(i)]) top = std::min(top, i / kW), low = std::max(low, i / kW);
  }
  if (low < 0) return;
  Mask gold(letters.size(), 0u), edge(letters.size(), 0u), dark(letters.size(), 0u);
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      gold[static_cast<size_t>(y * kW + x)] = on(letters, x, y) || on(letters, x, y - 1) ||
                                              (!small && (on(letters, x - 1, y) || on(letters, x + 1, y) || on(letters, x, y + 1)));
    }
  }
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      bool any = false;
      for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) any = any || on(gold, x + i, y + j);
      }
      edge[static_cast<size_t>(y * kW + x)] = any;
    }
  }
  const float high = static_cast<float>(std::max(1, low - top));
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      const size_t i = static_cast<size_t>(y * kW + x);
      if (!edge[i] && !on(edge, x - 1, y - 1)) continue;
      const float down = static_cast<float>(y - top);
      uint32_t c = 0x07040A;
      if (letters[i]) {
        const float t = std::clamp(down / high, 0.0f, 0.9999f) * 3.0f;
        const int k = static_cast<int>(t);
        c = kFill[(t - static_cast<float>(k)) * 16.0f > static_cast<float>(kDither[y % 4][x % 4]) + 0.5f ? k + 1 : k];
      } else if (gold[i]) {
        c = down < high * 0.35f ? 0xF6C35B : down < high * 0.75f ? 0xC98A24 : 0x8A5216;
      }
      rgba[i * 4u] = static_cast<uint8_t>(c >> 16), rgba[i * 4u + 1u] = static_cast<uint8_t>(c >> 8), rgba[i * 4u + 2u] = static_cast<uint8_t>(c), rgba[i * 4u + 3u] = 255u;
    }
  }
}

// The picture in another size: every pixel is the mean of what it covers, so that small pixels stay even.
inline std::vector<uint8_t> Resized(const std::vector<uint8_t>& from, int w, int h, int to_w, int to_h) {
  std::vector<uint8_t> out(static_cast<size_t>(to_w) * static_cast<size_t>(to_h) * 4u, 0u);
  const double kx = static_cast<double>(w) / to_w, ky = static_cast<double>(h) / to_h;
  for (int y = 0; y < to_h; ++y) {
    const double y0 = y * ky, y1 = y0 + ky;
    for (int x = 0; x < to_w; ++x) {
      const double x0 = x * kx, x1 = x0 + kx;
      double sum[4] = {}, area = 0.0;
      for (int j = static_cast<int>(y0); j < h && j < y1; ++j) {
        const double part_y = std::min(y1, j + 1.0) - std::max(y0, static_cast<double>(j));
        for (int i = static_cast<int>(x0); i < w && i < x1; ++i) {
          const double part = part_y * (std::min(x1, i + 1.0) - std::max(x0, static_cast<double>(i)));
          const uint8_t* p = &from[(static_cast<size_t>(j) * static_cast<size_t>(w) + static_cast<size_t>(i)) * 4u];
          const double a = part * p[3];
          for (int c = 0; c < 3; ++c) sum[c] += a * p[c];
          sum[3] += a, area += part;
        }
      }
      uint8_t* to = &out[(static_cast<size_t>(y) * static_cast<size_t>(to_w) + static_cast<size_t>(x)) * 4u];
      for (int c = 0; c < 3 && sum[3] > 0.0; ++c) to[c] = static_cast<uint8_t>(std::lround(sum[c] / sum[3]));
      if (area > 0.0) to[3] = static_cast<uint8_t>(std::lround(sum[3] / area));
    }
  }
  return out;
}

// One pulse a second: brightest as the second begins.
inline float Pulse(double into_second) {
  constexpr float kSteps[] = {1.0f, 0.8f, 0.6f, 0.45f, 0.6f, 1.0f};
  const double at = std::clamp(into_second, 0.0, 0.9999) * 5.0;
  const int k = static_cast<int>(at);
  return kSteps[k] + (kSteps[k + 1] - kSteps[k]) * static_cast<float>(at - k);
}

}  // namespace harmony::lobby_countdown
