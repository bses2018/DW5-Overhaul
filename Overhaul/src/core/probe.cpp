#include "core/probe.h"

#include <algorithm>
#include <d3d9.h>
#include <windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <sstream>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "gfx/device.h"

namespace dw5::probe {

bool g_dumping = false;
bool g_output_wanted = false;

namespace {

std::mutex g_mutex;
std::vector<std::string> g_waiting;
std::string g_next_dump;
FILE* g_file = nullptr;

std::wstring Path(const std::string& name, const wchar_t* ending) {
  const std::wstring dir = config::GameDir() + L"shots";
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir + L"\\" + std::wstring(name.begin(), name.end()) + ending;
}

void Shot(IDirect3DDevice9* dev, const std::string& name) {
  IDirect3DSurface9 *back = nullptr, *flat = nullptr, *copy = nullptr;
  D3DSURFACE_DESC d{};
  if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&d)) &&
      (d.Format = d.Format == D3DFMT_A16B16G16R16F ? D3DFMT_A8R8G8B8 : d.Format, true) &&
      SUCCEEDED(dev->CreateRenderTarget(d.Width, d.Height, d.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &flat, nullptr)) &&
      SUCCEEDED(dev->StretchRect(back, nullptr, flat, nullptr, D3DTEXF_NONE)) &&
      SUCCEEDED(dev->CreateOffscreenPlainSurface(d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
      SUCCEEDED(dev->GetRenderTargetData(flat, copy))) {
    D3DLOCKED_RECT r;
    if (SUCCEEDED(copy->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
      const DWORD size = d.Width * d.Height * 4;
      BITMAPFILEHEADER f{0x4D42, static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + size), 0, 0,
                         sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
      BITMAPINFOHEADER i{sizeof(i), static_cast<LONG>(d.Width), -static_cast<LONG>(d.Height), 1, 32, BI_RGB};
      const std::wstring to = Path(name, L".bmp"), part = to + L".part";
      if (FILE* out = _wfopen(part.c_str(), L"wb")) {
        fwrite(&f, sizeof(f), 1, out);
        fwrite(&i, sizeof(i), 1, out);
        for (UINT y = 0; y < d.Height; ++y) fwrite(static_cast<const uint8_t*>(r.pBits) + y * r.Pitch, 4, d.Width, out);
        fclose(out);
        MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
      }
      copy->UnlockRect();
    }
  }
  for (IDirect3DSurface9* s : {back, flat, copy})
    if (s) s->Release();
}

// How much of an HDR picture lies outside 0 to 1, and the whole of it in half floats for work\hdr.
void Levels(IDirect3DDevice9* dev, const std::string& name) {
  IDirect3DSurface9 *back = nullptr, *flat = nullptr, *copy = nullptr;
  D3DSURFACE_DESC d{};
  D3DLOCKED_RECT r;
  if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&d)) && d.Format == D3DFMT_A16B16G16R16F &&
      SUCCEEDED(dev->CreateRenderTarget(d.Width, d.Height, d.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &flat, nullptr)) &&
      SUCCEEDED(dev->StretchRect(back, nullptr, flat, nullptr, D3DTEXF_NONE)) &&
      SUCCEEDED(dev->CreateOffscreenPlainSurface(d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
      SUCCEEDED(dev->GetRenderTargetData(flat, copy)) && SUCCEEDED(copy->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
    size_t above = 0, far_above = 0, below = 0;
    uint16_t most = 0;
    for (UINT y = 0; y < d.Height; ++y) {
      const auto* p = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(r.pBits) + y * r.Pitch);
      for (UINT x = 0; x < d.Width; ++x, p += 4) {
        uint16_t top = 0;  // positive halves are in order as whole numbers
        bool negative = false;
        for (int c = 0; c < 3; ++c) p[c] & 0x8000 ? negative |= p[c] > 0x8000 : top = p[c] > top ? p[c] : top;
        above += top > 0x3C08, far_above += top > 0x3E00, below += negative;
        most = top > most ? top : most;
      }
    }
    const double all = d.Width * static_cast<double>(d.Height) / 100;
    LOG("probe: levels %s: above 1 %.3f %%, above 1.5 %.3f %%, below 0 %.3f %%, most %.2f", name.c_str(), above / all, far_above / all,
        below / all, most >= 0x7C00 ? 99999.0 : (1 + (most & 0x3FF) / 1024.0) * std::pow(2.0, (most >> 10) - 15));
    if (FILE* out = _wfopen(Path(name, L".half").c_str(), L"wb")) {
      const uint32_t size[2] = {d.Width, d.Height};
      fwrite(size, sizeof(size), 1, out);
      for (UINT y = 0; y < d.Height; ++y) fwrite(static_cast<const uint8_t*>(r.pBits) + y * r.Pitch, 8, d.Width, out);
      fclose(out);
    }
    copy->UnlockRect();
  } else {
    LOG("probe: levels %s: not an HDR picture", name.c_str());
  }
  for (IDirect3DSurface9* s : {back, flat, copy})
    if (s) s->Release();
}

void Apply(IDirect3DDevice9* dev, const std::string& line) {
  std::istringstream in(line);
  std::string word, name;
  in >> word >> name;
  if (word == "SHOT") {
    Shot(dev, name);
  } else if (word == "LEVELS") {
    Levels(dev, name);
  } else if (word == "OUTPUT") {
    g_output_wanted = true;
  } else if (word == "DUMP") {
    g_next_dump = name;
  } else if (word == "SET") {
    std::string key;
    float value = 0;
    in >> key >> value;
    const auto section = [](std::string text) {  // "Draw distance" is written Draw_distance here
      std::replace(text.begin(), text.end(), ' ', '_');
      return text;
    };
    for (settings::Setting* s : settings::All())
      if (section(name) == section(s->section) && key == s->key) {
        settings::Set(*s, value);
        LOG("probe: [%s] %s = %g", s->section, s->key, s->Float());
        return;
      }
    LOG("probe: no setting '%s'", line.c_str());
  } else if (word == "POKE") {
    const uintptr_t at = strtoul(name.c_str(), nullptr, 16);
    std::vector<uint8_t> bytes;
    for (std::string b; in >> b;) bytes.push_back(static_cast<uint8_t>(strtoul(b.c_str(), nullptr, 16)));
    if (at && !bytes.empty()) hooks::Write(at, bytes.data(), bytes.size());
  }
}

// Between two frames: a dump holds the pieces of exactly one.
void OnPresent(IDirect3DDevice9* dev) {
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
    g_dumping = false;
  }
  std::vector<std::string> now;
  {
    std::lock_guard lock(g_mutex);
    now.swap(g_waiting);
  }
  for (const std::string& line : now) Apply(dev, line);
  if (!g_next_dump.empty()) {
    g_file = _wfopen(Path(g_next_dump, L".txt").c_str(), L"w");
    g_dumping = g_file != nullptr;
    g_next_dump.clear();
  }
}

}  // namespace

void Line(const char* format, ...) {
  if (!g_file) return;
  va_list a;
  va_start(a, format);
  vfprintf(g_file, format, a);
  va_end(a);
  fputc('\n', g_file);
}

bool Command(const std::string& line) {
  const std::string word = line.substr(0, line.find(' '));
  if (word != "SHOT" && word != "LEVELS" && word != "OUTPUT" && word != "DUMP" && word != "SET" && word != "POKE") return false;
  std::lock_guard lock(g_mutex);
  g_waiting.push_back(line);
  return true;
}

void Install() {
  static const device::Client client{.name = "probe", .order = 101, .present = &OnPresent};
  device::Add(client);
}

}  // namespace dw5::probe
