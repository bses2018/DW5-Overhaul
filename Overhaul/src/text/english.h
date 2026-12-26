#pragma once
#include <cstdint>
#include <string>

#include "gfx/atlas.h"
#include "gfx/prompts.h"

namespace dw5::text {

// Teaches the game's text code to draw English. Call once the game's own code is running.
void Install();
// Prepares the font and the sheets; false until the game has a Direct3D device.
bool FontReady();

// For screens whose Chinese does not go through that code. Sizes are in units of the
// 512x448 screen; `quad` is one 0x40-byte entry of the game's drawing lists.
float LabelWidth(const std::string& s, float char_w);
bool DrawLabel(void* quad, const std::string& s, int colour, int x, int y, int z, float char_w, int char_h);
void DrawIcon(void* quad, const atlas::Ref& sheet, const prompts::IconRect& icon, int x, int y, int z, int w, int h);

}  // namespace dw5::text
