#include "core/window.h"

#include <windows.h>

#include <intrin.h>

#include <cstdint>

#include "core/audio.h"
#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "game/data_files.h"
#include "menu/overlay.h"
#include "menu/battle.h"

namespace dw5::window {
namespace {

// The game's application object (0x690F90): its window, and the flag its window procedure
// keeps while the window is active. When it is not, the game stops its music and sleeps in its message
// loop (0x418B60); voices and sounds would play on.
HWND Handle() { return *reinterpret_cast<HWND*>(0x690F98); }
bool Active() { return *reinterpret_cast<volatile int*>(0x690FD0) != 0; }

// The game shows its window long before its first picture, registered with Windows' grey brush. Windows tells
// this about every window the game's thread makes, before anything of it is on the screen.
HHOOK g_made = nullptr;
LRESULT CALLBACK Made(int code, WPARAM w, LPARAM l) {
  const HHOOK hook = g_made;
  if (code == HCBT_CREATEWND) {
    const HWND h = reinterpret_cast<HWND>(w);
    if (GetClassLongPtrA(h, GCLP_WNDPROC) == 0x419450) {  // the game's window procedure
      SetClassLongPtrW(h, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(GetStockObject(BLACK_BRUSH)));
      LOG("window: made, black until the first picture");
      data_files::Redirect();  // the first moment at which the game's code is there and its data files are not open yet
      const LRESULT r = CallNextHookEx(hook, code, w, l);
      UnhookWindowsHookEx(hook);
      g_made = nullptr;
      return r;
    }
  }
  return CallNextHookEx(hook, code, w, l);
}

void SetUp(HWND h) {
  // Registered with a grey background, which Windows paints over the picture whenever the game
  // is not drawing (moved, or behind another window).
  SetClassLongPtrW(h, GCLP_HBRBACKGROUND, 0);
  if (config::Get().english_text) SetWindowTextW(h, L"Dynasty Warriors 5 Special");
  LOG("window: set up%s", config::Get().pause_in_background ? ", pauses in the background" : "");
}

// The game's own switch for that flag, also used by the overhaul menu to hold a battle.
void(__fastcall* SetActive_o)(void*, void*, int) = nullptr;
void __fastcall Hook_SetActive(void* app, void* edx, int on) {
  const auto from = reinterpret_cast<uintptr_t>(_ReturnAddress());
  const bool window = from == 0x419499 || from == 0x4194CF;  // the window gained or lost the focus
  if (window && !on && !config::Get().pause_in_background) return;  // it plays on
  SetActive_o(app, edx, on);
  audio::Hold(!Active());
}

// What the game does to its music when it loses the focus: stops it, and afterwards plays the piece from its
// beginning. It is held with all other sound instead and goes on where it was.
void(__fastcall* StopMusic_o)(void*, void*) = nullptr;
void __fastcall Hook_StopMusic(void*, void*) {}

void HoldSoundToo() {
  hooks::Batch together;
  audio::Install();
  battle::InProgress();  // checks the same function's code, before it is changed here
  const uint8_t code[] = {0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x40, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x3B, 0xC7};
  if (!hooks::Matches(0x418E30, code, sizeof(code))) {
    LOG("window: not the known game, sound is not held with it");
    return;
  }
  hooks::Detour(reinterpret_cast<void*>(0x418E30), reinterpret_cast<void*>(&Hook_SetActive), reinterpret_cast<void**>(&SetActive_o), "window active");
  const uint8_t stop[] = {0x56, 0x8B, 0xF1, 0x8B, 0x0E, 0x57, 0x8D, 0x7E, 0x30, 0x57, 0xE8};
  if (audio::Ready() && hooks::Matches(0x422960, stop, sizeof(stop)))
    hooks::Detour(reinterpret_cast<void*>(0x422960), reinterpret_cast<void*>(&Hook_StopMusic), reinterpret_cast<void**>(&StopMusic_o), "music in the background");
}

}  // namespace

void AtLoad() {
  g_made = SetWindowsHookExW(WH_CBT, &Made, nullptr, GetCurrentThreadId());
  if (!g_made) LOG("window: starts grey (%lu)", GetLastError());
}

void Frame() {
  static HWND known = nullptr;
  static bool was_active = false;
  const HWND h = Handle();
  if (!h || !IsWindow(h) || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId()) return;
  if (h != known) {
    known = h;
    SetUp(h);
    HoldSoundToo();
    if (!audio::OtherOutput().empty())
      overlay::Toast("Another program is using your sound output. The sound now plays on: %s", audio::OtherOutput().c_str());
  }
  if (Active()) audio::Hold(false);  // it can also wake up by a message, past the switch
  was_active |= Active();
  if (!was_active || !config::Get().pause_in_background) return;
  // Messages still go to the game, so it sees the activation, a move or a close as usual.
  struct Silence {
    ~Silence() { audio::Hold(false); }
  } silence;
  while (!Active()) {
    audio::Hold(true);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      if (m.message == WM_QUIT) {
        PostQuitMessage(static_cast<int>(m.wParam));
        return;
      }
      TranslateMessage(&m);
      DispatchMessageW(&m);
      if (!IsWindow(h)) return;
    }
    if (!Active()) MsgWaitForMultipleObjects(0, nullptr, FALSE, 200, QS_ALLINPUT);
  }
}

}  // namespace dw5::window
