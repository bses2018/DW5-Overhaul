// The overhaul menu without a window, a graphics device or the game: the menu's own code runs, its input
// comes from this file, and the pictures are filled in by the processor. Also checks the filter that
// keeps the keyboard and mouse from the game, against a made-up device.
//
//   menu_test                                         the checks
//   menu_test pictures <folder> <width>x<height>...   a BMP of every page, with made-up settings on all of them
//   menu_test shipped <folder> <width>x<height>...    the same with the real settings only
//   menu_test ini                                     loads the ini next to this program, prints the settings
#include "../src/menu/overlay.cpp"  // for its insides

#include <chrono>
#include <deque>
#include <fstream>
#include <sstream>

// ---- in place of the graphics and window backends, the pads, the hooks and the game ------------------------
void ImGui_ImplDX9_Shutdown() {}
bool ImGui_ImplDX9_Init(IDirect3DDevice9*) { return true; }
void ImGui_ImplDX9_NewFrame() {}
void ImGui_ImplDX9_RenderDrawData(ImDrawData*) {}
bool ImGui_ImplDX9_CreateDeviceObjects() { return true; }
void ImGui_ImplDX9_InvalidateDeviceObjects() {}
bool ImGui_ImplWin32_Init(void*) { return true; }
void ImGui_ImplWin32_NewFrame() { ImGui::GetIO().DeltaTime = 1 / 60.f; }
LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT msg, WPARAM wp, LPARAM) {
  static const std::map<WPARAM, ImGuiKey> kKeys = {{VK_UP, ImGuiKey_UpArrow},     {VK_DOWN, ImGuiKey_DownArrow},
                                                   {VK_LEFT, ImGuiKey_LeftArrow}, {VK_RIGHT, ImGuiKey_RightArrow},
                                                   {VK_RETURN, ImGuiKey_Enter},   {VK_ESCAPE, ImGuiKey_Escape},
                                                   {VK_PRIOR, ImGuiKey_PageUp},   {VK_NEXT, ImGuiKey_PageDown},
                                                   {VK_DELETE, ImGuiKey_Delete}};
  if (const auto it = kKeys.find(wp); it != kKeys.end() && (msg == WM_KEYDOWN || msg == WM_KEYUP))
    ImGui::GetIO().AddKeyEvent(it->second, msg == WM_KEYDOWN);
  return 0;
}

extern int g_demo_holds, g_demo_releases;
extern "C" void MenuDemo();  // menu_demo.cpp: settings of every kind, and a battle that is always on

namespace dw5 {
gamepad::State g_pads[gamepad::kMaxPads];
void gamepad::Get(int slot, State* out) { *out = g_pads[slot]; }
void gamepad::Rumble(int, float, float, uint32_t) {}
void device::Add(const Client&) {}
int g_confirm_applied = 0;
void prompts::ApplyConfirm() { ++g_confirm_applied; }
void prompts::KeyboardUsed() {}
prompts::Style prompts::Current() {
  const std::string& p = config::Get().prompts;
  return p == "keyboard" ? Style::Keyboard : p == "playstation" ? Style::PlayStation : p == "nintendo" ? Style::Nintendo : Style::Xbox;
}

namespace overlay {
namespace {

int g_failed = 0;
void Check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++g_failed;
}

// ---- pictures ------------------------------------------------------------------------------------------------
UINT g_w = 1280, g_h = 720;
std::vector<uint32_t> g_px;

void Textures(ImDrawData* dd) {
  if (!dd->Textures) return;
  for (ImTextureData* t : *dd->Textures) {
    if (t->Status == ImTextureStatus_WantCreate || t->Status == ImTextureStatus_WantUpdates) {
      t->SetTexID(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(t)));
      t->SetStatus(ImTextureStatus_OK);
    } else if (t->Status == ImTextureStatus_WantDestroy && t->UnusedFrames > 0) {
      t->SetTexID(ImTextureID_Invalid);
      t->SetStatus(ImTextureStatus_Destroyed);
    }
  }
}

float Texel(const ImTextureData* t, int x, int y, int c) {  // c: 0 red, 1 green, 2 blue, 3 alpha
  const uint8_t* p = t->Pixels + (static_cast<size_t>(std::clamp(y, 0, t->Height - 1)) * t->Width + std::clamp(x, 0, t->Width - 1)) * t->BytesPerPixel;
  return t->BytesPerPixel == 4 ? p[c] : c == 3 ? p[0] : 255.f;
}

void Triangle(const ImDrawVert& a, const ImDrawVert& b, const ImDrawVert& c, const ImVec4& clip, const ImTextureData* t) {
  const float area = (b.pos.x - a.pos.x) * (c.pos.y - a.pos.y) - (b.pos.y - a.pos.y) * (c.pos.x - a.pos.x);
  if (area == 0) return;
  const int x0 = static_cast<int>(std::max({0.f, clip.x, std::floor(std::min({a.pos.x, b.pos.x, c.pos.x}))}));
  const int y0 = static_cast<int>(std::max({0.f, clip.y, std::floor(std::min({a.pos.y, b.pos.y, c.pos.y}))}));
  const int x1 = static_cast<int>(std::min({static_cast<float>(g_w), clip.z, std::ceil(std::max({a.pos.x, b.pos.x, c.pos.x}))}));
  const int y1 = static_cast<int>(std::min({static_cast<float>(g_h), clip.w, std::ceil(std::max({a.pos.y, b.pos.y, c.pos.y}))}));
  // An edge belongs to one of the two triangles that share it.
  const auto edge = [&](const ImVec2& p, const ImVec2& q, float x, float y, bool* in) {
    const float e = ((q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x)) / area;
    const float dx = (q.x - p.x) * (area > 0 ? 1 : -1), dy = (q.y - p.y) * (area > 0 ? 1 : -1);
    *in &= e > 0 || (e == 0 && (dy < 0 || (dy == 0 && dx > 0)));
    return e;
  };
  const bool plain = a.uv.x == b.uv.x && a.uv.y == b.uv.y && a.uv.x == c.uv.x && a.uv.y == c.uv.y;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      bool in = true;
      const float px = x + 0.5f, py = y + 0.5f;
      const float wa = edge(b.pos, c.pos, px, py, &in), wb = edge(c.pos, a.pos, px, py, &in), wc = edge(a.pos, b.pos, px, py, &in);
      if (!in) continue;
      float col[4];
      for (int i = 0; i < 4; ++i)
        col[i] = wa * ((a.col >> (8 * i)) & 255) + wb * ((b.col >> (8 * i)) & 255) + wc * ((c.col >> (8 * i)) & 255);
      const float u = (wa * a.uv.x + wb * b.uv.x + wc * c.uv.x) * t->Width - 0.5f, v = (wa * a.uv.y + wb * b.uv.y + wc * c.uv.y) * t->Height - 0.5f;
      const int ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(v));
      const float fx = u - ix, fy = v - iy;
      for (int i = 0; i < 4; ++i)
        col[i] *= (plain ? Texel(t, ix, iy, i)
                         : (Texel(t, ix, iy, i) * (1 - fx) + Texel(t, ix + 1, iy, i) * fx) * (1 - fy) +
                               (Texel(t, ix, iy + 1, i) * (1 - fx) + Texel(t, ix + 1, iy + 1, i) * fx) * fy) / 255;
      uint32_t& d = g_px[static_cast<size_t>(y) * g_w + x];
      const float k = std::clamp(col[3] / 255, 0.f, 1.f);
      uint32_t out = 0;
      for (int i = 0; i < 3; ++i) {  // ImGui: red lowest; the picture: blue lowest
        const float old = static_cast<float>((d >> (16 - 8 * i)) & 255);
        out |= static_cast<uint32_t>(std::lround(old + (std::clamp(col[i], 0.f, 255.f) - old) * k)) << (16 - 8 * i);
      }
      d = out;
    }
}

bool Picture(const std::string& path) {
  g_px.assign(static_cast<size_t>(g_w) * g_h, 0x765C3C);
  for (UINT y = 0; y < g_h; ++y)  // something to see through the panels
    for (UINT x = 0; x < g_w; ++x) {
      const UINT i = x * 12 / g_w;
      if (x - i * g_w / 12 < g_w / 20 && y > g_h * (i % 4) / 6 && y < g_h - g_h * (i % 3) / 5) g_px[static_cast<size_t>(y) * g_w + x] = i % 2 ? 0xBEB096 : 0x344254;
    }
  for (const ImDrawList* dl : ImGui::GetDrawData()->CmdLists)
    for (const ImDrawCmd& cmd : dl->CmdBuffer) {
      const auto* t = reinterpret_cast<const ImTextureData*>(static_cast<uintptr_t>(cmd.GetTexID()));
      for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
        const auto at = [&](unsigned k) -> const ImDrawVert& { return dl->VtxBuffer[cmd.VtxOffset + dl->IdxBuffer[cmd.IdxOffset + i + k]]; };
        Triangle(at(0), at(1), at(2), cmd.ClipRect, t);
      }
    }
  BITMAPFILEHEADER f = {0x4D42, 0, 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
  BITMAPINFOHEADER h = {sizeof(h), static_cast<LONG>(g_w), -static_cast<LONG>(g_h), 1, 32};
  f.bfSize = f.bfOffBits + static_cast<DWORD>(g_px.size() * 4);
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<char*>(&f), sizeof(f)).write(reinterpret_cast<char*>(&h), sizeof(h));
  out.write(reinterpret_cast<char*>(g_px.data()), g_px.size() * 4);
  return out.good();
}

// ---- playing with the menu --------------------------------------------------------------------------------------
void Frames(int n) {
  D3DSURFACE_DESC d = {};
  d.Width = g_w, d.Height = g_h;
  for (int i = 0; i < n; ++i) {
    Measure(d);
    PollPads();
    if (!g_open && !ToastUp()) continue;
    Build(d);
    Textures(ImGui::GetDrawData());
  }
}
void Press(uint32_t buttons, int frames = 3) {
  g_pads[0].buttons = buttons;
  Frames(frames);
  g_pads[0].buttons = 0;
  Frames(3);
}
void Key(WPARAM vk) {
  WndProc(g_hwnd, vk == VK_F10 ? WM_SYSKEYDOWN : WM_KEYDOWN, vk, 1);
  Frames(3);
  WndProc(g_hwnd, vk == VK_F10 ? WM_SYSKEYUP : WM_KEYUP, vk, 0xC0000001);
  Frames(3);
}
void Settle() {  // past the slide, and past the delay before saving
  g_open_tick = GetTickCount() - 1000;
  g_change_tick = GetTickCount() - 1000;
  Frames(3);
}
std::string IniText() {
  std::ifstream f(config::GameDir() + L"dw5overhaul.ini", std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
Setting* Find(const char* key) {
  for (Setting* s : settings::All())
    if (!std::strcmp(s->key, key)) return s;
  return nullptr;
}
std::string Focused() { return g_look ? g_look->key : g_look_text ? "(reset button)" : "(nothing)"; }

const char kIni[] =
    "; my own notes\r\n[text]\r\nenglish=1\r\nmy_key=keep me\r\nfont=Comic Sans MS\r\n\r\n[controller]\r\nprompts=playstation\r\n"
    "; about rumble\r\nrumble=1\r\n[buttons]\r\nLS=20\r\nRS=-1\r\n[other]\r\nx=1\r\n";

void MenuChecks() {
  Check(IniText() == kIni, "loading writes nothing to a player's partial ini");
  Check(config::Get().prompts == "playstation" && config::Get().stick_deadzone == 0.15f && Find("font")->Float() == Find("font")->max,
        "its values are taken, missing ones are the defaults, an unlisted font is kept");
  g_pads[0].connected = true;
  Frames(2);
  Check(!g_open && !input::Blocked(), "closed at first");
  Press(gamepad::kLS);
  Press(gamepad::kRS);
  Check(!g_open, "one stick click does not open it");
  Press(gamepad::kLS | gamepad::kRS);
  Check(g_open && input::Blocked(), "L3+R3 opens it and keeps input from the game");
  Settle();
  Check(g_page == 0 && Focused() == "pause_in_background", "the first setting has the focus: " + Focused());
  Press(gamepad::kRB);
  Check(kPageNames[g_page] == std::string("Controls"), "RB skips the empty pages");
  Check(Focused() == "prompts", "and focuses the first setting: " + Focused());
  Press(gamepad::kDown);
  Press(gamepad::kA);
  Check(!g_back_closes, "A opens the list");
  Press(gamepad::kUp);
  Press(gamepad::kA);
  Settle();
  Check(!config::Get().cross_confirm && g_confirm_applied == 1, "the choice is made and handed to the game's menus");
  Check(g_open && g_back_closes, "the press that swaps confirm and back does not close the menu");
  Press(gamepad::kX);
  Check(config::Get().cross_confirm, "X puts it back");
  Press(gamepad::kDown);
  Press(gamepad::kRight);
  Check(std::fabs(config::Get().stick_deadzone - 0.16f) < 1e-4f, "right moves the dead zone by one step");
  Press(gamepad::kRight, 150);  // held for 2.5 seconds
  Check(config::Get().stick_deadzone > 0.5f, "held, it speeds up: " + std::to_string(config::Get().stick_deadzone));
  Press(gamepad::kLeft, 300);
  Check(config::Get().stick_deadzone == 0, "and stops at the end");
  Press(gamepad::kA), Press(gamepad::kRight), Press(gamepad::kA);
  Check(g_open && std::fabs(config::Get().stick_deadzone - 0.01f) < 1e-4f, "opened with A, right works the same and A keeps the value");
  Press(gamepad::kA), Press(gamepad::kRight), Press(gamepad::kRight), Press(gamepad::kB);
  Check(g_open && std::fabs(config::Get().stick_deadzone - 0.01f) < 1e-4f, "opened with A, B puts back the value from before");
  Press(gamepad::kX);
  for (int i = 0; i < 10; ++i) Press(gamepad::kDown);
  Check(Focused() != "(nothing)", "down stops at the last item: " + Focused());
  Press(gamepad::kB);
  Check(!g_open && !input::Blocked(), "B closes it");
  std::string left = IniText();
  for (const std::string s : {"cross_confirm=1\r\n", "stick_deadzone=0.15\r\n"})
    if (const size_t at = left.find(s); at != std::string::npos) left.erase(at, s.size());
  Check(left == kIni, "the ini has the changed keys, everything else as it was");

  Key(VK_F10);
  Check(g_open && kPageNames[g_page] == std::string("Controls"), "F10 opens it on the page it was left on");
  Key(VK_NEXT);
  Key(VK_DOWN), Key(VK_RIGHT), Key(VK_DOWN), Key(VK_LEFT);
  Check(Find("font_size")->Float() == 20.5f && Find("font_weight")->Int() == 500 && RestartDue(*Find("font_size")), "keyboard: size and weight, both marked for a restart: " + std::to_string(Find("font_size")->Float()) + " " + std::to_string(Find("font_weight")->Int()) + " " + Focused());
  Key(VK_DOWN);
  Key(VK_RETURN);
  Check(Find("font_size")->Float() == 20.5f, "the reset button asks first");
  Key(VK_RETURN);
  Check(Find("font_size")->Float() == 20 && Find("font_weight")->Int() == 600 && Find("font")->Int() == 0, "then resets the page");
  Key(VK_ESCAPE);
  Check(!g_open, "Esc closes it");
  Press(gamepad::kLS | gamepad::kRS);
  Press(gamepad::kStart);
  Check(!g_open, "Start closes it");
  g_pads[0].connected = false;
  Key(VK_F10);
  Check(g_open, "usable with no controller");
  Key(VK_F10);
  g_pads[0].connected = true;
  // A frame at the game's pace, then a press at once: the focus is there already.
  g_page = 3;
  g_pads[0].buttons = gamepad::kLS | gamepad::kRS;
  Frames(1);
  g_pads[0].buttons = 0;
  Frames(2);
  Check(Focused() == "prompts", "the focus is set while the bar is still sliding in: " + Focused());
  Press(gamepad::kB);
}

// ---- the held battle ------------------------------------------------------------------------------------------------
// A device of which the hold loop uses only Present; every present is one look at the pads.
int g_presents = 0;
void (*g_on_present)(int) = nullptr;
HRESULT WINAPI FakePresent(void*, const RECT*, const RECT*, HWND, const RGNDATA*) {
  g_on_present(++g_presents);
  return g_presents > 60 ? D3DERR_DEVICELOST : D3D_OK;  // a way out if the loop does not end by itself
}
HRESULT WINAPI FakeStateBlock(void*, D3DSTATEBLOCKTYPE, void**) { return E_FAIL; }  // Draw stops there

void HoldChecks() {
  const void* table[119] = {};  // IDirect3DDevice9 in the order of d3d9.h
  table[17] = reinterpret_cast<const void*>(&FakePresent);
  table[59] = reinterpret_cast<const void*>(&FakeStateBlock);
  const void** object = table;
  auto* dev = reinterpret_cast<IDirect3DDevice9*>(&object);
  D3DSURFACE_DESC d = {};
  d.Width = g_w, d.Height = g_h;
  Press(gamepad::kLS | gamepad::kRS);
  if (kPageNames[g_page] == std::string("Text")) Press(gamepad::kLB);
  Check(!WantsHold(), "hold: off by default");
  settings::Set(*Find("pause"), 1);
  Check(WantsHold(), "hold: wanted once it is switched on");
  g_preview = 0;
  g_on_present = [](int n) { g_pads[0].buttons = n >= 4 && n < 6 ? gamepad::kRight : 0; };  // on "Button icons"
  const float before = Find("prompts")->Float();
  HoldGame(dev, nullptr, d);
  Check(g_presents >= 4 && g_presents < 10 && Find("prompts")->Float() != before && g_open, "hold: a change lets the game run for a moment");
  Check(g_preview == kPreviewFrames && g_demo_holds == 1 && g_demo_releases == 1, "hold: let go once");
  g_preview = g_presents = 0;
  g_on_present = [](int n) { g_pads[0].buttons = n >= 4 ? gamepad::kB : 0; };
  HoldGame(dev, nullptr, d);
  Check(!g_open && g_presents < 10 && g_demo_holds == 2 && g_demo_releases == 2, "hold: B closes the menu and lets the battle go on");
  g_pads[0].buttons = 0;
  Frames(2);
}

// ---- the keyboard filter --------------------------------------------------------------------------------------------
struct Fake final : IDirectInputDevice8A {
  std::deque<DIDEVICEOBJECTDATA> events;
  BYTE state[256] = {};
  void Do(DWORD key, bool down) {
    DIDEVICEOBJECTDATA e = {};
    e.dwOfs = key, e.dwData = down ? 0x80 : 0;
    events.push_back(e);
    state[key] = down ? 0x80 : 0;
  }
  HRESULT STDMETHODCALLTYPE GetDeviceState(DWORD n, LPVOID p) override { return std::memcpy(p, state, std::min<DWORD>(n, 256)), DI_OK; }
  HRESULT STDMETHODCALLTYPE GetDeviceData(DWORD cb, LPDIDEVICEOBJECTDATA od, LPDWORD n, DWORD) override {
    DWORD k = 0;
    for (; k < *n && !events.empty(); ++k, events.pop_front()) std::memcpy(reinterpret_cast<BYTE*>(od) + k * cb, &events.front(), cb);
    *n = k;
    return DI_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
#define NO(name, params) \
  HRESULT STDMETHODCALLTYPE name params override { return E_NOTIMPL; }
  NO(QueryInterface, (REFIID, void**)) NO(GetCapabilities, (LPDIDEVCAPS)) NO(EnumObjects, (LPDIENUMDEVICEOBJECTSCALLBACKA, LPVOID, DWORD))
  NO(GetProperty, (REFGUID, LPDIPROPHEADER)) NO(SetProperty, (REFGUID, LPCDIPROPHEADER)) NO(Acquire, ()) NO(Unacquire, ())
  NO(SetDataFormat, (LPCDIDATAFORMAT)) NO(SetEventNotification, (HANDLE)) NO(SetCooperativeLevel, (HWND, DWORD))
  NO(GetObjectInfo, (LPDIDEVICEOBJECTINSTANCEA, DWORD, DWORD)) NO(GetDeviceInfo, (LPDIDEVICEINSTANCEA)) NO(RunControlPanel, (HWND, DWORD))
  NO(Initialize, (HINSTANCE, DWORD, REFGUID)) NO(CreateEffect, (REFGUID, LPCDIEFFECT, LPDIRECTINPUTEFFECT*, LPUNKNOWN))
  NO(EnumEffects, (LPDIENUMEFFECTSCALLBACKA, LPVOID, DWORD)) NO(GetEffectInfo, (LPDIEFFECTINFOA, REFGUID)) NO(GetForceFeedbackState, (LPDWORD))
  NO(SendForceFeedbackCommand, (DWORD)) NO(EnumCreatedEffectObjects, (LPDIENUMCREATEDEFFECTOBJECTSCALLBACK, LPVOID, DWORD))
  NO(Escape, (LPDIEFFESCAPE)) NO(Poll, ()) NO(SendDeviceData, (DWORD, LPCDIDEVICEOBJECTDATA, LPDWORD, DWORD))
  NO(EnumEffectsInFile, (LPCSTR, LPDIENUMEFFECTSINFILECALLBACK, LPVOID, DWORD)) NO(WriteEffectToFile, (LPCSTR, DWORD, LPDIFILEEFFECT, DWORD))
  NO(BuildActionMap, (LPDIACTIONFORMATA, LPCSTR, DWORD)) NO(SetActionMap, (LPDIACTIONFORMATA, LPCSTR, DWORD)) NO(GetImageInfo, (LPDIDEVICEIMAGEINFOHEADERA))
#undef NO
};

void FilterChecks() {
  Fake real;
  IDirectInputDevice8A* dev = input::Filter(&real, input::DeviceKind::kKeyboard);
  bool held[256] = {};  // the game's own table
  int sent = 0;
  const auto read = [&] {
    DIDEVICEOBJECTDATA ev[10];
    DWORD n = 10;
    dev->GetDeviceData(sizeof(ev[0]), ev, &n, 0);
    for (DWORD i = 0; i < n; ++i) held[ev[i].dwOfs & 255] = (ev[i].dwData & 0x80) != 0;
    sent = static_cast<int>(n);
    return std::count(held, held + 256, true);
  };
  const auto state = [&] {
    BYTE s[256];
    dev->GetDeviceState(256, s);
    return std::count_if(s, s + 256, [](BYTE b) { return b != 0; });
  };
  real.Do(DIK_W, true);
  Check(read() == 1 && held[DIK_W] && state() == 1, "filter: a key reaches the game");
  real.Do(DIK_F10, true);
  Check(read() == 1 && sent == 0 && state() == 1, "filter: F10 does not");
  real.Do(DIK_F10, false);
  read();
  for (DWORD k = DIK_1; k < DIK_1 + 9; ++k) real.Do(k, true);
  read();
  for (DWORD k = DIK_A; k < DIK_A + 5; ++k) real.Do(k, true);
  Check(read() == 15, "filter: 15 keys held");
  input::SetBlocked(true);
  read();
  const int first = sent;
  Check(first == 10 && read() == 0 && sent == 5, "filter: opening lets go of all of them, ten a read");
  Check(state() == 0, "filter: none in the state either");
  real.Do(DIK_W, false), real.Do(DIK_RETURN, true), real.Do(DIK_ESCAPE, true);
  Check(read() == 0 && sent == 0 && state() == 0, "filter: nothing pressed under the menu arrives");
  real.Do(DIK_RETURN, false);
  input::SetBlocked(false);
  Check(read() == 0 && sent == 0 && state() == 0, "filter: Esc still held after closing stays hidden");
  real.Do(DIK_ESCAPE, false);
  Check(read() == 0 && sent == 0 && state() == 0, "filter: and so does its release");
  real.Do(DIK_ESCAPE, true);
  Check(read() == 1 && held[DIK_ESCAPE] && state() == 1, "filter: the next press arrives");
  real.Do(DIK_ESCAPE, false);
  Check(read() == 0 && sent == 1, "filter: with its release");
  real.Do(DIK_W, true);
  read();
  input::SetBlocked(true);
  input::SetBlocked(false);  // opened and closed between two reads
  Check(read() == 0 && state() == 0, "filter: opened and closed between two reads, a held key is let go");
}

void Shots(const std::string& to, int argc, char** argv) {
  for (int i = 0; i < argc; ++i) {
    if (std::sscanf(argv[i], "%ux%u", &g_w, &g_h) != 2) continue;
    const std::string name = to + "\\" + argv[i] + "_";
    const auto save = [&](const std::string& what) { Check(Picture(name + what + ".bmp"), name + what); };
    if (!i) {
      Toast("Dynasty Warriors 5 Overhaul\nL3 + R3 (click both sticks) or F10 opens the menu");
      Frames(3);
      save("toast");
    }
    g_page = 0;
    Press(gamepad::kLS | gamepad::kRS);
    for (size_t p = 0; p < Pages().size(); ++p) {
      Settle();
      Press(gamepad::kDown);
      const std::string page = std::to_string(p);
      save(page);
      if (p == 0 && g_look && g_look->type == Type::kChoice) {
        Press(gamepad::kUp), Press(gamepad::kA), Press(gamepad::kDown);
        save("list");
        Press(gamepad::kB);
      }
      if (ImGui::FindWindowByName("##dw5menu")) {  // a page that scrolls: its end too
        for (int k = 0; k < 14; ++k) Press(gamepad::kDown);
        if (p == 1 || p == 3) save(page + "_end");
      }
      if (p + 1 == Pages().size()) {  // Text: "restart the game" on each, and the question before a reset
        for (int k = 0; k < 6; ++k) Press(gamepad::kUp);
        for (int k = 0; k < 3; ++k) Press(gamepad::kRight), Press(gamepad::kDown);
        save("changed");
        Press(gamepad::kA);
        save("sure");
        Press(gamepad::kA);
      }
      Press(gamepad::kRB);
    }
    Press(gamepad::kLS | gamepad::kRS);
  }
}

}  // namespace

int Main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  if (mode.empty()) std::ofstream(config::GameDir() + L"dw5overhaul.ini", std::ios::binary) << kIni;
  config::Load();
  if (mode == "pictures") MenuDemo();
  options::Register();
  if (mode == "ini") {
    for (const Setting* s : settings::All()) std::printf("[%s] %s = %s\n", s->section, s->key, Shown(*s, s->Float()).c_str());
    std::printf("enabled = %d\n", config::Get().enabled);
    return 0;
  }
  MakeContext();
  ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
  g_hwnd = GetDesktopWindow();  // some window that exists; only asked about, never changed
  for (const Setting* s : settings::All()) g_started_with[s] = s->Float();
  g_init = true;
  if ((mode == "pictures" || mode == "shipped") && argc > 3) {
    g_pads[0].connected = true;
    strcpy_s(g_pads[0].name, "DualSense Edge Wireless Controller");
    Shots(argv[2], argc - 3, argv + 3);
  } else {
    MenuChecks();
    HoldChecks();
    FilterChecks();
  }
  std::printf("%d failed\n", g_failed);
  return g_failed != 0;
}

}  // namespace overlay
}  // namespace dw5

int main(int argc, char** argv) { return dw5::overlay::Main(argc, argv); }
