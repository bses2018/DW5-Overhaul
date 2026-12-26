// Loads the built dinput8.dll in a process with its own Direct3D 9 window, as the game would: input
// first, then the device. The window is small, never active, and gets its input from dw5_input.txt
// (script_input.cpp) and from messages posted to it, so it does not disturb whoever uses the computer.
//
//   device_test <folder>          a device is made, reset and presented; the overhaul menu is opened, used
//                                 and closed. <folder> holds dinput8.dll and nothing else.
//   device_test <folder> hold     with the menu_demo DLL: the battle is held while the menu is open
//   device_test <folder> shots <folder for pictures> <width>x<height>...   a picture of every page
//   device_test <folder> banner <folder for pictures> <width>x<height>...   the banner at the start of the game
//   device_test <folder> hd       pictures from the hd folder stand in for the game's textures; hdoff: switched off
//   device_test <folder> all      with every engine fix switched on in the dw5overhaul.ini it writes there. The
//                                 game's code is missing: each fix has to notice, log that and change nothing.
//   device_test <folder> light    the HDR output: what lies above white, a reset, switching it off
// With DW5_TEST_HDR=1 in the environment, any of them with HDR on.
#include <windows.h>
#include <d3d9.h>
#include <dinput.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_failed = 0;
void Check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  std::fflush(stdout);
  if (!ok) ++g_failed;
}

std::string g_dir;
HWND g_window = nullptr;
IDirect3DDevice9* g_dev = nullptr;
D3DPRESENT_PARAMETERS g_pp = {};
IDirectInputDevice8A* g_pad = nullptr;
bool g_drew = true;
int g_frames = 0;

// What the game sees on its pad.
struct Seen {
  bool state[128] = {}, down[128] = {}, up[128] = {}, stick = false, pov = false;
  bool Any() const {
    for (int i = 0; i < 128; ++i)
      if (state[i] || down[i]) return true;
    return stick || pov;
  }
} g_seen;

void ReadPad() {
  if (!g_pad) return;
  DIDEVICEOBJECTDATA ev[10];
  DWORD n = 10;
  if (SUCCEEDED(g_pad->GetDeviceData(sizeof(ev[0]), ev, &n, 0))) {
    for (DWORD i = 0; i < n; ++i) {
      const DWORD o = ev[i].dwOfs - DIJOFS_BUTTON0;
      if (o < 128) (ev[i].dwData & 0x80 ? g_seen.down : g_seen.up)[o] = true;
    }
  }
  DIJOYSTATE2 js = {};
  g_pad->GetDeviceState(sizeof(js), &js);
  for (int i = 0; i < 128; ++i) g_seen.state[i] |= js.rgbButtons[i] != 0;
  g_seen.stick |= std::abs(js.lX) > 5 || std::abs(js.lY) > 5 || std::abs(js.lZ) > 5;
  g_seen.pov |= js.rgdwPOV[0] != 0xFFFFFFFF;
}

constexpr D3DCOLOR kScene = D3DCOLOR_XRGB(118, 92, 60);

void Frame() {  // messages, controls, picture: the game's order
  MSG m;
  while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageA(&m);
  ReadPad();
  const LONG w = g_pp.BackBufferWidth, h = g_pp.BackBufferHeight;
  g_drew &= SUCCEEDED(g_dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kScene, 1, 0));
  g_drew &= SUCCEEDED(g_dev->BeginScene());
  for (LONG i = 0; i < 12; ++i) {  // something to see through the panels
    const D3DRECT r = {w * i / 12, h * (i % 4) / 6, w * i / 12 + w / 20, h - h * (i % 3) / 5};
    g_dev->Clear(1, &r, D3DCLEAR_TARGET, i % 2 ? D3DCOLOR_XRGB(190, 176, 150) : D3DCOLOR_XRGB(52, 66, 84), 1, 0);
  }
  g_drew &= SUCCEEDED(g_dev->EndScene());
  g_drew &= SUCCEEDED(g_dev->Present(nullptr, nullptr, nullptr, nullptr));
  ++g_frames;
}

void Run(int ms) {
  for (const DWORD start = GetTickCount(); GetTickCount() - start < static_cast<DWORD>(ms);) {
    Frame();
    Sleep(8);
  }
}

bool Resize(UINT w, UINT h) {
  g_pp.BackBufferWidth = w, g_pp.BackBufferHeight = h;
  return SUCCEEDED(g_dev->Reset(&g_pp));
}

// The picture just presented (the copy swap effect leaves it in the back buffer).
std::vector<uint32_t> Grab() {
  std::vector<uint32_t> px;
  IDirect3DSurface9 *bb = nullptr, *mem = nullptr;
  g_dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
  const UINT w = g_pp.BackBufferWidth, h = g_pp.BackBufferHeight;
  D3DLOCKED_RECT r{};
  D3DSURFACE_DESC d{};
  if (bb) bb->GetDesc(&d);
  if (d.Format == D3DFMT_A16B16G16R16F) {  // HDR is on, whatever the test asked for
    if (SUCCEEDED(g_dev->CreateOffscreenPlainSurface(w, h, d.Format, D3DPOOL_SYSTEMMEM, &mem, nullptr)) &&
        SUCCEEDED(g_dev->GetRenderTargetData(bb, mem)) && SUCCEEDED(mem->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
      const auto byte = [](uint16_t v) {
        if (v & 0x8000) return 0u;
        const int e = v >> 10;
        const float f = e ? std::ldexp(1 + (v & 0x3FF) / 1024.f, e - 15) : 0;
        return static_cast<uint32_t>(std::min(f, 1.f) * 255 + 0.5f);
      };
      for (UINT y = 0; y < h; ++y)
        for (UINT x = 0; x < w; ++x) {
          const auto* p = reinterpret_cast<const uint16_t*>(static_cast<char*>(r.pBits) + y * r.Pitch) + x * 4;
          px.push_back(0xFF000000 | byte(p[0]) << 16 | byte(p[1]) << 8 | byte(p[2]));
        }
      mem->UnlockRect();
    }
  } else if (SUCCEEDED(g_dev->CreateOffscreenPlainSurface(w, h, g_pp.BackBufferFormat, D3DPOOL_SYSTEMMEM, &mem, nullptr)) &&
      SUCCEEDED(g_dev->GetRenderTargetData(bb, mem)) && SUCCEEDED(mem->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
    px.resize(static_cast<size_t>(w) * h);
    for (UINT y = 0; y < h; ++y) std::memcpy(&px[static_cast<size_t>(y) * w], static_cast<char*>(r.pBits) + y * r.Pitch, w * 4);
    mem->UnlockRect();
  }
  if (mem) mem->Release();
  if (bb) bb->Release();
  return px;
}

bool SaveBmp(const std::string& path) {
  const std::vector<uint32_t> px = Grab();
  if (px.empty()) return false;
  BITMAPFILEHEADER f = {0x4D42, 0, 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
  BITMAPINFOHEADER i = {sizeof(i), static_cast<LONG>(g_pp.BackBufferWidth), -static_cast<LONG>(g_pp.BackBufferHeight), 1, 32};
  f.bfSize = f.bfOffBits + static_cast<DWORD>(px.size() * 4);
  FILE* out = std::fopen(path.c_str(), "wb");
  if (!out) return false;
  std::fwrite(&f, sizeof(f), 1, out);
  std::fwrite(&i, sizeof(i), 1, out);
  std::fwrite(px.data(), 4, px.size(), out);
  return std::fclose(out) == 0;
}

// Is the menu on the picture? Its bar is on the right, where the bare scene has just its three colours.
bool MenuShown() {
  const std::vector<uint32_t> px = Grab();
  if (px.empty()) return false;
  const UINT w = g_pp.BackBufferWidth, h = g_pp.BackBufferHeight;
  int other = 0;
  for (UINT y = h / 4; y < h; y += h / 40) {
    const uint32_t c = px[static_cast<size_t>(y) * w + w - 3] & 0xFFFFFF;
    other += c != (kScene & 0xFFFFFF) && c != 0xBEB096 && c != 0x344254;
  }
  return other > 25;
}

void Script(const std::string& commands, int ms) {
  const std::string path = g_dir + "\\dw5_input.txt", tmp = path + ".tmp";
  std::ofstream(tmp) << commands;
  MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
  g_seen = {};
  Run(ms + 150);
}

void Key(WPARAM vk, bool sys = false) {  // to our own window only
  const LPARAM scan = static_cast<LPARAM>(MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC)) << 16 | 1;
  const bool extended = vk == VK_NEXT || vk == VK_PRIOR || vk == VK_DOWN || vk == VK_UP || vk == VK_RIGHT || vk == VK_LEFT || vk == VK_DELETE;
  const LPARAM lp = scan | (extended ? 1 << 24 : 0);
  PostMessageA(g_window, sys ? WM_SYSKEYDOWN : WM_KEYDOWN, vk, lp);
  Run(40);
  PostMessageA(g_window, sys ? WM_SYSKEYUP : WM_KEYUP, vk, lp | 0xC0000000);
  Run(60);
}

std::string File(const std::string& name) {
  std::ifstream f(g_dir + "\\" + name, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
int Logged(const std::string& text) {
  const std::string log = File("dw5overhaul.log");
  int n = 0;
  for (size_t at = 0; (at = log.find(text, at)) != std::string::npos; ++at) ++n;
  return n;
}
bool Opened() { return Logged("menu: opened") > Logged("menu: closed"); }
std::string Ini(const char* section, const char* key) {
  char v[100] = {};
  GetPrivateProfileStringA(section, key, "(none)", v, sizeof(v), (g_dir + "\\dw5overhaul.ini").c_str());
  return v;
}

// A player's file: a few keys only, comments, keys the DLL does not know, sticks moved to other numbers.
const char kIni[] =
    "; my own notes\r\n[text]\r\nenglish=1\r\nmy_key=keep me\r\nfont=Comic Sans MS\r\n\r\n[controller]\r\nprompts=playstation\r\n"
    "; about rumble\r\nrumble=1\r\n[buttons]\r\nLS=20\r\nRS=-1\r\n[other]\r\nx=1\r\n[menu]\r\ngroups=16384\r\n[Camera]\r\nright_stick=1\r\n";

std::string g_ini;  // the file as it was before the menu was used

// The top is left out: overlays of other programs (frame counters) write there.
bool Same(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
  if (a.size() != b.size() || a.empty()) return false;
  int n = 0, x0 = 1 << 20, y0 = x0, x1 = 0, y1 = 0;
  for (size_t i = a.size() * 3 / 10; i < a.size(); ++i) {
    if (((a[i] ^ b[i]) & 0xFFFFFF) == 0) continue;
    const int x = static_cast<int>(i % g_pp.BackBufferWidth), y = static_cast<int>(i / g_pp.BackBufferWidth);
    ++n, x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
  }
  if (n) std::printf("      %d pixels differ, %d,%d to %d,%d\n", n, x0, y0, x1, y1);
  return n == 0;
}

void MenuChecks() {
  g_ini = File("dw5overhaul.ini");
  Script("WAIT 200\n", 200);
  Check(!g_seen.Any(), "the pad is quiet with nothing pressed");
  Script("A 100\n", 100);
  Check(g_seen.down[0] && g_seen.up[0] && g_seen.state[0], "the game sees A before the menu is open");
  Check(!Opened() && !MenuShown(), "the menu is closed at first");

  Script("LS+RS 100\n", 100);
  Check(Opened() && MenuShown(), "L3+R3 opens the menu, with both moved to other button numbers");
  Script("Y 60\nBACK 60\nRT 60\nLT 60\nSTICK 0 1 60\nRSTICK 1 0 60\nUP 60\n", 900);
  Check(!g_seen.Any(), "the game sees a quiet pad while the menu is open");
  Check(Opened(), "the menu is still open");

  // Display, Graphics, then Controls: the bar of "Controller", icons, confirm, rumble, dead zone, d-pad.
  std::string keys = "RB 60\nWAIT 60\nRB 60\nWAIT 60\n";
  for (int i = 0; i < 4; ++i) keys += "DOWN 60\nWAIT 30\n";
  Script(keys + "RIGHT 60\nWAIT 30\nUP 60\nWAIT 30\nLEFT 60\nWAIT 700\n", 3200);
  Check(!g_seen.Any(), "changing settings does not reach the game");
  Check(Ini("controller", "stick_deadzone") == "0.16", "dead zone one step up in the ini: " + Ini("controller", "stick_deadzone"));
  Check(Ini("controller", "rumble") == "0", "rumble off in the ini: " + Ini("controller", "rumble"));
  Check(Resize(1024, 768), "device is reset while the menu is open");
  Run(100);
  Check(Opened() && MenuShown(), "the menu is still there after the reset");
  Script("X 60\nWAIT 700\n", 900);
  Check(Ini("controller", "rumble") == "1", "X puts rumble back to its default: " + Ini("controller", "rumble"));

  Script("B 500\n", 300);
  Check(!Opened() && !MenuShown(), "B closes the menu");
  Run(300);
  Check(!g_seen.Any(), "the B that closed it does not reach the game");
  Script("B 100\n", 100);
  Check(g_seen.down[1] && g_seen.up[1], "the next B does");

  Key(VK_F10, true);
  Check(Opened() && MenuShown(), "F10 opens the menu");
  Key(VK_F10, true);
  Check(!Opened(), "F10 closes it");
  Key(VK_F10);
  Key(VK_NEXT);  // from Controls, the page last open, to Game
  // The bar of "English text", text scale, the bar of "Typeface" (open in this ini), typeface, size, weight.
  Key(VK_DOWN), Key(VK_DOWN), Key(VK_DOWN), Key(VK_DOWN), Key(VK_RIGHT), Key(VK_DOWN), Key(VK_LEFT);
  Key(VK_ESCAPE);
  Check(!Opened(), "Esc closes it");
  Check(Ini("text", "font_size") == "20.5" && Ini("text", "font_weight") == "500",
        "size and weight changed with the keyboard: " + Ini("text", "font_size") + ", " + Ini("text", "font_weight"));

  const std::string ini = File("dw5overhaul.ini");
  std::string left = ini;  // take out what was changed: the rest must be the file as it was
  bool all = true;
  for (const std::string s : {"stick_deadzone=0.16\r\n", "font_size=20.5\r\n", "font_weight=500\r\n"}) {
    const size_t at = left.find(s);
    all &= at != std::string::npos;
    if (at != std::string::npos) left.erase(at, s.size());
  }
  Check(all && left == g_ini, "the rest of the ini, comments too, is as it was");
  if (left != g_ini) std::printf("%s\n", ini.c_str());

  // Drop-downs: the bar keeps the focus, closed ones are skipped, and the ini remembers them.
  Key(VK_F10, true);
  Run(300);  // the side bar slides in
  const std::vector<uint32_t> before = Grab();
  Key(VK_RETURN);
  Run(800);
  Check(Ini("menu", "groups") == "20480", "Enter on its bar closes a group: " + Ini("menu", "groups"));
  Check(Grab() != before, "and that is seen");
  Key(VK_RETURN);
  Run(800);
  Check(Ini("menu", "groups") == "16384", "Enter again opens it, the bar was still in focus: " + Ini("menu", "groups"));
  Check(Same(Grab(), before), "the page is as it was, not scrolled either");
  Key(VK_LEFT);
  Key(VK_DOWN);  // at once, while it still closes
  Key(VK_LEFT);
  Run(800);
  Check(Ini("menu", "groups") == "4096", "Left closes it, Down goes to the next bar: " + Ini("menu", "groups"));
  Key(VK_RIGHT);
  Key(VK_UP);
  Key(VK_RIGHT);
  Run(800);
  Check(Ini("menu", "groups") == "16384", "Right opens both: " + Ini("menu", "groups"));
  Check(Same(Grab(), before), "the page is as it was again");
  Key(VK_ESCAPE);
  Check(!Opened(), "Esc closes the menu");
}

void HoldChecks() {
  // Long presses: with its window in the background the held game looks at the pads ten times a second.
  Script("LS+RS 200\nWAIT 900\nDOWN 200\nWAIT 900\nDOWN 200\nWAIT 900\nLEFT 200\nWAIT 900\nB 200\n", 500);  // Present returns when the menu lets go
  const int during = g_frames;
  Run(300);
  Check(!Opened() && !MenuShown(), "the menu opened and closed while the game was held");
  Check(Logged("hold on") == 2 && Logged("hold off") == 2, "held, let go for a changed setting, held again, let go at the end");
  std::string saw;
  for (int i = 0; i < 128; ++i)
    if (g_seen.down[i] || g_seen.state[i]) saw += " " + std::to_string(i) + (g_seen.up[i] ? "" : " (not released)");
  std::printf("      buttons the game saw:%s\n", saw.c_str());  // the sticks' click itself is over before the menu knows
  Check(!g_seen.down[1] && !g_seen.state[1] && !g_seen.pov, "the game saw neither the d-pad nor the closing B");
  std::printf("      %d frames drawn by the game until it closed\n", during);
  Check(g_drew, "frames are drawn");
}

void Shots(const std::string& to, const std::vector<std::string>& sizes) {
  for (const std::string& size : sizes) {
    UINT w = 0, h = 0;
    if (std::sscanf(size.c_str(), "%ux%u", &w, &h) != 2 || !Resize(w, h)) {
      Check(false, "size " + size);
      continue;
    }
    Run(60);
    if (!Opened()) SaveBmp(to + "\\" + size + "_toast.bmp");
    Key(VK_F10, true);
    Run(250);
    for (int page = 0; page < 4; ++page) {
      Key(VK_DOWN);
      Check(SaveBmp(to + "\\" + size + "_" + std::to_string(page) + ".bmp"), size + " page " + std::to_string(page));
      if (page == 0) {  // a list open, then the end of the page
        Key(VK_RETURN);
        SaveBmp(to + "\\" + size + "_list.bmp");
        Key(VK_ESCAPE);
      }
      if (page == 1) {
        for (int i = 0; i < 12; ++i) Key(VK_DOWN);
        SaveBmp(to + "\\" + size + "_end.bmp");
      }
      if (page == 3) {  // a group on its way, and closed
        Key(VK_UP);
        PostMessageA(g_window, WM_KEYDOWN, VK_RETURN, 1);
        Run(60);
        SaveBmp(to + "\\" + size + "_moving.bmp");
        PostMessageA(g_window, WM_KEYUP, VK_RETURN, 0xC0000001);
        Run(400);
        SaveBmp(to + "\\" + size + "_closed.bmp");
      }
      Key(VK_NEXT);
    }
    Key(VK_F10, true);
  }
}

// The banner at the start of the game, in the buttons of the ini's prompts. Runs before anything else is drawn.
bool BannerShown() {  // the sky of the banner at the top left, where the bare scene is one of its colours
  const std::vector<uint32_t> px = Grab();
  if (px.empty()) return false;
  int other = 0;
  for (UINT x = 60; x < 260; x += 5) {
    const uint32_t c = px[static_cast<size_t>(g_pp.BackBufferHeight / 24) * g_pp.BackBufferWidth + x] & 0xFFFFFF;
    other += c != (kScene & 0xFFFFFF) && c != 0xBEB096 && c != 0x344254;
  }
  return other > 25;
}

void BannerChecks(const std::string& to, const std::vector<std::string>& sizes) {
  const std::string name = Ini("controller", "prompts");
  const bool wanted = Ini("menu", "banner") != "0";
  Run(500);
  Check(BannerShown() == wanted, wanted ? "the banner is there at the start" : "switched off: no banner");
  if (!wanted) return;
  for (const std::string& size : sizes) {
    UINT w = 0, h = 0;
    if (std::sscanf(size.c_str(), "%ux%u", &w, &h) != 2 || !Resize(w, h)) {
      Check(false, "size " + size);
      continue;
    }
    Run(60);
    Check(SaveBmp(to + "\\" + size + "_" + name + ".bmp"), size + " " + name);
  }
  Resize(1280, 720);
  if (name == "keyboard") {  // with a controller plugged in as well; then the menu ends it
    std::ofstream(g_dir + "\\dw5_input.tmp") << "WAIT 600\n";
    MoveFileExA((g_dir + "\\dw5_input.tmp").c_str(), (g_dir + "\\dw5_input.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
    Run(400);
    SaveBmp(to + "\\1280x720_keyboard_and_pad.bmp");
    Run(500);
    Key(VK_F10, true);
    Check(Opened() && MenuShown(), "F10 opens the menu");
    Key(VK_F10, true);
    Run(100);
    Check(!Opened() && !BannerShown(), "the menu is closed again and the banner does not come back");
    return;
  }
  Check(BannerShown(), "still there");
  Sleep(9000);  // no pictures: does not count
  Run(200);
  Check(BannerShown(), "a wait without pictures does not use it up");
  for (int i = 0; i < 110 && BannerShown(); ++i) Run(100);
  Check(!BannerShown(), "gone after its time");
  Script("LS+RS 100\n", 100);
  Check(Opened() && MenuShown(), "L3+R3 opens the menu");
  Check(!g_seen.Any(), "and the game saw neither click");
  Script("LS+RS 100\n", 300);
  Check(!Opened() && !g_seen.Any(), "L3+R3 closes it, unseen as well");
  Script("RS 60\n", 300);
  Check(g_seen.down[9] && g_seen.up[9] && !g_seen.down[8], "a short click of the right stick alone reaches the game");
  Script("RS 400\n", 600);
  Check(g_seen.down[9] && g_seen.up[9], "a long one too");
}

// ---- pictures from the hd folder ----
// A DXT5 picture of one colour.
std::vector<uint8_t> OneColour(UINT w, UINT h, uint16_t rgb565) {
  std::vector<uint8_t> b(w * h);
  for (size_t i = 0; i < b.size(); i += 16) b[i] = b[i + 1] = 0xFF, std::memcpy(&b[i + 8], &rgb565, 2), std::memcpy(&b[i + 10], &rgb565, 2);
  return b;
}
constexpr uint16_t kRed = 0xF800, kGreen = 0x07E0, kBlue = 0x001F, kWhite = 0xFFFF;

// 256x128 in the hd folder for the picture of 64x32 in one colour; its levels one after the other.
void WriteHd(uint16_t game, std::initializer_list<uint16_t> levels) {
  uint32_t crc = ~0u;
  for (uint8_t v : OneColour(64, 32, game)) {
    crc ^= v;
    for (int k = 0; k < 8; ++k) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
  }
  char name[60];
  std::snprintf(name, sizeof(name), "\\hd\\%08x_64x32.dds", ~crc);
  CreateDirectoryA((g_dir + "\\hd").c_str(), nullptr);
  uint32_t head[32] = {0x20534444, 124, 0x81007, 128, 256, 256 * 128, 0, 1};
  head[19] = 32, head[20] = 4, head[21] = D3DFMT_DXT5, head[27] = 0x1000;
  head[7] = static_cast<uint32_t>(levels.size());
  std::ofstream f(g_dir + name, std::ios::binary);
  f.write(reinterpret_cast<const char*>(head), sizeof(head));
  UINT w = 256, h = 128;
  for (uint16_t colour : levels) {
    const std::vector<uint8_t> level = OneColour(w, h, colour);
    f.write(reinterpret_cast<const char*>(level.data()), static_cast<std::streamsize>(level.size()));
    w /= 2, h /= 2;
  }
}

// The same for a surface of the 3D picture: 128x64, DXT1, all levels down to one texel, the first one in another colour.
constexpr uint16_t kYellow = 0xFFE0;
void WriteHdWorld(uint16_t game) {
  WriteHd(game, {kRed});  // for the name
  uint32_t crc = ~0u;
  for (uint8_t v : OneColour(64, 32, game)) {
    crc ^= v;
    for (int k = 0; k < 8; ++k) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
  }
  char name[60];
  std::snprintf(name, sizeof(name), "\\hd\\%08x_64x32.dds", ~crc);
  uint32_t head[32] = {0x20534444, 124, 0xA1007, 64, 128, 128 * 64 / 2, 0, 8};
  head[19] = 32, head[20] = 4, head[21] = D3DFMT_DXT1, head[27] = 0x401008;
  std::ofstream f(g_dir + name, std::ios::binary);
  f.write(reinterpret_cast<const char*>(head), sizeof(head));
  for (UINT level = 0; level < 8; ++level) {
    const uint16_t c = level ? kBlue : kRed, block[4] = {c, c, 0, 0};
    for (UINT n = std::max(1u, (128u >> level) / 4) * std::max(1u, (64u >> level) / 4); n; --n) f.write(reinterpret_cast<const char*>(block), 8);
  }
}

void Fill(IDirect3DTexture9* t, uint16_t colour) {
  for (UINT level = 0; level < t->GetLevelCount(); ++level) {
    D3DLOCKED_RECT r;
    if (FAILED(t->LockRect(level, &r, nullptr, 0))) return;
    const UINT w = 64 >> level, h = 32 >> level;
    const std::vector<uint8_t> b = OneColour(w, h, colour);
    for (UINT y = 0; y < h / 4; ++y) std::memcpy(static_cast<char*>(r.pBits) + y * r.Pitch, &b[static_cast<size_t>(y) * w * 4], w * 4);
    t->UnlockRect(level);
  }
}

uint32_t Drawn(IDirect3DTexture9* t, float part = 1) {  // the colour in the middle; of a drawing over a part of the picture
  struct V { float x, y, z, rhw, u, v; };
  const float w = static_cast<float>(g_pp.BackBufferWidth), h = static_cast<float>(g_pp.BackBufferHeight);
  const float cx = w / 2, cy = h / 2, x = cx * part, y = cy * part;
  const V v[] = {{cx - x, cy - y, 0, 1, 0, 0}, {cx + x, cy - y, 0, 1, 1, 0}, {cx - x, cy + y, 0, 1, 0, 1}, {cx + x, cy + y, 0, 1, 1, 1}};
  g_dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0);
  g_dev->BeginScene();
  g_dev->SetRenderState(D3DRS_LIGHTING, FALSE);
  g_dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
  g_dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
  g_dev->SetTexture(0, t);
  g_dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(V));
  g_dev->SetTexture(0, nullptr);
  g_dev->EndScene();
  const std::vector<uint32_t> px = Grab();
  g_dev->Present(nullptr, nullptr, nullptr, nullptr);
  return px.empty() ? 1 : px[px.size() / 2 + g_pp.BackBufferWidth / 2] & 0xFFFFFF;
}

void HdChecks(bool on) {
  const uint32_t red = on ? 0xFF0000 : 0x00FF00;
  IDirect3DTexture9 *t = nullptr, *other = nullptr;
  const auto make = [](IDirect3DTexture9** to) { return SUCCEEDED(g_dev->CreateTexture(64, 32, 4, 0, D3DFMT_DXT5, D3DPOOL_MANAGED, to, nullptr)); };
  Check(make(&t) && make(&other), "two textures are made");
  if (!t || !other) return;
  Fill(t, kGreen), Fill(other, kBlue);
  Check(Drawn(t) == red, on ? "the larger picture is drawn" : "switched off: the game's own picture is drawn");
  Check(Drawn(other) == 0x0000FF, "a picture without a larger one stays");
  Check(Resize(1024, 640) && Drawn(t) == red, "the same after a reset");
  Fill(t, kBlue);
  Check(Drawn(t) == 0x0000FF, "filled with something else: its own picture");
  Fill(t, kGreen), Fill(other, kGreen);
  Check(Drawn(t) == red && Drawn(other) == red, "two textures with the same picture");
  if (on) {  // 1024x640: a tenth is 102x64, with 256x128 at 2.5 and 2 pixels to one, so its second level is taken
    const auto state = [](D3DSAMPLERSTATETYPE what) {
      DWORD v = 99;
      g_dev->GetSamplerState(0, what, &v);
      return v;
    };
    const DWORD filter = state(D3DSAMP_MIPFILTER);
    Fill(t, kWhite);
    Check(Drawn(t) == 0xFF0000, "a picture with smaller levels: drawn large, the full one");
    const uint32_t tenth = Drawn(t, 0.1f), least = Drawn(t, 0.02f);
    Check((tenth >> 8 & 0xFF) > 0x80 && (tenth & 0xFF) < 0x40, "drawn small, mostly the second level");
    Check(least == 0x0000FF, "drawn very small, the last level");
    g_dev->SetTexture(0, t);
    Check(state(D3DSAMP_MIPFILTER) == D3DTEXF_LINEAR && state(D3DSAMP_MIPMAPLODBIAS) != 0, "the levels are in use");
    g_dev->SetTexture(0, other);
    Check(state(D3DSAMP_MIPFILTER) == filter && state(D3DSAMP_MIPMAPLODBIAS) == 0, "another picture has the game's own filter again");
    g_dev->SetTexture(0, t);
    g_dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_POINT);
    g_dev->SetTexture(0, other);
    Check(state(D3DSAMP_MIPFILTER) == D3DTEXF_POINT, "also one the game has set meanwhile");
    g_dev->SetSamplerState(0, D3DSAMP_MIPFILTER, filter);
    g_dev->SetTexture(0, nullptr);
    Check(Drawn(t, 0.1f) == tenth && Resize(1280, 720) && Resize(1024, 640) && Drawn(t, 0.1f) == tenth, "the same after a reset");
    Fill(t, kYellow);
    Check(Drawn(t) == 0xFF0000 && Drawn(t, 0.01f) == 0x0000FF, "a surface of the 3D picture, DXT1, all its levels");
    g_dev->SetTexture(0, t);
    Check(state(D3DSAMP_MIPFILTER) == D3DTEXF_LINEAR && state(D3DSAMP_MIPMAPLODBIAS) == 0, "its levels are used without a shift");
    g_dev->SetTexture(0, nullptr);
    Fill(t, kGreen);
    for (int i = 0; i < 20; ++i) g_dev->Present(nullptr, nullptr, nullptr, nullptr), Sleep(5);  // time to read ahead
    Check(Drawn(t) == red, "one that was read ahead");
  }
  D3DSURFACE_DESC d;
  Check(SUCCEEDED(t->GetLevelDesc(0, &d)) && d.Width == 64 && d.Height == 32, "the game sees the size it knows");
  Check(t->Release() == 0 && other->Release() == 0, "both are released");
  bool fine = true;
  for (int i = 0; i < 300; ++i) {  // textures come and go, at the same addresses too
    IDirect3DTexture9* a = nullptr;
    if (!(fine &= make(&a))) break;
    Fill(a, i % 3 ? kGreen : kBlue);
    fine &= Drawn(a) == (i % 3 ? red : 0x0000FF);
    fine &= a->Release() == 0;
  }
  Check(fine, "300 textures one after the other");
  Check(Resize(1280, 720), "nothing is left over that would stop a reset");
  Check(Logged("cannot use") == 0, "no complaints in the log");
}

// White, with as much light again on top, and what the output makes of it.
float Shown(int times) {
  struct V { float x, y, z, rhw; D3DCOLOR c; };
  const float w = static_cast<float>(g_pp.BackBufferWidth), h = static_cast<float>(g_pp.BackBufferHeight);
  const V v[4] = {{0, 0, 0, 1, 0xFFFFFFFF}, {w, 0, 0, 1, 0xFFFFFFFF}, {0, h, 0, 1, 0xFFFFFFFF}, {w, h, 0, 1, 0xFFFFFFFF}};
  std::ofstream(g_dir + "\\dw5_input.tmp") << "OUTPUT\n";
  MoveFileExA((g_dir + "\\dw5_input.tmp").c_str(), (g_dir + "\\dw5_input.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
  const int before = Logged("in the middle");
  for (int i = 0; i < 60 && Logged("in the middle") == before; ++i) {
    g_dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(128, 128, 128), 1, 0);
    g_dev->BeginScene();
    if (times) g_dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0);
    g_dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    g_dev->SetTexture(0, nullptr);
    g_dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
    g_dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    g_dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    g_dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    g_dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    g_dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    for (int k = 0; k < times; ++k) g_dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(V));
    g_dev->EndScene();
    if (FAILED(g_dev->Present(nullptr, nullptr, nullptr, nullptr))) return -1;
    Sleep(8);
  }
  const std::string log = File("dw5overhaul.log");
  const size_t at = log.rfind("hdr: shows ");
  return at == std::string::npos ? -1 : static_cast<float>(std::atof(log.c_str() + at + 11));
}

void LightChecks() {
  Check(Logged("ex: device") == 1 && Logged("given up") == 0 && Logged("could not be shown") == 0, "the output is in use");
  const bool screen = Logged("the screen is HDR") > 0;
  const auto near_to = [](float a, float b) { return std::fabs(a - b) < b * 0.02f; };
  const auto say = [](const char* what, float v) { return std::string(what) + ": " + std::to_string(v) + " nits"; };
  const float grey = Shown(0), white = Shown(1), twice = Shown(2), much = Shown(12);
  if (screen) {
    Check(near_to(grey, 200 * std::pow(128 / 255.f, 2.2f)), say("grey", grey));
    Check(near_to(white, 200), say("white is paper white", white));
    Check(near_to(twice, 200 * (1 + 4 * (1 - std::exp(-0.25f)))), say("light on top of white", twice));
    Check(much > twice * 1.5f && much <= 1000, say("very bright, below the peak", much));
  } else {
    std::printf("      this screen is not in HDR: %.0f %.0f %.0f %.0f nits\n", grey, white, twice, much);
    Check(near_to(white, 80) && near_to(twice, 80), "white is Windows' white, nothing above it");
  }
  Check(Resize(1024, 640) && near_to(Shown(1), white) && Resize(1280, 720) && near_to(Shown(2), twice), "the same after two resets");
  Check(Logged("output now 1024x640") == 1 && Logged("output now 1280x720") == 2, "the output has followed");
  std::ofstream(g_dir + "\\dw5_input.txt") << "SET HDR enabled 0\n";
  Run(300);
  const float off = Shown(2), off_white = Shown(1);
  Check(near_to(off, off_white) && off_white > 60, say("switched off: cut at Windows' white", off));
  // Pictures of the screen's size keep the light, others are as the game asked.
  IDirect3DTexture9 *full = nullptr, *small_one = nullptr, *managed = nullptr;
  g_dev->CreateTexture(1280, 720, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &full, nullptr);
  g_dev->CreateTexture(320, 180, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &small_one, nullptr);
  D3DSURFACE_DESC a{}, b{};
  if (full) full->GetLevelDesc(0, &a);
  if (small_one) small_one->GetLevelDesc(0, &b);
  Check(a.Format == D3DFMT_A16B16G16R16F && b.Format == D3DFMT_A8R8G8B8, "only pictures of the whole screen are float");
  if (full) full->Release();
  if (small_one) small_one->Release();
  // The game fills its textures once and expects them to live through a reset.
  bool kept = SUCCEEDED(g_dev->CreateTexture(64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &managed, nullptr));
  D3DLOCKED_RECT r{};
  if (kept && SUCCEEDED(managed->LockRect(0, &r, nullptr, 0))) {
    for (int y = 0; y < 64; ++y) std::memset(static_cast<char*>(r.pBits) + y * r.Pitch, y + 1, 256);
    managed->UnlockRect(0);
  }
  kept = kept && Resize(800, 600) && Resize(1280, 720) && SUCCEEDED(managed->LockRect(0, &r, nullptr, D3DLOCK_READONLY));
  for (int y = 0; kept && y < 64; ++y) kept = static_cast<char*>(r.pBits)[y * r.Pitch + 77] == y + 1;
  Check(kept, "a texture keeps its content through a reset");
  if (managed) managed->UnlockRect(0), managed->Release();
}

BOOL CALLBACK FirstPad(LPCDIDEVICEINSTANCEA d, LPVOID guid) {
  *static_cast<GUID*>(guid) = d->guidInstance;
  return DIENUM_STOP;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string mode = argc > 2 ? argv[2] : "";
  // Leave the real controllers alone: the presses come from the script.
  for (const char* v : {"SDL_JOYSTICK_HIDAPI", "SDL_JOYSTICK_RAWINPUT", "SDL_XINPUT_ENABLED", "SDL_JOYSTICK_DIRECTINPUT",
                        "SDL_JOYSTICK_WGI", "SDL_JOYSTICK_GAMEINPUT"})
    SetEnvironmentVariableA(v, "0");
  IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
  char dir[MAX_PATH] = {};  // complete: Windows looks beside this program first for a relative one
  GetFullPathNameA(argv[1], MAX_PATH, dir, nullptr);
  g_dir = dir;
  if (GetFileAttributesA((g_dir + "\\dw5overhaul.ini").c_str()) == INVALID_FILE_ATTRIBUTES)
    std::ofstream(g_dir + "\\dw5overhaul.ini", std::ios::binary) << kIni;
  if (mode == "hold") WritePrivateProfileStringA("menu", "pause", "1", (g_dir + "\\dw5overhaul.ini").c_str());
  if (mode == "all") {
    const char* const on[][3] = {{"Diagnostics", "fault_log", "1"}, {"Diagnostics", "frame_log", "1"},
                                 {"Display", "dpi_aware", "1"},     {"Display", "resolution", "native"},
                                 {"Display", "borderless", "1"},    {"Display", "wide_view", "1"},
                                 {"Display", "hud_fit", "1"},       {"Display", "field_of_view", "1.2"},
                                 {"Display", "precise_60", "1"},    {"Antialiasing", "msaa", "4x"},
                                 {"Antialiasing", "anisotropic", "16x"}, {"Antialiasing", "post_aa", "2"},
                                 {"Shadows", "map_size", "4096"},      {"Shadows", "stable", "1"},
                                 {"Camera", "right_stick", "1"}};
    for (const auto& s : on) WritePrivateProfileStringA(s[0], s[1], s[2], (g_dir + "\\dw5overhaul.ini").c_str());
  }
  const bool hd = mode == "hd" || mode == "hdoff";
  if (mode == "light" || GetEnvironmentVariableA("DW5_TEST_HDR", nullptr, 0)) {
    for (const auto& s : {std::array{"enabled", "1"}, std::array{"paper_white", "200"}, std::array{"peak_brightness", "1000"}})
      WritePrivateProfileStringA("HDR", s[0], s[1], (g_dir + "\\dw5overhaul.ini").c_str());
  }
  if (hd) {
    WriteHd(kGreen, {kRed});
    WriteHd(kWhite, {kRed, kGreen, kBlue});
    WriteHdWorld(kYellow);
    WritePrivateProfileStringA("Textures", "hd_labels", mode == "hd" ? "1" : "0", (g_dir + "\\dw5overhaul.ini").c_str());
  }
  HMODULE dll = LoadLibraryA((g_dir + "\\dinput8.dll").c_str());
  Check(d3d && dll, "Direct3D and the DLL load");
  if (!d3d || !dll) return 1;
  if (const auto demo = reinterpret_cast<void (*)()>(GetProcAddress(dll, "MenuDemo"))) demo();
  auto create = reinterpret_cast<decltype(&DirectInput8Create)>(GetProcAddress(dll, "DirectInput8Create"));
  IDirectInput8A* di = nullptr;
  Check(create && SUCCEEDED(create(GetModuleHandleA(nullptr), 0x800, IID_IDirectInput8A, reinterpret_cast<void**>(&di), nullptr)), "input starts");
  if (!di) return 1;

  WNDCLASSA wc{};
  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = GetModuleHandleA(nullptr);
  wc.lpszClassName = "device_test";
  RegisterClassA(&wc);
  g_window = CreateWindowExA(WS_EX_NOACTIVATE, "device_test", "device_test", WS_OVERLAPPEDWINDOW, 50, 50, 480, 300, nullptr, nullptr, wc.hInstance, nullptr);
  if (!GetEnvironmentVariableA("DW5_TEST_HIDDEN", nullptr, 0)) ShowWindow(g_window, SW_SHOWNOACTIVATE);  // set while somebody plays

  GUID guid = {};
  di->EnumDevices(DI8DEVCLASS_GAMECTRL, FirstPad, &guid, DIEDFL_ATTACHEDONLY);
  Check(SUCCEEDED(di->CreateDevice(guid, &g_pad, nullptr)) && g_pad, "the game gets a pad");
  if (g_pad) {
    DIPROPRANGE range = {{sizeof(DIPROPRANGE), sizeof(DIPROPHEADER), 0, DIPH_DEVICE}, -255, 255};  // as the game does
    g_pad->SetProperty(DIPROP_RANGE, &range.diph);
  }

  g_pp.BackBufferWidth = 960, g_pp.BackBufferHeight = 540, g_pp.BackBufferFormat = D3DFMT_X8R8G8B8, g_pp.BackBufferCount = 1;
  g_pp.SwapEffect = D3DSWAPEFFECT_COPY, g_pp.hDeviceWindow = g_window, g_pp.Windowed = TRUE;
  g_pp.EnableAutoDepthStencil = TRUE, g_pp.AutoDepthStencilFormat = D3DFMT_D24S8;
  g_pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  Check(SUCCEEDED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, g_window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &g_pp, &g_dev)) && g_dev, "device is created");
  if (!g_dev) return 1;
  Run(150);
  if (mode == "shots" && argc > 4) {
    Shots(argv[3], std::vector<std::string>(argv + 4, argv + argc));
  } else if (mode == "banner" && argc > 4) {
    BannerChecks(argv[3], std::vector<std::string>(argv + 4, argv + argc));
  } else {
    Check(Resize(1280, 720), "device is reset at another size");
    if (mode == "hold") HoldChecks();
    else if (mode == "light") LightChecks();
    else if (hd) HdChecks(mode == "hd");
    else MenuChecks();
  }
  Check(g_drew, "all frames were drawn");
  std::printf("%d failed\n", g_failed);
  std::fflush(stdout);
  // As the game quits: the device and the DLL are still there. Has to end by itself, tests.sh stops it otherwise.
  if (mode == "quit") ExitProcess(g_failed ? 1 : 0);
  TerminateProcess(GetCurrentProcess(), g_failed ? 1 : 0);
}
