#include "core/hooks.h"

#include <MinHook.h>
#include <windows.h>

#include <cstring>
#include <map>
#include <vector>

#include "core/log.h"

namespace dw5::hooks {

namespace {

thread_local int t_batch = 0;
thread_local std::vector<void*> t_waiting;

}  // namespace

Batch::Batch() { ++t_batch; }

Batch::~Batch() {
  if (--t_batch || t_waiting.empty()) return;
  const ULONGLONG from = GetTickCount64();
  const MH_STATUS s = MH_ApplyQueued();
  if (s == MH_OK) {
    LOG("hooks: %zu switched on in %llu ms", t_waiting.size(), GetTickCount64() - from);
  } else {
    LOG("hooks: not switched on together (%s), one by one", MH_StatusToString(s));
    for (void* target : t_waiting) {
      const MH_STATUS one = MH_EnableHook(target);
      if (one != MH_OK && one != MH_ERROR_ENABLED) LOG("hooks: %p stays off (%s)", target, MH_StatusToString(one));
    }
  }
  t_waiting.clear();
}

bool Detour(void* target, void* detour, void** original, const char* name) {
  static const MH_STATUS init = MH_Initialize();
  static std::map<void**, void*> target_of;
  void*& current = target_of[original];
  if (current == target) return true;
  void* trampoline = nullptr;
  MH_STATUS s = init;
  if (s == MH_OK) s = MH_CreateHook(target, detour, &trampoline);
  if (s == MH_OK) *original = trampoline;
  const bool wait = t_batch && !current;  // a hook that moves does so at once
  if (s == MH_OK) s = wait ? MH_QueueEnableHook(target) : MH_EnableHook(target);
  if (s != MH_OK) {
    LOG("hooks: failed to hook %s at %p (%s)", name, target, MH_StatusToString(s));
    return false;
  }
  if (wait) t_waiting.push_back(target);
  LOG("hooks: %s hooked at %p%s", name, target, current ? " (moved)" : "");
  if (current) {
    MH_DisableHook(current);
    MH_RemoveHook(current);
  }
  current = target;
  return true;
}

bool Matches(uintptr_t address, const uint8_t* expected, size_t size) {
  __try {
    return std::memcmp(reinterpret_cast<const void*>(address), expected, size) == 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool Write(uintptr_t address, const void* data, size_t size) {
  void* at = reinterpret_cast<void*>(address);
  DWORD old = 0;
  if (!VirtualProtect(at, size, PAGE_EXECUTE_READWRITE, &old)) return false;
  std::memcpy(at, data, size);
  VirtualProtect(at, size, old, &old);
  FlushInstructionCache(GetCurrentProcess(), at, size);
  return true;
}

}  // namespace dw5::hooks
