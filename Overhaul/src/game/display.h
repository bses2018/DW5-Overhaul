#pragma once

// Picture size, shape and field of view, and the HUD in proportion.
namespace dw5::display {
void AtLoad();  // DPI awareness, before the first window
void Install();
void Reset();    // the game's complete device reset, between two frames; after changes that need one
// While another program has the screen and this one draws nothing: all pictures of the screen are made small, or as they were again.
// The window is left as it is. On the thread of the device only; does nothing when it is so already.
void Rest(bool on);
bool Resting();
int HudWidth();  // width of the pixels the 2D layer's positions are counted in
}  // namespace dw5::display
