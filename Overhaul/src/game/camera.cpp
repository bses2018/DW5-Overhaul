// The right stick turns the battle camera.
//
// The game has no manual camera: it reads the left stick only, and 0x5BF1E0 works out the eye
// anew in every step from where it was, keeping a distance to the officer and swinging behind
// them while they run. It keeps no angle of its own, so a turn is simply another "where it was":
// turn the eye around the officer before the game's step, and its own distance, wall and ground
// checks then work on the new place. The game's swing is held back while the stick is in use.
// Height is different, the game always returns to its own. Once the stick has set one it is ours, and works
// as in Dynasty Warriors 6: what is held is a height over the officer's head, not an angle, so running away
// from the camera flattens the view; a high camera stands further back and a low one closer; the eye
// follows the ground slowly and the view follows the head a little faster. It is put in place after the
// step and taken out again before the next one.
#include "game/camera.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "core/settings.h"
#include "game/site.h"
#include "input/gamepad.h"

namespace dw5::camera {
namespace {

using settings::Page;
using settings::Type;

settings::Setting g_on{Page::kControls, "Camera", "right_stick", "Free camera (right stick)",
                       "Turns the battle camera with the right stick, as in later Dynasty Warriors games; the original has no manual "
                       "camera at all. Guarding still brings it back behind the officer. Applies at once.",
                       Type::kToggle, 0, 0, 1, 1};
settings::Setting g_speed_x{Page::kControls, "Camera", "speed_x", "Horizontal sensitivity",
                            "How fast the right stick turns the camera around the officer. 1.0 is 150 degrees per second with the "
                            "stick held fully.", Type::kFloat, 1, 0.2f, 3, 0.1f};
settings::Setting g_speed_y{Page::kControls, "Camera", "speed_y", "Vertical sensitivity",
                            "How fast the right stick raises and lowers the camera. The height stays where it is left, as in Dynasty "
                            "Warriors 6. 0 locks the vertical axis and leaves the height to the game.",
                            Type::kFloat, 1, 0, 3, 0.1f};
settings::Setting g_invert_x{Page::kControls, "Camera", "invert_x", "Invert horizontal axis",
                             "Stick right turns the view to the left, and the other way round.", Type::kToggle, 0, 0, 1, 1};
settings::Setting g_invert_y{Page::kControls, "Camera", "invert_y", "Invert vertical axis",
                             "Stick up looks down, and the other way round.", Type::kToggle, 0, 0, 1, 1};
settings::Setting g_hold{Page::kControls, "Camera", "hold", "Auto-follow delay",
                         "Seconds after letting go of the stick until the game's own camera swings behind the running officer again. 0 "
                         "gives it back at once.", Type::kFloat, 1.5f,
                         0, 10, 0.5f};

const engine::Site kFollow{0x5C07E0, "55 8B EC 83 E4 F0 83 EC 20 8B 45 08 50 E8", "camera: battle follow"};
const engine::Site kGuard{0x5C0940, "55 8B EC 83 E4 F0 83 EC 28 56 57 8B 7D 08 57 E8", "camera: behind the officer"};
const engine::Site kSwing{0x5BF050, "55 8B EC 83 E4 F0 66 83 B9 A8 00 00 00 00 0F 85", "camera: the game's swing"};
const engine::Site kLookAt{0x5BCBF0, "56 8B 74 24 08 C1 E6 08 68 00 00 96 43 81 C6 30 8F 89 00 E8", "camera: look-at point"};
const engine::Site kGround{0x4765E0, "83 EC 10 56 8B 74 24 18 8D 44 24 0C 50", "camera: ground height"};
const engine::Site kBlocked{0x476D80, "55 8B EC 83 E4 F0 83 EC 44 8B 45 10 8B 4D 0C", "camera: line of sight"};

// World units are centimetres or so (the officer is about 180 tall), y points down.
struct Vec {
  float x, y, z, w;
};

// One of the game's cameras: 0 for one player, 1 and 2 for the two halves, 3 officer pictures.
struct GameCamera {
  uint8_t a[0x20];
  float pitch, yaw, roll, r2c;  // view direction (sin yaw cos pitch, -sin pitch, cos yaw cos pitch)
  Vec eye;                      // +30
  Vec look;                     // +40, a point 300 ahead
  uint8_t b[0x52];
  int16_t wall_swing;  // +A2, steps left of a swing around a corner
  uint8_t c[4];
  int16_t event;  // +A8, a scripted camera is running
};
static_assert(offsetof(GameCamera, eye) == 0x30 && offsetof(GameCamera, wall_swing) == 0xA2 &&
              offsetof(GameCamera, event) == 0xA8);

GameCamera& Camera(int index) { return *reinterpret_cast<GameCamera*>(0x898F30 + index * 0x100); }

constexpr float kPi = 3.14159265f;
constexpr float kTurn = 150 * kPi / 180;   // a second, stick held fully
constexpr float kTilt = 120 * kPi / 180;
constexpr float kLowest = -15 * kPi / 180, kHighest = 55 * kPi / 180;  // of the camera over the officer's head
constexpr float kHead = 39;                      // above the officer's position, where the game's camera looks too
constexpr float kFar = 523, kUsual = 0.3f;       // the game's own distance and elevation at rest
constexpr float kLag = 4 * kPi / 180;            // the view stays this close to the head
constexpr float kSlope = 50;                     // the most that hills change the height
constexpr float kAboveGround = 40;

struct State {
  bool set = false;          // a height was chosen with the stick
  float elevation = 0;       // the choice, at the usual distance
  float share = 0;           // how much of ours is shown: walls take it away, eased
  bool fresh = true;         // the followers below start anew
  float head_y = 0;          // follows the officer's head
  float slope = 0, aim = 0;  // follow the ground ahead and the direction to the head
  bool written = false;      // the camera holds our eye and pitch
  float game_eye_xz[2] = {}, game_eye_y = 0, game_pitch = 0;
  float our_eye[3] = {}, our_pitch = 0;
  int64_t last = 0;
  float idle = 1e9f;  // seconds since the stick was used
};
State g_state[3];
bool g_failed = false;
int g_hold_swing = 0;  // read by the naked thunk

void(__cdecl* Follow_o)(int, float*, float*, int, uint32_t);
int(__cdecl* Guard_o)(int, float*, float*, int);
void* Swing_o = nullptr;

float Seconds(State& s) {
  LARGE_INTEGER f, now;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&now);
  const double dt = s.last ? static_cast<double>(now.QuadPart - s.last) / f.QuadPart : 0;
  s.last = now.QuadPart;
  return static_cast<float>(std::clamp(dt, 0.0, 0.05));  // after a pause or a load: one step
}

float Curve(float v) { return v * std::fabs(v); }  // fine near the middle

// The game's own eye and pitch back in place, if nothing else moved the camera meanwhile.
void Undo(GameCamera& c, State& s) {
  if (!s.written) return;
  s.written = false;
  if (std::memcmp(&c.eye, s.our_eye, sizeof(s.our_eye)) || c.pitch != s.our_pitch) {
    s.share = 0;  // an event or a new battle: comes back from the game's place
    s.fresh = true;
    return;
  }
  c.eye.x = s.game_eye_xz[0];
  c.eye.z = s.game_eye_xz[1];
  c.eye.y = s.game_eye_y;
  c.pitch = s.game_pitch;
}

bool Clear(int index, const Vec& from, const Vec& to) {
  Vec hit{}, normal{};
  const auto blocked = reinterpret_cast<int(__cdecl*)(int, const Vec*, const Vec*, Vec*, Vec*)>(kBlocked.at);
  return blocked(index, &from, &to, &hit, &normal) == 0;
}

// The distance from the head belonging to an elevation: high is far, low is near.
float FarAt(float elevation) {
  const float up = std::sin(elevation);
  return kFar * (1 + up * (up > 0 ? 0.6f : 1.0f)) / (1 + 0.6f * std::sin(kUsual));
}
float HeightAt(float elevation) { return FarAt(elevation) * std::sin(elevation); }

// What has to be chosen for the height the camera has.
float ElevationFor(float height) {
  float low = kLowest, high = kHighest;
  for (int i = 0; i < 20; ++i) {
    const float middle = (low + high) / 2;
    (HeightAt(middle) < height ? low : high) = middle;
  }
  return (low + high) / 2;
}

float Ground(const Vec& above) { return reinterpret_cast<float(__cdecl*)(const Vec*)>(kGround.at)(&above); }

// k: the part of the way made in a sixtieth of a second.
float Follow(float from, float to, float k, float dt) { return to + (from - to) * std::pow(1 - k, dt * 60); }

// Puts the camera at the chosen height and has it look at the officer's head.
void Raise(int index, GameCamera& c, State& s, const float* officer, float dt) {
  if (!s.set && s.share <= 0) {
    s.fresh = true;
    return;
  }
  const Vec head{officer[0], officer[1] - kHead, officer[2], c.eye.w};
  const float dx = c.eye.x - head.x, dz = c.eye.z - head.z, flat = std::sqrt(dx * dx + dz * dz);
  if (!(flat > 1) || !(flat < 1e5f)) return;

  // Rising ground ahead lowers the camera and lets it look up, falling ground the other way round.
  Vec ahead{head.x - dx / flat * 300, head.y, head.z - dz / flat * 300, head.w};
  const float rise = Clear(index, head, ahead) ? std::clamp((Ground(head) - Ground(ahead)) * 0.5f, -kSlope, kSlope) : 0;
  if (s.fresh) {
    s.head_y = head.y;
    s.slope = rise;
    s.aim = c.pitch;
    s.fresh = false;
  }
  s.head_y = std::clamp(Follow(s.head_y, head.y, 1 / 30.0f, dt), head.y - 150, head.y + 150);
  s.slope = Follow(s.slope, rise, 1 / 30.0f, dt);

  const float nearer = FarAt(s.elevation) * std::cos(s.elevation) / (kFar * std::cos(kUsual));
  const Vec wanted{head.x + dx * nearer, s.head_y - HeightAt(s.elevation) + s.slope, head.z + dz * nearer, c.eye.w};
  const auto place = [&](float t) {
    return Vec{c.eye.x + (wanted.x - c.eye.x) * t, c.eye.y + (wanted.y - c.eye.y) * t, c.eye.z + (wanted.z - c.eye.z) * t, c.eye.w};
  };
  // As much of the way from the game's place, which can see the officer, as the walls and ceilings leave.
  float share = s.set ? 1.0f : 0.0f;
  if (share > 0) {
    const Vec from{head.x, std::min(head.y, c.eye.y), head.z, head.w};
    for (int i = 0; i < 3 && !Clear(index, from, place(share)); ++i) share = i == 2 ? 0 : share * 0.6f;
  }
  s.share += (share - s.share) * std::min(1.0f, dt * 12);
  if (std::fabs(share - s.share) < 0.002f) s.share = share;
  if (s.share <= 0) return;

  Vec eye = place(s.share), above = eye;
  above.y = std::min(eye.y, c.eye.y);
  const float ground = Ground(above);
  eye.y = std::min(eye.y, std::max(ground, above.y) - (ground > above.y ? kAboveGround : 0));
  const float ex = eye.x - head.x, ez = eye.z - head.z;
  const float look = -std::atan2(head.y - eye.y, std::sqrt(ex * ex + ez * ez)) + std::atan(s.slope / 500);
  s.aim = std::clamp(Follow(s.aim, look, 0.1f, dt), look - kLag, look + kLag);

  s.game_eye_xz[0] = c.eye.x;
  s.game_eye_xz[1] = c.eye.z;
  s.game_eye_y = c.eye.y;
  s.game_pitch = c.pitch;
  c.eye.x = eye.x;
  c.eye.y = eye.y;
  c.eye.z = eye.z;
  c.pitch += (s.aim - c.pitch) * s.share;
  std::memcpy(s.our_eye, &c.eye, sizeof(s.our_eye));
  s.our_pitch = c.pitch;
  s.written = true;
  reinterpret_cast<void(__cdecl*)(int)>(kLookAt.at)(index);
}

void Turn(GameCamera& c, const float* officer, float angle) {
  const float dx = c.eye.x - officer[0], dz = c.eye.z - officer[2];
  const float cs = std::cos(angle), sn = std::sin(angle);
  c.eye.x = officer[0] + dx * cs + dz * sn;  // atan2(x, z) grows by angle, as the yaw does
  c.eye.z = officer[2] + dz * cs - dx * sn;
  c.yaw += angle;
  if (c.yaw > kPi) c.yaw -= 2 * kPi;
  if (c.yaw < -kPi) c.yaw += 2 * kPi;
  c.wall_swing = 0;
}

// Before the game's step. Returns the time since the last one.
float Before(int index, const float* officer, bool guard) {
  GameCamera& c = Camera(index);
  State& s = g_state[index];
  const float dt = Seconds(s);
  Undo(c, s);
  float x = 0, y = 0;
  if (g_on.On() && c.event == 0) {
    gamepad::State pad;
    gamepad::Get(index == 0 ? 0 : index - 1, &pad);
    if (pad.connected) {
      x = Curve(pad.rx) * g_speed_x.Float() * (g_invert_x.On() ? -1 : 1);
      y = Curve(pad.ry) * g_speed_y.Float() * (g_invert_y.On() ? -1 : 1);
    }
  }
  s.idle = x != 0 || y != 0 ? 0 : s.idle + dt;
  if (!g_on.On() || g_speed_y.Float() <= 0) s.set = false;
  if (c.event != 0) {
    s.share = 0;  // afterwards from the game's place again
    s.fresh = true;
  }
  if (!g_on.On() || c.event != 0) return dt;
  if (y != 0) {  // stick down: look down, so the camera rises
    if (!s.set) {
      s.set = true;
      s.elevation = ElevationFor(officer[1] - kHead - c.eye.y);
    }
    s.elevation = std::clamp(s.elevation + y * kTilt * dt, kLowest, kHighest);
  }
  if (guard) return dt;
  if (x != 0) Turn(c, officer, x * kTurn * dt);
  g_hold_swing = s.idle < g_hold.Float() || s.idle == 0;
  return dt;
}

bool Usable(int index, const float* officer) {
  return !g_failed && index >= 0 && index < 3 && officer && (g_on.On() || g_state[index].written);
}

int Fault() {
  g_failed = true;
  g_hold_swing = 0;
  return EXCEPTION_EXECUTE_HANDLER;
}

// The game's own step runs outside the guards, so its faults stay its own.
bool SafeBefore(int index, const float* officer, bool guard, float* dt) {
  __try {
    *dt = Before(index, officer, guard);
    return true;
  } __except (Fault()) {
    LOG("camera: fault before the game's step, switched off");
    return false;
  }
}

void SafeAfter(int index, const float* officer, float dt) {
  __try {
    if (Camera(index).event == 0) Raise(index, Camera(index), g_state[index], officer, dt);
  } __except (Fault()) {
    LOG("camera: fault after the game's step, switched off");
  }
}

void LogFirst(int index, const float* officer) {
  static bool logged[3] = {};
  if (logged[index]) return;
  logged[index] = true;
  const GameCamera& c = Camera(index);
  LOG("camera: %d first step, eye %.0f %.0f %.0f, officer %.0f %.0f %.0f, yaw %.2f pitch %.2f", index, c.eye.x, c.eye.y, c.eye.z,
      officer[0], officer[1], officer[2], c.yaw, c.pitch);
}

void __cdecl Hook_Follow(int index, float* officer, float* angles, int mode, uint32_t attack) {
  float dt = 0;
  const bool ours = Usable(index, officer) && SafeBefore(index, officer, false, &dt);
  Follow_o(index, officer, angles, mode, attack);
  g_hold_swing = 0;
  if (!ours) return;
  LogFirst(index, officer);
  SafeAfter(index, officer, dt);
}

int __cdecl Hook_Guard(int index, float* officer, float* angles, int mode) {
  float dt = 0;
  const bool ours = Usable(index, officer) && SafeBefore(index, officer, true, &dt);
  const int result = Guard_o(index, officer, angles, mode);
  if (ours) SafeAfter(index, officer, dt);
  return result;
}

// eax angles, ecx camera, edx officer, two floats on the stack which the caller removes.
__declspec(naked) void Hook_Swing() {
  __asm {
    cmp dword ptr [g_hold_swing], 0
    je stock
    ret
  stock:
    jmp dword ptr [Swing_o]
  }
}

// When it is first switched on, at the start or from the menu. Until then the game is untouched.
void Arm(const settings::Setting&) {
  static bool done = false;
  if (done || !g_on.On()) return;
  done = true;
  if (!engine::Check({&kFollow, &kGuard, &kSwing, &kLookAt, &kGround, &kBlocked})) return;
  engine::Hook(kSwing, reinterpret_cast<void*>(&Hook_Swing), &Swing_o);
  engine::Hook(kGuard, reinterpret_cast<void*>(&Hook_Guard), reinterpret_cast<void**>(&Guard_o));
  engine::Hook(kFollow, reinterpret_cast<void*>(&Hook_Follow), reinterpret_cast<void**>(&Follow_o));
}

}  // namespace

void Install() {
  g_on.changed = &Arm;
  for (settings::Setting* s : {&g_on, &g_speed_x, &g_speed_y, &g_invert_x, &g_invert_y, &g_hold}) settings::Register(*s);
  Arm(g_on);
}

}  // namespace dw5::camera
