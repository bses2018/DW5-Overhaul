// Starting Empires and coming back from it, with this program itself as the stand-in. No window can be seen, none takes the focus.
#include <windows.h>

#include <cstdio>
#include <string>

HWND g_front = nullptr;
BOOL TakeFront(HWND h) { return g_front = h, TRUE; }
HWND Front() { return g_front; }
#define SetForegroundWindow TakeFront
#define GetForegroundWindow Front
#include "../src/modes/empires.cpp"
#undef SetForegroundWindow
#undef GetForegroundWindow

std::wstring g_dir;
int g_holds = 0;
bool g_held = false;
std::string g_log;
namespace dw5::log {
void Write(const char* f, ...) {
  char line[600];
  va_list a;
  va_start(a, f);
  vsnprintf(line, sizeof(line), f, a);
  va_end(a);
  printf("     log: %s\n", line);
  g_log += std::string(line) + "\n";
}
}  // namespace dw5::log
namespace dw5::config {
const std::wstring& GameDir() { return g_dir; }
const std::wstring& DataDir() { return g_dir; }
}  // namespace dw5::config
namespace dw5::audio {
void Hold(bool on) { g_held = on, g_holds += on; }
}  // namespace dw5::audio
namespace dw5::discord {
void InEmpires(bool) {}
}  // namespace dw5::discord
int g_rests = 0, g_wakes = 0;
bool g_pads_rest = false;
namespace dw5::display {
void Rest(bool on) { ++(on ? g_rests : g_wakes); }
}  // namespace dw5::display
namespace dw5::gamepad {
void Rest(bool on) { g_pads_rest = on; }
}  // namespace dw5::gamepad

using namespace dw5;
int g_bad = 0;
void Check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  g_bad += !ok;
}

HWND Window(bool shown) {  // see-through, one pixel, outside every display
  WNDCLASSW c{};
  c.lpfnWndProc = DefWindowProcW, c.hInstance = GetModuleHandleW(nullptr), c.lpszClassName = L"empires_test";
  RegisterClassW(&c);
  const HWND h = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"empires_test", L"", WS_POPUP, -30000, -30000, 1, 1,
                                 nullptr, nullptr, c.hInstance, nullptr);
  SetLayeredWindowAttributes(h, 0, 0, LWA_ALPHA);
  if (shown) ShowWindow(h, SW_SHOWNOACTIVATE);
  return h;
}

void WriteText(const std::wstring& path, const std::wstring& text) {
  FILE* f = _wfopen(path.c_str(), L"wb");
  fputwc(0xFEFF, f);
  fwrite(text.data(), 2, text.size(), f);
  fclose(f);
}

int Child(const std::wstring& how) {  // plays Empires
  wchar_t back[32] = {};
  GetEnvironmentVariableW(L"DW5_RETURN_TO", back, 32);
  const std::wstring line = GetCommandLineW();
  if (!_wtoi(back) || line.find(L"--fullscreen=") == line.npos || line.find(L"\\game\\files\"") == line.npos || line.find(L"--monitor=1") == line.npos)
    return 77;
  if (how == L"nothing") return 5;
  Sleep(300);
  Window(true);
  for (int i = 0; i < 60; ++i) {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    Sleep(10);
  }
  if (how == L"crash") TerminateProcess(GetCurrentProcess(), 0xC0000005);
  if (how == L"again") {  // asks for a new start twice, then ends as usual
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const std::wstring count = std::wstring(self) + L".again";
    FILE* f = _wfopen(count.c_str(), L"ab");
    fputc('x', f);
    const long n = ftell(f);
    fclose(f);
    if (n < 3) return static_cast<int>(empires::kAgain);
    DeleteFileW(count.c_str());
  }
  return 0;
}

int wmain(int, wchar_t** argv) {
  wchar_t how[32] = {};
  if (GetEnvironmentVariableW(L"EMPIRES_TEST", how, 32)) return Child(how);
  wchar_t self[MAX_PATH], temp[MAX_PATH];
  GetModuleFileNameW(nullptr, self, MAX_PATH);
  GetTempPathW(MAX_PATH, temp);
  g_dir = std::wstring(temp) + L"dw5 三国 test " + std::to_wstring(GetCurrentProcessId()) + L"\\";
  const std::wstring port = g_dir + L"Empires\\port";
  for (const auto& d : {g_dir, g_dir + L"Empires", port, port + L"\\build", port + L"\\game", port + L"\\game\\files"}) CreateDirectoryW(d.c_str(), nullptr);
  const std::wstring exe = port + L"\\build\\dw5e.exe", ini = g_dir + L"dw5empires.ini";
  CopyFileW(self, exe.c_str(), FALSE);
  const auto say = [&](const std::wstring& folder, const std::wstring& status, const std::wstring& name = L"port\\build\\dw5e.exe") {
    WriteText(ini, L"[empires]\r\nfolder=" + folder + L"\r\nexe=" + name + L"\r\nversion=test\r\nstatus=" + status + L"\r\n");
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, ini.c_str());
    return empires::Installed();
  };
  Check(!empires::Installed(), "no file, no Empires");
  Check(!say(L"Empires", L"installing"), "an unfinished installation does not count");
  Check(!say(L"Empires", L"ready", L"port\\build\\other.exe"), "nor one without its program");
  Check(!say(L"", L"ready"), "nor one without a folder");
  Check(say(g_dir + L"Empires", L"ready"), "found by its full path");
  Check(say(L"Empires", L"ready"), "found from the game folder, with Chinese letters and spaces in the path");

  const HWND ours = Window(true);
  const auto run = [&](const wchar_t* what) {
    SetEnvironmentVariableW(L"EMPIRES_TEST", what);
    g_holds = g_rests = g_wakes = 0, g_front = nullptr, g_log.clear();
    const bool ok = empires::RunFor(ours);
    SetEnvironmentVariableW(L"EMPIRES_TEST", nullptr);
    return ok;
  };
  const auto back = [&] { return !g_pads_rest && g_rests == g_wakes && IsWindowVisible(ours) && !g_held && g_holds && g_front == ours; };
  bool all = true;
  for (int i = 0; i < 10; ++i) all &= run(L"play") && back() && g_log.find("the game is hidden") != g_log.npos;
  Check(all, "there and back ten times: hidden, silent, back in front");
  Check(g_rests == 1, "the game rests meanwhile");
  const auto count = [&](const char* what) {
    int n = 0;
    for (size_t at = 0; (at = g_log.find(what, at)) != g_log.npos; ++at) ++n;
    return n;
  };
  Check(run(L"again") && back() && count("empires: started") == 3 && count("started again") == 2 && count("the game is hidden") == 3 && g_rests == 1,
        "started again as often as it asks for it, then back");
  Check(run(L"crash") && back() && g_log.find("C0000005") != g_log.npos, "back after a crash");
  Check(!run(L"nothing") && back() && !g_rests && g_log.find("00000005") != g_log.npos, "one that ends without a window is reported");
  wchar_t left[8];
  Check(!GetEnvironmentVariableW(L"DW5_RETURN_TO", left, 8), "nothing is left behind in our surroundings");
  // The game is told to end while Empires runs (the PC is shut down): not waited for.
  PostQuitMessage(3);
  const ULONGLONG t = GetTickCount64();
  run(L"play");
  MSG m;
  Check(GetTickCount64() - t < 400 && PeekMessageW(&m, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE) && m.wParam == 3, "an end of the game is passed on");
  Sleep(1300);
  DeleteFileW(exe.c_str()), DeleteFileW(ini.c_str());
  for (const auto& d : {port + L"\\game\\files", port + L"\\game", port + L"\\build", port, g_dir + L"Empires", g_dir}) RemoveDirectoryW(d.c_str());
  (void)argv;
  printf("%d failed\n", g_bad);
  return g_bad;
}
