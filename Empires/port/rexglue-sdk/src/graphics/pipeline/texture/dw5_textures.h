// What Dynasty Warriors 5 Ultimate Definitive Edition does with the textures of Empires.
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#pragma once

#include <cstdint>
#include <functional>

namespace rex::graphics::dw5 {

struct Seen {
  uint32_t width, height, format, tiled, endian, row_bytes, size, address;  // as in the fetch constant; row_bytes: a row of blocks
};
// Every 2D texture passes here before its base level is loaded. The data is the game's and may be painted over:
// true then, and what was uploaded of it before is out of date.
bool OnTexture(const Seen& t, uint8_t* data);
// Once a frame: other buttons when the player changes the controller. changed(address, size): as true above.
void OnFrame(const std::function<void(uint32_t, uint32_t)>& changed);

}  // namespace rex::graphics::dw5
