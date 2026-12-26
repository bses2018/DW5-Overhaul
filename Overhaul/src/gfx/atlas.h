#pragma once
#include <cstdint>

// Our own text sheets, added to the game's texture table with the function its movie
// player uses for textures that do not come from its data files. No Direct3D hooks.
namespace dw5::atlas {

// Pages 0 to kPages-1 hold text; then the button icons and the officer names.
constexpr int kPages = 4;
constexpr int kIconPage = kPages, kNamePage = kPages + 1;
constexpr int kUnits = 1024;                 // text sheet size in the game's texel units
constexpr int kScale = 2;                    // real pixels per unit
constexpr int kLog2Units = 10;

struct Ref {  // the texture reference the game stores in its drawing lists
  uint32_t lo = 0, hi = 0;
};
// Creates one sheet of 2^log2w x 2^log2h units; false if that is not possible (yet).
bool Create(int page, int log2w, int log2h, int scale, Ref* ref);
// Copies ARGB pixels into a page (real pixel coordinates).
void Write(int page, int x, int y, int w, int h, const uint32_t* argb);

}  // namespace dw5::atlas
