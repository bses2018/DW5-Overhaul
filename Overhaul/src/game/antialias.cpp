// Multisampling and anisotropic filtering, both changed while the game runs.
//
// MSAA: the game can draw the 3D picture with 4 samples, but only in full screen: in a window it
// switches the option off, and when it makes the device it asks for no samples and a swap mode that
// does not allow them. The getter of the option (0 = on) then has to say what the device really got,
// since the game makes matching surfaces by it. Those take their number from constants in the code,
// which are rewritten to the wanted one right before each reset.
//
// Anisotropic filtering: the game's option is built into each model as it is loaded, so it would only
// show after the next load. The device's sampler states are changed on their way instead.
#include "game/antialias.h"

#include <d3d9.h>
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstring>
#include <cstdint>

#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "game/display.h"
#include "game/site.h"
#include "gfx/device.h"
#include "gfx/hdr.h"

namespace dw5::antialias {
namespace {

using settings::Page;
using settings::Setting;
using settings::Type;

Setting g_msaa{Page::kImage, "Antialiasing", "msaa", "MSAA (multisample anti-aliasing)",
               "Renders the edges of officers, weapons and buildings with several samples per pixel. The cleanest edges, but "
               "leaves, fences and shimmer inside textures stay as they are. Costs graphics card time and video memory; 4x is the "
               "usual choice. Game default is the game's own 4x option, which it only offers in exclusive full screen. Applies at "
               "once.",
               Type::kChoice, 0, 0, 3, 1, "Game default\0" "2x\0" "4x\0" "8x\0"};
Setting g_filter{Page::kImage, "Antialiasing", "anisotropic", "Anisotropic filtering",
                 "Keeps the ground, walls and other surfaces seen at a flat angle sharp into the distance, where normal texture "
                 "filtering blurs them. 16x is the sharpest and costs next to nothing on a current graphics card. Applies at once.",
                 Type::kChoice, 0, 0, 4, 1, "Game default\0" "2x\0" "4x\0" "8x\0" "16x\0"};

// ---- MSAA -----------------------------------------------------------------------------------

const engine::Site kOption{0x4E7C30, "E8 8B BD FF FF 0F B6 80 BF 00 00 00 C3", "msaa: option"};
const engine::Site kSetUpAsks{0x418F08, "E8 23 ED 0C 00 33 FF 85 C0", "msaa: device set-up"};
const engine::Site kRowAsks{0x527C50, "E8 DB FF FB FF 85 C0", "msaa: row in the options"};
const engine::Site kFullScreenOnly{0x418F17, "39 7E 3C 0F 85 E4 00 00 00", "msaa: full screen only"};
const engine::Site kNoSamples{0x6143DC, "39 5A 0C 89 7C 24 64 74 04 89 5C 24 64", "msaa: samples in a window"};
const engine::Site kSwap{0x6143F7, "39 58 0C C7 44 24 6C 01 00 00 00 74 08 C7 44 24 6C 02 00 00 00", "msaa: swap mode in a window"};
// The number of samples: the test, the device, and four surfaces.
const engine::Site kCounts[] = {{0x418F29, "57 6A 04 57 6A 15 52", "msaa: samples tested"},
                                {0x418F37, "C7 46 48 04 00 00 00", "msaa: samples of the device"},
                                {0x410A5F, "6A 04", "msaa: samples of the picture"},
                                {0x410A7E, "6A 04", "msaa: samples of its depth"},
                                {0x41B246, "6A 04", "msaa: samples of the half picture"},
                                {0x41418C, "6A 04 6A 15 53 55 C7 44 24 3C", "msaa: samples of the lit picture"}};
constexpr size_t kCountOffsets[] = {2, 3, 1, 1, 1, 1};

struct App {
  uint8_t a[0x3C];
  int windowed;     // +3C
  uint8_t b[8];
  int samples;      // +48, of the device
  uint8_t c[0x30];
  IDirect3D9* d3d;  // +7C
  uint8_t d[0x50];
  D3DDEVTYPE type;  // +D0
  UINT adapter;     // +D4
};
static_assert(offsetof(App, samples) == 0x48 && offsetof(App, d3d) == 0x7C && offsetof(App, adapter) == 0xD4);
App& TheApp() { return *reinterpret_cast<App*>(0x690F90); }

uint8_t g_count = 4;  // in the code now
bool g_ready = false;  // this is the game, and the sites are patched

void SetCount(int samples) {
  const auto n = static_cast<uint8_t>(samples);
  if (n == g_count) return;
  for (size_t i = 0; i < std::size(kCounts); ++i) hooks::Write(kCounts[i].at + kCountOffsets[i], &n, 1);
  g_count = n;
}

// The most samples up to the wanted number that the graphics card has for the game's two formats.
int Supported(int wanted) {
  const App& app = TheApp();
  if (!app.d3d) return wanted;
  for (int n = wanted; n >= 2; n /= 2) {
    const auto type = static_cast<D3DMULTISAMPLE_TYPE>(n);
    if (SUCCEEDED(app.d3d->CheckDeviceMultiSampleType(app.adapter, app.type, hdr::TargetFormat(), FALSE, type, nullptr)) &&
        SUCCEEDED(app.d3d->CheckDeviceMultiSampleType(app.adapter, app.type, D3DFMT_D24S8, FALSE, type, nullptr)))
      return n;
  }
  return 0;
}

uintptr_t Caller(const void* back) { return reinterpret_cast<uintptr_t>(back) - 5; }

int(__cdecl* Option_o)();
int __cdecl Hook_Option() {
  const uintptr_t from = Caller(_ReturnAddress());
  if (from == kSetUpAsks.at) {  // 0 = ask for samples
    if (display::Resting()) return 1;
    if (g_msaa.On()) {
      const int wanted = 1 << g_msaa.Int(), n = Supported(wanted);
      LOG("msaa: %dx wanted, %dx used", wanted, n);
      SetCount(n ? n : 4);
      return n ? 0 : 1;
    }
    SetCount(4);
    return TheApp().windowed ? 1 : Option_o();
  }
  if (from == kRowAsks.at) return g_msaa.On() ? 0 : Option_o();
  if (from >= 0x526000 && from < 0x529000) return Option_o();  // the options menu shows its own value
  return TheApp().samples ? 0 : 1;
}

void InstallMsaa() {
  if (!engine::Check({&kOption, &kSetUpAsks, &kRowAsks, &kFullScreenOnly, &kNoSamples, &kSwap, &kCounts[0], &kCounts[1], &kCounts[2],
                      &kCounts[3], &kCounts[4], &kCounts[5]}))
    return;
  if (!engine::Hook(kOption, reinterpret_cast<void*>(&Hook_Option), reinterpret_cast<void**>(&Option_o))) return;
  const uint8_t nops[6] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90}, jump = 0xEB;
  engine::Patch(kFullScreenOnly, 3, nops, sizeof(nops));
  engine::Patch(kNoSamples, 7, &jump, 1);
  engine::Patch(kSwap, 11, &jump, 1);
  g_ready = true;
}

// ---- anisotropic filtering --------------------------------------------------------------------

constexpr DWORD kSamplers = 16;
DWORD g_asked[kSamplers][2];  // what the game set last: filter, anisotropy; filter 0 = nothing yet
DWORD g_most = 16;            // of the graphics card
DWORD g_mip[kSamplers];       // the game's own filter between the levels
bool g_levels[kSamplers];     // a picture with levels of ours is on it
float g_bias[kSamplers];

HRESULT(WINAPI* SetSampler_o)(IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD);

DWORD Level() { return g_filter.On() ? std::min(g_most, DWORD{1} << g_filter.Int()) : 0; }

HRESULT WINAPI Hook_SetSampler(IDirect3DDevice9* dev, DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) {
  // The overlay and the edge smoothing draw whole pictures, and put the game's states back themselves.
  if (dev != device::Get() || sampler >= kSamplers || device::Drawing()) return SetSampler_o(dev, sampler, type, value);
  if (type == D3DSAMP_MINFILTER) {
    g_asked[sampler][0] = value;
    if (const DWORD level = Level(); level && (value == D3DTEXF_LINEAR || value == D3DTEXF_ANISOTROPIC)) {
      SetSampler_o(dev, sampler, D3DSAMP_MAXANISOTROPY, level);
      value = D3DTEXF_ANISOTROPIC;
    }
  } else if (type == D3DSAMP_MIPFILTER) {
    g_mip[sampler] = value;
    if (g_levels[sampler]) value = D3DTEXF_LINEAR;
  } else if (type == D3DSAMP_MAXANISOTROPY) {
    g_asked[sampler][1] = value;
    if (const DWORD level = Level()) value = level;
  }
  return SetSampler_o(dev, sampler, type, value);
}

void Forget() {
  for (auto& a : g_asked) a[0] = 0, a[1] = 1;
  for (DWORD i = 0; i < kSamplers; ++i) g_mip[i] = D3DTEXF_NONE, g_levels[i] = false, g_bias[i] = 0;
}

// The game sets a state only when it changes: put the new level into those it has set already.
void Refilter(const Setting&) {
  IDirect3DDevice9* dev = device::Get();
  if (!dev || !SetSampler_o) return;
  const DWORD level = Level();
  for (DWORD i = 0; i < kSamplers; ++i) {
    const DWORD filter = g_asked[i][0];
    if (!filter) continue;
    const bool ours = level && (filter == D3DTEXF_LINEAR || filter == D3DTEXF_ANISOTROPIC);
    SetSampler_o(dev, i, D3DSAMP_MAXANISOTROPY, level ? level : g_asked[i][1]);
    SetSampler_o(dev, i, D3DSAMP_MINFILTER, ours ? static_cast<DWORD>(D3DTEXF_ANISOTROPIC) : filter);
  }
}

void OnCreated(IDirect3DDevice9* dev, const D3DPRESENT_PARAMETERS&) {
  D3DCAPS9 caps;
  if (SUCCEEDED(dev->GetDeviceCaps(&caps))) g_most = std::max<DWORD>(1, caps.MaxAnisotropy);
  Forget();
  constexpr int kSetSamplerState = 69;
  hooks::Detour((*reinterpret_cast<void***>(dev))[kSetSamplerState], reinterpret_cast<void*>(&Hook_SetSampler),
                reinterpret_cast<void**>(&SetSampler_o), "sampler states");
}

// Going from full screen to a window, the game's options switch the device's sampling off.
void OnPresent(IDirect3DDevice9* dev) {
  if (g_ready && g_msaa.On() && TheApp().samples) dev->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, TRUE);
}

}  // namespace

// Half a level towards the larger one: at 3840x2160 the pictures have about as many pixels as the screen, and stay
// as sharp as without levels.
void Levels(IDirect3DDevice9* dev, DWORD sampler, bool on, bool world) {
  const float bias = on && !world ? -0.5f : 0.0f;  // sheets of the menus; in the 3D picture it would shimmer
  if (!SetSampler_o || sampler >= kSamplers || (g_levels[sampler] == on && g_bias[sampler] == bias)) return;
  g_levels[sampler] = on;
  g_bias[sampler] = bias;
  DWORD bits;
  std::memcpy(&bits, &bias, 4);
  SetSampler_o(dev, sampler, D3DSAMP_MIPMAPLODBIAS, bits);
  SetSampler_o(dev, sampler, D3DSAMP_MIPFILTER, on ? static_cast<DWORD>(D3DTEXF_LINEAR) : g_mip[sampler]);
}

void Install() {
  g_msaa.words = "default\0" "2x\0" "4x\0" "8x\0";
  g_msaa.changed = [](const Setting&) { display::Reset(); };
  g_filter.words = "default\0" "2x\0" "4x\0" "8x\0" "16x\0";
  g_filter.changed = &Refilter;
  settings::Register(g_msaa);
  settings::Register(g_filter);
  InstallMsaa();
  static const device::Client client{.name = "filter",
                                     .order = 2,
                                     .created = &OnCreated,
                                     .after_reset = [](IDirect3DDevice9*, HRESULT) { Forget(); },
                                     .present = &OnPresent};
  device::Add(client);
}

}  // namespace dw5::antialias
