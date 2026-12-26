// Picture size, shape and field of view.
//
// The game's options offer 640x480 to 1280x960. It asks two getters for the size; the places that set
// up the window and the device get ours. The row in its options goes through our list instead of its
// four sizes; the byte in the save keeps what it held, so the save still fits a game without this DLL.
// A change is made with the game's own complete reset (0x41A180), between two frames.
//
// The 3D picture has a fixed sideways angle, so a wide picture would lose height; widening the angle
// in proportion keeps the height and adds to the sides.
//
// The HUD is laid out on 512x448 and stretched over the picture; it is put back in proportion where
// the finished pieces are handed to Direct3D. Between the two its positions are 12-bit pixel numbers
// from -2048 to 2047, made for at most 1280x960: on a larger picture whatever slides in from the side
// comes out at the other side, and the sweep between two screens, which has a row for every line of
// the picture, writes over the game's own data. So the 2D layer always works at 1280x960, and the one
// function that reads the positions stretches them over the picture. Nothing the game has laid out
// before a change of size goes stale that way.
#include "game/display.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "core/probe.h"
#include "core/settings.h"
#include "game/hud_sites.inc"
#include "game/layout.h"
#include "game/minimap.h"
#include "game/wide_labels.h"
#include "game/live.h"
#include "game/site.h"
#include "gfx/device.h"
#include "gfx/ex_device.h"
#include "gfx/hdr.h"
#include "menu/battle.h"

namespace dw5::display {
namespace {

using settings::Page;
using settings::Type;

settings::Setting g_dpi{Page::kDisplay, "Display", "dpi_aware", "High-DPI awareness",
                        "Tells Windows that the game handles high-resolution screens itself, so that Windows does not enlarge "
                        "and blur its picture when display scaling is above 100%.",
                        Type::kToggle, 1, 0, 1, 1, nullptr, true};
settings::Setting g_size{Page::kDisplay, "Display", "resolution", "Resolution",
                         "Size of the picture the game renders. Native is your desktop's resolution, one rendered pixel for each "
                         "pixel of the screen. The same list is in the game's own Options, under Adjust Screen. Higher sizes cost "
                         "graphics card time. Applies at once.",
                         Type::kChoice, 0, 0, 0, 1};
settings::Setting g_borderless{Page::kDisplay, "Display", "borderless", "Borderless window",
                               "Removes the title bar and border while the game is set to a window. At native resolution this is "
                               "borderless full screen: it fills the display, and switching to another program is instant. No "
                               "effect in exclusive full screen. Applies at once.",
                               Type::kToggle, 1, 0, 1, 1};
settings::Setting g_wide{Page::kDisplay, "Display", "wide_view", "Widescreen field of view (Hor+)",
                         "On displays wider than 4:3 the camera keeps its original vertical field of view and shows more at the "
                         "sides. Off: the original horizontal angle, which cuts off the top and bottom. Applies at once.",
                         Type::kToggle, 1, 0, 1, 1};
settings::Setting g_hud{Page::kDisplay, "Display", "hud_fit", "HUD aspect ratio correction",
                        "Draws the HUD, menus, text, portraits and films in their original proportions on displays wider than "
                        "4:3, in place of stretching them. Backgrounds and panels still reach the edges of the picture. Applies at "
                        "once.",
                        Type::kToggle, 1, 0, 1, 1};
settings::Setting g_span{Page::kDisplay, "Display", "hud_span", "HUD anchoring",
                         "Where the battle HUD (gauges, map, morale, K.O. count) stands on a wide display. Screen edges uses the "
                         "whole width. On 21:9 and 32:9 displays a narrower frame keeps it closer to the middle of your view. "
                         "Applies at once.",
                         Type::kChoice, 0, 0, 3, 1, "Screen edges\0" "21:9 frame\0" "16:9 frame\0" "4:3 frame\0"};
settings::Setting g_fov{Page::kDisplay, "Display", "field_of_view", "Field of view",
                        "Multiplies the battle camera's field of view (the tangent of half its angle). 1.00 is the original; "
                        "higher values show more of the battlefield and make officers smaller. Menus and event scenes keep "
                        "theirs. Applies at once.",
                        Type::kFloat, 1, 0.8f, 1.6f, 0.05f, nullptr, false, nullptr, {0}, nullptr, "x%.2f"};

const engine::Site kWidth{0x4E7CB0, "E8 .. .. .. .. 0F B6 80 C2 00 00 00 85 C0 75 06 B8 80 02 00 00 C3", "display: width"};
const engine::Site kHeight{0x4E7D00, "E8 .. .. .. .. 0F B6 80 C2 00 00 00 85 C0 75 06 B8 E0 01 00 00 C3", "display: height"};
// The callers that set up the window and the device.
const engine::Site kWidthUsers[] = {{0x418C88, "E8 23 F0 0C 00 8B F8", "display: window width"},
                                    {0x41A18D, "E8 1E DB 0C 00 89 83 88 00 00 00", "display: device width"}};
const engine::Site kHeightUsers[] = {{0x418C8F, "E8 6C F0 0C 00 8B D8", "display: window height"},
                                     {0x41A198, "E8 63 DB 0C 00 8B CB", "display: device height"}};
// The game's complete reset with the size asked for anew, and the one for window / full screen.
const engine::Site kReset{0x41A180, "83 EC 10 53 56 8B 35 60 CC 99 00 8B D9 E8 1E DB", "display: reset"};
const engine::Site kSwitch{0x41A350, "83 EC 10 53 56 8B 35 60 CC 99 00 8B D9 57 8B 7B 3C", "display: window or full screen"};
// The resolution row of the game's options: a step to the side, the defaults, and its text.
const engine::Site kRowStep{0x5292D9, "E8 F2 EB FF FF", "display: resolution row"};
const engine::Site kRowDefault{0x52920A, "E8 C1 EB FF FF", "display: default resolution"};
const engine::Site kRowText{0x526F12, "8B 14 8D D4 0D 66 00", "display: resolution text"};
const engine::Site kProjection{0x5BD5F0, "55 8B EC 83 E4 F0 81 EC B4 00 00 00 DB 05 18 10 69 00", "display: projection"};
const engine::Site kSceneryAngle{0x5BC830, "8B 44 24 04 C1 E0 08 05 30 8F 89 00 D9 80 9C 00 00 00 D8 80 98 00 00 00",
                                 "display: scenery angle"};
const engine::Site kQuad{0x614CA0, "83 EC 20 8B 81 90 00 00 00 DB 40 20 33 D2", "display: HUD quads"};
const engine::Site kTriangle{0x614E90, "83 EC 18 8B 81 90 00 00 00 DB 40 20 33 D2", "display: HUD triangles"};
const engine::Site kLine{0x613A80, "53 55 56 8B F1 8B 86 A0 00 00 00 03 86 A4 00 00 00", "display: HUD lines"};
const engine::Site kPicture{0x614DB0, "83 EC 40 8B 81 90 00 00 00 DB 40 20 66 8B 54 24 4E", "display: whole pictures"};
const engine::Site kPortraitCall{0x41B8C2, "E8 E9 94 1F 00", "display: officer picture"};
const engine::Site kFilmCall{0x41C151, "E8 5A 8C 1F 00", "display: film"};

// The matrix from the camera's picture to pixels, for names, life bars and marks that stand over something.
const engine::Site kViewport{0x41B530, "83 EC 10 A1 18 10 69 00 8B 0D 1C 10 69 00 89 44 24 0C", "display: marks over units"};
const engine::Site kReader{0x417FA0, "55 8B EC 83 E4 F0 83 EC 44 53 56 8B F1 8B 86 00 01 00 00", "display: HUD positions"};
const engine::Site kPiece{0x5C3750, "8B 44 24 2C 85 C0 7C 04 89 44 24 24 8B 44 24 30", "display: HUD pieces"};
const engine::Site kSkills{0x561A20, "83 EC 2C A1 90 B9 6A 00 53 55 89 44 24 30 A1 54 D8 85 00", "display: Destiny Mode's skills"};
const engine::Site kClip{0x417AB0, "83 EC 10 8B 44 24 14 8B 54 24 18 8B 4C 24 1C 2B D0", "display: HUD clipping"};
constexpr uintptr_t kToInt = 0x6373B4;  // the compiler's float to integer
// The reader's conversions, all of a position.
constexpr uintptr_t kReadsX[] = {0x418046, 0x4181B1, 0x4183CD, 0x41856D, 0x41881D, 0x4189BD};
constexpr uintptr_t kReadsY[] = {0x418059, 0x41809C, 0x4181C4, 0x41820A, 0x4183DC, 0x418580,
                                 0x4185DB, 0x418636, 0x418689, 0x41882C, 0x4189D6, 0x418A5B};

constexpr float kOriginal = 4.0f / 3;
constexpr int kHudW = 1280, kHudH = 960;

struct App {
  uint8_t a[8];
  HWND window;           // +08
  uint8_t b[0xC];
  RECT outer, client;    // +18, +28
  DWORD style;           // +38
  int windowed;          // +3C
  uint8_t c[0x48];
  int width, height;     // +88, +8C
};
static_assert(offsetof(App, outer) == 0x18 && offsetof(App, style) == 0x38 && offsetof(App, width) == 0x88);
App& TheApp() { return *reinterpret_cast<App*>(0x690F90); }

bool g_live = false;  // the size is ours
bool g_resting = false;
bool g_window_kept = false;  // the reset going on is not to touch the window
// What the 2D layer's positions are multiplied by. Its size itself is read through the patched instructions.
float g_scale_x = 1, g_scale_y = 1;
int g_hud_width = kHudW, g_hud_height = kHudH;

// ---- size -----------------------------------------------------------------------------------

struct Size {
  int w = 0, h = 0;
  bool operator==(const Size& o) const { return w == o.w && h == o.h; }
  bool operator<(const Size& o) const { return w != o.w ? w < o.w : h < o.h; }
};
std::vector<Size> g_sizes;           // in the order of the setting; the first stands for the desktop
std::string g_names, g_words;        // "one\0two\0"
std::string g_row;                   // for the game's own row, 9 characters at most
const char* g_row_text = "";         // read by a patched instruction

Size Desktop(bool window) {
  if (window) return {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  DEVMODEW m{};  // the desktop's own, whatever full screen has made of it
  m.dmSize = sizeof(m);
  EnumDisplaySettingsW(nullptr, ENUM_REGISTRY_SETTINGS, &m);
  return {static_cast<int>(m.dmPelsWidth), static_cast<int>(m.dmPelsHeight)};
}

std::vector<Size> ScreenModes() {
  std::vector<Size> all;
  DEVMODEW m{};
  m.dmSize = sizeof(m);
  for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &m); ++i)
    if (m.dmBitsPerPel == 32) all.push_back({static_cast<int>(m.dmPelsWidth), static_cast<int>(m.dmPelsHeight)});
  std::sort(all.begin(), all.end());
  all.erase(std::unique(all.begin(), all.end()), all.end());
  return all;
}

// The usual sizes that the screen can show, no larger than the desktop: each works in a window and in
// full screen. extra is one more from the ini, for a window.
std::vector<Size> ListSizes(const std::vector<Size>& modes, Size desktop, Size extra) {
  static constexpr Size kUsual[] = {
      {640, 480},   {800, 600},   {1024, 768},  {1280, 960},  // the game's own
      {1280, 720},  {1280, 800},  {1440, 1080}, {1600, 900},  {1600, 1200}, {1680, 1050}, {1920, 1080}, {1920, 1200}, {1920, 1440},
      {2560, 1080}, {2560, 1440}, {2560, 1600}, {2880, 1620}, {3200, 1800}, {3440, 1440}, {3840, 1080}, {3840, 1600}, {3840, 2160},
      {5120, 1440}, {5120, 2160}, {5120, 2880}};
  std::vector<Size> list;
  for (const Size& s : kUsual)
    if (s.w <= desktop.w && s.h <= desktop.h && !(s == desktop) && std::find(modes.begin(), modes.end(), s) != modes.end()) list.push_back(s);
  if (extra.w >= 640 && extra.h >= 448 && extra.w <= desktop.w && extra.h <= desktop.h && !(extra == desktop)) list.push_back(extra);
  std::sort(list.begin(), list.end());
  list.erase(std::unique(list.begin(), list.end()), list.end());
  list.insert(list.begin(), desktop);
  return list;
}

void FillSetting() {
  char text[48] = {};
  Size extra;
  GetPrivateProfileStringA(g_size.section, g_size.key, "", text, sizeof(text), config::IniPath().c_str());
  if (std::sscanf(text, "%dx%d", &extra.w, &extra.h) != 2) extra = {};
  g_sizes = ListSizes(ScreenModes(), Desktop(false), extra);
  g_names.clear();
  g_words.clear();
  for (size_t i = 0; i < g_sizes.size(); ++i) {
    std::snprintf(text, sizeof(text), i ? "%d x %d" : "Native (%d x %d)", g_sizes[i].w, g_sizes[i].h);
    g_names.append(text, std::strlen(text) + 1);
    std::snprintf(text, sizeof(text), i ? "%dx%d" : "native", g_sizes[i].w, g_sizes[i].h);
    g_words.append(text, std::strlen(text) + 1);
  }
  g_size.choices = g_names.c_str();
  g_size.words = g_words.c_str();
  g_size.max = static_cast<float>(g_sizes.size() - 1);
}

// What the setting comes to in this mode. Full screen fails, and the game with it, for a size the screen lacks.
Size Wanted(bool window) {
  if (g_resting) return {640, 480};
  const Size desktop = Desktop(window);
  const size_t i = static_cast<size_t>(g_size.Int());
  if (!i || i >= g_sizes.size()) return desktop;
  const Size s = g_sizes[i];
  if (!window) {
    const std::vector<Size> modes = ScreenModes();
    if (std::find(modes.begin(), modes.end(), s) == modes.end()) return desktop;
  }
  return s;
}

int(__cdecl* Width_o)();
int(__cdecl* Height_o)();

bool Among(const engine::Site (&calls)[2], const void* back) {
  const auto at = reinterpret_cast<uintptr_t>(back) - 5;
  return at == calls[0].at || at == calls[1].at;
}
// The other callers move a piece away when its position would not fit into the 12 bits.
int __cdecl Hook_Width() { return Among(kWidthUsers, _ReturnAddress()) ? Wanted(TheApp().windowed != 0).w : g_hud_width; }
int __cdecl Hook_Height() { return Among(kHeightUsers, _ReturnAddress()) ? Wanted(TheApp().windowed != 0).h : g_hud_height; }

// ---- the 2D layer's own size ------------------------------------------------------------------

void ScaleHud(int w, int h) {
  g_scale_x = static_cast<float>(w) / g_hud_width;
  g_scale_y = static_cast<float>(h) / g_hud_height;
}

// In place of the compiler's conversion: st(0) to eax, the other registers kept.
__declspec(naked) void ToScreenX() {
  __asm {
    fmul dword ptr [g_scale_x]
    sub esp, 8
    fistp qword ptr [esp]
    pop eax
    pop edx
    ret
  }
}
__declspec(naked) void ToScreenY() {
  __asm {
    fmul dword ptr [g_scale_y]
    sub esp, 8
    fistp qword ptr [esp]
    pop eax
    pop edx
    ret
  }
}

// Most pieces are made here, on whole pixels of the layer's size. The packets have room for sixteenths.
void(__cdecl* Piece_o)(uint8_t*, int, int, int, int, int, int, int, int, int, int, int);
int16_t Packed(int unit, int size, int units) {
  return static_cast<int16_t>(std::lround((static_cast<float>(unit) * size / units - 2048) * 16));
}
void __cdecl Hook_Piece(uint8_t* out, int x, int y, int z, int w, int h, int u, int v, int tw, int th, int a, int b) {
  Piece_o(out, x, y, z, w, h, u, v, tw, th, a, b);
  const int16_t corners[4] = {Packed(x, g_hud_width, 512), Packed(y, g_hud_height, 448), Packed(x + w, g_hud_width, 512),
                              Packed(y + h, g_hud_height, 448)};
  std::memcpy(out + 0x28, corners, 4);
  std::memcpy(out + 0x38, corners + 2, 4);
}

bool IsCall(uintptr_t at, uintptr_t target) {
  uint8_t call[5] = {0xE8};
  const auto to = static_cast<int32_t>(target - (at + 5));
  std::memcpy(call + 1, &to, 4);
  return hooks::Matches(at, call, 5);
}

void PointCall(uintptr_t at, const void* target) {
  const auto to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(target) - (at + 5));
  hooks::Write(at + 1, &to, 4);
}

bool KnownOperands() {
  const uintptr_t w = 0x691018, h = 0x69101C;
  for (uint32_t at : kWidthOperands)
    if (!hooks::Matches(at, reinterpret_cast<const uint8_t*>(&w), 4)) return false;
  for (uint32_t at : kHeightOperands)
    if (!hooks::Matches(at, reinterpret_cast<const uint8_t*>(&h), 4)) return false;
  for (uintptr_t at : kReadsX)
    if (!IsCall(at, kToInt)) return false;
  for (uintptr_t at : kReadsY)
    if (!IsCall(at, kToInt)) return false;
  return true;
}

// Before the size itself is changed: false = the 2D layer cannot follow, the size stays the game's.
bool SetUpHud() {
  if (!engine::Check({&kReader, &kPiece}) || !KnownOperands()) return false;
  if (!engine::Hook(kPiece, reinterpret_cast<void*>(&Hook_Piece), reinterpret_cast<void**>(&Piece_o))) return false;
  const auto from_w = reinterpret_cast<uintptr_t>(&g_hud_width), from_h = reinterpret_cast<uintptr_t>(&g_hud_height);
  for (uint32_t at : kWidthOperands) hooks::Write(at, &from_w, 4);
  for (uint32_t at : kHeightOperands) hooks::Write(at, &from_h, 4);
  for (uintptr_t at : kReadsX) PointCall(at, reinterpret_cast<const void*>(&ToScreenX));
  for (uintptr_t at : kReadsY) PointCall(at, reinterpret_cast<const void*>(&ToScreenY));
  return true;
}

// ---- window ---------------------------------------------------------------------------------

DWORD g_stock_style = 0, g_stock_ex = 0;

// HDR has no exclusive full screen (ex::Adjust): the game believes it is full screen, but nobody gives the window the size of the screen.
bool OnlyLooksFull() { return !TheApp().windowed && device::Get() && device::Get() == ex::Device(); }

// The game centres its window for a style of its own; this one goes by the style in use.
void FitWindow() {
  App& app = TheApp();
  const bool full = OnlyLooksFull();
  if ((!app.windowed && !full) || !IsWindow(app.window)) return;
  const bool bare = g_borderless.On() || full;
  app.style = bare ? WS_POPUP | WS_VISIBLE | WS_SYSMENU : g_stock_style;  // bare: the game's own style for full screen
  const DWORD ex = bare ? 0 : g_stock_ex;
  SetWindowLongPtrW(app.window, GWL_STYLE, static_cast<LONG>(app.style | WS_VISIBLE));
  SetWindowLongPtrW(app.window, GWL_EXSTYLE, static_cast<LONG>(ex));
  RECT r{0, 0, app.width, app.height};
  AdjustWindowRectEx(&r, app.style, FALSE, ex);
  const int w = r.right - r.left, h = r.bottom - r.top;
  // A frame around a native picture is larger than the screen: keep its title bar in reach.
  SetWindowPos(app.window, nullptr, (GetSystemMetrics(SM_CXSCREEN) - w) / 2, std::max(0, (GetSystemMetrics(SM_CYSCREEN) - h) / 2), w,
               h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  GetWindowRect(app.window, &app.outer);
  GetClientRect(app.window, &app.client);
}

// ---- reset ----------------------------------------------------------------------------------

// The game's reset sets the window's style before and shows it in front, in its own size, afterwards.
constexpr uintptr_t kStyleCall = 0x41A1A5, kStyle = 0x418C10, kPlaceCall = 0x41A31B, kPlace = 0x418C80;
bool g_can_rest = false;

void __fastcall Style(App* app, void* edx) {
  if (!g_window_kept) reinterpret_cast<void(__fastcall*)(App*, void*)>(kStyle)(app, edx);
}
void __fastcall Place(App* app, void* edx) {
  if (!g_window_kept) reinterpret_cast<void(__fastcall*)(App*, void*)>(kPlace)(app, edx);
}

void SetUpRest() {
  if (!IsCall(kStyleCall, kStyle) || !IsCall(kPlaceCall, kPlace)) {
    LOG("display: the reset is not as known, no rest");
    return;
  }
  PointCall(kStyleCall, reinterpret_cast<const void*>(&Style));
  PointCall(kPlaceCall, reinterpret_cast<const void*>(&Place));
  g_can_rest = true;
}

int(__fastcall* Reset_o)(App*, void*);
int __fastcall Hook_Reset(App* app, void* edx) {
  const int ok = Reset_o(app, edx);
  ScaleHud(app->width, app->height);
  if (ok && !g_window_kept) FitWindow();
  LOG("display: reset to %dx%d, %s: %s", app->width, app->height, app->windowed ? "window" : "full screen", ok ? "ok" : "failed");
  return ok;
}

// It keeps the size it has, which full screen may not know.
int(__fastcall* Switch_o)(App*, void*);
int __fastcall Hook_Switch(App* app, void* edx) {
  const Size s = Wanted(!app->windowed);
  app->width = s.w;
  app->height = s.h;
  const int ok = Switch_o(app, edx);
  ScaleHud(app->width, app->height);
  if (ok) FitWindow();
  LOG("display: now %dx%d, %s: %s", app->width, app->height, app->windowed ? "window" : "full screen", ok ? "ok" : "failed");
  return ok;
}

int g_working = 0;  // the last size that did

void ResetNow() {
  App& app = TheApp();
  if (Hook_Reset(&app, nullptr)) {
    g_working = g_size.Int();
    return;
  }
  settings::Set(g_size, static_cast<float>(g_working));
  Hook_Reset(&app, nullptr);
}

// ---- the row in the game's options ------------------------------------------------------------

void ShowRow() {
  const char* word = settings::Nth(g_size.words, g_size.Int());
  g_row = g_size.On() && word ? word : "Native";
  g_row_text = g_row.c_str();
}

const auto MenuSound = reinterpret_cast<void(__cdecl*)(int, int)>(0x5C94E0);

int Stepped(int from, int count, bool forward) { return (from + (forward ? 1 : count - 1)) % count; }

// The row's own handler asked for a confirmation after every step, against sizes the screen cannot
// show. There are none in this list, so a step only names the size and the last one is applied.
void __cdecl RowStep(int forward) {
  MenuSound(0, 1);
  settings::Set(g_size, static_cast<float>(Stepped(g_size.Int(), static_cast<int>(g_sizes.size()), forward != 0)));
  settings::Save();
}

int __cdecl RowDefault(int, int) {
  settings::Set(g_size, g_size.def);
  settings::Save();
  return 1;  // kept
}

void SetUpRow() {
  if (!engine::Check({&kRowStep, &kRowDefault, &kRowText})) return;
  PointCall(kRowStep.at, reinterpret_cast<const void*>(&RowStep));
  PointCall(kRowDefault.at, reinterpret_cast<const void*>(&RowDefault));
  uint8_t load[7] = {0x8B, 0x15, 0, 0, 0, 0, 0x90};  // mov edx, [g_row_text]
  const auto from = reinterpret_cast<uintptr_t>(&g_row_text);
  std::memcpy(load + 2, &from, 4);
  engine::Patch(kRowText, 0, load, sizeof(load));
}

void SetUpSize() {
  if (!engine::Check({&kWidth, &kHeight, &kWidthUsers[0], &kWidthUsers[1], &kHeightUsers[0], &kHeightUsers[1], &kReset, &kSwitch}))
    return;
  App& app = TheApp();
  g_stock_style = app.style;
  g_stock_ex = IsWindow(app.window) ? static_cast<DWORD>(GetWindowLongPtrW(app.window, GWL_EXSTYLE)) : 0;
  if (!SetUpHud()) {
    LOG("display: the 2D layer cannot follow, size left alone");
    return;
  }
  // The hooks belong together: without the second reset a switch to full screen could ask for a size it lacks.
  if (!engine::Hook(kReset, reinterpret_cast<void*>(&Hook_Reset), reinterpret_cast<void**>(&Reset_o)) ||
      !engine::Hook(kSwitch, reinterpret_cast<void*>(&Hook_Switch), reinterpret_cast<void**>(&Switch_o)) ||
      !engine::Hook(kWidth, reinterpret_cast<void*>(&Hook_Width), reinterpret_cast<void**>(&Width_o)) ||
      !engine::Hook(kHeight, reinterpret_cast<void*>(&Hook_Height), reinterpret_cast<void**>(&Height_o)))
    return ScaleHud(app.width, app.height);
  g_live = true;
  SetUpRest();
  g_working = g_size.Int();
  const Size s = Wanted(app.windowed != 0);
  LOG("display: %dx%d in place of %dx%d, %s", s.w, s.h, app.width, app.height, app.windowed ? "window" : "full screen");
  app.width = s.w;
  app.height = s.h;
  ScaleHud(s.w, s.h);
  SetUpRow();
  // The window exists already, made for the size in the options.
  FitWindow();
}

// ---- view -----------------------------------------------------------------------------------

bool g_running = false;       // a battle, with its pause screens and scenes
bool g_half_picture = false;  // a camera of one half of the picture was used in this frame

// The factor on the tangent of half the sideways angle.
float Widening(int camera) {
  const App& app = TheApp();
  float k = 1;
  if (g_wide.On() && app.width > 0 && app.height > 0)
    k = std::max(1.0f, static_cast<float>(app.width) / app.height / kOriginal);
  // 3: officers' pictures in events, 4: menus. The figures of the camp, the encyclopedia and the officer editor stand before
  // camera 0 like a battle, but the setting is not for them.
  if (camera >= 0 && camera <= 2 && g_running) k *= g_fov.Float();
  return k;
}

float Widen(float angle, float k) { return 2 * std::atan(std::tan(angle / 2) * k); }

void(__cdecl* Projection_o)(int);
void __cdecl Hook_Projection(int camera) {
  if (camera == 1 || camera == 2) g_half_picture = true;
  const float k = Widening(camera);
  if (k == 1 || camera < 0 || camera > 5) return Projection_o(camera);
  constexpr float kRadians = 3.14159265f / 180;
  float* angle = reinterpret_cast<float*>(0x898F30 + camera * 0x100 + 0x98);  // degrees, and an addition to it
  const float kept[2] = {angle[0], angle[1]};
  angle[0] = Widen((kept[0] + kept[1]) * kRadians, k) / kRadians;
  angle[1] = 0;
  Projection_o(camera);
  angle[0] = kept[0];
  angle[1] = kept[1];
}

float(__cdecl* SceneryAngle_o)(int);
float __cdecl Hook_SceneryAngle(int camera) {
  const float a = SceneryAngle_o(camera), k = Widening(camera);
  return k == 1 ? a : Widen(a, k);
}

// ---- HUD ------------------------------------------------------------------------------------

struct Target {
  bool screen;
  int w, h;
};

Target Current(const uint8_t* renderer) {
  const auto* t = *reinterpret_cast<const uint8_t* const*>(renderer + 0x90);
  if (!t) return {};
  const int w = *reinterpret_cast<const int*>(t + 0x14), h = *reinterpret_cast<const int*>(t + 0x18);
  const App& app = TheApp();
  return {w == app.width && h == app.height && w > 0 && h > 0, w, h};
}

float Fit(const Target& t) {
  if (!g_hud.On()) return 1;
  return std::min(1.0f, kOriginal * t.h / t.w);
}

int Squeeze(int x, int w, float fit) {
  return static_cast<int>(std::lround(w * 0.5f + (x - w * 0.5f) * fit));
}

layout::Screen Wide(const Target& t) {
  constexpr float kWidest[] = {100, 21 / 9.0f, 16 / 9.0f, kOriginal};
  layout::Screen s = layout::MakeScreen(t.w, t.h, kWidest[std::clamp(g_span.Int(), 0, 3)]);
  s.turn = 4096 * g_scale_x;
  if (!g_hud.On()) s.fit = 1;
  return s;
}

layout::Battle g_battle;
layout::Bars g_bars;
bool g_fighting = false;        // a battle is going on
bool g_in_battle = false;       // and its HUD is that for one player

// The game works out where names and life bars go in pixels of the picture, but the 2D layer has a size of its
// own. Beside the 4:3 frame too: the layout later brings everything towards the middle by `fit`.
float*(__cdecl* Viewport_o)(int);
float* __cdecl Hook_Viewport(int camera) {
  float* m = Viewport_o(camera);
  const App& app = TheApp();
  if (app.width <= 0 || app.height <= 0) return m;
  const float x = Piece_o ? static_cast<float>(g_hud_width) / app.width : 1, y = Piece_o ? static_cast<float>(g_hud_height) / app.height : 1;
  m[0] *= x / Fit({true, app.width, app.height});
  m[12] *= x;
  m[5] *= y;
  m[13] *= y;
  return m;
}

// Destiny Mode's skills: eight cards of 112x186 units with labels of 88x28, all of them drawn, four within the
// 4:3 picture. The next one has its place beside it.
int g_skills = 0;  // frames since they were drawn, counted down
void(__cdecl* Skills_o)();
void __cdecl Hook_Skills() {
  g_skills = 2;
  Skills_o();
}
bool SkillCard(float wide, float high) {
  const auto is = [&](float w, float h) { return std::fabs(wide - w) < 1.1f && std::fabs(high - h) < 1.1f; };
  return is(112, 186) || is(88, 28);
}

layout::Side SideOf(const Target& t, const int* at, int n, float z) {
  if (g_skills && n == 4 && SkillCard((at[2] - at[0]) * 512.0f / t.w, (at[5] - at[1]) * 448.0f / t.h)) return layout::Side::kRow;
  if (!g_fighting) return layout::Side::kNone;
  int x0 = at[0], x1 = at[0], y0 = at[1], y1 = at[1];
  for (int i = 1; i < n; ++i) {
    x0 = std::min(x0, at[i * 2]), x1 = std::max(x1, at[i * 2]);
    y0 = std::min(y0, at[i * 2 + 1]), y1 = std::max(y1, at[i * 2 + 1]);
  }
  const float ux = 512.0f / t.w, uy = 448.0f / t.h, wide = (x1 - x0) * ux, high = (y1 - y0) * uy;
  // What stands over somebody has a depth of its own, while the layers of the HUD lie at the ends of the
  // range. Veils have one too, but they are large. Very wide: a small piece across the end of the 16 bits.
  if (z > 0.002f && z < 0.99999f && high <= 48.4f && (wide <= 160.4f || wide >= 700)) return layout::Side::kWorld;
  if (!g_in_battle) return layout::Side::kNone;
  g_battle.RoundMap(minimap::Round());
  const layout::Side side = g_battle.Of(x0 * ux, y0 * uy, x1 * ux, y1 * uy);
  // Speech boxes come apart at times, and it is not known when: the pieces that did not go with the others.
  static int told = 0;
  if (side == layout::Side::kNone && g_battle.Talking() && y0 * uy >= 255 && y1 * uy <= 395 && wide > 0 && x1 > 0 && x0 < t.w && told < 24) {
    ++told;
    LOG("speech box: a piece stays in the middle: %.1f,%.1f to %.1f,%.1f z %g", x0 * ux, y0 * uy, x1 * ux, y1 * uy, z);
  }
  return side;
}

// One piece for probe's dump: positions in the 512x448 layout, the texture's number, texture corners, colours.
void Report(const char* kind, const int* at, int n, const void* uv, const void* colours, float z, int in_reader) {
  const App& app = TheApp();
  const auto* reader = in_reader ? static_cast<const uint8_t*>(uv) - in_reader : nullptr;
  char text[400];
  int c = 0;
  for (int i = 0; i < n; ++i)
    c += std::snprintf(text + c, sizeof(text) - c, " %.1f,%.1f", at[i * 2] * 512.0f / app.width, at[i * 2 + 1] * 448.0f / app.height);
  if (uv)
    for (int i = 0; i < n; ++i)
      c += std::snprintf(text + c, sizeof(text) - c, " %.3f/%.3f", static_cast<const float*>(uv)[i * 2],
                         static_cast<const float*>(uv)[i * 2 + 1]);
  probe::Line("%s%s tex %X %X c %08X %08X z %g screen %d", kind, text, reader ? *reinterpret_cast<const uint32_t*>(reader) : 0,
              reader ? *reinterpret_cast<const uint32_t*>(reader + 4) : 0, static_cast<const uint32_t*>(colours)[0],
              static_cast<const uint32_t*>(colours)[n > 2 ? n - 1 : 0], z, Current(*reinterpret_cast<uint8_t**>(0x99CC60)).screen);
}

void(__fastcall* Quad_o)(uint8_t*, void*, const int*, void*, void*, float);
void __fastcall Hook_Quad(uint8_t* self, void* edx, const int* corners, void* uv, void* colours, float z) {
  if (probe::g_dumping) Report("quad", corners, 4, uv, colours, z, 0x164);
  const Target t = Current(self);
  if (!t.screen) return Quad_o(self, edx, corners, uv, colours, z);
  const auto* at = static_cast<const float*>(uv);
  const auto* c = static_cast<const uint32_t*>(colours);
  // The reader's own copy of the piece begins with the texture's number; 0 = plain.
  const auto* reader = static_cast<const uint8_t*>(uv) - 0x164;
  const bool textured = *reinterpret_cast<const uint64_t*>(reader) != 0;
  layout::Quad in, out[layout::kMost];
  for (int i = 0; i < 4; ++i)
    in.p[i] = {static_cast<float>(corners[i * 2]), static_cast<float>(corners[i * 2 + 1]), at[i * 2], at[i * 2 + 1], c[i]};
  const char* const widened = textured ? wide_labels::Widen(in, reinterpret_cast<const uint32_t*>(reader)[1]) : nullptr;
  if (widened) {
    static std::set<const char*> known;
    if (known.insert(widened).second) LOG("wide label: %s, at %.0f,%.0f, now %.0f wide", widened, in.p[0].x, in.p[0].y, in.p[1].x - in.p[0].x);
  }
  const bool wrapped = layout::Unwrap(in, Wide(t));
  if (Fit(t) == 1 && !widened && !wrapped) return Quad_o(self, edx, corners, uv, colours, z);
  const layout::Side side = SideOf(t, corners, 4, z);
  const float bar = side == layout::Side::kNone ? g_bars.Of(in, textured, Wide(t)) : -1;
  const int n = layout::Arrange(in, textured, Wide(t), side, out, bar);
  for (int k = 0; k < n; ++k) {
    int place[8];
    float part[8];
    uint32_t colour[4];
    for (int i = 0; i < 4; ++i) {
      place[i * 2] = static_cast<int>(std::lround(out[k].p[i].x));
      place[i * 2 + 1] = static_cast<int>(std::lround(out[k].p[i].y));
      part[i * 2] = out[k].p[i].u;
      part[i * 2 + 1] = out[k].p[i].v;
      colour[i] = out[k].p[i].c;
    }
    Quad_o(self, edx, place, part, colour, z);
  }
}

// False: not to be drawn.
bool Move(const uint8_t* renderer, const int* in, int* out, int n, float z = 1) {
  std::memcpy(out, in, sizeof(int) * 2 * n);
  const Target t = Current(renderer);
  if (!t.screen || Fit(t) == 1) return true;
  float x[4], y[4];
  for (int i = 0; i < n; ++i) x[i] = static_cast<float>(in[i * 2]), y[i] = static_cast<float>(in[i * 2 + 1]);
  if (!layout::Arrange(x, y, n, Wide(t), SideOf(t, in, n, z))) return false;
  for (int i = 0; i < n; ++i) out[i * 2] = static_cast<int>(std::lround(x[i]));
  return true;
}

void(__fastcall* Triangle_o)(uint8_t*, void*, const int*, void*, void*, float);
void __fastcall Hook_Triangle(uint8_t* self, void* edx, const int* corners, void* uv, void* colours, float z) {
  if (probe::g_dumping) Report("tri", corners, 3, uv, colours, z, 0x1AC);
  int ours[6];
  if (Move(self, corners, ours, 3, z)) Triangle_o(self, edx, ours, uv, colours, z);
}

void(__fastcall* Line_o)(uint8_t*, void*, int, int, int, int, uint32_t, float);
void __fastcall Hook_Line(uint8_t* self, void* edx, int x0, int y0, int x1, int y1, uint32_t colour, float z) {
  const int in[4] = {x0, y0, x1, y1};
  if (probe::g_dumping) Report("line", in, 2, nullptr, &colour, z, 0);
  int p[4];
  if (Move(self, in, p, 2, z)) Line_o(self, edx, p[0], p[1], p[2], p[3], colour, z);
}

void OnPresent(IDirect3DDevice9*) {
  g_running = battle::Running();
  g_battle.NewFrame();
  if (g_skills) --g_skills;
  g_fighting = battle::InProgress();
  g_in_battle = !g_half_picture && g_fighting;
  g_half_picture = false;
}

// Clip rectangles, in pixels of the picture.
void(__fastcall* Clip_o)(uint8_t*, void*, int, int, int, int);
void __fastcall Hook_Clip(uint8_t* self, void* edx, int x0, int x1, int y0, int y1) {
  if (probe::g_dumping) probe::Line("clip %d %d %d %d", x0, x1, y0, y1);
  const Target t = Current(*reinterpret_cast<uint8_t**>(0x99CC60));
  const float fit = t.screen ? Fit(t) : 1;
  if (fit != 1) {
    if (x0 > 1) x0 = Squeeze(x0, t.w, fit);
    if (x1 < t.w - 1) x1 = Squeeze(x1, t.w, fit);
  }
  Clip_o(self, edx, x0, x1, y0, y1);
}

// Copies of whole pictures. Two of them belong to the layout of the HUD.
void(__fastcall* Picture_o)(uint8_t*, void*, const int*, const float*, uint32_t, float);
void __fastcall Hook_Picture(uint8_t* self, void* edx, const int* rect, const float* uv, uint32_t colour, float z) {
  const auto call = reinterpret_cast<uintptr_t>(_ReturnAddress()) - 5;
  if (probe::g_dumping)
    probe::Line("pic %06X %d %d %d %d uv %.3f %.3f %.3f %.3f %08X z %g target %d", static_cast<unsigned>(call), rect[0], rect[1],
                rect[2], rect[3], uv[0], uv[1], uv[2], uv[3], colour, z, Current(self).screen);
  if (call == kPortraitCall.at || call == kFilmCall.at) {
    const Target t = Current(self);
    const float fit = t.screen ? Fit(t) : 1;
    if (fit != 1) {
      const int r[4] = {Squeeze(rect[0], t.w, fit), rect[1], Squeeze(rect[2], t.w, fit), rect[3]};
      float part[4] = {uv[0], uv[1], uv[2], uv[3]};
      if (call == kPortraitCall.at) {  // drawn in the shape of the screen: show its middle, unstretched
        const float middle = (uv[0] + uv[2]) / 2, half = (uv[2] - uv[0]) / 2 * fit;
        part[0] = middle - half;
        part[2] = middle + half;
      }
      return Picture_o(self, edx, r, part, colour, z);
    }
  }
  Picture_o(self, edx, rect, uv, colour, z);
}

void SetUpView() {
  if (engine::Check({&kProjection, &kSceneryAngle})) {
    if (engine::Check(kViewport)) engine::Hook(kViewport, reinterpret_cast<void*>(&Hook_Viewport), reinterpret_cast<void**>(&Viewport_o));
    engine::Hook(kSceneryAngle, reinterpret_cast<void*>(&Hook_SceneryAngle), reinterpret_cast<void**>(&SceneryAngle_o));
    engine::Hook(kProjection, reinterpret_cast<void*>(&Hook_Projection), reinterpret_cast<void**>(&Projection_o));
  }
  if (engine::Check({&kQuad, &kTriangle, &kLine, &kPicture, &kPortraitCall, &kFilmCall, &kClip})) {
    engine::Hook(kQuad, reinterpret_cast<void*>(&Hook_Quad), reinterpret_cast<void**>(&Quad_o));
    engine::Hook(kTriangle, reinterpret_cast<void*>(&Hook_Triangle), reinterpret_cast<void**>(&Triangle_o));
    engine::Hook(kLine, reinterpret_cast<void*>(&Hook_Line), reinterpret_cast<void**>(&Line_o));
    engine::Hook(kClip, reinterpret_cast<void*>(&Hook_Clip), reinterpret_cast<void**>(&Clip_o));
    engine::Hook(kPicture, reinterpret_cast<void*>(&Hook_Picture), reinterpret_cast<void**>(&Picture_o));
    if (engine::Check(kSkills)) engine::Hook(kSkills, reinterpret_cast<void*>(&Hook_Skills), reinterpret_cast<void**>(&Skills_o));
  }
}

}  // namespace

int HudWidth() { return Piece_o ? g_hud_width : TheApp().width; }

// Only on the 9Ex device (HDR): there the game's textures outlast a reset, and only that one can be tried out unseen.
void Rest(bool on) {
  if (on == g_resting) return;
  char off[4];
  if (on && (!g_live || !g_can_rest || !device::Get() || device::Get() != ex::Device() || GetEnvironmentVariableA("DW5_NO_REST", off, sizeof(off)))) {
    LOG("display: no rest");
    return;
  }
  g_resting = on;
  g_window_kept = true;
  // Going to rest may fail half way; waking makes everything anew in any case.
  if (on) Hook_Reset(&TheApp(), nullptr), hdr::Rest();
  else ResetNow();
  g_window_kept = false;
}

bool Resting() { return g_resting; }

void Reset() {
  if (g_live) live::Later(&ResetNow);
}

void AtLoad() {
  settings::Register(g_dpi);
  if (!g_dpi.On()) return;
  // Per monitor, version 2 (Windows 10); the plain one before that.
  const HMODULE user = GetModuleHandleW(L"user32.dll");
  const auto set = user ? reinterpret_cast<BOOL(WINAPI*)(HANDLE)>(GetProcAddress(user, "SetProcessDpiAwarenessContext")) : nullptr;
  const bool ok = (set && set(reinterpret_cast<HANDLE>(-4))) || SetProcessDPIAware();
  LOG("display: Windows scaling %s", ok ? "ignored" : "could not be switched off");
}

void Install() {
  FillSetting();
  g_span.words = "edges\0" "21:9\0" "16:9\0" "4:3\0";
  g_size.changed = [](const settings::Setting&) {
    ShowRow();
    Reset();
  };
  g_borderless.changed = [](const settings::Setting&) {
    if (g_live) live::Later(&FitWindow);
  };
  for (settings::Setting* s : {&g_size, &g_borderless, &g_wide, &g_hud, &g_span, &g_fov}) settings::Register(*s);
  ShowRow();
  // Any of the game's code tells whether this is the game at all.
  if (!engine::Check(kWidth)) return;
  SetUpSize();
  SetUpView();
  static const device::Client client{.name = "display", .order = 1, .created = [](IDirect3DDevice9*, const D3DPRESENT_PARAMETERS&) {
                                       if (g_live && OnlyLooksFull()) FitWindow();
                                     }, .present = &OnPresent};
  device::Add(client);
}

}  // namespace dw5::display
