#include "modes/parts.h"

#include <cmath>
#include <cstddef>
#include <cstring>

#include "core/hooks.h"
#include "core/log.h"

namespace dw5::modes::parts {
namespace {

// ---- the game's own things -----------------------------------------------------
struct Counted {  // models, textures, materials
  void** vtable;
  int refs;
};
void Release(Counted*& p) {
  if (p && --p->refs == 0) reinterpret_cast<void(__thiscall*)(Counted*)>(p->vtable[1])(p);
  p = nullptr;
}

struct Part {
  uint32_t unused[2];
  void *model_file, *texture_file;
  Counted *texture, *model;
  uint32_t groups;
  int pictures;  // of one colour
  uint32_t index, more[5];
};
static_assert(sizeof(Part) == 0x38 && offsetof(Part, texture) == 0x10 && offsetof(Part, index) == 0x20);

struct Instance {  // one model on the screen
  uint32_t vtable;
  int group;
  int group_too;
  int first_picture;
  uint32_t unused;
  Counted* model;
  const float* joints;
  const float* joints_too;
  uint32_t more;
  Counted *material, *texture;
  uint32_t sort[4];
  void* cloth;
};
static_assert(sizeof(Instance) == 0x40 && offsetof(Instance, material) == 0x24 && offsetof(Instance, cloth) == 0x3C);

struct Object {  // what stands for a person in the drawing
  uint8_t start[0xCC];
  int colour[3];  // headgear, body, legs
  Counted* material;
  uint8_t main[0xF4 - 0xDC];
  const float* joints;  // of the head's model: one matrix for each joint
  uint8_t more[0x11C - 0xF8];
  Instance parts[kKinds];
};
static_assert(offsetof(Object, colour) == 0xCC && offsetof(Object, material) == 0xD8 && offsetof(Object, joints) == 0xF4 && offsetof(Object, parts) == 0x11C);

const auto PersonOf = reinterpret_cast<uint8_t*(__cdecl*)(int)>(0x422F90);
const auto SlotOf = reinterpret_cast<int(__cdecl*)(int officer)>(0x5033C0);  // 0xB: none
const auto SetModel = reinterpret_cast<void(__thiscall*)(Instance*, Counted* model, Counted* texture, Counted* material)>(0x4262F0);
const auto MoveCloth = reinterpret_cast<void(__thiscall*)(void*, float seconds)>(0x5FC1B0);
const auto Renderer = reinterpret_cast<void*(__cdecl*)()>(0x407E20);
const auto Draw = reinterpret_cast<void(__thiscall*)(void* renderer, Instance*)>(0x406990);

Part* const g_slots = reinterpret_cast<Part*>(0x7E3BD8);  // battle, camp and encyclopedia: 9 officers of 4 parts
constexpr int kSlots = 9;

// ---- the table of the editor and the Destiny camp ------------------------------
constexpr int kRows = 95, kRowsOfSex = 0x2E;
alignas(16) Part g_table[kRows];
static_assert(sizeof(g_table) == 0x14C8);
bool g_have_table = false;

struct Fitted {
  uint8_t sex, headgear, hair;
  float v[7];  // scale z y x, tilt in degrees, shift z y x
};
const Fitted kFitted[] = {
#include "modes/headgear.inc"
};

// ---- drawing -------------------------------------------------------------------
// The renderer reads the matrices after the game has gone on, so each headgear gets a set that lasts a few frames.
constexpr int kSets = 64;
alignas(16) float g_sets[kSets][kJoints][16];
int g_set = 0;

const float* FittedJoints(const Look& look, const float* joints) {
  float head[16];
  if (!Fit(look, joints + 16 * kHeadJoint, head)) return joints;
  float(*set)[16] = g_sets[g_set];
  g_set = (g_set + 1) % kSets;
  std::memcpy(set, joints, sizeof(g_sets[0]));
  std::memcpy(set[kHeadJoint], head, sizeof(head));
  return set[0];
}

void Put(Object* o, int kind, const Part& part, int colour, const float* joints) {
  if (!part.model || !part.texture) return;
  Instance* i = &o->parts[kind];
  SetModel(i, part.model, part.texture, o->material);
  i->group = 0;
  const int first = colour * part.pictures;
  const int count = reinterpret_cast<const int*>(reinterpret_cast<const uintptr_t*>(part.texture)[2])[4];
  i->first_picture = first + part.pictures <= count ? first : 0;
  i->joints = joints;
  i->group_too = i->group;
  i->joints_too = i->joints;
  if (i->cloth) MoveCloth(i->cloth, 1.f / 60);
  Draw(Renderer(), i);
}

// True for an officer the player has made: then the game's own step, which dresses bodyguards, has nothing to do.
bool __cdecl Dress(const uint8_t* figure, Object* o) {
  const uint8_t* person = PersonOf(*reinterpret_cast<const int*>(figure + 0x24));
  const int sex = person[0x1E3] - 0x30;
  if (sex != 0 && sex != 1) return false;
  const int officer = static_cast<int8_t>(person[0x264]);  // -1 in the editor and the Destiny camp
  const Part* part[kKinds] = {};
  Look look;
  if (officer < 0) {
    if (!g_have_table) return false;
    const int* now = reinterpret_cast<const int*>(0x75E2F0);  // what is chosen on the screen
    look = {sex, now[13], now[14], now[15], now[16]};
    for (int k = 0; k < kKinds; ++k) {
      const int row = Row(look, k);
      if (row >= 0) part[k] = &g_table[row];
    }
  } else {
    if (*reinterpret_cast<const int16_t*>(person + 0x1F6) != 0x10 || officer > 10) return false;
    const int slot = SlotOf(officer);
    const Part* own = &g_slots[kKinds * (slot < kSlots ? slot : 0)];  // the game loads into the first when all are taken
    for (int k = 0; k < kKinds; ++k) part[k] = &own[k];
    look = {sex, 0, 0, static_cast<int>(own[kHair].index), own[kHead].model ? static_cast<int>(own[kHead].index) : kNoHeadgear};
  }
  const int colour[kKinds] = {o->colour[1], o->colour[2], 0, o->colour[0]};
  for (int k = 0; k < kKinds; ++k)
    if (part[k]) Put(o, k, *part[k], colour[k], k == kHead ? FittedJoints(look, o->joints) : o->joints);
  return true;
}

// Figure on the stack, object in ebx.
__declspec(naked) void DressInBattle() {
  __asm {
    push ebx
    push dword ptr [esp + 8]
    call Dress
    add esp, 8
    test al, al
    jnz done
    mov eax, 0x4FEAB0
    jmp eax
  done:
    ret
  }
}
// Figure in eax, object in ebx.
__declspec(naked) void DressInMenu() {
  __asm {
    push eax
    push ebx
    push eax
    call Dress
    add esp, 8
    test al, al
    pop eax
    jnz done
    mov ecx, 0x4FEBF0
    jmp ecx
  done:
    ret
  }
}

}  // namespace

int HairModel(int sex, int headgear, int hair) {  // disc program 0x17DE20, here part of 0x503D50
  if (sex == 1) return headgear == 5 ? 1 : 0;
  if (hair == 9 || headgear == 2 || headgear == 3 || headgear == 5) return -1;
  if (headgear == 1 || headgear == kNoHeadgear) return 0;
  if (headgear == 0 && (hair == 6 || hair == 7)) return 0;
  return headgear == 4 && hair == 7 ? 0 : 1;
}

int Row(const Look& l, int kind) {
  const int first = l.sex * kRowsOfSex;
  const auto one = [&](int n, int count, int from) { return n >= 0 && n < count ? first + from + n : -1; };
  if (kind == kBody) return one(l.body, 10, 0x14);
  if (kind == kLegs) return one(l.legs, 10, 0x1E);
  if (kind == kHead) return one(l.headgear, 6, 0x28);
  const int model = HairModel(l.sex, l.headgear, l.hair);
  return model < 0 || l.hair < 0 || l.hair > 9 ? -1 : first + 2 * l.hair + model;
}

bool Fit(const Look& l, const float head[16], float out[16]) {  // disc program 0x17F770
  for (const Fitted& f : kFitted) {
    if (f.sex != l.sex || f.headgear != l.headgear || f.hair != l.hair) continue;
    const float tilt = f.v[3] * 3.14159265f / 180, c = std::cos(tilt), s = std::sin(tilt);
    // The disc's figure is this one turned by half around x, hence the signs.
    const float m[4][3] = {{f.v[2] * c, f.v[2] * s, 0}, {-f.v[1] * s, f.v[1] * c, 0}, {0, 0, f.v[0]}, {f.v[6], -f.v[5], f.v[4]}};
    for (int r = 0; r < 4; ++r)
      for (int k = 0; k < 4; ++k) {
        out[4 * r + k] = r == 3 ? head[12 + k] : 0;
        for (int j = 0; j < 3; ++j) out[4 * r + k] += m[r][j] * head[4 * j + k];
      }
    return true;
  }
  return false;
}

void MakeTable() {
  FreeTable();
  *reinterpret_cast<Part**>(0x75E360) = g_table;
  g_have_table = true;
}

// The game has let go of the files by now; models and pictures made from them are ours to give back.
void FreeTable() {
  for (Part& p : g_table) {
    Release(p.texture);
    Release(p.model);
  }
  std::memset(g_table, 0, sizeof(g_table));
  g_have_table = false;
}

bool Install() {
  const struct {
    uintptr_t at;
    uint8_t bytes[8];
  } known[] = {{0x4FEAB0, {0x51, 0x55, 0x8B, 0x6C, 0x24, 0x0C, 0x56, 0x8B}}, {0x4FEBF0, {0x51, 0x56, 0x57, 0x8B, 0xF8, 0x8B, 0x77, 0x24}},
               {0x422F90, {0x8B, 0x44, 0x24, 0x04, 0x8B, 0x0D, 0x7C, 0x19}}, {0x5033C0, {0x8B, 0x54, 0x24, 0x04, 0x33, 0xC0, 0xEB, 0x08}},
               {0x4262F0, {0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x14, 0x57, 0x8B}}, {0x406990, {0x56, 0x8B, 0x74, 0x24, 0x08, 0x8B, 0x46, 0x38}}};
  for (const auto& k : known)
    if (!hooks::Matches(k.at, k.bytes, sizeof(k.bytes))) return false;
  const struct {
    uintptr_t at, target;
    void* ours;
  } calls[] = {{0x4FF03A, 0x4FEAB0, reinterpret_cast<void*>(&DressInBattle)},
               {0x4FF0CA, 0x4FEAB0, reinterpret_cast<void*>(&DressInBattle)},
               {0x4FF1A8, 0x4FEAB0, reinterpret_cast<void*>(&DressInBattle)},
               {0x4FF146, 0x4FEBF0, reinterpret_cast<void*>(&DressInMenu)}};
  for (const auto& c : calls) {
    uint8_t code[5] = {0xE8};
    const auto to = static_cast<int32_t>(c.target - (c.at + 5));
    std::memcpy(code + 1, &to, 4);
    if (!hooks::Matches(c.at, code, sizeof(code))) return false;
  }
  for (const auto& c : calls) {
    const auto to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(c.ours) - (c.at + 5));
    hooks::Write(c.at + 1, &to, sizeof(to));
  }
  return true;
}

}  // namespace dw5::modes::parts
