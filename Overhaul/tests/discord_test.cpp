// Discord Rich Presence with a stand-in for Discord on a pipe of our own: nothing reaches the real Discord. No window, no game.
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "../src/core/discord.cpp"

std::atomic<bool> g_battle{false};
namespace dw5::battle {
bool Running() { return g_battle; }
}  // namespace dw5::battle
namespace dw5::log {
void Write(const char* f, ...) {
  va_list a;
  va_start(a, f);
  printf("     log: ");
  vprintf(f, a);
  printf("\n");
  va_end(a);
}
}  // namespace dw5::log
bool g_registered = false;
namespace dw5::settings {
void Register(Setting&) { g_registered = true; }
}  // namespace dw5::settings

using namespace dw5;
int g_bad = 0;
void Check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  g_bad += !ok;
}

struct Server {
  HANDLE pipe;
  explicit Server(int i) {
    pipe = CreateNamedPipeW((discord::g_pipe_name + std::to_wstring(i)).c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_NOWAIT, 1, 65536, 65536, 0, nullptr);
  }
  ~Server() { CloseHandle(pipe); }
  bool Meet(int ms) {
    for (const ULONGLONG t = GetTickCount64(); GetTickCount64() - t < static_cast<ULONGLONG>(ms); Sleep(10))
      if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) return true;
    return false;
  }
  bool Get(uint32_t* op, std::string* s, int ms) {
    std::string b;
    for (const ULONGLONG t = GetTickCount64(); GetTickCount64() - t < static_cast<ULONGLONG>(ms); Sleep(5)) {
      char c[4096];
      DWORD n = 0;
      const DWORD want = b.size() < 8 ? 8 - static_cast<DWORD>(b.size()) : *reinterpret_cast<const uint32_t*>(b.data() + 4) + 8 - static_cast<DWORD>(b.size());
      if (want && ReadFile(pipe, c, want, &n, nullptr)) b.append(c, n);
      if (b.size() >= 8 && b.size() == 8 + *reinterpret_cast<const uint32_t*>(b.data() + 4)) return *op = *reinterpret_cast<const uint32_t*>(b.data()), *s = b.substr(8), true;
    }
    return false;
  }
  void Put(uint32_t op, const std::string& s, size_t cut = 0) {
    std::string m(8, 0);
    const uint32_t h[2] = {op, static_cast<uint32_t>(s.size())};
    memcpy(m.data(), h, 8);
    m += s;
    DWORD n = 0;
    if (cut) WriteFile(pipe, m.data(), static_cast<DWORD>(cut), &n, nullptr), Sleep(300), WriteFile(pipe, m.data() + cut, static_cast<DWORD>(m.size() - cut), &n, nullptr);
    else WriteFile(pipe, m.data(), static_cast<DWORD>(m.size()), &n, nullptr);
  }
};
void Switch(bool on) {
  discord::g_on.value = on;
  const ULONGLONG t = GetTickCount64();
  discord::g_on.changed(discord::g_on);
  Check(GetTickCount64() - t < 50, on ? "switching on does not wait" : "switching off does not wait");
}

int main() {
  setvbuf(stdout, nullptr, _IONBF, 0);
  discord::g_pipe_name = L"\\\\.\\pipe\\dw5-test-ipc-";
  discord::g_retry = 300, discord::g_pause = 200;
  Check(!*discord::kApplicationId || std::string(discord::kApplicationId).find_first_not_of("0123456789") == std::string::npos, "the application id is empty or a number");
  discord::g_id = "";
  discord::Install();
  Check(!g_registered && !discord::g_started, "without an id: no row, no thread");
  discord::g_id = "123";
  discord::Install();
  Check(g_registered && !discord::g_started, "off at first: a row, but no thread");
  Switch(true);
  Sleep(500);  // nobody there
  uint32_t op = 9;
  std::string s;
  {
    Server d(3);
    Check(d.Meet(3000), "finds Discord later, on another number");
    Check(d.Get(&op, &s, 2000) && op == 0 && s == "{\"v\":1,\"client_id\":\"123\"}", "handshake");
    d.Put(1, "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\"}", 5);
    Check(d.Get(&op, &s, 3000) && op == 1 && s.find("\"details\":\"In the menus\"") != std::string::npos && s.find("\"start\":1") != std::string::npos, "in the menus, after an answer in two pieces");
    printf("     %s\n", s.c_str());
    char user[256] = {}, dir[MAX_PATH] = {};
    DWORD n = 256;
    GetUserNameA(user, &n);
    GetCurrentDirectoryA(MAX_PATH, dir);
    Check(s.find(user) == std::string::npos && s.find(dir) == std::string::npos && s.find('\\') == std::string::npos, "no names, no folders");
    d.Put(3, "ping");
    Check(d.Get(&op, &s, 3000) && op == 4 && s == "ping", "answers a ping");
    g_battle = true;
    Check(d.Get(&op, &s, 3000) && s.find("\"In battle\"") != std::string::npos, "in battle");
    Check(!d.Get(&op, &s, 1500), "silent while nothing changes");
    g_battle = false, discord::InEmpires(true);
    Check(d.Get(&op, &s, 3000) && s.find("\"Playing Empires\"") != std::string::npos, "in Empires");
    discord::InEmpires(false);
    Check(d.Get(&op, &s, 3000), "back again");
  }
  {
    Server d(0);
    Check(d.Meet(3000) && d.Get(&op, &s, 2000) && op == 0, "Discord was restarted: a new connection");
    d.Put(1, "{\"evt\":\"READY\"}");
    Check(d.Get(&op, &s, 3000) && op == 1, "and the presence again");
    Switch(false);
    Check(d.Get(&op, &s, 3000) && s.find("\"activity\":null") != std::string::npos, "switched off: taken away");
  }
  {
    Server d(0);
    Check(!d.Meet(1000), "off: no connection");
    Switch(true);
    Check(d.Meet(3000) && d.Get(&op, &s, 2000), "on again");
    std::string junk(8, '\xFF');
    DWORD n = 0;
    WriteFile(d.pipe, junk.data(), 8, &n, nullptr);
    Check(!d.Get(&op, &s, 700), "nonsense ends the connection");
  }
  {
    Server d(0);
    Check(d.Meet(3000) && d.Get(&op, &s, 2000), "connected, then Discord says nothing at all");
  }
  const ULONGLONG t = GetTickCount64();
  printf("%d wrong; now the end of the process while the thread runs\n", g_bad);
  (void)t;
  return g_bad;
}
