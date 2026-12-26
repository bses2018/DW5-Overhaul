// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#include "dw5_hd.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/d3d12/d3d12_util.h>

REXCVAR_DEFINE_INT32(dw5_hd, 1, "Dynasty Warriors 5", "Larger pictures of the HD pack: 0 off, 1 full size, 2 half size");
REXCVAR_DEFINE_STRING(dw5_hd_folder, "", "Dynasty Warriors 5", "Folder of Dynasty Warriors 5, with the HD pack in hd; empty: the game that started this one");

namespace rex::graphics::dw5 {
namespace {

// Pictures that are the same in both games, but not to the byte: name here, name there (Empires/tools/hd_same.py).
struct Same {
  uint64_t here, there;
};
constexpr Same kSame[] = {
#include "dw5_hd_same.inc"
};

constexpr uint64_t Name(uint32_t crc, uint32_t w, uint32_t h) { return static_cast<uint64_t>(crc) << 32 | w << 16 | h; }

// CRC-32 of the data with the two bytes of each pair changed over, eight bytes at a time.
const auto kCrc = [] {
  std::array<std::array<uint32_t, 256>, 8> t{};
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t c = i;
    for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    t[0][i] = c;
  }
  for (uint32_t i = 0; i < 256; ++i)
    for (int k = 1; k < 8; ++k) t[k][i] = t[k - 1][i] >> 8 ^ t[0][t[k - 1][i] & 255];
  return t;
}();
uint32_t Crc(uint32_t crc, const uint8_t* p, size_t n) {
  for (; n >= 8; n -= 8, p += 8) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    v = (v & 0x00FF00FF00FF00FFull) << 8 | (v >> 8 & 0x00FF00FF00FF00FFull);
    v ^= crc;
    crc = kCrc[7][v & 255] ^ kCrc[6][v >> 8 & 255] ^ kCrc[5][v >> 16 & 255] ^ kCrc[4][v >> 24 & 255] ^ kCrc[3][v >> 32 & 255] ^
          kCrc[2][v >> 40 & 255] ^ kCrc[1][v >> 48 & 255] ^ kCrc[0][v >> 56];
  }
  return crc;
}

std::wstring GameFolder() {
  if (const std::string set = REXCVAR_GET(dw5_hd_folder); !set.empty()) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, set.c_str(), -1, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, set.c_str(), -1, w.data(), static_cast<int>(w.size()));
    w.resize(w.size() - 1);
    return w;
  }
  const char* id = std::getenv("DW5_RETURN_TO");
  const HANDLE process = id ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, std::strtoul(id, nullptr, 10)) : nullptr;
  if (!process) return {};
  wchar_t path[1024];
  DWORD size = 1024;
  const bool ok = QueryFullProcessImageNameW(process, 0, path, &size);
  CloseHandle(process);
  const std::wstring there = ok ? path : L"";
  return there.substr(0, there.find_last_of(L'\\') == std::wstring::npos ? 0 : there.find_last_of(L'\\'));
}

}  // namespace

int HdWanted() { return std::clamp(REXCVAR_GET(dw5_hd), 0, 2); }

HdLibrary::HdLibrary(ID3D12Device* device) : device_(device) {
  const std::wstring game = GameFolder();
  if (game.empty()) return;
  Index(game + L"\\hd\\");
  Index(game + L"\\hd_empires\\");
  if (files_.empty()) return;
  size_t shared = 0;
  for (const Same& s : kSame) {
    const auto there = files_.find(s.there);
    if (there != files_.end() && files_.emplace(s.here, there->second).second) ++shared;
  }
  for (const auto& [name, path] : files_) sizes_.insert(static_cast<uint32_t>(name));
  REXLOG_INFO("dw5: hd: {} larger pictures, {} of them under another name", files_.size(), shared);
  for (int i = 0; i < 2; ++i) threads_.emplace_back(&HdLibrary::Work, this);
}

HdLibrary::~HdLibrary() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  wake_.notify_all();
  for (std::thread& t : threads_) t.join();
}

void HdLibrary::Index(const std::wstring& folder) {
  WIN32_FIND_DATAW f;
  const HANDLE h = FindFirstFileExW((folder + L"*.dds").c_str(), FindExInfoBasic, &f, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    unsigned crc, w, high;
    if (std::swscanf(f.cFileName, L"%8x_%ux%u.dds", &crc, &w, &high) == 3 && w && high && w <= 4096 && high <= 4096)
      files_[Name(crc, w, high)] = folder + f.cFileName;
  } while (FindNextFileW(h, &f));
  FindClose(h);
}

uint64_t HdLibrary::Find(uint32_t w, uint32_t h, uint32_t block_bytes, uint32_t row_bytes, const uint8_t* data) const {
  if (!sizes_.count(w << 16 | h)) return 0;
  const uint32_t used = (w + 3) / 4 * block_bytes, rows = (h + 3) / 4;
  uint32_t crc = ~0u;
  for (uint32_t y = 0; y < rows; ++y) crc = Crc(crc, data + static_cast<size_t>(y) * row_bytes, used);
  const uint64_t name = Name(~crc, w, h);
  return files_.count(name) ? name : 0;
}

std::shared_ptr<HdPicture> HdLibrary::Ask(uint64_t name, bool half) {
  const auto file = files_.find(name);
  if (file == files_.end()) return nullptr;
  auto p = std::make_shared<HdPicture>();
  p->path = file->second;
  p->half = half;
  {
    std::lock_guard lock(mutex_);
    asked_.push_back(p);
  }
  wake_.notify_one();
  return p;
}

std::vector<std::shared_ptr<HdPicture>> HdLibrary::TakeRead(uint64_t bytes) {
  std::vector<std::shared_ptr<HdPicture>> out;
  if (!any_read_) return out;
  std::lock_guard lock(mutex_);
  uint64_t sum = 0;
  size_t n = 0;
  while (n < read_.size() && sum < bytes) sum += read_[n]->size, out.push_back(std::move(read_[n++]));
  read_.erase(read_.begin(), read_.begin() + static_cast<ptrdiff_t>(n));
  any_read_ = !read_.empty();
  waiting_bytes_ -= sum;
  wake_.notify_all();
  return out;
}

void HdLibrary::Work() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  std::unique_lock lock(mutex_);
  while (true) {
    wake_.wait(lock, [&] { return stop_ || (!asked_.empty() && waiting_bytes_ < (192ull << 20)); });
    if (stop_) return;
    const std::shared_ptr<HdPicture> p = std::move(asked_.back());  // the one that was drawn last
    asked_.pop_back();
    lock.unlock();
    const bool ok = Read(*p);
    if (!ok) REXLOG_WARN("dw5: hd: a picture cannot be used");
    lock.lock();
    p->state = ok ? HdPicture::State::kRead : HdPicture::State::kFailed;
    if (ok) waiting_bytes_ += p->size, read_.push_back(p), any_read_ = true;
  }
}

bool HdLibrary::Read(HdPicture& p) {
  const HANDLE f = CreateFileW(p.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  const auto close = std::unique_ptr<void, decltype(&CloseHandle)>(f, &CloseHandle);
  LARGE_INTEGER size;
  uint32_t head[32];
  DWORD got = 0;
  if (!GetFileSizeEx(f, &size) || !ReadFile(f, head, sizeof(head), &got, nullptr) || got != sizeof(head) || head[0] != 0x20534444) return false;
  const uint32_t block = head[21] == 0x31545844 ? 8 : head[21] == 0x35545844 ? 16 : 0;  // DXT1, DXT5
  uint32_t h = head[3], w = head[4], levels = std::clamp<uint32_t>(head[7], 1, 14);
  if (!block || !w || !h || w > 8192 || h > 8192 || w % 4 || h % 4) return false;
  const auto bytes_of = [&](uint32_t l) { return static_cast<uint64_t>((std::max(1u, w >> l) + 3) / 4) * ((std::max(1u, h >> l) + 3) / 4) * block; };
  uint64_t from = sizeof(head);
  if (p.half && levels > 1 && w / 2 % 4 == 0 && h / 2 % 4 == 0) from += bytes_of(0), w /= 2, h /= 2, --levels;
  uint32_t most = 1;
  while (std::max(w, h) >> most) ++most;
  levels = std::min(levels, most);
  uint64_t all = 0;
  for (uint32_t l = 0; l < levels; ++l) all += bytes_of(l);
  if (from + all > static_cast<uint64_t>(size.QuadPart)) return false;

  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  desc.Width = w, desc.Height = h, desc.DepthOrArraySize = 1, desc.MipLevels = static_cast<UINT16>(levels);
  desc.Format = p.format = block == 8 ? DXGI_FORMAT_BC1_UNORM : DXGI_FORMAT_BC3_UNORM;
  desc.SampleDesc.Count = 1;
  if (FAILED(device_->CreateCommittedResource(&ui::d3d12::util::kHeapPropertiesDefault, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                              nullptr, IID_PPV_ARGS(&p.resource)))) return false;
  p.places.resize(levels);
  UINT64 total = 0;
  device_->GetCopyableFootprints(&desc, 0, levels, 0, p.places.data(), nullptr, nullptr, &total);
  D3D12_RESOURCE_DESC buffer;
  ui::d3d12::util::FillBufferResourceDesc(buffer, total, D3D12_RESOURCE_FLAG_NONE);
  if (FAILED(device_->CreateCommittedResource(&ui::d3d12::util::kHeapPropertiesUpload, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ,
                                              nullptr, IID_PPV_ARGS(&p.upload)))) return false;
  std::vector<uint8_t> bytes(all);
  LARGE_INTEGER at;
  at.QuadPart = static_cast<LONGLONG>(from);
  if (!SetFilePointerEx(f, at, nullptr, FILE_BEGIN) || !::ReadFile(f, bytes.data(), static_cast<DWORD>(all), &got, nullptr) || got != all) return false;
  uint8_t* to = nullptr;
  const D3D12_RANGE none{0, 0};
  if (FAILED(p.upload->Map(0, &none, reinterpret_cast<void**>(&to)))) return false;
  const uint8_t* data = bytes.data();
  for (uint32_t l = 0; l < levels; ++l) {
    const uint32_t row = (std::max(1u, w >> l) + 3) / 4 * block, rows = (std::max(1u, h >> l) + 3) / 4;
    for (uint32_t y = 0; y < rows; ++y, data += row) std::memcpy(to + p.places[l].Offset + static_cast<size_t>(y) * p.places[l].Footprint.RowPitch, data, row);
  }
  p.upload->Unmap(0, nullptr);
  p.size = device_->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
  return true;
}

}  // namespace rex::graphics::dw5
