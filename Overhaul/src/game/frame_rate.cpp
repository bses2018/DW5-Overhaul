// Unlocked frame rate.
//
// The game's battle loop (0x4EA110) makes one step, draws, shows the picture (0x5C72E0) and starts over; a clock
// (0x690AE8) counts the steps that have gone by since, and the logic catches up when it is more than one. It never makes
// less than one, so a faster screen speeds the game up. With the setting on, the loop goes back to the logic only when a
// step is due. Until then the battle is drawn again (0x4E9C40, a complete picture out of the game's state) from blended
// data, the finished list of the 2D layer is shown once more, and the picture is presented. Pads, sound, window messages,
// timers and random numbers run with the steps alone.
//
// The game's count has a fault: a step made with the clock at 1 or less is not taken off (0x416630), so what is left stays
// and becomes an extra step later. With its own slow timer (17.1 ms) that hardly shows; with pictures at exactly 60 a second
// a quarter more steps are made. While our limiter sets the pace, at 60 too, the steps are therefore counted here.
//
// Drawing also moves some things on, once for each picture. In the extra pictures these are stopped or put back:
//   0x5B1C50 colour cycles, falling scenery     0x5FC1B0 cloth
//   0x4D33A0 smoke and fire of the scenery      0x4CF0C0, 0x4CEC30 new effects (items start some while they are drawn)
//   counters of figures, trails and screen flashes, the slow change of a unit's light, the random number
#include "game/frame_rate.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "game/frame_interp.h"
#include "game/site.h"
#include "game/timing.h"
#include "gfx/device.h"

namespace dw5::frame_rate {
namespace {

void Changed(const settings::Setting&);
settings::Setting g_limit{settings::Page::kDisplay, "Display", "frame_rate", "Frame rate limit",
                          "Frames per second in battle. Above 60 the game logic keeps running at 60 steps per second and the frames in "
                          "between are interpolated, so motion gets smoother without speeding the game up; the picture is up to one "
                          "step (17 ms) behind. Menus, films and split screen stay at 60. Display refresh rate: matches the display, 3 "
                          "fps below it without V-Sync to stay inside a variable refresh range. Applies at once.",
                          settings::Type::kChoice, 0, 0, 5, 1,
                          "60 fps\0" "120 fps\0" "144 fps\0" "165 fps\0" "240 fps\0" "Display refresh rate\0", false, &Changed, {0},
                          "60\0" "120\0" "144\0" "165\0" "240\0" "display\0"};
constexpr int kRates[] = {0, 120, 144, 165, 240};

const engine::Site kLoop{0x4EA347, "E8 34 FD FF FF E8 7F 44 0A 00 A1 40 DC 75 00 8B 15 3C DC 75 00 0B D0", "frame rate: battle loop"};
const engine::Site kLoopEnd{0x4EA379, "E8 62 CF 0D 00 E9 8D FE FF FF", "frame rate: end of the battle loop"};
const engine::Site kDrawCall{0x4EA0F1, "33 C0 E8 48 FB FF FF E8 93 C8 0D 00", "frame rate: battle drawn"};
const engine::Site kShowCall{0x5C733E, "B9 90 0F 69 00 E8 78 2A E5 FF 6A 00 E8 01 07 00 00", "frame rate: picture shown"};
const engine::Site kDraw{0x4E9C40, "51 55 56 57 8B F8 57 E8 44 3D 0D 00 57 E8 2E 8D", "frame rate: drawing"};
const engine::Site kFrameEnd{0x5C72E0, "B9 90 0F 69 00 E8 F6 45 F5 FF E8 A1 01 00 00 A1 E0 D7 98 00", "frame rate: end of a frame"};
const engine::Site kList{0x5C69D0, "A1 D0 ED 6D 00 C1 E0 05 8B 80 44 BD 98 00 F7 00 FF FF 00 00", "frame rate: 2D list"};
const engine::Site kTick{0x416680, "83 EC 08 53 56 57 8B F1 E8 63 F6 1F 00 8B 4E 08", "frame rate: step clock"};
const engine::Site kSteps{0x4E97E0, "D9 05 04 0B 69 00 D8 15 00 62 65 00 DF E0 F6 C4 41", "frame rate: steps due"};
const engine::Site kView{0x5BD990, "56 8B 74 24 08 56 E8 55 FC FF FF 83 C4 04 89 35 2C 8F 89 00 5E C3", "frame rate: camera matrices"};
const engine::Site kFresh{0x5B1A40, "E8 EB 76 FF FF E8 C6 76 FF FF E8 D1 76 FF FF E8 7C 75 FF FF E8 E7 76 FF FF FF 05 D0 2B 88 00 C3", "frame rate: scenery lists"};
const engine::Site kCycles{0x5B1C50, "8B 44 24 04 83 F8 02 74 1B 83 F8 03 74 16 E8 FD 59 FF FF F7", "frame rate: colour cycles"};
const engine::Site kCloth{0x5FC1B0, "53 8B 5C 24 08 56 8B F1 8B 46 0C 57 33 FF 85 C0 76 18", "frame rate: cloth"};
const engine::Site kSmoke{0x4D33A0, "A0 40 DC 75 00 83 EC 10 A8 08 74 08 83 C4 10 E9 5C FF FF FF", "frame rate: scenery effects"};
const engine::Site kSome{0x4CF0C0, "81 EC AC 00 00 00 56 8B B4 24 B8 00 00 00 85 F6", "frame rate: new effects"};
const engine::Site kOne{0x4CEC30, "55 8B 6C 24 0C 85 ED 56 57 75 04 33 FF EB 03 8B", "frame rate: new effect"};

template <typename T>
T& At(uintptr_t a) {
  return *reinterpret_cast<T*>(a);
}
int& g_buffer = At<int>(0x6DEDD0);
float& g_due = At<float>(0x690B04);  // steps gone by: 1 or less makes one, more makes as many as are whole
void* const kApp = reinterpret_cast<void*>(0x690F90);

const auto FrameEnd = reinterpret_cast<void(__cdecl*)()>(0x5C72E0);
const auto Show = reinterpret_cast<void(__thiscall*)(void* app)>(0x419DC0);  // live.cpp stands before it
const auto MakeView = reinterpret_cast<void(__cdecl*)(int view)>(0x5BD990);
const auto FreshLists = reinterpret_cast<void(__cdecl*)()>(0x5B1A40);

int g_level = interp::kAll;
int g_checks = 0;           // extra pictures still to be compared, see Compare
bool g_ready = false;       // hooks are in place
bool g_failed = false;
bool g_vsync = false;
double g_target = 0;        // pictures a second in battle; 0: off
bool g_in_battle = false;   // the limiter is to keep g_target
bool g_step_drawn = false;  // the picture of this step was drawn for the mode
enum { kOther, kStep, kExtra } g_drawing = kOther;
Clock g_clock;
Clock g_even;               // steps while the battle runs at 60 with our limiter

double Seconds() {
  static const double unit = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return 1.0 / static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return static_cast<double>(t.QuadPart) * unit;
}

// ---- when ----------------------------------------------------------------------
// Why the battle stays at 60 now, null if it does not.
const char* Reason() {
  const uint32_t f = At<uint32_t>(0x75DC40);
  if (!(f & 0x200)) return "no battle";
  if (f & 0xC0) return "battle over";
  if (f & 3) return "pause screen";
  if (f & 8) return "scene with its own view";
  if (f & 0x100) return "split screen";
  if (f & 0x400) return "second view";
  if (f & 0x20) return "menu over the battle";
  if (At<uint8_t>(0x690B08)) return "game clock stopped";  // +20 of the clock: window in the background
  return nullptr;
}

// The game's own option for never making more than one step for a picture (0x4E7BA0): slow motion instead of catching up
// on a slow machine. The end of a picture (0x419F34) then clears the count of the clock instead of adding to it.
bool OneStep() { return At<uint8_t>(0x7A8ED3) != 0; }

struct Report {
  double since = 0, longest = 0, last = 0;
  uint32_t pictures = 0, steps = 0, forced = 0;
} g_report;

void Tell(double now) {
  const double seconds = now - g_report.since;
  const interp::Counts c = interp::Take();
  if (g_report.since > 0 && seconds > 1)
    LOG("frame rate: %.1f s: %.1f pictures and %.2f steps a second, longest picture %.1f ms, %.0f units blended, %u camera cuts, %u jumps, "
        "%u steps forced", seconds, g_report.pictures / seconds, g_report.steps / seconds, g_report.longest * 1000,
        c.captures ? static_cast<double>(c.units) / g_report.pictures : 0.0, c.cuts, c.jumps, g_report.forced);
  g_report = {};
  g_report.since = now;
}

void Shown() {
  const double now = Seconds();
  if (g_report.last > 0) g_report.longest = std::max(g_report.longest, now - g_report.last);
  ++g_report.pictures;
  if (now - g_report.since > 10) Tell(now);
  g_report.last = now;
}

// Notes a change between the two ways and logs it. The reason has to last a moment, most are over in a few steps.
void Enter(const char* reason) {
  static bool on = false;
  if (reason && g_target > 0) {  // the setting is on: say what keeps the battle at 60 for longer than a moment
    static const char *last = nullptr, *told = nullptr;
    static double since = 0;
    if (reason != last) last = reason, since = Seconds();
    if (reason != told && Seconds() - since > 3) LOG("frame rate: still 60 a second (%s)", told = reason);
  }
  if (on == !reason) return;
  on = !reason;
  if (on) {
    g_clock.Start();
    g_due = 0;
    g_report = {};
    g_report.since = Seconds();
    interp::Take();
    LOG("frame rate: %.0f a second (level %d)", g_target, g_level);
  } else {
    Tell(Seconds());
    interp::Forget();
    LOG("frame rate: 60 a second (%s)", reason);
  }
}

const char* Wanted() {
  if (g_failed) return "error";
  if (g_target <= 0) return "setting";
  if (g_level < interp::kRedraw) return "level 0";
  return Reason();
}

// ---- what drawing changes ------------------------------------------------------
class Kept {
 public:
  void Clear() { list_.clear(), bytes_.clear(); }
  void Keep(uintptr_t at, size_t size) {
    const auto* p = reinterpret_cast<const uint8_t*>(at);
    list_.push_back({at, size});
    bytes_.insert(bytes_.end(), p, p + size);
  }
  void Back() {
    const uint8_t* p = bytes_.data();
    for (const auto& [at, size] : list_) std::memcpy(reinterpret_cast<void*>(at), p, size), p += size;
  }

 private:
  std::vector<std::pair<uintptr_t, size_t>> list_;
  std::vector<uint8_t> bytes_;
};
Kept g_kept;

void KeepState() {
  g_kept.Clear();
  g_kept.Keep(0x89F758, 4);  // random number
  g_kept.Keep(0x772330, 8);  // smoke and fire of the scenery
  if (const uintptr_t flash = At<uintptr_t>(0x75E370)) g_kept.Keep(flash + 0x30, 0x20);
  for (uintptr_t trail = 0x853280; trail < 0x85D780; trail += 0x420) g_kept.Keep(trail + 0x408, 4);
  const uintptr_t officers = At<uintptr_t>(0x69197C);
  for (int i = 0; i < 128; ++i) {
    const uintptr_t unit = 0x7FA7A0 + i * 0xE8;
    const uint32_t officer = At<uint32_t>(unit + 0x24);
    if (officer >= 0xFF) continue;
    if (const uintptr_t figure = At<uintptr_t>(unit)) g_kept.Keep(figure + 0xB0, 4);  // age, for blinking
    if (officers) g_kept.Keep(officers + officer * 0x2C0 + 0x4C, 4);                  // light, eases towards its goal
  }
}

// The finished list of the 2D layer: a state of 8 words for each buffer, and the pieces from the start on.
struct List {
  bool good = false;
  uint32_t state[8];
  std::vector<uint8_t> pieces;
} g_list;
constexpr size_t kListSize = 0x70800;
uint32_t* StateOf(int buffer) { return reinterpret_cast<uint32_t*>(0x98BD40 + buffer * 0x20); }

void KeepList() {
  const uint32_t* s = StateOf(g_buffer);
  const uint32_t from = 0x8AAD40 + g_buffer * kListSize;
  g_list.good = s[1] >= from && s[0] >= s[1] && s[0] + 16 <= from + kListSize;
  if (!g_list.good) {
    static bool told = false;
    if (!told) LOG("frame rate: 2D list out of bounds (%#x to %#x), extra pictures left out", s[1], s[0]);
    told = true;
    return;
  }
  std::memcpy(g_list.state, s, sizeof(g_list.state));
  const auto* p = reinterpret_cast<const uint8_t*>(s[1]);
  g_list.pieces.assign(p, p + (s[0] - s[1]) + 16);
}

void PutList() {
  std::memcpy(StateOf(g_buffer), g_list.state, sizeof(g_list.state));
  std::memcpy(reinterpret_cast<void*>(g_list.state[1]), g_list.pieces.data(), g_list.pieces.size());
}

// [Display] frame_rate_check=n: what the first n extra pictures leave changed in the game's data, for finding things
// that would run faster with more pictures. Many places are only worked out anew in each picture.
void Compare(bool before) {
  constexpr uintptr_t kFrom = 0x690000, kTo = 0x99F000, kSkip = 0x8AAD40, kSkipTo = 0x98BE00;
  static std::vector<uint32_t> was;
  const auto* now = reinterpret_cast<const uint32_t*>(kFrom);
  constexpr size_t kWords = (kTo - kFrom) / 4;
  if (before) {
    was.assign(now, now + kWords);
    return;
  }
  int told = 0;
  for (size_t i = 0; i < kWords && told < 200; ++i) {
    if (kFrom + i * 4 == kSkip) i = (kSkipTo - kFrom) / 4;
    if (was[i] == now[i]) continue;
    const size_t first = i;
    size_t last = i;
    for (; i < kWords && i <= last + 4; ++i)
      if (was[i] != now[i]) last = i;
    i = last;
    LOG("frame rate: changed %#x to %#x: %08x -> %08x", static_cast<unsigned>(kFrom + first * 4), static_cast<unsigned>(kFrom + last * 4 + 3),
        was[first], now[first]);
    ++told;
  }
  LOG("frame rate: %d places changed by an extra picture", told);
}

// ---- drawing -------------------------------------------------------------------
void DrawView(int view) {
  __asm {
    mov eax, view  // the one argument, in a register
    mov ecx, 0x4E9C40
    call ecx
  }
}

int Fault(EXCEPTION_POINTERS* e, const char* where) {
  LOG("frame rate: error %#lx at %p while %s, switched off until the next start", e->ExceptionRecord->ExceptionCode,
      e->ExceptionRecord->ExceptionAddress, where);
  g_failed = true;
  return EXCEPTION_EXECUTE_HANDLER;
}

void Before(double share) {
  __try {
    interp::Blend(static_cast<float>(share), g_level);
  } __except (Fault(GetExceptionInformation(), "blending")) {
  }
}
void After() {
  __try {
    interp::Restore();
  } __except (Fault(GetExceptionInformation(), "putting back")) {
  }
}
void Note() {
  __try {
    interp::Capture();
  } __except (Fault(GetExceptionInformation(), "reading the step")) {
  }
}

// In place of the game's call: the picture of a step, after its logic and the camera.
void __cdecl StepPicture(int view) {
  g_step_drawn = false;
  const char* const reason = view ? "split screen" : Wanted();
  if (g_ready) Enter(reason);
  if (reason) {
    DrawView(view);
    return;
  }
  Note();
  if (!g_failed) {
    Before(g_clock.Share());
    g_drawing = kStep;
    DrawView(0);
    g_drawing = kOther;
    After();
    g_step_drawn = true;
  } else {
    interp::Forget();
    DrawView(0);
  }
}
__declspec(naked) void DrawCall() {
  __asm {
    push eax
    call StepPicture
    add esp, 4
    ret
  }
}

void __fastcall ShowCall(void* app) {
  if (g_in_battle) KeepList();
  Show(app);
}

void ExtraPicture() {
  const int buffer = g_buffer ^ 1;  // the step's: the game has gone on to the other one
  g_buffer = buffer;
  KeepState();
  if (g_checks) Compare(true);
  Before(g_clock.Share());
  g_drawing = kExtra;
  DrawView(0);
  g_drawing = kOther;
  After();
  g_kept.Back();
  if (g_checks) --g_checks, Compare(false);
  PutList();
  Show(kApp);
  g_buffer = buffer ^ 1;
}

// Steps gone by from one picture to the next, by the game's own clock: it stands still while the menu holds the game.
// With OneStep the game does not count, the time is taken here. A longer gap is a load or a hold, not a slow picture.
double (*g_watch)() = &Seconds;
double Elapsed() {
  static double last = 0;
  const double now = g_watch(), gone = (now - last) * 60, counted = g_due;
  last = now;
  g_due = 0;
  if (!OneStep()) return counted;
  return At<uint8_t>(0x690B08) ? 0 : gone > 4 ? 1 : gone;
}
int Allowed(int steps) { return OneStep() ? std::min(steps, 1) : steps; }

// In place of the game's call at the end of the loop.
void __cdecl LoopEnd() {
  if (!g_step_drawn || Wanted()) {  // the step may have ended the battle
    if (Limit() <= 0 && !timing::On()) {  // the game's own timer and count
      g_even.Start();
      FrameEnd();
      return;
    }
    g_due = 0;
    FrameEnd();
    g_due = static_cast<float>(Allowed(g_even.Force(Elapsed())));
    return;
  }
  g_even.Start();
  g_step_drawn = false;
  g_in_battle = true;
  g_list.good = false;
  g_due = 0;
  const double start = Seconds();
  FrameEnd();
  Shown();
  ++g_report.steps;
  bool extra = false;
  int steps = 0;
  for (int n = 0;; ++n) {
    const double elapsed = Elapsed();
    // Never stay here: without a clock that runs there would be no way out.
    if (!(elapsed > 0) || n >= 32 || Seconds() - start > 0.1 || !g_list.good || Wanted()) {
      steps = g_clock.Force(elapsed);
      while (Seconds() < start + 1 / 60.0) Sleep(1);  // a step takes its time all the same
      ++g_report.forced;
      break;
    }
    if ((steps = g_clock.Tick(elapsed)) != 0) break;
    ExtraPicture();
    extra = true;
    Shown();
  }
  // The logic reads the matrices of the last picture: they are to be those of the step.
  if (extra || g_level >= interp::kCamera) MakeView(0);
  steps = Allowed(steps);
  g_report.steps += steps - 1;
  g_due = static_cast<float>(steps);
  g_in_battle = false;
}

// ---- held back in extra pictures -----------------------------------------------
void(__cdecl* Cycles_o)(int);
void __cdecl Hook_Cycles(int view) {
  if (g_drawing == kExtra) FreshLists();  // what the logic does before the first picture of a step
  else Cycles_o(view);
}

void(__fastcall* Cloth_o)(void*, void*, float);
void RunCloth(void* cloth, float seconds) { Cloth_o(cloth, nullptr, seconds); }
void __fastcall Hook_Cloth(void* cloth, void* edx, float seconds) {
  if (g_drawing == kOther) Cloth_o(cloth, edx, seconds);
  else interp::Cloth(cloth, seconds, g_drawing == kStep, &RunCloth);
}

void(__cdecl* Smoke_o)(int);
void __cdecl Hook_Smoke(int view) {
  if (g_drawing != kExtra) Smoke_o(view);
}

// 0 is what the game gives when none is free.
int(__cdecl* Some_o)(void**, int, int);
int __cdecl Hook_Some(void** out, int count, int least) { return g_drawing == kExtra ? 0 : Some_o(out, count, least); }
void*(__cdecl* One_o)(int, int*);
void* __cdecl Hook_One(int kind, int* from) { return g_drawing == kExtra ? nullptr : One_o(kind, from); }

// ---- switching on --------------------------------------------------------------
bool Redirect(const engine::Site& s, uintptr_t call, void* to) {
  const auto by = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - call - 5);
  return engine::Patch(s, call + 1 - s.at, &by, 4);
}

bool ArmLoop() {
  static const bool ok = engine::Check({&kLoop, &kLoopEnd, &kFrameEnd, &kTick, &kSteps}) &&
                         Redirect(kLoopEnd, 0x4EA379, reinterpret_cast<void*>(&LoopEnd));
  return ok;
}

bool Arm() {
  static bool tried = false;
  if (tried) return g_ready;
  tried = true;
  if (!timing::Ready()) return false;
  if (!engine::Check({&kDrawCall, &kShowCall, &kDraw, &kList, &kView, &kFresh, &kCycles, &kCloth, &kSmoke, &kSome, &kOne}))
    return false;
  // The holding back first: without all of it no extra picture may be drawn.
  hooks::Batch together;
  if (!engine::Hook(kCycles, reinterpret_cast<void*>(&Hook_Cycles), reinterpret_cast<void**>(&Cycles_o)) ||
      !engine::Hook(kCloth, reinterpret_cast<void*>(&Hook_Cloth), reinterpret_cast<void**>(&Cloth_o)) ||
      !engine::Hook(kSmoke, reinterpret_cast<void*>(&Hook_Smoke), reinterpret_cast<void**>(&Smoke_o)) ||
      !engine::Hook(kSome, reinterpret_cast<void*>(&Hook_Some), reinterpret_cast<void**>(&Some_o)) ||
      !engine::Hook(kOne, reinterpret_cast<void*>(&Hook_One), reinterpret_cast<void**>(&One_o)))
    return false;
  g_ready = ArmLoop() && Redirect(kShowCall, 0x5C7343, reinterpret_cast<void*>(&ShowCall)) &&
            Redirect(kDrawCall, 0x4EA0F3, reinterpret_cast<void*>(&DrawCall));
  return g_ready;
}

int DisplayRate() {
  MONITORINFOEXW info{};
  info.cbSize = sizeof(info);
  DEVMODEW mode{};
  mode.dmSize = sizeof(mode);
  const HMONITOR monitor = MonitorFromWindow(At<HWND>(0x690F98), MONITOR_DEFAULTTOPRIMARY);
  const bool known = GetMonitorInfoW(monitor, &info) && EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode);
  return known && mode.dmDisplayFrequency > 1 ? static_cast<int>(mode.dmDisplayFrequency) : 0;
}

void Resolve() {
  const int choice = g_limit.Int(), rate = choice ? DisplayRate() : 0;
  double target = 0;
  if (choice > 0 && choice < static_cast<int>(std::size(kRates))) target = kRates[choice];
  else if (choice && rate) target = g_vsync ? rate * 1.02 : rate - 3;  // with V-Sync the display does the waiting
  const bool too_slow = choice && (target < 63 || (g_vsync && rate && rate < 63));
  if (too_slow) target = 0;
  if (target > 0 && !Arm()) target = 0;
  g_target = target;
  if (choice)
    LOG("frame rate: setting %s, display %d Hz, V-Sync %s: %s", settings::Nth(g_limit.words, choice), rate, g_vsync ? "on" : "off",
        target > 0 ? "on in battle" : too_slow ? "not possible on this display, stays at 60" : "not available, stays at 60");
}
void Changed(const settings::Setting&) {
  if (device::Get()) Resolve();
}

void Created(IDirect3DDevice9*, const D3DPRESENT_PARAMETERS& pp) {
  g_vsync = pp.PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE;
  Resolve();
}
D3DPRESENT_PARAMETERS g_asked{};
void BeforeReset(IDirect3DDevice9*, D3DPRESENT_PARAMETERS& pp) { g_asked = pp; }
void AfterReset(IDirect3DDevice9* dev, HRESULT hr) {
  if (SUCCEEDED(hr)) Created(dev, g_asked);
}

}  // namespace

int Clock::Tick(double elapsed) {
  real_ += elapsed;
  pace_ += pace_ > 0 && std::fabs(elapsed - pace_) < 0.5 * pace_ ? (elapsed - pace_) / 16 : elapsed - pace_;
  // The next picture is shown one pace on, the measured time only pulls gently.
  double next = shown_ + pace_;
  const double off = real_ - next;
  next = std::fabs(off) > 0.5 * std::min(pace_, 1.0) ? real_ : next + 0.1 * off;
  const int steps = static_cast<int>(next + 1e-3);
  real_ -= steps;
  shown_ = std::max(0.0, next - steps);
  return steps;
}

int Clock::Force(double elapsed) {
  real_ = elapsed > 0 ? std::max(-1.0, real_ + elapsed - 1) : 0;
  const int more = std::max(0, static_cast<int>(real_));
  real_ -= more;
  shown_ = std::max(0.0, real_);
  return 1 + more;
}

void CountSteps() {
  static const bool ok = ArmLoop();
  static const bool told = (LOG("frame rate: steps in battle counted %s", ok ? "by the limiter" : "by the game, may run fast"), true);
  (void)told;
}

double Limit() { return g_target <= 0 || g_failed ? 0 : g_in_battle ? g_target : 60; }

void Install() {
  settings::Register(g_limit);
  g_level = std::clamp(static_cast<int>(GetPrivateProfileIntA("Display", "frame_rate_level", interp::kAll, config::IniPath().c_str())), 0,
                       static_cast<int>(interp::kAll));
  g_checks = std::clamp(static_cast<int>(GetPrivateProfileIntA("Display", "frame_rate_check", 0, config::IniPath().c_str())), 0, 10);
  static const device::Client client{.name = "frame rate", .order = 0, .created = &Created, .before_reset = &BeforeReset, .after_reset = &AfterReset};
  device::Add(client);
}

}  // namespace dw5::frame_rate
