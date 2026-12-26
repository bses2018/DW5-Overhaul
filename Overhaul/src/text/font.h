#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "text/layout.h"

// Renders English with a Windows font, sized to the game's 24-unit character cell.
namespace dw5::font {

constexpr int kCell = 24;  // units per cell, as in the game's own font sheets

bool Init(const char* face, float size, int weight);  // size: em height in units
const text::Metrics& Widths();
// Draws s, `scale` times real pixels per unit, into a w x h ARGB block.
void Render(const std::string& s, uint32_t rgb, int w, int h, std::vector<uint32_t>* out);

}  // namespace dw5::font
