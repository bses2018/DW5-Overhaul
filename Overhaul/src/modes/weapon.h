#pragma once

#include <cstdint>

namespace dw5::modes::weapon {

// The setting for the first weapon in Destiny Mode, and its place in the code.
void Install();
// The kind of weapon (the number of the officer who carries it; 48 the broadsword, 49 the rapier) behind a line of the
// setting, or -1 for the one picked in the game.
int KindOf(int line);
// The kind a promotion brings: the officer's own if wanted, else the commander's. The three plain weapons have no better grades.
int KindAtPromotion(int commanders, int own, bool wanted);
// Puts the weapon into the record of a new officer, as if they had found it and taken it up.
void Give(uint8_t* record, int kind);

}  // namespace dw5::modes::weapon
