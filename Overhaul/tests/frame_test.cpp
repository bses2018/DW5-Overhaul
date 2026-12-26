// The unlocked frame rate (frame_rate.cpp, frame_interp.cpp) on made-up game data at the game's own addresses. The game's
// loop, logic, drawing, 2D list and clock are small stand-ins. No window, no Direct3D.
#include <windows.h>

#include <cstdio>
#include <functional>

#include "game/frame_interp.cpp"
#include "game/frame_rate.cpp"

namespace dw5::timing {
bool Ready() { return true; }
bool g_on = false;
bool On() { return g_on; }
}  // namespace dw5::timing

namespace {

using namespace dw5;

int g_failed_checks = 0;
void Check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_failed_checks;
}
bool Near(double a, double b, double by = 0.01) { return std::fabs(a - b) <= by; }

uint8_t g_space[0x700000];  // covers the game's addresses, see CMakeLists.txt

template <typename T>
T& Game(uintptr_t a) {
  return *reinterpret_cast<T*>(a);
}
void Jump(uintptr_t at, void* to) {
  Game<uint8_t>(at) = 0xE9;
  Game<int32_t>(at + 1) = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - at - 5);
}

// ---- a made-up battle ----------------------------------------------------------
constexpr uintptr_t kUnitsBase = 0x7FA7A0;
float g_bones[4][2][0x80 * 16], g_arms[4][2][6 * 16];
uint8_t g_figures[4][0x384], g_officers[256 * 0x2C0];
uint8_t g_sprites[600 * 0x130], g_flash[0x80];
int g_step = 0;

void Turned(float* m, float yaw, float x, float y, float z) {
  const float c = std::cos(yaw), s = std::sin(yaw);
  const float r[16] = {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, x, y, z, 1};
  std::memcpy(m, r, sizeof(r));
}
constexpr float kSpeed = 6;  // a run, world units in a step

void SetUp() {
  std::memset(reinterpret_cast<void*>(0x690000), 0, 0x30F000);
  std::memset(g_bones, 0, sizeof(g_bones));
  g_step = 0;
  Game<uint32_t>(0x75DC40) = 0x3200;
  Game<uint8_t*>(0x69197C) = g_officers;
  Game<uint8_t*>(0x760880) = g_sprites;
  Game<uint8_t*>(0x7609D0) = g_sprites + 480 * 0x130;
  Game<uint8_t*>(0x760874) = g_sprites + 560 * 0x130;
  Game<uint8_t*>(0x75E370) = g_flash;
  for (int i = 0; i < 128; ++i) Game<int>(kUnitsBase + i * 0xE8 + 0x24) = 0xFF;
  const int kinds[4] = {0, 1, 4, 0};
  for (int i = 0; i < 4; ++i) {
    const uintptr_t u = kUnitsBase + i * 0xE8;
    Game<void*>(u) = Game<void*>(u + 4) = g_figures[i];
    for (int b = 0; b < 2; ++b) {
      Game<float*>(u + 8 + b * 4) = g_bones[i][b];
      Game<float*>(u + 0x58 + b * 4) = g_arms[i][b];
    }
    Game<int>(u + 0x1C) = i == 2 ? 3 : 40;  // the third: 4 matrices at most, records from 0x340 on
    Game<int>(u + 0x20) = i == 2 ? 4 : 39;
    Game<int>(u + 0x24) = 10 + i;
    Game<int>(u + 0x28) = i;
    Game<int>(u + 0x34) = kinds[i];
  }
  for (int i = 0; i < 2; ++i) Game<uint32_t>(0x98BD40 + i * 0x20 + 4) = Game<uint32_t>(0x98BD40 + i * 0x20) = 0x8AAD40 + i * 0x70800;
}

float At60(int step) { return 1000 + step * kSpeed; }

void Logic() {
  ++g_step;
  const int now = Game<int>(0x6DEDD0);
  interp::Camera& c = Game<interp::Camera>(0x898F30);
  c.eye[0] = At60(g_step), c.eye[1] = -300, c.eye[2] = 500, c.eye[3] = 1;
  c.angle[1] = std::remainder(3.0f + g_step * 0.02f, 6.2831853f);  // runs over the half turn
  c.view[0] = c.view[1] = 25;
  for (int i = 0; i < 4; ++i) {
    const uintptr_t u = kUnitsBase + i * 0xE8;
    float* const place = reinterpret_cast<float*>(g_officers + (10 + i) * 0x2C0);
    place[0] = At60(g_step) + i * 100, place[1] = 0, place[2] = 800, place[3] = 1;
    const int count = i == 2 ? 4 : 40;
    for (int k = 0; k < count; ++k) Turned(g_bones[i][now] + k * 16, g_step * 0.05f, place[0], -k * 4.0f, 800);
    if (i == 2) std::memset(g_bones[i][now] + 0x100 / 4, 0xAB, 0x40);
    for (int k = 0; k < 6; ++k) Turned(g_arms[i][now] + k * 16, g_step * 0.1f, place[0] + 50, -120, 800);
    Game<int>(u + 0x38 + now * 4) = 1;
  }
  for (int i = 0; i < 10; ++i) {
    uint8_t* const e = g_sprites + i * 0x130;
    *reinterpret_cast<int16_t*>(e) = 1;
    *reinterpret_cast<float*>(e + 0x10) = At60(g_step);
  }
  // The 2D list: the step's number all over it.
  const uint32_t from = 0x8AAD40 + now * 0x70800;
  for (int i = 0; i < 1000; ++i) Game<int>(from + i * 4) = g_step;
  Game<uint32_t>(0x98BD40 + now * 0x20) = from + 4000;
}

// ---- stand-ins for the game's functions ----------------------------------------
struct Shot {  // what a picture was drawn from
  float eye, yaw, bone, arm, sprite, officer, cape;
  int step, list;
  bool extra;
};
std::vector<Shot> g_shots;
int g_effects = 0, g_cycles = 0, g_fresh = 0, g_cloth = 0, g_smoke = 0, g_views = 0;
bool g_lists_ok = true;
double g_pace = 60 / 144.0;
std::function<double()> g_time = [] { return g_pace; };
double g_seconds = 100;     // what the clock on the wall says, for the option below
bool g_one_step = false;    // the game's option: one step a picture, its clock is cleared at every picture
double Watch() { return g_seconds; }

// The cape: bone 39 trails the bone it hangs on by an amount that grows with every run.
struct Drawn {
  void* first;
  uint8_t a[0x10];
  float* bones;  // +14
};
Drawn g_drawn[2] = {};
struct ClothData {
  uint8_t a[0x1C];
  Drawn* drawn;
} g_cloths[2] = {{{}, &g_drawn[0]}, {{}, &g_drawn[1]}};
float g_sets[8][99 * 16];
int g_set = 0;
void __fastcall StandInCloth(void* cloth, void*, float seconds) {
  float* const bones = static_cast<ClothData*>(cloth)->drawn->bones;
  if (seconds > 0) ++g_cloth;
  bones[39 * 16 + 12] = bones[12] - 30;
}
void __cdecl StandInCycles(int) { ++g_cycles; }
void __cdecl StandInFresh() { ++g_fresh; }
void __cdecl StandInSmoke(int) { ++g_smoke; }
int __cdecl StandInSome(void**, int count, int) { return ++g_effects, count; }
void* __cdecl StandInOne(int, int*) { return ++g_effects, g_flash; }
void __cdecl StandInView(int) { ++g_views; }

void StandInDraw() {
  Shot s{};
  s.extra = frame_rate::g_drawing == frame_rate::kExtra;
  const int now = Game<int>(0x6DEDD0);
  frame_rate::Hook_Cycles(0);
  g_drawn[0].bones = g_bones[0][now];
  frame_rate::Hook_Cloth(&g_cloths[0], nullptr, 1 / 60.f);
  float* const set = g_sets[g_set = (g_set + 1) % 8];  // headgear of a made officer: a set of its own for each picture
  std::memcpy(set, g_bones[3][now], sizeof(g_sets[0]));
  g_drawn[1].bones = set;
  frame_rate::Hook_Cloth(&g_cloths[1], nullptr, 1 / 60.f);
  frame_rate::Hook_Smoke(0);
  if (frame_rate::Hook_One(1, nullptr)) Game<uint32_t>(0x89F758) += 7;
  void* out[4];
  frame_rate::Hook_Some(out, 3, 1);
  ++*reinterpret_cast<int*>(g_figures[0] + 0xB0);
  Game<uint32_t>(0x89F758) += 1;
  if (Game<int>(0x853688) > 0) --Game<int>(0x853688);
  *reinterpret_cast<int16_t*>(g_flash + 0x3C) -= 4;
  Game<float>(0x898F30 + 0xB4) += 1;  // 0x5BD5F0 writes into the camera
  s.eye = Game<float>(0x898F60);
  s.yaw = Game<float>(0x898F54);
  s.bone = g_bones[0][now][12];
  s.arm = g_arms[0][now][12];
  s.cape = set[39 * 16 + 12] - set[12];
  if (std::fabs(g_bones[0][now][39 * 16 + 12] - (s.bone - 30)) > 0.02f) s.cape = 1e9f;
  s.sprite = *reinterpret_cast<float*>(g_sprites + 0x10);
  s.officer = *reinterpret_cast<float*>(g_officers + 10 * 0x2C0);
  s.step = g_step;
  // Names over the heads: the start of the same list, sent off and emptied.
  const uint32_t from = 0x8AAD40 + now * 0x70800;
  if (s.extra) {
    for (int i = 0; i < 100; ++i) Game<int>(from + i * 4) = -1;
    Game<uint32_t>(0x98BD40 + now * 0x20) = from;
  }
  g_shots.push_back(s);
}
int g_drawn_view = -1;
__declspec(naked) void DrawEntry() {  // the view comes in eax, the other registers are the caller's
  __asm {
    mov g_drawn_view, eax
    pushad
    call StandInDraw
    popad
    mov eax, 0x1234
    mov ecx, 0x1234
    mov edx, 0x1234
    ret
  }
}
void __fastcall StandInShow(void* app) {
  const int now = Game<int>(0x6DEDD0);
  const uint32_t from = 0x8AAD40 + now * 0x70800;
  if (app != reinterpret_cast<void*>(0x690F90) || Game<uint32_t>(0x98BD40 + now * 0x20) != from + 4000) g_lists_ok = false;
  for (int i = 0; i < 1000; ++i)
    if (Game<int>(from + i * 4) != g_step) g_lists_ok = false;
  std::memset(reinterpret_cast<void*>(from), 0, 16);  // 0x5C69D0 empties the list
  Game<uint32_t>(0x98BD40 + now * 0x20) = from;
  const double gone = g_time();
  g_seconds += gone / 60;
  if (Game<uint8_t>(0x7A8ED3)) Game<float>(0x690B04) = 0;
  else Game<float>(0x690B04) += static_cast<float>(gone);
}
void __cdecl StandInFrameEnd() {
  frame_rate::ShowCall(reinterpret_cast<void*>(0x690F90));
  Game<int>(0x6DEDD0) ^= 1;
}

// 0x4E97E0 and 0x4EA110: as many steps as the clock says, at least one.
int Steps() {
  float& due = Game<float>(0x690B04);
  int made = 0;
  const int n = due > 1.00001f ? static_cast<int>(due) : 1;
  for (int i = 0; i < n; ++i) {
    Logic(), ++made;
    if (due > 1.00001f) due -= 1;
  }
  return made;
}
int Loop() {
  const int made = Steps();
  __asm {
    xor eax, eax
    call frame_rate::DrawCall
  }
  frame_rate::LoopEnd();
  return made;
}

void Reset() {
  SetUp();
  Game<uint8_t>(0x7A8ED3) = g_one_step;
  g_shots.clear();
  g_effects = g_cycles = g_fresh = g_cloth = g_smoke = g_views = 0;
  g_lists_ok = true;
  interp::Forget();
  frame_rate::Enter("test");
}

void TestLoop(double rate) {
  Reset();
  frame_rate::g_target = rate;
  g_pace = 60 / rate;
  unsigned seed = 1;
  double before = 0;
  g_time = [&] {  // each picture up to a tenth early or late, right in the long run
    seed = seed * 0x41c64e6d + 0x3039;
    const double late = ((seed >> 16) % 1000 / 1000.0 - 0.5) * 0.2 * g_pace, t = g_pace + late - before;
    before = late;
    return t;
  };
  int steps = 0;
  bool put_back = true, one_each = true;
  for (int i = 0; i < 600; ++i) {
    const int figure = *reinterpret_cast<int*>(g_figures[0] + 0xB0), flash = *reinterpret_cast<int16_t*>(g_flash + 0x3C);
    const uint32_t seed_before = Game<uint32_t>(0x89F758);
    steps += Loop();
    one_each &= *reinterpret_cast<int*>(g_figures[0] + 0xB0) == figure + 1 && Game<uint32_t>(0x89F758) == seed_before + 8 &&
                *reinterpret_cast<int16_t*>(g_flash + 0x3C) == static_cast<int16_t>(flash - 4);
    // The step's own data is back, in the buffer the logic has just written.
    const int was = Game<int>(0x6DEDD0) ^ 1;
    float want[16];
    Turned(want, g_step * 0.05f, At60(g_step), 0, 800);
    put_back &= !std::memcmp(g_bones[0][was], want, 64) && Game<float>(0x898F60) == At60(g_step);
    put_back &= *reinterpret_cast<float*>(g_officers + 10 * 0x2C0) == At60(g_step) && *reinterpret_cast<float*>(g_sprites + 0x10) == At60(g_step);
    Turned(want, g_step * 0.1f, At60(g_step) + 50, -120, 800);
    put_back &= !std::memcmp(g_arms[0][was], want, 64) && reinterpret_cast<uint8_t*>(g_bones[2][was])[0x110] == 0xAB;
  }
  char text[160];
  const auto say = [&](bool ok, const char* what) {
    std::snprintf(text, sizeof(text), "%.0f fps%s: %s", rate, g_one_step ? " (one step option)" : "", what);
    Check(ok, text);
  };
  const size_t n = g_shots.size();
  char count[80];
  std::snprintf(count, sizeof(count), "60 steps a second (%d steps, %zu pictures)", steps, n);
  say(Near(steps, n * 60 / rate, 3), count);
  // Every picture the same distance on, whatever the jitter.
  double worst = 0, bone = 0, arm = 0, cape = 0, turn = 0, rest = 0;
  for (size_t i = 20; i < n; ++i) {
    const double moved = g_shots[i].eye - g_shots[i - 1].eye;
    worst = std::max(worst, std::fabs(moved - kSpeed * g_pace));
    bone = std::max(bone, std::fabs(static_cast<double>(g_shots[i].bone) - g_shots[i].eye));
    arm = std::max(arm, std::fabs(static_cast<double>(g_shots[i].arm) - g_shots[i].eye - 50));
    rest = std::max({rest, std::fabs(static_cast<double>(g_shots[i].sprite) - g_shots[i].eye), std::fabs(static_cast<double>(g_shots[i].officer) - g_shots[i].eye)});
    cape = std::max(cape, std::fabs(g_shots[i].cape + 30.0));
    turn = std::max(turn, std::fabs(std::remainder(g_shots[i].yaw - g_shots[i - 1].yaw - 0.02 * g_pace, 6.2831853)));
  }
  std::printf("      motion of a picture %.2f, off by %.3f at most; turn off by %.5f\n", kSpeed * g_pace, worst, turn);
  say(worst < 0.12 * kSpeed * g_pace, "even motion");
  say(turn < 0.12 * 0.02 * g_pace + 1e-5, "even turn, also over the half circle");
  say(bone < 0.01 && arm < 0.01 && rest < 0.01, "bones, weapons, effects and names at the same moment as the camera");
  say(cape < 0.02, "capes stay on their bones");
  say(put_back, "the step's data is back after its pictures");
  say(one_each, "counters and random numbers move on once in a step");
  say(g_lists_ok, "the 2D list is whole in every picture");
  say(g_cloth == 1200 && g_smoke == 600 && g_cycles == 600 && g_effects == 1200 && g_fresh == static_cast<int>(n) - 600,
      "cloth, smoke, cycles and new effects once in a step");
  say(g_drawn_view == 0 && !frame_rate::g_failed, "view 0, no error");
}

void TestOff();
void TestStalls() {
  Reset();
  frame_rate::g_target = 144;
  int at = 0;
  double sum = 0;
  g_time = [&] {
    const double t = ++at == 300 ? 12.3 : 60 / 144.0;
    sum += t;
    return t;
  };
  int steps = 0;
  for (int i = 0; i < 300; ++i) steps += Loop();
  Check(Near(steps, sum, 2), "a stall of 12 steps is made up for, no more and no less");
  // The clock stands still (window in the background): one step a loop, at its own time.
  g_time = [] { return 0.0; };
  const double from = frame_rate::Seconds();
  steps = 0;
  for (int i = 0; i < 6; ++i) steps += Loop();
  const double took = frame_rate::Seconds() - from;
  Check(steps == 6 && took > 0.095, "a clock that stands still does not hang the game and does not speed it up");
  // Slower than wanted: 45 pictures a second.
  Reset();
  g_time = [] { return 60 / 45.0; };
  steps = 0;
  for (int i = 0; i < 300; ++i) steps += Loop();
  Check(Near(steps, 400, 2) && g_shots.size() == 300, "a slow machine: one picture for each loop, steps made up for");
}

// The option in the user's own save: the mode has to start all the same, and never makes up for lost steps.
void TestOneStep() {
  g_one_step = true;
  for (const double rate : {120.0, 144.0, 240.0}) TestLoop(rate);
  Reset();
  frame_rate::g_target = 144;
  int at = 0;
  g_time = [&] { return ++at % 50 == 0 ? 12.3 : at % 50 == 25 ? 3.2 : 60 / 144.0; };
  int most = 0, steps = 0;
  for (int i = 0; i < 300; ++i) {
    const int n = Loop();
    most = std::max(most, n), steps += n;
  }
  Check(most == 1 && steps == 300 && g_shots.size() > 600, "one step option: a stall is not made up for");
  Reset();
  g_time = [] { return 60 / 45.0; };
  steps = 0;
  for (int i = 0; i < 300; ++i) steps += Loop();
  Check(steps == 300 && g_shots.size() == 300, "one step option, a slow machine: one step and one picture for each loop");
  g_time = [] { return 0.0; };
  Game<uint8_t>(0x690B08) = 1;
  const double from = frame_rate::Seconds();
  for (int i = 0; i < 6; ++i) steps += Loop();
  Check(steps == 306 && frame_rate::Seconds() - from < 1, "one step option, window in the background: does not hang");
  TestOff();
  g_one_step = false;
}

void TestCuts() {
  Reset();
  frame_rate::g_target = 120;
  g_time = [] { return 0.5; };
  for (int i = 0; i < 10; ++i) Loop();
  // By hand: the camera cuts, one unit is placed elsewhere, one is replaced.
  const auto step = [](const std::function<void()>& change) {
    Logic();
    change();
    interp::Capture();
    interp::Blend(0.5f, interp::kAll);
  };
  const auto done = [] {
    interp::Restore();
    Game<int>(0x6DEDD0) ^= 1;
  };
  step([] {});
  Check(Near(Game<float>(0x898F60), At60(g_step) - kSpeed / 2), "half way between two steps");
  done();
  step([] { Game<float>(0x898F60) = 9000; });
  Check(Game<float>(0x898F60) == 9000, "camera cut: not blended");
  done();
  step([] {});
  done();
  step([] {
    for (int k = 0; k < 40; ++k) g_bones[0][Game<int>(0x6DEDD0)][k * 16 + 12] = 5000;
    *reinterpret_cast<float*>(g_officers + 10 * 0x2C0) = 5000;
    Game<int>(kUnitsBase + 0xE8 + 0x24) = 99;
  });
  const int now = Game<int>(0x6DEDD0);
  Check(g_bones[0][now][12] == 5000 && g_bones[1][now][12] == At60(g_step) + 100, "a unit placed elsewhere or replaced: not blended");
  Check(Near(g_bones[3][now][12], At60(g_step) + 300 - kSpeed / 2), "the others are");
  done();
  uint8_t before[0x2000];
  std::memcpy(before, g_bones[2][Game<int>(0x6DEDD0)], sizeof(before));
  float a[16], b[16], m[16];
  Turned(a, 0.2f, 1, 2, 3), Turned(b, 1.4f, 5, 6, 7);
  interp::BlendMatrix(a, b, 0, m);
  bool same = true;
  for (int i = 0; i < 16; ++i) same &= Near(m[i], a[i], 1e-5);
  interp::BlendMatrix(a, b, 1, m);
  for (int i = 0; i < 16; ++i) same &= Near(m[i], b[i], 1e-5);
  interp::BlendMatrix(a, b, 0.5f, m);
  Turned(a, 0.8f, 3, 4, 5);
  for (int i = 0; i < 16; ++i) same &= Near(m[i], a[i], 1e-5);
  Check(same, "matrix: ends and middle of a turn");
  for (int i = 0; i < 3; ++i) b[i] = -b[i];
  interp::BlendMatrix(a, b, 0.5f, m);
  Check(!std::memcmp(m, b, 64), "matrix: mirrored ones are not blended");
}

void TestOff() {
  Reset();
  frame_rate::g_target = 0;
  g_time = [] { return 1.0282; };  // the game's own timer
  int steps = 0, plain = 0;
  float due = 0;  // the same without the module
  for (int i = 0; i < 500; ++i) {
    const int n = due > 1.00001f ? static_cast<int>(due) : 1;
    for (int k = 0; k < n; ++k)
      if (due > 1.00001f) due -= 1;
    due = g_one_step ? 0 : due + static_cast<float>(g_time());
    plain += n;
    steps += Loop();
  }
  Check(steps == plain && g_shots.size() == 500 && frame_rate::Limit() == 0 && g_views == 0 && Game<float>(0x690B04) == due,
        "off: the game's own count of steps, no limiter");
  // Our limiter at 60, a little early or late each time.
  const auto even = [&](const char* what) {
    Game<float>(0x690B04) = 0;
    unsigned seed = 1;
    double before = 0;
    g_time = [=]() mutable {
      seed = seed * 0x41c64e6d + 0x3039;
      const double late = ((seed >> 16) % 1000 / 1000.0 - 0.5) * 0.03, t = 1 + late - before;
      before = late;
      return t;
    };
    int made = 0, doubled = 0;
    for (int i = 0; i < 3600; ++i) {
      const int n = Loop();
      made += n, doubled += n > 1;
    }
    char text[120];
    std::snprintf(text, sizeof(text), "%s: %d steps in 3600 pictures, %d doubled", what, made, doubled);
    Check(made == 3600 && !doubled, text);
  };
  Reset();
  timing::g_on = true;
  even("precise_60");
  timing::g_on = false;
  frame_rate::g_target = 144;
  Reset();
  Game<uint32_t>(0x75DC40) = 0x3208;
  even("144 set, scene held at 60");
  frame_rate::g_target = 144;
  Check(frame_rate::Limit() == 60, "on, outside a battle: 60");
  for (const uint32_t f : {0x3208u, 0x3300u, 0x3220u, 0x3600u}) {
    Reset();
    Game<uint32_t>(0x75DC40) = f;
    for (int i = 0; i < 20; ++i) Loop();
    char text[80];
    std::snprintf(text, sizeof(text), "state %#x: stays at 60", f);
    Check(g_shots.size() == 20, text);
  }
}

}  // namespace

int main() {
  const auto from = reinterpret_cast<uintptr_t>(g_space);
  DWORD old = 0;
  if (from > 0x410000 || from + sizeof(g_space) < 0x9A0000 ||
      !VirtualProtect(reinterpret_cast<void*>(0x410000), 0x200000, PAGE_EXECUTE_READWRITE, &old)) {
    std::printf("the test's own space starts at %#zx, nothing tested\n", from);
    return 3;
  }
  Jump(0x4E9C40, reinterpret_cast<void*>(&DrawEntry));
  Jump(0x5C72E0, reinterpret_cast<void*>(&StandInFrameEnd));
  Jump(0x419DC0, reinterpret_cast<void*>(&StandInShow));
  Jump(0x5BD990, reinterpret_cast<void*>(&StandInView));
  Jump(0x5B1A40, reinterpret_cast<void*>(&StandInFresh));
  frame_rate::Cycles_o = &StandInCycles;
  frame_rate::Cloth_o = &StandInCloth;
  frame_rate::Smoke_o = &StandInSmoke;
  frame_rate::Some_o = &StandInSome;
  frame_rate::One_o = &StandInOne;
  frame_rate::g_ready = true;
  for (const double rate : {120.0, 144.0, 165.0, 240.0, 100.0}) TestLoop(rate);
  frame_rate::g_watch = &Watch;
  TestStalls();
  TestOneStep();
  TestCuts();
  TestOff();
  std::printf("%d failed\n", g_failed_checks);
  return g_failed_checks != 0;
}
