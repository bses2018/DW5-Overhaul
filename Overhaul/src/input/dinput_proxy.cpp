// dinput8.dll proxy: forwards to the system DLL, wrapping IDirectInput8A so the
// game sees SDL-backed virtual pads instead of raw DirectInput controllers.
#include <windows.h>
#include <dinput.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <string>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "game/engine.h"
#include "gfx/device.h"
#include "gfx/hdr.h"
#include "gfx/prompts.h"
#include "menu/camp.h"
#include "menu/options.h"
#include "menu/overlay.h"
#include "modes/modes.h"
#include "text/english.h"
#include "input/gamepad.h"
#include "input/input_filter.h"
#include "input/virtual_pad.h"

namespace dw5::input {
namespace {

HMODULE g_real = nullptr;
using PFN_DirectInput8Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

HMODULE Real() {
  if (!g_real) {
    wchar_t path[MAX_PATH];
    GetSystemDirectoryW(path, MAX_PATH);
    std::wstring p = std::wstring(path) + L"\\dinput8.dll";
    g_real = LoadLibraryW(p.c_str());
    if (!g_real) LOG("dinput: failed to load system dinput8.dll (%lu)", GetLastError());
  }
  return g_real;
}

bool IsGameController(DWORD dev_type) {
  switch (GET_DIDEVICE_TYPE(dev_type)) {
    case DI8DEVTYPE_JOYSTICK:
    case DI8DEVTYPE_GAMEPAD:
    case DI8DEVTYPE_DRIVING:
    case DI8DEVTYPE_FLIGHT:
    case DI8DEVTYPE_1STPERSON:
    case DI8DEVTYPE_SUPPLEMENTAL:
      return true;
    default:
      return false;
  }
}

bool WantsControllers(DWORD dev_type) {
  return dev_type == DI8DEVCLASS_ALL || dev_type == DI8DEVCLASS_GAMECTRL || IsGameController(dev_type);
}

class DInput8 final : public IDirectInput8A {
 public:
  // pads: show SDL's pads instead of the real ones (off with enabled=0 in the ini).
  DInput8(IDirectInput8A* real, bool pads) : real_(real), pads_(pads) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
    if (riid == IID_IUnknown || riid == IID_IDirectInput8A) {
      *out = this;
      AddRef();
      return S_OK;
    }
    return real_->QueryInterface(riid, out);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG r = --refs_;
    if (!r) {
      real_->Release();
      delete this;
    }
    return r;
  }

  HRESULT STDMETHODCALLTYPE CreateDevice(REFGUID guid, LPDIRECTINPUTDEVICE8A* out, LPUNKNOWN outer) override {
    int slot = pads_ ? VirtualPadSlot(guid) : -1;
    if (slot >= 0) {
      if (!out) return DIERR_INVALIDPARAM;
      *out = CreateVirtualPad(slot);
      return DI_OK;
    }
    const HRESULT hr = real_->CreateDevice(guid, out, outer);
    LOG("dinput: CreateDevice(%s) -> %#lx", guid == GUID_SysKeyboard ? "keyboard" : guid == GUID_SysMouse ? "mouse" : "other", hr);
    if (SUCCEEDED(hr) && out && *out) {
      if (guid == GUID_SysKeyboard) *out = Filter(*out, DeviceKind::kKeyboard);
      else if (guid == GUID_SysMouse) *out = Filter(*out, DeviceKind::kMouse);
      else if (!pads_) *out = Filter(*out, DeviceKind::kPad);
    }
    return hr;
  }

  HRESULT STDMETHODCALLTYPE EnumDevices(DWORD type, LPDIENUMDEVICESCALLBACKA cb, LPVOID ref, DWORD flags) override {
    if (!cb) return DIERR_INVALIDPARAM;
    if (!pads_) return real_->EnumDevices(type, cb, ref, flags);
    if (WantsControllers(type)) {
      gamepad::Start();
      // Always offer at least one pad so a controller plugged in after launch
      // works without restarting; two for the game's two players.
      const int n = std::max(2, std::min(gamepad::kMaxPads, gamepad::ConnectedCount()));
      for (int i = 0; i < n; ++i) {
        DIDEVICEINSTANCEA inst{sizeof(inst)};
        DescribeVirtualPad(i, &inst);
        const BOOL go_on = cb(&inst, ref);
        LOG("dinput: EnumDevices(type=%lu flags=%#lx) offered virtual pad %d of %d, game answered %d", type, flags, i, n, go_on);
        if (go_on == DIENUM_STOP) return DI_OK;
      }
    }
    // Real devices: keyboards/mice pass through; physical controllers are
    // hidden because SDL already drives them through the virtual pads.
    struct Ctx {
      LPDIENUMDEVICESCALLBACKA cb;
      LPVOID ref;
      bool stopped;
    } ctx{cb, ref, false};
    HRESULT hr = real_->EnumDevices(
        type,
        [](LPCDIDEVICEINSTANCEA inst, LPVOID p) -> BOOL {
          auto* c = static_cast<Ctx*>(p);
          if (IsGameController(inst->dwDevType)) return DIENUM_CONTINUE;
          if (c->cb(inst, c->ref) == DIENUM_STOP) {
            c->stopped = true;
            return DIENUM_STOP;
          }
          return DIENUM_CONTINUE;
        },
        &ctx, flags);
    return hr;
  }

  HRESULT STDMETHODCALLTYPE GetDeviceStatus(REFGUID guid) override {
    if (pads_ && VirtualPadSlot(guid) >= 0) return DI_OK;
    return real_->GetDeviceStatus(guid);
  }
  HRESULT STDMETHODCALLTYPE RunControlPanel(HWND h, DWORD f) override { return real_->RunControlPanel(h, f); }
  HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE h, DWORD v) override { return real_->Initialize(h, v); }
  HRESULT STDMETHODCALLTYPE FindDevice(REFGUID g, LPCSTR n, LPGUID o) override { return real_->FindDevice(g, n, o); }
  HRESULT STDMETHODCALLTYPE EnumDevicesBySemantics(LPCSTR u, LPDIACTIONFORMATA a, LPDIENUMDEVICESBYSEMANTICSCBA cb,
                                                   LPVOID r, DWORD f) override {
    return real_->EnumDevicesBySemantics(u, a, cb, r, f);
  }
  HRESULT STDMETHODCALLTYPE ConfigureDevices(LPDICONFIGUREDEVICESCALLBACK cb, LPDICONFIGUREDEVICESPARAMSA p, DWORD f,
                                             LPVOID r) override {
    return real_->ConfigureDevices(cb, p, f, r);
  }

 private:
  std::atomic<ULONG> refs_{1};
  IDirectInput8A* real_;
  bool pads_;
};

}  // namespace
}  // namespace dw5::input

using namespace dw5::input;

extern "C" HRESULT WINAPI Proxy_DirectInput8Create(HINSTANCE inst, DWORD version, REFIID riid, LPVOID* out,
                                                   LPUNKNOWN outer) {
  // The game itself is calling, so its code is decrypted by now.
  {
    dw5::hooks::Batch together;
    dw5::prompts::Install();
    dw5::camp::Install();
    if (dw5::config::Get().english_text) {
      dw5::text::Install();
      dw5::modes::Install();  // its name screen needs English letters
    }
    dw5::engine::Install();
    dw5::options::Register();
    dw5::overlay::Install();
    dw5::hdr::Install();
    dw5::device::Install();  // last: modules add themselves to it first
  }
  if (!out) return DIERR_INVALIDPARAM;
  auto fn = reinterpret_cast<PFN_DirectInput8Create>(GetProcAddress(Real(), "DirectInput8Create"));
  if (!fn) return DIERR_GENERIC;
  HRESULT hr = fn(inst, version, riid, out, outer);
  if (SUCCEEDED(hr) && *out && riid == IID_IDirectInput8A) {
    const bool pads = dw5::config::Get().enabled;
    *out = static_cast<IDirectInput8A*>(new DInput8(static_cast<IDirectInput8A*>(*out), pads));
    LOG("dinput: DirectInput8Create wrapped (version %#lx)%s", version, pads ? "" : ", controllers left to Windows");
  } else {
    LOG("dinput: DirectInput8Create NOT wrapped (version %#lx, result %#lx, %s interface)", version, hr,
        riid == IID_IDirectInput8A ? "ANSI" : "other");
  }
  return hr;
}

#define FORWARD(name, ret, params, args)                                     \
  extern "C" ret WINAPI Proxy_##name params {                                \
    using fn_t = ret(WINAPI*) params;                                        \
    auto fn = reinterpret_cast<fn_t>(GetProcAddress(Real(), #name));         \
    return fn ? fn args : (ret)E_FAIL;                                       \
  }
FORWARD(DllCanUnloadNow, HRESULT, (void), ())
FORWARD(DllGetClassObject, HRESULT, (REFCLSID a, REFIID b, LPVOID* c), (a, b, c))
FORWARD(DllRegisterServer, HRESULT, (void), ())
FORWARD(DllUnregisterServer, HRESULT, (void), ())

extern "C" LPCDIDATAFORMAT WINAPI Proxy_GetdfDIJoystick() {
  using fn_t = LPCDIDATAFORMAT(WINAPI*)();
  auto fn = reinterpret_cast<fn_t>(GetProcAddress(Real(), "GetdfDIJoystick"));
  return fn ? fn() : nullptr;
}
