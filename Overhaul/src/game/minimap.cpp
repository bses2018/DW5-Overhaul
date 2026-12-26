// The closer view of the mini map (R2) is a disc cut out of the picture of the whole map: 240 texels for 80000 world
// units, 15 texels around the officer. 0x5009D0 packs the texture place of each corner into two 16-bit halves of one
// word. Left of the map the horizontal half is negative, and its sign bits run into the vertical one; above the map one
// corner is just below zero and its neighbour just above, which reads as 4095 and 1. Either way slices of the disc show
// strips from all over the map. The picture repeats, and its rim beyond 240 is empty: seen one whole picture further
// right and down, every place is positive and the disc runs on into the empty rim.
#include "game/minimap.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>

#include "core/hooks.h"
#include "game/site.h"

namespace dw5::minimap {
namespace {

const engine::Site kDisc{0x5009D0, "55 8B EC 83 E4 F0 83 EC 34 8B 0D D0 ED 6D 00 8B 45 08 8B 15 80 0F 7E 00", "minimap: disc"};
// The only two reads of the officer's place in there: x * 0.003 and (80000 - z) * 0.003.
const engine::Site kPlace{0x500A09, "D9 04 C5 E4 0F 7E 00 D8 0D BC B6 65 00 D9 5C 24 14 D9 05 F0 DB 65 00 D8 24 C5 E8 0F 7E 00 D8 0D BC B6 65 00", "minimap: place"};

struct Place {
  float x, z;
};
Place* g_places = reinterpret_cast<Place*>(0x7E0FE4);
constexpr float kPicture = 256 / 0.003f;  // one picture, in world units

DWORD g_drawn = 0;  // when the disc was last made

void(__cdecl* Disc_o)(int);
void __cdecl Hook_Disc(int player) {
  Place& p = g_places[player];
  const Place real = p;
  p = {real.x + kPicture, real.z - kPicture};
  Disc_o(player);
  p = real;
  g_drawn = std::max<DWORD>(1, GetTickCount());
}

}  // namespace

bool Round() { return g_drawn && GetTickCount() - g_drawn < 200; }

void Install() {
  if (engine::Check({&kDisc, &kPlace})) engine::Hook(kDisc, reinterpret_cast<void*>(&Hook_Disc), reinterpret_cast<void**>(&Disc_o));
}

}  // namespace dw5::minimap
