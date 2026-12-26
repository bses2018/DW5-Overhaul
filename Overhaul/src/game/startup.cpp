// The company logos at the start.
//
// The main loop starts with state 0 (0x449900), which plays movies one after the other through 0x5C6790: 0 is KOEI, 1 is
// Omega Force, then the opening (2 or 0x48). It plays the next one as long as the last was not cut short, which is what
// the function answers with 0, also for a number it has no movie for. We answer the same for the two logos.
#include "game/startup.h"

#include <intrin.h>

#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "core/settings.h"
#include "game/site.h"

namespace dw5::startup {
namespace {

using settings::Page;
using settings::Type;

settings::Setting g_logos{Page::kDisplay, "Display", "skip_logos", "Skip company logos",
                          "Leaves out the KOEI and Omega Force logos when the game starts and goes straight to the opening movie. "
                          "Applies at the next start.",
                          Type::kToggle, 1, 0, 1, 1, nullptr, true};

const engine::Site kMovie{0x5C6790, "6A FF 68 0E 79 64 00 64 A1 00 00 00 00 50 64 89 25", "startup: movies"};
const engine::Site kFirst{0x449905, "56 6A 00 50 6A 00 BE 01 00 00 00 E8 7B CE 17 00 83 C4 0C 85 C0 75 26 50 56 56 E8 6C CE 17 00", "startup: logos"};

int(__cdecl* Movie_o)(int movie, int can_be_cut, int callback);
int __cdecl Hook_Movie(int movie, int can_be_cut, int callback) {
  const auto from = reinterpret_cast<uintptr_t>(_ReturnAddress());
  if ((movie == 0 || movie == 1) && from > kFirst.at && from < kFirst.at + 0x40 && g_logos.On()) {  // the start, not the gallery
    LOG("startup: logo %d left out", movie);
    return 0;
  }
  return Movie_o(movie, can_be_cut, callback);
}

// The pause screen of Challenge Mode keeps the picture of the battle as a file in memory (0x6E0760). When that fails, which
// takes some 70 MB with HDR in 4K, the pointer may be left on memory that is gone, and closing the window then releases
// it: a crash after the game (seen once). So a failure clears it, and at the end nobody releases it: Windows frees it.
const engine::Site kKept{0x41B4BE, "85 C0 7D 4B 8B 54 24 0C 8B 0E 8B BF 90 00 00 00", "startup: pause picture"};
const engine::Site kFreed{0x41BB18, "A1 60 07 6E 00 3B C3 74 0C 8B 10 50 FF 52 08", "startup: pause picture at the end"};
const uintptr_t g_after_kept = 0x41B4C8;
__declspec(naked) void NotKept() {
  __asm {
    mov dword ptr ds:[0x6E0760], 0
    mov edx, [esp + 0xC]
    mov ecx, [esi]
    jmp dword ptr [g_after_kept]
  }
}

}  // namespace

void Install() {
  settings::Register(g_logos);
  if (engine::Check({&kMovie, &kFirst})) engine::Hook(kMovie, reinterpret_cast<void*>(&Hook_Movie), reinterpret_cast<void**>(&Movie_o));
  if (engine::Check({&kKept, &kFreed})) {
    uint8_t jump[6] = {0xE9, 0, 0, 0, 0, 0x90};
    const auto to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&NotKept) - (kKept.at + 4 + 5));
    std::memcpy(jump + 1, &to, 4);
    const uint8_t always = 0xEB;
    if (engine::Patch(kKept, 4, jump, sizeof(jump))) engine::Patch(kFreed, 7, &always, 1);
  }
}

}  // namespace dw5::startup
