#pragma once

#include <cstdint>
#include <cstring>

#include "core/hooks.h"

namespace dw5::modes {

struct Call {
  uintptr_t at, target;  // a call instruction and where it goes
  void* ours;
  uint8_t code = 0xE8;  // 0xE9: a jump
};
inline bool IsCall(const Call& c) {
  uint8_t code[5] = {c.code};
  const auto to = static_cast<int32_t>(c.target - (c.at + 5));
  std::memcpy(code + 1, &to, 4);
  return hooks::Matches(c.at, code, sizeof(code));
}
inline void Redirect(const Call& c) {
  const auto to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(c.ours) - (c.at + 5));
  hooks::Write(c.at + 1, &to, sizeof(to));
}

}  // namespace dw5::modes
