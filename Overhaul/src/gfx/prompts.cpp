// Controller icons in the key hints, and which button confirms.
//
// The hint bar (0x4EA690) takes each icon from a rectangle table (0x694E00) in the UI
// sheet, archive entry 0x829. That sheet has keyboard caps only and is compressed, so the
// icons come from a small sheet of our own: the call that fetches the sheet is redirected
// and the table rewritten to match. Hints already on screen keep pointing at our sheet, so
// repainting it is enough when the player changes from keyboard to pad.
//
// In menus the game's own key map (0x41DD40) and its pad switch (0x5C7490) end in the same
// bits, which gives each key its pad button: End = LB, PgDn = RB, PgUp = LT, Home = RT,
// Tab = Y, Space = Start. Bit 7 (Enter) confirms and bit 6 (Esc) goes back; the pad switch
// gives B bit 7 and A bit 6, the Japanese way round. Battles do not use that switch.
#include "gfx/prompts.h"

#include <windows.h>
#include <objidl.h>

#include <algorithm>
#include <cmath>
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "core/window.h"
#include "input/gamepad.h"

namespace dw5::prompts {
namespace {

using namespace Gdiplus;

constexpr int kLog2W = 9, kLog2H = 7, kScale = 3;
// Hints draw a 32x36 cell as 16x20 units of the 512x448 screen, whose units are 7/6 as wide
// as they are high. Icons are drawn on a canvas with square units and squeezed to fit.
constexpr float kAspect = (16 * 7.f / 6) / 20 * 36 / 32;
constexpr float kH = 36, kMidY = 17;

constexpr IconRect Small(int i) { return {static_cast<uint16_t>(i * 36), 0, 32, 36}; }
constexpr IconRect Wide(int i) { return {static_cast<uint16_t>(i * 68), 40, 64, 36}; }
constexpr IconRect kRects[kIcons] = {Small(0), Small(1), Small(2), Small(3), Small(4), Small(5), Small(6),
                                     Wide(0),  Wide(1),  Wide(2),  Wide(3),  Wide(4),  Small(2)};

atlas::Ref g_ref;
int g_sheet = 0;  // 1 = ready, -1 = failed
Style g_painted = Style::None;
uint32_t g_keyboard_tick = 0;
bool g_menu_code = false;  // the two cases of the menu switch are the known ones

// ---- drawing -------------------------------------------------------------------
Color Rgb(uint32_t rgb, BYTE a = 255) { return Color(a, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }
constexpr uint32_t kBody = 0x1E2430, kEdge = 0x9AA4B4, kLight = 0xF2F2F2;

void Label(Graphics& g, const wchar_t* s, float size, uint32_t rgb, RectF box) {
  FontFamily family(L"Segoe UI");
  Font font(&family, size, FontStyleBold, UnitPixel);
  StringFormat fmt(StringFormat::GenericTypographic());
  fmt.SetAlignment(StringAlignmentCenter);
  fmt.SetLineAlignment(StringAlignmentCenter);
  SolidBrush ink(Rgb(rgb));
  g.DrawString(s, -1, &font, box, &fmt, &ink);
}

void Rounded(GraphicsPath& p, RectF b, float top, float bottom) {
  p.AddArc(b.X, b.Y, top * 2, top * 2, 180, 90);
  p.AddArc(b.X + b.Width - top * 2, b.Y, top * 2, top * 2, 270, 90);
  p.AddArc(b.X + b.Width - bottom * 2, b.Y + b.Height - bottom * 2, bottom * 2, bottom * 2, 0, 90);
  p.AddArc(b.X, b.Y + b.Height - bottom * 2, bottom * 2, bottom * 2, 90, 90);
  p.CloseFigure();
}

void Plate(Graphics& g, GraphicsPath& shape, uint32_t edge, float width) {
  Matrix down;
  down.Translate(1, 1.6f);
  GraphicsPath shade;
  shade.AddPath(&shape, FALSE);
  shade.SetFillMode(FillModeWinding);
  shade.Transform(&down);
  SolidBrush dark(Color(110, 0, 0, 0)), body(Rgb(kBody, 245));
  g.FillPath(&dark, &shade);
  g.FillPath(&body, &shape);
  Pen line(Rgb(edge), width);
  g.DrawPath(&line, &shape);
}

enum Face { kSouth, kEast, kNorth };
void DrawFace(Graphics& g, Style style, Face face, float cx) {
  static const uint32_t kColour[2][3] = {{0x6CCB2C, 0xE5483C, 0xF0C419}, {0x7FB2EC, 0xF06A6A, 0x3EC9A7}};
  const uint32_t rgb = style == Style::Nintendo ? 0xE8E8E8 : kColour[style == Style::PlayStation][face];
  const RectF disc(cx - 14, kMidY - 14, 28, 28);
  GraphicsPath shape;
  shape.AddEllipse(disc);
  Plate(g, shape, rgb, 1.8f);
  if (style != Style::PlayStation) {
    static const wchar_t* const kXbox[] = {L"A", L"B", L"Y"};
    static const wchar_t* const kNintendo[] = {L"B", L"A", L"X"};
    Label(g, (style == Style::Nintendo ? kNintendo : kXbox)[face], 19, rgb, disc);
    return;
  }
  Pen sym(Rgb(rgb), 2.8f);
  sym.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
  sym.SetLineJoin(LineJoinRound);
  if (face == kSouth) {
    g.DrawLine(&sym, cx - 6.5f, kMidY - 6.5f, cx + 6.5f, kMidY + 6.5f);
    g.DrawLine(&sym, cx - 6.5f, kMidY + 6.5f, cx + 6.5f, kMidY - 6.5f);
  } else if (face == kEast) {
    g.DrawEllipse(&sym, RectF(cx - 7, kMidY - 7, 14, 14));
  } else {
    const PointF tri[3] = {PointF(cx, kMidY - 8), PointF(cx + 7.5f, kMidY + 5), PointF(cx - 7.5f, kMidY + 5)};
    g.DrawPolygon(&sym, tri, 3);
  }
}

void DrawDpad(Graphics& g, float cx, bool vertical, bool horizontal) {
  const float arm = 14, half = 5.2f, y = kMidY;
  const PointF plus[12] = {{cx - half, y - arm}, {cx + half, y - arm}, {cx + half, y - half}, {cx + arm, y - half},
                           {cx + arm, y + half}, {cx + half, y + half}, {cx + half, y + arm}, {cx - half, y + arm},
                           {cx - half, y + half}, {cx - arm, y + half}, {cx - arm, y - half}, {cx - half, y - half}};
  GraphicsPath shape;
  shape.AddPolygon(plus, 12);
  Plate(g, shape, kEdge, 1.4f);
  SolidBrush lit(Rgb(kLight));
  for (int i = 0; i < 4; ++i) {  // up, right, down, left
    if (!(i % 2 ? horizontal : vertical)) continue;
    const float dx = i % 2 ? (i == 1 ? 1.f : -1.f) : 0, dy = i % 2 ? 0 : (i == 2 ? 1.f : -1.f);
    const float tip = arm - 2.2f, base = arm - 7.2f, t = 3.9f;
    const PointF p[3] = {{cx + dx * tip, y + dy * tip},
                         {cx + dx * base + dy * t, y + dy * base + dx * t},
                         {cx + dx * base - dy * t, y + dy * base - dx * t}};
    g.FillPolygon(&lit, p, 3);
  }
}

// Shoulder buttons and triggers; a trigger has the rounder top.
void DrawShoulder(Graphics& g, float cx, const wchar_t* label, bool trigger) {
  const RectF box(cx - 23, kMidY - 14, 46, 28);
  GraphicsPath shape;
  Rounded(shape, box, trigger ? 11.f : 6.f, 3);
  Plate(g, shape, kEdge, 1.6f);
  Label(g, label, 19, kLight, box);
}

void DrawStart(Graphics& g, Style style, float cx) {
  const RectF box(cx - 16, kMidY - 11, 32, 22);
  GraphicsPath shape;
  Rounded(shape, box, 10.9f, 10.9f);
  Plate(g, shape, kEdge, 1.6f);
  Pen line(Rgb(kLight), 2.2f);
  if (style == Style::Nintendo) {
    g.DrawLine(&line, cx - 6, kMidY, cx + 6, kMidY);
    g.DrawLine(&line, cx, kMidY - 6, cx, kMidY + 6);
  } else {
    for (int i = -1; i <= 1; ++i) g.DrawLine(&line, cx - 6.5f, kMidY + i * 4.6f, cx + 6.5f, kMidY + i * 4.6f);
  }
}

// Keyboard caps in the manner of the game's own.
void DrawCap(Graphics& g, int icon, float w) {
  const RectF box(1.5f, 1.5f, w - 3, 31);
  GraphicsPath shape;
  Rounded(shape, box, 3, 3);
  Plate(g, shape, 0xA9AEDC, 1.6f);
  const RectF face(box.X + 2.6f, box.Y + 2.6f, box.Width - 5.2f, box.Height - 8);
  GraphicsPath inner;
  Rounded(inner, face, 2, 2);
  Pen edge(Rgb(0x5C64A8), 1.2f);
  g.DrawPath(&edge, &inner);
  const float cx = w / 2, cy = face.Y + face.Height / 2;
  static const wchar_t* const kText[kIcons] = {nullptr, L"Esc", L"Tab", L"Bksp", nullptr, nullptr, nullptr,
                                               L"End",  L"Home", L"PgDn", L"PgUp", L"Space", L"Tab"};
  if (kText[icon]) {
    Label(g, kText[icon], icon == 3 ? 12.f : w > 40 ? 17.f : 15.f, kLight, face);
    return;
  }
  Pen line(Rgb(kLight), 2.2f);
  AdjustableArrowCap head(3, 2.6f, TRUE);
  if (icon == 0) {  // Enter
    line.SetCustomEndCap(&head);
    const PointF p[3] = {{cx + 8, cy - 7}, {cx + 8, cy + 3}, {cx - 9, cy + 3}};
    g.DrawLines(&line, p, 3);
    return;
  }
  line.SetCustomStartCap(&head);
  line.SetCustomEndCap(&head);
  if (icon != 6) g.DrawLine(&line, cx - 11, cy, cx + 11, cy);
  if (icon != 5) g.DrawLine(&line, cx, cy - 11, cx, cy + 11);
}

void DrawIcon(Graphics& g, Style style, int icon, float w) {
  if (style == Style::Keyboard || icon == 3) return DrawCap(g, icon, w);  // no pad button does Backspace
  static const wchar_t* const kNames[3][4] = {{L"LB", L"RB", L"LT", L"RT"}, {L"L1", L"R1", L"L2", L"R2"}, {L"L", L"R", L"ZL", L"ZR"}};
  const auto& name = kNames[static_cast<int>(style) - 1];
  const bool cross = config::Get().cross_confirm;
  const float cx = w / 2;
  switch (icon) {
    case 0: return DrawFace(g, style, cross ? kSouth : kEast, cx);
    case 1: return DrawFace(g, style, cross ? kEast : kSouth, cx);
    case 2: case 12: return DrawFace(g, style, kNorth, cx);
    case 4: return DrawDpad(g, cx, true, true);
    case 5: return DrawDpad(g, cx, false, true);
    case 6: return DrawDpad(g, cx, true, false);
    case 7: return DrawShoulder(g, cx, name[0], false);
    case 8: return DrawShoulder(g, cx, name[3], true);
    case 9: return DrawShoulder(g, cx, name[1], false);
    case 10: return DrawShoulder(g, cx, name[2], true);
    default: return DrawStart(g, style, cx);
  }
}

bool Paint(Style style) {
  static ULONG_PTR token = 0;
  if (!token) {
    GdiplusStartupInput in;
    if (GdiplusStartup(&token, &in, nullptr) != Ok) return false;
  }
  std::vector<uint32_t> px;
  for (int i = 0; i < kIcons; ++i) {
    const IconRect& r = kRects[i];
    const int w = r.w * kScale, h = r.h * kScale;
    px.assign(static_cast<size_t>(w) * h, 0);
    Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(px.data()));
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.ScaleTransform(kScale / kAspect, kScale);
    DrawIcon(g, style, i, r.w * kAspect);
    g.Flush(FlushIntentionSync);
    atlas::Write(atlas::kIconPage, r.u * kScale, r.v * kScale, w, h, px.data());
  }
  return true;
}

// ---- which icons ---------------------------------------------------------------
Style Wanted() {
  const std::string& p = config::Get().prompts;
  if (p == "keyboard" || !config::Get().enabled) return Style::Keyboard;
  if (p == "xbox") return Style::Xbox;
  if (p == "playstation") return Style::PlayStation;
  if (p == "nintendo") return Style::Nintendo;
  // Whatever was used last; a connected pad wins before any input.
  const uint32_t pad = gamepad::LastInputTick();
  if (g_keyboard_tick && static_cast<int32_t>(g_keyboard_tick - pad) > 0) return Style::Keyboard;
  gamepad::Family family = gamepad::LastUsedFamily();
  for (int i = 0; i < gamepad::kMaxPads && family == gamepad::Family::None; ++i) {
    gamepad::State s;
    gamepad::Get(i, &s);
    if (s.connected) family = s.family;
  }
  switch (family) {
    case gamepad::Family::None: return Style::Keyboard;
    case gamepad::Family::PlayStation: return Style::PlayStation;
    case gamepad::Family::Nintendo: return Style::Nintendo;
    default: return Style::Xbox;
  }
}

void Repaint() {
  const Style want = Wanted();
  if (want == g_painted || !Paint(want)) return;
  g_painted = want;
  static const char* const kNames[] = {"keyboard", "Xbox", "PlayStation", "Nintendo"};
  LOG("prompts: %s icons", kNames[static_cast<int>(want)]);
}

// ---- the game's side -----------------------------------------------------------
const auto UiSheet = reinterpret_cast<uint64_t(__cdecl*)(int colours)>(0x5A3690);
constexpr uintptr_t kRectTable = 0x694E00;

uint64_t __cdecl IconSheet(int colours) {
  atlas::Ref r;
  return Sheet(&r) ? static_cast<uint64_t>(r.hi) << 32 | r.lo : UiSheet(colours);
}

// Reads the controls, once a frame in menus and in battle.
using PollFn = void(__cdecl*)();
PollFn g_poll = nullptr;
void __cdecl Hook_Poll() {
  window::Frame();
  g_poll();
  if (g_sheet != 1) return;
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  if (pid == GetCurrentProcessId()) {
    for (int vk = 0x08; vk <= 0xFE; ++vk) {
      if (GetAsyncKeyState(vk) & 0x8000) {
        KeyboardUsed();
        break;
      }
    }
  }
  Repaint();
}

}  // namespace

const IconRect& Rect(int icon) { return kRects[icon]; }

Style Current() { return Wanted(); }
void KeyboardUsed() { g_keyboard_tick = GetTickCount() | 1; }

void ApplyConfirm() {
  const bool cross = config::Get().cross_confirm;
  const uint8_t east = cross ? 6 : 7, south = cross ? 7 : 6;  // 7 confirms, 6 goes back
  if (g_menu_code) hooks::Write(0x5C781C, &east, 1), hooks::Write(0x5C7823, &south, 1);
  g_painted = Style::None;  // the next poll repaints
}

bool Sheet(atlas::Ref* ref) {
  if (g_sheet == 0) {
    g_sheet = atlas::Create(atlas::kIconPage, kLog2W, kLog2H, kScale, &g_ref) ? 1 : -1;
    if (g_sheet == 1) {
      hooks::Write(kRectTable, kRects, sizeof(kRects));  // before the caller reads it
      Repaint();
    }
  }
  *ref = g_ref;
  return g_sheet == 1;
}

void Install() {
  static bool done = false;
  if (done) return;
  done = true;
  const auto& cfg = config::Get();

  // Two cases of the menu switch: "mov esi, 7; jmp" (B) and "mov esi, 6; jmp" (A).
  const uint8_t cases[] = {0xbe, 7, 0, 0, 0, 0xeb, 0x44, 0xbe, 6, 0, 0, 0, 0xeb, 0x3d};
  const uint8_t confirm = 7, back = 6;
  g_menu_code = cfg.enabled && hooks::Matches(0x5C781B, cases, sizeof(cases));
  if (!cfg.enabled || !cfg.cross_confirm)
    LOG("controls: menus keep the game's buttons (B/Circle confirms)");
  else if (g_menu_code && hooks::Write(0x5C781C, &back, 1) && hooks::Write(0x5C7823, &confirm, 1))
    LOG("controls: menus confirm with A/Cross");
  else
    LOG("controls: menu code is not the known one, B/Circle still confirms");

  const uint8_t fetch[] = {0xe8, 0x84, 0x8f, 0x0b, 0x00, 0x83, 0xc4, 0x04};
  const uint8_t poll[] = {0x83, 0xec, 0x0c, 0x53, 0x55, 0x56, 0x33, 0xf6};
  const uint8_t rects[] = {0, 0, 0, 3, 32, 0, 36, 0, 192, 0, 0, 3, 32, 0, 36, 0};
  const uint8_t add[] = {0x56, 0x57, 0x83, 0xcf, 0xff, 0xb8, 0x02, 0x00};
  if (!hooks::Matches(0x4EA707, fetch, sizeof(fetch)) || !hooks::Matches(0x5C7490, poll, sizeof(poll)) ||
      !hooks::Matches(kRectTable, rects, sizeof(rects)) || !hooks::Matches(0x417580, add, sizeof(add))) {
    LOG("prompts: hint code is not the known one, icons left alone");
    return;
  }
  if (!hooks::Detour(reinterpret_cast<void*>(0x5C7490), reinterpret_cast<void*>(&Hook_Poll), reinterpret_cast<void**>(&g_poll),
                     "controls poll"))
    return;
  const int32_t to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&IconSheet) - (0x4EA707 + 5));
  hooks::Write(0x4EA708, &to, sizeof(to));
}

}  // namespace dw5::prompts
