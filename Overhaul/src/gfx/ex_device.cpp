#include "gfx/ex_device.h"

#include <windows.h>
#include <intrin.h>

#include <mutex>
#include <set>
#include <tuple>

#include "core/hooks.h"
#include "core/log.h"

namespace dw5::ex {
namespace {

IDirect3D9Ex* g_d3d = nullptr;
IDirect3DDevice9Ex* g_device = nullptr;
UINT g_adapter = 0;
bool g_large = false;
UINT g_width = 0, g_height = 0;  // of the back buffer

HRESULT(WINAPI* Texture_o)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
HRESULT(WINAPI* Volume_o)(IDirect3DDevice9*, UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9**, HANDLE*);
HRESULT(WINAPI* Cube_o)(IDirect3DDevice9*, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9**, HANDLE*);
HRESULT(WINAPI* Vertices_o)(IDirect3DDevice9*, UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9**, HANDLE*);
HRESULT(WINAPI* Indices_o)(IDirect3DDevice9*, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9**, HANDLE*);
HRESULT(WINAPI* Target_o)(IDirect3DDevice9*, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9**, HANDLE*);

// Every kind of thing the game makes, once each.
void Note(const char* what, DWORD usage, int format, int pool, HRESULT hr) {
  static std::mutex mutex;
  static std::set<std::tuple<const char*, DWORD, int, int, bool>> known;
  std::lock_guard lock(mutex);
  if (known.insert({what, usage, format, pool, FAILED(hr)}).second)
    LOG("ex: %s usage %#lx format %d pool %d -> %#lx", what, usage, format, pool, hr);
}

bool Ours(const void* caller) {
  static const auto range = [] {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Ours), &self);
    const auto base = reinterpret_cast<uintptr_t>(self);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(self)->e_lfanew);
    return std::pair{base, base + nt->OptionalHeader.SizeOfImage};
  }();
  const auto at = reinterpret_cast<uintptr_t>(caller);
  return at >= range.first && at < range.second;
}

// A picture of the whole screen: what is brighter than white is to survive in it. The smaller ones of the light effects
// stay as they are, so that the glow is as strong as the game made it.
bool Whole(UINT w, UINT h, D3DFORMAT f, const void* caller) {
  return g_large && w == g_width && h == g_height && (f == D3DFMT_A8R8G8B8 || f == D3DFMT_X8R8G8B8) && !Ours(caller);
}

// The managed pool: textures have to be dynamic to be filled by locking.
void Move(DWORD& usage, D3DPOOL& pool, bool texture) {
  if (pool != D3DPOOL_MANAGED) return;
  pool = D3DPOOL_DEFAULT;
  if (texture) usage |= D3DUSAGE_DYNAMIC;
}

HRESULT WINAPI Hook_Texture(IDirect3DDevice9* dev, UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                            IDirect3DTexture9** out, HANDLE* shared) {
  if (dev != g_device) return Texture_o(dev, w, h, levels, usage, format, pool, out, shared);
  const DWORD asked = usage;
  const D3DPOOL from = pool;
  if ((usage & D3DUSAGE_RENDERTARGET) && !shared && Whole(w, h, format, _ReturnAddress())) {
    const HRESULT hr = Texture_o(dev, w, h, levels, usage, D3DFMT_A16B16G16R16F, pool, out, shared);
    LOG("ex: picture of the screen %ux%u, float -> %#lx", w, h, hr);
    if (SUCCEEDED(hr)) return hr;
  }
  Move(usage, pool, true);
  const HRESULT hr = Texture_o(dev, w, h, levels, usage, format, pool, out, shared);
  Note("texture", asked, format, from, hr);
  return hr;
}

HRESULT WINAPI Hook_Volume(IDirect3DDevice9* dev, UINT w, UINT h, UINT d, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                           IDirect3DVolumeTexture9** out, HANDLE* shared) {
  if (dev != g_device) return Volume_o(dev, w, h, d, levels, usage, format, pool, out, shared);
  const DWORD asked = usage;
  const D3DPOOL from = pool;
  Move(usage, pool, true);
  const HRESULT hr = Volume_o(dev, w, h, d, levels, usage, format, pool, out, shared);
  Note("volume", asked, format, from, hr);
  return hr;
}

HRESULT WINAPI Hook_Cube(IDirect3DDevice9* dev, UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                         IDirect3DCubeTexture9** out, HANDLE* shared) {
  if (dev != g_device) return Cube_o(dev, edge, levels, usage, format, pool, out, shared);
  const DWORD asked = usage;
  const D3DPOOL from = pool;
  Move(usage, pool, true);
  const HRESULT hr = Cube_o(dev, edge, levels, usage, format, pool, out, shared);
  Note("cube", asked, format, from, hr);
  return hr;
}

HRESULT WINAPI Hook_Vertices(IDirect3DDevice9* dev, UINT size, DWORD usage, DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer9** out,
                             HANDLE* shared) {
  if (dev != g_device) return Vertices_o(dev, size, usage, fvf, pool, out, shared);
  const D3DPOOL from = pool;
  Move(usage, pool, false);
  const HRESULT hr = Vertices_o(dev, size, usage, fvf, pool, out, shared);
  Note("vertices", usage, 0, from, hr);
  return hr;
}

HRESULT WINAPI Hook_Indices(IDirect3DDevice9* dev, UINT size, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DIndexBuffer9** out,
                            HANDLE* shared) {
  if (dev != g_device) return Indices_o(dev, size, usage, format, pool, out, shared);
  const D3DPOOL from = pool;
  Move(usage, pool, false);
  const HRESULT hr = Indices_o(dev, size, usage, format, pool, out, shared);
  Note("indices", usage, format, from, hr);
  return hr;
}

HRESULT WINAPI Hook_Target(IDirect3DDevice9* dev, UINT w, UINT h, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples, DWORD quality,
                           BOOL lockable, IDirect3DSurface9** out, HANDLE* shared) {
  if (dev == g_device && !shared && !lockable && Whole(w, h, format, _ReturnAddress())) {
    const HRESULT hr = Target_o(dev, w, h, D3DFMT_A16B16G16R16F, samples, quality, lockable, out, shared);
    LOG("ex: target of the screen %ux%u, %d samples, float -> %#lx", w, h, samples, hr);
    if (SUCCEEDED(hr)) return hr;
  }
  const HRESULT hr = Target_o(dev, w, h, format, samples, quality, lockable, out, shared);
  if (dev == g_device) Note(lockable ? "lockable target" : "target", samples, format, D3DPOOL_DEFAULT, hr);
  return hr;
}

template <typename F>
bool HookSlot(int slot, F detour, F* original, const char* name) {
  return hooks::Detour((*reinterpret_cast<void***>(g_device))[slot], reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original),
                       name);
}

}  // namespace

void Adjust(D3DPRESENT_PARAMETERS& pp) {
  if (g_large && (pp.BackBufferFormat == D3DFMT_A8R8G8B8 || pp.BackBufferFormat == D3DFMT_X8R8G8B8))
    pp.BackBufferFormat = D3DFMT_A16B16G16R16F;
  if (!pp.Windowed) {
    LOG("ex: exclusive full screen asked for, a window it is");
    pp.Windowed = TRUE;
    pp.FullScreen_RefreshRateInHz = 0;
  }
  g_width = pp.BackBufferWidth;
  g_height = pp.BackBufferHeight;
}

IDirect3DDevice9* Create(UINT adapter, D3DDEVTYPE type, HWND window, DWORD behaviour, D3DPRESENT_PARAMETERS& pp, bool large) {
  g_device = nullptr;
  if (!g_d3d) {
    const HMODULE dll = GetModuleHandleW(L"d3d9.dll");
    const auto create = dll ? reinterpret_cast<decltype(&Direct3DCreate9Ex)>(GetProcAddress(dll, "Direct3DCreate9Ex")) : nullptr;
    if (!create || FAILED(create(D3D_SDK_VERSION, &g_d3d))) {
      LOG("ex: Direct3D 9Ex is not there");
      return nullptr;
    }
  }
  D3DPRESENT_PARAMETERS ours = pp;
  g_large = large;
  Adjust(ours);
  const HRESULT hr = g_d3d->CreateDeviceEx(adapter, type, window, behaviour, &ours, nullptr, &g_device);
  LOG("ex: device %ux%u format %d msaa %d -> %#lx", ours.BackBufferWidth, ours.BackBufferHeight, ours.BackBufferFormat,
      ours.MultiSampleType, hr);
  if (FAILED(hr) || !g_device) {
    g_device = nullptr;
    return nullptr;
  }
  hooks::Batch together;
  if (!HookSlot(23, &Hook_Texture, &Texture_o, "ex: textures") || !HookSlot(24, &Hook_Volume, &Volume_o, "ex: volumes") ||
      !HookSlot(25, &Hook_Cube, &Cube_o, "ex: cubes") || !HookSlot(26, &Hook_Vertices, &Vertices_o, "ex: vertices") ||
      !HookSlot(27, &Hook_Indices, &Indices_o, "ex: indices") || !HookSlot(28, &Hook_Target, &Target_o, "ex: targets")) {
    g_device->Release();
    g_device = nullptr;
    return nullptr;
  }
  g_adapter = adapter;
  pp = ours;
  g_width = pp.BackBufferWidth, g_height = pp.BackBufferHeight;
  return g_device;
}

IDirect3DDevice9* Device() { return g_device; }
bool Adapter(LUID* id) { return g_d3d && SUCCEEDED(g_d3d->GetAdapterLUID(g_adapter, id)); }

}  // namespace dw5::ex
