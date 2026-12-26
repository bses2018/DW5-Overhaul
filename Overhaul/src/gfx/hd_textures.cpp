// The game makes its textures in the managed pool and fills them by locking. When the first level is filled,
// its bytes are looked up by CRC-32 among the files hd\<crc>_<width>x<height>.dds. A texture that is found there
// keeps its size for the game, which works out all its positions from that; only what is bound for drawing is the
// larger picture. EnglishPatch\tools\hd_labels.py and hd_world.py make the files.
//
// A stage has hundreds of them. They are read by threads of our own from the moment the game has filled its texture,
// mostly while it still shows its loading screen, and handed to the graphics card a few milliseconds' worth a picture.
// What is drawn before that is loaded on the spot as long as there is time, and is the game's own picture until then.
// The large ones lie in video memory only: 1.6 GB of them take 12 MB of the 2 GB a 32-bit program has (measured).
#include "gfx/hd_textures.h"

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <deque>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <share.h>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "game/antialias.h"
#include "game/display.h"
#include "gfx/device.h"

namespace dw5::hd {
namespace {

using settings::Page;
using settings::Setting;
using settings::Type;

void Again(const Setting&);
Setting g_on{Page::kImage, "Textures", "hd_labels", "HD textures",
             "Shows the high-resolution pictures of the hd folder in place of the game's own: officers, soldiers, stages, effects, "
             "portraits and menus, as far as the installed HD pack has them. Applies at once.",
             Type::kToggle, 1, 0, 1, 1};
Setting g_half{Page::kImage, "Textures", "hd_size", "HD texture resolution",
               "Full uses the pictures as they are, up to four times the game's resolution each way: about 1 GB more video memory "
               "in a battle. Half leaves out their largest level and takes a quarter of that, for graphics cards with 4 GB or "
               "less. Applies at once.",
               Type::kChoice, 0, 0, 1, 1, "Full\0" "Half\0"};

struct Lock {
  const uint8_t* bits;
  int pitch;
  D3DSURFACE_DESC desc;
};

enum class State { kNone, kWaiting, kReading, kRead, kReady, kFailed };

// One large picture, whichever of the game's textures show it.
struct Picture {
  std::wstring path;
  State state = State::kNone;
  std::vector<uint8_t> bytes;            // the file, between reading and handing over
  IDirect3DTexture9* texture = nullptr;  // on the drawing thread only
  size_t size = 0;                       // of the texture
  bool world = false;                    // with all levels down to one texel
  int users = 0;                         // textures of the game
  uint32_t left = 0;                     // when the last of them went
};

constexpr size_t kReadAhead = 96u << 20;   // files in memory at most: address space is short
constexpr size_t kKept = 384u << 20;       // of video memory for pictures nobody uses now: films, a stage played again
constexpr double kOnTheSpot = 12, kHandOver = 3;  // milliseconds a picture

// The textures may be filled and released by the game's loading thread. No call into Direct3D is made under the
// lock that could come back to the hooks below. Never freed: the reading threads may outlast everything else.
std::mutex& g_mutex = *new std::mutex;
std::condition_variable& g_work = *new std::condition_variable;   // for the readers
std::condition_variable& g_read = *new std::condition_variable;   // for the drawing thread
std::unordered_map<uint64_t, Picture>& g_pictures = *new std::unordered_map<uint64_t, Picture>;  // crc << 32 | width << 16 | height
std::deque<uint64_t>& g_queue = *new std::deque<uint64_t>;
std::vector<uint64_t>& g_done = *new std::vector<uint64_t>;       // read, not handed over
size_t g_in_memory = 0;                         // bytes of files read
std::unordered_set<uint32_t> g_sizes;           // others are not looked at
std::unordered_map<void*, Lock> g_locks;
std::unordered_map<void*, uint64_t> g_large;    // by the game's texture
std::atomic<int> g_locked{0}, g_known{0};
size_t g_video = 0, g_most = 0;                 // bytes of large pictures now; most so far
uint32_t g_frame = 0, g_late = 0;               // pictures shown; drawn small because the large one was not there yet
double g_spent = 0;                             // on loading in this picture
thread_local bool t_own = false;                // our own calls pass through

double Now() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// While the process ends its other threads are gone, perhaps with the lock in their hands.
bool Ending() {
  using Fn = BOOLEAN(NTAPI*)();
  static const auto ending = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlDllShutdownInProgress"));
  return ending && ending();
}

ULONG(WINAPI* Release_o)(IDirect3DTexture9*);
HRESULT(WINAPI* LockRect_o)(IDirect3DTexture9*, UINT, D3DLOCKED_RECT*, const RECT*, DWORD);
HRESULT(WINAPI* UnlockRect_o)(IDirect3DTexture9*, UINT);
HRESULT(WINAPI* SetTexture_o)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);

uint32_t Crc(uint32_t crc, const uint8_t* p, size_t n) {
  static const auto table = [] {
    std::array<std::array<uint32_t, 256>, 8> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
      t[0][i] = c;
    }
    for (uint32_t i = 0; i < 256; ++i)
      for (int k = 1; k < 8; ++k) t[k][i] = t[k - 1][i] >> 8 ^ t[0][t[k - 1][i] & 0xFF];
    return t;
  }();
  for (; n >= 8; p += 8, n -= 8) {
    uint32_t a, b;
    std::memcpy(&a, p, 4);
    std::memcpy(&b, p + 4, 4);
    a ^= crc;
    crc = table[7][a & 0xFF] ^ table[6][a >> 8 & 0xFF] ^ table[5][a >> 16 & 0xFF] ^ table[4][a >> 24] ^
          table[3][b & 0xFF] ^ table[2][b >> 8 & 0xFF] ^ table[1][b >> 16 & 0xFF] ^ table[0][b >> 24];
  }
  for (; n; ++p, --n) crc = crc >> 8 ^ table[0][(crc ^ *p) & 0xFF];
  return crc;
}

// Bytes of a row of blocks (or pixels) and how many rows there are; 0: not a format we know.
uint32_t RowBytes(const D3DSURFACE_DESC& d, uint32_t* rows) {
  switch (d.Format) {
    case D3DFMT_DXT1: *rows = (d.Height + 3) / 4; return (d.Width + 3) / 4 * 8;
    case D3DFMT_DXT5: *rows = (d.Height + 3) / 4; return (d.Width + 3) / 4 * 16;
    default: return 0;
  }
}

void Forget(void* texture) {  // under the lock
  const auto it = g_large.find(texture);
  if (it == g_large.end()) return;
  Picture& p = g_pictures[it->second];
  if (!--p.users) p.left = g_frame;
  g_large.erase(it);
  --g_known;
}

void Queue(uint64_t key, Picture& p, bool first = false) {  // under the lock
  if (p.state != State::kNone) return;
  p.state = State::kWaiting;
  if (first) g_queue.push_front(key);
  else g_queue.push_back(key);
  g_work.notify_one();
}

// For making a pack: DW5_HD_LIST names a file that gets every picture the game fills, and whether there is a large one.
bool Listing() {
  static const bool on = GetEnvironmentVariableA("DW5_HD_LIST", nullptr, 0) != 0;
  return on;
}
void List(uint64_t key, const D3DSURFACE_DESC& d, bool large) {
  if (!Listing()) return;
  static std::unordered_set<uint64_t> seen;
  char path[MAX_PATH];
  if (!seen.insert(key).second || !GetEnvironmentVariableA("DW5_HD_LIST", path, MAX_PATH)) return;
  if (FILE* f = _fsopen(path, "a", _SH_DENYNO)) {
    std::fprintf(f, "%08x_%ux%u %s %.4s\n", static_cast<uint32_t>(key >> 32), d.Width, d.Height, large ? "large" : "-", reinterpret_cast<const char*>(&d.Format));
    std::fclose(f);
  }
}

HRESULT WINAPI Hook_LockRect(IDirect3DTexture9* t, UINT level, D3DLOCKED_RECT* r, const RECT* part, DWORD flags) {
  const HRESULT hr = LockRect_o(t, level, r, part, flags);
  if (t_own || level || FAILED(hr) || !r || (flags & D3DLOCK_READONLY)) return hr;
  D3DSURFACE_DESC d;
  if (FAILED(t->GetLevelDesc(0, &d)) || (!g_sizes.count(d.Width << 16 | d.Height) && !Listing())) return hr;
  uint32_t rows;
  if (!RowBytes(d, &rows)) return hr;
  if (part && (part->left || part->top || part->right != static_cast<LONG>(d.Width) || part->bottom != static_cast<LONG>(d.Height))) return hr;
  std::lock_guard lock(g_mutex);
  Forget(t);
  if (g_locks.insert_or_assign(t, Lock{static_cast<const uint8_t*>(r->pBits), r->Pitch, d}).second) ++g_locked;
  return hr;
}

HRESULT WINAPI Hook_UnlockRect(IDirect3DTexture9* t, UINT level) {
  if (!t_own && !level && g_locked) {
    std::lock_guard lock(g_mutex);
    if (const auto it = g_locks.find(t); it != g_locks.end()) {
      const Lock l = it->second;
      g_locks.erase(it);
      --g_locked;
      uint32_t rows = 0, crc = ~0u;
      const uint32_t bytes = RowBytes(l.desc, &rows);
      for (uint32_t y = 0; y < rows; ++y) crc = Crc(crc, l.bits + static_cast<ptrdiff_t>(l.pitch) * y, bytes);
      const uint32_t sum = ~crc;
      const uint64_t key = static_cast<uint64_t>(sum) << 32 | l.desc.Width << 16 | l.desc.Height;
      if (const auto found = g_pictures.find(key); found != g_pictures.end()) {
        g_large[t] = key;
        ++g_known;
        ++found->second.users;
        if (g_on.On() && !display::Resting()) Queue(key, found->second);
      }
      List(key, l.desc, g_pictures.count(key) != 0);
    }
  }
  return UnlockRect_o(t, level);
}

ULONG WINAPI Hook_Release(IDirect3DTexture9* t) {
  const ULONG left = Release_o(t);
  if (!left && !t_own && (g_known || g_locked) && !Ending()) {
    std::lock_guard lock(g_mutex);
    Forget(t);
    if (g_locks.erase(t)) --g_locked;
  }
  return left;
}

bool ReadFile(const std::wstring& path, std::vector<uint8_t>* bytes) {
  const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER size{};
  DWORD got = 0;
  bool ok = GetFileSizeEx(f, &size) && size.QuadPart > 128 && size.QuadPart < (100 << 20);
  if (ok) {
    try {
      bytes->resize(static_cast<size_t>(size.QuadPart));
    } catch (const std::bad_alloc&) {
      ok = false;
    }
  }
  ok = ok && ::ReadFile(f, bytes->data(), static_cast<DWORD>(bytes->size()), &got, nullptr) && got == bytes->size();
  CloseHandle(f);
  if (!ok) std::vector<uint8_t>().swap(*bytes);
  return ok;
}

void Reader() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  std::unique_lock lock(g_mutex);
  for (;;) {
    g_work.wait(lock, [] { return !g_queue.empty() && g_in_memory < kReadAhead; });
    const uint64_t key = g_queue.front();
    g_queue.pop_front();
    Picture& p = g_pictures[key];  // stays where it is: nothing is taken out of the table
    if (p.state != State::kWaiting) continue;
    if (!p.users) {
      p.state = State::kNone;
      continue;
    }
    p.state = State::kReading;
    lock.unlock();
    std::vector<uint8_t> bytes;
    const bool ok = ReadFile(p.path, &bytes);
    lock.lock();
    g_in_memory += bytes.size();
    p.bytes = std::move(bytes);
    p.state = ok ? State::kRead : State::kFailed;
    if (ok) g_done.push_back(key);
    else LOG("hd: cannot use %ls", p.path.c_str());
    g_read.notify_all();
  }
}

// A picture with its smaller levels, DXT5 or DXT1.
IDirect3DTexture9* Make(IDirect3DDevice9* dev, const std::vector<uint8_t>& file, size_t* size, bool* world) {
  uint32_t head[32];
  if (file.size() < sizeof(head)) return nullptr;
  std::memcpy(head, file.data(), sizeof(head));
  if (head[0] != 0x20534444 || (head[21] != D3DFMT_DXT5 && head[21] != D3DFMT_DXT1)) return nullptr;
  const auto format = static_cast<D3DFORMAT>(head[21]);
  const UINT block = format == D3DFMT_DXT5 ? 16 : 8;
  UINT h = head[3], w = head[4], levels = std::clamp<UINT>(head[7], 1, 14);
  if (!w || !h || w > 8192 || h > 8192) return nullptr;
  *world = std::max(w, h) >> (levels - 1) == 1;
  const auto bytes_of = [&](UINT level) {
    return static_cast<size_t>((std::max(1u, w >> level) + 3) / 4) * ((std::max(1u, h >> level) + 3) / 4) * block;
  };
  const uint8_t* from_file = file.data() + sizeof(head);
  if (g_half.Int() && levels > 1) {  // without the largest
    from_file += bytes_of(0);
    w = std::max(1u, w / 2), h = std::max(1u, h / 2), --levels;
  }
  size_t all = 0;
  for (UINT level = 0; level < levels; ++level) all += bytes_of(level);
  if (from_file + all > file.data() + file.size()) return nullptr;
  IDirect3DTexture9 *from = nullptr, *to = nullptr;
  if (FAILED(dev->CreateTexture(w, h, levels, 0, format, D3DPOOL_SYSTEMMEM, &from, nullptr))) return nullptr;
  bool ok = true;
  for (UINT level = 0; level < levels && ok; ++level) {
    const UINT rows = (std::max(1u, h >> level) + 3) / 4, row = (std::max(1u, w >> level) + 3) / 4 * block;
    D3DLOCKED_RECT r;
    ok = SUCCEEDED(from->LockRect(level, &r, nullptr, 0));
    if (!ok) break;
    for (UINT y = 0; y < rows; ++y, from_file += row) std::memcpy(static_cast<char*>(r.pBits) + static_cast<ptrdiff_t>(r.Pitch) * y, from_file, row);
    from->UnlockRect(level);
  }
  ok = ok && SUCCEEDED(dev->CreateTexture(w, h, levels, 0, format, D3DPOOL_DEFAULT, &to, nullptr));
  if (ok && FAILED(dev->UpdateTexture(from, to))) {
    to->Release();
    to = nullptr;
  }
  from->Release();
  *size = all;
  return to;
}

// On the drawing thread, the picture is read: into video memory.
void HandOver(IDirect3DDevice9* dev, uint64_t key, std::unique_lock<std::mutex>& lock) {
  Picture& p = g_pictures[key];
  std::vector<uint8_t> bytes = std::move(p.bytes);
  p.bytes = {};
  p.state = State::kReading;  // nobody else touches it
  g_in_memory -= bytes.size();
  g_work.notify_all();
  lock.unlock();
  size_t size = 0;
  bool world = false;
  t_own = true;
  IDirect3DTexture9* made = Make(dev, bytes, &size, &world);
  t_own = false;
  lock.lock();
  p.texture = made;
  p.size = made ? size : 0;
  p.world = world;
  p.state = made ? State::kReady : State::kFailed;
  g_video += p.size;
  static int count = 0;
  static const bool all = GetEnvironmentVariableW(L"DW5_HD_LOG", nullptr, 0) != 0;  // tests: name every one
  if (!made || ++count <= 3 || all) LOG("hd: %s %ls", made ? "uses" : "cannot use", p.path.c_str());
  if (g_video > g_most + (128u << 20)) {
    g_most = g_video;
    LOG("hd: %zu MB of large pictures in video memory", g_video >> 20);
  }
}

IDirect3DTexture9* LargeOf(IDirect3DDevice9* dev, void* texture, bool* world) {
  std::unique_lock lock(g_mutex);
  const auto it = g_large.find(texture);
  if (it == g_large.end()) return nullptr;
  const uint64_t key = it->second;
  Picture& p = g_pictures[key];
  if (p.state != State::kReady && p.state != State::kFailed) {
    if (g_spent >= kOnTheSpot) {
      Queue(key, p, true);
      ++g_late;
      return nullptr;
    }
    const double from = Now();
    if (p.state == State::kReading) {
      g_read.wait_for(lock, std::chrono::duration<double, std::milli>(kOnTheSpot - g_spent), [&] { return p.state != State::kReading; });
    } else if (p.state != State::kRead) {  // the readers have not come to it: here and now
      p.state = State::kReading;
      lock.unlock();
      std::vector<uint8_t> bytes;
      const bool ok = ReadFile(p.path, &bytes);
      lock.lock();
      g_in_memory += bytes.size();
      p.bytes = std::move(bytes);
      p.state = ok ? State::kRead : State::kFailed;
      if (!ok) LOG("hd: cannot use %ls", p.path.c_str());
    }
    if (p.state == State::kRead) HandOver(dev, key, lock);
    g_spent += Now() - from;
  }
  *world = p.world;
  return p.texture;
}

HRESULT WINAPI Hook_SetTexture(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* t) {
  if (dev != device::Get() || device::Drawing()) return SetTexture_o(dev, stage, t);
  bool world = false;
  IDirect3DTexture9* large = t && g_known && g_on.On() ? LargeOf(dev, t, &world) : nullptr;
  antialias::Levels(dev, stage, large && large->GetLevelCount() > 1, world);
  return SetTexture_o(dev, stage, large ? large : t);
}

// All of them out of video memory; they are read again when they are drawn.
void DropAll() {
  std::vector<IDirect3DTexture9*> drop;
  {
    std::lock_guard lock(g_mutex);
    for (auto& [key, p] : g_pictures) {
      if (p.texture) drop.push_back(p.texture);
      if (p.state == State::kReady || p.state == State::kFailed) p.state = State::kNone;
      p.texture = nullptr;
      p.size = 0;
    }
    g_video = 0;
  }
  t_own = true;
  for (IDirect3DTexture9* t : drop) t->Release();
  t_own = false;
}

bool g_again = false;
void Again(const Setting&) { g_again = true; }

// What nobody has used for longest goes first, when there is too much of it.
void DropUnused() {
  std::vector<IDirect3DTexture9*> drop;
  {
    std::lock_guard lock(g_mutex);
    std::vector<Picture*> unused;
    size_t bytes = 0;
    for (auto& [key, p] : g_pictures)
      if (!p.users && p.texture) unused.push_back(&p), bytes += p.size;
    if (bytes <= kKept) return;
    std::sort(unused.begin(), unused.end(), [](const Picture* a, const Picture* b) { return a->left < b->left; });
    for (Picture* p : unused) {
      if (bytes <= kKept * 3 / 4) break;
      bytes -= p->size;
      g_video -= p->size;
      drop.push_back(p->texture);
      p->texture = nullptr;
      p->size = 0;
      p->state = State::kNone;
    }
  }
  t_own = true;
  for (IDirect3DTexture9* t : drop) t->Release();
  t_own = false;
}

void Present(IDirect3DDevice9* dev) {
  ++g_frame;
  g_spent = 0;
  if (g_again || !g_on.On()) {
    if (g_video) {
      for (DWORD i = 0; i < 16; ++i) SetTexture_o(dev, i, nullptr);
      DropAll();
    }
    g_again = false;
  }
  if (g_frame % 30 == 0) DropUnused();
  if (g_frame % 600 == 0 && g_late) LOG("hd: %u drawings with the game's own picture, the large one was still on its way", g_late), g_late = 0;
  if (display::Resting() || !g_on.On()) return;
  const double from = Now();
  std::unique_lock lock(g_mutex);
  while (!g_done.empty() && Now() - from < kHandOver) {
    const uint64_t key = g_done.back();
    g_done.pop_back();
    if (g_pictures[key].state == State::kRead) HandOver(dev, key, lock);  // otherwise it was drawn meanwhile
  }
}

void Created(IDirect3DDevice9* dev, const D3DPRESENT_PARAMETERS&) {
  static bool done = false;
  if (done) return;
  done = true;
  IDirect3DTexture9* t = nullptr;  // all managed textures share one table of functions
  if (FAILED(dev->CreateTexture(16, 16, 1, 0, D3DFMT_DXT5, D3DPOOL_MANAGED, &t, nullptr))) return;
  void** table = *reinterpret_cast<void***>(t);
  void** device_table = *reinterpret_cast<void***>(dev);
  hooks::Batch together;
  const bool ok = hooks::Detour(table[2], reinterpret_cast<void*>(&Hook_Release), reinterpret_cast<void**>(&Release_o), "texture release") &&
                  hooks::Detour(device_table[65], reinterpret_cast<void*>(&Hook_SetTexture), reinterpret_cast<void**>(&SetTexture_o), "texture use") &&
                  hooks::Detour(table[20], reinterpret_cast<void*>(&Hook_UnlockRect), reinterpret_cast<void**>(&UnlockRect_o), "texture unlock") &&
                  hooks::Detour(table[19], reinterpret_cast<void*>(&Hook_LockRect), reinterpret_cast<void**>(&LockRect_o), "texture lock");
  if (!ok) LOG("hd: the larger pictures cannot be used");
  else
    for (int i = 0; i < 2; ++i) std::thread(&Reader).detach();
  t->Release();
}

void BeforeReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS&) {
  for (DWORD i = 0; i < 16 && SetTexture_o; ++i) SetTexture_o(dev, i, nullptr);
  DropAll();
}

void Index() {
  const std::wstring folder = config::DataDir() + L"hd\\";
  WIN32_FIND_DATAW f;
  const HANDLE h = FindFirstFileW((folder + L"*.dds").c_str(), &f);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    unsigned crc, w, high;
    if (swscanf_s(f.cFileName, L"%8x_%ux%u.dds", &crc, &w, &high) != 3 || w > 4096 || high > 4096) continue;
    g_pictures[static_cast<uint64_t>(crc) << 32 | w << 16 | high].path = folder + f.cFileName;
    g_sizes.insert(w << 16 | high);
  } while (FindNextFileW(h, &f));
  FindClose(h);
}

}  // namespace

void Install() {
  Index();
  if (g_pictures.empty()) return;  // nothing in the menu either
  LOG("hd: %zu larger pictures", g_pictures.size());
  g_half.changed = &Again;
  settings::Register(g_on);
  settings::Register(g_half);
  static const device::Client client{.name = "hd", .order = 20, .created = &Created, .before_reset = &BeforeReset, .present = &Present};
  device::Add(client);
}

}  // namespace dw5::hd
