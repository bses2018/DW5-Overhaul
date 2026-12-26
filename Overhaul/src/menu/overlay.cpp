#include "menu/overlay.h"

#include <windows.h>

#include <imgui.h>
#include <imgui_internal.h>  // NavInitWindow, NavMoveRequestCancel, GetKeyData, ImGuiWindow
#include <imgui_impl_dx9.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/log.h"
#include "core/settings.h"
#include "game/live.h"
#include "gfx/device.h"
#include "gfx/prompts.h"
#include "input/gamepad.h"
#include "input/input_filter.h"
#include "menu/battle.h"
#include "menu/options.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

// Everything here runs on the game's thread: Present, and the messages it pumps.
namespace dw5::overlay {
namespace {

using options::Group;
using options::Position;
using prompts::Style;
using settings::Page;
using settings::Setting;
using settings::Type;

constexpr int kPageCount = static_cast<int>(Page::kCount);
constexpr const char* kPageNames[kPageCount] = {"Display", "Graphics", "Controls", "Game"};
constexpr float kFontSize = 19.0f;  // at 1080p; everything scales with the back buffer
constexpr DWORD kSlideMs = 150, kDropMs = 180, kToastMs = 8000, kSaveMs = 500, kConfirmMs = 3000, kBannerMs = 10000;
constexpr int kPreviewFrames = 3;  // how long the held game runs after a change

bool g_init = false, g_open = false;
HWND g_hwnd = nullptr;
WNDPROC g_wndproc = nullptr;
float g_scale = 0;
float g_mouse_sx = 1, g_mouse_sy = 1;  // back buffer size / client size
ImFont* g_title_font = nullptr;        // flared capitals for the title; null: the body font
ImFont* g_entry_font = nullptr;        // the serif of the game's own menu entries

std::string g_toast;
DWORD g_toast_start = 0;
DWORD g_banner_age = kBannerMs, g_banner_tick = 0;  // the banner at the start of the game

uint32_t g_prev[gamepad::kMaxPads] = {};
int g_connected = -1;  // bit per pad; -1 = not looked yet
bool g_f10 = false, g_esc = false;  // pressed since the last look
bool g_swap = false;                // the east button confirms (cross_confirm off)

// Navigation.
bool g_just_opened = false;  // focus the window and its first item on the next frame
bool g_nav_init = false;     // focus the first item of the page just switched to
bool g_back_closes = false;  // no list open and nothing being edited at the end of the last frame
bool g_mouse_used = false;   // since opening
POINT g_open_cursor = {};
DWORD g_open_tick = 0;
int g_page = -1, g_page_request = -1;
bool g_scroll_reset = false;
bool g_reset_request = false;  // the focused setting goes back to its default
DWORD g_page_reset_tick = 0;   // the page's reset button was pressed once

bool g_side = false;              // this frame: side bar
const Setting* g_look = nullptr;  // focused (or hovered) setting
bool g_hovered = false;           // that one is under the mouse
const char* g_look_text = nullptr;  // help of an item that is no setting
float g_row_top = -1;
bool g_focus_valid = false;
ImRect g_focus_bb, g_focus_clip;
const Setting* g_lit = nullptr;  // the focused setting of the last frame: its name is lit up

std::map<const Setting*, float> g_started_with;  // to tell whether a restart is due
bool g_unsaved = false;
DWORD g_change_tick = 0;
int g_preview = 0;  // frames the held game still has to run

IDirect3DTexture9* g_picture = nullptr;  // the game's finished picture while it is held
UINT g_picture_w = 0, g_picture_h = 0;

// Colours of DW5's own menus, taken from pictures of them: a clouded sky behind the title, bare
// ground below it, parchment boxes in a bronze frame, gold plates, pale lines that fade out, an amber
// glow behind the selected entry and a red frame around a selected field.
constexpr uint32_t kCloud = 0x8F8C78, kCloudHi = 0xC2C0AE, kCloudLow = 0x625E4C, kGround = 0x5D4F43, kGroundLow = 0x2F2721;
constexpr uint32_t kParchment = 0xC9B59E, kParchmentHi = 0xDCCBB4, kFrame = 0x7D4823, kFrameHi = 0xB9885F;
constexpr uint32_t kPlate = 0xF2D08A, kPlateHi = 0xFBE6B6, kPlateLow = 0xB79A62, kPlateEdge = 0x2A2622;
constexpr uint32_t kInk = 0x20160D, kSoftInk = 0x6A4526, kEntry = 0xC6C2BA, kCream = 0xFFF6DC, kDim = 0xB8AFA2, kLine = 0xE4DFD4;
constexpr uint32_t kAmber = 0xE0A92E, kGold = 0xF3D47E, kSelect = 0xD9593A, kAlert = 0xA3290F, kGauge = 0x2F7F78, kGaugeHi = 0x7FC4B8;

ImU32 Col(uint32_t rgb, int a = 255) { return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, a); }
ImVec4 V(uint32_t rgb, float a = 1.0f) {
  return ImVec4(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a);
}
bool Since(DWORD tick, DWORD ms) { return GetTickCount() - tick < ms; }

// ---- pages ---------------------------------------------------------------------
const std::vector<Group>& GroupsHere() { return options::Groups(static_cast<Page>(g_page)); }

std::vector<int> Pages() {  // those with something on them
  std::vector<int> v;
  for (int i = 0; i < kPageCount; ++i)
    for (const Setting* s : settings::All())
      if (static_cast<int>(s->page) == i) {
        v.push_back(i);
        break;
      }
  return v;
}

int Neighbour(int step) {
  const std::vector<int> v = Pages();
  const auto at = std::find(v.begin(), v.end(), g_page);
  if (v.empty()) return -1;
  const int n = static_cast<int>(v.size()), i = at == v.end() ? 0 : static_cast<int>(at - v.begin());
  return v[(i + step + n) % n];
}

bool RestartDue(const Setting& s) {
  const auto it = g_started_with.find(&s);
  return s.restart && it != g_started_with.end() && it->second != s.Float();
}

void Change(Setting& s, float v) {
  const float before = s.Float();
  settings::Set(s, v);
  if (s.Float() == before) return;
  g_unsaved = true;
  g_change_tick = GetTickCount();
  g_preview = kPreviewFrames;
}

void SaveNow() {
  if (!g_unsaved) return;
  g_unsaved = false;
  settings::Save();
}

void SetOpen(bool open) {
  if (g_open == open) return;
  g_open = open;
  input::SetBlocked(open);
  ImGuiIO& io = ImGui::GetIO();
  io.ClearInputKeys();
  io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
  if (open) {
    g_just_opened = true;
    g_mouse_used = false;
    g_back_closes = false;
    g_open_tick = GetTickCount();
    g_page_reset_tick = 0;
    g_toast.clear();  // the menu says it all
    g_banner_age = kBannerMs;
    GetCursorPos(&g_open_cursor);
    for (int i = 0; i < gamepad::kMaxPads; ++i) gamepad::Rumble(i, 0, 0, 0);
  } else {
    SaveNow();
  }
  LOG("menu: %s", open ? "opened" : "closed");
}

// ---- window and controls -------------------------------------------------------
LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  const bool first = !(lp & (1 << 30));
  // F10 is Windows' menu-bar key: passed on, it would stop the game in a modal loop.
  if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYUP) && wp == VK_F10) {
    g_f10 |= (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && first;
    return 0;
  }
  if (g_open) {
    const bool mouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
    if (msg == WM_KEYDOWN) {
      prompts::KeyboardUsed();
      g_esc |= wp == VK_ESCAPE && first;
    }
    LPARAM at = lp;
    if (mouse && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL)
      at = MAKELPARAM(static_cast<WORD>(std::lround(static_cast<short>(LOWORD(lp)) * g_mouse_sx)),
                      static_cast<WORD>(std::lround(static_cast<short>(HIWORD(lp)) * g_mouse_sy)));
    if (!mouse || GetForegroundWindow() == h) ImGui_ImplWin32_WndProcHandler(h, msg, wp, at);
    if (mouse || msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR) return 0;  // Alt+F4 and the like still work
  }
  return IsWindowUnicode(h) ? CallWindowProcW(g_wndproc, h, msg, wp, lp) : CallWindowProcA(g_wndproc, h, msg, wp, lp);
}

// Reads the pads themselves, so button numbers changed in the ini make no difference here.
void PollPads() {
  uint32_t buttons = 0, pressed = 0;
  float lx = 0, ly = 0;
  int connected = 0;
  bool chord = false;
  for (int i = 0; i < gamepad::kMaxPads; ++i) {
    gamepad::State s;
    gamepad::Get(i, &s);
    const uint32_t now = s.connected ? s.buttons : 0, went = now & ~g_prev[i];
    g_prev[i] = now;
    if (!s.connected) continue;
    connected |= 1 << i;
    if (g_connected >= 0 && !(g_connected & (1 << i)) && s.name[0]) Toast("Controller %d connected: %s", i + 1, s.name);
    constexpr uint32_t kSticks = gamepad::kLS | gamepad::kRS;
    chord |= (now & kSticks) == kSticks && (went & kSticks);
    buttons |= now;
    pressed |= went;
    if (std::fabs(s.lx) > std::fabs(lx)) lx = s.lx;
    if (std::fabs(s.ly) > std::fabs(ly)) ly = s.ly;
  }
  if (g_connected > 0)
    for (int i = 0; i < gamepad::kMaxPads; ++i)
      if ((g_connected & ~connected) & (1 << i)) Toast("Controller %d disconnected", i + 1);
  g_connected = connected;

  const bool toggle = chord || g_f10, esc = g_esc;
  g_f10 = g_esc = false;
  if (!g_open) {
    if (toggle) SetOpen(true);
    return;
  }
  // Confirm and back as in the game's menus. Changed only with both buttons up, or the press
  // that changes the setting would turn into "back".
  if (!(buttons & (gamepad::kA | gamepad::kB))) g_swap = !config::Get().cross_confirm;
  const uint32_t confirm = g_swap ? gamepad::kB : gamepad::kA, back = g_swap ? gamepad::kA : gamepad::kB;
  if (toggle || (pressed & gamepad::kStart) || (g_back_closes && ((pressed & back) || esc))) {
    SetOpen(false);
    return;
  }
  if (g_back_closes) {
    if (pressed & gamepad::kLB) g_page_request = Neighbour(-1);
    if (pressed & gamepad::kRB) g_page_request = Neighbour(1);
    if (pressed & gamepad::kX) g_reset_request = true;
  }
  ImGuiIO& io = ImGui::GetIO();
  const auto key = [&](ImGuiKey k, uint32_t bit) { io.AddKeyEvent(k, (buttons & bit) != 0); };
  key(ImGuiKey_GamepadDpadUp, gamepad::kUp);
  key(ImGuiKey_GamepadDpadDown, gamepad::kDown);
  key(ImGuiKey_GamepadDpadLeft, gamepad::kLeft);
  key(ImGuiKey_GamepadDpadRight, gamepad::kRight);
  key(ImGuiKey_GamepadFaceDown, confirm);
  key(ImGuiKey_GamepadFaceRight, back);
  const auto axis = [&](ImGuiKey k, float v) { io.AddKeyAnalogEvent(k, v > 0.4f, std::max(0.f, v)); };
  axis(ImGuiKey_GamepadLStickUp, -ly);
  axis(ImGuiKey_GamepadLStickDown, ly);
  axis(ImGuiKey_GamepadLStickLeft, -lx);
  axis(ImGuiKey_GamepadLStickRight, lx);
}

// ---- look ------------------------------------------------------------------------
void ApplyStyle(float scale) {
  ImGuiStyle& s = ImGui::GetStyle();
  s = ImGuiStyle();
  ImGui::StyleColorsDark(&s);
  s.FontSizeBase = kFontSize;
  s.WindowRounding = s.ChildRounding = s.PopupRounding = 0;
  s.FrameRounding = s.GrabRounding = s.ScrollbarRounding = 1;
  s.WindowBorderSize = 0;
  s.WindowPadding = ImVec2(22, 14);
  s.FramePadding = ImVec2(10, 4);
  s.ItemSpacing = ImVec2(10, 9);
  s.GrabMinSize = 10;
  s.ScrollbarSize = 11;
  s.ScaleAllSizes(scale);
  s.PopupBorderSize = s.FrameBorderSize = std::max(1.f, std::round(1.5f * scale));  // scaled down it would be cut to 0
  s.FontScaleMain = scale;
  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = V(kCream);
  c[ImGuiCol_TextDisabled] = V(kDim);
  c[ImGuiCol_WindowBg] = V(0, 0);  // the panel is drawn behind it
  c[ImGuiCol_ChildBg] = V(0, 0);
  c[ImGuiCol_PopupBg] = V(kParchment, 0.99f);
  c[ImGuiCol_Border] = V(kFrame);
  c[ImGuiCol_FrameBg] = V(kParchment);
  c[ImGuiCol_FrameBgHovered] = V(kParchmentHi);
  c[ImGuiCol_FrameBgActive] = V(kParchmentHi);
  c[ImGuiCol_CheckMark] = V(kInk);
  c[ImGuiCol_CheckboxSelectedBg] = V(kPlate);
  c[ImGuiCol_Button] = V(kPlate, 0.92f);
  c[ImGuiCol_ButtonHovered] = V(kPlateHi);
  c[ImGuiCol_ButtonActive] = V(kPlateHi);
  c[ImGuiCol_HeaderHovered] = c[ImGuiCol_HeaderActive] = V(kPlateHi);
  c[ImGuiCol_Header] = V(kPlate);
  c[ImGuiCol_ScrollbarBg] = V(0, 0.3f);
  c[ImGuiCol_ScrollbarGrab] = V(0x9C8420);
  c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_ScrollbarGrabActive] = V(0xC9AC32);
  c[ImGuiCol_NavCursor] = V(kSelect);
}

// Two pictures made here, at any size soft enough to be stretched: bare ground, and clouds with a
// swirl of smoke. In managed memory, so a reset leaves them alone.
IDirect3DTexture9 *g_ground = nullptr, *g_clouds = nullptr;

float Grain(int x, int y, uint32_t seed) {
  uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}

float Smooth(float x, float y, uint32_t seed) {
  const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
  float fx = x - ix, fy = y - iy;
  fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
  const float a = Grain(ix, iy, seed), b = Grain(ix + 1, iy, seed), c = Grain(ix, iy + 1, seed), d = Grain(ix + 1, iy + 1, seed);
  return a + (b - a) * fx + (c - a + (a - b - c + d) * fx) * fy;
}

float Layers(float x, float y, int n, uint32_t seed) {  // 0..1, about 0.5
  float sum = 0, weight = 0.5f, all = 0;
  for (int i = 0; i < n; ++i, x *= 2, y *= 2, weight *= 0.55f) sum += Smooth(x, y, seed + i) * weight, all += weight;
  return sum / all;
}

struct Rgb {
  float r, g, b;
};
Rgb Light(uint32_t c) { return {static_cast<float>(c >> 16 & 255), static_cast<float>(c >> 8 & 255), static_cast<float>(c & 255)}; }
Rgb Mix(Rgb a, Rgb b, float t) {
  t = std::clamp(t, 0.f, 1.f);
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

template <typename F>
IDirect3DTexture9* Paint(IDirect3DDevice9* dev, int w, int h, F colour) {
  IDirect3DTexture9* t = nullptr;
  D3DLOCKED_RECT r;
  if (FAILED(dev->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr))) return nullptr;
  if (FAILED(t->LockRect(0, &r, nullptr, 0))) {
    t->Release();
    return nullptr;
  }
  for (int y = 0; y < h; ++y) {
    auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(r.pBits) + y * r.Pitch);
    for (int x = 0; x < w; ++x) {
      const Rgb c = colour(static_cast<float>(x) / w, static_cast<float>(y) / h);
      const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.f, 255.f)); };
      row[x] = 0xFF000000 | byte(c.r) << 16 | byte(c.g) << 8 | byte(c.b);
    }
  }
  t->UnlockRect(0);
  return t;
}

void DropBackdrops() {
  for (IDirect3DTexture9** t : {&g_ground, &g_clouds}) {
    if (*t) (*t)->Release();
    *t = nullptr;
  }
}

void MakeBackdrops(IDirect3DDevice9* dev) {
  DropBackdrops();
  g_ground = Paint(dev, 384, 768, [](float x, float y) {
    // Streaks along the ground, finer towards the horizon at the top.
    const float depth = 0.35f + y, streak = Layers(x * 5 / depth, y * 34 / depth, 4, 7), pebble = Grain(static_cast<int>(x * 384), static_cast<int>(y * 768), 3);
    const Rgb c = Mix(Light(kGround), Light(kGroundLow), 0.12f + 0.62f * y);
    const float k = 0.62f + 0.72f * streak + 0.09f * (pebble - 0.5f);
    return Rgb{c.r * k, c.g * k, c.b * k};
  });
  g_clouds = Paint(dev, 768, 144, [](float x, float y) {
    const float puff = Layers(x * 5 + Layers(x * 3, y * 2, 2, 40), y * 3, 5, 21);
    Rgb c = Mix(Light(kCloudLow), Light(kCloudHi), (puff - 0.22f) * 1.75f);
    // The swirl behind the title's first letter: an inkbrush spiral that thins out.
    const float dx = (x - 0.085f) * 5.33f, dy = y - 0.52f, far_ = std::sqrt(dx * dx + dy * dy), turn = std::atan2(dy, dx);
    float arm = std::fmod(far_ * 5.2f - turn / 6.2831853f + 8, 1.f);
    arm = std::fabs(arm - 0.5f) * 2;
    const float ink = std::clamp((arm - 0.4f) * 2.6f, 0.f, 1.f) * std::clamp(1.25f - far_ * 2.3f, 0.f, 1.f);
    c = Mix(c, Light(0x4C4839), ink * 0.8f);
    return Mix(c, Light(kCloud), 0.25f + 0.2f * y);
  });
}

ImTextureRef Picture(IDirect3DTexture9* t) { return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(t))); }

// A pale line that fades out to the right, as under the game's titles and entries.
void Hairline(ImDrawList* dl, float x0, float x1, float y, int alpha) {
  y = std::floor(y);
  const float h = std::max(1.f, std::round(g_scale)), m = std::floor(x0 + (x1 - x0) * 0.55f);
  dl->AddRectFilled(ImVec2(x0, y), ImVec2(m, y + h), Col(kLine, alpha));
  dl->AddRectFilledMultiColor(ImVec2(m, y), ImVec2(x1, y + h), Col(kLine, alpha), Col(kLine, 0), Col(kLine, 0), Col(kLine, alpha));
}

void Rule(int alpha = 150) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  Hairline(ImGui::GetWindowDrawList(), p.x, p.x + w, p.y, alpha);
  ImGui::Dummy(ImVec2(w, std::max(1.f, std::round(g_scale))));
}

// Parchment in a bronze frame with a light line inside it.
void Parchment(ImDrawList* dl, ImVec2 a, ImVec2 b) {
  const float t = std::max(1.f, std::round(2 * g_scale));
  dl->AddRectFilled(ImVec2(a.x + 2 * t, a.y + 2 * t), ImVec2(b.x + 1.5f * t, b.y + 1.5f * t), Col(0, 70));
  dl->AddRectFilledMultiColor(a, b, Col(kParchmentHi, 250), Col(kParchment, 250), Col(kParchment, 250), Col(kParchmentHi, 250));
  dl->AddRect(a, b, Col(kFrame), 0, t);
  dl->AddRect(ImVec2(a.x + t, a.y + t), ImVec2(b.x - t, b.y - t), Col(kFrameHi, 200), 0, std::max(1.f, t * 0.5f));
}

// A quad with a left and a right colour, its top edge moved to the right by slant.
void Slanted(ImDrawList* dl, ImVec2 a, ImVec2 b, float slant, ImU32 left, ImU32 right) {
  const ImVec2 uv = dl->_Data->TexUvWhitePixel;
  dl->PrimReserve(6, 4);
  const auto i = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
  for (const int n : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx(static_cast<ImDrawIdx>(i + n));
  dl->PrimWriteVtx(ImVec2(a.x + slant, a.y), uv, left);
  dl->PrimWriteVtx(ImVec2(b.x + slant, a.y), uv, right);
  dl->PrimWriteVtx(b, uv, right);
  dl->PrimWriteVtx(ImVec2(a.x, b.y), uv, left);
}

// One of the game's plates: gold when chosen, otherwise dull metal. Dark lower edge.
void Plate(ImDrawList* dl, ImVec2 a, ImVec2 b, bool here, bool hovered) {
  const float slant = (b.y - a.y) * 0.3f, edge = std::max(2.f, std::round(3 * g_scale)), y = b.y - edge;
  const float at_edge = slant * edge / (b.y - a.y);
  Slanted(dl, ImVec2(a.x, y), ImVec2(b.x - slant, b.y), at_edge, Col(kPlateEdge), Col(kPlateEdge, 190));
  const ImU32 l = here ? Col(kPlate) : hovered ? Col(kPlateLow) : Col(0x8C7D68, 235), r = here ? Col(kPlateHi) : hovered ? Col(kPlate) : Col(0x6B5E50, 215);
  Slanted(dl, ImVec2(a.x + at_edge, a.y), ImVec2(b.x - slant + at_edge, y), slant - at_edge, l, r);
  const float t = std::max(1.f, std::round(g_scale));
  dl->AddRectFilled(ImVec2(a.x + slant, a.y), ImVec2(b.x, a.y + t), Col(0xFFF6DA, here ? 230 : 90));
}

void Ring(ImDrawList* dl, ImFont* f, float size, ImVec2 p, const char* text, ImU32 col, float r, float wrap = 0) {
  for (int i = 0; i < 8; ++i) {
    const float t = i * 0.785398f;
    dl->AddText(f, size, ImVec2(p.x + std::cos(t) * r, p.y + std::sin(t) * r), col, text, nullptr, wrap);
  }
}

// A menu entry: grey serif letters in a dark outline, cream on an amber glow when selected.
void Entry(const char* text, bool lit, float wrap) {
  ImGui::PushFont(g_entry_font, kFontSize * 1.08f);
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float base = ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset;
  Ring(ImGui::GetWindowDrawList(), ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x, p.y + base), text, Col(lit ? 0x3A2204 : 0x1D1813, 215),
       std::max(1.f, 1.5f * g_scale), wrap);
  ImGui::PushStyleColor(ImGuiCol_Text, V(lit ? kCream : kEntry));
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
  ImGui::TextUnformatted(text);
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

float g_strip_y = 0;  // top of the key hints: the dark strip reaches from there to the bottom

void DrawPanel(ImDrawList* dl, ImVec2 a, ImVec2 b, Position where, float band_h) {
  const float s = g_scale, band = a.y + band_h;
  if (g_ground) dl->AddImage(Picture(g_ground), ImVec2(a.x, band), b, ImVec2(0, 0), ImVec2(1, 1), Col(0xFFFFFF, 250));
  else dl->AddRectFilledMultiColor(ImVec2(a.x, band), b, Col(kGround, 250), Col(kGround, 250), Col(kGroundLow, 250), Col(kGroundLow, 250));
  if (g_clouds) dl->AddImage(Picture(g_clouds), a, ImVec2(b.x, band));
  else dl->AddRectFilledMultiColor(a, ImVec2(b.x, band), Col(kCloudLow), Col(kCloudLow), Col(kCloudHi), Col(kCloudHi));
  // The horizon: a pale line, and the sky's light on the ground below it.
  dl->AddRectFilled(ImVec2(a.x, band - std::max(1.f, std::round(1.5f * s))), ImVec2(b.x, band), Col(0xF4F1E8, 235));
  dl->AddRectFilledMultiColor(ImVec2(a.x, band), ImVec2(b.x, band + 46 * s), Col(kCloudHi, 80), Col(kCloudHi, 80), Col(kCloudHi, 0), Col(kCloudHi, 0));
  // The strip of the key hints.
  if (g_strip_y > band) {
    const float t = std::max(1.f, std::round(1.5f * s));
    dl->AddRectFilled(ImVec2(a.x, g_strip_y), b, Col(0x14110E, 205));
    dl->AddRectFilledMultiColor(ImVec2(a.x, g_strip_y), ImVec2(b.x, g_strip_y + t), Col(0xA8A38F, 60), Col(0xA8A38F, 230), Col(0xA8A38F, 230), Col(0xA8A38F, 60));
  }
  if (where == Position::kCentre) {
    dl->AddRect(a, b, Col(kPlateEdge), 0, 5 * s);
    dl->AddRect(a, b, Col(kFrameHi), 0, std::max(1.f, 2 * s));
    return;
  }
  const bool right = where == Position::kRight;
  const float x = right ? a.x : b.x, shade = 34 * s;
  const ImU32 dark = Col(0, 130), none = Col(0, 0);
  if (right) dl->AddRectFilledMultiColor(ImVec2(x - shade, a.y), ImVec2(x, b.y), none, dark, dark, none);
  else dl->AddRectFilledMultiColor(ImVec2(x, a.y), ImVec2(x + shade, b.y), dark, none, none, dark);
  dl->AddRectFilled(ImVec2(x - 1.5f * s, a.y), ImVec2(x + 1.5f * s, b.y), Col(kFrame));
  dl->AddRectFilled(ImVec2(x - 0.5f * s, a.y), ImVec2(x + std::max(0.5f, 0.5f * s), b.y), Col(kFrameHi));
}

// The amber glow behind the selected entry: strongest at the start of its name.
void DrawFocus(ImDrawList* dl) {
  if (!g_focus_valid || !GImGui->NavCursorVisible) return;
  const float pad = ImGui::GetStyle().ItemSpacing.y * 0.4f;
  const ImVec2 a(std::floor(g_focus_clip.Min.x - 20 * g_scale), std::floor(std::max(g_focus_clip.Min.y, g_focus_bb.Min.y - pad)));
  const ImVec2 b(g_focus_clip.Max.x, std::floor(std::min(g_focus_clip.Max.y, g_focus_bb.Max.y + pad)));
  if (b.y <= a.y || b.x <= a.x) return;
  const float m = std::floor(a.x + 34 * g_scale), e = std::floor(a.x + (b.x - a.x) * 0.72f);
  const ImU32 lit = Col(kAmber, 175), low = Col(kAmber, 25), none = Col(kAmber, 0);
  dl->AddRectFilledMultiColor(a, ImVec2(m, b.y), low, lit, lit, low);
  dl->AddRectFilledMultiColor(ImVec2(m, a.y), ImVec2(e, b.y), lit, none, none, lit);
}

// Large dark-brown capitals, lighter towards the bottom, in a pale haze.
void TitleAt(ImDrawList* dl, ImVec2 p, const char* text) {  // in the current font
  ImFont* f = ImGui::GetFont();
  const float px = ImGui::GetFontSize();
  Ring(dl, f, px, p, text, Col(0xEFEBDC, 40), 4.5f * g_scale);
  Ring(dl, f, px, p, text, Col(0xF6F2E4, 110), 2.4f * g_scale);
  const int from = dl->VtxBuffer.Size;
  for (int i = 0; i < 2; ++i) dl->AddText(f, px, ImVec2(p.x + i * std::max(0.6f, 0.8f * g_scale), p.y), Col(0xFFFFFF), text);
  ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, from, dl->VtxBuffer.Size, ImVec2(p.x, p.y + px * 0.25f), ImVec2(p.x, p.y + px * 0.85f), Col(0x120D09), Col(0x7A4A17));
}

void Title(const char* text, float size) {
  ImGui::PushFont(g_title_font, size);
  TitleAt(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), text);
  ImGui::Dummy(ImGui::CalcTextSize(text));
  ImGui::PopFont();
}

// ---- button icons ------------------------------------------------------------------
void SmallText(ImDrawList* dl, ImVec2 centre, const char* text, ImU32 col, float size) {
  ImFont* f = ImGui::GetFont();
  const ImVec2 sz = f->CalcTextSizeA(size, FLT_MAX, 0.f, text);
  dl->AddText(f, size, ImVec2(centre.x - sz.x * 0.5f, centre.y - sz.y * 0.5f), col, text);
}

float CapWidth(const char* label) {
  const float h = ImGui::GetTextLineHeight();
  return std::max(h, ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize() * 0.74f, FLT_MAX, 0.f, label).x + h * 0.6f);
}

void Cap(ImDrawList* dl, ImVec2 p, const char* label) {
  const float h = ImGui::GetTextLineHeight();
  const ImVec2 b(p.x + CapWidth(label), p.y + h);
  dl->AddRectFilled(p, b, Col(0x1E2430, 245), h * 0.28f);
  dl->AddRect(p, b, Col(0x9AA4B4), h * 0.28f, std::max(1.f, g_scale));
  SmallText(dl, ImVec2((p.x + b.x) * 0.5f, (p.y + b.y) * 0.5f), label, Col(0xF2F2F2), ImGui::GetFontSize() * 0.74f);
}

enum Face { kSouth, kEast, kWest };
void FaceButton(ImDrawList* dl, ImVec2 p, Face face, Style style) {
  static const uint32_t kXbox[] = {0x6CCB2C, 0xE5483C, 0x4AA3F0}, kSony[] = {0x7FB2EC, 0xF06A6A, 0xE79AC6};
  static const char* const kXboxName[] = {"A", "B", "X"};
  static const char* const kNintendoName[] = {"B", "A", "Y"};
  const float h = ImGui::GetTextLineHeight(), r = h * 0.48f, line = std::max(1.5f, 1.6f * g_scale);
  const ImVec2 c(p.x + h * 0.5f, p.y + h * 0.5f);
  const ImU32 col = Col(style == Style::PlayStation ? kSony[face] : style == Style::Nintendo ? 0xE8E8E8 : kXbox[face]);
  dl->AddCircleFilled(c, r, Col(0x1E2430, 245));
  dl->AddCircle(c, r, col, 0, line);
  if (style != Style::PlayStation) {
    SmallText(dl, c, (style == Style::Nintendo ? kNintendoName : kXboxName)[face], col, ImGui::GetFontSize() * 0.78f);
  } else if (face == kSouth) {
    const float k = r * 0.45f;
    dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), col, line * 1.3f);
    dl->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), col, line * 1.3f);
  } else if (face == kEast) {
    dl->AddCircle(c, r * 0.5f, col, 0, line * 1.3f);
  } else {
    const float k = r * 0.43f;
    dl->AddRect(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), col, 0, line * 1.3f);
  }
}

void Dpad(ImDrawList* dl, ImVec2 p) {
  const float h = ImGui::GetTextLineHeight(), arm = h * 0.46f, half = h * 0.17f;
  const ImVec2 c(p.x + h * 0.5f, p.y + h * 0.5f);
  dl->AddRectFilled(ImVec2(c.x - half, c.y - arm), ImVec2(c.x + half, c.y + arm), Col(0x9AA4B4), half * 0.4f);
  dl->AddRectFilled(ImVec2(c.x - arm, c.y - half), ImVec2(c.x + arm, c.y + half), Col(0x9AA4B4), half * 0.4f);
  dl->AddCircleFilled(c, half * 0.6f, Col(0x1E2430));
}

// A stick to be clicked, seen from above: the cap in its well, with the name of the click.
float StickWidth() { return ImGui::GetTextLineHeight() * 1.5f; }
void Stick(ImDrawList* dl, ImVec2 p, const char* label) {
  const float h = ImGui::GetTextLineHeight(), r = StickWidth() * 0.5f, line = std::max(1.f, 1.3f * g_scale);
  const ImVec2 c(p.x + r, p.y + h * 0.5f);
  dl->AddCircleFilled(c, r, Col(0x0C0E13, 235));
  dl->AddCircle(c, r - line * 0.5f, Col(0x9AA4B4), 0, line);
  dl->AddCircleFilled(c, r * 0.8f, Col(0x2C3442));
  dl->AddCircle(c, r * 0.8f, Col(0x9AA4B4, 110), 0, std::max(1.f, line * 0.7f));
  SmallText(dl, c, label, Col(0xFFFFFF), ImGui::GetFontSize() * 0.72f);
}

// The control hints, in the buttons of the device in use. They wrap where a line is full.
struct Hint {
  enum Icon { kDpad, kConfirm, kBack, kReset, kCaps } icon;
  const char* caps[2];
  const char* text;
};

float Hints(bool draw) {
  const Style style = prompts::Current();
  const bool ps = style == Style::PlayStation, nin = style == Style::Nintendo;
  const Hint keys[] = {{Hint::kCaps, {"Arrows"}, "Move, change"}, {Hint::kCaps, {"Enter"}, "Select"},
                       {Hint::kCaps, {"Del"}, "Default"},          {Hint::kCaps, {"PgUp", "PgDn"}, "Page"},
                       {Hint::kCaps, {"Esc"}, "Back"},             {Hint::kCaps, {"F10"}, "Close"}};
  const Hint pad[] = {{Hint::kDpad, {}, "Move, change"},
                      {Hint::kConfirm, {}, "Select"},
                      {Hint::kReset, {}, "Default"},
                      {Hint::kCaps, {ps ? "L1" : nin ? "L" : "LB", ps ? "R1" : nin ? "R" : "RB"}, "Page"},
                      {Hint::kBack, {}, "Back"},
                      {Hint::kCaps, {ps ? "OPTIONS" : nin ? "+" : "MENU"}, "Close"}};
  const float h = ImGui::GetTextLineHeight(), gap = 4 * g_scale, apart = h * 0.8f, room = ImGui::GetContentRegionAvail().x;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  float x = 0, y = 0;
  for (const Hint& hint : style == Style::Keyboard || style == Style::None ? keys : pad) {
    float icon = h;
    if (hint.icon == Hint::kCaps) icon = CapWidth(hint.caps[0]) + (hint.caps[1] ? gap + CapWidth(hint.caps[1]) : 0);
    const float w = icon + gap * 1.5f + ImGui::CalcTextSize(hint.text).x;
    if (x > 0 && x + w > room) x = 0, y += h * 1.3f;
    if (draw) {
      const ImVec2 p(at.x + x, at.y + y);
      switch (hint.icon) {
        case Hint::kDpad: Dpad(dl, p); break;
        case Hint::kConfirm: FaceButton(dl, p, g_swap ? kEast : kSouth, style); break;
        case Hint::kBack: FaceButton(dl, p, g_swap ? kSouth : kEast, style); break;
        case Hint::kReset: FaceButton(dl, p, kWest, style); break;
        case Hint::kCaps:
          Cap(dl, p, hint.caps[0]);
          if (hint.caps[1]) Cap(dl, ImVec2(p.x + CapWidth(hint.caps[0]) + gap, p.y), hint.caps[1]);
          break;
      }
      dl->AddText(ImVec2(p.x + icon + gap * 1.5f, p.y), Col(0xD8D2C6), hint.text);
    }
    x += w + apart;
  }
  if (draw) ImGui::Dummy(ImVec2(room, y + h));
  return y + h;
}

// ---- settings ------------------------------------------------------------------------
// -1 / +1 when left or right is pressed on the focused setting (repeats while held, five times
// as far after a second). ImGui itself wants the entry opened first.
int Nudge(float* speed, bool opened = false) {
  if (!ImGui::IsItemFocused() || (ImGui::IsItemActive() && !opened)) return 0;
  static const struct {
    ImGuiKey key;
    int dir;
  } kKeys[] = {{ImGuiKey_GamepadDpadLeft, -1}, {ImGuiKey_GamepadLStickLeft, -1}, {ImGuiKey_LeftArrow, -1},
               {ImGuiKey_GamepadDpadRight, 1}, {ImGuiKey_GamepadLStickRight, 1}, {ImGuiKey_RightArrow, 1}};
  for (const auto& k : kKeys) {
    if (!ImGui::IsKeyPressed(k.key, true)) continue;
    ImGui::NavMoveRequestCancel();  // or the press would also move the focus
    if (speed) *speed = ImGui::GetKeyData(k.key)->DownDuration > 1.0f ? 5.f : 1.f;
    return k.dir;
  }
  return 0;
}

// After a widget: is it the one being looked at? What the mouse points at goes first.
bool Looked() {
  const bool hovered = g_mouse_used && ImGui::IsItemHovered();
  const bool taken = g_hovered && !hovered;
  g_hovered |= hovered;
  if (ImGui::IsItemFocused()) {
    ImVec2 lo = ImGui::GetItemRectMin();
    if (g_row_top >= 0) lo.y = std::min(lo.y, g_row_top);
    g_focus_bb = ImRect(lo, ImGui::GetItemRectMax());
    g_focus_clip = ImGui::GetCurrentWindow()->ClipRect;
    g_focus_valid = true;
    return !taken;
  }
  return hovered;
}

const char* NumberFormat(const Setting& s) {
  if (s.format) return s.format;
  if (s.type == Type::kInt || (s.step >= 1 && s.step == std::floor(s.step))) return "%.0f";
  return s.step >= 0.1f ? "%.1f" : s.step >= 0.01f || s.step <= 0 ? "%.2f" : "%.3f";
}

std::string Shown(const Setting& s, float v) {
  if (s.type == Type::kToggle) return v != 0 ? "On" : "Off";
  if (s.type == Type::kChoice) {
    const char* c = settings::Nth(s.choices, static_cast<int>(v));
    return c ? c : "?";
  }
  char text[64];
  std::snprintf(text, sizeof(text), NumberFormat(s), v);
  return text;
}

// The next value on the grid of steps, also from a value of the player's that lies between two.
float Step(const Setting& s, float v, float by) {
  const float step = s.step > 0 ? s.step : (s.max - s.min) / 100;
  const float at = (v - s.min) / step, near_ = std::round(at);
  const float from = std::fabs(at - near_) < 0.01f ? near_ : by > 0 ? std::floor(at) : std::ceil(at);
  return s.min + (from + by) * step;
}

void Tag(const Setting& s) {
  if (!s.restart) return;
  const bool due = RestartDue(s);
  ImGui::PushStyleColor(ImGuiCol_Text, due ? V(0xFFB08A) : V(kDim, 0.9f));
  ImGui::SameLine(0, ImGui::GetFontSize() * 0.5f);
  ImGui::PushFont(nullptr, kFontSize * 0.8f);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetFontSize() * 0.12f);
  ImGui::TextUnformatted(due ? "restart the game to apply" : "needs a restart");
  ImGui::PopFont();
  ImGui::PopStyleColor();
}

// A number as one of the game's gauges, filled up to its value. The slider itself is drawn clear over it.
void Gauge(const Setting& s, float value) {
  const float w = ImGui::CalcItemWidth(), h = ImGui::GetFrameHeight(), t = std::max(1.f, std::round(1.5f * g_scale));
  const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
  const float part = s.max > s.min ? std::clamp((value - s.min) / (s.max - s.min), 0.f, 1.f) : 0, x = std::floor(a.x + t + (w - 2 * t) * part);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(a, b, Col(0x4A443E, 245));
  dl->AddRectFilledMultiColor(ImVec2(a.x, a.y), ImVec2(b.x, a.y + h * 0.4f), Col(0, 90), Col(0, 90), Col(0, 0), Col(0, 0));
  if (x > a.x + t) {
    dl->AddRectFilledMultiColor(ImVec2(a.x + t, a.y + t), ImVec2(x, b.y - t), Col(0x1F5E58), Col(kGauge), Col(kGauge), Col(0x1F5E58));
    dl->AddRectFilledMultiColor(ImVec2(a.x + t, a.y + t), ImVec2(x, a.y + h * 0.42f), Col(kGaugeHi, 150), Col(kGaugeHi, 190), Col(kGaugeHi, 0), Col(kGaugeHi, 0));
    dl->AddRectFilled(ImVec2(x - t, a.y + t), ImVec2(x + t, b.y - t), Col(kCream));
  }
  dl->AddRect(a, b, Col(0xC9C4B4, 230), 0, t);
  // The number in the middle, or beside the mark where that would cover it.
  const std::string text = Shown(s, value);
  const ImVec2 sz = ImGui::CalcTextSize(text.c_str());
  const float gap = 3 * g_scale;
  float at = std::floor((a.x + b.x - sz.x) * 0.5f);
  if (x + t + gap > at && x - t - gap < at + sz.x) at = std::floor(x + t + gap + sz.x < b.x ? x + t + gap : x - t - gap - sz.x);
  dl->AddText(ImVec2(at, std::floor(a.y + (h - sz.y) * 0.5f)), Col(kCream), text.c_str());
}

// Side bar: name above, control below at full width. Centre window: name left, control right.
void Row(Setting& s) {
  ImGui::PushID(&s);
  const ImGuiStyle& st = ImGui::GetStyle();
  const ImVec2 top = ImGui::GetCursorPos();
  g_row_top = ImGui::GetCursorScreenPos().y;
  const float width = ImGui::GetContentRegionAvail().x, half = std::floor(width * 0.5f);
  const float value = s.Float();
  const bool toggle = s.type == Type::kToggle;
  if (toggle || !g_side) ImGui::AlignTextToFramePadding();
  const float wrap = toggle ? width - ImGui::GetFrameHeight() - st.ItemSpacing.x : g_side ? width : half - st.ItemSpacing.x;
  Entry(s.label, g_lit == &s, wrap);
  Tag(s);
  const float below = ImGui::GetCursorPosY();
  if (toggle) {  // the box at the right end of the line
    ImGui::SetCursorPos(ImVec2(top.x + (g_side ? width - ImGui::GetFrameHeight() : half), top.y));
    bool on = s.On();
    bool changed = ImGui::Checkbox("##v", &on);
    if (const int d = Nudge(nullptr)) changed = (on = d > 0) != s.On();
    if (Looked()) g_look = &s;
    if (changed) Change(s, on);
  } else {
    if (g_side) {
      ImGui::SetCursorPosY(below - st.ItemSpacing.y * 0.2f);  // clear of the focus frame
      ImGui::SetNextItemWidth(-FLT_MIN);
    } else {
      ImGui::SetCursorPos(ImVec2(top.x + half, top.y));
      ImGui::SetNextItemWidth(width - half);
    }
    if (s.type == Type::kChoice) {
      int chosen = -1;
      ImGui::PushStyleColor(ImGuiCol_Text, V(kInk));
      if (ImGui::BeginCombo("##v", Shown(s, value).c_str(), ImGuiComboFlags_HeightLarge)) {
        for (int i = 0; const char* c = settings::Nth(s.choices, i); ++i) {
          ImGui::PushID(i);
          if (ImGui::Selectable(c, i == s.Int())) chosen = i;
          if (i == s.Int()) ImGui::SetItemDefaultFocus();
          ImGui::PopID();
        }
        g_look = &s;  // the help stays while the list is open
        ImGui::EndCombo();
      }
      ImGui::PopStyleColor();
      if (const int d = Nudge(nullptr)) chosen = std::clamp(s.Int() + d, static_cast<int>(s.min), static_cast<int>(s.max));
      if (Looked()) g_look = &s;
      if (chosen >= 0) Change(s, static_cast<float>(chosen));
    } else {
      float v = value;
      Gauge(s, value);
      for (const ImGuiCol c : {ImGuiCol_Text, ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive})
        ImGui::PushStyleColor(c, V(0, 0));
      const bool dragged =
          ImGui::SliderFloat("##v", &v, s.min, s.max, NumberFormat(s), ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
      ImGui::PopStyleColor(6);
      if (dragged && s.step > 0)
        v = s.min + std::round((v - s.min) / s.step) * s.step;
      // Opened with a button: ImGui moves by a hundredth of the range, which a coarse step
      // would undo, so left and right do the same as before opening.
      const bool opened = ImGui::IsItemActive() && GImGui->ActiveIdSource != ImGuiInputSource_Mouse;
      if (opened) v = value;
      float speed = 1;
      if (const int d = Nudge(&speed, opened)) v = std::clamp(Step(s, value, d * speed), s.min, s.max);
      if (Looked()) g_look = &s;
      if (v != value) Change(s, v);
    }
  }
  ImGui::SetCursorPosY(std::max(below, ImGui::GetCursorPosY()) - st.ItemSpacing.y * 0.35f);
  Rule(105);
  g_row_top = -1;
  ImGui::PopID();
}

// ---- drop-downs ----------------------------------------------------------------------
// The body of a drop-down as it is on the screen: its height runs to where it should be in kDropMs,
// also when a setting in it brings others with it.
struct Drop {
  float natural = 0, height = 0, from = 0, target = 0;
  DWORD start = 0;
  bool fresh = true;   // the page has just come up: no movement
  bool follow = false;  // opened by hand: keep it in view until it stands still
};
std::map<const Group*, Drop> g_drops;

void ForgetDrops() { g_drops.clear(); }

std::string Summary(const Group& g, float room) {  // as many parts as there is room for
  std::string out;
  for (const Group::Item& i : g.items) {
    if (!i.sum || !options::Listed(*i.setting)) continue;
    const bool always = i.sum[0] == '!';
    if (!always && !i.setting->On()) continue;
    char part[128];
    std::snprintf(part, sizeof(part), i.sum + always, Shown(*i.setting, i.setting->Float()).c_str());
    const std::string longer = out.empty() ? part : out + ", " + part;
    if (ImGui::CalcTextSize(longer.c_str()).x > room) return out;
    out = longer;
  }
  if (out.empty() && g.none && ImGui::CalcTextSize(g.none).x <= room) return g.none;
  return out;
}

// The bar of a drop-down: an arrow, its name, and while it is closed what is set in it.
bool GroupBar(const Group& g, float shown) {
  const float w = ImGui::GetContentRegionAvail().x, h = std::floor(ImGui::GetFrameHeight() * 1.12f), t = std::max(1.f, std::round(g_scale));
  const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
  const bool pressed = ImGui::InvisibleButton("##bar", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
  const bool lit = ImGui::IsItemFocused() || ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilledMultiColor(a, b, Col(0x17120D, lit ? 120 : 175), Col(0x17120D, 60), Col(0x17120D, 60), Col(0x17120D, lit ? 120 : 175));
  dl->AddRectFilled(a, ImVec2(a.x + 3 * t, b.y), Col(lit ? kPlateHi : kPlateLow));
  Hairline(dl, a.x, b.x, b.y - t, 170);
  // The arrow points right when closed and turns down.
  const float turn = shown * 1.5707963f, r = h * 0.2f, co = std::cos(turn) * r, si = std::sin(turn) * r;
  const ImVec2 c(a.x + h * 0.62f, a.y + h * 0.5f);
  const auto at = [&](float x, float y) { return ImVec2(c.x + x * co - y * si, c.y + x * si + y * co); };
  dl->AddTriangleFilled(at(1, 0), at(-0.7f, 0.95f), at(-0.7f, -0.95f), Col(lit ? kCream : kGold));
  ImGui::PushFont(g_entry_font, kFontSize * 1.1f);
  const ImVec2 sz = ImGui::CalcTextSize(g.name.c_str()), p(std::floor(a.x + h * 1.12f), std::floor(a.y + (h - sz.y) * 0.5f));
  Ring(dl, ImGui::GetFont(), ImGui::GetFontSize(), p, g.name.c_str(), Col(0x2A1703, 210), std::max(1.f, 1.4f * g_scale));
  dl->AddText(p, Col(lit ? kCream : kGold), g.name.c_str());
  ImGui::PopFont();
  if (shown < 1) {
    ImGui::PushFont(nullptr, kFontSize * 0.86f);
    const float edge = b.x - h * 0.3f;
    const std::string sum = Summary(g, edge - p.x - sz.x - h * 0.5f);
    const ImVec2 ss = ImGui::CalcTextSize(sum.c_str());
    dl->AddText(ImVec2(std::floor(edge - ss.x), std::floor(a.y + (h - ss.y) * 0.5f)), Col(0xD8D2C6, static_cast<int>(255 * (1 - shown))), sum.c_str());
    ImGui::PopFont();
  }
  return pressed;
}

void DrawGroup(const Group& g) {
  Drop& d = g_drops[&g];
  ImGui::PushID(g.name.c_str());
  ImGuiWindow* win = ImGui::GetCurrentWindow();
  bool open = options::Open(g);
  const float top = ImGui::GetCursorScreenPos().y;
  bool toggle = GroupBar(g, d.fresh ? open : d.natural > 0 ? std::clamp(d.height / d.natural, 0.f, 1.f) : 0);
  if (const int n = Nudge(nullptr)) toggle = (n > 0) != open;
  if (Looked()) g_look_text = g.help;
  if (toggle) {
    options::SetOpen(g, open = !open);
    g_unsaved = true;
    g_change_tick = GetTickCount();
    d.follow = open;
  }
  const float pad = std::floor(8 * g_scale);
  if (open || d.height > 0) {
    // Laid out in full, shown as far as it is open; only that much counts for the page.
    const ImVec2 at = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos(), furthest = win->DC.CursorMaxPos, ideal = win->DC.IdealMaxPos;
    const bool whole = open && d.height == d.target && !d.fresh;
    if (!whole) ImGui::PushClipRect(ImVec2(win->ClipRect.Min.x, screen.y), ImVec2(win->ClipRect.Max.x, screen.y + (d.fresh && open ? 1e5f : d.height)), true);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, !open);
    ImGui::Indent(pad);
    for (const Group::Item& i : g.items)
      if (options::Listed(*i.setting)) Row(*i.setting);
    ImGui::Unindent(pad);
    ImGui::PopItemFlag();
    if (!whole) ImGui::PopClipRect();
    d.natural = ImGui::GetCursorPosY() - at.y;
    const float target = open ? d.natural : 0;
    const DWORD now = GetTickCount();
    if (d.fresh) d.height = d.from = d.target = target;
    if (target != d.target) d.from = d.height, d.target = target, d.start = now;
    const float left = 1 - std::min(1.f, static_cast<float>(now - d.start) / kDropMs);
    d.height = left > 0 ? std::floor(d.target + (d.from - d.target) * left * left * left) : d.target;
    win->DC.CursorMaxPos = furthest, win->DC.IdealMaxPos = ideal;
    ImGui::SetCursorPos(ImVec2(at.x, at.y + d.height));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::SetCursorPos(ImVec2(at.x, at.y + d.height));
    if (d.follow) {
      const float over = screen.y + d.height - win->ClipRect.Max.y;
      if (over > 0) ImGui::SetScrollY(ImGui::GetScrollY() + std::min(over, std::max(0.f, top - win->ClipRect.Min.y)));
      if (left <= 0 && now - d.start > kDropMs + 100) d.follow = false;
    }
  }
  d.fresh = false;
  ImGui::PopID();
}

void Pads() {
  ImGui::PushStyleColor(ImGuiCol_Text, V(0xDDD5C6));
  int n = 0;
  for (int i = 0; i < gamepad::kMaxPads; ++i) {
    gamepad::State s;
    gamepad::Get(i, &s);
    if (!s.connected || !s.name[0]) continue;
    ImGui::TextWrapped("Controller %d: %s", i + 1, s.name);
    ++n;
  }
  if (!config::Get().enabled) ImGui::TextWrapped("Controllers are left to Windows (enabled=0 in dw5overhaul.ini).");
  else if (!n) ImGui::TextWrapped("No controller found. One can be plugged in at any time.");
  ImGui::PopStyleColor();
}

void ResetPage() {
  bool changed = false;
  for (const Group& g : GroupsHere())
    for (const Group::Item& i : g.items) changed |= i.setting->Float() != i.setting->def;
  const bool sure = g_page_reset_tick && Since(g_page_reset_tick, kConfirmMs);
  ImGui::Dummy(ImVec2(0, 2 * g_scale));
  ImGui::BeginDisabled(!changed);
  if (sure)
    for (const ImGuiCol c : {ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive}) ImGui::PushStyleColor(c, V(0xD9715A));
  ImGui::PushStyleColor(ImGuiCol_Text, V(kInk));
  const bool pressed = ImGui::Button(sure ? "Press again to reset this page###reset" : "Reset this page to defaults###reset",
                                     ImVec2(g_side ? -FLT_MIN : ImGui::GetContentRegionAvail().x * 0.5f, 0));
  ImGui::PopStyleColor(sure ? 4 : 1);
  if (Looked()) g_look_text = "Puts every setting of this page back to its default, also those in closed groups. Asks once more before it does.";
  if (pressed && sure) {
    for (const Group& g : GroupsHere())
      for (const Group::Item& i : g.items) Change(*i.setting, i.setting->def);
    g_page_reset_tick = 0;
  } else if (pressed) {
    g_page_reset_tick = std::max<DWORD>(1, GetTickCount());
  }
  ImGui::EndDisabled();
}

void PageBody() {
  for (const Group& g : GroupsHere()) DrawGroup(g);
  if (g_page == static_cast<int>(Page::kControls)) Pads();
  ResetPage();
}

// The pages as the game's plates, for the mouse; they take no focus (LB/RB, PgUp/PgDn switch).
void PageBar() {
  const std::vector<int> pages = Pages();
  const float gap = ImGui::GetStyle().ItemSpacing.x * 0.3f, room = ImGui::GetContentRegionAvail().x;
  const int columns = g_side ? std::min<int>(4, static_cast<int>(pages.size())) : static_cast<int>(pages.size());
  const float cell = std::floor((room - gap * (columns - 1)) / columns), height = std::floor(ImGui::GetFrameHeight() * 1.08f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, 5 * g_scale));
  ImGui::PushFont(g_entry_font, kFontSize * 0.98f);
  for (size_t i = 0; i < pages.size(); ++i) {
    if (i % columns) ImGui::SameLine();
    const bool here = pages[i] == g_page;
    const char* name = kPageNames[pages[i]];
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + cell, a.y + height);
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::InvisibleButton("##page", ImVec2(cell, height))) g_page_request = pages[i];
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Plate(dl, a, b, here, ImGui::IsItemHovered());
    const ImVec2 sz = ImGui::CalcTextSize(name), p(std::floor((a.x + b.x - sz.x) * 0.5f), std::floor(a.y + (height - 3 * g_scale - sz.y) * 0.5f));
    if (!here) Ring(dl, ImGui::GetFont(), ImGui::GetFontSize(), p, name, Col(0x1D1813, 190), std::max(1.f, 1.2f * g_scale));
    dl->AddText(p, here ? Col(kInk) : Col(0xDAD4C8), name);
  }
  ImGui::PopFont();
  ImGui::PopStyleVar();
}

std::string HelpOf(const Setting& s) { return s.help ? s.help : ""; }
std::string DefaultOf(const Setting& s) {
  return "Default: " + Shown(s, s.def) + (s.restart ? ". Applies the next time the game starts." : ".");
}

// Room for the longest help on the page, so that nothing jumps when the focus moves.
float HelpHeight(float wrap) {
  float h = ImGui::GetTextLineHeightWithSpacing() * 2;
  for (const Group& g : GroupsHere())
    for (const Group::Item& i : g.items)
      h = std::max(h, ImGui::CalcTextSize(HelpOf(*i.setting).c_str(), nullptr, false, wrap).y + ImGui::GetStyle().ItemSpacing.y * 0.5f +
                          ImGui::CalcTextSize(DefaultOf(*i.setting).c_str(), nullptr, false, wrap).y);
  return h + 2 * g_scale;  // text only, without the box around it
}

void SwitchPage(int page) {
  g_page_request = -1;
  if (page < 0 || page == g_page) return;
  g_page = page;
  ForgetDrops();
  g_nav_init = g_scroll_reset = true;
  g_page_reset_tick = 0;
}

void DrawMenu() {
  const ImGuiStyle& st = ImGui::GetStyle();
  const ImVec2 screen = ImGui::GetMainViewport()->Size;
  const std::vector<int> pages = Pages();
  if (pages.empty()) return SetOpen(false);
  if (std::find(pages.begin(), pages.end(), g_page) == pages.end()) g_page = pages.front();
  const Position where = options::MenuPosition();
  g_side = where != Position::kCentre;
  g_focus_valid = false;
  g_look = nullptr;
  g_look_text = nullptr;
  g_hovered = false;

  ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                           ImGuiWindowFlags_NoScrollWithMouse;
  ImVec2 pos, size;
  if (g_side) {
    size = ImVec2(std::min(screen.x, std::max(screen.y * (16.f / 9) * 0.31f, 500 * g_scale)), screen.y);
    // Never quite outside the picture: ImGui leaves out a window that cannot be seen, focus and all.
    const float t = std::clamp(static_cast<float>(GetTickCount() - g_open_tick) / kSlideMs, 0.1f, 1.f);
    const float slide = (1 - t) * (1 - t) * (1 - t) * size.x;
    pos = ImVec2(where == Position::kRight ? screen.x - size.x + slide : -slide, 0);
  } else {
    size = ImVec2(std::floor(std::min(940 * g_scale, screen.x * 0.94f)), std::floor(std::min(780 * g_scale, screen.y * 0.94f)));
    pos = ImVec2(std::floor((screen.x - size.x) * 0.5f), std::floor((screen.y - size.y) * 0.5f));
  }
  ImGui::SetNextWindowPos(pos);
  ImGui::SetNextWindowSize(size);
  if (g_just_opened) {
    ImGui::SetNextWindowFocus();
    g_nav_init = g_scroll_reset = true;
    ForgetDrops();
  }
  ImGui::Begin("##dw5menu", nullptr, flags);
  g_just_opened = false;
  ImGuiWindow* win = ImGui::GetCurrentWindow();
  if (g_back_closes) {
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp, false)) g_page_request = Neighbour(-1);
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown, false)) g_page_request = Neighbour(1);
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) g_reset_request = true;
  }
  SwitchPage(g_page_request);

  // The clouded band: title, the page's name at its right end, a cross for the mouse.
  const float fs = ImGui::GetFontSize(), right = pos.x + size.x - st.WindowPadding.x;
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ImGui::SetCursorScreenPos(ImVec2(pos.x + st.WindowPadding.x + 8 * g_scale, pos.y + 14 * g_scale));
  Title("DW5 OVERHAUL", kFontSize * 1.95f);
  const float title_bottom = ImGui::GetItemRectMax().y, title_right = ImGui::GetItemRectMax().x;
  const float band_h = std::floor(title_bottom - pos.y + 3 * g_scale);
  std::string here = kPageNames[g_page];
  for (char& c : here) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
  ImGui::PushFont(g_title_font, kFontSize * 0.95f);
  const ImVec2 here_size = ImGui::CalcTextSize(here.c_str()), here_at(right - here_size.x, title_bottom - here_size.y - 3 * g_scale);
  if (here_at.x > title_right + 6 * g_scale) {
    Ring(ImGui::GetWindowDrawList(), ImGui::GetFont(), ImGui::GetFontSize(), here_at, here.c_str(), Col(0xEFEBDC, 60), 1.5f * g_scale);
    ImGui::GetWindowDrawList()->AddText(here_at, Col(0x4B453A), here.c_str());
  }
  ImGui::PopFont();
  const ImVec2 cross(right - fs * 0.8f, pos.y + 10 * g_scale);
  ImGui::SetCursorScreenPos(cross);  // ImGui's own cross vanishes at small scales
  if (ImGui::InvisibleButton("##close", ImVec2(fs, fs))) SetOpen(false);
  const ImU32 cross_col = ImGui::IsItemHovered() ? Col(kSelect) : Col(0x4B453A);
  const float in = fs * 0.24f, thick = std::max(1.3f, 1.8f * g_scale);
  ImGui::GetWindowDrawList()->AddLine(ImVec2(cross.x + in, cross.y + in), ImVec2(cross.x + fs - in, cross.y + fs - in), cross_col, thick);
  ImGui::GetWindowDrawList()->AddLine(ImVec2(cross.x + in, cross.y + fs - in), ImVec2(cross.x + fs - in, cross.y + in), cross_col, thick);
  ImGui::SetCursorScreenPos(ImVec2(pos.x + st.WindowPadding.x, pos.y + band_h + 12 * g_scale));
  PageBar();
  ImGui::PopItemFlag();
  ImGui::Dummy(ImVec2(0, 1));

  // The page scrolls; help and hints stay at the bottom.
  const float box = 11 * g_scale, wrap = ImGui::GetContentRegionAvail().x - 2 * box;
  const float help_h = HelpHeight(wrap) + 2 * box, strip_h = Hints(false) + 20 * g_scale;
  const float reserved = help_h + strip_h - st.WindowPadding.y + 2 * st.ItemSpacing.y;
  if (g_nav_init && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
    g_nav_init = false;
    ImGui::SetWindowFocus();  // the page is flattened into this window's navigation
    ImGui::NavInitWindow(win, true);
    ImGui::SetNavCursorVisible(true);
  }
  if (g_scroll_reset) ImGui::SetNextWindowScroll(ImVec2(0, 0));
  g_scroll_reset = false;
  if (ImGui::BeginChild("##page", ImVec2(0, -reserved), ImGuiChildFlags_NavFlattened)) PageBody();
  ImGui::EndChild();

  const ImVec2 help_at = ImGui::GetCursorScreenPos();
  Parchment(ImGui::GetWindowDrawList(), help_at, ImVec2(help_at.x + wrap + 2 * box, help_at.y + help_h));
  ImGui::SetCursorScreenPos(ImVec2(help_at.x + box, help_at.y + box));
  if (ImGui::BeginChild("##help", ImVec2(wrap, help_h - 2 * box), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
    ImGui::PushStyleColor(ImGuiCol_Text, V(kInk));
    if (g_look) {
      ImGui::TextWrapped("%s", HelpOf(*g_look).c_str());
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() - st.ItemSpacing.y * 0.5f);
      ImGui::PushStyleColor(ImGuiCol_Text, V(RestartDue(*g_look) ? kAlert : kSoftInk));
      ImGui::TextWrapped("%s", DefaultOf(*g_look).c_str());
      ImGui::PopStyleColor();
    } else if (g_look_text) {
      ImGui::TextWrapped("%s", g_look_text);
    }
    ImGui::PopStyleColor();
  }
  ImGui::EndChild();
  g_strip_y = std::floor(pos.y + size.y - strip_h);
  ImGui::SetCursorScreenPos(ImVec2(help_at.x, g_strip_y + 10 * g_scale));
  Hints(true);

  if (g_reset_request && g_look) Change(const_cast<Setting&>(*g_look), g_look->def);
  g_reset_request = false;
  g_back_closes = !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
  ImDrawList* bg = ImGui::GetBackgroundDrawList();
  DrawPanel(bg, pos, ImVec2(pos.x + size.x, pos.y + size.y), where, band_h);
  DrawFocus(bg);
  g_lit = g_look;
  ImGui::End();
}

// ---- the banner at the start of the game ----------------------------------------------
bool BannerUp() { return g_banner_age < kBannerMs; }

// Time runs only while pictures come: a long load does not use it up.
void RunBanner() {
  const DWORD now = GetTickCount();
  if (BannerUp() && g_banner_tick) g_banner_age += std::min<DWORD>(now - g_banner_tick, 100);
  g_banner_tick = now;
  if (BannerUp() && !options::StartBanner()) g_banner_age = kBannerMs;
}

// What to press, in the buttons of the controller in use, or of the one that is connected.
struct Word {
  enum Kind { kText, kKey, kStick } kind;
  const char* text;
};
std::vector<Word> BannerLine() {
  const Style used = prompts::Current();
  Style pad = used == Style::Keyboard ? Style::None : used;
  for (int i = 0; i < gamepad::kMaxPads && pad == Style::None; ++i) {
    gamepad::State s;
    gamepad::Get(i, &s);
    if (!s.connected) continue;
    pad = s.family == gamepad::Family::PlayStation ? Style::PlayStation : s.family == gamepad::Family::Nintendo ? Style::Nintendo : Style::Xbox;
  }
  if (pad == Style::None) return {{Word::kText, "Press"}, {Word::kKey, "F10"}, {Word::kText, "to open the menu"}};
  const bool ps = pad == Style::PlayStation;
  const Word left{Word::kStick, ps ? "L3" : "LS"}, right{Word::kStick, ps ? "R3" : "RS"}, plus{Word::kText, "+"}, key{Word::kKey, "F10"};
  if (used == Style::Keyboard)
    return {{Word::kText, "Press"}, key, {Word::kText, "or click both sticks"}, left, plus, right, {Word::kText, "to open the menu"}};
  return {{Word::kText, "Click both sticks"}, left, plus, right, {Word::kText, "or press"}, key, {Word::kText, "to open the menu"}};
}

// The head of the menu as a strip at the top left: the title on its clouded sky, below the horizon
// what to press. It slides in, stays, and fades away. Returns where it ends.
float DrawBanner() {
  if (!BannerUp()) return 0;
  const float s = g_scale, age = static_cast<float>(g_banner_age);
  const float in = 1 - std::clamp(age / 400, 0.f, 1.f), alpha = std::min(1 - in, std::clamp((kBannerMs - age) / 600, 0.f, 1.f));
  const ImVec2 screen = ImGui::GetMainViewport()->Size;
  const float pad = 20 * s, gap = 7 * s;
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const int from = dl->VtxBuffer.Size;

  const std::vector<Word> line = BannerLine();
  ImGui::PushFont(nullptr, kFontSize * 1.12f);
  const float text_h = ImGui::GetTextLineHeight();
  const auto width = [&](const Word& w) {
    return w.kind == Word::kText ? ImGui::CalcTextSize(w.text).x : w.kind == Word::kKey ? CapWidth(w.text) : StickWidth();
  };
  float line_w = -gap;
  for (const Word& w : line) line_w += width(w) + gap;
  ImGui::PopFont();
  static const char kName[] = "DYNASTY WARRIORS 5", kEdition[] = "Ultimate Definitive Edition";
  ImGui::PushFont(g_title_font, kFontSize * 1.75f);
  const ImVec2 name = ImGui::CalcTextSize(kName);
  ImGui::PopFont();
  ImGui::PushFont(g_entry_font, kFontSize * 0.95f);
  const ImVec2 edition = ImGui::CalcTextSize(kEdition);
  ImGui::PopFont();

  const float w = std::min(std::max(line_w, name.x + 16 * s + edition.x) + 2 * pad, screen.x - 2 * std::floor(18 * s));
  const float sky = std::floor(name.y + 13 * s), ground = std::floor(text_h * 1.5f + 16 * s), t = std::max(1.f, std::round(1.5f * s));
  const ImVec2 a(std::floor(18 * s - in * in * 90 * s), std::floor(18 * s)), b(a.x + w, a.y + sky + ground);
  const float band = a.y + sky;
  dl->AddRectFilled(ImVec2(a.x + 2 * t, a.y + 2 * t), ImVec2(b.x + 2 * t, b.y + 2 * t), Col(0, 70));
  if (g_ground) dl->AddImage(Picture(g_ground), ImVec2(a.x, band), b, ImVec2(0, 0.55f), ImVec2(1, 0.55f + 0.5f * ground / w));
  else dl->AddRectFilled(ImVec2(a.x, band), b, Col(kGroundLow));
  dl->AddRectFilled(ImVec2(a.x, band), b, Col(0x14110E, 130));
  const float part = std::min(1.f, sky / w * 768 / 144);  // the clouds keep their shape
  if (g_clouds) dl->AddImage(Picture(g_clouds), a, ImVec2(b.x, band), ImVec2(0, 0.52f * (1 - part)), ImVec2(1, 0.52f * (1 - part) + part));
  else dl->AddRectFilledMultiColor(a, ImVec2(b.x, band), Col(kCloudLow), Col(kCloudLow), Col(kCloudHi), Col(kCloudHi));
  dl->AddRectFilled(ImVec2(a.x, band - t), ImVec2(b.x, band), Col(0xF4F1E8, 235));
  dl->AddRectFilledMultiColor(ImVec2(a.x, band), ImVec2(b.x, band + ground * 0.6f), Col(kCloudHi, 70), Col(kCloudHi, 70), Col(kCloudHi, 0), Col(kCloudHi, 0));
  dl->AddRect(a, b, Col(kPlateEdge), 0, 2 * t);
  dl->AddRect(a, b, Col(kFrameHi), 0, t);

  const float base = a.y + 9 * s;
  ImGui::PushFont(g_title_font, kFontSize * 1.75f);
  TitleAt(dl, ImVec2(a.x + pad, base), kName);
  ImGui::PopFont();
  ImGui::PushFont(g_entry_font, kFontSize * 0.95f);
  const ImVec2 e(std::floor(b.x - pad - edition.x), std::floor(band - t - edition.y - 4 * s));
  Ring(dl, ImGui::GetFont(), ImGui::GetFontSize(), e, kEdition, Col(0xEFEBDC, 60), 1.5f * s);
  dl->AddText(e, Col(0x4B3A24), kEdition);
  ImGui::PopFont();

  ImGui::PushFont(nullptr, kFontSize * 1.12f);
  ImVec2 p(a.x + pad, std::floor(band + (ground - text_h) * 0.5f));
  for (const Word& part_ : line) {
    if (part_.kind == Word::kKey) Cap(dl, p, part_.text);
    else if (part_.kind == Word::kStick) Stick(dl, p, part_.text);
    else dl->AddText(p, Col(kCream), part_.text);
    p.x += width(part_) + gap;
  }
  ImGui::PopFont();
  for (int i = from; i < dl->VtxBuffer.Size; ++i) {
    ImU32& c = dl->VtxBuffer[i].col;
    const auto faded = static_cast<ImU32>(static_cast<float>(c >> IM_COL32_A_SHIFT) * alpha);
    c = (c & ~IM_COL32_A_MASK) | faded << IM_COL32_A_SHIFT;
  }
  return b.y;
}

bool ToastUp() { return !g_toast.empty() && Since(g_toast_start, kToastMs); }

void DrawToast(float below) {
  if (!ToastUp()) return;
  const float pad = 12 * g_scale, at = 18 * g_scale;
  const ImVec2 screen = ImGui::GetMainViewport()->Size;
  const float wrap = std::min(screen.x - 2 * (pad + at), 620 * g_scale);
  const ImVec2 sz = ImGui::CalcTextSize(g_toast.c_str(), nullptr, false, wrap);
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const ImVec2 a(at, std::max(at, std::floor(below + at * 0.5f))), b(at + sz.x + 2 * pad, a.y + sz.y + 2 * pad);
  Parchment(dl, a, b);
  dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(a.x + pad, a.y + pad), Col(kInk), g_toast.c_str(), nullptr, wrap);
}

// ---- drawing over the game --------------------------------------------------------------
ImFont* LoadFont(std::initializer_list<const wchar_t*> files, const ImFontConfig* config = nullptr) {
  wchar_t dir[MAX_PATH] = {};
  GetWindowsDirectoryW(dir, MAX_PATH);
  for (const wchar_t* f : files) {
    const std::wstring w = std::wstring(dir) + L"\\Fonts\\" + f;
    char path[MAX_PATH * 3] = {};
    if (GetFileAttributesW(w.c_str()) == INVALID_FILE_ATTRIBUTES ||
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, path, sizeof(path), nullptr, nullptr) <= 0)
      continue;
    if (ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, kFontSize, config)) return font;
  }
  return nullptr;
}

void MakeContext() {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NoMouseCursorChange;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
  // Fonts that come with Windows: the one the English text uses, the serif the game's menu
  // entries are drawn in, and flared capitals like those of its titles.
  if (!LoadFont({L"seguisb.ttf", L"segoeui.ttf"})) io.Fonts->AddFontDefault();
  g_entry_font = LoadFont({L"palab.ttf", L"georgiab.ttf"});
  // Candara's figures hang below the line; those of the title come from another font.
  static const ImWchar kFigures[] = {'0', '9', 0};
  ImFontConfig letters, figures;
  letters.GlyphExcludeRanges = kFigures;
  figures.MergeMode = true;
  g_title_font = LoadFont({L"Candara.ttf"}, &letters);
  if (!g_title_font || !LoadFont({L"trebuc.ttf", L"segoeui.ttf"}, &figures)) g_title_font = LoadFont({L"palab.ttf", L"georgiab.ttf"});
}

void Init(IDirect3DDevice9* dev) {
  D3DDEVICE_CREATION_PARAMETERS cp = {};
  dev->GetCreationParameters(&cp);
  HWND h = cp.hFocusWindow;
  IDirect3DSwapChain9* chain = nullptr;
  if (SUCCEEDED(dev->GetSwapChain(0, &chain)) && chain) {
    D3DPRESENT_PARAMETERS pp = {};
    if (SUCCEEDED(chain->GetPresentParameters(&pp)) && pp.hDeviceWindow) h = pp.hDeviceWindow;
    chain->Release();
  }
  if (!h || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId()) return;
  MakeContext();
  ImGui_ImplWin32_Init(h);
  ImGui_ImplDX9_Init(dev);
  MakeBackdrops(dev);
  g_hwnd = h;
  g_wndproc = reinterpret_cast<WNDPROC>(IsWindowUnicode(h)
                                            ? SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WndProc))
                                            : SetWindowLongPtrA(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WndProc)));
  for (const Setting* s : settings::All()) g_started_with[s] = s->Float();
  g_init = true;
  LOG("menu: ready, %zu settings", settings::All().size());
  g_banner_age = 0;
}

void Measure(const D3DSURFACE_DESC& d) {
  const float scale = std::max(0.65f, std::min(d.Height / 1080.f, d.Width / 1280.f));
  if (std::fabs(scale - g_scale) > 0.005f) {
    g_scale = scale;
    ApplyStyle(scale);
  }
  RECT rc = {};
  if (GetClientRect(g_hwnd, &rc) && rc.right > 0 && rc.bottom > 0) {
    g_mouse_sx = static_cast<float>(d.Width) / rc.right;
    g_mouse_sy = static_cast<float>(d.Height) / rc.bottom;
  }
}

// Lays out one frame of the menu, the banner and the toast.
void Build(const D3DSURFACE_DESC& d) {
  ImGui_ImplDX9_NewFrame();
  ImGui_ImplWin32_NewFrame();
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(static_cast<float>(d.Width), static_cast<float>(d.Height));  // not the client area
  io.MouseDrawCursor = false;
  POINT pt;
  if (g_open && GetForegroundWindow() == g_hwnd && GetCursorPos(&pt)) {
    g_mouse_used |= std::abs(pt.x - g_open_cursor.x) > 4 || std::abs(pt.y - g_open_cursor.y) > 4;
    if (g_mouse_used && ScreenToClient(g_hwnd, &pt)) {
      io.AddMousePosEvent(pt.x * g_mouse_sx, pt.y * g_mouse_sy);
      CURSORINFO ci = {sizeof(ci)};
      io.MouseDrawCursor = !(GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor);
    }
  }
  if (!g_mouse_used) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
  ImGui::NewFrame();
  if (g_open) DrawMenu();
  DrawToast(DrawBanner());
  ImGui::Render();
  if (g_unsaved && !Since(g_change_tick, kSaveMs)) SaveNow();
}

// Fills the back buffer with the kept picture.
void PutPicture(IDirect3DDevice9* dev) {
  dev->SetPixelShader(nullptr);
  dev->SetVertexShader(nullptr);
  dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
  dev->SetTexture(0, g_picture);
  static const struct {
    D3DRENDERSTATETYPE state;
    DWORD value;
  } kStates[] = {{D3DRS_ZENABLE, FALSE},           {D3DRS_ZWRITEENABLE, FALSE},     {D3DRS_ALPHABLENDENABLE, FALSE},
                 {D3DRS_ALPHATESTENABLE, FALSE},   {D3DRS_CULLMODE, D3DCULL_NONE},  {D3DRS_STENCILENABLE, FALSE},
                 {D3DRS_SCISSORTESTENABLE, FALSE}, {D3DRS_FOGENABLE, FALSE},        {D3DRS_LIGHTING, FALSE},
                 {D3DRS_SRGBWRITEENABLE, FALSE},   {D3DRS_COLORWRITEENABLE, 0xF},   {D3DRS_FILLMODE, D3DFILL_SOLID},
                 {D3DRS_CLIPPLANEENABLE, 0},       {D3DRS_SPECULARENABLE, FALSE}};
  for (const auto& s : kStates) dev->SetRenderState(s.state, s.value);
  dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
  dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
  dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
  dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
  dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
  dev->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
  dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
  dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
  dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
  dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
  dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
  dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
  const float w = g_picture_w - 0.5f, h = g_picture_h - 0.5f;
  const float quad[4][6] = {{-0.5f, -0.5f, 0, 1, 0, 0}, {w, -0.5f, 0, 1, 1, 0}, {-0.5f, h, 0, 1, 0, 1}, {w, h, 0, 1, 1, 1}};
  dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
}

void Draw(IDirect3DDevice9* dev, IDirect3DSurface9* bb, bool picture, bool menu) {
  if (!picture && !(menu && ImGui::GetDrawData()->TotalVtxCount)) return;
  IDirect3DStateBlock9* state = nullptr;
  if (FAILED(dev->CreateStateBlock(D3DSBT_ALL, &state))) return;
  // Targets are not part of the state block.
  IDirect3DSurface9 *target = nullptr, *depth = nullptr;
  dev->GetRenderTarget(0, &target);
  dev->GetDepthStencilSurface(&depth);
  dev->SetRenderTarget(0, bb);
  dev->SetDepthStencilSurface(nullptr);
  if (SUCCEEDED(dev->BeginScene())) {
    if (picture) PutPicture(dev);
    if (menu) ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    dev->EndScene();
  }
  if (target) {
    dev->SetRenderTarget(0, target);
    target->Release();
  }
  dev->SetDepthStencilSurface(depth);
  if (depth) depth->Release();
  state->Apply();  // last: SetRenderTarget resets the viewport
  state->Release();
}

void DropPicture() {
  if (g_picture) g_picture->Release();
  g_picture = nullptr;
}

bool KeepPicture(IDirect3DDevice9* dev, IDirect3DSurface9* bb, const D3DSURFACE_DESC& d) {
  if (g_picture && (g_picture_w != d.Width || g_picture_h != d.Height)) DropPicture();
  if (!g_picture && FAILED(dev->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g_picture, nullptr)))
    return false;
  g_picture_w = d.Width, g_picture_h = d.Height;
  IDirect3DSurface9* to = nullptr;
  if (FAILED(g_picture->GetSurfaceLevel(0, &to))) return false;
  const HRESULT hr = dev->StretchRect(bb, nullptr, to, nullptr, D3DTEXF_NONE);
  to->Release();
  return SUCCEEDED(hr);
}

bool WantsHold() { return g_open && options::PauseBattle() && battle::InProgress(); }

// Messages, and a wait up to the next 60th of a second. False when the game is to end.
bool Rest(LARGE_INTEGER* next) {
  LARGE_INTEGER hz, now;
  QueryPerformanceFrequency(&hz);
  next->QuadPart += hz.QuadPart / (GetForegroundWindow() == g_hwnd ? 60 : 10);
  for (;;) {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      if (m.message == WM_QUIT) {
        PostQuitMessage(static_cast<int>(m.wParam));
        return false;
      }
      TranslateMessage(&m);
      DispatchMessageW(&m);
      if (!IsWindow(g_hwnd)) return false;
    }
    QueryPerformanceCounter(&now);
    const long long left = next->QuadPart - now.QuadPart;
    if (left <= 0) {
      if (-left > hz.QuadPart / 10) *next = now;
      return true;
    }
    MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(left * 1000 / hz.QuadPart) + 1, QS_ALLINPUT);
  }
}

// Holds the game inside its Present: the last picture stays and the menu runs on it. Returns
// with a finished back buffer for the game's own Present.
void HoldGame(IDirect3DDevice9* dev, IDirect3DSurface9* bb, const D3DSURFACE_DESC& d) {
  battle::Hold(true);
  LARGE_INTEGER next;
  QueryPerformanceCounter(&next);
  bool alive = true;
  while (WantsHold() && !g_preview && !live::Due()) {
    if (FAILED(dev->Present(nullptr, nullptr, nullptr, nullptr)) || !Rest(&next)) {
      alive = false;  // device lost, or the game is closing: its own business
      break;
    }
    if (battle::Woken()) battle::Hold(true);
    PollPads();
    if (g_open) Build(d);
    Draw(dev, bb, true, g_open);
  }
  if (IsWindow(g_hwnd)) battle::Hold(false);
  if (!alive) LOG("menu: hold ended early");
}

void Present(IDirect3DDevice9* dev) {
  if (!g_init) Init(dev);
  if (!g_init) return;
  IDirect3DSurface9* bb = nullptr;
  if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
  D3DSURFACE_DESC d;
  bb->GetDesc(&d);
  Measure(d);
  PollPads();
  RunBanner();
  if (g_open || ToastUp() || BannerUp()) {
    if (g_preview) --g_preview;
    const bool hold = !g_preview && !live::Due() && WantsHold() && KeepPicture(dev, bb, d);
    Build(d);
    Draw(dev, bb, false, true);
    if (hold && g_open) HoldGame(dev, bb, d);
  }
  if (!g_open) DropPicture();
  bb->Release();
}

void BeforeReset(IDirect3DDevice9*, D3DPRESENT_PARAMETERS&) {
  DropPicture();
  if (g_init) ImGui_ImplDX9_InvalidateDeviceObjects();
}

void AfterReset(IDirect3DDevice9*, HRESULT hr) {
  if (g_init && SUCCEEDED(hr)) ImGui_ImplDX9_CreateDeviceObjects();
}

// A second device: the old one's objects go, the window stays the same.
void Created(IDirect3DDevice9* dev, const D3DPRESENT_PARAMETERS&) {
  if (!g_init) return;
  DropPicture();
  ImGui_ImplDX9_Shutdown();
  ImGui_ImplDX9_Init(dev);
  MakeBackdrops(dev);
}

device::Client Client() {
  device::Client c{"menu", 100};
  c.created = &Created;
  c.before_reset = &BeforeReset;
  c.after_reset = &AfterReset;
  c.present = &Present;
  return c;
}

}  // namespace

void Install() {
  static const device::Client client = Client();
  static bool done = false;
  if (!done) device::Add(client);
  done = true;
}

bool IsOpen() { return g_open; }

void Toast(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  g_toast = buf;
  g_toast_start = GetTickCount();
}

}  // namespace dw5::overlay
