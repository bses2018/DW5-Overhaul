// The arithmetic of the camera, the display and the shadows on made-up game data, at the game's own
// addresses, with small stand-ins for the game functions the modules call. No window, no Direct3D.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "game/camera.cpp"
#include "game/display.cpp"
#include "game/distance.cpp"
#include "game/effects.cpp"
#include "game/minimap.cpp"
#include "game/shadows.cpp"
#include "game/wide_labels.h"
#include "input/stick_clicks.h"

namespace {

dw5::gamepad::State g_pad;
int g_failed = 0;
void Check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_failed;
}
bool Near(float a, float b, float by = 0.01f) { return std::fabs(a - b) <= by; }

uint8_t g_space[0x500000];  // covers the addresses used below, see CMakeLists.txt
bool Page(uintptr_t at) {
  const auto from = reinterpret_cast<uintptr_t>(g_space);
  DWORD old = 0;
  return at >= from && at + 0x10000 <= from + sizeof(g_space) &&
         VirtualProtect(reinterpret_cast<void*>(at), 0x10000, PAGE_EXECUTE_READWRITE, &old);
}
void Jump(uintptr_t at, void* to) {
  *reinterpret_cast<uint8_t*>(at) = 0xE9;
  *reinterpret_cast<int32_t*>(at + 1) = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - at - 5);
}

using dw5::camera::Vec;
int g_blocked = 0;
float g_ground = 0;
int __cdecl StandInBlocked(int, const Vec*, const Vec*, Vec*, Vec*) { return g_blocked; }
float __cdecl StandInGround(const Vec*) { return g_ground; }
int g_looked = 0;
void __cdecl StandInLook(int) { ++g_looked; }

// Where the officer is in the picture: along the view, and to its lower side.
void Seen(const dw5::camera::GameCamera& c, const float* officer, float* ahead, float* side, float* down) {
  const float d[3] = {officer[0] - c.eye.x, officer[1] - c.eye.y, officer[2] - c.eye.z};
  const float sy = std::sin(c.yaw), cy = std::cos(c.yaw), sp = std::sin(c.pitch), cp = std::cos(c.pitch);
  *ahead = d[0] * sy * cp - d[1] * sp + d[2] * cy * cp;
  *side = d[0] * cy - d[2] * sy;
  *down = d[0] * sy * sp + d[1] * cp + d[2] * cy * sp;
}

float Distance(const dw5::camera::GameCamera& c, const float* o) {
  return std::sqrt((c.eye.x - o[0]) * (c.eye.x - o[0]) + (c.eye.y - o[1]) * (c.eye.y - o[1]) + (c.eye.z - o[2]) * (c.eye.z - o[2]));
}

void TestCamera() {
  using namespace dw5::camera;
  const float officer[4] = {1000, -200, 3000, 1};
  GameCamera& c = Camera(0);
  c.eye = {1000, -340, 2400, 1};
  c.yaw = 0;
  c.pitch = -0.2f;
  float a0, s0, d0, a1, s1, d1;
  Seen(c, officer, &a0, &s0, &d0);
  Turn(c, officer, kPi / 2);
  Seen(c, officer, &a1, &s1, &d1);
  Check(Near(c.eye.x, 400, 0.1f) && Near(c.eye.z, 3000, 0.1f) && Near(c.yaw, kPi / 2), "camera: a right turn puts the eye to the left");
  Check(Near(a0, a1, 0.1f) && Near(s0, s1, 0.1f) && Near(d0, d1, 0.1f), "camera: the officer stays in place while turning");

  State& s = g_state[0];
  c.eye = {400, -386, 3000, 1};  // as the log of a battle has it: 186 up, 600 away, looking at the head
  c.pitch = -std::atan2(186.0f - kHead, 600.0f);
  const GameCamera before = c;
  const float step = 1 / 60.0f;
  // The game's step in between leaves everything as it was.
  const auto run = [&](int n) {
    for (int i = 0; i < n; ++i) Undo(c, s), Raise(0, c, s, officer, step);
  };
  const auto over = [&] { return officer[1] - kHead - c.eye.y; };
  const auto flat = [&] { return std::hypot(c.eye.x - officer[0], c.eye.z - officer[2]); };
  const float head[4] = {officer[0], officer[1] - kHead, officer[2], 1};
  s = {};
  run(10);
  Check(!std::memcmp(&c, &before, sizeof(c)), "camera: untouched until the stick is used");
  Check(Near(HeightAt(ElevationFor(150)), 150, 0.1f) && Near(HeightAt(ElevationFor(-60)), -60, 0.1f), "camera: takes over at the height it finds");
  s.set = true;
  s.elevation = ElevationFor(over());
  run(120);
  Check(Near(c.eye.y, before.eye.y, 0.5f) && Near(c.pitch, before.pitch, 0.02f) && Near(flat(), 600, 12), "camera: taking over does not move the picture");
  const auto held = [&](float degrees) {
    s = {};
    c = before;
    s.set = true;
    s.elevation = degrees * kPi / 180;
    run(400);
    Seen(c, head, &a1, &s1, &d1);
    std::printf("      %3.0f degrees: %.0f over the head, %.0f away, pitch %.2f\n", degrees, over(), flat(), c.pitch);
    return Near(over(), HeightAt(s.elevation), 0.5f) && Near(d1, 0, 1) && Near(s1, 0, 0.5f);
  };
  Check(held(0) && Near(over(), 0, 0.5f), "camera: level with the head");
  const float level = Distance(c, head);
  Check(held(-15) && Distance(c, head) < level * 0.8f && c.pitch > 0, "camera: low is near, looking up at the officer");
  Check(held(55) && Distance(c, head) > level * 1.2f, "camera: high is far, the head stays in the middle");
  Check(g_looked > 100, "camera: the look-at point is made again");
  // Running away from it: the height stays, the view flattens.
  const float high = over(), down = c.pitch;
  Undo(c, s);
  Check(!std::memcmp(&c, &before, sizeof(c)) && !s.written, "camera: the game gets its own place back exactly");
  c.eye.x = officer[0] - 900;
  run(300);
  Check(Near(over(), high, 0.5f) && c.pitch > down + 0.1f, "camera: the height is held, not the angle");
  // The officer drops 100: the eye comes after slowly, the view at once.
  float lower[4] = {officer[0], officer[1] + 100, officer[2], 1};
  const float eye_y = c.eye.y;
  Undo(c, s), Raise(0, c, s, lower, step);
  const float first = c.eye.y - eye_y;
  for (int i = 0; i < 300; ++i) Undo(c, s), Raise(0, c, s, lower, step);
  Check(first < 5 && Near(c.eye.y - eye_y, 100, 1), "camera: follows a change of height softly");
  c.eye.x += 1;
  const GameCamera moved = c;
  Undo(c, s);
  Check(!std::memcmp(&c, &moved, sizeof(c)) && s.share == 0 && s.set, "camera: a camera moved by the game is left alone, the choice is kept");

  g_ground = -200;
  Check((held(-15), c.eye.y <= -200 - kAboveGround + 0.01f), "camera: stays above the ground");
  g_ground = 0;
  s = {};
  s.set = true;
  s.elevation = 0.9f;
  c = before;
  g_blocked = 1;
  run(60);
  Check(!std::memcmp(&c, &before, sizeof(c)), "camera: not into a wall");
  g_blocked = 0;

  // The whole step, through the pad.
  dw5::settings::Set(g_on, 1);
  s = {};
  c = before;
  g_pad = {};
  g_pad.connected = true;
  g_pad.rx = 1;
  float dt = Before(0, officer, false);
  Sleep(30);
  dt = Before(0, officer, false);
  Check(dt > 0.02f && dt <= 0.05f && Near(c.yaw - before.yaw, kTurn * dt, 1e-3f) && g_hold_swing == 1, "camera: stick right turns right and holds the swing");
  g_pad.rx = 0;
  s.idle = 5;
  Before(0, officer, false);
  Check(g_hold_swing == 0, "camera: the swing comes back later");
  Check(!s.set, "camera: turning alone leaves the height to the game");
  g_pad.ry = -1;
  Sleep(20);
  Before(0, officer, false);
  Check(s.set && HeightAt(s.elevation) < officer[1] - kHead - c.eye.y, "camera: stick up looks up");
  g_pad.ry = 1;
  for (int i = 0; i < 60; ++i) Sleep(15), Before(0, officer, true);
  Check(Near(s.elevation, kHighest, 1e-4f), "camera: stops at the highest angle, guarding does not reset it");
  c.event = 1;
  c.yaw = 1;
  g_pad.rx = 1;
  Sleep(20);
  Before(0, officer, false);
  Check(c.yaw == 1, "camera: scripted cameras are not turned");
}

float g_seen_angle[2];
void __cdecl StandInProjection(int camera) { std::memcpy(g_seen_angle, reinterpret_cast<float*>(0x898FC8 + camera * 0x100), 8); }

// Where a corner given in units of 512 x 448 comes out on the picture.
void Arrive(int x, int y, int* right, int* down) {
  using namespace dw5::display;
  uint8_t packet[0x40];
  Hook_Piece(packet, x, y - 24, 0, 24, 24, 0, 0, 0, 0, 0, 0);
  const uint16_t p = *reinterpret_cast<uint16_t*>(packet + 0x28), q = *reinterpret_cast<uint16_t*>(packet + 0x3A);
  const float px = (p >> 4) - 2048.0f + (p & 15) / 16.0f, py = (q >> 4) - 2048.0f + (q & 15) / 16.0f;
  int sx, sy;
  __asm {
    fld px
    call ToScreenX
    mov sx, eax
    fld py
    call ToScreenY
    mov sy, eax
  }
  *right = sx, *down = sy;
}

// One upright piece in units of the 512x448 layout, over a w x h picture.
dw5::layout::Quad Piece(float x0, float y0, float x1, float y1, int w, int h, float du = 0.5f, uint32_t c0 = 0x80808080, uint32_t c1 = 0x80808080) {
  const float ux = w / 512.0f, uy = h / 448.0f;
  return {{{x0 * ux, y0 * uy, 0, 0, c0}, {x1 * ux, y0 * uy, du, 0, c1}, {x0 * ux, y1 * uy, 0, du, c0}, {x1 * ux, y1 * uy, du, du, c1}}};
}

struct Size2 {
  int w, h;
};

void TestLayout() {
  using namespace dw5::layout;
  const int sizes[][2] = {{1920, 1200}, {1920, 1080}, {3440, 1440}, {5120, 1440}, {3840, 2160}};
  for (const auto& size : sizes) {
    const int w = size[0], h = size[1];
    const Screen s = MakeScreen(w, h, 100);
    const float left = (w - h * 4 / 3.0f) / 2, right = w - left;  // the 4:3 frame
    std::printf("      %dx%d, frame %.0f to %.0f\n", w, h, left, right);
    Quad out[kMost];
    const auto box = [&](int n, float* x0, float* x1) {
      *x0 = 1e9f, *x1 = -1e9f;
      for (int i = 0; i < n; ++i)
        for (const Corner& c : out[i].p) *x0 = std::min(*x0, c.x), *x1 = std::max(*x1, c.x);
    };
    float x0, x1;
    int n = Arrange(Piece(100, 50, 200, 90, w, h), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    Check(n == 1 && Near((x1 - x0) / h, 100 / 512.0f * 4 / 3, 1e-3f), "layout: a label keeps its proportions");
    Check(Arrange(Piece(-160, 50, 0, 80, w, h), true, s, Side::kNone, out) == 0 && Arrange(Piece(512, 50, 640, 80, w, h), true, s, Side::kNone, out) == 0,
          "layout: what is parked outside stays hidden");
    n = Arrange(Piece(0, 0, 512, 448, w, h), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    Check(n == 1 && x0 <= 0 && x0 > -w / 250.0f && x1 >= w && x1 < w + w / 250.0f, "layout: a background covers the picture, its outermost half texel stays outside");
    // The band of the weapon cards, with its corners as the game makes them; a card's place in it.
    Quad band = Piece(0, 294, 512, 415, w, h, 1);
    for (int i = 0; i < 4; ++i) band.p[i].u = i & 1 ? 511.5f / 512 : 0.5f / 512, band.p[i].v = i & 2 ? 103.5f / 128 : 0.5f / 128;
    n = Arrange(band, true, s, Side::kNone, out);
    box(n, &x0, &x1);
    bool joined = n == 3 && Near(out[0].p[0].x, left, 0.5f) && Near(out[0].p[1].x, right, 0.5f);
    for (int i = 1; i < n; ++i) joined &= out[i].p[0].u == out[i].p[1].u && out[i].p[0].v == band.p[0].v && out[i].p[2].v == band.p[2].v;
    Check(joined && Near(x0, 0, 0.5f) && Near(x1, static_cast<float>(w), 0.5f), "layout: the band of the weapon cards stays with them, its ends reach the edges");
    band = Piece(0, 294, 512, 415, w, h, 1);
    for (int i = 0; i < 4; ++i) band.p[i].v = i & 2 ? 0.5f : 0;
    n = Arrange(band, true, s, Side::kNone, out);
    Check(n == 1, "layout: any other strip across the picture is drawn over all of it");
    n = Arrange(Piece(493, 107, 512, 448, w, h, 0.018f), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    Check(n == 1 && Near(x0, 493 / 512.0f * w, 0.5f) && Near(x1, static_cast<float>(w), 0.5f), "layout: the second tile of moving clouds follows the first");
    Check(Arrange(Piece(-24, 94, 8, 128, w, h), false, s, Side::kNone, out) == 0, "layout: the soft edge of a parked menu is not shown");
    n = Arrange(Piece(0, 0, 104, 84, w, h, 0.15f), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    Check(n == 1 && Near(x0, left, 0.5f), "layout: the ornament at the title is there once");
    n = Arrange(Piece(-40, 20, 472, 440, w, h), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    Check(n == 1 && Near(x1, 472 / 512.0f * w, 0.5f), "layout: moving layers of a background keep together");
    n = Arrange(Piece(0, 150, 172, 200, w, h, 0.005f), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    Check(n == 2 && Near(x0, 0, 0.5f) && Near(x1, left + 172 / 512.0f * (right - left), 0.5f), "layout: a panel reaches the real edge");
    n = Arrange(Piece(340, 150, 512, 200, w, h, 0.005f), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    Check(n == 2 && Near(x1, static_cast<float>(w), 0.5f), "layout: at the right side too");
    n = Arrange(Piece(0, 60, 300, 240, w, h), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    bool whole = true;
    for (int i = 1; i < n; ++i) whole &= Near(out[i].p[1].x, i == 1 ? out[0].p[0].x : out[i - 1].p[0].x, 0.01f) && Near(out[i].p[1].u, i == 1 ? out[0].p[0].u : out[i - 1].p[0].u, 1e-4f);
    Check((w * 9 > h * 16 ? n >= 2 : n == 1) && Near(x0, 0, 0.5f) && whole, "layout: a picture is made wider, then goes on as its mirror image, without a seam");
    n = Arrange(Piece(-50, 60, 78, 88, w, h), true, s, Side::kNone, out);
    box(n, &x0, &x1);
    const uint32_t full = Piece(-50, 60, 78, 88, w, h).p[0].c >> 24, now = out[0].p[0].c >> 24;
    Check(n == 1 && Near(x0, left - 50 / 512.0f * (right - left), 0.5f) && Near(out[0].p[0].u, 0, 1e-4f) && now > 0 && now <= full,
          "layout: a label slides out over the edge of the frame, whole");
    n = Arrange(Piece(-100, 60, 28, 88, w, h), true, s, Side::kNone, out);
    Check(n == 1 && (out[0].p[0].c >> 24) < now, "layout: and fades on the way");
    Check(Arrange(Piece(-110, 60, 18, 88, w, h), true, s, Side::kNone, out) == 0, "layout: a sliver of a parked one is not to be seen");
    for (const auto& c : {std::array{-12.8f, 498.8f}, std::array{498.8f, 512.0f}}) {
      n = Arrange(Piece(c[0], 130.7f, c[1], 448, w, h), true, s, Side::kNone, out);
      box(n, &x0, &x1);
      Check(n == 1 && Near(x0, c[0] / 512 * w, 0.5f) && Near(x1, c[1] / 512 * w, 0.5f), "layout: the lowest clouds cover the picture as the others do");
    }
    // A row of the battle preparation, as recorded: 163 wide and a soft end of 40; and a panel at the right.
    Bars bars;
    float before = 0;
    bool one = true, grows = true;
    for (int pass = 0; pass < 2; ++pass)
      for (const float at : {-176.0f, -150.0f, -58.8f, -6.0f, 0.0f}) {
        const Quad row[2] = {Piece(at, 131.5f, at + 162.8f, 165.7f, w, h), Piece(at + 162.8f, 131.5f, at + 202.8f, 165.7f, w, h)};
        Quad a[kMost], c[kMost];
        const float first = bars.Of(row[0], false, s), second = bars.Of(row[1], false, s);
        const int na = Arrange(row[0], false, s, Side::kNone, a, first), nc = Arrange(row[1], false, s, Side::kNone, c, second);
        if (pass == 0) continue;  // seen for the first time
        if (at == -176.0f) before = 0;
        one &= Near(first, second, 1e-4f);
        float reach = 1e9f;
        for (int i = 0; i < na; ++i) reach = std::min(reach, a[i].p[0].x);
        for (int i = 0; i < nc; ++i) reach = std::min(reach, c[i].p[0].x);
        one &= first == 0 ? na + nc == 0 : Near(reach, 0, 0.5f);
        grows &= second >= before;
        before = second;
      }
    Check(one && grows && before == 1, "layout: a bar of two pieces slides in as one, always from the real edge");
    bars.Of(Piece(400, 95.6f, 440, 123.6f, w, h), false, s), bars.Of(Piece(440, 95.6f, 528, 123.6f, w, h), false, s);
    const float end = bars.Of(Piece(494.8f, 95.6f, 534.8f, 123.6f, w, h), false, s);
    Check(end < 0.05f && bars.Of(Piece(534.8f, 95.6f, 622.8f, 123.6f, w, h), false, s) == end, "layout: the soft end at the right knows of its panel");
    n = Arrange(Piece(0, 360, 96, 448, w, h), true, s, Side::kLeft, out);
    box(n, &x0, &x1);
    Check(n == 1 && Near(x0, 0, 0.5f), "layout: gauges stand at the left edge");
    n = Arrange(Piece(388, 77, 484, 189, w, h), true, s, Side::kRight, out);
    box(n, &x0, &x1);
    Check(n == 1 && Near(w - x1, 28 / 512.0f * (right - left), 0.5f), "layout: the map stands at the right edge");
  }
  // The skill cards of Destiny Mode, 112 units each from 32 on: the 2D layer has 2.5 pixels to the unit, a packet
  // holds -2048 to 2047 of them, and the last card ends at 928 units.
  for (const auto& size : {Size2{3840, 2160}, Size2{1280, 960}}) {
    Screen s = MakeScreen(size.w, size.h, 100);
    s.turn = 4096 * size.w / 1280.0f;
    Quad out[kMost];
    int shown = 0, wrapped = 0;
    for (int k = 0; k < 8; ++k) {
      const float x0 = 32 + 112.0f * k, x1 = x0 + 112;
      const auto held = [](float x) { return x * 2.5f >= 2048 ? x - 4096 / 2.5f : x; };
      Quad q = Piece(held(x0), 62, held(x1), 248, size.w, size.h);
      wrapped += Unwrap(q, s);
      shown += Arrange(q, true, s, Side::kNone, out) > 0;
    }
    Check(wrapped == 1 && shown == 5, "layout: a card far to the right does not come back over the whole picture");
    if (size.w == 3840) {  // room for 85 units more: the fifth card fits beside the 4:3 picture, the seventh does not
      const int n = Arrange(Piece(480, 62, 592, 248, size.w, size.h), true, s, Side::kRow, out);
      const float unit = size.h * 4 / 3.0f / 512, middle = size.w / 2.0f;
      Check(n == 1 && Near(out[0].p[0].x, middle + 224 * unit, 0.5f) && Near(out[0].p[1].x, middle + 336 * unit, 0.5f) &&
                out[0].p[0].c == 0x80808080 && Arrange(Piece(704, 62, 816, 248, size.w, size.h), true, s, Side::kRow, out) == 0,
            "layout: the next card of a row stands whole beside the 4:3 picture");
    }
    Quad mirrored = Piece(500, 0, 12, 448, size.w, size.h);
    Check(!Unwrap(mirrored, s), "layout: a mirrored picture stays one");
  }
  const Screen narrow = MakeScreen(5120, 1440, 16 / 9.0f);
  Check(Near(narrow.anchored, (2560 - 1920) / 2.0f, 0.5f), "layout: a 16:9 frame on a 32:9 display");
  Battle b;
  Check(b.Of(388, 77, 484, 189) == Side::kRight && b.Of(0, 360, 96, 448) == Side::kLeft && b.Of(76, 392, 191, 402) == Side::kLeft &&
            b.Of(8, 22, 64, 78) == Side::kLeft && b.Of(282, 39, 330, 61) == Side::kLeft && b.Of(372, 25, 500, 30) == Side::kRight &&
            b.Of(63, 105, 155, 143) == Side::kLeft && b.Of(370, 420, 442, 440) == Side::kRight,
        "layout: the battle's gauges, map, morale, combo and K.O. count");
  Check(b.Of(84, 387, 240, 407) == Side::kLeft && b.Of(240, 387, 248, 407) == Side::kLeft && b.Of(360, 387, 380, 407) == Side::kLeft &&
            b.Of(300, 403, 316, 419) == Side::kLeft && b.Of(408, 362, 456, 427) == Side::kRight,
        "layout: long gauges stay in one piece");
  Check(b.Of(60, 343, 350, 376) == Side::kLeft && b.Of(200, 350, 340, 366) == Side::kLeft, "layout: what somebody says stays beside them");
  b.NewFrame();
  Check(b.Of(10, 277.7f, 74, 380) == Side::kLeft && b.Of(78, 303, 86, 311) == Side::kLeft && b.Of(86, 303, 383, 311) == Side::kLeft &&
            b.Of(383, 303, 391, 311) == Side::kLeft && b.Of(86, 311, 383, 372) == Side::kLeft && b.Of(90, 314, 379, 334) == Side::kLeft,
        "layout: a box of two lines too, its top edge included");
  b.NewFrame();
  Check(b.Of(140, 303, 300, 311) == Side::kNone, "layout: nothing of the kind while nobody speaks");
  // Lu Bu at Hu Lao Gate: 404 units of gauge, over the row of the morale gauge; a long name; a wide speech box.
  Check(b.Of(65, 22, 404, 40) == Side::kLeft && b.Of(404, 22, 412, 40) == Side::kLeft && b.Of(56.8f, 27, 404, 35.1f) == Side::kLeft &&
            b.Of(300, 38.8f, 360, 60.6f) == Side::kLeft && b.Of(360, 38.8f, 408, 60.6f) == Side::kLeft && b.Of(360, 42, 372, 58) == Side::kLeft,
        "layout: a long enemy gauge and name stay in one piece");
  Check(b.Of(360, 19.9f, 372, 36.1f) == Side::kRight && b.Of(500, 19.9f, 512, 36.1f) == Side::kRight && b.Of(372, 25.1f, 468, 30.1f) == Side::kRight,
        "layout: the morale gauge stays at the right");
  b.Of(10, 277.7f, 74, 380);
  Check(b.Of(86, 303, 487, 311) == Side::kLeft && b.Of(487, 303, 495, 311) == Side::kLeft && b.Of(86, 311, 487, 372) == Side::kLeft,
        "layout: the widest speech box stays in one piece");
  Check(b.Of(330, 40, 500, 210) == Side::kRight && b.Of(400, 90, 412, 102) == Side::kRight && b.Of(140, 100, 372, 160) == Side::kNone,
        "layout: the rings around a place stay with the map, however large");
  // The closer view of the map: all 24 slices of its disc and of its rim, as the game places them, and a mark on the rim.
  Check(b.Of(430, 194.6f, 453, 206.7f) == Side::kNone, "layout: only while the closer view is up");
  b.RoundMap(true);
  bool together = true;
  for (int i = 0; i < 24; ++i) {
    float x[4], y[4];
    for (int k = 0; k < 4; ++k) {
      const float a = (i + (k & 1)) * 6.2831853f / 24, r = k & 2 ? 1.2f : 1.0f;
      x[k] = 436 + 53.8f * r * std::sin(a), y[k] = 132.4f + 62.2f * r * std::cos(a);
    }
    const auto [x0, x1] = std::minmax_element(x, x + 4);
    const auto [y0, y1] = std::minmax_element(y, y + 4);
    together &= b.Of(*x0, *y0, *x1, *y1) == Side::kRight;
    together &= b.Of(std::min(436.0f, *x0), std::min(132.4f, *y0), std::max(436.0f, *x1), std::max(132.4f, *y1)) == Side::kRight;
    together &= b.Of(x[2] - 4, y[2] - 5, x[2] + 4, y[2] + 5) == Side::kRight;
  }
  Check(together, "layout: the closer view of the map stays in one piece");
  Check(b.Of(140, 100, 372, 160) == Side::kNone && b.Of(300, 200, 420, 214) == Side::kNone, "layout: what stands in the middle stays there");
  b.RoundMap(false);
  b.NewFrame();
  // As dumped from the game: portrait, the nine parts of the box, its point, the words.
  const float speech[][4] = {{10, 277.7f, 74, 380}, {78, 339.7f, 86, 347.6f}, {86, 339.7f, 440.8f, 347.6f}, {440.8f, 339.7f, 448.8f, 347.6f},
                             {78, 347.6f, 86, 371.9f}, {440.8f, 347.6f, 448.8f, 371.9f}, {78, 371.9f, 86, 380}, {86, 371.9f, 440.8f, 380},
                             {440.8f, 371.9f, 448.8f, 380}, {70.8f, 347.6f, 83.2f, 365}, {124, 350.1f, 438, 370}};
  together = true;
  for (int from = 0; from < 2; ++from, b.NewFrame())  // without a portrait too
    for (int i = from; i < 11; ++i) together &= b.Of(speech[i][0], speech[i][1], speech[i][2], speech[i][3]) == Side::kLeft;
  Check(together, "layout: portrait, speech box and words move together");
  b.Of(0, 338, 512, 362);
  Check(b.Of(100, 342, 400, 358) == Side::kNone, "layout: a message stays in the middle");
}

float app_w() { return static_cast<float>(dw5::display::TheApp().width); }
float app_h() { return static_cast<float>(dw5::display::TheApp().height); }
// Labels the US game shows wider.
void TestWideLabels() {
  using dw5::wide_labels::Widen;
  auto piece = [](float x0, float x1, float u0, float u1, float v0, float v1) {
    dw5::layout::Quad q = {};
    q.p[0] = {x0, 10, u0, v0, 0}, q.p[1] = {x1, 10, u1, v0, 0}, q.p[2] = {x0, 50, u0, v1, 0}, q.p[3] = {x1, 50, u1, v1, 0};
    return q;
  };
  // Xtreme Mode, third line; the game samples half a texel inside.
  auto q = piece(100, 256, .5f / 256, 155.5f / 256, 72.5f / 256, 107.5f / 256);
  Check(!Widen(q, 0xFFFF0808) && Near(q.p[1].x, 256), "wide labels: nothing without the English pictures");
  dw5::wide_labels::Enable();
  Check(Widen(q, 0xFFFF0808), "wide labels: Xtreme Mode is known");
  Check(Near(q.p[0].x, 100) && Near(q.p[1].x, 280) && Near(q.p[3].x, 280), "wide labels: Xtreme Mode grows to the right");
  Check(Near(q.p[1].u * 256, 179.5f) && Near(q.p[3].u * 256, 179.5f), "wide labels: Xtreme Mode shows the whole word");
  Check(!Widen(q, 0xFFFF0808), "wide labels: not twice");
  q = piece(100, 256, .5f / 512, 155.5f / 512, 72.5f / 256, 107.5f / 256);
  Check(!Widen(q, 0xFFFF0809), "wide labels: not another texture");
  q = piece(200, 336, .5f / 256, 203.5f / 256, 36.5f / 1024, 71.5f / 1024);
  Check(Widen(q, 0xFFFF0A08) && Near(q.p[1].x, 336) && Near(q.p[0].x, 192), "wide labels: titles grow to the left");
  q = piece(200, 336, 20 / 256.f, 224 / 256.f, 36.5f / 1024, 71.5f / 1024);
  Check(!Widen(q, 0xFFFF0A08), "wide labels: only from the edge of the texture");
  // A squeezed picture is drawn as wide as it is on the disc.
  q = piece(0, 168, .5f / 256, 251.5f / 256, .5f / 64, 59.5f / 64);
  Check(Widen(q, 0xFFFF0608) && Near(q.p[1].x, 344) && Near(q.p[1].u * 256, 251.5f), "wide labels: the Encyclopedia");
  q = piece(300, 456, 414.5f / 1024, 647.5f / 1024, 324.5f / 1024, 359.5f / 1024);
  Check(Widen(q, 0xFFFF0A0A) && Near(q.p[0].x, 300) && Near(q.p[1].u * 1024, 645.5f) && q.p[1].x > 454 && q.p[1].x < 456 && !Widen(q, 0xFFFF0A0A),
        "wide labels: names of the modes end before the next picture");
  q = piece(300, 340, 648.5f / 1024, 707.5f / 1024, 324.5f / 1024, 359.5f / 1024);
  Check(!Widen(q, 0xFFFF0A0A), "wide labels: the pictures beside them stay");
}

void Check2(bool ok) {
  if (!ok) Check(false, "HUD: a mark over somebody is always drawn");
}

void TestDisplay() {
  using namespace dw5::display;
  Check(Near(Widen(41.539f * 3.14159265f / 180, 1), 41.539f * 3.14159265f / 180, 1e-6f), "view: unchanged at 1");
  App& app = TheApp();
  app.width = 1920;
  app.height = 1080;
  dw5::settings::Set(g_wide, 1);
  float* angle = reinterpret_cast<float*>(0x898FC8);
  angle[0] = 41.539f;
  angle[1] = 0;
  Projection_o = &StandInProjection;
  Hook_Projection(0);
  const auto upright = [](float side, float ratio) { return 2 * std::atan(std::tan(side * 3.14159265f / 360) / ratio) * 180 / 3.14159265f; };
  std::printf("      sideways %.2f, up and down %.2f (original %.2f)\n", g_seen_angle[0], upright(g_seen_angle[0], 16 / 9.0f), upright(41.539f, 4 / 3.0f));
  Check(Near(upright(g_seen_angle[0], 16 / 9.0f), upright(41.539f, 4 / 3.0f)), "view: a 16:9 picture keeps the original height");
  Check(angle[0] == 41.539f && angle[1] == 0, "view: the camera's own angle is put back");
  app.width = 1280;
  app.height = 960;
  Hook_Projection(0);
  Check(g_seen_angle[0] == 41.539f, "view: a 4:3 picture is untouched");
  dw5::settings::Set(g_fov, 1.6f);
  g_running = false;
  Hook_Projection(0);
  Check(g_seen_angle[0] == 41.539f, "view: the setting leaves the figures of the menus alone");
  g_running = true;
  Hook_Projection(0);
  Check(Near(std::tan(g_seen_angle[0] * 3.14159265f / 360), 1.6f * std::tan(41.539f * 3.14159265f / 360)), "view: the setting counts in a battle");
  dw5::settings::Set(g_fov, 1);
  g_running = false;

  // The HUD. A renderer with a target of the screen's size.
  int target[10] = {};
  uint8_t renderer[0x100] = {};
  *reinterpret_cast<void**>(renderer + 0x90) = target;
  const auto screen = [&](int w, int h) { target[5] = app.width = w, target[6] = app.height = h; };
  dw5::settings::Set(g_hud, 1);
  screen(1920, 1080);
  int out[8];
  const int piece[6] = {480, 100, 960, 100, 480, 200};
  Check(Move(renderer, piece, out, 3) && out[0] == 600 && out[2] == 960 && out[1] == 100, "HUD: a piece is drawn in proportion about the middle");
  target[5] = 512;
  Check(Move(renderer, piece, out, 3) && out[0] == 480, "HUD: other targets are left alone");
  screen(1280, 960);
  Check(Move(renderer, piece, out, 3) && out[0] == 480, "HUD: a 4:3 picture is untouched");
  dw5::settings::Set(g_hud, 0);
  // The 2D layer always works at 1280x960; through the packets (0x5C3750, 0x417FA0) and back.
  Piece_o = [](uint8_t*, int, int, int, int, int, int, int, int, int, int, int) {};
  std::vector<int> before;
  const int sizes[][2] = {{1280, 960}, {640, 480},   {1280, 720},  {1920, 1080}, {2560, 1080}, {3440, 1440},
                          {3840, 2160}, {5120, 1440}, {7680, 4320}, {1920, 1440}, {1280, 960}};
  for (const auto& size : sizes) {
    ScaleHud(size[0], size[1]);
    bool room = true;
    float worst = 0;
    std::vector<int> now;
    for (int x = -300; x <= 812; x += 7) {  // units of 512 x 448, well outside the picture on both sides
      int right, down;
      Arrive(x, x / 2 + 24, &right, &down);
      worst = std::max({worst, std::fabs(right - x * size[0] / 512.0f), std::fabs(down - (x / 2 + 24) * size[1] / 448.0f)});
      room &= x > -2 && x < 2 ? true : (right < 0) == (x < 0);
      now.push_back(right), now.push_back(down);
    }
    std::printf("      2D layer to %dx%d: at most %.2f pixels off\n", size[0], size[1], worst);
    Check(room && worst < 1.1f, "HUD: pieces inside and outside the picture arrive where they belong");
    if (size[0] == 1280 && size[1] == 960) {
      if (before.empty()) before = now;
      Check(before == now && g_scale_x == 1 && g_scale_y == 1, "HUD: the game's largest size goes through unchanged, also after others");
    }
  }

  // Names and life bars: from the camera's picture (-1 to 1) through the packet back to the same place.
  dw5::settings::Set(g_hud, 1);
  g_fighting = true;
  Viewport_o = [](int) {
    static float m[16];
    std::memset(m, 0, sizeof(m));
    m[0] = m[12] = app_w() / 2, m[5] = -app_h() / 2, m[13] = app_h() / 2;
    return m;
  };
  for (const auto& size : {Size{1280, 960}, Size{1920, 1200}, Size{3840, 2160}, Size{3440, 1440}, Size{5120, 1440}}) {
    screen(size.w, size.h);
    ScaleHud(size.w, size.h);
    const float* m = Hook_Viewport(0);
    float worst = 0;
    for (float n = -0.98f; n <= 0.98f; n += 0.07f) {
      const float px = (static_cast<uint16_t>(static_cast<int>((n * m[0] + m[12] + 2048) * 16)) >> 4) - 2048.0f;
      const float py = (static_cast<uint16_t>(static_cast<int>((n * m[5] + m[13] + 2048) * 16)) >> 4) - 2048.0f;
      int sx, sy;
      __asm {
        fld px
        call ToScreenX
        mov sx, eax
        fld py
        call ToScreenY
        mov sy, eax
      }
      const int in[4] = {sx, sy, sx, sy};
      int at[4];
      Check2(Move(renderer, in, at, 2, 0.9f));
      worst = std::max({worst, std::fabs(at[0] - (1 + n) * size.w / 2), std::fabs(at[1] - (1 - n) * size.h / 2)});
    }
    std::printf("      marks over units at %dx%d: at most %.1f pixels off\n", size.w, size.h, worst);
    Check(worst <= 1 + size.w / 1280.0f, "HUD: names and life bars stand where the camera sees their owner");
  }
  Viewport_o = nullptr;
  {
    const Target t{true, 3840, 2160};
    const int veil[8] = {0, 0, 3840, 0, 0, 2160, 3840, 2160}, bar[8] = {900, 700, 1000, 700, 900, 714, 1000, 714};
    Check(SideOf(t, veil, 4, 0.5f) == dw5::layout::Side::kNone && SideOf(t, bar, 4, 0.9f) == dw5::layout::Side::kWorld &&
              SideOf(t, bar, 4, 1) == dw5::layout::Side::kNone,
          "HUD: a veil with a depth is not taken for a life bar");
    g_fighting = false;
    Check(SideOf(t, bar, 4, 0.9f) == dw5::layout::Side::kNone, "HUD: nor anything in the menus");
    const auto units = [&](float x0, float y0, float x1, float y1, int* at) {
      const int l = std::lround(x0 * t.w / 512), r = std::lround(x1 * t.w / 512), u = std::lround(y0 * t.h / 448), d = std::lround(y1 * t.h / 448);
      const int all[8] = {l, u, r, u, l, d, r, d};
      std::memcpy(at, all, sizeof(all));
    };
    int card[8], label[8], other[8];
    units(480, 62, 592, 248, card), units(492, 115, 580, 143, label), units(480, 62, 640, 248, other);
    const bool before_skills = SideOf(t, card, 4, 1) == dw5::layout::Side::kNone;
    g_skills = 2;
    Check(before_skills && SideOf(t, card, 4, 1) == dw5::layout::Side::kRow && SideOf(t, label, 4, 1) == dw5::layout::Side::kRow &&
              SideOf(t, other, 4, 1) == dw5::layout::Side::kNone,
          "HUD: the skill cards are a row, on their own screen only");
    g_skills = 0;
  }
  screen(1280, 960);
  ScaleHud(1280, 960);
  dw5::settings::Set(g_hud, 0);

  // The list of sizes and the row in the game's options.
  const std::vector<Size> modes = {{320, 200},   {640, 480},   {800, 600},   {1024, 768},  {1080, 1920}, {1280, 720}, {1280, 960},
                                   {1366, 768},  {1920, 1080}, {2560, 1440}, {3840, 2160}, {5120, 2880}};
  const std::vector<Size> list = ListSizes(modes, {3840, 2160}, {});
  Check(list.front() == Size{3840, 2160} && list.size() == 8 && list[1] == Size{640, 480} && list.back() == Size{2560, 1440},
        "sizes: the desktop first, then what the screen can show, rising");
  Check(ListSizes(modes, {3840, 2160}, {2048, 1152}).size() == 9, "sizes: one from the ini is added");
  Check(ListSizes(modes, {3840, 2160}, {9999, 1152}).size() == 8 && ListSizes({}, {1920, 1080}, {}).size() == 1,
        "sizes: one too large is not, and there is always the desktop");
  Check(Stepped(0, 9, false) == 8 && Stepped(8, 9, true) == 0 && Stepped(3, 9, true) == 4, "sizes: the row goes round");
  FillSetting();
  dw5::settings::Set(g_size, g_size.max);
  ShowRow();
  std::printf("      this screen: %zu sizes, last %s\n", g_sizes.size(), g_row_text);
  Check(std::strlen(g_row_text) <= 9, "sizes: the text fits the game's row");
  Check(g_words.size() > 7 && dw5::settings::Nth(g_size.words, 0) == std::string("native"), "sizes: words for the ini");
  dw5::settings::Set(g_size, 0);
}

void TestShadows() {
  using dw5::shadows::Steady;
  const int size[2] = {2048, 2048};
  // Sun axes turned in the plane, a fit that drifts with the camera.
  bool whole = true, covers = true, first = true;
  float scale = 0, c0[2] = {};
  for (int i = 0; i < 200; ++i) {
    const float half = 1500 + 20 * std::sin(i * 0.3f), a = 0.6f, cx = i * 3.7f, cy = i * -2.3f;
    const float u[2][3] = {{std::cos(a), 0, std::sin(a)}, {-std::sin(a) * 0.5f, 0.866f, std::cos(a) * 0.5f}};
    float m[16] = {};
    const float centre[2] = {cx, cy};
    for (int j = 0; j < 2; ++j) {
      for (int k = 0; k < 3; ++k) m[k * 4 + j] = u[j][k] / half;
      m[12 + j] = -centre[j] / half;
    }
    m[2] = 0.001f, m[14] = 0.5f, m[15] = 1;
    if (!Steady(m, size)) whole = false;
    const float s = std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]);
    if (first) scale = s;
    first = false;
    whole &= Near(s, scale, 1e-9f) && m[2] == 0.001f && m[14] == 0.5f;
    for (int j = 0; j < 2; ++j) {
      const float texels = m[12 + j] * size[j] / 2;  // a point fixed in the world moves by whole texels
      whole &= Near(texels - std::round(texels), c0[j], 0.01f);
      covers &= std::fabs(centre[j] * s + m[12 + j]) + half * s <= 1.0f;
    }
  }
  Check(whole, "shadows: the map moves in whole texels at a fixed scale");
  Check(covers, "shadows: everything the game fitted is still covered");
  float warped[16] = {1, 0, 0, 0.2f, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Check(!Steady(warped, size), "shadows: a perspective fit is left alone");
}

// ---- draw distance --------------------------------------------------------------------------------

void TestDistance() {
  using namespace dw5::distance;
  for (int i = 0; i < kStages; ++i) kTable[i] = {i % 9 == 6 ? 5000.0f : 7000.0f, 8000.0f};
  const Haze split{2500, 3000};
  for (int v = 0; v < 6; ++v) *Row(v) = v >= 1 && v <= 3 ? split : Haze{7000, 8000};
  *Row(0) = {5000, 8000};
  const auto at = [](uintptr_t p) { return *reinterpret_cast<const float*>(p); };
  g_table = ReadTable();
  Check(g_table, "distance: the game's table is accepted");
  dw5::settings::Set(g_draw, 3);
  Apply(g_draw);
  Check(kTable[0].start == 23000 && kTable[0].end == 24000 && kTable[6].start == 21000 && kTable[72].end == 24000,
        "distance: 3x moves the end, the band keeps its width");
  Check(Row(0)->start == 21000 && Row(0)->end == 24000 && Row(4)->start == 23000, "distance: a running battle follows at once");
  Check(Row(1)->end == 3000 && Row(3)->start == 2500, "distance: small pictures stay as they are");
  Check(at(0x4E03BC) == 24000 && at(0x4E03C8) == 23000 && g_officers == 3.6e7f * 9, "distance: scenes and officers follow");
  dw5::settings::Set(g_draw, 1.75f);
  Apply(g_draw);
  Check(Near(Row(0)->end, 14000) && Near(Row(0)->start, 11000), "distance: from one value to another");
  dw5::settings::Set(g_draw, 1);
  Apply(g_draw);
  Check(kTable[0].start == 7000 && kTable[6].start == 5000 && kTable[72].end == 8000 && Near(Row(0)->start, 5000) && at(0x4E03BC) == 8000,
        "distance: and back to the game's own");
  kTable[5].end = 1;
  Check(!ReadTable(), "distance: an unknown table is left alone");
}

// ---- bloom and Musou glow -------------------------------------------------------------------------

float g_chain[5];
void __fastcall KeepChain(void*, void*, void*, float grey, float threshold, float adaption, float star, float bloom, int, int, int) {
  g_chain[0] = grey, g_chain[1] = threshold, g_chain[2] = adaption, g_chain[3] = star, g_chain[4] = bloom;
}
int g_started = 0;
uint16_t g_units[0x100] = {};
void __cdecl StandInStart() {  // as 0x4A1810: starts what is new, then "now" becomes "before"
  for (int i = 0; i < 0x80; ++i) {
    if (g_units[i * 2] & 8 && !(g_units[i * 2 + 1] & 8)) ++g_started;
    g_units[i * 2 + 1] = g_units[i * 2];
  }
}

void TestEffects() {
  using namespace dw5::effects;
  using dw5::settings::Set;
  Chain_o = &KeepChain;
  Wanted_o = &StandInStart;
  g_wanted = g_units;
  const auto chain = [] { Hook_Chain(nullptr, nullptr, nullptr, 1.8f, 5, 4, 1, 0.5f, 0, 0, 0); };
  for (dw5::settings::Setting* s : {&g_bloom, &g_intensity, &g_threshold, &g_glow}) Set(*s, s->def);
  chain();
  Check(g_chain[0] == 1.8f && g_chain[1] == 5 && g_chain[2] == 4 && g_chain[3] == 1 && g_chain[4] == 0.5f, "effects: untouched numbers by default");
  Set(g_intensity, 1.5f);
  Set(g_threshold, 2);
  chain();
  Check(g_chain[0] == 1.8f && Near(g_chain[1], 10) && Near(g_chain[4], 0.75f), "effects: bloom intensity and threshold");
  Set(g_bloom, 0);
  chain();
  Check(g_chain[4] == 0 && g_chain[0] == 1.8f, "effects: bloom off is weight 0, the picture is still made");

  const auto step = [] {
    for (int i = 0; i < 0x80; ++i) g_units[i * 2] = 0;
    g_units[3 * 2] = 0x2B, g_units[0x7F * 2] = 8;  // two officers with a full gauge, one of them with other effects
    Hook_Wanted();
  };
  step(), step();
  Check(g_started == 2, "effects: the glow starts once per officer");
  Set(g_glow, 0);
  step();
  Check(g_started == 2 && g_units[6] == 0x23 && g_units[0xFE] == 0, "effects: Musou glow off leaves the other effects");
  Set(g_glow, 1);
  step();
  Check(g_started == 4, "effects: and it comes back at once");
}

// ---- the round mini map ---------------------------------------------------------------------------

dw5::minimap::Place g_map_places[2], g_map_seen;
void __cdecl StandInDisc(int player) { g_map_seen = g_map_places[player]; }

void TestMinimap() {
  using namespace dw5::minimap;
  Disc_o = &StandInDisc;
  g_places = g_map_places;
  g_map_places[0] = {40000, 40000}, g_map_places[1] = {1500, 79000};  // in the middle; at the left and upper edge
  Hook_Disc(1);
  const float u = g_map_seen.x * 0.003f, v = (80000 - g_map_seen.z) * 0.003f;
  Check(Near(u, 256 + 4.5f, 0.05f) && Near(v, 256 + 3, 0.05f), "minimap: seen one picture further on");
  Check(u - 15 > 0 && v - 15 > 0 && (u + 15) * 16 < 0x10000, "minimap: no corner below zero or too large for its half");
  Check(g_map_places[1].x == 1500 && g_map_places[1].z == 79000 && g_map_places[0].x == 40000, "minimap: the officer's own place is untouched");
}

// ---- recorded frames at every size --------------------------------------------------------------
// Frames of real play (probe's dump, before the layout; work/engine/frames) drawn again at every size the game
// offers, through the same hooks as in the game. The reference is 3840x2160, which has been looked at on a
// screen: each piece must come out at the same place of its frame, as visible, everywhere else.
struct Drawn {
  float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
  int n = 0, alpha = 0;
};
Drawn* g_drawn = nullptr;
void Draw(const int* at, const void* colours, int n) {
  for (int i = 0; i < n; ++i) {
    g_drawn->x0 = std::min<float>(g_drawn->x0, static_cast<float>(at[i * 2])), g_drawn->x1 = std::max<float>(g_drawn->x1, static_cast<float>(at[i * 2]));
    g_drawn->y0 = std::min<float>(g_drawn->y0, static_cast<float>(at[i * 2 + 1])), g_drawn->y1 = std::max<float>(g_drawn->y1, static_cast<float>(at[i * 2 + 1]));
    g_drawn->alpha = std::max<int>(g_drawn->alpha, static_cast<const uint32_t*>(colours)[i] >> 24);
  }
  ++g_drawn->n;
}
void __fastcall KeepQuad(uint8_t*, void*, const int* at, void*, void* c, float) { Draw(at, c, 4); }
void __fastcall KeepTriangle(uint8_t*, void*, const int* at, void*, void* c, float) { Draw(at, c, 3); }

struct Recorded {
  int corners = 4;
  float x[4], y[4], uv[8], z = 1;  // positions in pixels of the 1280x960 layer
  uint32_t tex[2] = {}, c[4] = {};
};
struct Frame {
  std::string name;
  bool battle = false;
  std::vector<Recorded> parts;
};

// The dump has a tenth of a unit; the layer has whole or half pixels nearly everywhere.
float Layer(float unit, float per) {
  const float v = unit * per, room = 0.05f * per + 0.01f;
  for (const float step : {1.0f, 0.5f})
    if (std::fabs(std::round(v / step) * step - v) <= room) return std::round(v / step) * step;
  return v;
}

std::vector<Frame> Frames(const char* folder) {
  std::vector<std::string> names;
  for (const auto& e : std::filesystem::directory_iterator(folder)) names.push_back(e.path().string());
  std::sort(names.begin(), names.end());
  std::vector<Frame> all;
  for (const std::string& name : names) {
    Frame f;
    f.name = std::filesystem::path(name).filename().string();
    f.battle = f.name.rfind("battle", 0) == 0;
    std::ifstream in(name);
    std::string line;
    while (std::getline(in, line)) {
      Recorded r;
      float* x = r.x;
      float* y = r.y;
      float* t = r.uv;
      const char* rest = std::strstr(line.c_str(), " tex ");
      if (!rest) continue;
      if (std::sscanf(line.c_str(), "quad %f,%f %f,%f %f,%f %f,%f %f/%f %f/%f %f/%f %f/%f", x, y, x + 1, y + 1, x + 2, y + 2, x + 3, y + 3, t, t + 1, t + 2,
                      t + 3, t + 4, t + 5, t + 6, t + 7) != 16) {
        if (std::sscanf(line.c_str(), "tri %f,%f %f,%f %f,%f", x, y, x + 1, y + 1, x + 2, y + 2) != 6) continue;
        r.corners = 3;
      }
      if (std::sscanf(rest, " tex %X %X c %X %X z %f", &r.tex[0], &r.tex[1], &r.c[0], &r.c[3], &r.z) != 5) continue;
      r.c[1] = r.c[0], r.c[2] = r.c[3];
      for (int i = 0; i < r.corners; ++i) x[i] = Layer(x[i], 2.5f), y[i] = Layer(y[i], 960 / 448.0f);
      f.parts.push_back(r);
    }
    all.push_back(std::move(f));
  }
  return all;
}

// All frames at one size. Every piece in the order drawn.
std::vector<Drawn> Play(const std::vector<Frame>& frames, int w, int h, std::vector<dw5::layout::Side>* sides) {
  using namespace dw5::display;
  int target[10] = {};
  uint8_t renderer[0x100] = {};
  *reinterpret_cast<void**>(renderer + 0x90) = target;
  target[5] = TheApp().width = w, target[6] = TheApp().height = h;
  ScaleHud(w, h);
  Quad_o = &KeepQuad;
  Triangle_o = &KeepTriangle;
  g_bars = {};
  std::vector<Drawn> all;
  // Every frame twice, the second one counts: these are snapshots, a few in a second, and the length of a bar is known
  // from the frame before.
  for (const Frame& f : frames) for (int pass = 0; pass < 2; ++pass) {
    g_battle.NewFrame();
    g_fighting = g_in_battle = f.battle;
    for (const Recorded& r : f.parts) {
      int at[8];
      for (int i = 0; i < r.corners; ++i)  // rounded as fistp does
        at[i * 2] = static_cast<int>(std::nearbyint(r.x[i] * g_scale_x)), at[i * 2 + 1] = static_cast<int>(std::nearbyint(r.y[i] * g_scale_y));
      Drawn d;
      g_drawn = &d;
      if (sides && pass) {
        const dw5::layout::Battle kept = g_battle;
        sides->push_back(SideOf(Current(renderer), at, r.corners, r.z));
        g_battle = kept;
      }
      alignas(8) uint8_t reader[0x164 + 32] = {};  // the renderer's own copy of the piece
      std::memcpy(reader, r.tex, 8);
      std::memcpy(reader + 0x164, r.uv, 32);
      uint32_t c[4] = {r.c[0], r.c[1], r.c[2], r.c[3]};
      if (r.corners == 4) Hook_Quad(renderer, nullptr, at, reader + 0x164, c, r.z);
      else Hook_Triangle(renderer, nullptr, at, reader + 0x164, c, r.z);
      if (pass) all.push_back(d);
    }
  }
  return all;
}

// Whether an edge of a piece is where it is in the reference, seen from the frame it belongs to.
struct Place {
  float w, h, unit, anchored;
  Place(int a, int b) : w(static_cast<float>(a)), h(static_cast<float>(b)), unit(h * 4 / 3 / 512), anchored(dw5::layout::MakeScreen(a, b, 100).anchored) {}
  float In(float x, dw5::layout::Side s) const {
    using dw5::layout::Side;
    return (x - w / 2 + (s == Side::kLeft ? anchored : s == Side::kRight ? -anchored : 0)) / unit;
  }
};
bool SameEdge(const Place& a, float x, const Place& b, float y, dw5::layout::Side s) {
  const float room = 1.6f / a.unit + 1.6f / b.unit;
  if (std::fabs(a.In(x, s) - b.In(y, s)) <= room) return true;
  if ((x <= 1.5f && y <= 1.5f) || (x >= a.w - 1.5f && y >= b.w - 1.5f)) return true;  // the picture's edge, or beyond
  return std::fabs(x / a.w - y / b.w) * 512 <= room;                                 // part of a background
}

void TestFrames(const char* folder) {
  using namespace dw5::display;
  const std::vector<Frame> frames = Frames(folder);
  size_t pieces = 0, battles = 0;
  for (const Frame& f : frames) pieces += f.parts.size(), battles += f.battle;
  std::printf("      %zu recorded frames, %zu of them battles, %zu pieces\n", frames.size(), battles, pieces);
  Check(frames.size() > 100 && battles > 10, "frames: there are enough of them");
  dw5::settings::Set(g_hud, 1);
  dw5::settings::Set(g_span, 0);
  std::vector<dw5::layout::Side> sides, other;
  const std::vector<Drawn> good = Play(frames, 3840, 2160, &sides);
  const Place ref(3840, 2160);
  const int sizes[][2] = {{1280, 720},  {1366, 768},  {1600, 900},  {1920, 1080}, {2560, 1440}, {2880, 1620}, {3200, 1800}, {5120, 2880}, {7680, 4320},  // 16:9
                          {1280, 800},  {1680, 1050}, {1920, 1200}, {2560, 1600}, {3840, 2400},                                                  // 16:10
                          {2560, 1080}, {3440, 1440}, {3840, 1600}, {5120, 2160},                                                               // 21:9
                          {3840, 1080}, {5120, 1440}};                                                                                          // 32:9
  for (const auto& size : sizes) {
    other.clear();
    const std::vector<Drawn> now = Play(frames, size[0], size[1], &other);
    const Place here(size[0], size[1]);
    int side = 0, hidden = 0, fade = 0, across = 0, upright = 0, told = 0;
    std::set<std::string> moving;
    size_t i = 0;
    for (const Frame& f : frames)
      for (const Recorded& r : f.parts) {
        const Drawn &a = now[i], &b = good[i];
        const char* what = nullptr;
        if (other[i] != sides[i]) ++side, what = "side";
        else if ((a.n == 0) != (b.n == 0)) ++hidden, what = "seen or not", moving.insert(f.name);
        else if (a.n) {
          if (std::abs(a.alpha - b.alpha) > 6) ++fade, what = "fading", moving.insert(f.name);
          if (std::fabs(a.y0 / here.h - b.y0 / ref.h) * here.h > 1.6f + here.h / ref.h || std::fabs(a.y1 / here.h - b.y1 / ref.h) * here.h > 1.6f + here.h / ref.h)
            ++upright, what = "height";
          if (!SameEdge(here, a.x0, ref, b.x0, sides[i]) || !SameEdge(here, a.x1, ref, b.x1, sides[i])) ++across, what = "place";
        }
        if (what && told++ < 6)
          std::printf("        %s: %s, %.1f,%.1f to %.1f,%.1f of the layer, side %d/%d; %.0f to %.0f alpha %d, reference %.0f to %.0f alpha %d\n", f.name.c_str(), what,
                      r.x[0], r.y[0], r.x[r.corners - 1], r.y[r.corners - 1], static_cast<int>(other[i]), static_cast<int>(sides[i]), a.x0, a.x1, a.alpha, b.x0, b.x1, b.alpha);
        ++i;
      }
    char text[160];
    std::snprintf(text, sizeof(text), "frames at %dx%d as at 3840x2160 (side %d, seen %d, fading %d, height %d, place %d) in %zu frames", size[0], size[1], side, hidden, fade, upright, across, moving.size());
    Check(side + upright + across == 0 && hidden + fade == 0, text);
  }
  // No limit of the battle's rules may lie so close to a real piece that the rounding of some size decides.
  std::map<std::string, int> close;
  for (const Frame& f : frames) {
    if (!f.battle) continue;
    dw5::layout::Battle battle;
    for (const Recorded& r : f.parts) {
      const auto [x0, x1] = std::minmax_element(r.x, r.x + r.corners);
      const auto [y0, y1] = std::minmax_element(r.y, r.y + r.corners);
      const float at[4] = {*x0 / 2.5f, *y0 * 448 / 960, *x1 / 2.5f, *y1 * 448 / 960};
      const dw5::layout::Battle kept = battle;
      const dw5::layout::Side side = battle.Of(at[0], at[1], at[2], at[3]);
      if (at[2] <= 0 || at[0] >= 512) continue;
      for (int turn = 0; turn < 81; ++turn) {
        float moved[4];
        for (int i = 0, t = turn; i < 4; ++i, t /= 3) moved[i] = at[i] + (t % 3 - 1) * 0.6f;
        dw5::layout::Battle again = kept;
        const dw5::layout::Side other_side = again.Of(moved[0], moved[1], moved[2], moved[3]);
        if (other_side == side) continue;
        char text[120];
        std::snprintf(text, sizeof(text), "%.1f,%.1f to %.1f,%.1f: %d", at[0], at[1], at[2], at[3], static_cast<int>(side));
        ++close[text];
        break;
      }
    }
  }
  for (const auto& [text, times] : close) std::printf("        close to a limit: %s (%d times)\n", text.c_str(), times);
  Check(close.empty(), "frames: no piece of a battle lies on a limit");
  // 4:3: nothing to rearrange, every piece where the game puts it.
  for (const auto& size : {Size2{640, 480}, Size2{1024, 768}, Size2{1280, 960}, Size2{1600, 1200}, Size2{1920, 1440}}) {
    const std::vector<Drawn> now = Play(frames, size.w, size.h, nullptr);
    int off = 0;
    size_t i = 0;
    for (const Frame& f : frames)
      for (const Recorded& r : f.parts) {
        const Drawn& a = now[i++];
        const auto [lo, hi] = std::minmax_element(r.x, r.x + r.corners);
        dw5::layout::Quad q = {};
        for (int k = 0; k < 4; ++k) q.p[k] = {r.x[k] * g_scale_x, r.y[k] * g_scale_y, r.uv[k * 2], r.uv[k * 2 + 1], 0};
        dw5::layout::Screen whole = dw5::layout::MakeScreen(size.w, size.h, 100);
        whole.turn = 4096 * g_scale_x;
        if (r.corners == 4 && (dw5::wide_labels::Widen(q, r.tex[1]) || dw5::layout::Unwrap(q, whole))) continue;  // on purpose
        const bool narrow = std::fabs(a.x0 - *lo * g_scale_x) > 1.1f || std::fabs(a.x1 - *hi * g_scale_x) > 1.1f;
        off += a.n != 1 || narrow;
      }
    char text[80];
    std::snprintf(text, sizeof(text), "frames at %dx%d as the game has them (%d moved)", size.w, size.h, off);
    Check(off == 0, text);
  }
}

// A time line of what the sticks do, 10 ms apart, against what the game sees of it.
void TestStickClicks() {
  const auto run = [](std::string left, std::string right) {
    dw5::input::StickClicks c;
    std::string l, r;
    for (size_t i = 0; i < left.size(); ++i) {
      const uint32_t out = c.See((left[i] == '#' ? 1u : 0u) | (right[i] == '#' ? 2u : 0u), static_cast<uint32_t>(4294967000u + i * 10));
      l += out & 1 ? '#' : '.', r += out & 2 ? '#' : '.';
    }
    return l + " " + r;
  };
  const auto line = [](std::string s) { return s.append(40 - s.size(), '.'); };
  const std::string none = line("");
  Check(run(line("..######"), line("....######")) == none + " " + none, "sticks: both, one a little later: the game sees nothing");
  Check(run(line("..####################"), line("...........####")) == none + " " + none, "sticks: up to a tenth of a second later");
  Check(run(none, line("..####")) == none + " " + line("......######"), "sticks: a short click comes when it is let go");
  Check(run(none, line("..####################")) == none + " " + line(".............#########"), "sticks: a long one after the wait");
  Check(run(none, line("..####...####")) == none + " " + line("......###....######"), "sticks: two quick clicks stay two");
}

}  // namespace

void dw5::gamepad::Get(int, State* out) { *out = g_pad; }

int main(int argc, char** argv) {
  for (uintptr_t p : {0x470000u, 0x4E0000u, 0x5B0000u, 0x690000u, 0x790000u, 0x890000u})
    if (!Page(p)) {
      std::printf("address %#x is outside the test's own space, nothing tested\n", static_cast<unsigned>(p));
      return 3;
    }
  Jump(0x476D80, reinterpret_cast<void*>(&StandInBlocked));
  Jump(0x4765E0, reinterpret_cast<void*>(&StandInGround));
  Jump(0x5BCBF0, reinterpret_cast<void*>(&StandInLook));
  {
    using namespace dw5;
    for (settings::Setting* s : {&camera::g_speed_x, &camera::g_speed_y, &camera::g_hold, &display::g_fov}) s->value = s->def;
  }
  TestCamera();
  TestLayout();
  TestWideLabels();
  TestDisplay();
  TestShadows();
  TestDistance();
  TestEffects();
  TestMinimap();
  TestStickClicks();
  if (argc > 1) TestFrames(argv[1]);  // engine_test work/engine/frames
  std::printf("%d failed\n", g_failed);
  return g_failed != 0;
}
