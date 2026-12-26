// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#include "dw5_menu_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>

#include <imgui_internal.h>

namespace dw5menu {
namespace {

// The colours of the menu in Dynasty Warriors 5 (taken from the look of the game's own screens).
constexpr unsigned kCloudHi = 0xC2C0AE, kCloudLow = 0x625E4C, kGround = 0x5D4F43, kGroundLow = 0x2F2721, kPlate = 0xF2D08A,
                   kPlateHi = 0xFBE6B6, kPlateEdge = 0x2A2622, kInk = 0x20160D, kCream = 0xFFF6DC, kText = 0xE4DFD4, kFrame = 0x7D4823,
                   kFrameHi = 0xB9885F;

ImFont *g_text = nullptr, *g_entry = nullptr, *g_title = nullptr;

ImU32 Col(unsigned rgb, float a = 1) {
  return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, static_cast<int>(std::clamp(a, 0.f, 1.f) * 255));
}

ImVec2 Size(ImFont* f, float px, const char* s) { return f->CalcTextSizeA(px, 1e9f, 0, s); }

void Text(ImDrawList* dl, ImFont* f, float px, ImVec2 p, ImU32 col, const char* s, ImU32 ring = 0, float r = 0) {
  if (ring)
    for (int i = 0; i < 8; ++i) dl->AddText(f, px, ImVec2(p.x + std::cos(i * .785398f) * r, p.y + std::sin(i * .785398f) * r), ring, s);
  dl->AddText(f, px, p, col, s);
}

struct Box {
  ImVec2 a, b;
  float s;
};

constexpr float kRowStep = 44, kGroupStep = 46, kListStep = 42;

float RowsHeight(const View& v) {
  float h = 0;
  for (size_t i = 0; i < v.rows.size(); ++i) h += kRowStep + (!i || v.rows[i].group != v.rows[i - 1].group ? kGroupStep : 0);
  return h;
}

Box Panel(ImVec2 d, const View& v) {
  // By the height, as the game's menus; on narrow windows it has to fit the width.
  const bool settings = v.page == Page::kSettings;
  const float w = settings ? 1040.f : 780.f, h = settings ? 92 + 14 + RowsHeight(v) + 18 + 104 + 48 : 266.f + 68 * Entries(v);
  const float s = std::min({d.y / 1080, d.x / 900, d.x / (w + 60), d.y / (h + 40)});
  const ImVec2 size(w * s, h * s), a(std::floor((d.x - size.x) / 2), std::floor((d.y - size.y) / 2));
  return {a, ImVec2(a.x + size.x, a.y + size.y), s};
}

Box EntryBox(ImVec2 d, const View& v, int i) {
  const Box p = Panel(d, v);
  if (v.page == Page::kSettings) {
    float y = 92 + 14;
    for (int n = 0; n <= i; ++n) y += (n ? kRowStep : 0) + (!n || v.rows[n].group != v.rows[n - 1].group ? kGroupStep : 0);
    return {ImVec2(std::floor(p.a.x + 40 * p.s), std::floor(p.a.y + y * p.s)), ImVec2(std::floor(p.b.x - 40 * p.s), std::floor(p.a.y + (y + kRowStep - 4) * p.s)), p.s};
  }
  const float s = p.s, y = std::floor(p.a.y + (188 + i * 68) * s);
  return {ImVec2(std::floor(p.a.x + 70 * s), y), ImVec2(std::floor(p.b.x - 70 * s), std::floor(y + 54 * s)), s};
}

// Where the value of a row stands, and the list that opens from it.
Box ValueBox(ImVec2 d, const View& v, int i) {
  Box b = EntryBox(d, v, i);
  b.a.x = std::floor(b.b.x - 400 * b.s);
  return b;
}

Box ListBox(ImVec2 d, const View& v) {
  Box b = ValueBox(d, v, v.at);
  const Box p = Panel(d, v);
  const float h = std::floor((kListStep * v.rows[v.at].choices.size() + 12) * b.s), limit = p.b.y - 56 * b.s;
  float y = b.b.y + 2 * b.s;
  if (y + h > limit) y = b.a.y - 2 * b.s - h;  // upwards where there is no room below
  b.a.y = std::floor(y), b.b.y = b.a.y + h;
  return b;
}

Box ChoiceBox(const Box& list, int i) {
  const float s = list.s, y = std::floor(list.a.y + (6 + kListStep * i) * s);
  return {ImVec2(list.a.x + 6 * s, y), ImVec2(list.b.x - 6 * s, std::floor(y + kListStep * s)), s};
}

bool In(const Box& b, ImVec2 m) { return m.x >= b.a.x && m.x < b.b.x && m.y >= b.a.y && m.y < b.b.y; }

void Slanted(ImDrawList* dl, ImVec2 a, ImVec2 b, float slant, ImU32 left, ImU32 right) {
  const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
  dl->PrimReserve(6, 4);
  const auto i = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
  for (const int n : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx(static_cast<ImDrawIdx>(i + n));
  dl->PrimWriteVtx(ImVec2(a.x + slant, a.y), uv, left);
  dl->PrimWriteVtx(ImVec2(b.x + slant, a.y), uv, right);
  dl->PrimWriteVtx(b, uv, right);
  dl->PrimWriteVtx(ImVec2(a.x, b.y), uv, left);
}

void Plate(ImDrawList* dl, ImVec2 a, ImVec2 b, float s, bool here, float alpha) {
  const float slant = (b.y - a.y) * .3f, edge = std::max(2.f, std::round(3 * s)), y = b.y - edge, at_edge = slant * edge / (b.y - a.y);
  Slanted(dl, ImVec2(a.x, y), ImVec2(b.x - slant, b.y), at_edge, Col(kPlateEdge, alpha), Col(kPlateEdge, .75f * alpha));
  Slanted(dl, ImVec2(a.x + at_edge, a.y), ImVec2(b.x - slant + at_edge, y), slant - at_edge, here ? Col(kPlate, alpha) : Col(0x8C7D68, .9f * alpha),
          here ? Col(kPlateHi, alpha) : Col(0x6B5E50, .84f * alpha));
  dl->AddRectFilled(ImVec2(a.x + slant, a.y), ImVec2(b.x, a.y + std::max(1.f, std::round(s))), Col(0xFFF6DA, (here ? .9f : .35f) * alpha));
}

float Cap(ImDrawList* dl, ImVec2 p, float h, const char* label, float alpha) {  // a key or a stick; returns the width
  const float px = h * .68f, w = std::max(h, Size(g_text, px, label).x + h * .55f);
  if (!dl) return w;
  const ImVec2 b(p.x + w, p.y + h), t = Size(g_text, px, label);
  dl->AddRectFilled(p, b, Col(0x1E2430, .96f * alpha), h * .28f);
  dl->AddRect(p, b, Col(0x9AA4B4, alpha), h * .28f, 0, std::max(1.f, h * .05f));
  dl->AddText(g_text, px, ImVec2(p.x + (w - t.x) / 2, p.y + (h - t.y) / 2), Col(0xF2F2F2, alpha), label);
  return w;
}

float Face(ImDrawList* dl, ImVec2 p, float h, bool confirm, Buttons kind, float alpha) {
  if (kind == Buttons::kKeyboard) return Cap(dl, p, h, confirm ? "Enter" : "Esc", alpha);
  if (!dl) return h;
  const bool sony = kind == Buttons::kPlayStation;
  const ImVec2 c(p.x + h / 2, p.y + h / 2);
  const float r = h * .48f, line = std::max(1.5f, h * .075f), k = r * .45f;
  const ImU32 col = Col(sony ? confirm ? 0x7FB2EC : 0xF06A6A : confirm ? 0x6CCB2C : 0xE5483C, alpha);
  dl->AddCircleFilled(c, r, Col(0x1E2430, .96f * alpha));
  dl->AddCircle(c, r, col, 0, line);
  if (!sony) {
    const char* n = confirm ? "A" : "B";
    const ImVec2 t = Size(g_text, h * .72f, n);
    dl->AddText(g_text, h * .72f, ImVec2(c.x - t.x / 2, c.y - t.y / 2), col, n);
  } else if (confirm) {
    dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), col, line * 1.3f);
    dl->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), col, line * 1.3f);
  } else {
    dl->AddCircle(c, r * .5f, col, 0, line * 1.3f);
  }
  return h;
}

void Sky(ImDrawList* dl, ImVec2 a, ImVec2 b, float s, float alpha) {
  dl->AddRectFilledMultiColor(a, b, Col(kCloudLow, alpha), Col(0x8F8C78, alpha), Col(kCloudHi, alpha), Col(0x9A9682, alpha));
  // Bands of mist, which end softly to both sides.
  for (int i = 0; i < 5; ++i) {
    const float y = a.y + (b.y - a.y) * (.14f + .17f * i), h = (b.y - a.y) * (.10f + .03f * (i % 3)), w = b.x - a.x;
    const float l = a.x + w * (.05f + .13f * (i * 2 % 5)), r = std::min(b.x, l + w * (.5f + .08f * (i % 3))), m = (l + r) / 2;
    const ImU32 none = Col(0xE6E4D6, 0), lit = Col(0xE6E4D6, .17f * alpha);
    dl->AddRectFilledMultiColor(ImVec2(l, y), ImVec2(m, y + h), none, none, lit, none);
    dl->AddRectFilledMultiColor(ImVec2(m, y), ImVec2(r, y + h), none, none, none, lit);
  }
  dl->AddRectFilled(ImVec2(a.x, b.y - std::max(1.f, std::round(1.5f * s))), b, Col(0xF4F1E8, .92f * alpha));
}

// Large dark-brown capitals, lighter towards the bottom, in a pale haze: as in the menu of Dynasty Warriors 5.
void Title(ImDrawList* dl, ImVec2 p, float px, const char* text, float s, float alpha) {
  for (const float r : {4.5f, 2.4f})
    for (int i = 0; i < 8; ++i)
      dl->AddText(g_title, px, ImVec2(p.x + std::cos(i * .785398f) * r * s, p.y + std::sin(i * .785398f) * r * s), Col(0xEFEBDC, (r > 3 ? .16f : .36f) * alpha), text);
  const int from = dl->VtxBuffer.Size;
  for (int i = 0; i < 2; ++i) dl->AddText(g_title, px, ImVec2(p.x + i * std::max(.6f, .8f * s), p.y), Col(0xFFFFFF, alpha), text);
  ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, from, dl->VtxBuffer.Size, ImVec2(p.x, p.y + px * .25f), ImVec2(p.x, p.y + px * .85f), Col(0x120D09), Col(0x7A4A17));
}

constexpr const char* kName = "DYNASTY WARRIORS 5 EMPIRES";

// A stick to be clicked, seen from above; returns the width.
float Stick(ImDrawList* dl, ImVec2 p, float h, const char* label, float alpha) {
  const float r = h * .68f, line = std::max(1.f, h * .05f);
  if (!dl) return 2 * r;
  const ImVec2 c(p.x + r, p.y + h / 2), t = Size(g_text, h * .62f, label);
  dl->AddCircleFilled(c, r, Col(0x0C0E13, .92f * alpha));
  dl->AddCircle(c, r - line / 2, Col(0x9AA4B4, alpha), 0, line);
  dl->AddCircleFilled(c, r * .8f, Col(0x2C3442, alpha));
  dl->AddCircle(c, r * .8f, Col(0x9AA4B4, .43f * alpha), 0, std::max(1.f, line * .7f));
  dl->AddText(g_text, h * .62f, ImVec2(c.x - t.x / 2, c.y - t.y / 2), Col(0xFFFFFF, alpha), label);
  return 2 * r;
}

}  // namespace

int Entries(const View& v) { return v.page == Page::kMain ? 5 : v.page == Page::kAsk ? 2 : static_cast<int>(v.rows.size()); }

const char* EntryText(const View& v, int i) {
  if (v.page == Page::kSettings) return v.rows[i].name;
  if (v.page == Page::kAsk) return i == 0 ? v.restart ? "Not now" : "Stay in Empires" : v.restart ? "Restart Empires" : v.from_dw5 ? "Return" : "Quit";
  return i == 0 ? "Continue" : i == 1 ? "Picture" : i == 2 ? "Distance and effects" : i == 3 ? "Controls, camera and sound" : v.from_dw5 ? "Return to Dynasty Warriors 5" : "Quit the game";
}

void AddFonts(ImFontAtlas* atlas, float display_height, float density) {
  const float s = std::max(display_height, 480.f) / 1080;
  const auto load = [&](std::initializer_list<const char*> files, float px, const ImFontConfig& how = {}) -> ImFont* {
    for (const char* f : files) {
      const std::string path = std::string("C:\\Windows\\Fonts\\") + f;
      if (FILE* there = std::fopen(path.c_str(), "rb")) {
        std::fclose(there);
        ImFontConfig c = how;
        c.RasterizerDensity = density;
        if (ImFont* font = atlas->AddFontFromFileTTF(path.c_str(), std::round(px * s), &c)) return font;
      }
    }
    return nullptr;
  };
  g_text = load({"seguisb.ttf", "segoeui.ttf", "arial.ttf"}, 23);
  g_entry = load({"palab.ttf", "georgiab.ttf", "timesbd.ttf"}, 29);
  // Candara's figures hang below the line; those of the title come from another font.
  static const ImWchar kFigures[] = {'0', '9', 0};
  ImFontConfig letters, figures;
  letters.GlyphExcludeRanges = kFigures;
  figures.MergeMode = true;
  g_title = load({"Candara.ttf"}, 44, letters);
  if (!g_title || !load({"trebuc.ttf", "segoeui.ttf"}, 44, figures)) g_title = load({"palab.ttf", "georgiab.ttf"}, 44);
  ImFont* any = g_text ? g_text : g_entry ? g_entry : g_title ? g_title : atlas->Fonts.empty() ? atlas->AddFontDefault() : atlas->Fonts[0];
  for (ImFont** f : {&g_text, &g_entry, &g_title})
    if (!*f) *f = any;
}

int EntryUnder(ImVec2 display, const View& v, ImVec2 m) {
  for (int i = 0; i < Entries(v); ++i)
    if (In(EntryBox(display, v, i), m)) return i;
  return -1;
}

int ChoiceUnder(ImVec2 display, const View& v, ImVec2 m) {
  if (v.list < 0) return -1;
  const Box list = ListBox(display, v);
  for (int i = 0; i < static_cast<int>(v.rows[v.at].choices.size()); ++i)
    if (In(ChoiceBox(list, i), m)) return i;
  return -1;
}

namespace {

void Arrow(ImDrawList* dl, ImVec2 c, float r, ImU32 col) { dl->AddTriangleFilled(ImVec2(c.x - r, c.y - r * .55f), ImVec2(c.x + r, c.y - r * .55f), ImVec2(c.x, c.y + r * .65f), col); }

void Settings(ImDrawList* dl, ImVec2 d, const View& v, const Box& p, float in) {
  const float s = p.s, px = 25 * s, line = std::max(1.f, std::round(s));
  for (int i = 0; i < Entries(v); ++i) {
    const Row& r = v.rows[i];
    const Box e = EntryBox(d, v, i), w = ValueBox(d, v, i);
    const bool here = v.at == i;
    if (!i || r.group != v.rows[i - 1].group) {
      const float y = e.a.y - 30 * s, x = e.a.x + Size(g_text, 19 * s, r.group).x + 14 * s, m = std::floor(y + 13 * s);
      Text(dl, g_text, 19 * s, ImVec2(e.a.x, y), Col(kPlate, .95f * in), r.group, Col(0x14110E, .5f * in), s);
      dl->AddRectFilledMultiColor(ImVec2(x, m), ImVec2(e.b.x, m + line), Col(kPlate, .5f * in), Col(kPlate, 0), Col(kPlate, 0), Col(kPlate, .5f * in));
    }
    if (here) Plate(dl, e.a, e.b, s, true, in);
    else dl->AddRectFilled(ImVec2(e.a.x, e.b.y), ImVec2(e.b.x, e.b.y + line), Col(kCream, .10f * in));
    const float y = e.a.y + (e.b.y - e.a.y - (here ? 3 * s : 0) - Size(g_entry, px, r.name).y) / 2;
    const ImU32 ink = here ? Col(kInk, in) : Col(kCream, .88f * in), ring = here ? Col(0xFFF6DA, .5f * in) : Col(0x1D1813, .84f * in);
    Text(dl, g_entry, px, ImVec2(e.a.x + 24 * s, y), ink, r.name, ring, 1.3f * s);
    if (r.choices.empty()) continue;
    const std::string value = std::string(r.at < 0 ? "Custom" : r.choices[r.at]) + (r.waits ? " *" : "");
    Text(dl, g_entry, px, ImVec2(w.a.x + 14 * s, y), ink, value.c_str(), ring, 1.3f * s);
    Arrow(dl, ImVec2(w.b.x - 26 * s, (e.a.y + e.b.y) / 2 - (here ? 1.5f * s : 0)), 7 * s, ink);
  }
  // What the chosen one does.
  const Row& r = v.rows[v.at];
  const float top = std::floor(p.b.y - (48 + 104) * s), wide = p.b.x - p.a.x - 80 * s, size = 21 * s;
  dl->AddRectFilled(ImVec2(p.a.x, top), ImVec2(p.b.x, p.b.y - 48 * s), Col(0x14110E, .42f * in));
  const char* note = r.waits ? "* Changed: needs a restart of Empires, see the last line of this list." : r.restart ? "Needs a restart of Empires." : nullptr;
  dl->AddText(g_text, size, ImVec2(p.a.x + 40 * s, top + 10 * s), Col(kText, in), r.help, nullptr, wide);
  if (note) dl->AddText(g_text, size, ImVec2(p.a.x + 40 * s, top + 70 * s), Col(kPlateHi, in), note);
  if (v.list < 0) return;
  const Box b = ListBox(d, v);
  dl->AddRectFilled(ImVec2(b.a.x + 4 * s, b.a.y + 5 * s), ImVec2(b.b.x + 5 * s, b.b.y + 6 * s), Col(0, .4f * in));
  dl->AddRectFilledMultiColor(b.a, b.b, Col(0x4A3F35, in), Col(0x4A3F35, in), Col(0x2A231D, in), Col(0x2A231D, in));
  dl->AddRect(b.a, b.b, Col(kFrameHi, in), 0, 0, std::max(1.f, std::round(1.5f * s)));
  for (int i = 0; i < static_cast<int>(r.choices.size()); ++i) {
    const Box c = ChoiceBox(b, i);
    const bool here = v.list == i;
    if (here) dl->AddRectFilledMultiColor(c.a, c.b, Col(kPlate, in), Col(kPlateHi, in), Col(kPlateHi, in), Col(kPlate, in));
    const float y = c.a.y + (c.b.y - c.a.y - Size(g_entry, px, r.choices[i]).y) / 2;
    Text(dl, g_entry, px, ImVec2(c.a.x + 34 * s, y), here ? Col(kInk, in) : Col(kCream, .9f * in), r.choices[i], here ? Col(0xFFF6DA, .5f * in) : Col(0x1D1813, .84f * in), 1.3f * s);
    if (i == r.at) dl->AddCircleFilled(ImVec2(c.a.x + 17 * s, (c.a.y + c.b.y) / 2), 5 * s, here ? Col(kInk, in) : Col(kPlate, in));
  }
}

}  // namespace

void Draw(ImDrawList* dl, ImVec2 d, const View& v) {
  const float in = std::clamp(v.age / .15f, 0.f, 1.f);
  const Box p = Panel(d, v);
  const float s = p.s, t = std::max(1.f, std::round(2 * s)), band = std::floor(p.a.y + 92 * s), strip = std::floor(p.b.y - 48 * s);
  dl->AddRectFilled(ImVec2(0, 0), d, Col(0x0A0806, .55f * in));
  dl->AddRectFilled(ImVec2(p.a.x + 5 * s, p.a.y + 7 * s), ImVec2(p.b.x + 9 * s, p.b.y + 11 * s), Col(0, .35f * in));
  dl->AddRectFilledMultiColor(ImVec2(p.a.x, band), p.b, Col(kGround, .98f * in), Col(kGround, .98f * in), Col(kGroundLow, .98f * in), Col(kGroundLow, .98f * in));
  Sky(dl, p.a, ImVec2(p.b.x, band), s, in);
  dl->AddRectFilledMultiColor(ImVec2(p.a.x, band), ImVec2(p.b.x, band + 46 * s), Col(kCloudHi, .31f * in), Col(kCloudHi, .31f * in), Col(kCloudHi, 0), Col(kCloudHi, 0));
  Title(dl, ImVec2(p.a.x + 34 * s, p.a.y + 22 * s), 40 * s, kName, s, in);

  const bool asking = v.page == Page::kAsk, settings = v.page == Page::kSettings;
  const char* line = !asking ? "The game goes on while this menu is open." : v.restart ? "Everything since your last save will be lost. Restart now?" : "Everything since your last save will be lost.";
  if (!settings) Text(dl, g_text, 23 * s, ImVec2(p.a.x + 70 * s, band + 38 * s), Col(asking ? kPlateHi : kText, in), line, Col(0x14110E, .55f * in), 1.4f * s);
  for (int i = 0; !settings && i < Entries(v); ++i) {
    const Box e = EntryBox(d, v, i);
    const bool here = v.at == i;
    Plate(dl, e.a, e.b, s, here, in);
    const char* text = EntryText(v, i);
    const float px = 29 * s, h = e.b.y - e.a.y;
    const ImVec2 q(e.a.x + 40 * s, e.a.y + (h - 3 * s - Size(g_entry, px, text).y) / 2);
    if (here) Text(dl, g_entry, px, q, Col(kInk, in), text, Col(0xFFF6DA, .5f * in), 1.5f * s);
    else Text(dl, g_entry, px, q, Col(kCream, .88f * in), text, Col(0x1D1813, .84f * in), 1.5f * s);
  }

  dl->AddRectFilled(ImVec2(p.a.x, strip), p.b, Col(0x14110E, .82f * in));
  dl->AddRectFilled(ImVec2(p.a.x, strip), ImVec2(p.b.x, strip + std::max(1.f, std::round(1.5f * s))), Col(0xA8A38F, .7f * in));
  float x = p.b.x - 24 * s;
  const float h = 26 * s, y = strip + (p.b.y - strip - h) / 2 + 1 * s, px = 21 * s;
  for (const bool confirm : {false, true}) {
    const char* what = confirm ? settings && v.list < 0 && !v.rows[v.at].choices.empty() ? "Change" : "Select" : "Back";
    const ImVec2 w = Size(g_text, px, what);
    x -= w.x;
    dl->AddText(g_text, px, ImVec2(x, y + (h - w.y) / 2), Col(kText, in), what);
    x -= 9 * s + Face(nullptr, {}, h, confirm, v.buttons, in);
    Face(dl, ImVec2(x, y), h, confirm, v.buttons, in);
    x -= 26 * s;
  }
  if (settings && !v.rows.empty()) Settings(dl, d, v, p, in);
  dl->AddRect(p.a, p.b, Col(kFrame, in), 0, 0, t);
  dl->AddRect(ImVec2(p.a.x + t, p.a.y + t), ImVec2(p.b.x - t, p.b.y - t), Col(kFrameHi, .78f * in), 0, 0, std::max(1.f, t / 2));
}

void DrawBanner(ImDrawList* dl, ImVec2 d, Buttons buttons, float age) {
  if (age < 0 || age > kBannerSeconds) return;
  const float s = std::min(d.y / 1080, d.x / 900), in = std::clamp(age / .35f, 0.f, 1.f), alpha = std::min(in, std::clamp((kBannerSeconds - age) / .5f, 0.f, 1.f));
  const float h = 26 * s, px = 22 * s, gap = 8 * s;
  // The words and the pictures of the buttons between them.
  const auto line = [&](ImDrawList* to, ImVec2 p) {
    float x = p.x;
    const auto say = [&](const char* t) {
      const ImVec2 w = Size(g_text, px, t);
      if (to) to->AddText(g_text, px, ImVec2(x, p.y + (h - w.y) / 2), Col(kText, alpha), t);
      x += w.x + gap;
    };
    const auto stick = [&](const char* t) { x += Stick(to, ImVec2(x, p.y), h, t, alpha) + gap; };
    const auto cap = [&](const char* t) { x += Cap(to, ImVec2(x, p.y), h, t, alpha) + gap; };
    if (buttons != Buttons::kKeyboard) {
      say("Click both sticks");
      stick(buttons == Buttons::kPlayStation ? "L3" : "LS"), say("+"), stick(buttons == Buttons::kPlayStation ? "R3" : "RS");
      say("or press");
    } else {
      say("Press");
    }
    cap("F10"), say("to open the menu");
    return x - gap - p.x;
  };
  // The same strip as at the start of Dynasty Warriors 5, with the name of this game.
  const char* edition = "Ultimate Definitive Edition";
  const float title = 33 * s, small = 18 * s, pad = 20 * s, t = std::max(1.f, std::round(1.5f * s));
  const ImVec2 n = Size(g_title, title, kName), e = Size(g_entry, small, edition);
  const float w = std::max(line(nullptr, {}), n.x + 16 * s + e.x) + 2 * pad;
  const ImVec2 a(std::floor(18 * s - (1 - in) * (1 - in) * 90 * s), std::floor(18 * s));
  const float band = std::floor(a.y + n.y + 13 * s);
  const ImVec2 b(a.x + w, std::floor(band + h + 24 * s));
  dl->AddRectFilled(ImVec2(a.x + 2 * t, a.y + 2 * t), ImVec2(b.x + 2 * t, b.y + 2 * t), Col(0, .27f * alpha));
  dl->AddRectFilledMultiColor(ImVec2(a.x, band), b, Col(kGround, .98f * alpha), Col(kGround, .98f * alpha), Col(kGroundLow, .98f * alpha), Col(kGroundLow, .98f * alpha));
  dl->AddRectFilled(ImVec2(a.x, band), b, Col(0x14110E, .45f * alpha));
  Sky(dl, a, ImVec2(b.x, band), s, .98f * alpha);
  Title(dl, ImVec2(a.x + pad, a.y + 8 * s), title, kName, s, alpha);
  Text(dl, g_entry, small, ImVec2(std::floor(b.x - pad - e.x), std::floor(band - t - e.y - 5 * s)), Col(0x4B3A24, alpha), edition, Col(0xEFEBDC, .24f * alpha), 1.5f * s);
  line(dl, ImVec2(a.x + pad, std::floor((band + b.y - h) / 2)));
  dl->AddRect(a, b, Col(kPlateEdge, alpha), 0, 0, 2 * t);
  dl->AddRect(a, b, Col(kFrameHi, alpha), 0, 0, t);
}

}  // namespace dw5menu
