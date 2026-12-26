#include "gfx/atlas.h"

#include <windows.h>
#include <d3d9.h>

#include <cstring>

#include "core/log.h"

namespace dw5::atlas {
namespace {

// The renderer's texture record: the texture, then sampler settings as its own
// blank-texture function (0x6117D0) sets them for a one-level texture.
struct Record {
  IDirect3DTexture9* texture = nullptr;
  uint8_t sampler[4] = {0x11, 0xF1, 0x11, 0xF0};
  uint8_t rest[24] = {};
};
Record g_record[kPages + 2];
int g_width[kPages + 2], g_height[kPages + 2];  // real pixels

IDirect3DDevice9* Device() {
  auto* renderer = *reinterpret_cast<uint8_t**>(0x99CC60);
  return renderer ? *reinterpret_cast<IDirect3DDevice9**>(renderer + 0xE8) : nullptr;
}

// Texture table 0x6B0C58: add a record, returns its slot or -1. Priorities from
// 0x2E40 up are never thrown out; the game's own font uses 0x3400.
const auto AddTexture = reinterpret_cast<int(__fastcall*)(void* table, int, Record* record, int priority)>(0x417580);

}  // namespace

bool Create(int page, int log2w, int log2h, int scale, Ref* ref) {
  IDirect3DDevice9* dev = Device();
  if (!dev) return false;
  Record& r = g_record[page];
  const int w = scale << log2w, h = scale << log2h;
  HRESULT hr = dev->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &r.texture, nullptr);
  if (FAILED(hr)) {
    LOG("atlas: cannot create a %dx%d sheet (%#lx)", w, h, hr);
    return false;
  }
  D3DLOCKED_RECT lr;
  if (SUCCEEDED(r.texture->LockRect(0, &lr, nullptr, 0))) {
    for (int y = 0; y < h; ++y) std::memset(static_cast<uint8_t*>(lr.pBits) + y * lr.Pitch, 0, w * 4);
    r.texture->UnlockRect(0);
  }
  const int slot = AddTexture(reinterpret_cast<void*>(0x6B0C58), 0, &r, 0x3400);
  if (slot < 0) {
    LOG("atlas: the game's texture table is full");
    r.texture->Release();
    r.texture = nullptr;
    return false;
  }
  // As the movie player builds it: FFFE = "the only image"; the low bytes are log2 of the width and height.
  ref->lo = 0xFFFE0000u | static_cast<uint32_t>(slot);
  ref->hi = 0xFFFF0000u | static_cast<uint32_t>(log2h << 8 | log2w);
  g_width[page] = w;
  g_height[page] = h;
  LOG("atlas: sheet %d is texture slot %d", page, slot);
  return true;
}

void Write(int page, int x, int y, int w, int h, const uint32_t* argb) {
  Record& r = g_record[page];
  if (!r.texture || x < 0 || y < 0 || x + w > g_width[page] || y + h > g_height[page]) return;
  const RECT rc = {x, y, x + w, y + h};
  D3DLOCKED_RECT lr;
  const HRESULT hr = r.texture->LockRect(0, &lr, &rc, 0);
  if (FAILED(hr)) {
    LOG("atlas: cannot write to sheet %d (%#lx)", page, hr);
    return;
  }
  for (int i = 0; i < h; ++i) std::memcpy(static_cast<uint8_t*>(lr.pBits) + i * lr.Pitch, argb + i * w, w * 4);
  r.texture->UnlockRect(0);
}

}  // namespace dw5::atlas
