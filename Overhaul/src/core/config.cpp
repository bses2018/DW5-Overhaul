#include "core/config.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "core/log.h"

namespace dw5::config {
namespace {

Settings g_settings;

const char kDefaultIni[] =
    "; DW5 Special controller settings. Delete this file to get the defaults back.\r\n"
    "[controller]\r\n"
    "; 0 = leave controllers to Windows' own DirectInput\r\n"
    "enabled=1\r\n"
    "; The name the game sees. It has built-in button layouts for certain names only.\r\n"
    "device_name=XBOX 360 For Windows (Controller)\r\n"
    "; 0 to 0.9\r\n"
    "stick_deadzone=0.15\r\n"
    "rumble=1\r\n"
    "; 1 = the d-pad also acts as the left stick (the game itself ignores a d-pad)\r\n"
    "dpad_as_stick=1\r\n"
    "; Menus: 1 = A/Cross confirms and B/Circle goes back, 0 = the other way round\r\n"
    "cross_confirm=1\r\n"
    "; Icons in the key hints: auto, keyboard, xbox, playstation or nintendo\r\n"
    "prompts=auto\r\n"
    "; 1 = triggers also move the shared Z axis, like the Xbox 360 driver\r\n"
    "trigger_axis=1\r\n"
    "\r\n"
    "; Button number the game sees for each button, 0 to 31 (-1 = none)\r\n"
    "[buttons]\r\n"
    "A=0\r\nB=1\r\nX=2\r\nY=3\r\nLB=4\r\nRB=5\r\nBACK=6\r\nSTART=7\r\nLS=8\r\nRS=9\r\nLT=10\r\nRT=11\r\n"
    "\r\n"
    "[window]\r\n"
    "; 1 = the game waits while another window is in front (on its own it only goes silent)\r\n"
    "pause_in_background=1\r\n"
    "\r\n"
    "[text]\r\n"
    "; 1 = draw English letters, which the game itself leaves blank\r\n"
    "english=1\r\n"
    "font=Segoe UI Semibold\r\n"
    "; 12 to 24 (a Chinese character is 24)\r\n"
    "font_size=20\r\n"
    "font_weight=600\r\n"
    "; 1 = list drawn text in dw5overhaul.log (for testing)\r\n"
    "log=0\r\n"
    "\r\n"
    "; The menu in the game: L3+R3 (click both sticks) or F10\r\n"
    "[menu]\r\n"
    "; 0 = window in the centre, 1 = bar on the left, 2 = bar on the right\r\n"
    "position=2\r\n"
    "; 1 = the battle stands still while the menu is open\r\n"
    "pause=0\r\n"
    "; 1 = a banner tells at the start of the game how to open the menu\r\n"
    "banner=1\r\n";

std::string Text(const std::string& ini, const char* section, const char* key, const char* def) {
  char buf[MAX_PATH];
  GetPrivateProfileStringA(section, key, def, buf, sizeof(buf), ini.c_str());
  return buf;
}

int Int(const std::string& ini, const char* section, const char* key, int def) {
  const std::string s = Text(ini, section, key, "");
  return s.empty() ? def : std::atoi(s.c_str());
}

}  // namespace

const std::wstring& GameDir() {
  static const std::wstring dir = [] {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&GameDir), &self);
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring p = path;
    return p.substr(0, p.find_last_of(L'\\') + 1);
  }();
  return dir;
}

const std::wstring& DataDir() {
  static const std::wstring dir = [] {
    const std::wstring ours = GameDir() + L"dw5ude\\";
    return GetFileAttributesW((ours + L"dw5english.dat").c_str()) == INVALID_FILE_ATTRIBUTES ? GameDir() : ours;
  }();
  return dir;
}

const Settings& Get() { return g_settings; }
Settings& Edit() { return g_settings; }

// The profile functions' ANSI versions keep the device name in the game's own encoding; the
// short path keeps a folder with characters outside the ANSI code page readable.
const std::string& IniPath() {
  static const std::string path = [] {
    const std::wstring wpath = DataDir() + L"dw5overhaul.ini";
    wchar_t shortpath[MAX_PATH] = {};
    if (!GetShortPathNameW(wpath.c_str(), shortpath, MAX_PATH)) wcscpy_s(shortpath, wpath.c_str());
    char apath[MAX_PATH] = {};
    WideCharToMultiByte(CP_ACP, 0, shortpath, -1, apath, MAX_PATH, nullptr, nullptr);
    return std::string(apath);
  }();
  return path;
}

void Load() {
  const std::wstring wpath = DataDir() + L"dw5overhaul.ini";
  if (GetFileAttributesW(wpath.c_str()) == INVALID_FILE_ATTRIBUTES) {
    if (FILE* f = _wfopen(wpath.c_str(), L"wb")) {
      std::fwrite(kDefaultIni, 1, sizeof(kDefaultIni) - 1, f);
      std::fclose(f);
    }
    return;  // the defaults are already in g_settings
  }
  const std::string& ini = IniPath();

  const Settings d;
  Settings s;
  s.enabled = Int(ini, "controller", "enabled", d.enabled) != 0;
  s.device_name = Text(ini, "controller", "device_name", d.device_name.c_str());
  if (s.device_name.empty()) s.device_name = d.device_name;
  s.stick_deadzone = std::clamp(static_cast<float>(std::atof(Text(ini, "controller", "stick_deadzone", "0.15").c_str())), 0.f, 0.9f);
  s.rumble = Int(ini, "controller", "rumble", d.rumble) != 0;
  s.dpad_as_stick = Int(ini, "controller", "dpad_as_stick", d.dpad_as_stick) != 0;
  s.cross_confirm = Int(ini, "controller", "cross_confirm", d.cross_confirm) != 0;
  s.prompts = Text(ini, "controller", "prompts", d.prompts.c_str());
  s.trigger_axis = Int(ini, "controller", "trigger_axis", d.trigger_axis) != 0;
  static const char* const kKeys[kButtonKeys] = {"A", "B", "X", "Y", "LB", "RB", "BACK", "START", "LS", "RS", "LT", "RT"};
  for (int i = 0; i < kButtonKeys; ++i) s.button[i] = std::clamp(Int(ini, "buttons", kKeys[i], d.button[i]), -1, 31);
  s.pause_in_background = Int(ini, "window", "pause_in_background", d.pause_in_background) != 0;
  s.english_text = Int(ini, "text", "english", d.english_text) != 0;
  s.font = Text(ini, "text", "font", d.font.c_str());
  s.font_size = std::clamp(static_cast<float>(std::atof(Text(ini, "text", "font_size", "20").c_str())), 12.f, 24.f);
  s.font_weight = std::clamp(Int(ini, "text", "font_weight", d.font_weight), 100, 900);
  s.log_text = Int(ini, "text", "log", d.log_text) != 0;
  g_settings = s;
}

}  // namespace dw5::config
