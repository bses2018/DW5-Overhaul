#pragma once
#include <cstdint>

#include "gfx/atlas.h"

// Button icons for the key hints ("Enter: confirm, Esc: back"), which the game draws
// from its UI sheet with keyboard caps only.
namespace dw5::prompts {

// The game's icon letters: A Enter, B Esc, C Tab, D Backspace, E all arrows, F left/right,
// G up/down, H End, I Home, J PgDn, K PgUp, L Space, M Tab.
constexpr int kIcons = 13;
struct IconRect {
  uint16_t u, v, w, h;
};
const IconRect& Rect(int icon);

// The icons in use: the prompts setting, or with "auto" whatever the player used last.
enum class Style { None = -1, Keyboard, Xbox, PlayStation, Nintendo };
Style Current();
void KeyboardUsed();  // a key was pressed
// After a change of cross_confirm: the buttons of the game's menus, and the icons.
void ApplyConfirm();

// Sends the game's own hint code to our icon sheet and swaps the confirm and back buttons.
void Install();
// The icon sheet; false if it cannot be made (yet).
bool Sheet(atlas::Ref* ref);

}  // namespace dw5::prompts
