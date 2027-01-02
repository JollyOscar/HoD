// Offline test of the lobby countdown's rules, packet and letters (src/lobby_countdown_core.h).
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../../recomp_build/pkg/src/src/lobby_countdown_core.h"

using namespace harmony::lobby_countdown;

static int failed = 0;
#define CHECK(x) ((x) ? void() : (void)(++failed, std::printf("FAILED line %d: %s\n", __LINE__, #x)))

int main() {
  {  // it counts 10 .. 1 and is over once
    Host h(7);
    CHECK(h.Start(100.0, "Frank") && h.count().id == 8u && h.count().Second(100.0) == 10 && h.count().Second(100.01) == 10);
    CHECK(h.count().Second(101.0) == 9 && h.count().Second(109.5) == 1);
    CHECK(!h.Start(101.0, "Other") && h.count().name == "Frank");
    CHECK(!h.Tick(109.99) && h.Tick(110.0) && !h.Tick(110.1) && h.count().phase == Phase::kStarting);
    CHECK(!h.Cancel(8, 110.2, "x") && !h.StartNow(8) && !h.Start(110.2, "x"));
  }
  {  // cancel, who did it, and at once again; a late press for the last one does nothing
    Host h;
    h.Start(0.0, "A");
    CHECK(h.Cancel(1, 4.5, "B") && h.count().phase == Phase::kCancelled && h.count().name == "B" && h.count().Second(6.0) == 6);
    CHECK(!h.Cancel(1, 4.6, "C") && !h.StartNow(1));
    CHECK(h.Start(4.7, "C") && h.count().id == 2u && !h.Cancel(1, 4.8, "B") && !h.StartNow(1) && h.StartNow(2));
    Host g;
    g.Start(0.0, "A"), g.Cancel(1, 1.0, "B");
    CHECK(!g.Tick(1.0 + kShowCancelled) && g.count().phase == Phase::kNone && g.count().id == 1u);
  }
  {  // packet
    Host h;
    h.Start(50.0, "Zoë");
    Packet p = StateOf(h.count(), 53.0, 99), q;
    const auto* bytes = reinterpret_cast<const uint8_t*>(&p);
    CHECK(Read(bytes, sizeof(p), &q) && !Read(bytes, sizeof(p) - 1, &q));
    const Count c = FromState(q, 1000.0);
    CHECK(c.phase == Phase::kCounting && c.Second(1000.0) == 7 && c.name == "Zoë" && c.id == 1u);
    p.left_ms = 4000000000u;
    CHECK(FromState(p, 0.0).until <= kLength);
    SetName(p, std::string(200, 'x'));
    CHECK(NameOf(p).size() == kNameRoom - 1);
    SetName(p, "a\nb");
    CHECK(NameOf(p) == "ab");
    p.phase = 9;
    CHECK(!Read(bytes, sizeof(p), &q));
    p.phase = 1, p.magic = 0;
    CHECK(!Read(bytes, sizeof(p), &q));
  }
  for (uint32_t page : {17u, 30u, 32u, 33u, 59u}) CHECK(IsPreparing(page));
  for (uint32_t page : {1u, 8u, 12u, 13u, 14u, 15u, 34u, 40u, 62u}) CHECK(!IsPreparing(page));
  CHECK(Codes("aé日\xff") == (std::vector<uint32_t>{'a', 0xE9, 0x65E5, '?'}) && Codes("\xE6\x97").size() == 2);
  CHECK(Pulse(0.0) == 1.0f && Pulse(0.6) < 0.5f && Pulse(1.0) > 0.9f);
  {  // letters
    std::string path = __FILE__;
    path = path.substr(0, path.find_last_of("/\\")) + "/../../mod_assets/countdown/letters.bin";
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::vector<uint8_t> data(raw.begin(), raw.end());
    Letters l;
    CHECK(l.Load(data.data(), data.size()));
    CHECK(!Letters().Load(data.data(), data.size() - 1) && !Letters().Load(data.data(), 3));
    CHECK(l.Has(Codes("Zoë 99")) && !l.Has(Codes("日本")));
    const auto right = [](const Mask& m) {
      int r = -1;
      for (int i = 0; i < kW * kH; ++i) {
        if (m[static_cast<size_t>(i)]) r = std::max(r, i % kW);
      }
      return r;
    };
    CHECK(right(NameMask(l, Codes("Frank"))) > kTextX + 50);
    for (const char* name : {"WWWWWWWWWWWWWWW", "Alexander the 3", "mmmmmmmmmmmmmmm", "iiiiiiiiiiiiiii"}) CHECK(right(NameMask(l, Codes(name))) <= kTextX + kSmallNameWide + 1);
    std::vector<uint8_t> rgba(static_cast<size_t>(kW * kH * 4), 0u);
    PaintLetters(rgba, NameMask(l, Codes("Frank")), false);
    int white = 0;
    for (size_t i = 0; i < rgba.size(); i += 4) white += rgba[i] == 255 && rgba[i + 1] == 255 && rgba[i + 2] == 255;
    CHECK(white > 20);
    PaintLetters(rgba, Mask(static_cast<size_t>(kW * kH), 0u), false);  // no letters: nothing happens
    const auto half = Resized(rgba, kW, kH, kW / 2, kH / 2);
    CHECK(half.size() == static_cast<size_t>(kW * kH));
    CHECK(Resized(rgba, kW, kH, kW, kH) == rgba);
  }
  if (failed == 0) std::printf("lobby_countdown_core_test: all passed\n");
  return failed != 0;
}
