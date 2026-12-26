// The game draws in 8 bits a channel, so light added on top of light is cut at white. Here its back buffer and the
// pictures of the same size keep what lies above (ex_device.cpp). Windows shows such a picture in HDR only from a
// Direct3D 10 or later swap chain, so Direct3D 9 never presents: each finished picture is copied into a texture that
// Direct3D 11 shares, and drawn from there with the brightness of the settings (hdr_output.hlsl).
#include "gfx/hdr.h"

#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <vector>

#include "core/log.h"
#include "core/probe.h"
#include "core/settings.h"
#include "gfx/device.h"
#include "gfx/ex_device.h"
#include "hdr_output_ps.h"
#include "hdr_output_vs.h"

namespace dw5::hdr {
namespace {

using Microsoft::WRL::ComPtr;
using settings::Page;
using settings::Setting;
using settings::Type;

Setting g_on{Page::kDisplay, "HDR", "enabled", "HDR output",
             "Renders into 16-bit floating point targets and presents in scRGB, so that glow, Musou light and hit sparks go above "
             "paper white in place of being cut there. Needs HDR switched on in Windows; the game then always runs in a window or "
             "borderless. Switching on takes effect at the next start, switching off at once.",
             Type::kToggle, 0, 0, 1, 1, nullptr, true};
Setting g_white{Page::kDisplay, "HDR", "paper_white", "Paper white",
                "Brightness of the game's white: menus, text and the brightest parts of an ordinary scene. 203 nits is the "
                "reference for HDR video; a bright room needs more. Applies at once.",
                Type::kInt, 203, 80, 500, 5};
Setting g_peak{Page::kDisplay, "HDR", "peak_brightness", "Peak brightness",
               "The brightest white the display can show. Highlights are rolled off towards it. 0 uses the value the display "
               "reports to Windows. Applies at once.",
               Type::kInt, 0, 0, 4000, 50};
Setting g_highlight{Page::kDisplay, "HDR", "highlights", "Highlight intensity",
                    "Gain of everything brighter than paper white. 0 cuts it at paper white, like the original; 1 is natural. "
                    "Applies at once.",
                    Type::kFloat, 1, 0, 3, 0.1f};

int g_stage = 0;  // 0 = not in use, 1 = only the device is an Ex one, 2 = float pictures as well, 3 = all of it
UINT g_interval = 1;

struct Shared {  // one finished picture, seen by both
  ComPtr<IDirect3DTexture9> texture;
  ComPtr<IDirect3DSurface9> surface;
  ComPtr<IDirect3DQuery9> done;
  ComPtr<ID3D11ShaderResourceView> view;
};

struct Output {
  ComPtr<IDXGIFactory5> factory;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<IDXGISwapChain3> chain;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11VertexShader> vs;
  ComPtr<ID3D11PixelShader> ps;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11Buffer> settings;
  Shared pictures[2];
  UINT w = 0, h = 0;
  HWND window = nullptr;
} g_out;

int g_next = 0;           // of the pictures
bool g_submitted = false;  // the next one is on its way already
int g_failures = 0;

struct Screen {
  HMONITOR monitor = nullptr;
  bool hdr = false;
  float peak = 0, sdr_white = 80;
} g_screen;

bool Ok(HRESULT hr, const char* what) {
  if (SUCCEEDED(hr)) return true;
  LOG("hdr: %s failed (%#lx)", what, hr);
  return false;
}

// Brightness Windows gives ordinary programs on an HDR screen.
float SdrWhite(const wchar_t* gdi_name) {
  UINT32 paths = 0, modes = 0;
  if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes)) return 80;
  std::vector<DISPLAYCONFIG_PATH_INFO> path(paths);
  std::vector<DISPLAYCONFIG_MODE_INFO> mode(modes);
  if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, path.data(), &modes, mode.data(), nullptr)) return 80;
  for (UINT32 i = 0; i < paths; ++i) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
    name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(name), path[i].sourceInfo.adapterId, path[i].sourceInfo.id};
    if (DisplayConfigGetDeviceInfo(&name.header) || std::wcscmp(name.viewGdiDeviceName, gdi_name)) continue;
    DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
    white.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof(white), path[i].targetInfo.adapterId, path[i].targetInfo.id};
    if (!DisplayConfigGetDeviceInfo(&white.header)) return static_cast<float>(white.SDRWhiteLevel) * 80 / 1000;
  }
  return 80;
}

// The screen the window is on; looked at again when it changes or Windows' settings do.
void LookAtScreen() {
  static DWORD last = 0;
  const HMONITOR now = MonitorFromWindow(g_out.window, MONITOR_DEFAULTTONEAREST);
  const DWORD t = GetTickCount();
  if (now == g_screen.monitor && t - last < 1000) return;
  last = t;
  const bool same = now == g_screen.monitor && g_out.factory->IsCurrent();
  if (same) return;
  if (!g_out.factory->IsCurrent()) {  // an old one does not see changes; the swap chain does not mind
    const HMODULE dll = GetModuleHandleW(L"dxgi.dll");
    const auto make = reinterpret_cast<decltype(&CreateDXGIFactory2)>(GetProcAddress(dll, "CreateDXGIFactory2"));
    ComPtr<IDXGIFactory5> fresh;
    if (make && SUCCEEDED(make(0, IID_PPV_ARGS(&fresh)))) g_out.factory = fresh;
  }
  Screen s;
  s.monitor = now;
  ComPtr<IDXGIAdapter1> adapter;
  for (UINT a = 0; g_out.factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) == S_OK; ++a) {
    ComPtr<IDXGIOutput> output;
    for (UINT o = 0; adapter->EnumOutputs(o, output.ReleaseAndGetAddressOf()) == S_OK; ++o) {
      ComPtr<IDXGIOutput6> six;
      DXGI_OUTPUT_DESC1 d;
      if (FAILED(output.As(&six)) || FAILED(six->GetDesc1(&d)) || d.Monitor != now) continue;
      s.hdr = d.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
      s.peak = d.MaxLuminance;
      if (s.hdr) s.sdr_white = SdrWhite(d.DeviceName);
    }
  }
  g_screen = s;
  LOG("hdr: the screen is %s, brightest %.0f nits, Windows' own white %.0f nits", s.hdr ? "HDR" : "SDR (HDR is off in Windows)", s.peak,
      s.sdr_white);
}

bool MakeDevice() {
  const HMODULE dxgi = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  const HMODULE d3d = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  const auto factory = dxgi ? reinterpret_cast<decltype(&CreateDXGIFactory2)>(GetProcAddress(dxgi, "CreateDXGIFactory2")) : nullptr;
  const auto create = d3d ? reinterpret_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(d3d, "D3D11CreateDevice")) : nullptr;
  if (!factory || !create) return Ok(E_NOTIMPL, "loading Direct3D 11");
  if (!Ok(factory(0, IID_PPV_ARGS(&g_out.factory)), "the DXGI factory")) return false;
  // Shared pictures stay on one graphics card.
  LUID id;
  ComPtr<IDXGIAdapter1> adapter, found;
  if (ex::Adapter(&id))
    for (UINT i = 0; !found && g_out.factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i) {
      DXGI_ADAPTER_DESC1 d;
      if (SUCCEEDED(adapter->GetDesc1(&d)) && !std::memcmp(&d.AdapterLuid, &id, sizeof(id))) found = adapter;
    }
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (!Ok(create(found.Get(), found ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
                 &g_out.device, nullptr, &g_out.context),
          "the Direct3D 11 device"))
    return false;
  ID3D11Device* const dev = g_out.device.Get();
  D3D11_SAMPLER_DESC s{};
  s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  const D3D11_BUFFER_DESC b{16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  return Ok(dev->CreateVertexShader(kHdrOutputVS, sizeof(kHdrOutputVS), nullptr, &g_out.vs), "the vertex shader") &&
         Ok(dev->CreatePixelShader(kHdrOutputPS, sizeof(kHdrOutputPS), nullptr, &g_out.ps), "the pixel shader") &&
         Ok(dev->CreateSamplerState(&s, &g_out.sampler), "the sampler") &&
         Ok(dev->CreateBuffer(&b, nullptr, &g_out.settings), "the settings");
}

bool MakePictures(IDirect3DDevice9* dev, UINT w, UINT h) {
  for (Shared& p : g_out.pictures) {
    p = {};
    HANDLE handle = nullptr;
    ComPtr<ID3D11Texture2D> seen;
    if (!Ok(dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &p.texture, &handle), "a shared picture") ||
        !Ok(p.texture->GetSurfaceLevel(0, &p.surface), "its surface") ||
        !Ok(dev->CreateQuery(D3DQUERYTYPE_EVENT, &p.done), "its query") ||
        !Ok(g_out.device->OpenSharedResource(handle, IID_PPV_ARGS(&seen)), "opening it") ||
        !Ok(g_out.device->CreateShaderResourceView(seen.Get(), nullptr, &p.view), "its view"))
      return false;
  }
  return true;
}

// Last of all: once this swap chain is on the window, Direct3D 9 can no longer present to it.
bool MakeChain(HWND window, UINT w, UINT h) {
  DXGI_SWAP_CHAIN_DESC1 d{};
  d.Width = w, d.Height = h;
  d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
  d.SampleDesc.Count = 1;
  d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  d.BufferCount = 2;
  d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  d.Scaling = DXGI_SCALING_STRETCH;
  d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
  ComPtr<IDXGISwapChain1> chain;
  if (!Ok(g_out.factory->CreateSwapChainForHwnd(g_out.device.Get(), window, &d, nullptr, nullptr, &chain), "the swap chain")) return false;
  g_out.factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
  if (!Ok(chain.As(&g_out.chain), "its interface") ||
      !Ok(g_out.chain->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709), "its colour space"))
    return false;
  ComPtr<IDXGIDevice1> queue;
  if (SUCCEEDED(g_out.device.As(&queue))) queue->SetMaximumFrameLatency(1);
  g_out.window = window;
  return true;
}

bool MakeTarget() {
  ComPtr<ID3D11Texture2D> back;
  return Ok(g_out.chain->GetBuffer(0, IID_PPV_ARGS(&back)), "the swap chain's picture") &&
         Ok(g_out.device->CreateRenderTargetView(back.Get(), nullptr, &g_out.target), "its target");
}

void DropPictures() {
  if (g_out.context) g_out.context->ClearState();
  for (Shared& p : g_out.pictures) p = {};
  g_submitted = false;
}

bool Ready(IDirect3DDevice9* dev, const D3DSURFACE_DESC& d) {
  if (!g_out.device && !MakeDevice()) return false;
  if ((!g_out.pictures[0].view || g_out.w != d.Width || g_out.h != d.Height) && !MakePictures(dev, d.Width, d.Height)) return false;
  if (!g_out.chain) {
    D3DDEVICE_CREATION_PARAMETERS made;
    if (FAILED(dev->GetCreationParameters(&made)) || !MakeChain(made.hFocusWindow, d.Width, d.Height)) return false;
    LOG("hdr: output %ux%u", d.Width, d.Height);
  } else if (g_out.w != d.Width || g_out.h != d.Height) {
    g_out.target.Reset();
    g_out.context->ClearState();
    g_out.context->Flush();
    if (!Ok(g_out.chain->ResizeBuffers(0, d.Width, d.Height, DXGI_FORMAT_UNKNOWN, 0), "a new size") ||
        !Ok(g_out.chain->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709), "its colour space"))
      return false;
    LOG("hdr: output now %ux%u", d.Width, d.Height);
  }
  g_out.w = d.Width, g_out.h = d.Height;
  return g_out.target || MakeTarget();
}

// Hands the finished picture to the graphics card, so that it works on it while the frame limiter waits.
bool Submit(IDirect3DDevice9* dev) {
  g_submitted = false;
  ComPtr<IDirect3DSurface9> back;
  D3DSURFACE_DESC d;
  if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || FAILED(back->GetDesc(&d)) || !Ready(dev, d)) return false;
  Shared& p = g_out.pictures[g_next];
  if (!Ok(dev->StretchRect(back.Get(), nullptr, p.surface.Get(), nullptr, D3DTEXF_NONE), "copying the picture")) return false;
  p.done->Issue(D3DISSUE_END);
  p.done->GetData(nullptr, 0, D3DGETDATA_FLUSH);
  g_submitted = true;
  return true;
}

// Direct3D 11 does not know when Direct3D 9 is done with a shared picture.
void WaitFor(IDirect3DQuery9* done) {
  LARGE_INTEGER hz, start, now;
  QueryPerformanceFrequency(&hz);
  QueryPerformanceCounter(&start);
  while (done->GetData(nullptr, 0, D3DGETDATA_FLUSH) == S_FALSE) {
    QueryPerformanceCounter(&now);
    const long long ms = (now.QuadPart - start.QuadPart) * 1000 / hz.QuadPart;
    if (ms > 200) {
      LOG("hdr: a picture took more than 200 ms");
      return;
    }
    if (ms > 4) Sleep(1);
    else SwitchToThread();
  }
}

// The middle of what is shown, for the test program.
void Report() {
  probe::g_output_wanted = false;
  ComPtr<ID3D11Resource> shown;
  g_out.target->GetResource(&shown);
  const D3D11_TEXTURE2D_DESC d{1, 1, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
  ComPtr<ID3D11Texture2D> copy;
  if (FAILED(g_out.device->CreateTexture2D(&d, nullptr, &copy))) return;
  const D3D11_BOX box{g_out.w / 2, g_out.h / 2, 0, g_out.w / 2 + 1, g_out.h / 2 + 1, 1};
  g_out.context->CopySubresourceRegion(copy.Get(), 0, 0, 0, 0, shown.Get(), 0, &box);
  D3D11_MAPPED_SUBRESOURCE m;
  if (FAILED(g_out.context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) return;
  float v[3];
  for (int i = 0; i < 3; ++i) {
    const uint16_t x = static_cast<const uint16_t*>(m.pData)[i];
    const float part = static_cast<float>(x & 0x3FF) / 1024;
    const int e = x >> 10 & 31;
    v[i] = e ? std::ldexp(1 + part, e - 15) : std::ldexp(part, -14);
  }
  g_out.context->Unmap(copy.Get(), 0);
  LOG("hdr: shows %.1f %.1f %.1f nits in the middle", v[0] * 80, v[1] * 80, v[2] * 80);
}

HRESULT Show() {
  Shared& p = g_out.pictures[g_next];
  g_next ^= 1;
  g_submitted = false;
  WaitFor(p.done.Get());
  LookAtScreen();
  const bool hdr = g_on.On() && g_screen.hdr;
  const float peak = g_peak.Int() ? g_peak.Float() : g_screen.peak > 0 ? g_screen.peak : 1000;
  const float values[4] = {hdr ? 1.f : 0.f, hdr ? g_white.Float() : g_screen.sdr_white, std::max(peak, g_white.Float()), g_highlight.Float()};
  ID3D11DeviceContext* const cx = g_out.context.Get();
  cx->UpdateSubresource(g_out.settings.Get(), 0, nullptr, values, 0, 0);
  const D3D11_VIEWPORT view{0, 0, static_cast<float>(g_out.w), static_cast<float>(g_out.h), 0, 1};
  cx->RSSetViewports(1, &view);
  cx->OMSetRenderTargets(1, g_out.target.GetAddressOf(), nullptr);
  cx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  cx->VSSetShader(g_out.vs.Get(), nullptr, 0);
  cx->PSSetShader(g_out.ps.Get(), nullptr, 0);
  cx->PSSetSamplers(0, 1, g_out.sampler.GetAddressOf());
  cx->PSSetConstantBuffers(0, 1, g_out.settings.GetAddressOf());
  cx->PSSetShaderResources(0, 1, p.view.GetAddressOf());
  cx->Draw(3, 0);
  ID3D11ShaderResourceView* const none = nullptr;
  cx->PSSetShaderResources(0, 1, &none);
  if (probe::g_output_wanted) Report();
  return g_out.chain->Present(g_interval, 0);
}

bool Present(IDirect3DDevice9* dev, HRESULT* hr) {
  if (g_stage < 3 || g_failures > 3 || dev != ex::Device()) return false;
  const bool ok = g_submitted || Submit(dev);
  const HRESULT shown = ok ? Show() : E_FAIL;
  if (SUCCEEDED(shown)) {
    g_failures = 0;
    *hr = D3D_OK;
    return true;
  }
  LOG("hdr: the picture could not be shown (%#lx), starting afresh", shown);
  if (g_out.context) g_out.context->ClearState();
  g_out = {};
  if (++g_failures > 3) LOG("hdr: given up, Direct3D 9 shows the pictures");
  *hr = D3D_OK;
  return g_failures <= 3;
}

IDirect3DDevice9* Create(UINT adapter, D3DDEVTYPE type, HWND window, DWORD behaviour, D3DPRESENT_PARAMETERS& pp) {
  DropPictures();
  IDirect3DDevice9* const dev = ex::Create(adapter, type, window, behaviour, pp, g_stage >= 2);
  if (dev) g_interval = pp.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? 0 : 1;
  else LOG("hdr: not possible here, the game runs as usual");
  return dev;
}

void Adjust(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS& pp) {
  if (dev != ex::Device()) return;
  DropPictures();
  ex::Adjust(pp);
  g_interval = pp.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? 0 : 1;
}

}  // namespace

D3DFORMAT TargetFormat() { return g_stage >= 2 ? D3DFMT_A16B16G16R16F : D3DFMT_A8R8G8B8; }

void Rest() {
  IDirect3DDevice9* const dev = ex::Device();
  if (g_out.chain) {
    g_out.target.Reset();
    g_out.context->ClearState();
    g_out.context->Flush();
    g_out.w = g_out.h = 0;  // the next picture gives it its size again
    if (Ok(g_out.chain->ResizeBuffers(0, 8, 8, DXGI_FORMAT_UNKNOWN, 0), "a small size") && MakeTarget()) {
      const float black[4] = {0, 0, 0, 1};
      g_out.context->ClearRenderTargetView(g_out.target.Get(), black);
      g_out.chain->Present(0, 0);
    }
    g_out.target.Reset();
    g_out.context->ClearState();
    g_out.context->Flush();  // what was let go is only given back with this
    ComPtr<IDXGIDevice3> card;
    if (SUCCEEDED(g_out.device.As(&card))) card->Trim();
  }
  ComPtr<IDirect3DQuery9> done;
  if (dev && SUCCEEDED(dev->CreateQuery(D3DQUERYTYPE_EVENT, &done))) {
    done->Issue(D3DISSUE_END);
    WaitFor(done.Get());
  }
}

void Install() {
  g_white.format = "%.0f nits";
  g_peak.format = "%.0f nits";
  for (Setting* s : {&g_on, &g_white, &g_peak, &g_highlight}) settings::Register(*s);
  if (!g_on.On()) return;
  g_stage = 3;
  char text[8] = {};  // for looking at one step at a time
  if (GetEnvironmentVariableA("DW5_HDR_STAGE", text, sizeof(text))) g_stage = std::clamp(std::atoi(text), 0, 3);
  if (!g_stage) return;
  static const device::Output output{&Create, &Adjust, &Present};
  device::Use(output);
  // Before the frame limiter, after everything that draws.
  static const device::Client client{.name = "hdr", .order = 900, .present = [](IDirect3DDevice9* dev) {
                                       if (g_stage == 3 && g_failures <= 3 && dev == ex::Device()) Submit(dev);
                                     }};
  device::Add(client);
}

}  // namespace dw5::hdr
