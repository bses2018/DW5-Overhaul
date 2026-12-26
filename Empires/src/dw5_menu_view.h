// What the menu of Dynasty Warriors 5 Ultimate Definitive Edition looks like inside Empires. Only drawing: no window, no input.
//
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition.
// Part of a set of changes to DW5E-Recomp, and like it under the GNU General Public License, version 3.
#pragma once

#include <string>
#include <vector>

#include <imgui.h>

namespace dw5menu {

enum class Buttons { kKeyboard, kXbox, kPlayStation };

enum class Page { kMain, kSettings, kAsk };  // kAsk: really leave?

struct Row {  // a setting
  int id = -1, sheet = 0;  // which one; 0 picture, 1 distance and effects, 2 controls, camera and sound
  const char *group, *name, *help;
  std::vector<const char*> choices;  // none: not a setting but something to do
  int at = -1;           // the choice that is set; -1 none of them
  bool restart = false;  // takes effect at the next start
  bool waits = false;    // and has been changed since this one
};

struct View {
  bool from_dw5 = true;   // started from Dynasty Warriors 5, which waits behind it
  bool restart = false;   // kAsk: to start Empires again, not to leave it
  Page page = Page::kMain;
  int sheet = 0;          // which of the three pages of settings
  int at = 0;             // chosen entry, or row of the settings
  std::vector<Row> rows;  // of the settings
  int list = -1;          // the choice marked in the open list of the chosen row; -1: no list
  Buttons buttons = Buttons::kPlayStation;
  float age = 1;          // seconds since it opened
};
int Entries(const View& v);  // of this page
const char* EntryText(const View& v, int i);

// display: width and height in ImGui's units. density: pixels per unit.
void AddFonts(ImFontAtlas* atlas, float display_height, float density);
void Draw(ImDrawList* dl, ImVec2 display, const View& v);
int EntryUnder(ImVec2 display, const View& v, ImVec2 mouse);   // -1 none
int ChoiceUnder(ImVec2 display, const View& v, ImVec2 mouse);  // in the open list; -1 none

constexpr float kBannerSeconds = 10;
void DrawBanner(ImDrawList* dl, ImVec2 display, Buttons buttons, float age);

}  // namespace dw5menu
