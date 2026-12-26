#include "text/labels.h"

#include <cstdint>

#include "core/hooks.h"
#include "core/log.h"
#include "game/wide_labels.h"
#include "text/strings.h"

namespace dw5::labels {
namespace {

struct Patch {
  uintptr_t at;
  uint8_t old_bytes[5], new_bytes[5];
  int size;
  const char* name;
};

const Patch kPatches[] = {
    // "Weapon" on the right of the preparation screen: as far in as "Items" below it.
    {0x452BDA, {0x8D, 0x43, 0x25}, {0x8D, 0x43, 0x0F}, 3, "equipped weapon"},
    // COMMANDER between the two names: as wide as the US picture (64), so its middle is under the one of "VS".
    {0x451B9E, {0x8D, 0x4B, 0xEA}, {0x8D, 0x4B, 0xE0}, 3, "commander"},
    // and the names 10 further apart: they began 36 from the middle, right beside the word.
    {0x451CA4, {0x83, 0xE8, 0x24}, {0x83, 0xE8, 0x2E}, 3, "commander, left name"},
    {0x451CAD, {0x83, 0xC0, 0x24}, {0x83, 0xC0, 0x2E}, 3, "commander, right name"},
    // Places on the map of the briefing in Musou Mode: the US pictures are 180 texels wide, not 144.
    {0x4797C2, {0x68, 0x90, 0x00, 0x00, 0x00}, {0x68, 0xB4, 0x00, 0x00, 0x00}, 5, "briefing place, texture"},
    {0x4797CD, {0x6A, 0x60}, {0x6A, 0x78}, 2, "briefing place, width"},
    {0x4797D5, {0x83, 0xC7, 0xD0}, {0x83, 0xC7, 0xC4}, 3, "briefing place, left"},
    // Names over heads show 24 units of a cell, everywhere else it is 23. Our cells (names.cpp) go on
    // after 23, so a slice of the letters stood there twice.
    {0x50A616, {0x88, 0x01, 0x00, 0x00}, {0x78, 0x01, 0x00, 0x00}, 4, "names over heads"},
    // Rank of an officer: the number goes closer to the word and leaves more room for the title of
    // the rank (disc_art.py makes the word that short).
    {0x5A6D6B, {0x8D, 0x46, 0x36}, {0x8D, 0x46, 0x24}, 3, "rank number"},
};

// The logo of the title: 219x304 at 146, 18, cut 390x540 out of its sheet. The picture of EnglishPatch\tools\title.py takes the
// whole sheet and is wide: 480x275 at 16, 56. (The last 4 of the 1024 rows are empty; the game counts in 1/16 up to 1023.)
const Patch kTitle[] = {
    {0x5BA9BA, {0xBE, 0x86, 0x01, 0x00, 0x00}, {0xBE, 0x00, 0x02, 0x00, 0x00}, 5, "title, texture width"},
    {0x5BA9BF, {0xBF, 0x1C, 0x02, 0x00, 0x00}, {0xBF, 0xFC, 0x03, 0x00, 0x00}, 5, "title, texture height"},
    {0x5BA9C4, {0xBB, 0x92, 0x00, 0x00, 0x00}, {0xBB, 0x10, 0x00, 0x00, 0x00}, 5, "title, left"},
    {0x5BA9C9, {0xBD, 0x12, 0x00, 0x00, 0x00}, {0xBD, 0x38, 0x00, 0x00, 0x00}, 5, "title, top"},
    {0x5BA9D2, {0xDB, 0x00, 0x00, 0x00}, {0xE0, 0x01, 0x00, 0x00}, 4, "title, width"},
    {0x5BA9DA, {0x30, 0x01, 0x00, 0x00}, {0x13, 0x01, 0x00, 0x00}, 4, "title, height"},
};

}  // namespace

void Install() {
  static bool done = false;
  if (done) return;
  done = true;
  if (strings::Active()) wide_labels::Enable();  // dw5english.dat comes with the English pictures
  for (const Patch& p : kPatches) {
    if (!hooks::Matches(p.at, p.old_bytes, p.size) || !hooks::Write(p.at, p.new_bytes, p.size)) LOG("labels: %s left alone", p.name);
  }
  if (!strings::Active()) return;
  for (const Patch& p : kTitle)
    if (!hooks::Matches(p.at, p.old_bytes, p.size)) {
      LOG("labels: %s left alone", p.name);
      return;  // all of them or none
    }
  for (const Patch& p : kTitle) hooks::Write(p.at, p.new_bytes, p.size);
}

}  // namespace dw5::labels
