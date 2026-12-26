#include "input/input_filter.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cstring>

namespace dw5::input {
namespace {

std::atomic<bool> g_blocked{false};
std::atomic<uint32_t> g_epoch{0};

constexpr DWORD kKeys = 256;
constexpr DWORD kPadPov = DIJOFS_POV(0), kPadButtons = DIJOFS_BUTTON0;

// The game keeps its own table of held keys, built from the up and down events alone
// (0x41F390). Events can therefore not just be dropped: a key held when the menu opens would
// stay down for ever. It gets an "up" instead, and later ups of keys it never saw go down
// are left out.
class FilteredDevice final : public IDirectInputDevice8A {
 public:
  FilteredDevice(IDirectInputDevice8A* real, DeviceKind kind) : r_(real), kind_(kind), events_(BlockEpoch()), state_(events_) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
    if (riid == IID_IUnknown || riid == IID_IDirectInputDevice8A) {
      *out = this;
      AddRef();
      return S_OK;
    }
    return r_->QueryInterface(riid, out);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG n = --refs_;
    if (!n) {
      r_->Release();
      delete this;
    }
    return n;
  }

  HRESULT STDMETHODCALLTYPE GetDeviceState(DWORD size, LPVOID data) override {
    const HRESULT hr = r_->GetDeviceState(size, data);
    if (FAILED(hr) || !data) return hr;
    auto* b = static_cast<BYTE*>(data);
    if (Blocked()) {
      Neutral(b, size);
      return hr;
    }
    DWORD first = 0, last = 0;
    ButtonBytes(size, &first, &last);
    const bool closed = state_ != BlockEpoch();
    if (closed) {
      state_ = BlockEpoch();
      if (kind_ == DeviceKind::kMouse) std::memset(b, 0, std::min<DWORD>(size, 12));  // movement made over the menu
    }
    for (DWORD i = first; i < last; ++i) {
      if (closed) hidden_state_[i] = (b[i] & 0x80) != 0;
      if (!(b[i] & 0x80)) hidden_state_[i] = false;
      if (hidden_state_[i]) b[i] = 0;
    }
    if (kind_ == DeviceKind::kKeyboard && size > DIK_F10) b[DIK_F10] = 0;
    return hr;
  }

  HRESULT STDMETHODCALLTYPE GetDeviceData(DWORD cb, LPDIDEVICEOBJECTDATA od, LPDWORD n, DWORD flags) override {
    if (!n) return r_->GetDeviceData(cb, od, n, flags);
    if (!Blocked() && events_ == BlockEpoch()) {
      const HRESULT hr = r_->GetDeviceData(cb, od, n, flags);
      if (SUCCEEDED(hr) && od) *n = Pass(od, cb, *n, (flags & DIGDD_PEEK) != 0);
      return hr;
    }
    // Everything that happened under the menu stays there.
    for (;;) {
      DIDEVICEOBJECTDATA ev[32];
      DWORD k = 32;
      const HRESULT hr = r_->GetDeviceData(sizeof(ev[0]), ev, &k, 0);
      if (FAILED(hr)) {
        *n = 0;
        return hr;
      }
      for (DWORD i = 0; i < k; ++i)
        if (IsButton(ev[i].dwOfs)) unseen_[ev[i].dwOfs] = (ev[i].dwData & 0x80) != 0;
      if (k < 32) break;
    }
    const DWORD room = *n;
    DWORD out = 0;
    if (od && !(flags & DIGDD_PEEK)) {
      if (kind_ == DeviceKind::kPad && pov_ && out < room) {
        Put(od, cb, out++, kPadPov, 0xFFFFFFFF);
        pov_ = false;
      }
      for (DWORD i = 0; i < down_.size() && out < room; ++i) {
        if (!down_[i]) continue;
        Put(od, cb, out++, i, 0);
        down_[i] = false;
        unseen_[i] = true;
      }
      if (!Blocked() && down_.none()) events_ = BlockEpoch();
    }
    *n = out;
    return DI_OK;
  }

#define FWD(name, params, args) \
  HRESULT STDMETHODCALLTYPE name params override { return r_->name args; }
  FWD(GetCapabilities, (LPDIDEVCAPS a), (a))
  FWD(EnumObjects, (LPDIENUMDEVICEOBJECTSCALLBACKA a, LPVOID b, DWORD c), (a, b, c))
  FWD(GetProperty, (REFGUID a, LPDIPROPHEADER b), (a, b))
  FWD(SetProperty, (REFGUID a, LPCDIPROPHEADER b), (a, b))
  FWD(Acquire, (), ())
  FWD(Unacquire, (), ())
  FWD(SetDataFormat, (LPCDIDATAFORMAT a), (a))
  FWD(SetEventNotification, (HANDLE a), (a))
  FWD(SetCooperativeLevel, (HWND a, DWORD b), (a, b))
  FWD(GetObjectInfo, (LPDIDEVICEOBJECTINSTANCEA a, DWORD b, DWORD c), (a, b, c))
  FWD(GetDeviceInfo, (LPDIDEVICEINSTANCEA a), (a))
  FWD(RunControlPanel, (HWND a, DWORD b), (a, b))
  FWD(Initialize, (HINSTANCE a, DWORD b, REFGUID c), (a, b, c))
  FWD(CreateEffect, (REFGUID a, LPCDIEFFECT b, LPDIRECTINPUTEFFECT* c, LPUNKNOWN d), (a, b, c, d))
  FWD(EnumEffects, (LPDIENUMEFFECTSCALLBACKA a, LPVOID b, DWORD c), (a, b, c))
  FWD(GetEffectInfo, (LPDIEFFECTINFOA a, REFGUID b), (a, b))
  FWD(GetForceFeedbackState, (LPDWORD a), (a))
  FWD(SendForceFeedbackCommand, (DWORD a), (a))
  FWD(EnumCreatedEffectObjects, (LPDIENUMCREATEDEFFECTOBJECTSCALLBACK a, LPVOID b, DWORD c), (a, b, c))
  FWD(Escape, (LPDIEFFESCAPE a), (a))
  FWD(Poll, (), ())
  FWD(SendDeviceData, (DWORD a, LPCDIDEVICEOBJECTDATA b, LPDWORD c, DWORD d), (a, b, c, d))
  FWD(EnumEffectsInFile, (LPCSTR a, LPDIENUMEFFECTSINFILECALLBACK b, LPVOID c, DWORD d), (a, b, c, d))
  FWD(WriteEffectToFile, (LPCSTR a, DWORD b, LPDIFILEEFFECT c, DWORD d), (a, b, c, d))
  FWD(BuildActionMap, (LPDIACTIONFORMATA a, LPCSTR b, DWORD c), (a, b, c))
  FWD(SetActionMap, (LPDIACTIONFORMATA a, LPCSTR b, DWORD c), (a, b, c))
  FWD(GetImageInfo, (LPDIDEVICEIMAGEINFOHEADERA a), (a))
#undef FWD

 private:
  bool IsButton(DWORD ofs) const {
    switch (kind_) {
      case DeviceKind::kKeyboard: return ofs < kKeys;
      case DeviceKind::kMouse: return ofs >= 12 && ofs < 20;  // DIMOFS_BUTTON0 to 7
      default: return ofs >= kPadButtons && ofs < kPadButtons + 128;
    }
  }
  // Which bytes of a state block are buttons (stock data formats, which the game uses).
  void ButtonBytes(DWORD size, DWORD* first, DWORD* last) const {
    *first = kind_ == DeviceKind::kKeyboard ? 0 : kind_ == DeviceKind::kMouse ? 12 : kPadButtons;
    *last = std::min<DWORD>(size, kind_ == DeviceKind::kKeyboard ? kKeys : kind_ == DeviceKind::kMouse ? 20 : kPadButtons + 128);
  }
  void Neutral(BYTE* b, DWORD size) const {
    std::memset(b, 0, size);  // the game sets every pad axis to -255..255: 0 is the centre
    if (kind_ == DeviceKind::kPad && size >= kPadButtons) std::memset(b + kPadPov, 0xFF, kPadButtons - kPadPov);
  }
  static void Put(LPDIDEVICEOBJECTDATA od, DWORD cb, DWORD i, DWORD ofs, DWORD data) {
    DIDEVICEOBJECTDATA e = {};
    e.dwOfs = ofs;
    e.dwData = data;
    e.dwTimeStamp = GetTickCount();
    auto* to = reinterpret_cast<BYTE*>(od) + i * cb;
    std::memset(to, 0, cb);
    std::memcpy(to, &e, std::min<DWORD>(cb, sizeof(e)));
  }
  // Removes what the game must not see from n events; returns how many are left.
  DWORD Pass(LPDIDEVICEOBJECTDATA od, DWORD cb, DWORD n, bool peek) {
    DWORD out = 0;
    for (DWORD i = 0; i < n; ++i) {
      auto* from = reinterpret_cast<BYTE*>(od) + i * cb;
      DWORD ofs, data;
      std::memcpy(&ofs, from, 4);
      std::memcpy(&data, from + 4, 4);
      if (kind_ == DeviceKind::kKeyboard && ofs == DIK_F10) continue;  // the menu's own key
      if (IsButton(ofs)) {
        const bool down = (data & 0x80) != 0, unseen = unseen_[ofs];
        if (!peek) {
          down_[ofs] = down;
          unseen_[ofs] = false;
        }
        if (!down && unseen) continue;
      } else if (kind_ == DeviceKind::kPad && ofs == kPadPov && !peek) {
        pov_ = LOWORD(data) != 0xFFFF;
      }
      if (out != i) std::memcpy(reinterpret_cast<BYTE*>(od) + out * cb, from, cb);
      ++out;
    }
    return out;
  }

  std::atomic<ULONG> refs_{1};
  IDirectInputDevice8A* r_;
  DeviceKind kind_;
  uint32_t events_, state_;                 // the menu closing each way of reading has dealt with
  std::bitset<kKeys> down_;                 // down in the game's eyes
  std::bitset<kKeys> unseen_;               // went down under the menu, or let go for the game already
  std::bitset<kKeys> hidden_state_;         // still held since the menu closed
  bool pov_ = false;
};

}  // namespace

bool Blocked() { return g_blocked; }
uint32_t BlockEpoch() { return g_epoch; }
void SetBlocked(bool blocked) {
  if (g_blocked.exchange(blocked) && !blocked) ++g_epoch;
}

IDirectInputDevice8A* Filter(IDirectInputDevice8A* real, DeviceKind kind) { return new FilteredDevice(real, kind); }

}  // namespace dw5::input
