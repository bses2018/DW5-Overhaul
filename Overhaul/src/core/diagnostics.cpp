#include "core/diagnostics.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

#include "core/log.h"
#include "core/settings.h"
#include "gfx/device.h"

namespace dw5::diagnostics {
namespace {

settings::Setting g_faults{settings::Page::kGameplay, "Diagnostics", "fault_log", "Crash log",
                           "Writes the address, registers and call stack of a crash to dw5overhaul.log. The game itself behaves "
                           "the same. Applies at once.",
                           settings::Type::kToggle, 0, 0, 1, 1};
settings::Setting g_frames{settings::Page::kGameplay, "Diagnostics", "frame_log", "Frame time log",
                           "Writes the average, 1% worst and slowest frame times to dw5overhaul.log every ten seconds. Applies at "
                           "once.",
                           settings::Type::kToggle, 0, 0, 1, 1};

// ---- faults ---------------------------------------------------------------------------------

std::atomic<int> g_reports{0};
constexpr int kMaxReports = 8;

// "Name.exe+0x2AB39", or "" if the address is in no module.
void Describe(uintptr_t address, char* out) {
  out[0] = 0;
  HMODULE module = nullptr;
  char path[MAX_PATH] = {};
  if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCSTR>(address), &module) ||
      !module || !GetModuleFileNameA(module, path, MAX_PATH))
    return;
  const char* name = path;
  for (const char* p = path; *p; ++p)
    if (*p == '\\') name = p + 1;
  wsprintfA(out, "%.64s+0x%X", name, static_cast<unsigned>(address - reinterpret_cast<uintptr_t>(module)));
}

bool IsCode(uintptr_t address) {
  MEMORY_BASIC_INFORMATION m;
  return VirtualQuery(reinterpret_cast<void*>(address), &m, sizeof(m)) && m.State == MEM_COMMIT && m.Type == MEM_IMAGE &&
         (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

LONG CALLBACK OnException(EXCEPTION_POINTERS* e) {
  // Faults only. The copy protection raises breakpoints of its own; those are not looked at.
  const DWORD code = e->ExceptionRecord->ExceptionCode;
  if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_INT_DIVIDE_BY_ZERO &&
      code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_IN_PAGE_ERROR)
    return EXCEPTION_CONTINUE_SEARCH;
  if (g_reports.fetch_add(1) >= kMaxReports) return EXCEPTION_CONTINUE_SEARCH;

  const CONTEXT& c = *e->ContextRecord;
  char where[128];
  Describe(c.Eip, where);
  if (code == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2) {
    const ULONG_PTR kind = e->ExceptionRecord->ExceptionInformation[0];
    LOG("fault: %08lX at %08lX %s (%s %08X)", code, c.Eip, where, kind == 0 ? "read" : kind == 1 ? "write" : "execute",
        static_cast<unsigned>(e->ExceptionRecord->ExceptionInformation[1]));
  } else {
    LOG("fault: %08lX at %08lX %s", code, c.Eip, where);
  }
  LOG("fault: eax=%08lX ebx=%08lX ecx=%08lX edx=%08lX esi=%08lX edi=%08lX ebp=%08lX esp=%08lX", c.Eax, c.Ebx, c.Ecx, c.Edx,
      c.Esi, c.Edi, c.Ebp, c.Esp);
  // Whatever on the stack points into code is a likely return address.
  const auto* sp = reinterpret_cast<const uintptr_t*>(c.Esp);
  const auto* end = static_cast<const uintptr_t*>(reinterpret_cast<NT_TIB*>(NtCurrentTeb())->StackBase);
  if (c.Esp & 3) return EXCEPTION_CONTINUE_SEARCH;
  int found = 0;
  for (int i = 0; i < 256 && sp + i < end && found < 16; ++i) {
    if (!IsCode(sp[i])) continue;
    Describe(sp[i], where);
    LOG("fault:   [esp+%03X] %08X %s", i * 4, static_cast<unsigned>(sp[i]), where);
    ++found;
  }
  return EXCEPTION_CONTINUE_SEARCH;  // the game's own handling goes on as usual
}

// ---- frame times ----------------------------------------------------------------------------

std::vector<float> g_times;  // milliseconds
int64_t g_last = 0, g_since = 0;

void Report(double seconds) {
  if (g_times.size() < 2) return;
  double sum = 0;
  int late = 0;
  for (float t : g_times) {
    sum += t;
    late += t > 1000.0f / 60 * 1.5f;
  }
  std::sort(g_times.begin(), g_times.end());
  const size_t n = g_times.size();
  LOG("frames: %.1f a second, average %.2f ms, slowest 1 in 100 %.2f ms, slowest %.2f ms, %d late", n / seconds, sum / n,
      g_times[n - 1 - n / 100], g_times[n - 1], late);
}

void OnPresent(IDirect3DDevice9*) {
  if (!g_frames.On()) {
    g_last = 0;
    return;
  }
  static const int64_t frequency = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return f.QuadPart;
  }();
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  if (!g_last) {
    g_times.clear();
    g_since = now.QuadPart;
  } else {
    g_times.push_back(static_cast<float>((now.QuadPart - g_last) * 1000.0 / frequency));
  }
  g_last = now.QuadPart;
  const double seconds = static_cast<double>(now.QuadPart - g_since) / frequency;
  if (seconds < 10) return;
  Report(seconds);
  g_times.clear();
  g_since = now.QuadPart;
}

}  // namespace

void SwitchFaults(const settings::Setting& s) {
  static void* handler = nullptr;
  if (s.On() && !handler) {
    // A stack overflow leaves no stack to log with: keep 64 KB back on the game's thread.
    ULONG keep = 64 * 1024;
    SetThreadStackGuarantee(&keep);
    handler = AddVectoredExceptionHandler(1, &OnException);
    if (handler) LOG("fault: logger installed");
  } else if (!s.On() && handler) {
    RemoveVectoredExceptionHandler(handler);
    handler = nullptr;
    LOG("fault: logger removed");
  }
}

void Install() {
  g_faults.changed = &SwitchFaults;
  settings::Register(g_faults);
  settings::Register(g_frames);
  static const device::Client client{.name = "frame times", .order = 0, .present = &OnPresent};
  device::Add(client);
  SwitchFaults(g_faults);
}

}  // namespace dw5::diagnostics
