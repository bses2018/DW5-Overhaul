#pragma once
#include <string>

// Looking into the running game from a script (dw5_input.txt, see input\script_input.cpp):
//   SET Section key value   change a setting as the menu does
//   SHOT name               the finished picture, to <game>\shots\name.bmp, whatever is in front of the window
//   DUMP name               every piece the 2D layer draws in one frame, to <game>\shots\name.txt
//   LEVELS name             how much of an HDR picture is brighter than white (log), and its values to shots\name.half
//   OUTPUT                  the light the HDR output shows in the middle of the screen (log)
//   POKE address hex..      bytes in the game's memory
namespace dw5::probe {

void Install();
bool Command(const std::string& line);  // script thread; false: not one of these

extern bool g_output_wanted;  // the HDR output is to log what it shows in the middle
extern bool g_dumping;  // game thread
void Line(const char* format, ...);  // into the dump

}  // namespace dw5::probe
