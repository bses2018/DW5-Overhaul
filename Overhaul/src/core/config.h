#pragma once
#include <string>

namespace dw5::config {

// Indexes into Settings::button. The order is the 360 driver's button order.
enum ButtonKey { kKeyA, kKeyB, kKeyX, kKeyY, kKeyLB, kKeyRB, kKeyBack, kKeyStart, kKeyLS, kKeyRS, kKeyLT, kKeyRT, kButtonKeys };

struct Settings {
  bool enabled = true;                                          // 0 = leave controllers to plain DirectInput
  std::string device_name = "XBOX 360 For Windows (Controller)";  // must match a name the game knows
  float stick_deadzone = 0.15f;
  bool rumble = true;
  bool dpad_as_stick = true;   // also report the d-pad as the left stick (the game never reads a d-pad)
  bool cross_confirm = true;   // menus: A/Cross confirms and B/Circle goes back
  std::string prompts = "auto";  // key hints: auto, keyboard, xbox, playstation, nintendo
  bool trigger_axis = true;    // triggers on the shared Z axis, as the 360 driver does
  std::string font = "Segoe UI Semibold";  // English text
  float font_size = 20;                    // em height; a Chinese character is 24
  int font_weight = 600;
  bool english_text = true, log_text = false;
  bool pause_in_background = true;  // hold the game while another window is in front
  int button[kButtonKeys] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};  // number each button reports as (-1 = none)
};

// Folder this DLL is in (the game folder), with trailing backslash.
const std::wstring& GameDir();
// Where everything of ours is: dw5ude in the game folder, as the launcher installs it, or the game folder itself.
const std::wstring& DataDir();
// dw5overhaul.ini in DataDir as a short ANSI path, for the profile functions (the file must exist).
const std::string& IniPath();
// Reads dw5overhaul.ini, writing one with the defaults if there is none.
void Load();
const Settings& Get();
Settings& Edit();  // for the in-game menu (game thread); Load has read the ini by then

}  // namespace dw5::config
