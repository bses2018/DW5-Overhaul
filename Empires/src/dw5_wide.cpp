// Battles over the whole of a display that is not 16:9, with the gauges and the map at its edges.
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
//
// The game goes on drawing 1280 x 720. In a battle the port stretches that over the window instead of putting bars beside it, the camera
// shows more at the sides (or above and below, on 16:10) so that the world keeps its proportions, and every piece of the 2D layer is made
// narrower by the same measure and put in its place. Menus are not touched: they stay 16:9 between bars.
#include "dw5_wide.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(dw5_screen, 0, "Dynasty Warriors 5", "Displays that are not 16:9: 0 battles fill them, 1 always 16:9, 2 everything stretched").range(0, 2);

namespace dw5wide {

bool g_view = false;

namespace {

constexpr float kWide = 16.f / 9, kW = 1280, kH = 720;

std::atomic<float> g_window{kWide};
std::atomic<bool> g_seen{false};
Shape g_shape;       // for this picture
int g_letterbox = -1;  // as last set
int g_steps = 0;       // pictures until the battle counts as halted

float Load(const uint8_t* base, uint32_t at) {
  uint32_t v;
  std::memcpy(&v, base + at, 4);
  return std::bit_cast<float>(std::byteswap(v));
}
uint32_t Get(const uint8_t* base, uint32_t at) {
  uint32_t v;
  std::memcpy(&v, base + at, 4);
  return std::byteswap(v);
}
void Put(uint8_t* base, uint32_t at, uint32_t v) {
  v = std::byteswap(v);
  std::memcpy(base + at, &v, 4);
}
void Store(uint8_t* base, uint32_t at, float f) { Put(base, at, std::bit_cast<uint32_t>(f)); }

FILE* g_dump = nullptr;  // for tests: every piece of a picture

struct Corner {
  float x, y, u, v;
  uint32_t c;
};

// -1 left or top, 1 right or bottom, 0 in the middle.
struct Side {
  int x = 0, y = 0;
  bool world = false;
};

Side SideOf(float x0, float y0, float x1, float y1, float z) {
  // What stands over somebody has a depth of its own, while the layers of the HUD lie at the ends of the range.
  if (z > 0.002f && z < 0.99999f && y1 - y0 <= 80 && x1 - x0 <= 400) return {0, 0, true};
  if (g_steps <= 0) return {};  // the pause menu and its pages keep together
  if (x0 >= 860 && y1 <= 390) return {1, -1};             // morale, time, map
  if (x0 >= 1000 && y0 >= 540) return {1, 1};             // K.O. count and its ring
  if (x0 >= 56 && x1 <= 660 && y0 >= 556 && y1 <= 704) return {-1, 1};  // the player: portrait, life, Musou
  return {};
}

// Moves the corners of a piece; false: it is not to be seen.
bool Arrange(Corner* p, int n, bool plain, float z) {
  float x0 = p[0].x, x1 = x0, y0 = p[0].y, y1 = y0;
  for (int i = 1; i < n; ++i) x0 = std::min(x0, p[i].x), x1 = std::max(x1, p[i].x), y0 = std::min(y0, p[i].y), y1 = std::max(y1, p[i].y);
  const Side side = SideOf(x0, y0, x1, y1, z);
  if (!side.world && (x1 <= 0 || x0 >= kW || y1 <= 0 || y0 >= kH)) return false;  // parked outside
  const float kx = 1 / g_shape.x, ky = 1 / g_shape.y;
  const bool across = !side.world && x0 <= 2 && x1 >= kW - 2, down = !side.world && y0 <= 2 && y1 >= kH - 2;
  const float to_x = side.x * kW / 2 * (1 - kx), to_y = side.y * kH / 2 * (1 - ky);
  for (int i = 0; i < n; ++i) {
    float &x = p[i].x, &y = p[i].y;
    const bool edge_x = plain && !side.world && (x <= 0.5f || x >= kW - 0.5f), edge_y = plain && !side.world && (y <= 0.5f || y >= kH - 0.5f);
    if (!across && !(edge_x && !side.x)) x = kW / 2 + (x - kW / 2) * kx + to_x;
    if (!down && !(edge_y && !side.y)) y = kH / 2 + (y - kH / 2) * ky + to_y;
  }
  return true;
}

// The game writes the corners as whole numbers of its 1280 x 720; ours go over them in the list for the graphics card. order: which corner
// of the piece each of them is.
void Piece(PPCContext& ctx, uint8_t* base, PPCFunc* original, bool ours, const int* order, int count, int corners, bool line) {
  constexpr uint32_t kNext = 0x18E0, kSize = 24;
  const uint32_t renderer = ctx.r3.u32, reader = line ? 0 : ctx.r5.u32 - (corners == 4 ? 0x164 : 0x1AC);
  const float z = static_cast<float>(ctx.f1.f64);
  original(ctx, base);
  if (!ours || (g_shape.x == 1 && g_shape.y == 1 && !g_dump)) return;
  const uint32_t first = Get(base, renderer + kNext) - count * kSize;
  Corner p[4]{};
  for (int i = 0; i < count; ++i) {
    const uint32_t at = first + i * kSize;
    p[order[i]] = {Load(base, at), Load(base, at + 4), Load(base, at + 16), Load(base, at + 20), Get(base, at + 12)};
  }
  const bool plain = line || (!Get(base, reader) && !Get(base, reader + 4));
  if (g_dump) {
    std::fprintf(g_dump, "%d %08X%08X z %g :", corners, line ? 0 : Get(base, reader), line ? 0 : Get(base, reader + 4), z);
    for (int i = 0; i < corners; ++i) std::fprintf(g_dump, " %.0f,%.0f(%.3f,%.3f)%08X", p[i].x, p[i].y, p[i].u, p[i].v, p[i].c);
    std::fprintf(g_dump, "\n");
  }
  if (g_shape.x == 1 && g_shape.y == 1) return;
  if (!Arrange(p, corners, plain, z))
    for (Corner& c : p) c.x = c.y = -100;
  for (int i = 0; i < count; ++i) Store(base, first + i * kSize, p[order[i]].x), Store(base, first + i * kSize + 4, p[order[i]].y);
}

}  // namespace

void Window(int width, int height) {
  if (width > 0 && height > 0) g_window = static_cast<float>(width) / height;
}
void Battlefield() { g_seen = true; }
void Step() { g_steps = 4; }
Shape Now() { return g_shape; }

static void NewPicture() {
  if (g_dump) std::fclose(g_dump), g_dump = nullptr;
  if (static const char* const file = std::getenv("DW5_TEST_DUMP"); file)
    if (const std::string ask = std::string(file) + ".ask"; !std::remove(ask.c_str())) g_dump = std::fopen(file, "w");
  const float shape = g_window;
  const bool battle = g_seen.exchange(false), fill = battle && REXCVAR_GET(dw5_screen) == 0;
  if (g_steps > 0) --g_steps;
  g_shape = {};
  if (fill && std::fabs(shape / kWide - 1) > 0.004f) g_shape = {std::max(1.f, shape / kWide), std::max(1.f, kWide / shape)};
  const int letterbox = !fill && REXCVAR_GET(dw5_screen) != 2;
  if (letterbox != g_letterbox) {
    g_letterbox = letterbox;
    rex::cvar::SetFlagByName("present_letterbox", letterbox ? "true" : "false");
  }
}

}  // namespace dw5wide

using namespace dw5wide;

REX_EXTERN(__imp__sub_822DD688);
REX_HOOK_RAW(sub_822DD688) {  // the picture is finished
  __imp__sub_822DD688(ctx, base);
  NewPicture();
}

// Clip matrix of a view: f1, f2 half the picture, f3 the focal length in its pixels.
REX_EXTERN(__imp__sub_822AA088);
REX_HOOK_RAW(sub_822AA088) {
  const uint32_t to = ctx.r3.u32;
  __imp__sub_822AA088(ctx, base);
  if (g_view) Store(base, to + 0x14, Load(base, to + 0x14) * g_shape.x / g_shape.y);
}
// The camera of the renderer: f2 the angle from top to bottom, f5 the shape of the picture.
REX_EXTERN(__imp__sub_8244EA38);
REX_HOOK_RAW(sub_8244EA38) {
  if (g_view) {
    ctx.f2.f64 = 2 * std::atan(std::tan(ctx.f2.f64 / 2) / g_shape.x * g_shape.y);
    ctx.f5.f64 *= g_shape.x / g_shape.y;
  }
  __imp__sub_8244EA38(ctx, base);
}
// From there to the 1280 x 720 of the 2D layer: for names and gauges over people. They are made narrower with the rest of that layer.
REX_EXTERN(__imp__sub_820C9E08);
REX_HOOK_RAW(sub_820C9E08) {
  const uint32_t to = ctx.r3.u32;
  __imp__sub_820C9E08(ctx, base);
  Store(base, to, Load(base, to) * g_shape.x);
  Store(base, to + 0x14, Load(base, to + 0x14) * g_shape.y);
}

// The three things the reader of the 2D layer's lists draws; others who use the same functions draw whole pictures.
REX_EXTERN(__imp__sub_82462020);
REX_HOOK_RAW(sub_82462020) {
  static constexpr int kOrder[6] = {0, 1, 2, 1, 3, 2};
  Piece(ctx, base, &__imp__sub_82462020, static_cast<uint32_t>(ctx.lr) == 0x820B5B14, kOrder, 6, 4, false);
}
REX_EXTERN(__imp__sub_824623E8);
REX_HOOK_RAW(sub_824623E8) {
  static constexpr int kOrder[3] = {0, 1, 2};
  Piece(ctx, base, &__imp__sub_824623E8, static_cast<uint32_t>(ctx.lr) == 0x820B5CD8, kOrder, 3, 3, false);
}
REX_EXTERN(__imp__sub_82462830);
REX_HOOK_RAW(sub_82462830) {
  static constexpr int kOrder[2] = {0, 1};
  Piece(ctx, base, &__imp__sub_82462830, static_cast<uint32_t>(ctx.lr) == 0x820B5B80, kOrder, 2, 2, true);
}

// Where the 2D layer may draw: left, right, top, bottom.
REX_EXTERN(__imp__sub_820B4CE0);
REX_HOOK_RAW(sub_820B4CE0) {
  if (g_dump) std::fprintf(g_dump, "clip %u %u %u %u\n", ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32);
  if (g_shape.x != 1 || g_shape.y != 1) {
    Corner p[2] = {{static_cast<float>(ctx.r4.u32), static_cast<float>(ctx.r6.u32)}, {static_cast<float>(ctx.r5.u32), static_cast<float>(ctx.r7.u32)}};
    if (p[0].x < p[1].x && p[0].y < p[1].y && Arrange(p, 2, false, 0)) {
      ctx.r4.u64 = static_cast<uint32_t>(std::max(0.f, std::floor(p[0].x))), ctx.r5.u64 = static_cast<uint32_t>(std::ceil(p[1].x));
      ctx.r6.u64 = static_cast<uint32_t>(std::max(0.f, std::floor(p[0].y))), ctx.r7.u64 = static_cast<uint32_t>(std::ceil(p[1].y));
    }
  }
  __imp__sub_820B4CE0(ctx, base);
}
