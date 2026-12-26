#include "modes/empires.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/audio.h"
#include "core/discord.h"
#include "core/config.h"
#include "core/log.h"
#include "game/display.h"
#include "input/gamepad.h"

namespace dw5::empires {
namespace {

struct Files {
  std::wstring exe, data;  // data: the folder with the port's build, game, cache and logs folders
};

std::wstring Full(const std::wstring& path) {
  wchar_t out[1024];
  const DWORD n = GetFullPathNameW(path.c_str(), static_cast<DWORD>(std::size(out)), out, nullptr);
  return n && n < std::size(out) ? std::wstring(out, n) : std::wstring();
}

std::wstring Up(const std::wstring& path) {
  const size_t at = path.find_last_of(L'\\');
  return at == std::wstring::npos ? std::wstring() : path.substr(0, at);
}

bool Is(const std::wstring& path, bool folder) {
  const DWORD a = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !!(a & FILE_ATTRIBUTE_DIRECTORY) == folder;
}

bool Find(Files* f) {
  const std::wstring ini = config::DataDir() + L"dw5empires.ini";
  if (!Is(ini, false)) return false;
  const auto read = [&](const wchar_t* key) {
    wchar_t v[1024] = {};
    GetPrivateProfileStringW(L"empires", key, L"", v, static_cast<DWORD>(std::size(v)), ini.c_str());
    return std::wstring(v);
  };
  std::wstring folder = read(L"folder");
  const std::wstring exe = read(L"exe");
  if (folder.empty() || exe.empty() || _wcsicmp(read(L"status").c_str(), L"ready")) return false;
  std::replace(folder.begin(), folder.end(), L'/', L'\\');
  const bool absolute = folder.size() > 1 && (folder[1] == L':' || (folder[0] == L'\\' && folder[1] == L'\\'));
  f->exe = Full((absolute ? folder : config::DataDir() + folder) + L"\\" + exe);
  f->data = Up(Up(f->exe));
  return Is(f->exe, false) && Is(f->data + L"\\game\\files", true);
}

// The number of the display a window is on, as SDL counts them: the main one first, then the others in Windows' order.
int DisplayOf(HWND window) {
  struct Look {
    HMONITOR ours;
    int others = 1, found = 1;
  } look{MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY)};
  EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
    auto& l = *reinterpret_cast<Look*>(p);
    MONITORINFO i{sizeof(i)};
    if (!GetMonitorInfoW(m, &i)) return TRUE;
    const int n = i.dwFlags & MONITORINFOF_PRIMARY ? 1 : ++l.others;
    if (m == l.ours) l.found = n;
    return TRUE;
  }, reinterpret_cast<LPARAM>(&look));
  return look.found;
}

bool FillsDisplay(HWND window) {
  RECT r;
  MONITORINFO i{sizeof(i)};
  if (!GetWindowRect(window, &r) || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &i)) return true;
  return r.left <= i.rcMonitor.left && r.top <= i.rcMonitor.top && r.right >= i.rcMonitor.right && r.bottom >= i.rcMonitor.bottom;
}

std::wstring Command(const Files& f, HWND ours) {
  std::wstring c = L"\"" + f.exe + L"\"";
  const auto add = [&](const wchar_t* name, const std::wstring& value) { c += std::wstring(L" \"--") + name + L"=" + value + L"\""; };
  add(L"game_data_root", f.data + L"\\game\\files");
  add(L"user_data_root", f.data + L"\\user-data");
  add(L"config_root", f.data);
  add(L"log_file", f.data + L"\\logs\\runtime.log");
  add(L"cache_root", f.data + L"\\cache");
  add(L"gpu_plugin", L"xenos");
  if (config::DataDir() != config::GameDir())  // else it looks beside our program itself
    add(L"dw5_hd_folder", config::DataDir().substr(0, config::DataDir().size() - 1));
  add(L"monitor", std::to_wstring(DisplayOf(ours)));
  add(L"fullscreen", FillsDisplay(ours) ? L"true" : L"false");
  return c;
}

HWND WindowOf(DWORD process) {
  struct Look {
    DWORD process;
    HWND found;
  } look{process, nullptr};
  EnumWindows([](HWND h, LPARAM p) -> BOOL {
    auto& l = *reinterpret_cast<Look*>(p);
    DWORD of = 0;
    GetWindowThreadProcessId(h, &of);
    if (of != l.process || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    l.found = h;
    return FALSE;
  }, reinterpret_cast<LPARAM>(&look));
  return look.found;
}

// Our messages are still answered, or Windows takes the game for a program that hangs. False: the game is to end.
bool Answer(HANDLE until, DWORD ms) {
  MsgWaitForMultipleObjects(1, &until, FALSE, ms, QS_ALLINPUT);
  MSG m;
  while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
    if (m.message == WM_QUIT) {
      PostQuitMessage(static_cast<int>(m.wParam));
      return false;
    }
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  return true;
}

void ComeBack(HWND ours) {
  if (!IsWindow(ours)) return;
  if (!IsWindowVisible(ours)) ShowWindow(ours, SW_SHOW);
  if (IsIconic(ours)) ShowWindow(ours, SW_RESTORE);
  SetForegroundWindow(ours);
  if (GetForegroundWindow() == ours) return;
  // Windows lets only the program that had the last input come to the front. Empires passes that on when it ends by itself; after
  // a crash some other program may have it: joined with its input for a moment, the game may.
  const DWORD other = GetWindowThreadProcessId(GetForegroundWindow(), nullptr), self = GetCurrentThreadId();
  if (other && other != self && AttachThreadInput(self, other, TRUE)) {
    BringWindowToTop(ours);
    SetForegroundWindow(ours);
    AttachThreadInput(self, other, FALSE);
  }
}

// The graphics card and the memory belong to Empires while it is played. Nothing here is drawn then in any case.
void Rest(HWND ours, bool on) {
  const ULONGLONG began = GetTickCount64();
  gamepad::Rest(on);
  display::Rest(on);
  if (on) SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
  RECT r{};
  GetWindowRect(ours, &r);
  LOG("empires: the game %s, %llu ms, its window %s %ld %ld %ld %ld", on ? "rests" : "is awake", GetTickCount64() - began,
      IsWindowVisible(ours) ? "shown" : "hidden", r.left, r.top, r.right, r.bottom);
}

// Empires ends with this number when the player chose "Restart Empires now" (Empires/src/dw5_host.cpp).
constexpr DWORD kAgain = 0x44573552;

bool Once(HWND ours, bool* again, bool* resting) {
  Files f;
  if (!Find(&f)) {
    LOG("empires: not installed");
    return false;
  }
  // Says who started it and is to get the display back; the program offers "Return to Dynasty Warriors 5" then.
  SetEnvironmentVariableW(L"DW5_RETURN_TO", std::to_wstring(GetCurrentProcessId()).c_str());
  std::wstring command = Command(f, ours);
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  const BOOL started = CreateProcessW(f.exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, Up(f.exe).c_str(), &si, &pi);
  const DWORD error = GetLastError();
  SetEnvironmentVariableW(L"DW5_RETURN_TO", nullptr);
  if (!started) {
    LOG("empires: could not be started (%lu)", error);
    return false;
  }
  CloseHandle(pi.hThread);
  AllowSetForegroundWindow(pi.dwProcessId);
  LOG("empires: started, process %lu", pi.dwProcessId);
  const ULONGLONG began = GetTickCount64();
  bool shown = false, stay = true;
  while (stay && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
    audio::Hold(true);
    if (!shown && WindowOf(pi.dwProcessId)) {
      shown = true;
      ShowWindow(ours, SW_HIDE);  // not before: there is always something of the two on the screen
      LOG("empires: on the screen after %.1f s, the game is hidden", (GetTickCount64() - began) / 1000.);
      if (!*resting) Rest(ours, true);
      *resting = true;
    }
    stay = Answer(pi.hProcess, 100);
  }
  DWORD code = 0;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  *again = stay && code == kAgain;
  LOG("empires: ended after %.0f s (%08lX)%s", (GetTickCount64() - began) / 1000., code, !stay ? ", not waited for: the game is closing" : *again ? ", to be started again" : "");
  ComeBack(ours);  // before a new start too: the screen is not left to other windows
  return shown || code == 0;
}

bool RunFor(HWND ours) {
  bool ok, again, resting = false;
  do {
    again = false;
    ok = Once(ours, &again, &resting);
  } while (again);
  MSG m;
  const bool closing = PeekMessageW(&m, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE);
  if (resting && !closing) Rest(ours, false);  // after the window is back, black: the desktop is not seen meanwhile
  audio::Hold(false);
  return ok;
}

}  // namespace

bool Installed() {
  Files f;
  return Find(&f);
}

bool Run() {
  const HWND ours = *reinterpret_cast<HWND*>(0x690F98);  // as in core/window.cpp
  discord::InEmpires(true);
  const bool ran = RunFor(ours);
  discord::InEmpires(false);
  if (ran) return true;
  MessageBoxW(ours, L"Dynasty Warriors 5 Empires could not be started.\n\nIts files may have been moved or are incomplete: add Empires again "
              L"in the launcher.", L"Dynasty Warriors 5", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
  return false;
}

}  // namespace dw5::empires
