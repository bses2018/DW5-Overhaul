// Draws a slanted edge, smooths it with FXAA and SMAA and looks at the pixels: the edge gets steps in
// between, flat areas and the device's state stay as they were. The window is never shown.
//   aa_test [folder for pictures]
#include <windows.h>
#include <d3d9.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/settings.h"
#include "gfx/post_aa.h"

namespace {

int g_failed = 0;
void Check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_failed;
}

constexpr int kW = 320, kH = 240;

void Draw(IDirect3DDevice9* dev) {
  struct V {
    float x, y, z, w;
    DWORD c;
  };
  const V t[3] = {{-0.5f, -0.5f, 0, 1, 0xFFFFFFFF}, {280, 60, 0, 1, 0xFFFFFFFF}, {-0.5f, 220, 0, 1, 0xFFFFFFFF}};
  dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF202020, 1, 0);
  dev->BeginScene();
  dev->SetRenderState(D3DRS_LIGHTING, FALSE);
  dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
  dev->SetRenderState(D3DRS_ZENABLE, FALSE);
  dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
  dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, t, sizeof(V));
  dev->EndScene();
}

std::vector<uint32_t> Read(IDirect3DDevice9* dev) {
  std::vector<uint32_t> px(kW * kH);
  IDirect3DSurface9 *back = nullptr, *sys = nullptr;
  dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
  dev->CreateOffscreenPlainSurface(kW, kH, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, nullptr);
  D3DLOCKED_RECT r;
  if (back && sys && SUCCEEDED(dev->GetRenderTargetData(back, sys)) && SUCCEEDED(sys->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
    for (int y = 0; y < kH; ++y) std::memcpy(&px[y * kW], static_cast<char*>(r.pBits) + y * r.Pitch, kW * 4);
    sys->UnlockRect();
  }
  if (sys) sys->Release();
  if (back) back->Release();
  for (uint32_t& p : px) p &= 0xFFFFFF;
  return px;
}

void Save(const std::string& path, const std::vector<uint32_t>& px) {
  BITMAPFILEHEADER f{0x4D42, static_cast<DWORD>(54 + px.size() * 4), 0, 0, 54};
  BITMAPINFOHEADER i{40, kW, -kH, 1, 32};
  if (FILE* o = std::fopen(path.c_str(), "wb")) {
    std::fwrite(&f, 14, 1, o), std::fwrite(&i, 40, 1, o), std::fwrite(px.data(), 4, px.size(), o);
    std::fclose(o);
  }
}

int Between(const std::vector<uint32_t>& px) {
  int n = 0;
  for (uint32_t p : px) n += p != 0x202020 && p != 0xFFFFFF;
  return n;
}

}  // namespace

int main(int argc, char** argv) {
  dw5::post_aa::Install();  // the game is not here: its hook is not made, the setting is
  dw5::settings::Setting* mode = nullptr;
  for (auto* s : dw5::settings::All())
    if (!std::strcmp(s->key, "post_aa")) mode = s;
  Check(mode != nullptr, "the setting is there");
  IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
  HWND w = CreateWindowA("STATIC", "aa_test", WS_POPUP, 0, 0, kW, kH, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
  D3DPRESENT_PARAMETERS pp{};
  pp.BackBufferWidth = kW, pp.BackBufferHeight = kH, pp.BackBufferFormat = D3DFMT_X8R8G8B8, pp.BackBufferCount = 1;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD, pp.hDeviceWindow = w, pp.Windowed = TRUE;
  pp.EnableAutoDepthStencil = TRUE, pp.AutoDepthStencilFormat = D3DFMT_D24S8;
  IDirect3DDevice9* dev = nullptr;
  if (d3d) d3d->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev);
  Check(dev != nullptr, "device is created");
  if (!dev || !mode) return 1;
  const char* const names[] = {"off", "fxaa", "smaa"};
  std::vector<uint32_t> plain;
  for (int m = 0; m < 3; ++m) {
    dw5::settings::Set(*mode, static_cast<float>(m));
    Draw(dev);
    IDirect3DSurface9 *depth = nullptr, *after = nullptr;
    dev->GetDepthStencilSurface(&depth);
    DWORD fvf = 0, cull = 0;
    dw5::post_aa::Apply(dev);
    dev->GetFVF(&fvf);
    dev->GetRenderState(D3DRS_CULLMODE, &cull);
    dev->GetDepthStencilSurface(&after);
    const auto px = Read(dev);
    if (argc > 1) Save(std::string(argv[1]) + "\\aa_" + names[m] + ".bmp", px);
    const int n = Between(px);
    std::printf("%s: %d pixels in between\n", names[m], n);
    if (m == 0) {
      plain = px;
      Check(n == 0, "the plain picture has a hard edge");
      continue;
    }
    Check(n > 150 && n < 4000, "the edge is smoothed, and only the edge");
    Check(px[120 * kW + 10] == 0xFFFFFF && px[20 * kW + 300] == 0x202020, "flat areas are unchanged");
    Check(fvf == (D3DFVF_XYZRHW | D3DFVF_DIFFUSE) && cull == D3DCULL_NONE && depth == after, "the device's state is put back");
    if (depth) depth->Release();
    if (after) after->Release();
  }
  std::printf("%d failed\n", g_failed);
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), g_failed ? 1 : 0);
}
