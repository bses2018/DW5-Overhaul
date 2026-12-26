// How far the battlefield is drawn.
//
// A battle is drawn in two passes. The near one (ground, buildings, soldiers, effects, shadows) ends
// where the haze ends, 8000 units on every stage; the start and end of the haze are one table with a
// row for each stage. The far one draws the scenery behind it, up to distances written in the code.
// Shadows have no distance of their own: the light's view is fitted to the camera's, so they follow.
//
// Three things do not follow by themselves: officers are cut off at 6700 units, the ground collects its
// strips in a buffer of 1440 entries that nobody checks, and it is drawn through two lists of 512 pieces
// and 5120 corners. A strip that finds a list full is left out, the nearest ones first: holes at your feet.
//
// Buildings, trees and everything else that stands on the ground share one list of 512 for each picture. What finds it
// full is left out without a word, so things blink out and back in as the view turns. The game's own distance needs up
// to 160, 3x up to 600 and more.
#include "game/distance.h"

#include <windows.h>

#include <cmath>
#include <cstdint>

#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "game/site.h"
#include "gfx/device.h"

namespace dw5::distance {
namespace {

using settings::Page;
using settings::Type;

void Apply(const settings::Setting&);

settings::Setting g_draw{Page::kImage, "Draw distance", "draw_distance", "Draw distance",
                         "How far ground, buildings, soldiers and their shadows are drawn before the haze hides them, as a "
                         "multiple of the game's own distance. The ground alone grows with the square of it, so 3x costs "
                         "processor time. Shadows are spread over the longer distance: pair it with a high shadow map "
                         "resolution. Applies at once.",
                         Type::kFloat, 1, 1, 3, 0.25f, nullptr, false, &Apply};
settings::Setting g_detail{Page::kImage, "Draw distance", "object_detail", "Object detail distance (LOD)",
                           "How far buildings and objects keep their detailed models before the game switches to the simple "
                           "ones, as a multiple of its own distance. Removes most of the visible model changes. Applies at once.",
                           Type::kFloat, 1, 1, 4, 0.5f, nullptr, false, &Apply};
settings::Setting g_scenery{Page::kImage, "Draw distance", "scenery", "Distant scenery",
                            "How far hills, walls and other large scenery behind the haze are drawn, as a multiple of the "
                            "game's own distance. Applies at once.",
                            Type::kFloat, 1, 1, 2, 0.25f, nullptr, false, &Apply};

// ---- the near pass --------------------------------------------------------------------------------

struct Haze {
  float start, end;
};
constexpr int kStages = 73;
Haze* const kTable = reinterpret_cast<Haze*>(0x694880);
Haze g_stock[kStages];
bool g_table = false;

// The state of each view, a row of 9 numbers: 0 is the battle, 4 and 5 are scenes played by the
// engine; 1 to 3 are small pictures and split screen, which the game holds at 3000 itself.
Haze* Row(int view) { return reinterpret_cast<Haze*>(0x7908B0 + 0x24 * view); }

// The band in which things fade keeps its width: the game has room for 128 fading objects, and
// those past the 128th are not drawn.
Haze Scaled(const Haze& stock, float by) { return {stock.end * by - (stock.end - stock.start), stock.end * by}; }

const engine::Site kReads{0x4D65E1, "0F B6 7B 10 68 00 00 80 3F 8D 34 F5 80 48 69 00", "distance: haze of the stage"};
const engine::Site kSceneEnd{0x4E03BB, "68 00 00 FA 45 6A 04 E8", "distance: haze of scenes, end"};
const engine::Site kSceneStart{0x4E03C7, "68 00 C0 DA 45 6A 04 E8", "distance: haze of scenes, start"};

bool ReadTable() {
  for (int i = 0; i < kStages; ++i) {
    g_stock[i] = kTable[i];
    if (!(g_stock[i].end >= 3000 && g_stock[i].end <= 20000 && g_stock[i].start >= 0 && g_stock[i].start < g_stock[i].end)) {
      LOG("distance: haze of stage %d is not the expected one (%f to %f), left alone", i, g_stock[i].start, g_stock[i].end);
      return false;
    }
  }
  return true;
}

void ApplyDraw() {
  static float was = 1;
  const float by = g_draw.Float();
  if (!g_table || by == was) return;
  Haze scaled[kStages];
  for (int i = 0; i < kStages; ++i) scaled[i] = Scaled(g_stock[i], by);
  hooks::Write(reinterpret_cast<uintptr_t>(kTable), scaled, sizeof(scaled));
  const Haze scene = Scaled({7000, 8000}, by);
  hooks::Write(kSceneEnd.at + 1, &scene.end, 4);
  hooks::Write(kSceneStart.at + 1, &scene.start, 4);
  // The game eases towards a new value by 5 units a frame; from here it is there at once.
  for (int view : {0, 4, 5}) {
    Haze& row = *Row(view);
    if (row.end > 3000 && row.start < row.end) row = Scaled({row.end / was - (row.end - row.start), row.end / was}, by);
  }
  LOG("distance: near pass %.2f times as far", by);
  was = by;
}

// ---- officers -------------------------------------------------------------------------------------

constexpr float kOfficers = 3.6e7f;  // squared; the game multiplies it by 1.25
float g_officers = kOfficers;        // read by the patched instruction
const engine::Site kOfficerCut{0x426D9B, "D9 05 D8 7B 65 00 D8 0D D4 7B 65 00", "distance: officers"};

// ---- ground ---------------------------------------------------------------------------------------

// The ground is a grid of 160 x 160 cells, a strip has at least one of them.
constexpr size_t kStripBytes = 162 * 162 * 0x20;
const engine::Site kStrips{0x5A8D84, "C7 05 C0 DC 87 00 B0 EC 86 00 A3 BC DC 87 00", "distance: ground strips"};

// What the strips are drawn from, one list for plain ground and one for ground of two mixed textures. The
// lists come out of the game's own memory (10 MB for everything), 16 bytes a piece, so they are not made
// larger than needed: at 2.5x a battle was seen to need 445. A corner's number has 16 bits, 65535 at most.
constexpr uint32_t kPieces = 4096, kPieceBytes = kPieces * 16;
constexpr uint32_t kPlainBytes = 32768 * 0x24, kMixedBytes = 32768 * 0x2C;
const engine::Site kPlainCorners{0x409E0D, "68 00 D0 02 00 53 8B CF", "distance: corners of plain ground"};
const engine::Site kPlainRoom{0x409E52, "68 00 20 00 00 8B CD FF 50 10", "distance: room for plain ground"};
const engine::Site kPlainCount{0x409E60, "68 00 02 00 00 50 8D 8E 48 17 00 00", "distance: pieces of plain ground"};
const engine::Site kMixedCorners{0x409ED3, "68 00 70 03 00 53 8B CF", "distance: corners of mixed ground"};
const engine::Site kMixedRoom{0x409F12, "68 00 20 00 00 8B CD FF 50 10", "distance: room for mixed ground"};
const engine::Site kMixedCount{0x409F20, "68 00 02 00 00 50 8D 8E 88 17 00 00", "distance: pieces of mixed ground"};

// The room first: a list that believes in more pieces than it has room for would write past it.
bool GroundLists() {
  return engine::Check({&kPlainCorners, &kPlainRoom, &kPlainCount, &kMixedCorners, &kMixedRoom, &kMixedCount}) &&
         engine::Patch(kPlainRoom, 1, &kPieceBytes, 4) && engine::Patch(kMixedRoom, 1, &kPieceBytes, 4) &&
         engine::Patch(kPlainCorners, 1, &kPlainBytes, 4) && engine::Patch(kMixedCorners, 1, &kMixedBytes, 4) &&
         engine::Patch(kPlainCount, 1, &kPieces, 4) && engine::Patch(kMixedCount, 1, &kPieces, 4);
}

// ---- objects --------------------------------------------------------------------------------------

// The renderer (0x6ACC40): the objects of a picture, 0x80 bytes each, and the queues their parts are sorted in, 8 bytes
// a part. The game fills these without looking, so they grow with the list. All out of the game's heap of 256 MB, of
// which a battle uses about 100.
constexpr uint32_t kObjects = 2048, kObjectBytes = kObjects * 0x80, kParts = 0x4000, kPointers = 1024;
constexpr uint32_t kStockObjects = 512, kStockFading = 128;
const engine::Site kObjectRoom{0x409C56, "68 00 00 01 00 8B CD FF 52 10 3B C3 74 11", "distance: room for objects"};
const engine::Site kObjectCount{0x409C64, "68 00 02 00 00 50 8D 8E 74 0B 00 00", "distance: objects"};
const engine::Site kObjectQueues[] = {
    {0x409C94, "68 00 10 00 00 68 00 01 00 00 55 81 C1 DC FE FF FF", "distance: parts of objects 1"},
    {0x409CC3, "68 00 10 00 00 68 00 01 00 00 55 8D 8E 70 12 00 00", "distance: parts of objects 2"},
    {0x409CD9, "68 00 10 00 00 68 00 01 00 00 55 8D 8E 9C 13 00 00", "distance: parts of objects 3"},
    {0x409CF9, "68 00 10 00 00 68 00 01 00 00 55 8D 8E C0 14 00 00", "distance: parts of objects 4"},
    {0x409D0F, "68 00 10 00 00 68 00 01 00 00 55 8D 8E E8 15 00 00", "distance: parts of objects 5"},
};
const engine::Site kMarked1{0x409B7A, "68 00 01 00 00 55 8D 8E 1C 17 00 00", "distance: marked objects 1"};
const engine::Site kMarked2{0x409B8B, "68 00 01 00 00 55 8D 8E 28 17 00 00", "distance: marked objects 2"};
// The second marked list is copied, with one entry before it, into a list of the light that casts the shadows. That one is
// made anew for each picture and filled without looking, so it needs room for all of them.
constexpr uint32_t kCasters = kPointers + 8;
const engine::Site kCasterRoom{0x401F7A, "68 00 01 00 00 E8 2C A1 20 00 D9 86 94 17 00 00", "distance: objects casting shadows"};

// Objects in the band where the haze closes, drawn see-through: 128, the rest is left out.
constexpr uint32_t kFading = 1024;
uint32_t g_fading[kFading];
const engine::Site kFadingRoom{0x5AA725, "A1 58 11 88 00 3D 80 00 00 00 73 0D 89 1C 85 60 11 88 00 40", "distance: fading objects"};
const engine::Site kFadingRead{0x5AA9D0, "8B 04 9D 60 11 88 00 8B 38", "distance: fading objects drawn"};

// The queues first, for the same reason as with the ground.
bool ObjectLists() {
  if (!engine::Check({&kObjectRoom, &kObjectCount, &kMarked1, &kMarked2, &kCasterRoom})) return false;
  for (const auto& q : kObjectQueues)
    if (!engine::Check(q)) return false;
  for (const auto& q : kObjectQueues)
    if (!engine::Patch(q, 1, &kParts, 4)) return false;
  return engine::Patch(kCasterRoom, 1, &kCasters, 4) && engine::Patch(kMarked1, 1, &kPointers, 4) && engine::Patch(kMarked2, 1, &kPointers, 4) &&
         engine::Patch(kObjectRoom, 1, &kObjectBytes, 4) && engine::Patch(kObjectCount, 1, &kObjects, 4);
}

bool FadingList() {
  if (!engine::Check({&kFadingRoom, &kFadingRead})) return false;
  uint32_t* const list = g_fading;
  return engine::Patch(kFadingRead, 3, &list, 4) && engine::Patch(kFadingRoom, 15, &list, 4) &&
         engine::Patch(kFadingRoom, 6, &kFading, 4);
}

// Tells when a picture held more than the game had room for.
void Count(IDirect3DDevice9*) {
  static uint32_t most = kStockObjects, most_fading = kStockFading;
  const uint32_t from = *reinterpret_cast<uint32_t*>(0x6ACC40 + 0xB74), to = *reinterpret_cast<uint32_t*>(0x6ACC40 + 0xB7C);
  const uint32_t objects = from && to >= from ? (to - from) / 0x80 : 0, fading = *reinterpret_cast<uint32_t*>(0x881158);
  if (objects > most && objects <= kObjects) {
    LOG("distance: %u objects in a picture, the game had room for %u%s", objects, kStockObjects, objects == kObjects ? ", full" : "");
    most = objects;
  }
  static uint32_t most_casting = 256;
  const uint32_t first = *reinterpret_cast<uint32_t*>(0x6ACC40 + 0x1728), last = *reinterpret_cast<uint32_t*>(0x6ACC40 + 0x1730);
  const uint32_t casting = first && last >= first ? (last - first) / 4 : 0;
  if (casting > most_casting && casting <= kPointers) {
    LOG("distance: %u objects casting shadows, the game had room for 256%s", casting, casting == kPointers ? ", full" : "");
    most_casting = casting;
  }
  if (fading > most_fading && fading <= kFading) {
    LOG("distance: %u objects fading, the game had room for %u%s", fading, kStockFading, fading == kFading ? ", full" : "");
    most_fading = fading;
  }
}

// ---- detail of objects ----------------------------------------------------------------------------

struct Number {
  engine::Site site;
  int offset;  // of the number in the instruction
  float stock;
};
const Number kDetail[] = {
    {{0x5A90E6, "C7 05 00 0F 88 00 00 C0 DA 45", "distance: detail of large objects"}, 6, 7000},
    {{0x5A90F0, "C7 05 04 0F 88 00 00 80 BB 44", "distance: detail of objects, low"}, 6, 1500},
    {{0x5A90FC, "C7 05 04 0F 88 00 00 80 3B 45", "distance: detail of objects"}, 6, 3000},
};

// ---- the far pass ---------------------------------------------------------------------------------

const Number kFar[] = {
    {{0x5A899F, "68 00 60 6A 46", "distance: scenery 1"}, 1, 15000},
    {{0x5A89AB, "68 00 40 9C 46", "distance: scenery 2"}, 1, 20000},
    {{0x5A8AA2, "68 00 40 9C 46", "distance: scenery 3"}, 1, 20000},
    {{0x5A8AC1, "68 00 50 C3 46", "distance: scenery 4"}, 1, 25000},
    {{0x5A8ACB, "68 00 60 6A 46", "distance: scenery 5"}, 1, 15000},
    {{0x5AA12B, "C7 44 24 18 00 40 9C 46", "distance: scenery 6"}, 4, 20000},
    {{0x5AA154, "C7 44 24 18 00 40 9C 46", "distance: scenery 7"}, 4, 20000},
    {{0x5AA169, "C7 44 24 18 00 50 C3 46", "distance: scenery 8"}, 4, 25000},
    {{0x5AA173, "C7 44 24 18 00 60 6A 46", "distance: scenery 9"}, 4, 15000},
    {{0x5AA3F2, "C7 44 24 10 00 60 6A 46", "distance: scenery 10"}, 4, 15000},
    {{0x5AA3FC, "C7 44 24 10 00 40 9C 46", "distance: scenery 11"}, 4, 20000},
    {{0x5AA40E, "C7 44 24 10 00 40 9C 46", "distance: scenery 12"}, 4, 20000},
    {{0x5AA418, "C7 44 24 10 00 50 C3 46", "distance: scenery 13"}, 4, 25000},
    {{0x5AE1CF, "68 00 40 9C 46", "distance: scenery view, low"}, 1, 20000},
    {{0x5AE1D6, "68 00 50 C3 46", "distance: scenery view"}, 1, 25000},
};

bool g_detail_ok = false, g_far_ok = false;

template <size_t N>
bool CheckAll(const Number (&list)[N]) {
  for (const Number& n : list)
    if (!engine::Check(n.site)) return false;
  return true;
}

template <size_t N>
void Scale(const Number (&list)[N], float by) {
  for (const Number& n : list) {
    const float value = n.stock * by;
    hooks::Write(n.site.at + n.offset, &value, 4);
  }
}

void ApplyDetail() {
  static float was = 1;
  const float by = g_detail.Float();
  if (!g_detail_ok || by == was) return;
  Scale(kDetail, by);
  // What the last loading of a stage has written, 0 before the first.
  *reinterpret_cast<float*>(0x880F00) *= by / was;
  *reinterpret_cast<float*>(0x880F04) *= by / was;
  LOG("distance: object detail %.2f times as far", by);
  was = by;
}

void ApplyScenery() {
  static float was = 1;
  const float by = g_scenery.Float();
  if (!g_far_ok || by == was) return;
  Scale(kFar, by);
  LOG("distance: scenery %.2f times as far", by);
  was = by;
}

void Apply(const settings::Setting&) {
  g_officers = kOfficers * g_draw.Float() * g_draw.Float();
  ApplyDraw();
  ApplyDetail();
  ApplyScenery();
}

}  // namespace

void Install() {
  for (settings::Setting* s : {&g_draw, &g_detail, &g_scenery}) s->format = "%.2fx";
  settings::Register(g_draw);
  settings::Register(g_detail);
  settings::Register(g_scenery);

  // The ground's buffer first: without it a longer distance would write past the game's own.
  if (engine::Check({&kReads, &kSceneEnd, &kSceneStart, &kOfficerCut, &kStrips}) && ReadTable() && GroundLists()) {
    void* strips = VirtualAlloc(nullptr, kStripBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    const float* officers = &g_officers;
    g_table = strips && engine::Patch(kStrips, 6, &strips, 4) && engine::Patch(kOfficerCut, 2, &officers, 4);
  }
  if (ObjectLists() && FadingList()) {
    static const device::Client client{.name = "distance", .order = 0, .present = &Count};
    device::Add(client);
  }
  g_detail_ok = CheckAll(kDetail);
  g_far_ok = CheckAll(kFar);
  Apply(g_draw);
}

}  // namespace dw5::distance
