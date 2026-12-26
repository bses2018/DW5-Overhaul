#pragma once

// The overhaul menu, drawn over the game with Dear ImGui and usable with a controller, the
// keyboard or the mouse. L3+R3 (both sticks clicked) or F10 opens and closes it. Its pages are
// built from settings::All(): a module that registers a setting needs nothing here.
namespace dw5::overlay {

void Install();  // before device::Install
bool IsOpen();
// A short message in the corner for a few seconds.
void Toast(const char* fmt, ...);

}  // namespace dw5::overlay
