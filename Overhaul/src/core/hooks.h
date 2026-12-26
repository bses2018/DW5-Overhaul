#pragma once
#include <cstdint>

namespace dw5::hooks {

// Detours target; original receives the trampoline. Logs the outcome. One original serves
// one target: detouring another one with it moves the hook there.
bool Detour(void* target, void* detour, void** original, const char* name);
// Detours made on this thread while one of these exists take effect together when the last of them goes:
// switching a hook on stops every thread of the game, about 50 ms each time.
class Batch {
 public:
  Batch();
  ~Batch();
  Batch(const Batch&) = delete;
  Batch& operator=(const Batch&) = delete;
};
// True if the bytes at address are the expected ones (safe on unreadable memory).
bool Matches(uintptr_t address, const uint8_t* expected, size_t size);
// Overwrites code or data of the running game.
bool Write(uintptr_t address, const void* data, size_t size);

}  // namespace dw5::hooks
