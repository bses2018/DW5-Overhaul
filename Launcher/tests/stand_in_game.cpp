// Takes the place of the game in the tests of --play: writes how it was started next to itself, waits, ends. Shows nothing.
#include <windows.h>

#include <cstdlib>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  wchar_t me[MAX_PATH] = {}, dir[MAX_PATH] = {}, ms[16] = {}, level[32] = {};
  GetModuleFileNameW(nullptr, me, MAX_PATH);
  GetCurrentDirectoryW(MAX_PATH, dir);
  GetEnvironmentVariableW(L"DW5_STAND_IN_MS", ms, 16);
  GetEnvironmentVariableW(L"SAFEDISCSHIM_LOGLEVEL", level, 32);
  const std::wstring text = std::wstring(dir) + L"|" + level, to = std::wstring(me) + L".started";
  const HANDLE h = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  DWORD n = 0;
  WriteFile(h, text.data(), static_cast<DWORD>(text.size() * 2), &n, nullptr);
  CloseHandle(h);
  Sleep(static_cast<DWORD>(_wtoi(ms)));
  return 0;
}
