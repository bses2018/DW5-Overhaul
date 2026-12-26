#include "gfx/device.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "core/audio.h"
#include "core/hooks.h"
#include "core/log.h"

namespace dw5::device {
namespace {

std::vector<const Client*> g_clients;
IDirect3DDevice9* g_device = nullptr;
const Output* g_output = nullptr;
bool g_inside = false;  // a client is drawing: its own EndScene is not the game's

HRESULT(WINAPI* CreateDevice_o)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
HRESULT(WINAPI* Reset_o)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
HRESULT(WINAPI* Present_o)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
HRESULT(WINAPI* EndScene_o)(IDirect3DDevice9*);

template <typename F>
void Each(F f) {
  if (g_inside) return;
  g_inside = true;
  for (const Client* c : g_clients) f(*c);
  g_inside = false;
}

// The game goes on with these: it has to find its own choices.
void GiveBack(D3DPRESENT_PARAMETERS& pp, const D3DPRESENT_PARAMETERS& asked) {
  pp.BackBufferFormat = asked.BackBufferFormat;
  pp.Windowed = asked.Windowed;
  pp.FullScreen_RefreshRateInHz = asked.FullScreen_RefreshRateInHz;
}

HRESULT WINAPI Hook_Reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
  if (dev != g_device || !pp || g_inside) return Reset_o(dev, pp);
  Each([&](const Client& c) { if (c.before_reset) c.before_reset(dev, *pp); });
  const D3DPRESENT_PARAMETERS asked = *pp;
  if (g_output) g_output->before_reset(dev, *pp);
  const HRESULT hr = Reset_o(dev, pp);
  LOG("device: reset %ux%u -> %#lx", pp->BackBufferWidth, pp->BackBufferHeight, hr);
  if (g_output) GiveBack(*pp, asked);
  Each([&](const Client& c) { if (c.after_reset) c.after_reset(dev, hr); });
  return hr;
}

HRESULT WINAPI Hook_Present(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) {
  if (dev == g_device) Each([&](const Client& c) { if (c.present) c.present(dev); });
  HRESULT hr;
  if (dev == g_device && g_output && g_output->present(dev, &hr)) return hr;
  return Present_o(dev, a, b, w, r);
}

HRESULT WINAPI Hook_EndScene(IDirect3DDevice9* dev) {
  if (dev == g_device) Each([&](const Client& c) { if (c.end_scene) c.end_scene(dev); });
  return EndScene_o(dev);
}

void** Vtable(void* object) { return *static_cast<void***>(object); }

template <typename F>
bool HookSlot(void* object, int slot, F detour, F* original, const char* name) {
  return hooks::Detour(Vtable(object)[slot], reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original), name);
}

HRESULT WINAPI Hook_CreateDevice(IDirect3D9* d3d, UINT adapter, D3DDEVTYPE type, HWND w, DWORD behaviour,
                                 D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
  static bool busy = false;  // the other way may come through here itself
  if (!pp || !out || g_inside || busy) return CreateDevice_o(d3d, adapter, type, w, behaviour, pp, out);
  const D3DPRESENT_PARAMETERS asked = *pp;
  const DWORD asked_behaviour = behaviour;
  Each([&](const Client& c) { if (c.before_create) c.before_create(d3d, *pp, behaviour); });
  const D3DPRESENT_PARAMETERS wanted = *pp;
  HRESULT hr = D3D_OK;
  busy = true;
  *out = g_output ? g_output->create(adapter, type, w, behaviour, *pp) : nullptr;
  busy = false;
  if (*out) GiveBack(*pp, wanted);
  else hr = CreateDevice_o(d3d, adapter, type, w, behaviour, pp, out);
  if (FAILED(hr) && (std::memcmp(&asked, pp, sizeof(asked)) || behaviour != asked_behaviour)) {
    LOG("device: our parameters failed (%#lx), using the game's", hr);
    *pp = asked;
    hr = CreateDevice_o(d3d, adapter, type, w, asked_behaviour, pp, out);
  }
  LOG("device: created %ux%u format %d msaa %d windowed %d interval %#x flags %#lx -> %#lx", pp->BackBufferWidth,
      pp->BackBufferHeight, pp->BackBufferFormat, pp->MultiSampleType, pp->Windowed, pp->PresentationInterval, behaviour, hr);
  if (FAILED(hr) || !*out) return hr;
  g_device = *out;
  audio::WatchStart();
  {
    hooks::Batch together;
    HookSlot(g_device, 16, &Hook_Reset, &Reset_o, "device reset");
    HookSlot(g_device, 17, &Hook_Present, &Present_o, "present");
    HookSlot(g_device, 42, &Hook_EndScene, &EndScene_o, "end of scene");
  }
  Each([&](const Client& c) { if (c.created) c.created(g_device, *pp); });
  return hr;
}

}  // namespace

void Add(const Client& c) {
  g_clients.push_back(&c);
  std::stable_sort(g_clients.begin(), g_clients.end(), [](const Client* a, const Client* b) { return a->order < b->order; });
}

void Use(const Output& output) { g_output = &output; }
IDirect3DDevice9* Get() { return g_device; }
bool Drawing() { return g_inside; }

void Install() {
  // The d3d9.dll the process already uses: the game imports it, a test program links it.
  const HMODULE dll = GetModuleHandleW(L"d3d9.dll");
  const auto create = dll ? reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(dll, "Direct3DCreate9")) : nullptr;
  IDirect3D9* d3d = create ? create(D3D_SDK_VERSION) : nullptr;
  if (!d3d) {
    LOG("device: no Direct3D 9 in this process");
    return;
  }
  HookSlot(d3d, 16, &Hook_CreateDevice, &CreateDevice_o, "device creation");
  d3d->Release();
}

}  // namespace dw5::device
