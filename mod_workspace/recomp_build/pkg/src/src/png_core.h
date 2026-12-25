// Reads the small PNG pictures that lie next to the game (its achievements'), 8 bits per channel and not interlaced.
// Not a general reader: anything else, or a damaged file, gives an empty picture. No game code in here (offline test:
// tools/tests/achievements_core_test.cpp).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace harmony::png {

struct Picture {
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> rgba;
};

namespace detail {

struct Bits {
  const uint8_t* at;
  const uint8_t* end;
  uint32_t held = 0;
  int count = 0;
  bool bad = false;
  uint32_t Take(int n) {
    while (count < n) {
      if (at == end) {
        bad = true;
        return 0;
      }
      held |= static_cast<uint32_t>(*at++) << count;
      count += 8;
    }
    const uint32_t v = held & ((1u << n) - 1u);
    held >>= n;
    count -= n;
    return v;
  }
};

struct Codes {  // canonical Huffman codes, up to 15 bits
  std::array<uint16_t, 16> count{};
  std::array<uint16_t, 288> symbol{};
  void Build(const uint8_t* lengths, int n) {
    count.fill(0);
    for (int i = 0; i < n; ++i) ++count[lengths[i]];
    count[0] = 0;
    std::array<uint16_t, 16> start{};
    for (size_t i = 1; i < 16; ++i) start[i] = static_cast<uint16_t>(start[i - 1] + count[i - 1]);
    for (int i = 0; i < n; ++i) {
      if (lengths[i]) symbol[start[lengths[i]]++] = static_cast<uint16_t>(i);
    }
  }
  int Read(Bits& in) const {
    int code = 0, first = 0, index = 0;
    for (size_t len = 1; len < 16; ++len) {
      code |= static_cast<int>(in.Take(1));
      const int n = count[len];
      if (in.bad) return -1;
      if (code - n < first) return symbol[static_cast<size_t>(index + code - first)];
      index += n;
      first = (first + n) << 1;
      code <<= 1;
    }
    return -1;
  }
};

inline bool Inflate(Bits in, size_t size, std::vector<uint8_t>* out) {
  static constexpr uint16_t kLen[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static constexpr uint8_t kLenBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static constexpr uint16_t kDist[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static constexpr uint8_t kDistBits[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  static constexpr uint8_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  for (bool last = false; !last;) {
    last = in.Take(1) != 0;
    const uint32_t type = in.Take(2);
    if (in.bad || type == 3) return false;
    if (type == 0) {
      in.held = 0;
      in.count = 0;
      const uint32_t n = in.Take(16);
      in.Take(16);
      if (in.bad || static_cast<size_t>(in.end - in.at) < n || out->size() + n > size) return false;
      out->insert(out->end(), in.at, in.at + n);
      in.at += n;
      continue;
    }
    std::array<uint8_t, 320> lengths{};
    int literals = 288, distances = 30;
    if (type == 1) {
      for (size_t i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
      for (size_t i = 288; i < 318; ++i) lengths[i] = 5;
    } else {
      literals = static_cast<int>(in.Take(5)) + 257;
      distances = static_cast<int>(in.Take(5)) + 1;
      const uint32_t n = in.Take(4) + 4;
      if (literals > 286 || distances > 30) return false;
      std::array<uint8_t, 19> small{};
      for (uint32_t i = 0; i < n; ++i) small[kOrder[i]] = static_cast<uint8_t>(in.Take(3));
      Codes codes;
      codes.Build(small.data(), 19);
      for (int i = 0; i < literals + distances;) {
        const int s = codes.Read(in);
        if (s < 0 || in.bad) return false;
        if (s < 16) {
          lengths[static_cast<size_t>(i++)] = static_cast<uint8_t>(s);
          continue;
        }
        if (s == 16 && i == 0) return false;
        const uint8_t value = s == 16 ? lengths[static_cast<size_t>(i - 1)] : uint8_t{0};
        int repeat = static_cast<int>(s == 16 ? 3 + in.Take(2) : s == 17 ? 3 + in.Take(3) : 11 + in.Take(7));
        if (i + repeat > literals + distances) return false;
        while (repeat-- > 0) lengths[static_cast<size_t>(i++)] = value;
      }
    }
    Codes literal, distance;
    literal.Build(lengths.data(), literals);
    distance.Build(lengths.data() + literals, distances);
    for (;;) {
      const int s = literal.Read(in);
      if (s < 0 || in.bad) return false;
      if (s == 256) break;
      if (s < 256) {
        if (out->size() >= size) return false;
        out->push_back(static_cast<uint8_t>(s));
        continue;
      }
      if (s > 285) return false;
      const size_t n = kLen[s - 257] + in.Take(kLenBits[s - 257]);
      const int d = distance.Read(in);
      if (d < 0 || d > 29) return false;
      const size_t back = kDist[d] + in.Take(kDistBits[d]);
      if (in.bad || back > out->size() || out->size() + n > size) return false;
      for (size_t i = 0; i < n; ++i) out->push_back((*out)[out->size() - back]);
    }
  }
  return true;
}

}  // namespace detail

inline Picture Read(const uint8_t* data, size_t size) {
  constexpr uint8_t kHead[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  constexpr uint32_t kMaxSide = 1024;
  if (size < 8 || std::memcmp(data, kHead, 8) != 0) return {};
  const auto u32 = [&](size_t at) {
    return static_cast<uint32_t>(data[at]) << 24 | static_cast<uint32_t>(data[at + 1]) << 16 |
           static_cast<uint32_t>(data[at + 2]) << 8 | data[at + 3];
  };
  uint32_t w = 0, h = 0;
  size_t channels = 0;
  std::vector<uint8_t> packed;
  for (size_t at = 8; at + 12 <= size;) {
    const size_t n = u32(at);
    if (n > size - at - 12) return {};
    const uint8_t* body = data + at + 8;
    if (std::memcmp(data + at + 4, "IHDR", 4) == 0 && n == 13) {
      w = u32(at + 8);
      h = u32(at + 12);
      channels = body[9] == 6 ? 4 : body[9] == 2 ? 3 : 0;
      if (w == 0 || h == 0 || w > kMaxSide || h > kMaxSide || body[8] != 8 || channels == 0 || body[12] != 0) return {};
    } else if (std::memcmp(data + at + 4, "IDAT", 4) == 0) {
      packed.insert(packed.end(), body, body + n);
    }
    at += n + 12;
  }
  if (channels == 0 || packed.size() < 2) return {};
  const size_t line = w * channels;
  std::vector<uint8_t> raw;
  raw.reserve((line + 1) * h);
  if (!detail::Inflate({packed.data() + 2, packed.data() + packed.size()}, (line + 1) * h, &raw) || raw.size() != (line + 1) * h) return {};

  Picture out{w, h, std::vector<uint8_t>(size_t{w} * h * 4, 255)};
  std::vector<uint8_t> above(line, 0), row(line);
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* src = raw.data() + (line + 1) * y;
    const uint8_t filter = *src++;
    if (filter > 4) return {};
    for (size_t i = 0; i < line; ++i) {
      const int a = i >= channels ? row[i - channels] : 0, b = above[i], c = i >= channels ? above[i - channels] : 0;
      int add = 0;
      if (filter == 1) add = a;
      if (filter == 2) add = b;
      if (filter == 3) add = (a + b) / 2;
      if (filter == 4) {
        const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
        add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      }
      row[i] = static_cast<uint8_t>(src[i] + add);
    }
    for (uint32_t x = 0; x < w; ++x) std::memcpy(&out.rgba[(size_t{y} * w + x) * 4], &row[x * channels], channels);
    above = row;
  }
  return out;
}

}  // namespace harmony::png
