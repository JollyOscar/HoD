// Offline test of the moving Prestige pictures. Build and run:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/prestige_art_core_test.cpp -o /tmp/t && /tmp/t
#include <cstdio>

#include "prestige_art_core.h"

using namespace harmony::prestige_art;

int g_failed = 0;
void Check(bool ok, const char* what) {
  if (ok) return;
  std::printf("FAIL: %s\n", what);
  ++g_failed;
}

Figure Block(int w, int h, int x, int y, uint8_t v = 100) {
  Figure f;
  f.picture = {w, h, std::vector<uint8_t>(static_cast<size_t>(w * h) * 4u, 255u)};
  for (size_t i = 0; i < f.picture.rgba.size(); i += 4) f.picture.rgba[i] = v, f.picture.rgba[i + 1] = v, f.picture.rgba[i + 2] = v;
  f.x = x, f.y = y;
  return f;
}
const uint8_t* At(const Layer& l, int x, int y) { return &l.rgba[static_cast<size_t>(y * l.w + x) * 4u]; }

int main() {
  // A figure stands by its own corner; mirrored it stands the same distance on the other side
  {
    Layer l(20, 10);
    Put(l, Block(3, 2, 1, 0), 10, 5, {});
    Check(At(l, 11, 5)[3] == 255 && At(l, 13, 6)[3] == 255 && At(l, 10, 5)[3] == 0 && At(l, 14, 5)[3] == 0, "stands where it should");
    Layer m(20, 10);
    Look flip;
    flip.flip = true;
    Put(m, Block(3, 2, 1, 0), 10, 5, flip);
    Check(At(m, 6, 5)[3] == 255 && At(m, 8, 5)[3] == 255 && At(m, 9, 5)[3] == 0, "mirrored");
  }
  // Brighter stops at white, an edge goes all round, half see-through mixes
  {
    Layer l(10, 10);
    Look k;
    k.mul = {3.0f, 1.0f, 0.5f};
    k.edge = 0x0A0B0C;
    Put(l, Block(2, 2, 0, 0), 4, 4, k);
    Check(At(l, 4, 4)[0] == 255 && At(l, 4, 4)[1] == 100 && At(l, 4, 4)[2] == 50, "colours");
    Check(At(l, 3, 4)[0] == 0x0A && At(l, 3, 4)[2] == 0x0C && At(l, 3, 4)[3] == 255 && At(l, 3, 3)[3] == 0 && At(l, 6, 5)[3] == 255, "edge");
    Layer on(4, 4, 0x000000);
    Look half;
    half.alpha = 0.5f;
    Put(on, Block(4, 4, 0, 0, 200), 0, 0, half);
    Check(At(on, 1, 1)[3] == 255 && std::abs(At(on, 1, 1)[0] - 100) <= 1, "half");
  }
  // Partly or wholly outside: no harm
  {
    Layer l(8, 8);
    for (const int x : {-100, -2, 7, 100}) Put(l, Block(4, 4, 0, 0), x, x, {});
    Check(At(l, 0, 0)[3] == 255 && At(l, 7, 7)[3] == 255 && At(l, 4, 4)[3] == 0, "clipped");
    Put(l, Figure{}, 3, 3, {});
  }
  // A quarter turn swaps the sides and keeps the middle
  {
    Layer l(20, 20);
    Look turn;
    turn.quarter = 1;
    Put(l, Block(8, 2, 0, 0), 10, 10, turn);
    Check(At(l, 10, 7)[3] == 255 && At(l, 10, 13)[3] == 255 && At(l, 6, 10)[3] == 0, "turned");
  }
  // Dark colour files are made as bright as the others, bright ones stay
  {
    harmony::game_art::Bytes dark(40, 9u), bright(40, 9u);
    dark[33] = 31u, bright[33] = 60u;
    const auto d = Colours(dark), b = Colours(bright);
    Check(d[33] == 63u && d[32] == 18u && d[35] == 9u && d[0] == 9u && b == bright && Colours({}).empty(), "colour files");
  }
  // Death's scene without a single game file: the orb is whole, then in two halves, and nothing breaks
  {
    const Picture orb = Block(64, 64, 0, 0).picture, glow = Block(92, 92, 0, 0).picture;
    const FigureFn none = [](Who, int) -> const Figure& {
      static const Figure f;
      return f;
    };
    for (int i = 0; i < kDeathFrames; ++i) Check(DeathFrame(i, none, orb, glow, 0x1EE1CD).w == kDeathW, "a frame");
    const Layer whole = DeathFrame(0, none, orb, glow, 0x1EE1CD), last = DeathFrame(kDeathFrames - 1, none, orb, glow, 0x1EE1CD);
    Check(At(whole, kOrbX, kOrbY)[3] == 255 && At(whole, kOrbX - 40, kOrbY)[3] == 255, "whole, with its glow");
    Check(At(last, kOrbX, kOrbY)[1] > 200, "light between the halves");
    for (const int card : {6, 7, 8, 10}) {
      const std::vector<Layer> frames = CardFrames(card, Block(216, 84, 0, 0).picture, none);
      Check(frames.size() == 48u && frames[0].w == 213 && frames[0].h == 84 && At(frames[47], 212, 83)[3] == 255, "a card");
    }
    Check(CardFrames(3, orb, none).empty() && CardFrames(6, orb, none).empty(), "no such card, wrong picture");
  }
  // The light behind: brighter in the middle, never see-through, and white at the burst
  {
    Light light(320, 180, 1280.0f);
    const auto& back = light.Death(0, 0x1EE1CD);
    Check(back.size() == 320u * 180u * 4u && back[3] == 255 && back[(58u * 320u + 160u) * 4u] > back[0], "death");
    const auto burst = light.Ceremony(0.40f, 0x1EE1CD);
    Check(burst[(58u * 320u + 160u) * 4u] == 255, "burst");
    const auto calm = light.Ceremony(1.0f, 0x1EE1CD);
    Check(calm[(170u * 320u + 160u) * 4u] < 60, "dark behind the words");
  }
  std::printf(g_failed ? "prestige_art_core: %d failed\n" : "prestige_art_core: ok\n", g_failed);
  return g_failed != 0;
}
