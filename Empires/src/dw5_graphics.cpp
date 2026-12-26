// How far the battlefield is drawn, and the bloom. The same engine as in Dynasty Warriors 5 on the PC, with the same numbers in it;
// Overhaul/src/game/distance.cpp and effects.cpp tell the whole story.
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
//
// Everything is done around the game's own functions, in the thread that draws: numbers in its memory are changed before a picture, and
// lists that are too short for a longer distance get memory of ours after the game has made them. The addresses are those of the
// European disc, the only one the port takes; every number is compared with what has to be there, and left alone if it is another.
#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "dw5_wide.h"
#include <rex/runtime.h>
#include <rex/system/xmemory.h>

REXCVAR_DEFINE_DOUBLE(dw5_draw_distance, 1.0, "Dynasty Warriors 5", "How far the battlefield is drawn, as a multiple of the game's own distance").range(1, 3);
REXCVAR_DEFINE_DOUBLE(dw5_object_detail, 1.0, "Dynasty Warriors 5", "How far objects keep their detailed models, as a multiple").range(1, 4);
REXCVAR_DEFINE_DOUBLE(dw5_scenery, 1.0, "Dynasty Warriors 5", "How far the scenery behind the haze is drawn, as a multiple").range(1, 2);
REXCVAR_DEFINE_BOOL(dw5_bloom, true, "Dynasty Warriors 5", "The glow around bright areas");
REXCVAR_DEFINE_DOUBLE(dw5_bloom_intensity, 1.0, "Dynasty Warriors 5", "Weight of the bloom, as a multiple of the game's own").range(0, 3);
REXCVAR_DEFINE_DOUBLE(dw5_bloom_threshold, 1.0, "Dynasty Warriors 5", "How bright something has to be to glow, as a multiple").range(0.25, 8);
REXCVAR_DEFINE_BOOL(dw5_musou_glow, true, "Dynasty Warriors 5", "The glow around an officer whose Musou gauge is full");

namespace {

uint32_t Get(const uint8_t* base, uint32_t at) {
  uint32_t v;
  std::memcpy(&v, base + at, 4);
  return std::byteswap(v);
}
float GetF(const uint8_t* base, uint32_t at) { return std::bit_cast<float>(Get(base, at)); }
void Put(uint8_t* base, uint32_t at, uint32_t v) {
  v = std::byteswap(v);
  std::memcpy(base + at, &v, 4);
}
void PutF(uint8_t* base, uint32_t at, float v) { Put(base, at, std::bit_cast<uint32_t>(v)); }

// For what lies among the constants of the program, which it cannot write itself.
bool PutConstant(uint8_t* base, uint32_t at, float v) {
  DWORD was = 0;
  if (!VirtualProtect(base + at, 4, PAGE_READWRITE, &was)) return false;
  PutF(base, at, v);
  VirtualProtect(base + at, 4, was, &was);
  return true;
}

// Memory the game can use, from the part that is not the game's.
uint32_t Room(uint32_t bytes, const char* what) {
  auto* runtime = rex::Runtime::instance();
  const uint32_t at = runtime && runtime->memory() ? runtime->memory()->SystemHeapAlloc(bytes, 0x80) : 0;
  if (at) std::memset(runtime->virtual_membase() + at, 0, bytes);
  else REXLOG_WARN("dw5: no room for {} ({} bytes)", what, bytes);
  return at;
}

// ---- lists --------------------------------------------------------------------------------------------

// Everything that is drawn passes lists of a fixed length. What finds one full is left out, or is written past its end. The game's
// own distance fills them to about a third; 3x has nine times the ground.
constexpr uint32_t kRenderer = 0x82B06A90;
constexpr uint32_t kObjectList = 0x8F4, kGroundLists[] = {0x1398, 0x13B8, 0x13D8}, kCasterPool = 0x138C;
constexpr uint32_t kObjectBytes = 0x90, kObjectBlock = 512 * kObjectBytes, kObjectBlocks = 4;
constexpr uint32_t kParts = 0x4000, kPartBytes = 0x400 + kParts * 8;
constexpr uint32_t kPieces = 4096, kPlainBytes = 32768 * 0x24, kMixedBytes = 32768 * 0x2C;  // a corner's number has 16 bits
constexpr uint32_t kMarked = 1024, kCasters = 2 * kMarked, kCasterBytes = 0x30;
constexpr uint32_t kStripBytes = 162 * 162 * 0x20;  // the ground has 160 x 160 cells, a strip at least one of them
int g_short = 0;    // lists that kept their length
uint32_t g_strips = 0;

// A list is three addresses: where it begins, where it ends, and the next free place.
void Lengthen(uint8_t* base, uint32_t list, uint32_t bytes, const char* what) {
  const uint32_t at = Get(base, list) ? Room(bytes, what) : 0;
  if (!at) return void(++g_short);
  Put(base, list, at), Put(base, list + 4, at + bytes), Put(base, list + 8, 0);
}

// ---- distance ----------------------------------------------------------------------------------------

constexpr uint32_t kHaze = 0x824E75B0, kViews = 0x826C5CB0, kOfficers = 0x82094D24;  // start and end for each stage; for each view
constexpr int kStages = 100;
constexpr float kOfficersStock = 3.6e7f;  // squared
constexpr uint32_t kDetailFar = 0x82826950, kDetailNear = 0x82826954;
struct Haze {
  float start, end;
};
Haze g_haze[kStages];
bool g_known = false, g_checked = false;
double g_draw = 1, g_detail = 1;  // in use

// The band in which things fade keeps its width.
Haze Scaled(Haze h, double by) { return {static_cast<float>(h.end * by - (h.end - h.start)), static_cast<float>(h.end * by)}; }

bool Known(const uint8_t* base) {
  for (int i = 0; i < kStages; ++i) {
    g_haze[i] = {GetF(base, kHaze + 8 * i), GetF(base, kHaze + 8 * i + 4)};
    if (!(g_haze[i].end >= 3000 && g_haze[i].end <= 20000 && g_haze[i].start >= 0 && g_haze[i].start < g_haze[i].end)) return false;
  }
  return GetF(base, kOfficers) == kOfficersStock;
}

void Apply(uint8_t* base) {
  if (!g_checked) {
    g_checked = true;
    g_known = Known(base);
    if (!g_known) REXLOG_WARN("dw5: the distances of this game are not the expected ones, left alone");
    else if (g_short || !g_strips) REXLOG_WARN("dw5: {} lists kept their length, draw distance stays at 1x", g_short);
  }
  if (!g_known) return;
  const double draw = g_short || !g_strips ? 1 : std::clamp(REXCVAR_GET(dw5_draw_distance), 1.0, 3.0);
  if (draw != g_draw) {
    for (int i = 0; i < kStages; ++i) {
      const Haze h = Scaled(g_haze[i], draw);
      PutF(base, kHaze + 8 * i, h.start), PutF(base, kHaze + 8 * i + 4, h.end);
    }
    // The game goes towards a new value by 5 a picture; from here it is there at once. Views 1 to 3 are held at 3000 by the game.
    for (const int view : {0, 4, 5}) {
      const uint32_t at = kViews + 0x24 * view;
      const Haze h{GetF(base, at), GetF(base, at + 4)};
      if (!(h.end > 3000 && h.start < h.end)) continue;
      const float end = static_cast<float>(h.end / g_draw);
      const Haze to = Scaled({end - (h.end - h.start), end}, draw);
      PutF(base, at, to.start), PutF(base, at + 4, to.end);
    }
    PutConstant(base, kOfficers, static_cast<float>(kOfficersStock * draw * draw));
    REXLOG_INFO("dw5: draw distance {:.2f}x", draw);
    g_draw = draw;
  }
  const double detail = std::clamp(REXCVAR_GET(dw5_object_detail), 1.0, 4.0);
  if (detail != g_detail) {
    for (const uint32_t at : {kDetailFar, kDetailNear}) PutF(base, at, static_cast<float>(GetF(base, at) * detail / g_detail));  // 0 before the first stage
    REXLOG_INFO("dw5: object detail {:.2f}x", detail);
    g_detail = detail;
  }
}

double Scenery() { return g_known ? std::clamp(REXCVAR_GET(dw5_scenery), 1.0, 2.0) : 1; }

// ---- what the lists held --------------------------------------------------------------------------------

std::vector<uint32_t> g_fading;  // objects the haze is closing around, beyond what the game's list takes
constexpr uint32_t kFadingCount = 0x82826BA0, kFadingList = 0x82826BA8, kFadingRoom = 128;

void Count(const uint8_t* base) {
  struct Peak {
    const char* name;
    uint32_t stock, room, most;
  };
  static Peak peaks[] = {{"objects", 512, 512 * kObjectBlocks, 512}, {"ground pieces", 512, kPieces, 512}, {"ground strips", 1440, kStripBytes / 0x20, 1440}, {"fading objects", 128, 0, 128}};
  const auto used = [&](uint32_t list, uint32_t bytes) {
    const uint32_t from = Get(base, list), next = Get(base, list + 8);
    return from && next > from ? (next - from) / bytes : 0;
  };
  uint32_t pieces = 0;
  for (const uint32_t list : kGroundLists) pieces = std::max(pieces, used(kRenderer + list + 0x14, 16));
  const uint32_t next = Get(base, 0x8282196C);
  const uint32_t now[] = {used(kRenderer + kObjectList, kObjectBytes), pieces, g_strips && next > g_strips ? (next - g_strips) / 0x20 : 0, static_cast<uint32_t>(g_fading.size())};
  for (int i = 0; i < 4; ++i) {
    Peak& p = peaks[i];
    if (now[i] <= p.most + p.most / 8 && !(p.room && now[i] == p.room && p.most < p.room)) continue;
    p.most = now[i];
    REXLOG_INFO("dw5: {} {} in a picture, the game had room for {}{}", now[i], p.name, p.stock, p.room && now[i] >= p.room ? ", full" : "");
  }
}

}  // namespace

// ---- lists, as the game makes them -----------------------------------------------------------------------

REX_EXTERN(__imp__sub_820C31E8);
REX_EXTERN(__imp__sub_820C2C80);
REX_HOOK_RAW(sub_820C2C80) {  // objects
  const uint32_t list = ctx.r3.u32;
  __imp__sub_820C2C80(ctx, base);
  const uint32_t at = Get(base, list) ? Room(kObjectBlocks * kObjectBlock, "objects") : 0;
  if (!at) return void(++g_short);
  for (uint32_t i = 0; i < kObjectBlocks; ++i) {  // makes 512 of them at a time
    ctx.r3.u64 = list, ctx.r4.u64 = at + i * kObjectBlock, ctx.r5.u64 = 512;
    __imp__sub_820C31E8(ctx, base);
  }
  Put(base, list, at), Put(base, list + 4, at + kObjectBlocks * kObjectBlock), Put(base, list + 8, 0);
  ctx.r3.u64 = 1;
}

REX_EXTERN(__imp__sub_820C3AC0);
REX_HOOK_RAW(sub_820C3AC0) {  // the queues the parts of objects are sorted in
  const uint32_t queue = ctx.r3.u32;
  __imp__sub_820C3AC0(ctx, base);
  const uint32_t at = ctx.r3.u32 ? Room(kPartBytes, "parts of objects") : 0;
  if (!at) return void(++g_short);
  std::memset(base + at, 0xFF, kPartBytes);
  Put(base, queue + 8, at), Put(base, queue + 0x11C, kParts), Put(base, queue + 0x120, at + 0x400);
}

REX_EXTERN(__imp__sub_820C2FE8);
REX_HOOK_RAW(sub_820C2FE8) {  // objects that throw shadows, and those that catch them
  const uint32_t list = ctx.r3.u32;
  __imp__sub_820C2FE8(ctx, base);
  Lengthen(base, list, kMarked * 4, "marked objects");
}

REX_EXTERN(__imp__sub_820C2908);
REX_HOOK_RAW(sub_820C2908) {  // ground: its corners in a buffer of the graphics card, its pieces in a list
  const uint32_t list = ctx.r3.u32, stock = ctx.r6.u32;
  ctx.r6.u64 = stock == 0x37000 ? kMixedBytes : stock == 0x2D000 ? kPlainBytes : stock;
  __imp__sub_820C2908(ctx, base);
  if (ctx.r3.u32) Lengthen(base, list + 0x14, kPieces * 16, "ground pieces");
  else ++g_short;
}

REX_EXTERN(__imp__sub_820BF440);
REX_HOOK_RAW(sub_820BF440) {  // the renderer, once at the start
  const uint32_t self = ctx.r3.u32;
  __imp__sub_820BF440(ctx, base);
  // Each marked object takes one of these, and one that finds none left is written to address 0.
  Lengthen(base, self + kCasterPool, kCasters * kCasterBytes, "boxes of marked objects");
  g_strips = Room(kStripBytes, "ground strips");
  REXLOG_INFO("dw5: lists for longer distances made, {} kept their length", g_short);
}

REX_EXTERN(__imp__sub_8228A630);
REX_HOOK_RAW(sub_8228A630) {  // the ground starts to collect its strips, which nobody counts
  __imp__sub_8228A630(ctx, base);
  if (g_strips) Put(base, 0x8282196C, g_strips);
}

// ---- objects in the haze: the game's list is emptied into ours after each row of the ground ----------------

REX_EXTERN(__imp__sub_8228BD18);
REX_HOOK_RAW(sub_8228BD18) {
  __imp__sub_8228BD18(ctx, base);
  const uint32_t n = std::min(Get(base, kFadingCount), kFadingRoom);
  for (uint32_t i = 0; i < n; ++i) g_fading.push_back(Get(base, kFadingList + 4 * i));
  Put(base, kFadingCount, 0);
}

REX_EXTERN(__imp__sub_8228B328);
REX_HOOK_RAW(sub_8228B328) {  // a new picture
  g_fading.clear();
  __imp__sub_8228B328(ctx, base);
}

REX_EXTERN(__imp__sub_8228B390);
REX_HOOK_RAW(sub_8228B390) {  // are there any?
  __imp__sub_8228B390(ctx, base);
  if (!g_fading.empty()) ctx.r3.u64 = 1;
}

REX_EXTERN(__imp__sub_8228C150);
REX_HOOK_RAW(sub_8228C150) {  // draws them
  const uint64_t view = ctx.r3.u64;
  for (size_t from = 0; from < g_fading.size(); from += kFadingRoom) {
    const auto n = static_cast<uint32_t>(std::min<size_t>(g_fading.size() - from, kFadingRoom));
    for (uint32_t i = 0; i < n; ++i) Put(base, kFadingList + 4 * i, g_fading[from + i]);
    Put(base, kFadingCount, n);
    ctx.r3.u64 = view;
    __imp__sub_8228C150(ctx, base);
  }
  Put(base, kFadingCount, 0);
}

// ---- distance ----------------------------------------------------------------------------------------------

REX_EXTERN(__imp__sub_82292DB8);
REX_HOOK_RAW(sub_82292DB8) {  // before each picture of the battlefield
  dw5wide::Battlefield();
  Count(base);
  Apply(base);
  __imp__sub_82292DB8(ctx, base);
}

// Scenes the engine plays set the haze of their view themselves, to 7000 and 8000.
REX_EXTERN(__imp__sub_8220D440);
REX_HOOK_RAW(sub_8220D440) {
  const auto from = static_cast<uint32_t>(ctx.lr);
  if ((from == 0x8220B58C || from == 0x8220D728) && ctx.f1.f64 == 7000) ctx.f1.f64 = Scaled({7000, 8000}, g_draw).start;
  __imp__sub_8220D440(ctx, base);
}
REX_EXTERN(__imp__sub_8220D488);
REX_HOOK_RAW(sub_8220D488) {
  const auto from = static_cast<uint32_t>(ctx.lr);
  if ((from == 0x8220B580 || from == 0x8220D730) && ctx.f1.f64 == 8000) ctx.f1.f64 = Scaled({7000, 8000}, g_draw).end;
  __imp__sub_8220D488(ctx, base);
}

REX_EXTERN(__imp__sub_8228B2E0);
REX_HOOK_RAW(sub_8228B2E0) {  // a stage is loaded: how far its objects keep their detail
  __imp__sub_8228B2E0(ctx, base);
  for (const uint32_t at : {kDetailFar, kDetailNear}) PutF(base, at, static_cast<float>(GetF(base, at) * g_detail));
}

// Scenery behind the haze. Its distances are numbers the whole program shares, so they are changed on their way.
REX_EXTERN(__imp__sub_8228AC78);
REX_HOOK_RAW(sub_8228AC78) {  // which cells the view reaches
  const auto from = static_cast<uint32_t>(ctx.lr);
  if ((from == 0x8228A004 || from == 0x8228A15C) && ctx.f1.f64 >= 15000) ctx.f1.f64 *= Scenery();
  __imp__sub_8228AC78(ctx, base);
}
REX_EXTERN(__imp__sub_8228B878);
REX_HOOK_RAW(sub_8228B878) {  // the objects of those cells
  ctx.f2.f64 *= Scenery();
  __imp__sub_8228B878(ctx, base);
}
REX_EXTERN(__imp__sub_8228C770);
REX_HOOK_RAW(sub_8228C770) {  // where an object is as seen by the camera; one of the callers compares with its own limit
  const auto from = static_cast<uint32_t>(ctx.lr);
  const uint32_t to = ctx.r3.u32;
  __imp__sub_8228C770(ctx, base);
  const double by = from == 0x8228BB6C ? Scenery() : 1;
  if (const float z = GetF(base, to + 8); by > 1 && z > 1000) PutF(base, to + 8, static_cast<float>(1000 + (z - 1000) * (20000 - 1000) / (20000 * by - 1000)));
}
REX_EXTERN(__imp__sub_8220D518);
REX_HOOK_RAW(sub_8220D518) {  // the end of the view itself
  if (static_cast<uint32_t>(ctx.lr) == 0x8228FF04) ctx.f1.f64 *= Scenery();
  __imp__sub_8220D518(ctx, base);
}

// ---- bloom -------------------------------------------------------------------------------------------------

// Everything brighter than a threshold is blurred and added to the picture. The numbers: middle grey, threshold, how fast the eye
// adapts, weight of the stars (none are drawn), weight of the bloom. The chain itself has to run, it brings the picture to the screen.
REX_EXTERN(__imp__sub_820CC738);
REX_HOOK_RAW(sub_820CC738) {
  const uint32_t numbers = ctx.r5.u32;
  PutF(base, numbers + 4, static_cast<float>(GetF(base, numbers + 4) * REXCVAR_GET(dw5_bloom_threshold)));
  PutF(base, numbers + 0x10, static_cast<float>(REXCVAR_GET(dw5_bloom) ? GetF(base, numbers + 0x10) * REXCVAR_GET(dw5_bloom_intensity) : 0));
  __imp__sub_820CC738(ctx, base);
}

// ---- Musou glow ----------------------------------------------------------------------------------------------

// Every unit asks anew in each step for the effects it wants, and an effect ends once nobody asks for it. The one with number 8 is the glow
// around an officer, or their rider, whose Musou gauge is full, and nothing else.
REX_EXTERN(__imp__sub_82143CC8);
REX_HOOK_RAW(sub_82143CC8) {
  const auto from = static_cast<uint32_t>(ctx.lr);
  if (ctx.r4.u32 == 8 && (from == 0x820DB224 || from == 0x820DB258) && !REXCVAR_GET(dw5_musou_glow)) return;
  __imp__sub_82143CC8(ctx, base);
}
