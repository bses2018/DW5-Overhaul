// Where the game finds its data files.
//
// It opens them once at the start (0x41A910), by a table of seven .BIN names (0x691190) and seven .IDX names (0x6911AC), and
// plays music and long voices from the .BIN by name again (0x5C7B00, 0x5C9050; there the name goes into 96 bytes). All
// names are relative to the game folder, so are ours.
#include "game/data_files.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "game/site.h"

namespace dw5::data_files {
namespace {

struct Archive {
  uintptr_t bin, idx;  // the places in the table that point to the names; 0: none
  const char *bin_name, *idx_name;
  const char *our_bin, *our_idx;
};
#define DW5_ARCHIVE(bin, idx, name) {bin, idx, "linkdata\\" name ".BIN", "linkdata\\" name ".IDX", "dw5ude\\linkdata\\" name ".BIN", "dw5ude\\linkdata\\" name ".IDX"}
constexpr Archive kArchives[] = {
    DW5_ARCHIVE(0x691190, 0x6911AC, "LINKDATA"), DW5_ARCHIVE(0x691194, 0x6911B0, "LINKDAT2"), DW5_ARCHIVE(0x691198, 0x6911B4, "JP\\LINKVOI"),
    DW5_ARCHIVE(0x69119C, 0x6911B8, "JP\\LINKSE"), DW5_ARCHIVE(0x6911A0, 0x6911BC, "US\\LINKVOI"), DW5_ARCHIVE(0x6911A4, 0x6911C0, "US\\LINKSE"),
    DW5_ARCHIVE(0x6911A8, 0x6911C4, "LINKBGM")};
#undef DW5_ARCHIVE

const engine::Site kMusic{0x5C7B13, "68 3C 63 65 00 50 8B F1 E8", "data files: music"};
const engine::Site kJapanese{0x5C9085, "68 84 63 65 00 51 E8", "data files: Japanese voices"};
const engine::Site kEnglish{0x5C90D2, "68 54 63 65 00 52 E8", "data files: English voices"};

bool There(const char* name) {
  const std::wstring path = config::GameDir() + std::wstring(name, name + std::strlen(name));
  return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// Whether the table still has the game's own name there.
bool Stock(uintptr_t at, const char* name) {
  const char* now = *reinterpret_cast<const char* const*>(at);
  return now > reinterpret_cast<const char*>(0x649000) && now < reinterpret_cast<const char*>(0x690000) && !std::strcmp(now, name);
}

}  // namespace

void Redirect() {
  if (config::DataDir() == config::GameDir()) return;
  if (!engine::Check({&kMusic, &kJapanese, &kEnglish})) return;
  for (const Archive& a : kArchives)
    if (!Stock(a.bin, a.bin_name) || !Stock(a.idx, a.idx_name)) {
      LOG("data files: the game's list is not the known one (%s), its own files are used", a.bin_name);
      return;
    }
  int count = 0;
  for (const Archive& a : kArchives) {
    if (!There(a.our_bin) || !There(a.our_idx)) continue;  // only both together
    const engine::Site* const by_name = a.bin == 0x6911A8 ? &kMusic : a.bin == 0x69119C ? &kJapanese : a.bin == 0x6911A4 ? &kEnglish : nullptr;
    if (by_name && !engine::Patch(*by_name, 1, &a.our_bin, 4)) continue;
    hooks::Write(a.bin, &a.our_bin, 4);
    hooks::Write(a.idx, &a.our_idx, 4);
    ++count;
  }
  LOG("data files: %d of %d from dw5ude", count, static_cast<int>(std::size(kArchives)));
}

}  // namespace dw5::data_files
