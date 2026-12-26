#pragma once

namespace dw5::window {

// Once per frame, from the game's own input poll: gives the window its English title and,
// when another window is in front, holds the game until it is active again.
void Frame();
// While the DLL loads, before the game makes its window: the window starts black, not grey.
void AtLoad();

}  // namespace dw5::window
