// See game_voice.h. The SDK's libavcodec comes without headers, so the few names used are declared
// here; its "xmaframes" decoder takes one XMA frame per packet (as rex/audio/xma/context.h does).

#include "game_voice.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>

extern "C" {
struct AVCodec;
struct AVCodecContext;
struct AVPacket {  // only the leading fields are touched; av_packet_alloc() makes it
  void* buf;
  int64_t pts, dts;
  uint8_t* data;
  int size;
};
struct AVFrame {  // as above
  uint8_t* data[8];
  int linesize[8];
  uint8_t** extended_data;
  int width, height;
  int nb_samples;
};
void avcodec_register_all(void);
AVCodec* avcodec_find_decoder_by_name(const char* name);
AVCodecContext* avcodec_alloc_context3(const AVCodec* codec);
void avcodec_free_context(AVCodecContext** ctx);
int avcodec_open2(AVCodecContext* ctx, const AVCodec* codec, void** options);
int avcodec_send_packet(AVCodecContext* ctx, const AVPacket* packet);
int avcodec_receive_frame(AVCodecContext* ctx, AVFrame* frame);
AVPacket* av_packet_alloc(void);
void av_packet_free(AVPacket** packet);
AVFrame* av_frame_alloc(void);
void av_frame_free(AVFrame** frame);
int av_opt_set_int(void* obj, const char* name, int64_t value, int flags);
}

namespace harmony::game_voice {
namespace {

constexpr size_t kPacket = 2048, kPacketHead = 4, kPacketData = kPacket - kPacketHead;
constexpr uint32_t kEntrySize = 24, kTagXma = 1, kFrameSamples = 512, kFrameHead = 15;

uint32_t U32(const uint8_t* p) { return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3]; }

struct Decoder {
  AVCodecContext* ctx = nullptr;
  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  explicit Decoder(uint32_t rate) {
    static std::once_flag once;
    std::call_once(once, avcodec_register_all);
    const AVCodec* codec = avcodec_find_decoder_by_name("xmaframes");
    if (!codec || !packet || !frame || !(ctx = avcodec_alloc_context3(codec))) return;
    if (av_opt_set_int(ctx, "ar", rate, 0) < 0 || av_opt_set_int(ctx, "ac", 1, 0) < 0 ||
        avcodec_open2(ctx, codec, nullptr) < 0) {
      avcodec_free_context(&ctx);
    }
  }
  ~Decoder() {
    if (ctx) avcodec_free_context(&ctx);
    av_packet_free(&packet);
    av_frame_free(&frame);
  }
  Decoder(const Decoder&) = delete;
  Decoder& operator=(const Decoder&) = delete;
};

// The decoder's tables come in four rates; the encoder took the next one up (32001 Hz is a 44.1 kHz clip).
uint32_t DecoderRate(uint32_t rate) {
  return rate <= 24000 ? 24000 : rate <= 32000 ? 32000 : rate <= 44100 ? 44100 : 48000;
}

}  // namespace

bool Bank::Open(const std::filesystem::path& file) {
  count_ = 0;
  std::ifstream in(file, std::ios::binary);
  data_.assign(std::istreambuf_iterator<char>(in), {});
  if (data_.size() < 52 || std::memcmp(data_.data(), "DNBW", 4) != 0) return false;
  const uint32_t info = U32(&data_[12]), entries = U32(&data_[20]);
  if (info + 8ull > data_.size()) return false;
  const uint32_t n = U32(&data_[info + 4]);
  if (entries + uint64_t{n} * kEntrySize > data_.size()) return false;
  count_ = n;
  return true;
}

bool Bank::Decode(size_t index, Wave* out) const {
  if (index >= count_) return false;
  const uint8_t* e = &data_[U32(&data_[20]) + index * kEntrySize];
  const uint32_t length = U32(e) >> 4, format = U32(e + 4), size = U32(e + 12);
  const uint64_t start = uint64_t{U32(&data_[44])} + U32(e + 8);
  const uint32_t channels = format >> 2 & 7;
  if ((format & 3) != kTagXma || channels != 1 || start + size > data_.size()) return false;
  out->rate = format >> 5 & 0x3FFFF;
  out->pcm.clear();
  if (out->rate < 8000 || out->rate > 48000) return false;

  // One bit stream without the packet heads; a frame may run on into the next packet.
  const size_t packets = size / kPacket;
  std::vector<uint8_t> bits(packets * kPacketData + 8, 0);
  for (size_t p = 0; p < packets; ++p) {
    std::memcpy(&bits[p * kPacketData], &data_[start + p * kPacket + kPacketHead], kPacketData);
  }
  const size_t end = packets * kPacketData * 8;
  Decoder dec(DecoderRate(out->rate));
  if (!dec.ctx) return false;
  std::vector<uint8_t> one;
  for (size_t p = 0; p < packets; ++p) {
    const uint8_t* head = &data_[start + p * kPacket];
    size_t at = p * kPacketData * 8 + ((head[0] & 3u) << 13 | head[1] << 5 | head[2] >> 3);
    for (int f = head[0] >> 2; f > 0; --f) {
      if (at + kFrameHead > end) break;
      const uint8_t* b = &bits[at / 8];
      const uint32_t shift = at % 8;
      const uint32_t len = (uint32_t{b[0]} << 16 | uint32_t{b[1]} << 8 | b[2]) >> (24 - kFrameHead - shift) & 0x7FFF;
      if (len <= kFrameHead || len == 0x7FFF || at + len > end) break;
      const size_t bytes = (shift + len + 7) / 8;
      one.assign(1 + bytes + 64, 0);  // the decoder may read a little past the end
      one[0] = static_cast<uint8_t>(shift << 5 | (bytes * 8 - shift - len) << 2);
      std::memcpy(&one[1], b, std::min(bytes, bits.size() - at / 8));
      dec.packet->data = one.data();
      dec.packet->size = static_cast<int>(1 + bytes);
      if (avcodec_send_packet(dec.ctx, dec.packet) >= 0) {
        while (avcodec_receive_frame(dec.ctx, dec.frame) >= 0) {
          const auto* x = reinterpret_cast<const float*>(dec.frame->data[0]);
          if (!x || dec.frame->nb_samples <= 0 || dec.frame->nb_samples > static_cast<int>(4 * kFrameSamples)) break;
          out->pcm.insert(out->pcm.end(), x, x + dec.frame->nb_samples);
        }
      }
      at += len;
    }
  }
  dec.packet->data = nullptr;  // ours, not the packet's
  dec.packet->size = 0;
  if (length && out->pcm.size() > length) out->pcm.resize(length);
  return !out->pcm.empty();
}

}  // namespace harmony::game_voice
