#pragma once

// Changes that need the device or the window made anew, carried out between two frames.
//
// A setting's `changed` may run inside the game's Present, where the device must not be reset.
// It hands its work over here; it is done once the player has stopped changing things for a moment.
namespace dw5::live {

void Install();
void Later(void (*work)());  // each function runs once, however often it was asked for
bool Due();                  // work is waiting to be done now: whoever holds the game has to let it go

}  // namespace dw5::live
