#pragma once

namespace dw5::empires {

// Dynasty Warriors 5 Empires is a program of its own (the player's Xbox 360 disc, made into a PC program). Whoever installs
// it leaves dw5empires.ini in the game folder:
//   [empires]
//   folder=   where it is, absolute or from the game folder
//   exe=      the program, from that folder
//   status=   ready, written last
bool Installed();  // looked up anew each time: it can be added while the game runs

// Starts it on the game's display and waits until it has ended, with the game hidden and silent. For the game's thread,
// between two screens. False: it could not be started.
bool Run();

}  // namespace dw5::empires
