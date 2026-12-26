// The window of the launcher, and its picture mode:
//   DW5Launcher.exe --shot FOLDER --size 1280x720 [--scale 1.5] --data FOLDER [--only NAME]
// draws every page into FOLDER\<page>.png without a window, from the launcher.ini and the files in the data folder only.
#include <d3d11.h>
#include <dwmapi.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
App g_app;
ID3D11Device* g_dev = nullptr;
ID3D11DeviceContext* g_ctx = nullptr;
IDXGISwapChain* g_chain = nullptr;
ID3D11RenderTargetView* g_view = nullptr;
float g_scale = 1, g_dpi = 1;
int g_draw = 5;  // frames still to draw without being asked
bool g_quit = false, g_max = false;
constexpr float kButton = 46;  // width of a window button

std::string Version() { return LAUNCHER_VERSION; }

void Close() {
  if (!g_app.Busy()) {
    g_quit = true;
    return;
  }
  g_app.Question("Stop the work?", "\"" + g_app.Main()->title + "\" is still running. What is finished is kept.", "Stop and close", [] {
    if (g_app.Main()) g_app.Main()->tool.Cancel();
    g_quit = true;
  });
}

// Minimise, maximise and close, drawn on the sky.
void WindowButtons() {
  using namespace theme;
  const ImVec2 screen = ImGui::GetMainViewport()->Size;
  const float w = S(kButton), h = S(32), r = S(5);
  ImGui::SetNextWindowPos(ImVec2(screen.x - 3 * w, 0));
  ImGui::SetNextWindowSize(ImVec2(3 * w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
  ImGui::Begin("##buttons", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
  ImGui::PopStyleVar(2);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  for (int i = 0; i < 3; ++i) {
    ImGui::SetCursorPos(ImVec2(i * w, 0));
    ImGui::PushID(i);
    const ImVec2 a = ImGui::GetCursorScreenPos(), c(std::floor(a.x + w * 0.5f), std::floor(h * 0.5f));
    const bool hit = ImGui::InvisibleButton("##b", ImVec2(w, h)), lit = ImGui::IsItemHovered();
    if (lit) dl->AddRectFilled(a, ImVec2(a.x + w, h), i == 2 ? Col(kAlert, 220) : Col(kInk, 60));
    const ImU32 col = i == 2 && lit ? Col(kCream) : Col(kInk, 230);
    const float t = std::max(1.f, std::round(S(1.4f)));
    if (i == 0) dl->AddRectFilled(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y + t), col);
    if (i == 1) dl->AddRect(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, 0, t);
    if (i == 2) dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, t), dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), col, t);
    if (hit && g_app.hwnd) {
      if (i == 0) ShowWindow(g_app.hwnd, SW_MINIMIZE);
      if (i == 1) ShowWindow(g_app.hwnd, g_max ? SW_RESTORE : SW_MAXIMIZE);
      if (i == 2) Close();
    }
    ImGui::PopID();
  }
  ImGui::End();
}

// The screen's scale, and more in a window with much room.
void FitScale(float w, float h) {
  static float last = 0;
  const float s = g_dpi * std::clamp(std::min(w / (1420 * g_dpi), h / (860 * g_dpi)), 1.f, 1.8f);
  g_scale = std::round(s * 20) / 20;
  if (g_scale != last) theme::SetScale(last = g_scale);
}

void Draw(ID3D11RenderTargetView* view, float w, float h) {
  FitScale(w, h);
  ImGui::NewFrame();
  g_app.Frame();
  WindowButtons();
  ImGui::Render();
  const float clear[4] = {0.18f, 0.15f, 0.13f, 1};
  const D3D11_VIEWPORT port{0, 0, w, h, 0, 1};
  g_ctx->OMSetRenderTargets(1, &view, nullptr);
  g_ctx->RSSetViewports(1, &port);
  g_ctx->ClearRenderTargetView(view, clear);
  ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void Context() {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  theme::LoadFonts();
}

// ---- the window -------------------------------------------------------------------------------
void Resize() {
  if (!g_chain) return;
  if (g_view) g_view->Release(), g_view = nullptr;
  g_chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0);
  ID3D11Texture2D* t = nullptr;
  if (SUCCEEDED(g_chain->GetBuffer(0, IID_PPV_ARGS(&t)))) g_dev->CreateRenderTargetView(t, nullptr, &g_view), t->Release();
}

LRESULT Hit(HWND h, LPARAM lp) {
  RECT r;
  GetWindowRect(h, &r);
  const int x = GET_X_LPARAM(lp) - r.left, y = GET_Y_LPARAM(lp) - r.top, w = r.right - r.left, hh = r.bottom - r.top;
  if (!g_max) {
    const int e = static_cast<int>(7 * g_scale);
    const bool left = x < e, right = x >= w - e, top = y < e / 2 + 1, bottom = y >= hh - e;
    if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
    if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
  }
  if (y < 32 * g_scale && x >= w - 3 * kButton * g_scale) return HTCLIENT;
  return y < 74 * g_scale && !g_app.Dialog() ? HTCAPTION : HTCLIENT;
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg != WM_TIMER) g_draw = 5;
  if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp)) return 1;
  switch (msg) {
    case WM_NCCALCSIZE:
      if (wp) {  // no frame of Windows; maximised, the window would reach over the edges of the screen
        if (IsZoomed(h)) {
          auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
          MONITORINFO m{sizeof(m)};
          if (GetMonitorInfoW(MonitorFromRect(&p->rgrc[0], MONITOR_DEFAULTTONEAREST), &m)) p->rgrc[0] = m.rcWork;
        }
        return 0;
      }
      break;
    case WM_NCHITTEST: return Hit(h, lp);
    case WM_GETMINMAXINFO: {
      auto* m = reinterpret_cast<MINMAXINFO*>(lp);
      m->ptMinTrackSize = {static_cast<LONG>(980 * g_dpi), static_cast<LONG>(600 * g_dpi)};
      return 0;
    }
    case WM_SIZE:
      g_max = wp == SIZE_MAXIMIZED;
      if (wp != SIZE_MINIMIZED) Resize();
      return 0;
    case WM_DPICHANGED: {
      g_dpi = HIWORD(wp) / 96.f;
      const RECT* r = reinterpret_cast<RECT*>(lp);
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_CLOSE: Close(); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(h, msg, wp, lp);
}

int Window(HINSTANCE inst) {
  const HANDLE only = CreateMutexW(nullptr, FALSE, L"DW5UltimateLauncher");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (const HWND other = FindWindowW(L"DW5Launcher", nullptr)) ShowWindow(other, SW_RESTORE), SetForegroundWindow(other);
    return 0;
  }
  WNDCLASSEXW wc{sizeof(wc), CS_HREDRAW | CS_VREDRAW, WndProc, 0, 0, inst, LoadIconW(inst, MAKEINTRESOURCEW(1)), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"DW5Launcher", nullptr};
  RegisterClassExW(&wc);
  POINT at{};
  GetCursorPos(&at);
  const HMONITOR mon = MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO m{sizeof(m)};
  GetMonitorInfoW(mon, &m);
  const HWND h = CreateWindowExW(0, L"DW5Launcher", L"Dynasty Warriors 5 Ultimate Definitive Edition", WS_OVERLAPPEDWINDOW, m.rcWork.left, m.rcWork.top, 100, 100, nullptr, nullptr, inst, nullptr);
  if (!h) return 1;
  g_app.hwnd = h;
  g_scale = g_dpi = GetDpiForWindow(h) / 96.f;
  const int sw = m.rcWork.right - m.rcWork.left, sh = m.rcWork.bottom - m.rcWork.top;
  const int w = std::min(static_cast<int>(1240 * g_scale), sw * 94 / 100), hh = std::min(static_cast<int>(780 * g_scale), sh * 94 / 100);
  SetWindowPos(h, nullptr, m.rcWork.left + (sw - w) / 2, m.rcWork.top + (sh - hh) / 2, w, hh, SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
  const MARGINS shadow{0, 0, 0, 1};
  DwmExtendFrameIntoClientArea(h, &shadow);

  DXGI_SWAP_CHAIN_DESC d{};
  d.BufferCount = 2;
  d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  d.OutputWindow = h;
  d.SampleDesc.Count = 1;
  d.Windowed = TRUE;
  d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  HRESULT hr = E_FAIL;
  for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
    if (FAILED(hr)) hr = D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &g_chain, &g_dev, nullptr, &g_ctx);
  if (FAILED(hr)) return MessageBoxW(h, L"Direct3D 11 could not be started.", L"DW5 Launcher", MB_ICONERROR), 1;
  Resize();
  Context();
  ImGui_ImplWin32_Init(h);
  ImGui_ImplDX11_Init(g_dev, g_ctx);
  theme::MakeBackdrops(g_dev);
  g_app.LookAround();
  ShowWindow(h, SW_SHOWNORMAL);

  while (!g_quit) {
    const bool lively = g_draw > 0 || (g_app.Main() && g_app.Main()->state.part < 0);
    MsgWaitForMultipleObjectsEx(0, nullptr, lively ? 0 : g_app.Waiting() ? 60 : 500, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) g_quit = true;
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (g_app.Pump()) g_draw = 8;
    if (IsIconic(h) || !g_view) continue;
    RECT r;
    GetClientRect(h, &r);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    Draw(g_view, static_cast<float>(r.right), static_cast<float>(r.bottom));
    if (g_chain->Present(1, 0) == DXGI_STATUS_OCCLUDED) Sleep(50);
    if (g_draw > 0) --g_draw;
  }
  g_app.Save();
  DestroyWindow(h);
  CloseHandle(only);
  return 0;
}

// ---- pictures ------------------------------------------------------------------------------------
bool Png(const std::wstring& path, ID3D11Texture2D* from, UINT w, UINT h) {
  D3D11_TEXTURE2D_DESC d;
  from->GetDesc(&d);
  d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ID3D11Texture2D* t = nullptr;
  D3D11_MAPPED_SUBRESOURCE map{};
  if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &t))) return false;
  g_ctx->CopyResource(t, from);
  bool ok = false;
  if (SUCCEEDED(g_ctx->Map(t, 0, D3D11_MAP_READ, 0, &map))) {
    std::vector<BYTE> bgr(static_cast<size_t>(w) * h * 3);
    for (UINT y = 0; y < h; ++y)
      for (UINT x = 0; x < w; ++x) {
        const BYTE* s = static_cast<BYTE*>(map.pData) + static_cast<size_t>(y) * map.RowPitch + x * 4;
        BYTE* o = &bgr[(static_cast<size_t>(y) * w + x) * 3];
        o[0] = s[2], o[1] = s[1], o[2] = s[0];
      }
    g_ctx->Unmap(t, 0);
    IWICImagingFactory* f = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* e = nullptr;
    IWICBitmapFrameEncode* fr = nullptr;
    WICPixelFormatGUID px = GUID_WICPixelFormat24bppBGR;
    ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&stream)) &&
         SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) &&
         SUCCEEDED(e->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) &&
         SUCCEEDED(fr->SetSize(w, h)) && SUCCEEDED(fr->SetPixelFormat(&px)) && SUCCEEDED(fr->WritePixels(h, w * 3, static_cast<UINT>(bgr.size()), bgr.data())) &&
         SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit());
  }
  t->Release();
  return ok;
}

int Shots(const std::wstring& out, UINT w, UINT h, const std::string& only) {
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &g_dev, nullptr, &g_ctx))) return 2;
  const D3D11_TEXTURE2D_DESC d{w, h, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
  ID3D11Texture2D* t = nullptr;
  if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &t)) || FAILED(g_dev->CreateRenderTargetView(t, nullptr, &g_view))) return 2;
  Context();
  ImGui_ImplDX11_Init(g_dev, g_ctx);
  theme::MakeBackdrops(g_dev);
  g_app.LookAround();
  const auto text = [](const char* name) { return Json::Parse(ReadText(Join(Utf8(g_app.data), name))); };
  struct Scene {
    const char* name;
    std::function<void()> set;
  };
  Tool::State running;
  running.running = true, running.part = 0.43f, running.text = "Pictures with English words";
  running.log = {"English text ...", "57 entries rebuild byte for byte from their own strings", "Pictures with English words ...", "entry   52: 12 textures", "entry   53:  4 textures", "entry   66: 31 textures"};
  const auto page = [](Place p) { return [p] { g_app.page = p; }; };
  const std::vector<Scene> scenes = {
      {"play", [&] { g_app.page = Place::kPlay; g_app.steam = text("steam.json"); }},
      {"install", page(Place::kInstall)},
      {"settings_display", [] { g_app.page = Place::kSettings; SettingsScene(0, false); }},
      {"settings_graphics", [] { SettingsScene(1, true); }},
      {"settings_controls", [] { SettingsScene(2, true); }},
      {"settings_game", [] { SettingsScene(3, true); }},
      {"mods", page(Place::kMods)},
      {"saves", [&] { g_app.page = Place::kSaves; SavesScene("D:\\PlayStation 2\\Memory cards\\Mcd001.ps2", text("saves_preview.json")); }},
      {"hd_first", [&] { g_app.page = Place::kHd; g_app.make = text("hd_first.json"); }},
      {"hd_make", [&] { g_app.make = text("hd_make.json"); HdMakeScene(Json(), 0); }},
      {"hd_making", [&] { g_app.ShowJob("make", "Making the HD pack", running); HdMakeScene(text("hd_making.json"), 2712); }},
      {"hd", [&] { g_app.DropJob(); HdMakeScene(Json(), 0); HdScene("D:\\Downloads\\DW5 HD pack 1.2.zip", text("hd_look.json")); }},
      {"install_running", [&] { g_app.page = Place::kInstall; g_app.ShowJob("install", "Building the English game", running); }},
      {"question", [] { g_app.Question("Import this save?", "A backup of the PC save is made first. Records keep the better value; nothing that the PC save has gets lost.", "Import", [] {}); }},
      {"nothing_yet", [] { g_app.DropJob(); g_app.game = g_app.us = g_app.xl = g_app.port = ""; g_app.save = ""; g_app.saves = Json(); g_app.page = Place::kPlay; g_app.LookAround(); }},
      {"no_shim", [] { g_app.page = Place::kPlay; g_app.shim = App::Shim::kNo; }},
      {"no_shim_question", [] { g_app.OfferShim(); }},
      {"nothing_yet_install", page(Place::kInstall)},
      {"nothing_yet_mods", page(Place::kMods)},
  };
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
  int bad = 0;
  for (const Scene& s : scenes) {
    s.set();
    const ULONGLONG start = GetTickCount64();
    // Until every question to the tools is answered, and then some more: a card finds its height in the frames after.
    for (int quiet = 0; quiet < 8 && GetTickCount64() - start < 30000; ++quiet) {
      g_app.Pump();
      if (g_app.Asking("check") || g_app.Asking("hd") || g_app.Asking("mods") || g_app.Asking("saves")) quiet = 0, Sleep(15);
      io.DeltaTime = 1 / 60.f;
      ImGui_ImplDX11_NewFrame();
      Draw(g_view, static_cast<float>(w), static_cast<float>(h));
    }
    if (only.empty() || only == s.name) bad += !Png(out + L"\\" + Wide(s.name) + L".png", t, w, h);
    g_app.DropQuestion();
  }
  return bad ? 3 : 0;
}

std::wstring Above(const std::wstring& p) { return p.substr(0, p.find_last_of(L'\\')); }
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  wchar_t self[4096] = {};
  GetModuleFileNameW(nullptr, self, 4096);
  // The folder of the launcher: beside the program in a release, further up in development.
  std::wstring root = Above(self);
  for (std::wstring p = root; p.size() > 3; p = Above(p)) {
    if (GetFileAttributesW((p + L"\\tools\\dw5_install.py").c_str()) != INVALID_FILE_ATTRIBUTES) {
      root = p;
      break;
    }
    if (p.find_last_of(L'\\') == std::wstring::npos) break;
  }
  g_app.root = root;
  g_app.version = Version();
  std::wstring shot, size = L"1280x720", only;
  int n = 0;
  PWSTR* v = CommandLineToArgvW(GetCommandLineW(), &n);
  bool play = false, stray = false;
  for (int i = 1; i < n; ++i) {
    const std::wstring key = v[i];
    if (key == L"--play") {  // our shortcuts
      play = true;
      continue;
    }
    const bool known = key == L"--shot" || key == L"--size" || key == L"--scale" || key == L"--data" || key == L"--only";
    if (!known || i + 1 >= n) {
      stray |= key.rfind(L"-", 0) == 0;
      continue;
    }
    const std::wstring value = v[++i];
    if (key == L"--shot") shot = value;
    if (key == L"--size") size = value;
    if (key == L"--scale") g_dpi = static_cast<float>(_wtof(value.c_str()));
    if (key == L"--data") g_app.data = value;
    if (key == L"--only") only = value;
  }
  LocalFree(v);
  if (stray) return 4;  // an option without its value, or one that does not exist: no window for it
  if (g_app.data.empty()) {
    if (!shot.empty()) return 4;  // never the player's own files
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) g_app.data = std::wstring(p) + L"\\DW5UltimateLauncher";
    CoTaskMemFree(p);
  }
  g_app.shot = !shot.empty();
  g_app.Load();
  if (shot.empty()) {
    // With the option off, or without --play, the launcher opens: nobody is locked out of it.
    if (play && g_app.direct) {
      const std::string why = g_app.PlayNow();
      if (why.empty()) return 0;
      g_app.Message("The game did not start", why);
    }
    return Window(inst);
  }
  UINT w = 1280, h = 720;
  swscanf_s(size.c_str(), L"%ux%u", &w, &h);
  return Shots(shot, std::clamp(w, 320u, 8192u), std::clamp(h, 240u, 8192u), Utf8(only));
}
