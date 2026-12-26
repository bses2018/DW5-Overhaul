#include "menu/battle.h"

#include <windows.h>

#include <cstdint>

#include "core/hooks.h"
#include "core/log.h"

namespace dw5::battle {
namespace {

// The game's application object: +8 window, +0x40 "active".
void* const kApp = reinterpret_cast<void*>(0x690F90);
void* const kClock = reinterpret_cast<void*>(0x690AE8);
// What the window procedure calls on WM_ACTIVATE and WM_SIZE: stops or restarts music, movie,
// sound effects, rumble and the frame clock. Does nothing if the state is already that.
const auto SetActive = reinterpret_cast<void(__thiscall*)(void* app, int active)>(0x418E30);
// Once a frame after Present: time since the last call, which decides how many steps the
// battle makes up for (0x4E97E0). While the clock is stopped it only notes the time.
const auto Tick = reinterpret_cast<void(__thiscall*)(void* clock)>(0x416680);

bool Active() { return *reinterpret_cast<volatile int*>(0x690FD0) != 0; }

bool Known() {
  static const bool known = [] {
    const uint8_t active[] = {0x56, 0x8b, 0xf1, 0x8b, 0x46, 0x40, 0x57, 0x8b, 0x7c, 0x24, 0x0c, 0x3b, 0xc7, 0x74, 0x5e, 0x83};
    const uint8_t tick[] = {0x83, 0xec, 0x08, 0x53, 0x56, 0x57, 0x8b, 0xf1, 0xe8, 0x63, 0xf6, 0x1f, 0x00, 0x8b, 0x4e, 0x08};
    const uint8_t can_pause[] = {0xf7, 0x05, 0x40, 0xdc, 0x75, 0x00, 0x7c, 0x08, 0x00, 0x00};
    const uint8_t mode[] = {0x8b, 0x35, 0xa0, 0x07, 0x6e, 0x00, 0x89, 0x3d, 0xa0, 0x07, 0x6e, 0x00};
    const bool ok = hooks::Matches(0x418E30, active, sizeof(active)) && hooks::Matches(0x416680, tick, sizeof(tick)) &&
                    hooks::Matches(0x4EA239, can_pause, sizeof(can_pause)) && hooks::Matches(0x4EA2A0, mode, sizeof(mode));
    LOG("menu: %s", ok ? "battles can be held" : "not the known game, battles cannot be held");
    return ok;
  }();
  return known;
}

}  // namespace

bool InProgress() {
  if (!Known() || !*reinterpret_cast<volatile int*>(0x6E07A0)) return false;
  // Set in the battle loop: 0x200. Clear in play: 0x87C (the game's own test before it lets Start
  // open the pause screen), 3 (pause screen), 0xC0 (battle over), 0x378000 (event scenes).
  const uint32_t f = *reinterpret_cast<volatile uint32_t*>(0x75DC40);
  return (f & 0x200) && !(f & (0x87C | 3 | 0xC0 | 0x378000));
}

bool Running() { return Known() && (*reinterpret_cast<volatile uint32_t*>(0x75DC40) & 0x200); }  // set and cleared by 0x4EA110

void Hold(bool on) {
  if (!Known()) return;
  if (on) {
    SetActive(kApp, 0);
    return;
  }
  SetActive(kApp, 0);
  Tick(kClock);  // or the battle would run through the whole time it was held
  // In the background the game wakes up by itself when its window is activated.
  if (GetForegroundWindow() == *reinterpret_cast<HWND*>(0x690F98)) SetActive(kApp, 1);
}

bool Woken() { return Known() && Active(); }

}  // namespace dw5::battle
