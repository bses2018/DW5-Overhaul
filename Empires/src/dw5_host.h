// The menu inside Empires: opening it, its choices, and the way back to Dynasty Warriors 5.
//
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition.
// Part of a set of changes to DW5E-Recomp, and like it under the GNU General Public License, version 3.
#pragma once

#include <functional>

struct ImFontAtlas;
namespace rex::input {
class InputSystem;
}
namespace rex::ui {
class ImGuiDrawer;
class Window;
class WindowedAppContext;
}  // namespace rex::ui

void Dw5AddFonts(ImFontAtlas* atlas);
// On the UI thread, once the window can be drawn on.
void Dw5CreateMenu(rex::ui::WindowedAppContext& context, rex::ui::Window* window, rex::ui::ImGuiDrawer* drawer);
// Once the controllers work: listens for both sticks being clicked.
void Dw5WatchPads(rex::input::InputSystem* input);
void Dw5DestroyMenu();
