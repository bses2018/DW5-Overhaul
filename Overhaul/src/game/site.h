#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>

// A place in the game's code that a module hooks or patches, with the bytes that must be there.
// re\check_sites.py reads these declarations out of the sources and checks them offline.
namespace dw5::engine {

struct Site {
  uintptr_t at;
  const char* bytes;  // "55 8B EC", ".." = any
  const char* name;
};

// True if the game has the expected bytes there. Logs the site that differs.
bool Check(const Site& s);
bool Check(std::initializer_list<const Site*> sites);  // all of them, before the first is changed
// Detours the function that starts at the site. Checks it first.
bool Hook(const Site& s, void* detour, void** original);
// Overwrites size bytes at s.at + offset and logs it. The caller has checked the site.
bool Patch(const Site& s, size_t offset, const void* data, size_t size);

}  // namespace dw5::engine
