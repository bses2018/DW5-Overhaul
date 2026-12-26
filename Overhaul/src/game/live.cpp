#include "game/live.h"

#include <windows.h>

#include <algorithm>
#include <vector>

#include "core/log.h"
#include "game/site.h"

namespace dw5::live {
namespace {

constexpr DWORD kQuietMs = 450;  // stepping through a list makes one reset, not one for each step

// Draws and shows a finished frame; the next one has been begun when it returns. Its one caller is
// the end of the game's frame, on the thread that owns the window and the device.
const engine::Site kFrame{0x419DC0, "83 EC 10 53 55 56 57 8B F9 E8 B2 27 1A 00 BB 01", "live: end of frame"};

std::vector<void (*)()> g_work;
DWORD g_asked = 0;
bool g_running = false;

void(__fastcall* Frame_o)(void*, void*);
void __fastcall Hook_Frame(void* app, void* edx) {
  Frame_o(app, edx);
  if (!Due()) return;
  g_running = true;
  const std::vector<void (*)()> work = std::move(g_work);
  g_work.clear();
  for (auto f : work) f();
  g_running = false;
}

}  // namespace

void Later(void (*work)()) {
  if (std::find(g_work.begin(), g_work.end(), work) == g_work.end()) g_work.push_back(work);
  g_asked = GetTickCount();
}

bool Due() { return !g_running && !g_work.empty() && GetTickCount() - g_asked >= kQuietMs; }

void Install() { engine::Hook(kFrame, reinterpret_cast<void*>(&Hook_Frame), reinterpret_cast<void**>(&Frame_o)); }

}  // namespace dw5::live
