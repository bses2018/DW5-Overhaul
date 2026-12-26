// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#pragma once

#include <cstdint>

namespace rex::graphics::dw5 {

enum class Icon : uint8_t { kCross, kCircle, kSquare, kTriangle, kDpad, kDpadSides, kDpadUpDown, kL1, kL2, kR1, kR2, kTabL1, kTabR1, kSelect, kNone,
                            kPad, kPadLines };  // the last two fill their sheets: the picture on the page of the controls
// A PlayStation button, drawn over the middle of px (width x height, blue green red alpha). size: of the usual 28.
bool DrawIcon(uint32_t* px, int width, int height, Icon icon, float cx, float cy, float size);

}  // namespace rex::graphics::dw5
