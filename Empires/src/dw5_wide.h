// Battles over the whole of a display that is not 16:9. Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition.
// GNU General Public License, version 3.
#pragma once
#include <cstdint>

struct PPCContext;

namespace dw5wide {

void Window(int width, int height);  // the window's inside, in pixels
void Battlefield();                  // it is drawn in this picture
void Step();                         // the battle goes on, and is not halted by a menu

// How much more the picture shows than one of 16:9: to the side, up and down. 1 and 1 outside of battles.
struct Shape {
  float x = 1, y = 1;
};
Shape Now();
extern bool g_view;  // the matrices of a battle's view are being worked out

}  // namespace dw5wide
