#pragma once

// The battle under the overhaul menu. The game draws while it moves things on, so there is no
// "draw but stand still": the menu keeps the last picture on screen and holds the whole game.
namespace dw5::battle {

// A battle is being played: no pause screen, event scene or fade.
bool InProgress();
// From the first to the last frame of a battle: pause screens and event scenes included.
bool Running();
// Before (true) and after (false) the game is held: sound, rumble and clocks, with the
// game's own code for its window losing and regaining the focus.
void Hold(bool on);
// The window has become active meanwhile and the game has started its sound again.
bool Woken();

}  // namespace dw5::battle
