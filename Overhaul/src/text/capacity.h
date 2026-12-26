#pragma once
#include <cstddef>
#include <cstdint>

namespace dw5::strings {

// How many bytes the game set aside where it formats a line. The English of a line is often
// longer than the Chinese; writing past the end would stop the game.
inline size_t Capacity(uintptr_t dst, uintptr_t caller) {
  if (dst == 0x860B20) return 100;
  if (dst == 0x89F760) return 256;
  struct Range {
    uintptr_t from, to;
    size_t room;
  };
  static constexpr Range kRanges[] = {
      {0x457150, 0x457310, 256}, {0x5247D0, 0x524900, 256}, {0x5267B0, 0x526900, 256}, {0x5445D0, 0x544B30, 128},
      {0x55F360, 0x55F400, 256}, {0x57C5F0, 0x57CCC0, 64},  {0x57DAF0, 0x57DD20, 160}, {0x57F370, 0x57F400, 64},
  };
  for (const Range& r : kRanges)
    if (caller >= r.from && caller < r.to) return r.room;
  return 16;  // the smallest buffer any of these lines goes to
}

}  // namespace dw5::strings
