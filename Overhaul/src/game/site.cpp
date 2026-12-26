#include "game/site.h"

#include <windows.h>

#include <cstdlib>

#include "core/hooks.h"
#include "core/log.h"

namespace dw5::engine {

bool Check(const Site& s) {
  int offset = 0;
  for (const char* p = s.bytes; *p;) {
    if (*p == ' ') {
      ++p;
      continue;
    }
    if (*p != '.') {
      const char hex[3] = {p[0], p[1], 0};
      const auto want = static_cast<uint8_t>(std::strtoul(hex, nullptr, 16));
      if (!hooks::Matches(s.at + offset, &want, 1)) {
        LOG("engine: %s skipped, the code at %#x is not the expected one (byte %d)", s.name, static_cast<unsigned>(s.at),
            offset);
        return false;
      }
    }
    p += 2;
    ++offset;
  }
  return true;
}

bool Check(std::initializer_list<const Site*> sites) {
  for (const Site* s : sites)
    if (!Check(*s)) return false;
  return true;
}

bool Hook(const Site& s, void* detour, void** original) {
  return Check(s) && hooks::Detour(reinterpret_cast<void*>(s.at), detour, original, s.name);
}

bool Patch(const Site& s, size_t offset, const void* data, size_t size) {
  const bool ok = hooks::Write(s.at + offset, data, size);
  LOG("engine: %s at %#x: %s", s.name, static_cast<unsigned>(s.at + offset), ok ? "applied" : "could not be written");
  return ok;
}

}  // namespace dw5::engine
