// The battle shadows: ksg2's light-space perspective shadow mapper, the same class as in
// Dynasty Warriors 6.
//
// Size: 0x409740 makes the map as large as the picture. The two loads of that size are pointed
// at numbers of our own. The map is made anew with every reset of the device.
// Stability: in every step the light's view is fitted anew to the camera, warped by perspective,
// so the texels crawl over the ground as the camera moves. The mapper has a second, even fit for
// the case that sun and camera line up; it is made to take that one always, and the result is
// rounded: the extents to steps that change rarely, the centre to whole texels.
#include "game/shadows.h"

#include <d3d9.h>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "core/settings.h"
#include "game/display.h"
#include "game/site.h"
#include "gfx/device.h"

namespace dw5::shadows {
namespace {

using settings::Page;
using settings::Type;

settings::Setting g_size{Page::kImage, "Shadows", "map_size", "Shadow map resolution",
                         "Size of the texture that the shadows of the battlefield are drawn into. A larger map gives finer, sharper "
                         "shadow edges and costs graphics card time and video memory (8192 about 0.5 GB). Game default is the size "
                         "of the picture. Needs shadows set to high in the game's own options. Applies at once.",
                         Type::kChoice, 0, 0, 3, 1, "Game default\0" "2048 x 2048\0" "4096 x 4096\0" "8192 x 8192\0"};
settings::Setting g_stable{Page::kImage, "Shadows", "stable", "Stable shadows (texel snapping)",
                           "Uses an even projection for the shadow map and moves it in whole texels, so that shadow edges no longer "
                           "crawl and shimmer while the camera moves. Shadows close to the camera become a little softer; a higher "
                           "shadow map resolution makes up for it. Applies at once.",
                           Type::kToggle, 0, 0, 1, 1};

const engine::Site kMake{0x409740, "55 56 8B F1 8B 06 33 ED 3B C5 0F 84 8E 01 00 00 53 8A 5C 24 10", "shadows: map"};
const engine::Site kMakeWidth{0x4097B3, "8B 2D 18 10 69 00", "shadows: map width"};
const engine::Site kMakeHeight{0x4097B9, "8B 1D 1C 10 69 00", "shadows: map height"};
const engine::Site kPrepare{0x60F180, "81 EC F8 04 00 00 55 8B E9 8B 45 14 8B 48 18 56 8B 71 50", "shadows: light view"};
const engine::Site kFinish{0x60F950, "81 EC 5C 01 00 00 53 8B D9 8A 83 50 02 00 00 84 C0 74 0D", "shadows: light fit"};
const engine::Site kGateLow{0x60F345, "D9 05 D4 5E 68 00 D8 5C 24 1C DF E0 F6 C4 01 74 29", "shadows: fit choice, low"};
const engine::Site kGateHigh{0x60F35A, "D8 1D 70 44 68 00 DF E0 F6 C4 01 74 18", "shadows: fit choice, high"};

// ---- size -----------------------------------------------------------------------------------

int g_width = 0, g_height = 0;  // read by the patched instructions
int g_limit = 0;

void OnCreated(IDirect3DDevice9* dev, const D3DPRESENT_PARAMETERS&) {
  D3DCAPS9 caps;
  if (SUCCEEDED(dev->GetDeviceCaps(&caps))) g_limit = static_cast<int>(std::min(caps.MaxTextureWidth, caps.MaxTextureHeight));
}

void(__fastcall* Make_o)(void*, void*, int);
void __fastcall Hook_Make(void* self, void* edx, int on) {
  int size = 1024 << g_size.Int();
  if (g_limit) size = std::min(size, g_limit);
  const bool ours = g_size.On() && !display::Resting();
  const int w = ours ? size : *reinterpret_cast<const int*>(0x691018), h = ours ? size : *reinterpret_cast<const int*>(0x69101C);
  if (w != g_width || h != g_height) LOG("shadows: map %dx%d", w, h);
  g_width = w;
  g_height = h;
  Make_o(self, edx, on);
}

void InstallSize() {
  if (!engine::Check({&kMake, &kMakeWidth, &kMakeHeight})) return;
  if (!engine::Hook(kMake, reinterpret_cast<void*>(&Hook_Make), reinterpret_cast<void**>(&Make_o))) return;
  const int *w = &g_width, *h = &g_height;
  engine::Patch(kMakeWidth, 2, &w, 4);
  engine::Patch(kMakeHeight, 2, &h, 4);
}

// ---- stability ------------------------------------------------------------------------------

constexpr float kStockLow = -0.0011920929f, kStockHigh = 0.0011920929f;
float g_low = kStockLow, g_high = kStockHigh;  // read by the patched instructions

template <typename T>
T& At(uint8_t* p, size_t offset) {
  return *reinterpret_cast<T*>(p + offset);
}

// 1 is the sun; the even fit does nothing for the other kinds.
int LightType(uint8_t* self) {
  uint8_t* scene = At<uint8_t*>(self, 0x14);
  uint8_t* light = scene ? At<uint8_t*>(scene, 0x18) : nullptr;
  return light ? At<int>(light, 0x58) : 0;
}

float Quantise(float h) { return std::exp2(std::ceil(std::log2(h * 1.02f) * 4) / 4); }

// Row vectors: clip[j] = p . (m[j], m[4+j], m[8+j]) + m[12+j].
bool Steady(float* m, const int size[2]) {
  static float extent[2] = {};
  if (std::fabs(m[3]) > 1e-6f || std::fabs(m[7]) > 1e-6f || std::fabs(m[11]) > 1e-6f || std::fabs(m[15] - 1) > 1e-4f)
    return false;  // perspective
  float axis[2][3], half[2], centre[2];
  for (int j = 0; j < 2; ++j) {
    const float x = m[j], y = m[4 + j], z = m[8 + j], length = std::sqrt(x * x + y * y + z * z);
    if (!(length > 1e-9f) || !std::isfinite(length) || !std::isfinite(m[12 + j])) return false;
    half[j] = 1 / length;
    axis[j][0] = x * half[j];
    axis[j][1] = y * half[j];
    axis[j][2] = z * half[j];
    centre[j] = -m[12 + j] * half[j];
  }
  for (int j = 0; j < 2; ++j) {
    float& e = extent[j];
    if (half[j] > e || half[j] < e * 0.6f) {  // grow at once, shrink late
      static int changes = 0;
      if (++changes <= 24) LOG("shadows: axis %d covers %.0f, was %.0f (fit %.0f)", j, Quantise(half[j]), e, half[j]);
      e = Quantise(half[j]);
    }
    const float texel = 2 * e / static_cast<float>(size[j]);
    const float snapped = std::floor(centre[j] / texel + 0.5f) * texel;
    for (int i = 0; i < 3; ++i) m[i * 4 + j] = axis[j][i] / e;
    m[12 + j] = -snapped / e;
  }
  return true;
}

int(__fastcall* Prepare_o)(uint8_t*);
int __fastcall Hook_Prepare(uint8_t* self) {
  const bool sun = g_stable.On() && LightType(self) == 1;
  static int logged = -1;
  if (logged != (sun ? 1 : 0)) {
    logged = sun ? 1 : 0;
    LOG("shadows: light type %d, %s", LightType(self), sun ? "stable fit" : "left to the game");
  }
  g_low = sun ? -2.0f : kStockLow;
  g_high = sun ? 2.0f : kStockHigh;
  const int result = Prepare_o(self);
  g_low = kStockLow;
  g_high = kStockHigh;
  return result;
}

int(__fastcall* Finish_o)(uint8_t*);
int __fastcall Hook_Finish(uint8_t* self) {
  const int result = Finish_o(self);
  uint8_t* target = At<uint8_t*>(self, 0x130);
  if (!g_stable.On() || !At<uint8_t>(self, 0x250) || !target || LightType(self) != 1) return result;
  const int size[2] = {At<int>(target, 0x14), At<int>(target, 0x18)};
  static bool logged = false;
  if (size[0] < 64 || size[1] < 64 || size[0] > 16384 || size[1] > 16384) {
    if (!logged) LOG("shadows: map size not readable (%d, %d), not rounded", size[0], size[1]);
    logged = true;
    return result;
  }
  float* m = &At<float>(self, 0xF0);
  if (!Steady(m, size)) {
    if (!logged) LOG("shadows: the light's view is not even, not rounded");
    logged = true;
    return result;
  }
  // The game has handed a copy to the receiving materials already.
  if (At<uint32_t>(self, 0x138)) {
    uint8_t* scene = At<uint8_t*>(self, 0x14);
    uint8_t* shared = scene ? At<uint8_t*>(scene, 0x1C) : nullptr;
    float* copy = shared ? At<float*>(shared, 0x1FC * 4) : nullptr;
    if (copy) std::memcpy(copy, m, 64);
  }
  return result;
}

void InstallStable() {
  if (!engine::Check({&kPrepare, &kFinish, &kGateLow, &kGateHigh})) return;
  if (!engine::Hook(kFinish, reinterpret_cast<void*>(&Hook_Finish), reinterpret_cast<void**>(&Finish_o)) ||
      !engine::Hook(kPrepare, reinterpret_cast<void*>(&Hook_Prepare), reinterpret_cast<void**>(&Prepare_o)))
    return;
  const float *low = &g_low, *high = &g_high;
  engine::Patch(kGateLow, 2, &low, 4);
  engine::Patch(kGateHigh, 2, &high, 4);
}

}  // namespace

void Install() {
  g_size.words = "default\0" "2048\0" "4096\0" "8192\0";
  g_size.changed = [](const settings::Setting&) { display::Reset(); };
  settings::Register(g_size);
  settings::Register(g_stable);
  static const device::Client client{.name = "shadows", .order = 1, .created = &OnCreated};
  device::Add(client);
  InstallSize();
  InstallStable();
}

}  // namespace dw5::shadows
