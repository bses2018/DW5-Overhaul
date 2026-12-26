// Drives the built dinput8.dll through DirectInput the way the game does, with no
// game and no physical pad: the presses come from dw5_input.txt (script_input.cpp).
//   pad_test <folder holding dinput8.dll>          run the checks
//   pad_test <folder holding dinput8.dll> watch 30 print a real pad's input for 30 s
#include <windows.h>
#include <dinput.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_failed = 0;
void Check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_failed;
}

struct Pads {
  std::vector<DIDEVICEINSTANCEA> list;
};
BOOL CALLBACK OnDevice(LPCDIDEVICEINSTANCEA d, LPVOID ref) {
  static_cast<Pads*>(ref)->list.push_back(*d);
  return DIENUM_CONTINUE;
}
BOOL CALLBACK OnObject(LPCDIDEVICEOBJECTINSTANCEA o, LPVOID ref) {
  auto* n = static_cast<int*>(ref);
  if (o->dwType & DIDFT_AXIS) ++n[0];
  if (o->dwType & DIDFT_BUTTON) ++n[1];
  if (o->dwType & DIDFT_POV) ++n[2];
  return DIENUM_CONTINUE;
}

// Everything seen on the pad while a script plays.
struct Seen {
  bool down[128] = {}, up[128] = {}, state[128] = {};
  bool pov[4] = {}, centred = false;
  LONG x_min = 0, x_max = 0, y_min = 0, y_max = 0, z_min = 0, z_max = 0, ry_max = 0;
};

Seen Play(const std::string& dir, IDirectInputDevice8A* pad, const char* script, int ms) {
  const std::string path = dir + "\\dw5_input.txt", tmp = path + ".tmp";
  if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
    std::fputs(script, f);
    std::fclose(f);
  }
  MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
  Seen s;
  const DWORD end = GetTickCount() + ms;
  while (static_cast<int>(end - GetTickCount()) > 0) {
    DIDEVICEOBJECTDATA ev[32];
    DWORD n = 32;
    pad->Poll();
    pad->GetDeviceData(sizeof(ev[0]), ev, &n, 0);
    for (DWORD i = 0; i < n; ++i) {
      const DWORD o = ev[i].dwOfs, v = ev[i].dwData;
      if (o >= DIJOFS_BUTTON0 && o < DIJOFS_BUTTON0 + 128) (v & 0x80 ? s.down : s.up)[o - DIJOFS_BUTTON0] = true;
      if (o == DIJOFS_POV(0)) {
        if (v == 0xFFFFFFFF) s.centred = true;
        else s.pov[(v / 9000) & 3] = true;
      }
    }
    DIJOYSTATE2 js;
    pad->GetDeviceState(sizeof(js), &js);
    for (int i = 0; i < 128; ++i) s.state[i] |= (js.rgbButtons[i] & 0x80) != 0;
    s.x_min = std::min(s.x_min, js.lX), s.x_max = std::max(s.x_max, js.lX);
    s.y_min = std::min(s.y_min, js.lY), s.y_max = std::max(s.y_max, js.lY);
    s.z_min = std::min(s.z_min, js.lZ), s.z_max = std::max(s.z_max, js.lZ);
    s.ry_max = std::max(s.ry_max, js.lRy);
    Sleep(4);
  }
  return s;
}

void Watch(IDirectInputDevice8A* pad, int seconds) {
  const DWORD end = GetTickCount() + seconds * 1000;
  DIJOYSTATE2 last = {};
  while (static_cast<int>(end - GetTickCount()) > 0) {
    DIJOYSTATE2 js;
    pad->GetDeviceState(sizeof(js), &js);
    if (std::memcmp(js.rgbButtons, last.rgbButtons, 32) || js.rgdwPOV[0] != last.rgdwPOV[0] ||
        labs(js.lX - last.lX) + labs(js.lY - last.lY) + labs(js.lZ - last.lZ) > 400) {
      std::printf("x %5ld y %5ld z %5ld rx %5ld ry %5ld pov %6ld  buttons", js.lX, js.lY, js.lZ, js.lRx, js.lRy,
                  static_cast<long>(js.rgdwPOV[0]));
      for (int i = 0; i < 32; ++i)
        if (js.rgbButtons[i]) std::printf(" %d", i);
      std::printf("\n");
      last = js;
    }
    Sleep(8);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return std::printf("usage: pad_test <folder holding dinput8.dll> [watch <seconds>]\n"), 2;
  const std::string dir = argv[1];
  HMODULE dll = LoadLibraryA((dir + "\\dinput8.dll").c_str());
  if (!dll) return std::printf("cannot load the DLL (%lu)\n", GetLastError()), 2;
  using Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
  auto create = reinterpret_cast<Create>(GetProcAddress(dll, "DirectInput8Create"));
  IDirectInput8A* di = nullptr;
  Check(create && SUCCEEDED(create(GetModuleHandleA(nullptr), 0x0800, IID_IDirectInput8A,
                                   reinterpret_cast<void**>(&di), nullptr)) && di, "DirectInput8Create");
  if (!di) return 1;

  Pads all, keyboards;
  di->EnumDevices(DI8DEVCLASS_GAMECTRL, OnDevice, &all, DIEDFL_ATTACHEDONLY);
  di->EnumDevices(DI8DEVCLASS_KEYBOARD, OnDevice, &keyboards, DIEDFL_ATTACHEDONLY);
  Check(all.list.size() >= 2, "at least two pads offered with none plugged in");
  if (all.list.empty()) return 1;
  Check(!std::strcmp(all.list[0].tszProductName, "XBOX 360 For Windows (Controller)"), "pad carries the name the game knows");
  Check(!keyboards.list.empty(), "keyboard still listed");
  IDirectInputDevice8A *kb = nullptr, *pad = nullptr;
  Check(SUCCEEDED(di->CreateDevice(GUID_SysKeyboard, &kb, nullptr)) && kb, "keyboard opens");
  Check(SUCCEEDED(di->CreateDevice(all.list[0].guidInstance, &pad, nullptr)) && pad, "pad opens");
  if (!pad) return 1;

  static DIOBJECTDATAFORMAT none[1] = {};
  const DIDATAFORMAT stock = {sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), DIDF_ABSAXIS, sizeof(DIJOYSTATE2), 0, none};
  DIDATAFORMAT odd = stock;
  odd.dwDataSize = 64;
  Check(SUCCEEDED(pad->SetDataFormat(&stock)), "stock joystick format accepted");
  Check(FAILED(pad->SetDataFormat(&odd)), "unknown format refused");
  DIPROPRANGE range = {{sizeof(DIPROPRANGE), sizeof(DIPROPHEADER), 0, DIPH_DEVICE}, -1000, 1000};
  Check(SUCCEEDED(pad->SetProperty(DIPROP_RANGE, &range.diph)), "axis range set");
  pad->Acquire();
  if (argc > 3 && !std::strcmp(argv[2], "watch")) {
    AllocConsole();
    Watch(pad, std::atoi(argv[3]));
    return 0;
  }

  int objects[3] = {};
  pad->EnumObjects(OnObject, objects, DIDFT_ALL);
  Check(objects[0] == 5 && objects[1] == 12 && objects[2] == 1, "5 axes, 12 buttons, 1 d-pad");

  Seen s = Play(dir, pad, "WAIT 10\n", 400);
  bool quiet = s.x_min == 0 && s.x_max == 0 && s.y_max == 0 && s.z_max == 0;
  for (bool b : s.down) quiet &= !b;
  Check(quiet, "centred and quiet with nothing pressed");

  s = Play(dir, pad, "A 80\nB 80\nX 80\nY 80\nLB 80\nRB 80\nBACK 80\nSTART 80\nLS 80\nRS 80\nLT 80\nRT 80\n", 2300);
  bool ok = true;
  for (int i = 0; i < 12; ++i) ok &= s.down[i] && s.up[i] && s.state[i];
  Check(ok, "all 12 buttons press and release, in events and in state");
  for (int i = 12; i < 128; ++i) ok &= !s.down[i] && !s.state[i];
  Check(ok, "no other button numbers appear");
  Check(s.z_max == 1000 && s.z_min == -1000, "triggers move the Z axis to both ends");

  s = Play(dir, pad, "UP 80\nRIGHT 80\nDOWN 80\nLEFT 80\n", 900);
  Check(s.pov[0] && s.pov[1] && s.pov[2] && s.pov[3] && s.centred, "d-pad gives all four directions and re-centres");
  const bool as_stick = GetPrivateProfileIntA("controller", "dpad_as_stick", 1, (dir + "\\dw5overhaul.ini").c_str()) != 0;
  const LONG end = as_stick ? 1000 : 0;
  Check(s.x_min == -end && s.x_max == end && s.y_min == -end && s.y_max == end,
        as_stick ? "d-pad also moves the stick, as set" : "d-pad leaves the stick alone, as set");

  s = Play(dir, pad, "STICK -1 0 80\nSTICK 1 0 80\nSTICK 0 -1 80\nSTICK 0 1 80\nRSTICK 0 1 80\n", 1000);
  Check(s.x_min == -1000 && s.x_max == 1000 && s.y_min == -1000 && s.y_max == 1000, "left stick reaches all four ends");
  Check(s.ry_max == 1000, "right stick down reaches the end");

  std::printf("%s\n", g_failed ? "FAILED" : "all checks passed");
  return g_failed ? 1 : 0;
}
