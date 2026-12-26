// The same buttons as in the hints of Dynasty Warriors 5.
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#include "dw5_icons.h"

#include <windows.h>
#include <objidl.h>

#include <algorithm>
#include <vector>
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

namespace rex::graphics::dw5 {
namespace {

using namespace Gdiplus;

constexpr uint32_t kBody = 0x1E2430, kEdge = 0x9AA4B4, kLight = 0xF2F2F2;
Color Rgb(uint32_t rgb, BYTE a = 255) { return Color(a, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }

void Plate(Graphics& g, GraphicsPath& shape, uint32_t edge, float width) {
  Matrix down;
  down.Translate(.6f, 1.f);
  GraphicsPath shade;
  shade.AddPath(&shape, FALSE);
  shade.SetFillMode(FillModeWinding);
  shade.Transform(&down);
  SolidBrush dark(Color(110, 0, 0, 0)), body(Rgb(kBody, 250));
  g.FillPath(&dark, &shade);
  g.FillPath(&body, &shape);
  Pen line(Rgb(edge), width);
  g.DrawPath(&line, &shape);
}

void Face(Graphics& g, Icon face) {  // around 0, 0
  static const uint32_t kColour[] = {0x7FB2EC, 0xF06A6A, 0xE58AC8, 0x3EC9A7};
  const uint32_t rgb = kColour[static_cast<int>(face)];
  GraphicsPath disc;
  disc.AddEllipse(RectF(-13.2f, -13.2f, 26.4f, 26.4f));
  Plate(g, disc, rgb, 1.8f);
  Pen sym(Rgb(rgb), 2.9f);
  sym.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
  sym.SetLineJoin(LineJoinRound);
  if (face == Icon::kCross) {
    g.DrawLine(&sym, -5.8f, -5.8f, 5.8f, 5.8f);
    g.DrawLine(&sym, -5.8f, 5.8f, 5.8f, -5.8f);
  } else if (face == Icon::kCircle) {
    g.DrawEllipse(&sym, RectF(-6.4f, -6.4f, 12.8f, 12.8f));
  } else if (face == Icon::kSquare) {
    g.DrawRectangle(&sym, -5.6f, -5.6f, 11.2f, 11.2f);
  } else {
    const PointF tri[3] = {PointF(0, -7.6f), PointF(7, 4.8f), PointF(-7, 4.8f)};
    g.DrawPolygon(&sym, tri, 3);
  }
}

void Dpad(Graphics& g, bool sides, bool updown) {
  const float a = 13.2f, h = 5.2f;
  const PointF plus[12] = {{-h, -a}, {h, -a}, {h, -h}, {a, -h}, {a, h}, {h, h}, {h, a}, {-h, a}, {-h, h}, {-a, h}, {-a, -h}, {-h, -h}};
  GraphicsPath shape;
  shape.AddPolygon(plus, 12);
  Plate(g, shape, kEdge, 1.5f);
  SolidBrush lit(Rgb(kLight)), dim(Rgb(0x59616F));
  for (int i = 0; i < 4; ++i) {  // up, right, down, left
    const float dx = i % 2 ? (i == 1 ? 1.f : -1.f) : 0, dy = i % 2 ? 0 : (i == 2 ? 1.f : -1.f), tip = a - 2.2f, base = a - 7.4f, t = 3.8f;
    const PointF p[3] = {{dx * tip, dy * tip}, {dx * base + dy * t, dy * base + dx * t}, {dx * base - dy * t, dy * base - dx * t}};
    g.FillPolygon((i % 2 ? sides : updown) ? &lit : &dim, p, 3);
  }
}

void Shoulder(Graphics& g, const wchar_t* label, bool trigger) {
  const float w = trigger ? 23.f : 27.f, h = trigger ? 24.f : 20.f, top = trigger ? 7.f : 5.f, low = 2.5f, x = -w / 2, y = -h / 2;
  GraphicsPath p;
  p.AddArc(x, y, top * 2, top * 2, 180, 90);
  p.AddArc(x + w - top * 2, y, top * 2, top * 2, 270, 90);
  p.AddArc(x + w - low * 2, y + h - low * 2, low * 2, low * 2, 0, 90);
  p.AddArc(x, y + h - low * 2, low * 2, low * 2, 90, 90);
  p.CloseFigure();
  Plate(g, p, kEdge, 1.5f);
  FontFamily family(L"Segoe UI");
  Font font(&family, 15, FontStyleBold, UnitPixel);
  StringFormat fmt(StringFormat::GenericTypographic());
  fmt.SetAlignment(StringAlignmentCenter);
  fmt.SetLineAlignment(StringAlignmentCenter);
  SolidBrush ink(Rgb(kLight));
  g.DrawString(label, -1, &font, RectF(x, y, w, h), &fmt, &ink);
}

// The green tabs with a tip to one side, 48 x 36, that turn a page.
void Tab(Graphics& g, const wchar_t* label, bool right) {
  const float s = right ? -1.f : 1.f;
  const PointF rim[8] = {{s * -24, -1.5f}, {s * -8.5f, -18}, {s * 16.5f, -18}, {s * 24, -10.5f}, {s * 24, 11}, {s * 17, 18}, {s * -8.5f, 18}, {s * -24, 3}};
  const PointF in[7] = {{s * -22.3f, -.6f}, {s * -7.6f, -16.8f}, {s * 15.8f, -16.8f}, {s * 22.6f, -9.8f}, {s * 22.6f, 8.6f}, {s * 15.8f, 15}, {s * -7.6f, 15}};
  SolidBrush dark(Rgb(0x212C29));
  g.FillPolygon(&dark, rim, 8);
  LinearGradientBrush body(PointF(0, -17.5f), PointF(0, 15.5f), Rgb(0x445E5D), Rgb(0x73A29E));
  g.FillPolygon(&body, in, 7);
  Pen light(Rgb(0x8CB6AD), 1.5f);
  g.DrawLines(&light, right ? in + 1 : in, right ? 2 : 3);
  GraphicsPath text;
  FontFamily family(L"Segoe UI");
  text.AddString(label, -1, &family, FontStyleBold, 25, PointF(0, 0), StringFormat::GenericTypographic());
  RectF b;
  text.GetBounds(&b);
  Matrix move;
  move.Translate(s * 3.5f - b.X - b.Width / 2, -.8f - b.Y - b.Height / 2);
  text.Transform(&move);
  Pen edge(Rgb(0x1E2F2E), 3.2f);
  edge.SetLineJoin(LineJoinRound);
  SolidBrush ink(Rgb(0xE8F1EF));
  g.DrawPath(&edge, &text);
  g.FillPath(&ink, &text);
}

void Word(Graphics& g, const wchar_t* word, float width, float height) {  // white with a grey rim, as wide and high as told
  GraphicsPath text;
  FontFamily family(L"Arial");
  text.AddString(word, -1, &family, FontStyleBold, 40, PointF(0, 0), StringFormat::GenericTypographic());
  RectF b;
  text.GetBounds(&b);
  Matrix fit;
  fit.Scale(width / b.Width, height / b.Height);
  fit.Translate(-b.X - b.Width / 2, -b.Y - b.Height / 2);
  text.Transform(&fit);
  Pen edge(Rgb(0x4A4A46), 2.6f);
  edge.SetLineJoin(LineJoinRound);
  SolidBrush ink(Rgb(0xF2F2F2));
  g.DrawPath(&edge, &text);
  g.FillPath(&ink, &text);
}

// The controller on the page of the controls, 432 x 256, in the flat style of the one on the disc.
void Rounded(GraphicsPath& p, float x, float y, float w, float h, float r) {
  p.AddArc(x, y, r * 2, r * 2, 180, 90);
  p.AddArc(x + w - r * 2, y, r * 2, r * 2, 270, 90);
  p.AddArc(x + w - r * 2, y + h - r * 2, r * 2, r * 2, 0, 90);
  p.AddArc(x, y + h - r * 2, r * 2, r * 2, 90, 90);
  p.CloseFigure();
}

void Pad(Graphics& g) {
  constexpr float kMiddle = 212.5f;
  const auto fill = [&](GraphicsPath& p, uint32_t rgb, float line) {
    SolidBrush in(Rgb(rgb));
    g.FillPath(&in, &p);
    Pen rim(Rgb(0x0A0C0E), line);
    rim.SetLineJoin(LineJoinRound);
    if (line > 0) g.DrawPath(&rim, &p);
  };
  GraphicsPath body;
  const PointF b[] = {{100, 55},  {130, 50},  {150, 57},  {160, 57},  {195, 57},  {230, 57},  {265, 57},  {275, 57},  {295, 50},  {325, 55},  {352, 58},
                      {366, 80},  {374, 110}, {384, 150}, {392, 185}, {390, 208}, {388, 233}, {360, 237}, {342, 220}, {326, 204}, {312, 186}, {292, 182},
                      {240, 182}, {185, 182}, {133, 182}, {113, 186}, {99, 204},  {83, 220},  {65, 237},  {37, 233},  {35, 208},  {33, 185},  {41, 150},
                      {51, 110},  {59, 80},   {73, 58},   {100, 55}};
  body.AddBeziers(b, static_cast<INT>(sizeof(b) / sizeof(b[0])));
  GraphicsPath whole, keys[4];
  Rounded(keys[0], 98, 16, 31, 36, 7);
  Rounded(keys[1], 2 * kMiddle - 129, 16, 31, 36, 7);
  Rounded(keys[2], 80, 44, 53, 20, 7);
  Rounded(keys[3], 2 * kMiddle - 133, 44, 53, 20, 7);
  whole.AddPath(&body, FALSE);
  for (auto& k : keys) whole.AddPath(&k, FALSE);
  whole.SetFillMode(FillModeWinding);
  for (float w = 26; w > 2; w -= 3) {  // the soft shadow around it
    Pen soft(Color(20, 0, 0, 0), w);
    soft.SetLineJoin(LineJoinRound);
    g.DrawPath(&soft, &whole);
  }
  fill(keys[0], 0xC2C9CD, 1.6f), fill(keys[1], 0xC2C9CD, 1.6f);
  fill(keys[2], 0xDCE2E5, 1.6f), fill(keys[3], 0xDCE2E5, 1.6f);
  FontFamily family(L"Segoe UI");
  Font font(&family, 8.5f, FontStyleBold, UnitPixel);
  StringFormat fmt(StringFormat::GenericTypographic());
  fmt.SetAlignment(StringAlignmentCenter);
  fmt.SetLineAlignment(StringAlignmentCenter);
  SolidBrush ink(Rgb(0x3A4146));
  g.DrawString(L"L2", -1, &font, RectF(98, 24, 31, 12), &fmt, &ink);
  g.DrawString(L"R2", -1, &font, RectF(296, 24, 31, 12), &fmt, &ink);
  g.DrawString(L"L1", -1, &font, RectF(80, 43.5f, 53, 11), &fmt, &ink);
  g.DrawString(L"R1", -1, &font, RectF(292, 43.5f, 53, 11), &fmt, &ink);
  fill(body, 0xD6DCDF, 1.8f);
  Pen thin(Rgb(0x6E777C), .8f);
  GraphicsPath touch;
  const PointF t[] = {{158, 57.5f}, {267, 57.5f}, {261, 108}, {164, 108}};
  touch.AddPolygon(t, 4);
  fill(touch, 0xE6EBED, 0);
  thin.SetLineJoin(LineJoinRound);
  g.DrawPath(&thin, &touch);
  for (const float x : {143.f, 2 * kMiddle - 150}) {
    GraphicsPath small;
    Rounded(small, x, 68, 7, 15, 3.4f);
    fill(small, 0xEDF1F2, 1.2f);
  }
  GraphicsPath home;
  Rounded(home, kMiddle - 9, 139, 18, 8, 3.9f);
  fill(home, 0x3B4349, 1.1f);
  for (const float x : {155.f, 270.f}) {  // the sticks
    g.DrawEllipse(&thin, RectF(x - 27, 150 - 27, 54, 54));
    GraphicsPath foot, cap;
    foot.AddEllipse(RectF(x - 22, 126, 44, 44));
    cap.AddEllipse(RectF(x - 19.5f, 131, 39, 39));
    fill(foot, 0x2A3339, 1.4f);
    fill(cap, 0x5A5D66, 1.4f);
    GraphicsPath dish;
    dish.AddEllipse(RectF(x - 14, 136.5f, 28, 28));
    fill(dish, 0x46515A, .8f);
  }
  g.DrawEllipse(&thin, RectF(100 - 29, 108 - 29, 58, 58));
  for (int i = 0; i < 4; ++i) {  // the directional pad: four keys that point to the middle
    Matrix was;
    g.GetTransform(&was);
    g.TranslateTransform(100, 108);
    g.RotateTransform(90.f * i);
    GraphicsPath key;
    const PointF k[] = {{-6.5f, -22.5f}, {6.5f, -22.5f}, {7.5f, -21}, {7.5f, -11}, {0, -3.8f}, {-7.5f, -11}, {-7.5f, -21}};
    key.AddPolygon(k, 7);
    fill(key, 0x4B555C, 1.3f);
    g.SetTransform(&was);
  }
  g.DrawEllipse(&thin, RectF(325 - 38, 108 - 38, 76, 76));
  const struct { Icon icon; float x, y; } face[] = {{Icon::kTriangle, 325, 84}, {Icon::kCircle, 349, 108}, {Icon::kCross, 325, 132}, {Icon::kSquare, 301, 108}};
  for (const auto& f : face) {
    Matrix was;
    g.GetTransform(&was);
    g.TranslateTransform(f.x, f.y);
    g.ScaleTransform(.84f, .84f);
    SolidBrush ring(Rgb(0x14181F));
    g.FillEllipse(&ring, RectF(-15.6f, -15.6f, 31.2f, 31.2f));
    Face(g, f.icon);
    g.SetTransform(&was);
  }
}

void PadLines(Graphics& g) {  // from the names at both sides, whose places are the game's, to our buttons
  static const std::vector<PointF> kLines[] = {
      {{0, 7}, {32, 7}, {98, 25}},      {{0, 55}, {80, 55}},   {{0, 199}, {88, 199}, {126, 140}, {145, 84}}, {{0, 247}, {226, 247}, {262, 171}},
      {{432, 7}, {393, 7}, {327, 25}},  {{432, 55}, {345, 55}}, {{432, 102.5f}, {386, 102.5f}, {364, 84}, {337, 84}},
      {{432, 151}, {397, 151}, {358.5f, 112.5f}}, {{432, 199}, {416, 199}, {325, 108}, {313, 108}}, {{432, 247}, {412, 247}, {331.5f, 142}}};
  for (const bool shade : {true, false})
    for (const auto& line : kLines) {
      Pen pen(shade ? Color(60, 0, 0, 0) : Rgb(0xFFFFFF), shade ? 3.4f : 1.9f);
      pen.SetLineJoin(LineJoinRound);
      std::vector<PointF> p = line;
      if (shade) for (PointF& q : p) q.X -= .6f, q.Y += 1.6f;
      g.DrawLines(&pen, p.data(), static_cast<INT>(p.size()));
    }
}

}  // namespace

bool DrawIcon(uint32_t* px, int width, int height, Icon icon, float cx, float cy, float size) {
  if (icon == Icon::kNone) return true;  // only emptied
  static ULONG_PTR token = 0;
  if (!token) {
    GdiplusStartupInput in;
    if (GdiplusStartup(&token, &in, nullptr) != Ok) return false;
  }
  Bitmap bmp(width, height, width * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(px));
  Graphics g(&bmp);
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  g.SetTextRenderingHint(TextRenderingHintAntiAlias);
  g.SetPixelOffsetMode(PixelOffsetModeHalf);
  g.TranslateTransform(cx, cy);
  g.ScaleTransform(size / 28, size / 28);
  switch (icon) {
    case Icon::kDpad: Dpad(g, true, true); break;
    case Icon::kDpadSides: Dpad(g, true, false); break;
    case Icon::kDpadUpDown: Dpad(g, false, true); break;
    case Icon::kL1: Shoulder(g, L"L1", false); break;
    case Icon::kR1: Shoulder(g, L"R1", false); break;
    case Icon::kL2: Shoulder(g, L"L2", true); break;
    case Icon::kR2: Shoulder(g, L"R2", true); break;
    case Icon::kTabL1: Tab(g, L"L1", false); break;
    case Icon::kTabR1: Tab(g, L"R1", true); break;
    case Icon::kSelect: Word(g, L"SELECT", 30.5f, 11.6f); break;
    case Icon::kPad: Pad(g); break;
    case Icon::kPadLines: PadLines(g); break;
    default: Face(g, icon);
  }
  g.Flush(FlushIntentionSync);
  return g.GetLastStatus() == Ok;
}

}  // namespace rex::graphics::dw5
