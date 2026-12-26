#include "core/discord.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#include "core/log.h"
#include "core/settings.h"
#include "menu/battle.h"

namespace dw5::discord {
namespace {

// The number of our own application at discord.com/developers ("Application ID" on its first page). Its name there is the
// name that Discord shows. Empty: no presence, no row in the menus. Launcher\tools\gen_settings.py reads this line too.
constexpr const char* kApplicationId = "";

const char* g_id = kApplicationId;                          // the test has its own
const wchar_t* g_pipe_name = L"\\\\.\\pipe\\discord-ipc-";  // and 0 to 9; the first that answers
DWORD g_retry = 15000, g_pause = 4000;                      // ms: between attempts; between two messages (Discord takes 5 in 20 s)
constexpr DWORD kPatience = 2000;                           // ms for one message

HANDLE g_wake = nullptr;
std::atomic<bool> g_started{false}, g_empires{false};

void Changed(const settings::Setting&);
settings::Setting g_on{settings::Page::kGameplay, "Discord", "rich_presence", "Discord Rich Presence",
                       "Your friends on Discord see that you are playing, for how long, and whether you are in a battle. "
                       "Nothing else is sent, and only to the Discord program on this PC.",
                       settings::Type::kToggle, 0, 0, 1, 1, nullptr, false, &Changed};

enum Op : uint32_t { kHandshake, kFrame, kClose, kPing, kPong };

class Pipe {
 public:
  ~Pipe() { Close(); }
  bool Open() {
    event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    for (int i = 0; i < 10 && pipe_ == INVALID_HANDLE_VALUE; ++i)  // the server may ask who we are, not act as us
      pipe_ = CreateFileW((g_pipe_name + std::to_wstring(i)).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                          FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    return pipe_ != INVALID_HANDLE_VALUE && event_;
  }
  void Close() {
    if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_), pipe_ = INVALID_HANDLE_VALUE;
    if (event_) CloseHandle(event_), event_ = nullptr;
    in_.clear();
  }
  bool Send(uint32_t op, const std::string& text) {
    std::string m(8, 0);
    const uint32_t head[2] = {op, static_cast<uint32_t>(text.size())};
    std::memcpy(m.data(), head, 8);
    m += text;
    return Move(true, m.data(), static_cast<DWORD>(m.size()));
  }
  // The next whole message, if one is there. False: the connection is gone or makes no sense.
  bool Take(bool* any, uint32_t* op, std::string* text) {
    *any = false;
    DWORD n = 0;
    if (!PeekNamedPipe(pipe_, nullptr, 0, nullptr, &n, nullptr)) return false;
    if (n) {
      const size_t had = in_.size();
      n = std::min<DWORD>(n, 65536);
      in_.resize(had + n);
      if (!Move(false, in_.data() + had, n)) return false;
    }
    if (in_.size() < 8) return true;
    uint32_t head[2];
    std::memcpy(head, in_.data(), 8);
    if (head[1] > 65536) return false;
    if (in_.size() < 8 + head[1]) return true;
    *any = true, *op = head[0], *text = in_.substr(8, head[1]);
    in_.erase(0, 8 + head[1]);
    return true;
  }

 private:
  bool Move(bool write, char* data, DWORD size) {
    OVERLAPPED o{};
    o.hEvent = event_;
    ResetEvent(event_);
    DWORD n = 0;
    const BOOL now = write ? WriteFile(pipe_, data, size, nullptr, &o) : ReadFile(pipe_, data, size, nullptr, &o);
    if (!now && GetLastError() != ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(event_, kPatience) != WAIT_OBJECT_0) CancelIoEx(pipe_, &o);
    return GetOverlappedResult(pipe_, &o, &n, TRUE) && n == size;  // done or cancelled by now: this does not wait
  }
  HANDLE pipe_ = INVALID_HANDLE_VALUE, event_ = nullptr;
  std::string in_;
};

long long StartTime() {  // of the game, in seconds since 1970
  FILETIME made, a, b, c;
  if (!GetProcessTimes(GetCurrentProcess(), &made, &a, &b, &c)) GetSystemTimeAsFileTime(&made);
  return static_cast<long long>(((static_cast<uint64_t>(made.dwHighDateTime) << 32) | made.dwLowDateTime) / 10000000 - 11644473600ull);
}

// details: null takes the presence away.
std::string Activity(const char* details) {
  static long long nonce = 0;
  std::string s = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(GetCurrentProcessId()) + ",\"activity\":";
  if (details) s += "{\"details\":\"" + std::string(details) + "\",\"timestamps\":{\"start\":" + std::to_string(StartTime()) + "}}";
  else s += "null";
  return s + "},\"nonce\":\"" + std::to_string(++nonce) + "\"}";
}

const char* Doing() { return g_empires ? "Playing Empires" : battle::Running() ? "In battle" : "In the menus"; }

// One connection, from the handshake until it ends or the setting is switched off. Returns whether Discord took part.
bool Talk() {
  Pipe pipe;
  if (!pipe.Open() || !pipe.Send(kHandshake, "{\"v\":1,\"client_id\":\"" + std::string(g_id) + "\"}")) return false;
  const char* shown = nullptr;
  bool ready = false;
  ULONGLONG sent = 0;
  const ULONGLONG began = GetTickCount64();
  while (g_on.On()) {
    bool any = true;
    uint32_t op = 0;
    std::string text;
    while (any) {
      if (!pipe.Take(&any, &op, &text)) return ready;
      if (!any) break;
      if (op == kClose) {
        LOG("discord: closed by Discord: %.200s", text.c_str());
        return ready;
      }
      if (op == kPing && !pipe.Send(kPong, text)) return ready;
      if (op == kFrame && !ready && text.find("\"READY\"") != std::string::npos) {
        ready = true;
        LOG("discord: connected");
      } else if (op == kFrame && text.find("\"evt\":\"ERROR\"") != std::string::npos) {
        LOG("discord: refused: %.200s", text.c_str());
      }
    }
    const ULONGLONG now = GetTickCount64();
    if (!ready && now - began > 10000) return false;
    const char* doing = Doing();
    if (ready && doing != shown && (!sent || now - sent >= g_pause)) {
      if (!pipe.Send(kFrame, Activity(doing))) return ready;
      shown = doing, sent = now;
    }
    WaitForSingleObject(g_wake, ready ? 1000 : 100);
  }
  if (shown) pipe.Send(kFrame, Activity(nullptr)), Sleep(100);  // time to read it before the pipe closes
  return ready;
}

DWORD WINAPI Thread(void*) {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  bool told = false;
  for (;;) {
    if (!g_on.On()) {
      told = false;
      WaitForSingleObject(g_wake, INFINITE);
      continue;
    }
    const bool met = Talk();
    if (!g_on.On()) continue;
    if (!met && !told) LOG("discord: Discord does not answer, trying again now and then");
    told = !met;
    WaitForSingleObject(g_wake, g_retry);
  }
}

void Start() {
  if (g_started.exchange(true)) return;
  // The thread stays until the process ends, so the DLL has to as well. At the end Windows stops the thread and closes the
  // pipe, and Discord takes the presence away by itself.
  HMODULE self = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&Thread), &self);
  g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  const HANDLE t = g_wake ? CreateThread(nullptr, 0, &Thread, nullptr, 0, nullptr) : nullptr;
  if (t) CloseHandle(t);
  else LOG("discord: no thread (%lu)", GetLastError());
}

void Changed(const settings::Setting&) {
  if (g_on.On()) Start();
  if (g_wake) SetEvent(g_wake);
}

}  // namespace

void Install() {
  if (!*g_id) return;
  settings::Register(g_on);
  if (g_on.On()) Start();
}

void InEmpires(bool on) { g_empires = on; }

}  // namespace dw5::discord
