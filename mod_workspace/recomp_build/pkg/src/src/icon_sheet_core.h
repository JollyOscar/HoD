// The mod's own icons on the game's weapon icon sheet (data/gimmick/icon/icon00_weapon.dds), without the
// game (offline test: mod_workspace/tools/tests/icon_sheet_core_test.cpp).
//
// The sheet is 256x256 pixels, A1R5G5B5, big-endian: 16x16 cells of 16x16 pixels, 0..139 in use. The mod
// draws into empty cells while the game reads the file (asset_patch.cpp), so nothing of the sheet is
// written to disk or shipped. A cell that holds an icon already is left alone.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace harmony::icon_sheet {

constexpr uint32_t kHeader = 128, kSize = 16, kColumns = 16, kWidth = kColumns * kSize;
constexpr uint32_t kPixels = kSize * kSize;
constexpr uint32_t kFileSize = kHeader + 2u * kWidth * kWidth;
constexpr uint16_t kOpaque = 0x8000u;

using Art = std::array<uint16_t, kPixels>;  // row by row, 0 = transparent

constexpr uint16_t Pixel(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(kOpaque | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3));
}

constexpr uint32_t PixelOffset(uint32_t cell, uint32_t i) {
  const uint32_t x = cell % kColumns * kSize + i % kSize, y = cell / kColumns * kSize + i / kSize;
  return kHeader + 2u * (y * kWidth + x);
}

struct Icon {
  uint32_t cell = 0;
  Art art{};
  bool clear_rest = true;  // transparent pixels: 0, or what the sheet has there (transparent too)
};

// Draws the icons as the sheet is read, in one piece or several (in file order from offset 0).
class Patcher {
 public:
  explicit Patcher(std::vector<Icon> icons) : icons_(std::move(icons)), state_(icons_.size()) {}

  void OnRead(uint64_t offset, uint8_t* buf, uint32_t size) {
    if (offset == 0u) {
      state_.assign(icons_.size(), State{});
      known_ = size >= 4u && std::memcmp(buf, "DDS ", 4) == 0;
    }
    if (!known_) return;
    for (size_t n = 0; n < icons_.size(); ++n) {
      State& s = state_[n];
      // The bytes of this cell in this piece: (file offset, new value)
      const auto each = [&](auto&& f) {
        for (uint32_t i = 0; i < kPixels; ++i) {
          const uint32_t at = PixelOffset(icons_[n].cell, i);
          const uint16_t px = icons_[n].art[i];
          const bool draw = px != 0u || icons_[n].clear_rest;
          if (at >= offset && at < offset + size) f(buf[at - offset], static_cast<uint8_t>(px >> 8), true, draw);
          if (at + 1u >= offset && at + 1u < offset + size) f(buf[at + 1u - offset], static_cast<uint8_t>(px), false, draw);
        }
      };
      // Empty, or drawn by an older build of the mod already
      each([&](uint8_t old, uint8_t now, bool high, bool) {
        if (high && (old & 0x80u) != 0u && old != now) s.taken = true;
      });
      if (s.taken) continue;
      each([&](uint8_t& old, uint8_t now, bool, bool draw) {
        if (draw) old = now;
        ++s.bytes;
      });
    }
  }

  // The whole icon is on the sheet the game read last.
  bool Drawn(uint32_t cell) const {
    for (size_t n = 0; n < icons_.size(); ++n) {
      if (icons_[n].cell == cell) return !state_[n].taken && state_[n].bytes == 2u * kPixels;
    }
    return false;
  }

  const std::vector<Icon>& icons() const { return icons_; }

 private:
  struct State {
    uint32_t bytes = 0;
    bool taken = false;
  };
  std::vector<Icon> icons_;
  std::vector<State> state_;
  bool known_ = false;
};

}  // namespace harmony::icon_sheet
