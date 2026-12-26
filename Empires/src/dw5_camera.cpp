// The battle camera: up and down with the right stick, distance, height and field of view. The same camera as in Dynasty Warriors 5 on the
// PC; Overhaul/src/game/camera.cpp tells the story. Left and right is the work of the port itself (dw5e_camera.cpp).
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
//
// What the stick sets is a height over the officer's head. A high camera stands further back and a low one closer, the eye follows the
// ground slowly and the view the head a little faster, so the officer is always in the picture. Our place is put in after the game's step
// and taken out again before the next one: the game only ever sees its own.
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "dw5_wide.h"

REXCVAR_DEFINE_DOUBLE(dw5_camera_tilt, 1.0, "Dynasty Warriors 5", "Right stick up and down: speed of the camera, 1 is 120 degrees a second; 0 off").range(0, 4);
REXCVAR_DEFINE_BOOL(dw5_camera_tilt_invert, false, "Dynasty Warriors 5", "Right stick up lets the camera rise");
REXCVAR_DEFINE_DOUBLE(dw5_camera_distance, 1.0, "Dynasty Warriors 5", "Distance of the battle camera to the officer, as a multiple of the game's own").range(0.5, 3);
REXCVAR_DEFINE_DOUBLE(dw5_camera_height, 0.0, "Dynasty Warriors 5", "Degrees the battle camera stands higher over the officer than the game's own").range(-15, 40);
REXCVAR_DEFINE_DOUBLE(dw5_camera_fov, 1.0, "Dynasty Warriors 5", "Field of view of the battle camera: multiplies the tangent of half the angle").range(0.5, 2);
REXCVAR_DEFINE_DOUBLE(dw5_camera_hold, 1.5, "Dynasty Warriors 5", "Seconds after the right stick is let go until the game's camera swings behind the officer again").range(0, 60);

// The game's own: height of the ground under a point; is something between two points; the point a view looks at, from its angles.
REX_EXTERN(__imp__sub_8211DA30);
REX_EXTERN(__imp__sub_8211E118);
REX_EXTERN(__imp__sub_822AA058);

namespace {

// Centimetres or so, y points down.
struct Vec {
  float x, y, z, w;
};

constexpr uint32_t kViews = 0x82846FD0, kStride = 0x100;  // 0 for one player, 1 and 2 the two halves
constexpr uint32_t kPitch = 0x20, kEye = 0x30, kEvent = 0xA8, kAngle = 0x98;
constexpr uint32_t kPad = 0x82AAB2E8, kPadSize = 236, kRightX = 0x18, kRightY = 0x1C;  // the game's pads; 0..255, up is low

constexpr float kPi = 3.14159265f, kDegree = kPi / 180;
constexpr float kTilt = 120 * kDegree;                      // a second, stick held fully
constexpr float kLowest = -15 * kDegree, kHighest = 55 * kDegree;
constexpr float kHead = 39;                                 // above the officer's position, where the game's camera looks too
constexpr float kFar = 523, kUsual = 0.3f;                  // the game's own distance and elevation at rest
constexpr float kLag = 4 * kDegree;                         // the view stays this close to the head
constexpr float kSlope = 50, kAboveGround = 40;

struct State {
  bool set = false;     // a height was chosen with the stick
  float elevation = 0;  // the choice
  float share = 0;      // how much of ours is shown: walls take it away, eased
  bool fresh = true;    // the followers below start anew
  float head_y = 0, slope = 0, aim = 0;
  bool written = false;  // the view holds our eye and pitch
  Vec game_eye{}, our_eye{};
  float game_pitch = 0, our_pitch = 0;
  Vec last_eye{};  // as the last step in a battle left it
  std::chrono::steady_clock::time_point last{};
  float idle = 1e9f;  // seconds since the stick was used
};
State g_state[3];
bool g_hold_swing = false;

float Load(const uint8_t* base, uint32_t at) {
  uint32_t v;
  std::memcpy(&v, base + at, 4);
  return std::bit_cast<float>(std::byteswap(v));
}
void Store(uint8_t* base, uint32_t at, float f) {
  const uint32_t v = std::byteswap(std::bit_cast<uint32_t>(f));
  std::memcpy(base + at, &v, 4);
}
Vec LoadVec(const uint8_t* base, uint32_t at) { return {Load(base, at), Load(base, at + 4), Load(base, at + 8), Load(base, at + 12)}; }
void StoreVec(uint8_t* base, uint32_t at, const Vec& v) { Store(base, at, v.x), Store(base, at + 4, v.y), Store(base, at + 8, v.z), Store(base, at + 12, v.w); }
bool Same(const Vec& a, const Vec& b) { return !std::memcmp(&a, &b, 12); }
bool Event(const uint8_t* base, uint32_t view) { return base[view + kEvent] || base[view + kEvent + 1]; }  // a scripted camera is running

// Calls into the game, with room for what they need on its stack.
struct Game {
  PPCContext ctx;
  uint8_t* base;
  uint32_t room;
  Game(const PPCContext& c, uint8_t* b) : ctx(c), base(b) {
    ctx.r1.u64 = (ctx.r1.u32 - 0x100) & ~0xFu;
    room = ctx.r1.u32 + 0x80;
  }
  float Ground(const Vec& above) {
    StoreVec(base, room, above);
    ctx.r3.u64 = room;
    __imp__sub_8211DA30(ctx, base);
    return static_cast<float>(ctx.f1.f64);
  }
  bool Clear(int index, const Vec& from, const Vec& to) {
    StoreVec(base, room, from), StoreVec(base, room + 0x10, to);
    ctx.r3.u64 = index, ctx.r4.u64 = room, ctx.r5.u64 = room + 0x10, ctx.r6.u64 = room + 0x20, ctx.r7.u64 = room + 0x30;
    __imp__sub_8211E118(ctx, base);
    return ctx.r3.u32 == 0;
  }
  void LookAt(int index) {
    ctx.r3.u64 = index;
    __imp__sub_822AA058(ctx, base);
  }
};

float Axis(const uint8_t* base, int pad, uint32_t field) {
  const float v = (base[kPad + pad * kPadSize + field + 3] - 127.0f) / 128;
  const float past = std::max(0.f, std::fabs(v) - 0.2f) / 0.8f;
  return std::copysign(std::min(1.f, past), v);
}

// The distance from the head belonging to an elevation: high is far, low is near.
float FarAt(float elevation) {
  const float up = std::sin(elevation);
  return kFar * (1 + up * (up > 0 ? 0.6f : 1.0f)) / (1 + 0.6f * std::sin(kUsual));
}
float HeightAt(float elevation) { return FarAt(elevation) * std::sin(elevation); }
float ElevationFor(float height) {
  float low = kLowest, high = kHighest;
  for (int i = 0; i < 20; ++i) {
    const float middle = (low + high) / 2;
    (HeightAt(middle) < height ? low : high) = middle;
  }
  return (low + high) / 2;
}

// k: the part of the way made in a sixtieth of a second.
float Follow(float from, float to, float k, float dt) { return to + (from - to) * std::pow(1 - k, dt * 60); }

// Puts the camera at the chosen height and has it look at the officer's head.
void Raise(Game& game, int index, uint32_t view, State& s, const Vec& officer, float dt) {
  uint8_t* base = game.base;
  const float times = static_cast<float>(REXCVAR_GET(dw5_camera_distance)), more = static_cast<float>(REXCVAR_GET(dw5_camera_height)) * kDegree;
  const bool ours = s.set || std::fabs(times - 1) > 1e-3f || std::fabs(more) > 1e-3f;
  if (!ours && s.share <= 0) {
    s.fresh = true;
    return;
  }
  const Vec at = LoadVec(base, view + kEye);
  const float pitch = Load(base, view + kPitch);
  const Vec head{officer.x, officer.y - kHead, officer.z, at.w};
  const float dx = at.x - head.x, dz = at.z - head.z, flat = std::sqrt(dx * dx + dz * dz);
  if (!(flat > 1) || !(flat < 1e5f)) return;

  // Rising ground ahead lowers the camera and lets it look up, falling ground the other way round.
  const Vec ahead{head.x - dx / flat * 300, head.y, head.z - dz / flat * 300, head.w};
  const float rise = s.set && game.Clear(index, head, ahead) ? std::clamp((game.Ground(head) - game.Ground(ahead)) * 0.5f, -kSlope, kSlope) : 0;
  if (s.fresh) s.head_y = head.y, s.slope = rise, s.aim = pitch, s.fresh = false;
  s.head_y = std::clamp(Follow(s.head_y, head.y, 1 / 30.0f, dt), head.y - 150, head.y + 150);
  s.slope = Follow(s.slope, rise, 1 / 30.0f, dt);

  float nearer, height;  // of the way to the side; over the head
  if (s.set) {
    nearer = FarAt(s.elevation) * std::cos(s.elevation) / (kFar * std::cos(kUsual)) * times;
    height = HeightAt(s.elevation) * times;
  } else {
    const float up = std::clamp(std::atan2(head.y - at.y, flat) + more, kLowest, 75 * kDegree), far = std::hypot(head.y - at.y, flat) * times;
    nearer = far * std::cos(up) / flat;
    height = far * std::sin(up) + head.y - s.head_y;  // the game follows the head already
  }
  const Vec wanted{head.x + dx * nearer, s.head_y - height + s.slope, head.z + dz * nearer, at.w};
  const auto place = [&](float t) { return Vec{at.x + (wanted.x - at.x) * t, at.y + (wanted.y - at.y) * t, at.z + (wanted.z - at.z) * t, at.w}; };
  // As much of the way from the game's place, which can see the officer, as walls and ceilings leave.
  float share = ours ? 1.f : 0.f;
  if (share > 0) {
    const Vec from{head.x, std::min(head.y, at.y), head.z, head.w};
    for (int i = 0; i < 3 && !game.Clear(index, from, place(share)); ++i) share = i == 2 ? 0 : share * 0.6f;
  }
  s.share += (share - s.share) * std::min(1.0f, dt * 12);
  if (std::fabs(share - s.share) < 0.002f) s.share = share;
  if (s.share <= 0) return;

  Vec eye = place(s.share), above = eye;
  above.y = std::min(eye.y, at.y);
  const float ground = game.Ground(above);
  eye.y = std::min(eye.y, std::max(ground, above.y) - (ground > above.y ? kAboveGround : 0));
  const float ex = eye.x - head.x, ez = eye.z - head.z;
  const float look = -std::atan2(head.y - eye.y, std::sqrt(ex * ex + ez * ez)) + std::atan(s.slope / 500);
  s.aim = std::clamp(Follow(s.aim, look, 0.1f, dt), look - kLag, look + kLag);
  if (!std::isfinite(eye.x + eye.y + eye.z + s.aim)) {
    s = {};
    return;
  }
  s.game_eye = at, s.game_pitch = pitch;
  s.our_eye = eye, s.our_pitch = pitch + (s.aim - pitch) * s.share;
  StoreVec(base, view + kEye, s.our_eye);
  Store(base, view + kPitch, s.our_pitch);
  s.written = true;
  game.LookAt(index);
}

// The game's own eye and pitch back in place, if nothing else moved the view meanwhile.
void Undo(uint8_t* base, uint32_t view, State& s) {
  if (!s.written) return;
  s.written = false;
  if (!Same(LoadVec(base, view + kEye), s.our_eye) || Load(base, view + kPitch) != s.our_pitch) {
    s.share = 0, s.fresh = true;  // an event or a new battle: comes back from the game's place
    return;
  }
  StoreVec(base, view + kEye, s.game_eye);
  Store(base, view + kPitch, s.game_pitch);
}

float Before(uint8_t* base, int index, uint32_t view, const Vec& officer) {
  State& s = g_state[index];
  const auto now = std::chrono::steady_clock::now();
  const float dt = std::clamp(std::chrono::duration<float>(now - s.last).count(), 0.f, 0.05f);
  s.last = now;
  Undo(base, view, s);
  const float speed = static_cast<float>(REXCVAR_GET(dw5_camera_tilt));
  if (speed <= 0) s.set = false;
  if (Event(base, view)) {
    s.share = 0, s.fresh = true;
    return dt;
  }
  const int pad = index == 0 ? 0 : index - 1;
  const float x = Axis(base, pad, kRightX), y = Axis(base, pad, kRightY) * std::fabs(Axis(base, pad, kRightY)) * speed * (REXCVAR_GET(dw5_camera_tilt_invert) ? -1.f : 1.f);
  s.idle = x != 0 || y != 0 ? 0 : s.idle + dt;
  if (y != 0) {  // stick down: look down, so the camera rises
    if (!s.set) {
      s.set = true;
      s.elevation = ElevationFor(officer.y - kHead - Load(base, view + kEye + 4)) + static_cast<float>(REXCVAR_GET(dw5_camera_height)) * kDegree;
    }
    s.elevation = std::clamp(s.elevation + y * kTilt * dt, kLowest, kHighest);
  }
  return dt;
}

void Step(PPCContext& ctx, uint8_t* base, PPCFunc* original, bool guard) {
  dw5wide::Step();
  const int index = static_cast<int>(ctx.r3.u32);
  if (index < 0 || index > 2 || !ctx.r4.u32) return original(ctx, base);
  const uint32_t view = kViews + index * kStride;
  const Vec officer = LoadVec(base, ctx.r4.u32);
  State& s = g_state[index];
  const float dt = Before(base, index, view, officer);
  Game game(ctx, base);
  g_hold_swing = !guard && s.idle < REXCVAR_GET(dw5_camera_hold);
  original(ctx, base);
  g_hold_swing = false;
  if (!Event(base, view)) Raise(game, index, view, s, officer, dt);
  s.last_eye = LoadVec(base, view + kEye);
  static bool told = false;
  if (!told) {
    told = true;
    REXLOG_INFO("dw5: first step of the battle camera, eye {:.0f} {:.0f} {:.0f}, officer {:.0f} {:.0f} {:.0f}", s.last_eye.x, s.last_eye.y, s.last_eye.z, officer.x, officer.y, officer.z);
  }
}

}  // namespace

REX_EXTERN(__imp__sub_822AE118);
REX_HOOK_RAW(sub_822AE118) { Step(ctx, base, &__imp__sub_822AE118, false); }  // follows the officer

REX_EXTERN(__imp__sub_822AE258);
REX_HOOK_RAW(sub_822AE258) { Step(ctx, base, &__imp__sub_822AE258, true); }  // back behind the officer who guards

REX_EXTERN(__imp__sub_822AC520);
REX_HOOK_RAW(sub_822AC520) {  // the game's own swing
  if (!g_hold_swing) __imp__sub_822AC520(ctx, base);
}

// A battle's camera is known by its place: scenes and menus move it elsewhere. A wide picture shows more in all of them.
static void WithAngle(PPCContext& ctx, uint8_t* base, PPCFunc* original) {
  const uint32_t index = ctx.r3.u32, view = kViews + index * kStride;
  if (index > 2) return original(ctx, base);
  const bool ours = !Event(base, view) && Same(LoadVec(base, view + kEye), g_state[index].last_eye);
  const float times = (ours ? static_cast<float>(REXCVAR_GET(dw5_camera_fov)) : 1.f) * dw5wide::Now().x;
  dw5wide::g_view = true;
  if (std::fabs(times - 1) < 1e-3f) {
    original(ctx, base);
  } else {
    const float a = Load(base, view + kAngle), b = Load(base, view + kAngle + 4);
    const float half = (a + b) * kDegree * 2 / 3;  // the game takes two thirds of the sum as half the angle to the side
    Store(base, view + kAngle, std::atan(std::tan(half) * times) / kDegree * 1.5f - b);
    original(ctx, base);
    Store(base, view + kAngle, a);
  }
  dw5wide::g_view = false;
}

REX_EXTERN(__imp__sub_822AA558);
REX_HOOK_RAW(sub_822AA558) { WithAngle(ctx, base, &__imp__sub_822AA558); }  // the matrices of a view

REX_EXTERN(__imp__sub_822A9AA8);
REX_HOOK_RAW(sub_822A9AA8) { WithAngle(ctx, base, &__imp__sub_822A9AA8); }  // its angle, for what looks for the ground it shows
