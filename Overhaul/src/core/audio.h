#pragma once

#include <string>

namespace dw5::audio {

// Follows every DirectSound buffer of the game. From the game's first frame; does nothing without a sound card.
void Install();
void WatchStart();  // before the game opens its sound output: finds another one when that is taken
const std::string& OtherOutput();  // the name of that other one, or empty
bool Ready();  // Hold works
// While held, all playing sound stands still where it is; what the game starts meanwhile waits too.
void Hold(bool on);

}  // namespace dw5::audio
