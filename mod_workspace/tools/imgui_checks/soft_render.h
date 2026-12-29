// Draws what Dear ImGui made into a picture, without a window or a graphics card: for the checks in this folder.
#pragma once

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "game_art_core.h"

// A picture of the game's; its address is what Dear ImGui knows it by.
struct Sheet {
  harmony::game_art::Picture picture;
  bool sharp;
  void At(float u, float v, float out[4]) const {
    const auto texel = [&](int x, int y, int k) {
      x = std::clamp(x, 0, picture.w - 1), y = std::clamp(y, 0, picture.h - 1);
      return static_cast<float>(picture.rgba[static_cast<size_t>(y * picture.w + x) * 4u + static_cast<size_t>(k)]) / 255.0f;
    };
    const float x = u * static_cast<float>(picture.w), y = v * static_cast<float>(picture.h);
    if (sharp) {
      for (int k = 0; k < 4; ++k) out[k] = texel(static_cast<int>(x), static_cast<int>(y), k);
      return;
    }
    const float fx = std::floor(x - 0.5f), fy = std::floor(y - 0.5f), dx = x - 0.5f - fx, dy = y - 0.5f - fy;
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
    for (int k = 0; k < 4; ++k) {
      out[k] = (texel(ix, iy, k) * (1 - dx) + texel(ix + 1, iy, k) * dx) * (1 - dy) + (texel(ix, iy + 1, k) * (1 - dx) + texel(ix + 1, iy + 1, k) * dx) * dy;
    }
  }
};

struct Picture {
  int w, h;
  std::vector<float> rgb;
  // What a graphics card does with Dear ImGui's triangles, slowly.
  void Draw(const ImDrawData* data, ImTextureData* tex) {
    for (const ImDrawList* list : data->CmdLists) {
      for (const ImDrawCmd& cmd : list->CmdBuffer) {
        for (unsigned i = 0; i < cmd.ElemCount; i += 3) {
          const ImDrawVert* v[3];
          for (int k = 0; k < 3; ++k) v[k] = &list->VtxBuffer[static_cast<int>(cmd.VtxOffset + list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i) + k])];
          Triangle(v, cmd.ClipRect, tex, cmd.TexRef._TexData ? nullptr : reinterpret_cast<const Sheet*>(cmd.TexRef._TexID));
        }
      }
    }
  }
  void Triangle(const ImDrawVert* const v[3], const ImVec4& clip, ImTextureData* tex, const Sheet* sheet) {
    const auto side = [](const ImVec2& a, const ImVec2& b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
    const float area = side(v[0]->pos, v[1]->pos, v[2]->pos.x, v[2]->pos.y);
    if (area == 0.0f) return;
    const auto low = [&](float ImVec2::*m, float c) { return std::max(c, std::min({v[0]->pos.*m, v[1]->pos.*m, v[2]->pos.*m})); };
    const auto high = [&](float ImVec2::*m, float c) { return std::min(c, std::max({v[0]->pos.*m, v[1]->pos.*m, v[2]->pos.*m})); };
    const int x0 = std::max(0, static_cast<int>(low(&ImVec2::x, clip.x))), x1 = std::min(w - 1, static_cast<int>(high(&ImVec2::x, clip.z)));
    const int y0 = std::max(0, static_cast<int>(low(&ImVec2::y, clip.y))), y1 = std::min(h - 1, static_cast<int>(high(&ImVec2::y, clip.w)));
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        const float px = static_cast<float>(x) + 0.5007f, py = static_cast<float>(y) + 0.5003f;  // never on an edge two triangles share
        if (px < clip.x || px >= clip.z || py < clip.y || py >= clip.w) continue;
        const float k[3] = {side(v[1]->pos, v[2]->pos, px, py) / area, side(v[2]->pos, v[0]->pos, px, py) / area, side(v[0]->pos, v[1]->pos, px, py) / area};
        if (k[0] < 0.0f || k[1] < 0.0f || k[2] < 0.0f) continue;
        float c[4] = {}, uv[2] = {};
        for (int i = 0; i < 3; ++i) {
          for (int j = 0; j < 4; ++j) c[j] += k[i] * static_cast<float>((v[i]->col >> (8 * j)) & 255u) / 255.0f;
          uv[0] += k[i] * v[i]->uv.x;
          uv[1] += k[i] * v[i]->uv.y;
        }
        float t[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        if (sheet) {
          sheet->At(uv[0], uv[1], t);
        } else {
          const int tx = std::clamp(static_cast<int>(uv[0] * static_cast<float>(tex->Width)), 0, tex->Width - 1);
          const int ty = std::clamp(static_cast<int>(uv[1] * static_cast<float>(tex->Height)), 0, tex->Height - 1);
          t[3] = static_cast<float>(static_cast<const unsigned char*>(tex->GetPixelsAt(tx, ty))[tex->BytesPerPixel - 1]) / 255.0f;
        }
        const float a = c[3] * t[3];
        float* out = &rgb[static_cast<size_t>((y * w + x) * 3)];
        for (int j = 0; j < 3; ++j) out[j] = out[j] * (1.0f - a) + c[j] * t[j] * a;
      }
    }
  }
  void Save(const std::filesystem::path& path) const {
    std::ofstream out(path, std::ios::binary);
    out << "P6 " << w << " " << h << " 255\n";
    for (const float v : rgb) out.put(static_cast<char>(std::clamp(v, 0.0f, 1.0f) * 255.0f));
  }
};
