// What is blended, and where the game keeps it:
//   camera      0x898F30, 0x100 bytes for each view. 0x5BD5F0 makes every matrix from its angles, eye and angle of view.
//   units       0x7FA7A0, 128 of 0xE8 bytes: soldiers, officers, horses, siege engines. Each has two sets of 128 bone
//               matrices and two of 6 weapon matrices, all in world space; the logic writes the set of the current
//               buffer (0x6DEDD0), drawing only reads it. Weapons, tassels and shadows are drawn from them.
//   officers    the place of the person behind a unit, for names and life bars over the heads.
//   arrows      0x7B7370, 40 of 0x1A0 bytes, one matrix.
//   scenery     the list at 0x850BD0: gates, ladders, carts and other parts of the map that move.
//   effects     sprites of 0x130 bytes in three pools, their place.
//   trails      0x853280, 40 of 64 points.
#include "game/frame_interp.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

namespace dw5::interp {
namespace {

template <typename T>
T& At(uintptr_t a) {
  return *reinterpret_cast<T*>(a);
}
int Buffer() { return At<int>(0x6DEDD0) & 1; }

constexpr float kPi = 3.14159265f;
constexpr float kJump = 200;         // world units (an officer is about 180 tall) in one step: placed, not moved
constexpr float kSpriteJump = 100;
constexpr int kNoOfficer = 0xFF;

// ---- arithmetic ----------------------------------------------------------------
struct Quat {
  float x, y, z, w;
};

Quat FromRows(const float r[3][3]) {
  const float trace = r[0][0] + r[1][1] + r[2][2];
  if (trace > 0) {
    const float s = std::sqrt(trace + 1) * 2;
    return {(r[1][2] - r[2][1]) / s, (r[2][0] - r[0][2]) / s, (r[0][1] - r[1][0]) / s, 0.25f * s};
  }
  if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
    const float s = std::sqrt(1 + r[0][0] - r[1][1] - r[2][2]) * 2;
    return {0.25f * s, (r[1][0] + r[0][1]) / s, (r[2][0] + r[0][2]) / s, (r[1][2] - r[2][1]) / s};
  }
  if (r[1][1] > r[2][2]) {
    const float s = std::sqrt(1 + r[1][1] - r[0][0] - r[2][2]) * 2;
    return {(r[1][0] + r[0][1]) / s, 0.25f * s, (r[2][1] + r[1][2]) / s, (r[2][0] - r[0][2]) / s};
  }
  const float s = std::sqrt(1 + r[2][2] - r[0][0] - r[1][1]) * 2;
  return {(r[2][0] + r[0][2]) / s, (r[2][1] + r[1][2]) / s, 0.25f * s, (r[0][1] - r[1][0]) / s};
}

void ToRows(const Quat& q, float r[3][3]) {
  const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z, xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  r[0][0] = 1 - 2 * (yy + zz), r[0][1] = 2 * (xy + wz), r[0][2] = 2 * (xz - wy);
  r[1][0] = 2 * (xy - wz), r[1][1] = 1 - 2 * (xx + zz), r[1][2] = 2 * (yz + wx);
  r[2][0] = 2 * (xz + wy), r[2][1] = 2 * (yz - wx), r[2][2] = 1 - 2 * (xx + yy);
}

Quat Between(const Quat& a, Quat b, float t) {
  float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  if (d < 0) b = {-b.x, -b.y, -b.z, -b.w}, d = -d;
  float ka = 1 - t, kb = t;
  if (d < 0.95f) {  // more than 36 degrees in a step
    const float angle = std::acos(d), s = std::sin(angle);
    ka = std::sin((1 - t) * angle) / s;
    kb = std::sin(t * angle) / s;
  }
  const Quat r{a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb};
  const float n = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
  return {r.x / n, r.y / n, r.z / n, r.w / n};
}

float Mix(float a, float b, float t) { return a + (b - a) * t; }

float Far(const float* a, const float* b) {
  const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return std::sqrt(x * x + y * y + z * z);
}
// Also false for anything that is not a number.
bool Within(const float* a, const float* b, float limit) { return Far(a, b) < limit; }

// ---- changes that are taken back -----------------------------------------------
class Changes {
 public:
  void Put(void* at, const void* data, size_t size) {
    const size_t from = old_.size();
    old_.resize(from + size);
    std::memcpy(&old_[from], at, size);
    list_.push_back({at, from, size});
    std::memcpy(at, data, size);
  }
  void Back() {
    for (auto i = list_.rbegin(); i != list_.rend(); ++i) std::memcpy(i->at, &old_[i->from], i->size);
    list_.clear();
    old_.clear();
  }

 private:
  struct One {
    void* at;
    size_t from, size;
  };
  std::vector<One> list_;
  std::vector<uint8_t> old_;
};
Changes g_changes;

// ---- the game's data -----------------------------------------------------------
constexpr int kUnitCount = 128, kBones = 128, kWeapons = 6;
using Matrix = float[16];

struct GameUnit {
  void* figure[2];     // what is drawn, for each view
  float* bones[2];     // for each buffer
  uint8_t* nodes;
  float scale;
  void* model;
  int bone_count;      // +1C
  int used;            // +20
  int officer, index;  // +24
  uint8_t a[0x34 - 0x2C];
  int kind;  // 0 person, 1-3 horse, elephant and the like, 4 part of the scenery
  int built[2];
  uint8_t b[0x58 - 0x40];
  float* weapons[2];  // +58
  uint8_t c[0xE8 - 0x60];
};
static_assert(sizeof(GameUnit) == 0xE8 && offsetof(GameUnit, bone_count) == 0x1C && offsetof(GameUnit, kind) == 0x34 && offsetof(GameUnit, weapons) == 0x58);
GameUnit* const kUnitsAt = reinterpret_cast<GameUnit*>(0x7FA7A0);
constexpr uintptr_t kOfficers = 0x69197C;  // -> array
constexpr size_t kOfficerSize = 0x2C0;

struct Unit {
  bool on;
  int officer, index, kind, count;  // count: matrices in use, from the first
  float* bones;                     // where they were
  float* weapons;
  float place[4];
  Matrix m[kBones + kWeapons];
};

struct Camera {
  uint8_t a[0x20];
  float angle[4];  // pitch, yaw, roll
  float eye[4], look[4];
  uint8_t b[0x98 - 0x50];
  float view[2];  // angle of view, two parts that are added up
  uint8_t c[0x100 - 0xA0];
};
static_assert(sizeof(Camera) == 0x100 && offsetof(Camera, eye) == 0x30 && offsetof(Camera, view) == 0x98);
Camera& GameCamera() { return At<Camera>(0x898F30); }

constexpr int kArrows = 40;
struct Arrow {
  void* model;
  Matrix m;
};
struct Piece {
  uint8_t* at;
  Matrix m;
};
constexpr size_t kPieces = 256;

struct Pool {
  uintptr_t at;  // -> first element
  int count;
};
constexpr Pool kPools[] = {{0x760880, 480}, {0x7609D0, 80}, {0x760874, 40}};
constexpr int kSprites = 600;
constexpr size_t kSpriteSize = 0x130;
struct Sprite {
  bool on;
  uint16_t id;
  void* mover;  // +118, runs once in each step
  float place[4];
};

constexpr int kTrails = 40, kPoints = 64;
struct Trail {
  int left;  // +408
  void* node;
  float p[kPoints][4];
};

struct State {
  bool set = false;
  Camera camera;
  Unit units[kUnitCount];
  Arrow arrows[kArrows];
  std::vector<Piece> pieces;
  Sprite sprites[kSprites];
  Trail trails[kTrails];
};
std::unique_ptr<State> g_older, g_newer;
bool g_changed[kUnitCount][kBones + kWeapons];
float g_share = 1;
int g_level = 0;
bool g_blended = false;
Counts g_counts = {};

float* Place(uint8_t* officers, int officer) { return reinterpret_cast<float*>(officers + officer * kOfficerSize); }

float* In(const Unit& u, int i) { return i < kBones ? u.bones + i * 16 : u.weapons + (i - kBones) * 16; }

// How many of a unit's matrices are matrices: a part of the scenery keeps other records behind them.
int CountOf(const GameUnit& g) {
  if (g.kind == 4) return g.used > 0 && g.bone_count > 0 && g.used * 0x40 <= 0x40 + g.bone_count * 0x100 ? std::min(g.used, kBones) : 0;
  return std::clamp(g.bone_count, 0, kBones);
}

void Load(Unit& u) {
  std::memcpy(u.m, u.bones, u.count * sizeof(Matrix));
  if (u.weapons) std::memcpy(u.m + kBones, u.weapons, kWeapons * sizeof(Matrix));
}

void CaptureUnits(State& s) {
  const int now = Buffer();
  uint8_t* const officers = At<uint8_t*>(kOfficers);
  for (int i = 0; i < kUnitCount; ++i) {
    const GameUnit& g = kUnitsAt[i];
    Unit& u = s.units[i];
    u.on = g.officer >= 0 && g.officer < kNoOfficer && g.bones[now] && g.built[now] && officers;
    if (!u.on) continue;
    u.officer = g.officer, u.index = g.index, u.kind = g.kind, u.count = CountOf(g);
    u.bones = g.bones[now];
    u.weapons = g.kind == 0 ? g.weapons[now] : nullptr;
    std::memcpy(u.place, Place(officers, g.officer), sizeof(u.place));
    Load(u);
  }
}

void CaptureRest(State& s) {
  for (int i = 0; i < kArrows; ++i) {
    const uintptr_t at = 0x7B7370 + i * 0x1A0;
    s.arrows[i].model = At<int>(at + 0x114) == 0xFF ? At<void*>(at + 0x110) : nullptr;
    std::memcpy(s.arrows[i].m, reinterpret_cast<void*>(at + 0x10), sizeof(Matrix));
  }
  s.pieces.clear();
  if (!(At<uint32_t>(0x75DC40) & 8))
    for (uint8_t* p = At<uint8_t*>(0x850BD0); p && s.pieces.size() < kPieces; p = *reinterpret_cast<uint8_t**>(p + 4)) {
      s.pieces.push_back({p, {}});
      std::memcpy(s.pieces.back().m, p + 0x30, sizeof(Matrix));
    }
  int n = 0;
  for (const Pool& pool : kPools) {
    const uint8_t* e = At<uint8_t*>(pool.at);
    for (int i = 0; i < pool.count; ++i, ++n) {
      Sprite& to = s.sprites[n];
      to.on = e && *reinterpret_cast<const int16_t*>(e) == 1;
      if (to.on) {
        to.id = *reinterpret_cast<const uint16_t*>(e + 2);
        to.mover = *reinterpret_cast<void* const*>(e + 0x118);
        std::memcpy(to.place, e + 0x10, sizeof(to.place));
      }
      if (e) e += kSpriteSize;
    }
  }
  for (int i = 0; i < kTrails; ++i) {
    const uintptr_t at = 0x853280 + i * 0x420;
    s.trails[i].left = At<int>(at + 0x408);
    s.trails[i].node = At<void*>(at + 0x414);
    if (s.trails[i].left) std::memcpy(s.trails[i].p, reinterpret_cast<void*>(at), sizeof(s.trails[i].p));
  }
}

float Turned(float from, float to) { return std::remainder(to - from, 2 * kPi); }

// A cut to another place or direction, against a camera that is moving fast.
bool Cut(const State& a, const State& b) {
  static float usual = 0;  // eye movement of the step before
  const float eye = Far(a.camera.eye, b.camera.eye), before = usual;
  usual = eye;
  const float turn = std::max(std::fabs(Turned(a.camera.angle[0], b.camera.angle[0])), std::fabs(Turned(a.camera.angle[1], b.camera.angle[1])));
  return !(eye <= 300) || (eye > 40 && eye > before * 8) || !(turn <= 0.35f) ||
         !(std::fabs(a.camera.view[0] + a.camera.view[1] - b.camera.view[0] - b.camera.view[1]) <= 5);
}
bool g_cut = false;

void BlendCamera(const State& a, const State& b, float t) {
  Camera c = b.camera;
  if (!g_cut) {
    for (int i = 0; i < 3; ++i) c.angle[i] = a.camera.angle[i] + Turned(a.camera.angle[i], b.camera.angle[i]) * t;
    for (int i = 0; i < 4; ++i) {
      c.eye[i] = Mix(a.camera.eye[i], b.camera.eye[i], t);
      c.look[i] = Mix(a.camera.look[i], b.camera.look[i], t);
    }
    for (int i = 0; i < 2; ++i) c.view[i] = Mix(a.camera.view[i], b.camera.view[i], t);
  }
  g_changes.Put(&GameCamera(), &c, sizeof(c));  // also without a change: drawing writes into it
}

bool Same(const Unit& a, const Unit& b) {
  return a.on && b.on && a.officer == b.officer && a.index == b.index && a.kind == b.kind && a.count == b.count;
}

void BlendUnit(int i, float t) {
  const Unit &a = g_older->units[i], &b = g_newer->units[i];
  if (!Same(a, b) || !Within(a.place, b.place, kJump)) return;
  const auto one = [&](int k) {
    if (!std::memcmp(a.m[k], b.m[k], sizeof(Matrix)) || !Within(a.m[k] + 12, b.m[k] + 12, kJump)) return;
    BlendMatrix(a.m[k], b.m[k], t, In(b, k));
    g_changed[i][k] = true;
  };
  for (int k = 0; k < b.count; ++k) one(k);
  if (a.weapons && b.weapons)
    for (int k = kBones; k < kBones + kWeapons; ++k) one(k);
}

void RestoreUnit(int i) {
  const Unit& u = g_newer->units[i];
  for (int k = 0; k < kBones + kWeapons; ++k)
    if (g_changed[i][k]) std::memcpy(In(u, k), u.m[k], sizeof(Matrix)), g_changed[i][k] = false;
}

void BlendUnits(float t) {
  uint8_t* const officers = At<uint8_t*>(kOfficers);
  for (int i = 0; i < kUnitCount; ++i) {
    const Unit &a = g_older->units[i], &b = g_newer->units[i];
    if (!Same(a, b)) continue;
    if (!Within(a.place, b.place, kJump)) {
      ++g_counts.jumps;
      continue;
    }
    ++g_counts.units;
    BlendUnit(i, t);
    float p[3];
    for (int k = 0; k < 3; ++k) p[k] = Mix(a.place[k], b.place[k], t);
    g_changes.Put(Place(officers, b.officer), p, sizeof(p));
  }
}

void BlendRest(const State& a, const State& b, float t) {
  Matrix m;
  for (int i = 0; i < kArrows; ++i) {
    const Arrow &from = a.arrows[i], &to = b.arrows[i];
    if (!to.model || from.model != to.model || !Within(from.m + 12, to.m + 12, kJump)) continue;
    BlendMatrix(from.m, to.m, t, m);
    g_changes.Put(reinterpret_cast<void*>(0x7B7380 + i * 0x1A0), m, sizeof(m));
  }
  // The list keeps its order from step to step, up to what has come or gone.
  size_t k = 0;
  for (const Piece& to : b.pieces) {
    size_t found = k;
    while (found < a.pieces.size() && a.pieces[found].at != to.at) ++found;
    if (found == a.pieces.size()) continue;
    k = found + 1;
    const Piece& from = a.pieces[found];
    if (!std::memcmp(from.m, to.m, sizeof(m)) || !Within(from.m + 12, to.m + 12, kJump)) continue;
    BlendMatrix(from.m, to.m, t, m);
    g_changes.Put(to.at + 0x30, m, sizeof(m));
  }
  int n = 0;
  for (const Pool& pool : kPools) {
    uint8_t* e = At<uint8_t*>(pool.at);
    for (int i = 0; i < pool.count; ++i, ++n) {
      const Sprite &from = a.sprites[n], &to = b.sprites[n];
      if (!from.on || !to.on || from.id != to.id || from.mover != to.mover || !Within(from.place, to.place, kSpriteJump)) continue;
      if (!std::memcmp(from.place, to.place, sizeof(to.place))) continue;
      float p[3];
      for (int j = 0; j < 3; ++j) p[j] = Mix(from.place[j], to.place[j], t);
      g_changes.Put(e + i * kSpriteSize + 0x10, p, sizeof(p));
    }
  }
  for (int i = 0; i < kTrails; ++i) {
    const Trail &from = a.trails[i], &to = b.trails[i];
    if (!from.left || !to.left || from.node != to.node) continue;
    float p[kPoints][4];
    std::memcpy(p, to.p, sizeof(p));
    for (int j = 0; j < kPoints; ++j)
      if (Within(from.p[j], to.p[j], kSpriteJump))
        for (int c = 0; c < 3; ++c) p[j][c] = Mix(from.p[j][c], to.p[j][c], t);
    g_changes.Put(reinterpret_cast<void*>(0x853280 + i * 0x420), p, sizeof(p));
  }
}

// ---- cloth on bones that are not a unit's (headgear of the player's own officers, see modes\parts.cpp) ----
// The set is filled anew for each picture. What the simulation made of it is kept against where the bones were.
struct Moved {
  int bone;
  Matrix result;
  float from[3];
};
struct Loose {
  void* cloth;
  std::vector<Moved> bones;
};
std::vector<Loose> g_loose;
constexpr int kLooseBones = 99;  // the joints of a person, as in modes\parts.h

void LooseCloth(void* cloth, float* bones, float seconds, bool first, void (*run)(void*, float)) {
  auto l = std::find_if(g_loose.begin(), g_loose.end(), [&](const Loose& o) { return o.cloth == cloth; });
  if (first || l == g_loose.end()) {
    float before[kLooseBones][16];
    std::memcpy(before, bones, sizeof(before));
    run(cloth, seconds);
    if (l == g_loose.end()) {
      if (g_loose.size() >= 64) g_loose.clear();
      l = g_loose.insert(g_loose.end(), Loose{cloth, {}});
    }
    l->bones.clear();
    for (int i = 0; i < kLooseBones; ++i) {
      if (!std::memcmp(before[i], bones + i * 16, sizeof(Matrix))) continue;
      Moved m{i, {}, {before[i][12], before[i][13], before[i][14]}};
      std::memcpy(m.result, bones + i * 16, sizeof(Matrix));
      l->bones.push_back(m);
    }
    return;
  }
  for (const Moved& m : l->bones) {
    float* const to = bones + m.bone * 16;
    const float shift[3] = {to[12] - m.from[0], to[13] - m.from[1], to[14] - m.from[2]};
    std::memcpy(to, m.result, sizeof(Matrix));
    for (int c = 0; c < 3; ++c) to[12 + c] += shift[c];
  }
}

}  // namespace

// Position and size straight, rotation along the shorter arc. Flattened or mirrored ones are not blended.
void BlendMatrix(const float* a, const float* b, float t, float* out) {
  float ra[3][3], rb[3][3], sa[3], sb[3];
  const auto split = [](const float* m, float r[3][3], float* s) {
    for (int i = 0; i < 3; ++i) {
      const float* v = m + i * 4;
      s[i] = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
      if (!(s[i] > 1e-6f)) return false;
      for (int j = 0; j < 3; ++j) r[i][j] = v[j] / s[i];
    }
    return r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) +
               r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]) > 0;
  };
  if (!split(a, ra, sa) || !split(b, rb, sb)) {
    std::memmove(out, b, sizeof(Matrix));
    return;
  }
  float r[3][3];
  ToRows(Between(FromRows(ra), FromRows(rb), t), r);
  float m[16];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) m[i * 4 + j] = r[i][j] * Mix(sa[i], sb[i], t);
    m[i * 4 + 3] = b[i * 4 + 3];
  }
  for (int j = 0; j < 3; ++j) m[12 + j] = Mix(a[12 + j], b[12 + j], t);
  m[15] = b[15];
  std::memcpy(out, m, sizeof(m));
}

void Capture() {
  if (!g_newer) g_newer = std::make_unique<State>(), g_older = std::make_unique<State>();
  if (g_blended) Restore();
  std::swap(g_older, g_newer);
  g_newer->set = false;
  g_newer->camera = GameCamera();
  CaptureUnits(*g_newer);
  CaptureRest(*g_newer);
  g_newer->set = true;
  ++g_counts.captures;
  if (g_older->set) {
    g_cut = Cut(*g_older, *g_newer);
    g_counts.cuts += g_cut;
  }
}

void Forget() {
  if (g_blended) Restore();
  if (g_newer) g_newer->set = false;
  g_loose.clear();
}

void Blend(float share, int level) {
  if (!g_older || !g_older->set || !g_newer->set) return;
  g_blended = true;
  g_share = std::clamp(share, 0.0f, 1.0f);
  g_level = level;
  if (level >= kCamera) BlendCamera(*g_older, *g_newer, g_share);
  if (level >= kUnits) BlendUnits(g_share);
  if (level >= kAll) BlendRest(*g_older, *g_newer, g_share);
}

void Restore() {
  if (!g_blended) return;
  g_blended = false;
  for (int i = 0; i < kUnitCount; ++i) RestoreUnit(i);
  g_changes.Back();
}

void Cloth(void* cloth, float seconds, bool first, void (*run)(void*, float)) {
  // +1C the thing drawn (from its second word on), +14 in there its bones.
  const uint8_t* const drawn = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(cloth) + 0x1C);
  float* const bones = drawn ? *reinterpret_cast<float* const*>(drawn + 0x14) : nullptr;
  if (!bones || !g_newer || !g_newer->set) {
    if (first) run(cloth, seconds);
    return;
  }
  for (int i = 0; i < kUnitCount; ++i) {
    Unit& u = g_newer->units[i];
    if (!u.on || u.bones != bones) continue;
    if (!first) return;
    RestoreUnit(i);
    run(cloth, seconds);
    Load(u);
    if (g_blended && g_level >= kUnits && g_older->set) BlendUnit(i, g_share);
    return;
  }
  LooseCloth(cloth, bones, seconds, first, run);
}

Counts Take() {
  const Counts c = g_counts;
  g_counts = {};
  return c;
}

}  // namespace dw5::interp
