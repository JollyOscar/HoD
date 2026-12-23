// Reads single clips out of the game's own voice banks (data/sound/VX*.xwb, XACT wave banks with
// XMA2 audio), from the player's own files. Nothing decoded here is written to disk.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace harmony::game_voice {

struct Wave {
  std::vector<float> pcm;  // mono
  uint32_t rate = 0;
};

class Bank {
 public:
  bool Open(const std::filesystem::path& file);
  size_t Count() const { return count_; }
  bool Decode(size_t index, Wave* out) const;  // false: not there or not readable

 private:
  std::vector<uint8_t> data_;
  size_t count_ = 0;
};

}  // namespace harmony::game_voice
