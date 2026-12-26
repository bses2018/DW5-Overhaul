// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
// Larger pictures in place of the game's own: files <CRC-32 of the first level>_<width>x<height>.dds, the ones Dynasty Warriors 5
// uses (its folder hd) and a few only Empires needs (hd_empires). Read and put into video memory by threads of our own.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <rex/ui/d3d12/d3d12_api.h>

namespace rex::graphics::dw5 {

struct HdPicture {
  enum class State { kAsked, kRead, kThere, kFailed };
  std::wstring path;
  bool half = false;
  std::atomic<State> state{State::kAsked};
  Microsoft::WRL::ComPtr<ID3D12Resource> resource, upload;  // upload: until it is copied
  std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> places;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  uint64_t size = 0;
  std::vector<void*> users;  // the textures that show it; only the thread that draws looks at this
};

class HdLibrary {
 public:
  explicit HdLibrary(ID3D12Device* device);
  ~HdLibrary();
  bool empty() const { return files_.empty(); }
  // The name of the picture that stands in for this one, 0: there is none. Data as the console has it.
  uint64_t Find(uint32_t width, uint32_t height, uint32_t block_bytes, uint32_t row_bytes, const uint8_t* data) const;
  std::shared_ptr<HdPicture> Ask(uint64_t name, bool half);
  std::vector<std::shared_ptr<HdPicture>> TakeRead(uint64_t bytes);  // what is ready to be copied, about so much of it
  uint64_t waiting_bytes() const { return waiting_bytes_; }

 private:
  void Index(const std::wstring& folder);
  void Work();
  bool Read(HdPicture& p);
  Microsoft::WRL::ComPtr<ID3D12Device> device_;
  std::unordered_map<uint64_t, std::wstring> files_;
  std::unordered_set<uint32_t> sizes_;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::vector<std::shared_ptr<HdPicture>> asked_, read_;
  std::atomic<uint64_t> waiting_bytes_{0};
  std::atomic<bool> any_read_{false};
  bool stop_ = false;
  std::vector<std::thread> threads_;
};

int HdWanted();  // 0 off, 1 all of it, 2 half the size

}  // namespace rex::graphics::dw5
