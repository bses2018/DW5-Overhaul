// DW5 Special overhaul entry point (built as dinput8.dll).
#include <windows.h>

#include "core/config.h"
#include "core/log.h"
#include "core/window.h"
#include "game/engine.h"
#include "input/gamepad.h"

extern "C" BOOL WINAPI _DllMainCRTStartup(HINSTANCE, DWORD, LPVOID);

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
  switch (reason) {
    case DLL_PROCESS_ATTACH: {
      DisableThreadLibraryCalls(inst);
      dw5::log::Init((dw5::config::DataDir() + L"dw5overhaul.log").c_str());
      char exe[MAX_PATH] = {};
      GetModuleFileNameA(nullptr, exe, MAX_PATH);
      const char* name = strrchr(exe, '\\');
      LOG("DW5 Special overhaul %s %s in %s", __DATE__, __TIME__, name ? name + 1 : exe);
      dw5::config::Load();
      dw5::engine::AtLoad();
      dw5::window::AtLoad();
      const auto& c = dw5::config::Get();
      LOG("config: controllers %s, name '%s', deadzone %.2f", c.enabled ? "on" : "off", c.device_name.c_str(),
          c.stick_deadzone);
      break;
    }
    default:
      break;
  }
  return TRUE;
}

// The DLL's real entry point (/ENTRY in CMakeLists.txt). At process exit the run-time library would destroy our static
// objects. By then Windows has ended all other threads, and letting go of a Direct3D object waits forever for one of
// the graphics driver's: the game's window closed and the process stayed. Nothing has to be tidied up, log and settings
// are written at once, so the run-time library is not told.
extern "C" BOOL WINAPI DllEntry(HINSTANCE inst, DWORD reason, LPVOID reserved) {
  if (reason == DLL_PROCESS_DETACH && reserved) {
    dw5::gamepad::Abandon();  // once SDL runs the DLL is pinned
    return TRUE;
  }
  return _DllMainCRTStartup(inst, reason, reserved);
}
