// Edge smoothing over the finished 3D picture, before the HUD is drawn: FXAA, or SMAA with its
// two extra passes. From the Dynasty Warriors 6 overhaul, where it runs after the game's
// composite shader; here 0x4108D0, which copies the finished picture for the next effects, is
// called once a frame at the right moment.
#include "gfx/post_aa.h"

#include <d3d9.h>
#include <windows.h>

#include <cstring>

#include "core/log.h"
#include "core/settings.h"
#include "game/site.h"
#include "gfx/device.h"

#include "gfx/shaders/smaa/AreaTex.h"
#include "gfx/shaders/smaa/SearchTex.h"

#include "post_aa_ps.h"
#include "post_aa_vs.h"
#include "smaa_Blend_ps.h"
#include "smaa_Blend_vs.h"
#include "smaa_Edge_ps.h"
#include "smaa_Edge_vs.h"
#include "smaa_Neighbor_ps.h"
#include "smaa_Neighbor_vs.h"

namespace dw5::post_aa {
namespace {

settings::Setting g_mode{settings::Page::kImage, "Antialiasing", "post_aa", "Post-process anti-aliasing",
                         "Smooths jagged edges in the finished 3D picture, also where MSAA cannot: leaves, fences, hair. FXAA is the "
                         "cheapest and softens the picture a little. SMAA finds edges more precisely and keeps textures sharper. "
                         "Works alone or together with MSAA. The HUD is not touched. Applies at once.",
                         settings::Type::kChoice, 0, 0, 2, 1, "Off\0" "FXAA\0" "SMAA\0"};

const engine::Site kFinished{0x4108D0, "8B 44 24 04 56 8B B0 E8 00 00 00 57 8B 3D 34 08 6B 00", "post_aa: finished 3D picture"};

bool g_failed = false;
bool g_smaa_failed = false;

IDirect3DTexture9* g_copy = nullptr;
UINT g_copy_w = 0, g_copy_h = 0;
D3DFORMAT g_copy_fmt = D3DFMT_UNKNOWN;
IDirect3DStateBlock9* g_state = nullptr;
IDirect3DVertexDeclaration9* g_decl = nullptr;
IDirect3DVertexShader9* g_vs = nullptr;
IDirect3DPixelShader9* g_ps = nullptr;

// SMAA: two targets of the screen's size, two lookup tables (all released on Reset) and three
// pairs of shaders (kept).
IDirect3DTexture9* g_edges = nullptr;
IDirect3DTexture9* g_blend = nullptr;
UINT g_smaa_w = 0, g_smaa_h = 0;
IDirect3DTexture9* g_area = nullptr;
IDirect3DTexture9* g_search = nullptr;
IDirect3DVertexShader9* g_smaa_vs[3] = {};
IDirect3DPixelShader9* g_smaa_ps[3] = {};

template <typename T>
void SafeRelease(T*& p) {
  if (p) p->Release(), p = nullptr;
}

void ReleaseResources() {
  SafeRelease(g_copy);
  SafeRelease(g_state);
  SafeRelease(g_edges);
  SafeRelease(g_blend);
  SafeRelease(g_area);
  SafeRelease(g_search);
  g_copy_w = g_copy_h = 0;
  g_smaa_w = g_smaa_h = 0;
}

bool EnsureResources(IDirect3DDevice9* dev, const D3DSURFACE_DESC& rt) {
  if (!g_vs && FAILED(dev->CreateVertexShader(reinterpret_cast<const DWORD*>(kPostAaVS), &g_vs))) return false;
  if (!g_ps && FAILED(dev->CreatePixelShader(reinterpret_cast<const DWORD*>(kPostAaPS), &g_ps))) return false;
  if (!g_decl) {
    const D3DVERTEXELEMENT9 elems[] = {
        {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END()};
    if (FAILED(dev->CreateVertexDeclaration(elems, &g_decl))) return false;
  }
  if (!g_state && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &g_state))) return false;
  if (!g_copy || g_copy_w != rt.Width || g_copy_h != rt.Height || g_copy_fmt != rt.Format) {
    SafeRelease(g_copy);
    if (FAILED(dev->CreateTexture(rt.Width, rt.Height, 1, D3DUSAGE_RENDERTARGET, rt.Format, D3DPOOL_DEFAULT,
                                  &g_copy, nullptr))) {
      LOG("post_aa: cannot create a %ux%u copy in format %d", rt.Width, rt.Height, static_cast<int>(rt.Format));
      return false;
    }
    g_copy_w = rt.Width;
    g_copy_h = rt.Height;
    g_copy_fmt = rt.Format;
    LOG("post_aa: frame copy %ux%u, format %d", rt.Width, rt.Height, static_cast<int>(rt.Format));
  }
  return true;
}

// A lookup table as a DEFAULT-pool texture. `fmt` first; if the device
// refuses it, A8R8G8B8 with the first channel in RGB and the second in A, which
// the shaders read the same way (.ra for AreaTex, .r for SearchTex).
IDirect3DTexture9* CreateLut(IDirect3DDevice9* dev, UINT w, UINT h, D3DFORMAT fmt, const unsigned char* bytes,
                             int channels) {
  for (D3DFORMAT f : {fmt, D3DFMT_A8R8G8B8}) {
    IDirect3DTexture9* sys = nullptr;
    if (FAILED(dev->CreateTexture(w, h, 1, 0, f, D3DPOOL_SYSTEMMEM, &sys, nullptr))) continue;
    D3DLOCKED_RECT lr;
    if (FAILED(sys->LockRect(0, &lr, nullptr, 0))) {
      sys->Release();
      continue;
    }
    for (UINT y = 0; y < h; ++y) {
      const unsigned char* src = bytes + static_cast<size_t>(y) * w * channels;
      auto* dst = static_cast<unsigned char*>(lr.pBits) + static_cast<size_t>(y) * lr.Pitch;
      if (f == fmt) {
        // A8L8 is little-endian L, A: the R8G8 bytes as stored; L8 is one byte.
        std::memcpy(dst, src, static_cast<size_t>(w) * channels);
      } else {
        for (UINT x = 0; x < w; ++x) {
          const unsigned char a = src[x * channels], b = channels > 1 ? src[x * channels + 1] : a;
          dst[x * 4 + 0] = a;  // B
          dst[x * 4 + 1] = a;  // G
          dst[x * 4 + 2] = a;  // R
          dst[x * 4 + 3] = b;  // A
        }
      }
    }
    sys->UnlockRect(0);
    IDirect3DTexture9* tex = nullptr;
    HRESULT hr = dev->CreateTexture(w, h, 1, 0, f, D3DPOOL_DEFAULT, &tex, nullptr);
    if (SUCCEEDED(hr)) hr = dev->UpdateTexture(sys, tex);
    sys->Release();
    if (SUCCEEDED(hr)) return tex;
    SafeRelease(tex);
  }
  return nullptr;
}

bool EnsureSmaa(IDirect3DDevice9* dev, const D3DSURFACE_DESC& rt) {
  static const DWORD* const kVs[3] = {reinterpret_cast<const DWORD*>(kSmaaEdgeVS),
                                      reinterpret_cast<const DWORD*>(kSmaaBlendVS),
                                      reinterpret_cast<const DWORD*>(kSmaaNeighborVS)};
  static const DWORD* const kPs[3] = {reinterpret_cast<const DWORD*>(kSmaaEdgePS),
                                      reinterpret_cast<const DWORD*>(kSmaaBlendPS),
                                      reinterpret_cast<const DWORD*>(kSmaaNeighborPS)};
  for (int i = 0; i < 3; ++i) {
    if (!g_smaa_vs[i] && FAILED(dev->CreateVertexShader(kVs[i], &g_smaa_vs[i]))) return false;
    if (!g_smaa_ps[i] && FAILED(dev->CreatePixelShader(kPs[i], &g_smaa_ps[i]))) return false;
  }
  if (!g_area) g_area = CreateLut(dev, AREATEX_WIDTH, AREATEX_HEIGHT, D3DFMT_A8L8, areaTexBytes, 2);
  if (!g_search) g_search = CreateLut(dev, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, D3DFMT_L8, searchTexBytes, 1);
  if (!g_area || !g_search) {
    LOG("post_aa: cannot create the SMAA lookup textures");
    return false;
  }
  if (!g_edges || !g_blend || g_smaa_w != rt.Width || g_smaa_h != rt.Height) {
    SafeRelease(g_edges);
    SafeRelease(g_blend);
    if (FAILED(dev->CreateTexture(rt.Width, rt.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                  &g_edges, nullptr)) ||
        FAILED(dev->CreateTexture(rt.Width, rt.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                  &g_blend, nullptr))) {
      LOG("post_aa: cannot create the SMAA targets (%ux%u)", rt.Width, rt.Height);
      SafeRelease(g_edges);
      SafeRelease(g_blend);
      return false;
    }
    g_smaa_w = rt.Width;
    g_smaa_h = rt.Height;
    LOG("post_aa: SMAA 1x on %ux%u, frame format %d", rt.Width, rt.Height, static_cast<int>(rt.Format));
  }
  return true;
}

bool IsFloatFormat(D3DFORMAT f) {
  return f == D3DFMT_A16B16G16R16F || f == D3DFMT_A32B32G32R32F || f == D3DFMT_G16R16F || f == D3DFMT_R16F;
}

void Sampler(IDirect3DDevice9* dev, DWORD stage, D3DTEXTUREFILTERTYPE filter) {
  dev->SetSamplerState(stage, D3DSAMP_MINFILTER, filter);
  dev->SetSamplerState(stage, D3DSAMP_MAGFILTER, filter);
  dev->SetSamplerState(stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  dev->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
  dev->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
  dev->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, FALSE);
  dev->SetSamplerState(stage, D3DSAMP_MAXMIPLEVEL, 0);
}

// Full-screen pass state shared by FXAA and SMAA. The caller captured g_state.
void SetPassState(IDirect3DDevice9* dev, const D3DSURFACE_DESC& desc) {
  const D3DVIEWPORT9 vp = {0, 0, desc.Width, desc.Height, 0.f, 1.f};
  dev->SetViewport(&vp);
  dev->SetRenderState(D3DRS_ZENABLE, FALSE);
  dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
  dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
  dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
  dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
  dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
  dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
  dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
  dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
  dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
  dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
  dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
  dev->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
  dev->SetVertexDeclaration(g_decl);
  const float w = static_cast<float>(desc.Width), h = static_cast<float>(desc.Height);
  const float vs_c0[4] = {-1.f / w, 1.f / h, 0.f, 0.f};
  dev->SetVertexShaderConstantF(0, vs_c0, 1);
}

void DrawQuad(IDirect3DDevice9* dev) {
  struct V {
    float x, y, z, w, u, v;
  };
  const V quad[4] = {{-1, 1, 0, 1, 0, 0}, {1, 1, 0, 1, 1, 0}, {-1, -1, 0, 1, 0, 1}, {1, -1, 0, 1, 1, 1}};
  dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(V));
}

void RunFxaa(IDirect3DDevice9* dev, const D3DSURFACE_DESC& desc) {
  g_state->Capture();
  SetPassState(dev, desc);
  dev->SetTexture(0, g_copy);
  Sampler(dev, 0, D3DTEXF_LINEAR);
  dev->SetVertexShader(g_vs);
  dev->SetPixelShader(g_ps);
  const float w = static_cast<float>(desc.Width), h = static_cast<float>(desc.Height);
  const float ps_c[8] = {1.f / w, 1.f / h, 0.f, 0.75f,  // not linear (HDR pictures are gamma-encoded too), subpixel amount
                         0.125f, 0.0312f, 0.f, 0.f};                                         // thresholds
  dev->SetPixelShaderConstantF(0, ps_c, 2);
  DrawQuad(dev);
  g_state->Apply();
}

// SMAA 1x into `rt`. g_copy already holds the frame. False if setup failed.
bool RunSmaa(IDirect3DDevice9* dev, IDirect3DSurface9* rt, const D3DSURFACE_DESC& desc) {
  if (!EnsureSmaa(dev, desc)) return false;
  IDirect3DSurface9* edges = nullptr;
  IDirect3DSurface9* blend = nullptr;
  g_edges->GetSurfaceLevel(0, &edges);
  g_blend->GetSurfaceLevel(0, &blend);
  if (!edges || !blend) {
    SafeRelease(edges);
    SafeRelease(blend);
    return false;
  }
  // Render targets and depth are not part of a state block: saved by hand.
  IDirect3DSurface9* depth = nullptr;
  if (FAILED(dev->GetDepthStencilSurface(&depth))) depth = nullptr;

  g_state->Capture();
  SetPassState(dev, desc);
  dev->SetDepthStencilSurface(nullptr);
  const float w = static_cast<float>(desc.Width), h = static_cast<float>(desc.Height);
  const float metrics[4] = {1.f / w, 1.f / h, w, h};
  const float luma_mode[4] = {IsFloatFormat(desc.Format) ? 1.f : 0.f, 0.f, 0.f, 0.f};
  dev->SetVertexShaderConstantF(4, metrics, 1);
  dev->SetPixelShaderConstantF(4, metrics, 1);
  dev->SetPixelShaderConstantF(5, luma_mode, 1);
  for (DWORD s = 0; s < 5; ++s) Sampler(dev, s, s == 3 ? D3DTEXF_POINT : D3DTEXF_LINEAR);
  const D3DVIEWPORT9 vp = {0, 0, desc.Width, desc.Height, 0.f, 1.f};

  // 1. Edges.
  dev->SetRenderTarget(0, edges);
  dev->SetViewport(&vp);  // SetRenderTarget resets it
  dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
  dev->SetTexture(0, g_copy);
  dev->SetVertexShader(g_smaa_vs[0]);
  dev->SetPixelShader(g_smaa_ps[0]);
  DrawQuad(dev);

  // 2. Blending weights.
  dev->SetRenderTarget(0, blend);
  dev->SetViewport(&vp);  // SetRenderTarget resets it
  dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
  dev->SetTexture(0, nullptr);
  dev->SetTexture(1, g_edges);
  dev->SetTexture(2, g_area);
  dev->SetTexture(3, g_search);
  dev->SetVertexShader(g_smaa_vs[1]);
  dev->SetPixelShader(g_smaa_ps[1]);
  DrawQuad(dev);

  // 3. Neighbourhood blending into the frame.
  dev->SetRenderTarget(0, rt);
  dev->SetViewport(&vp);  // SetRenderTarget resets it
  dev->SetTexture(1, nullptr);
  dev->SetTexture(2, nullptr);
  dev->SetTexture(3, nullptr);
  dev->SetTexture(0, g_copy);
  dev->SetTexture(4, g_blend);
  dev->SetVertexShader(g_smaa_vs[2]);
  dev->SetPixelShader(g_smaa_ps[2]);
  DrawQuad(dev);
  dev->SetTexture(4, nullptr);

  dev->SetDepthStencilSurface(depth);
  g_state->Apply();  // viewport, textures, samplers, shaders, render states
  SafeRelease(depth);
  edges->Release();
  blend->Release();
  return true;
}

void Smooth(IDirect3DDevice9* dev, IDirect3DSurface9* rt) {
  D3DSURFACE_DESC desc;
  if (FAILED(rt->GetDesc(&desc))) return;
  // Only when the whole back buffer is being drawn to.
  IDirect3DSurface9* back = nullptr;
  if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return;
  const bool screen = back == rt;
  back->Release();
  if (!screen) {
    static bool logged = false;
    if (!logged) LOG("post_aa: the picture is in a %ux%u target, not the back buffer: skipped", desc.Width, desc.Height);
    logged = true;
    return;
  }
  if (!EnsureResources(dev, desc)) {
    g_failed = true;
    LOG("post_aa: disabled (setup failed)");
    return;
  }
  IDirect3DSurface9* copy = nullptr;
  if (FAILED(g_copy->GetSurfaceLevel(0, &copy))) return;
  const HRESULT hr = dev->StretchRect(rt, nullptr, copy, nullptr, D3DTEXF_NONE);
  copy->Release();
  if (FAILED(hr)) return;
  if (g_mode.Int() == 2 && !g_smaa_failed) {
    if (RunSmaa(dev, rt, desc)) return;
    g_smaa_failed = true;
    LOG("post_aa: SMAA setup failed, using FXAA");
  }
  RunFxaa(dev, desc);
}

void(__cdecl* Finished_o)(uint8_t*);
void __cdecl Hook_Finished(uint8_t* renderer) {
  Finished_o(renderer);
  auto* dev = *reinterpret_cast<IDirect3DDevice9**>(renderer + 0xE8);
  if (dev && dev == device::Get()) Apply(dev);
}

void OnBeforeReset(IDirect3DDevice9*, D3DPRESENT_PARAMETERS&) { ReleaseResources(); }

// When it is first switched on, at the start or from the menu.
void Arm(const settings::Setting&) {
  static bool done = false;
  if (done || !g_mode.On()) return;
  done = true;
  engine::Hook(kFinished, reinterpret_cast<void*>(&Hook_Finished), reinterpret_cast<void**>(&Finished_o));
}

}  // namespace

void Apply(IDirect3DDevice9* dev) {
  if (!g_mode.On() || g_failed) return;
  IDirect3DSurface9* rt = nullptr;
  if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) return;
  const bool began = SUCCEEDED(dev->BeginScene());  // fails if the game's scene is still open
  Smooth(dev, rt);
  if (began) dev->EndScene();
  rt->Release();
}

void Install() {
  g_mode.changed = &Arm;
  settings::Register(g_mode);
  static const device::Client client{.name = "post_aa", .order = 50, .before_reset = &OnBeforeReset};
  device::Add(client);
  Arm(g_mode);
}

}  // namespace dw5::post_aa
