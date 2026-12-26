#pragma once
#include <dinput.h>

#include <cstdint>

// Keeps input from the game while the overhaul menu is open. The virtual pads ask Blocked();
// real devices (keyboard, mouse) are wrapped by Filter.
namespace dw5::input {

bool Blocked();
// Goes up each time the menu closes. A device that sees a new number hides whatever is still
// held down, so the button that closed the menu does nothing in the game.
uint32_t BlockEpoch();
void SetBlocked(bool blocked);

enum class DeviceKind { kKeyboard, kMouse, kPad };
// Takes over the reference to real.
IDirectInputDevice8A* Filter(IDirectInputDevice8A* real, DeviceKind kind);

}  // namespace dw5::input
