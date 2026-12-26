// A precise limit of 60 pictures a second.
//
// In a window the game waits on a Windows timer of 16.67 ms, which is only as exact as the
// system's clock tick; in full screen it relies on the screen's refresh. It advances at least one
// step for every picture, so on a faster screen it runs too fast. This waits for the exact time
// before the picture is shown, in both modes.
#include "game/timing.h"

#include <windows.h>
#include <timeapi.h>

#include <cstdint>

#include "core/log.h"
#include "core/settings.h"
#include "game/frame_rate.h"
#include "game/site.h"
#include "gfx/device.h"

namespace dw5::timing {
namespace {

settings::Setting g_limit{settings::Page::kDisplay, "Display", "precise_60", "Frame pacing (60 fps limiter)",
                          "Presents a frame exactly every 16.67 ms with a high-resolution timer. The game's own timer gives 58.4 and is less even, "
                          "which shows as stutter, and in exclusive full screen the game runs too fast on displays above 60 Hz. The "
                          "game's speed is tied to 60 frames per second. Applies at once.",
                          settings::Type::kToggle, 1, 0, 1, 1};

// Where the game waits for its timer: only in a window, and only if there is one.
const engine::Site kWait{0x419F00, "8B 47 3C 85 C0 74 26 8B 47 58 85 C0 74 1F 6A FF 50", "timing: the game's wait"};
HANDLE& GameTimer() { return *reinterpret_cast<HANDLE*>(0x690FE8); }

HANDLE g_kept = nullptr;  // the game's timer while ours is in use
int64_t g_next = 0;
bool g_ready = false;

int64_t Now() {
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}

void OnPresent(IDirect3DDevice9*) {
  static const int64_t frequency = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return f.QuadPart;
  }();
  const double rate = frame_rate::Limit();  // more than 60 only in battle; 0: not wanted
  if (!g_limit.On() && rate <= 0) {
    if (g_kept) {
      if (!GameTimer()) GameTimer() = g_kept;
      g_kept = nullptr;
      timeEndPeriod(1);
      g_next = 0;
    }
    return;
  }
  if (!g_kept && GameTimer()) {
    g_kept = GameTimer();
    GameTimer() = nullptr;
    timeBeginPeriod(1);
    LOG("timing: 60 a second in place of the game's timer");
  }
  frame_rate::CountSteps();
  const int64_t step = rate > 0 ? static_cast<int64_t>(static_cast<double>(frequency) / rate) : frequency / 60;
  int64_t now = Now();
  // Late by more than a frame (a load, a pause): start afresh, no catching up.
  if (!g_next || now > g_next + step) {
    g_next = now + step;
    return;
  }
  while (now < g_next) {
    const int64_t left_us = (g_next - now) * 1000000 / frequency;
    if (left_us > 2000) Sleep(static_cast<DWORD>(left_us / 1000 - 1));
    else YieldProcessor();
    now = Now();
  }
  g_next += step;
}

}  // namespace

void Install() {
  settings::Register(g_limit);
  if (!engine::Check(kWait)) return;
  // After every other module's drawing, so that the wait comes right before the picture is shown.
  static const device::Client client{.name = "frame limit", .order = 1000, .present = &OnPresent};
  device::Add(client);
  g_ready = true;
}

bool Ready() { return g_ready; }
bool On() { return g_ready && g_limit.On(); }

}  // namespace dw5::timing
