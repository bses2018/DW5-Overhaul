// Draws the menu into pictures, without a window or a graphics card.   menu_view.exe <folder>
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

#include "../src/dw5_menu_view.h"

struct Picture {
  int w, h;
  std::vector<float> c;
};

void Fill(Picture& p, const ImDrawData* data, const unsigned char* tex, int tw, int th) {
  for (const ImDrawList* l : data->CmdLists)
    for (const ImDrawCmd& cmd : l->CmdBuffer)
      for (unsigned e = 0; e + 2 < cmd.ElemCount; e += 3) {
        const ImDrawVert* v[3];
        for (int k = 0; k < 3; ++k) v[k] = &l->VtxBuffer[cmd.VtxOffset + l->IdxBuffer[cmd.IdxOffset + e + k]];
        const auto edge = [](ImVec2 a, ImVec2 b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
        const float area = edge(v[0]->pos, v[1]->pos, v[2]->pos.x, v[2]->pos.y);
        if (std::fabs(area) < 1e-6f) continue;
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (auto* q : v) x0 = std::min(x0, q->pos.x), x1 = std::max(x1, q->pos.x), y0 = std::min(y0, q->pos.y), y1 = std::max(y1, q->pos.y);
        for (int y = std::max(0, (int)y0); y <= std::min(p.h - 1, (int)y1); ++y)
          for (int x = std::max(0, (int)x0); x <= std::min(p.w - 1, (int)x1); ++x) {
            const float px = x + .5f, py = y + .5f;
            float b[3] = {edge(v[1]->pos, v[2]->pos, px, py) / area, edge(v[2]->pos, v[0]->pos, px, py) / area, 0};
            b[2] = 1 - b[0] - b[1];
            if (b[0] < 0 || b[1] < 0 || b[2] < 0) continue;
            float u = 0, w = 0, c[4] = {};
            for (int k = 0; k < 3; ++k) {
              u += b[k] * v[k]->uv.x, w += b[k] * v[k]->uv.y;
              for (int n = 0; n < 4; ++n) c[n] += b[k] * (v[k]->col >> (8 * n) & 255);
            }
            u = std::clamp(u * tw - .5f, 0.f, tw - 1.001f), w = std::clamp(w * th - .5f, 0.f, th - 1.001f);
            const int ui = (int)u, wi = (int)w;
            const auto at = [&](int i, int j) { return tex[4 * ((wi + j) * tw + ui + i) + 3] / 255.f; };
            const float fu = u - ui, fw = w - wi, a = c[3] / 255 * ((at(0, 0) * (1 - fu) + at(1, 0) * fu) * (1 - fw) + (at(0, 1) * (1 - fu) + at(1, 1) * fu) * fw);
            for (int n = 0; n < 3; ++n) {
              float& d = p.c[3 * (y * p.w + x) + n];
              d = d * (1 - a) + c[n] * a;
            }
          }
      }
}

int main(int, char** argv) {
  using namespace dw5menu;
  // A settings page like the real one (dw5_settings.cpp needs the port itself), with its longest help and longest list.
  const char* help = "Internal resolution of the 3D picture. Above the resolution of your display it is supersampling (SSAA), the cleanest anti-aliasing there is; best is twice its height. 4K takes about 2 GB of video memory; 8K is for cards with 12 GB or more.";
  std::vector<Row> rows;
  for (const char* n : {"Horizontal sensitivity", "Vertical sensitivity", "Invert horizontal axis", "Invert vertical axis"}) rows.push_back({0, 0, "CAMERA", n, help, {"Game default", "Off", "2x", "4x", "8x", "16x"}, 2});
  for (const char* n : {"Camera distance", "Camera height", "Field of view", "Auto-follow delay"}) rows.push_back({0, 0, "CAMERA", n, help, {"a", "b", "4x MSAA + FXAA Extreme", "100% (original)", "d", "e", "f"}, 2});
  for (const char* n : {"Button icons", "Company logos", "Sound"}) rows.push_back({0, 0, "BUTTONS, START AND SOUND", n, help, {"1x (original)", "2x", "3x"}, 0});
  rows[0].restart = rows[0].waits = rows[7].restart = true;
  rows.push_back({-1, 0, "RESTART", "Restart Empires now", "Closes Empires and starts it again at once, with everything that is marked * in use. Save your campaign first: what you have done since the last save is lost.", {}});
  struct Shot { const char* name; int w, h; Page page; bool dw5; int at; Buttons b; bool banner; int list = -1; bool restart = false; };
  for (const Shot& s : {Shot{"menu_1080", 1920, 1080, Page::kMain, true, 1, Buttons::kPlayStation, false}, Shot{"ask_720", 1280, 720, Page::kAsk, true, 0, Buttons::kXbox, false},
                        Shot{"set_2160", 3840, 2160, Page::kSettings, true, 0, Buttons::kPlayStation, false, 5}, Shot{"menu_ultra", 2560, 1080, Page::kMain, false, 0, Buttons::kKeyboard, false},
                        Shot{"set_720", 1280, 720, Page::kSettings, true, 7, Buttons::kXbox, false, 4}, Shot{"set_1610", 1920, 1200, Page::kSettings, true, 8, Buttons::kPlayStation, false},
                        Shot{"set_219", 3440, 1440, Page::kSettings, true, 6, Buttons::kPlayStation, false, 1}, Shot{"set_329", 5120, 1440, Page::kSettings, true, 7, Buttons::kPlayStation, false, 0},
                        Shot{"set_restart", 1920, 1080, Page::kSettings, true, 11, Buttons::kPlayStation, false}, Shot{"ask_restart", 1920, 1080, Page::kAsk, true, 1, Buttons::kPlayStation, false, -1, true},
                        Shot{"set_43", 1024, 768, Page::kSettings, true, 0, Buttons::kKeyboard, false},
                        Shot{"banner_1080", 1920, 1080, Page::kMain, true, 0, Buttons::kPlayStation, true}, Shot{"banner_720", 1280, 720, Page::kMain, true, 0, Buttons::kKeyboard, true}}) {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2((float)s.w, (float)s.h), io.DeltaTime = 1 / 60.f;
    AddFonts(io.Fonts, 2160, 1);  // as on a computer with a 4K display
    unsigned char* tex;
    int tw, th;
    io.Fonts->GetTexDataAsRGBA32(&tex, &tw, &th);
    ImGui::NewFrame();
    View v;
    v.page = s.page, v.rows = rows, v.list = s.list, v.from_dw5 = s.dw5, v.restart = s.restart, v.at = s.at, v.buttons = s.b;
    if (s.banner) DrawBanner(ImGui::GetForegroundDrawList(), io.DisplaySize, s.b, 3);
    else Draw(ImGui::GetForegroundDrawList(), io.DisplaySize, v);
    ImGui::Render();
    Picture p{s.w, s.h, std::vector<float>(3ull * s.w * s.h)};
    for (int y = 0; y < s.h; ++y)
      for (int x = 0; x < s.w; ++x)
        for (int n = 0; n < 3; ++n) p.c[3 * (y * s.w + x) + n] = 70.f + 60 * y / s.h + 12 * n;
    Fill(p, ImGui::GetDrawData(), tex, tw, th);
    FILE* f = std::fopen((std::string(argv[1]) + "/" + s.name + ".ppm").c_str(), "wb");
    std::fprintf(f, "P6 %d %d 255\n", s.w, s.h);
    for (float c : p.c) std::fputc((int)std::clamp(c + .5f, 0.f, 255.f), f);
    std::fclose(f);
    ImGui::DestroyContext();
  }
}
