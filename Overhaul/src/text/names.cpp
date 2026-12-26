#include "text/names.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/hooks.h"
#include "core/log.h"
#include "gfx/atlas.h"
#include "text/english.h"
#include "text/font.h"
#include "text/layout.h"
#include "text/strings.h"

namespace dw5::names {
namespace {

// A character number n stands for cell n/2 of a font sheet of 42 cells a row, 24 units
// each. Ours are cells of our own sheet. 8192 rows are added to tell them apart: the game
// works the position out in 16 bits, where 8192 * 24 comes to nothing.
constexpr int kPerRow = 42, kRows = 42, kCell = font::kCell;
constexpr int kOurs = 8192 * kPerRow * 2;
constexpr int kMaxCells = 6;
constexpr int kShown = 23;  // units of a cell that reach the screen

const auto Name = reinterpret_cast<const char*(__cdecl*)(int id)>(0x5B3DE0);
using CountFn = int(__cdecl*)(int id);
using CharFn = int(__cdecl*)(int id, int i);
using SheetFn = uint64_t(__cdecl*)(int colour, int character);
using CellFn = void(__cdecl*)(uint8_t* quad, int character, int colour);
CountFn g_count = nullptr;
CharFn g_char = nullptr;
SheetFn g_sheet = nullptr;
CellFn g_cell = nullptr;
void* g_head = nullptr;

struct Cells {
  int first = 0, n = 0;
};
std::map<std::string, Cells> g_names, g_heads;
int g_next = 0;
atlas::Ref g_ref;
int g_state = 0;  // 1 = sheet ready, -1 = failed

bool Ready() {
  if (!g_state) g_state = text::FontReady() && atlas::Create(atlas::kNamePage, atlas::kLog2Units, atlas::kLog2Units, atlas::kScale, &g_ref) ? 1 : -1;
  return g_state > 0;
}

// Room for n cells next to each other in the sheet.
int Take(int n) {
  if (g_next % kPerRow + n > kPerRow) g_next = (g_next / kPerRow + 1) * kPerRow;
  if (g_next + n > kPerRow * kRows) {  // full: start over
    g_names.clear();
    g_heads.clear();
    g_next = 0;
  }
  const int first = g_next;
  g_next += n;
  return first;
}

const Cells* Make(const char* s) {
  if (!s || !*s || !text::HasEnglish(s) || !Ready()) return nullptr;
  if (auto it = g_names.find(s); it != g_names.end()) return &it->second;
  const std::string name = s;
  const int k = atlas::kScale;
  const int wide = std::max(1, static_cast<int>(std::ceil(text::Widest(text::Break(s, font::Widths(), 0, 0, 0)) * kCell)));
  Cells c;
  c.n = std::min(kMaxCells, (wide + kShown - 1) / kShown);
  c.first = Take(c.n);
  // The whole name, then cut into cells that each repeat a little of their neighbours,
  // because only the middle 23 units of a cell are shown.
  std::vector<uint32_t> line, cell(static_cast<size_t>(kCell * k) * (kCell * k));
  const int lw = (wide + 2) * k, lh = kCell * k;
  font::Render(name, 0xB4AEB4, lw, lh, &line);
  const float room = static_cast<float>(c.n * kShown * k), text_w = static_cast<float>(wide * k);
  const float squeeze = std::max(1.0f, text_w / room), left = std::max(0.0f, (room - text_w) / 2);
  for (int i = 0; i < c.n; ++i) {
    for (int y = 0; y < kCell * k; ++y) {
      for (int x = 0; x < kCell * k; ++x) {
        const float at = (i * kShown * k + x - k / 2 - left) * squeeze;
        const int x0 = static_cast<int>(std::floor(at));
        const float part = at - x0;
        auto alpha = [&](int px) { return px < 0 || px >= lw ? 0.0f : static_cast<float>(line[static_cast<size_t>(y) * lw + px] >> 24); };
        const float a = alpha(x0) * (1 - part) + alpha(x0 + 1) * part;
        cell[static_cast<size_t>(y) * kCell * k + x] = 0xB4AEB4u | static_cast<uint32_t>(a + 0.5f) << 24;
      }
    }
    const int at = c.first + i;
    atlas::Write(atlas::kNamePage, at % kPerRow * kCell * k, at / kPerRow * kCell * k, kCell * k, kCell * k, cell.data());
  }
  return &(g_names[name] = c);
}

const Cells* Find(int id) { return Make(strings::Expand(Name(id))); }

// ---- names over heads -----------------------------------------------------------------------
// The game draws each character there as eight dark copies around a coloured one, one character after the other. With a
// Chinese character in each cell that is an outline; with an English name cut into cells the dark copies of a cell lie on
// the letters of the cell before it. So the name is one piece here: the game is told of one character, which then is
// made as wide as the name.
constexpr uintptr_t kHeadCount = 0x50A556, kHeadChar = 0x50A594;
constexpr int kPiece = 0x220, kMaxPieces = 50;

// A name in one piece in the sheet, in the middle of as many whole cells as the game expects it to take.
const Cells* MakeHead(const char* s) {
  if (!s || !*s || !text::HasEnglish(s) || !Ready()) return nullptr;
  if (auto it = g_heads.find(s); it != g_heads.end()) return &it->second;
  const std::string name = s;
  const int k = atlas::kScale;
  const int wide = std::max(1, static_cast<int>(std::ceil(text::Widest(text::Break(s, font::Widths(), 0, 0, 0)) * kCell)));
  Cells c;
  c.n = std::min(kMaxCells, (wide + kShown - 1) / kShown);
  c.first = Take(c.n);
  std::vector<uint32_t> line;
  const int lw = (wide + 2) * k, lh = kCell * k, w = c.n * kCell * k;
  font::Render(name, 0xB4AEB4, lw, lh, &line);
  std::vector<uint32_t> piece(static_cast<size_t>(w) * lh, 0xB4AEB4u);
  const float room = static_cast<float>(w - k), text_w = static_cast<float>(wide * k);
  const float squeeze = std::max(1.0f, text_w / room), left = std::max(0.0f, std::floor((room - text_w) / 2));
  for (int y = 0; y < lh; ++y) {
    for (int x = 0; x < w; ++x) {
      const float at = (x - k / 2 - left) * squeeze;  // half a unit in: where the game's texture coordinates begin
      const int x0 = static_cast<int>(std::floor(at));
      const float part = at - x0;
      auto alpha = [&](int px) { return px < 0 || px >= lw ? 0.0f : static_cast<float>(line[static_cast<size_t>(y) * lw + px] >> 24); };
      const float a = alpha(x0) * (1 - part) + alpha(x0 + 1) * part;
      piece[static_cast<size_t>(y) * w + x] |= static_cast<uint32_t>(a + 0.5f) << 24;
    }
  }
  atlas::Write(atlas::kNamePage, c.first % kPerRow * kCell * k, c.first / kPerRow * kCell * k, w, lh, piece.data());
  return &(g_heads[name] = c);
}

const Cells* FindHead(int id) { return MakeHead(strings::Expand(Name(id))); }

// The right edge of one of the nine quads, moved out by so many cells: texture and position in 16ths of a unit.
void Widen(uint8_t* uv, uint8_t* xy, uint8_t* clamp, int cells) {
  *reinterpret_cast<uint16_t*>(uv) += static_cast<uint16_t>(cells * kCell * 16);
  *reinterpret_cast<uint16_t*>(xy) += static_cast<uint16_t>(cells * kCell * 16);
  *reinterpret_cast<uint32_t*>(clamp) += static_cast<uint32_t>(cells * kCell) << 14;
}

void __cdecl AfterHead(uint8_t* list, int id, int before, int after) {
  if (after != before + 1 || before < 0 || before >= kMaxPieces) return;
  const Cells* c = FindHead(id);
  if (!c || c->n < 2) return;
  uint8_t* piece = list + before * kPiece + 0x28;
  *reinterpret_cast<uint32_t*>(piece) += static_cast<uint32_t>((c->n - 1) * kCell) << 14;
  for (int i = 0; i < 8; ++i) {
    uint8_t* q = piece + 0x48 + i * 0x30;
    Widen(q + 0x10, q + 0x18, q - 8, c->n - 1);
  }
  Widen(piece + 0x1F8, piece + 0x200, piece + 0x1D8, c->n - 1);
}

// eax: how many pieces the list has; five arguments; back comes the new number.
__declspec(naked) void Hook_Head() {
  __asm {
    push eax
    push dword ptr [esp + 0x18]
    push dword ptr [esp + 0x18]
    push dword ptr [esp + 0x18]
    push dword ptr [esp + 0x18]
    push dword ptr [esp + 0x18]
    call dword ptr [g_head]
    add esp, 20
    pop ecx  // the number before
    push eax
    push eax
    push ecx
    push dword ptr [esp + 0x14]  // the officer
    push dword ptr [esp + 0x14]  // the list
    call AfterHead
    add esp, 16
    pop eax
    ret
  }
}

int g_last_count = 0;

int __cdecl Hook_Count(int id) {
  if (reinterpret_cast<uintptr_t>(_ReturnAddress()) == kHeadCount) return g_head && FindHead(id) ? 1 : g_count(id);
  const Cells* c = Find(id);
  g_last_count = c ? c->n : 0;
  return c ? c->n : g_count(id);
}

int __cdecl Hook_Char(int id, int i) {
  if (reinterpret_cast<uintptr_t>(_ReturnAddress()) == kHeadChar) {
    const Cells* head = g_head ? FindHead(id) : nullptr;
    return head ? kOurs + head->first * 2 : g_char(id, i);
  }
  const Cells* c = Find(id);
  if (!c) return g_char(id, i);
  return i < c->n ? kOurs + (c->first + i) * 2 : *reinterpret_cast<const uint16_t*>(0x89F1C4);  // or a blank
}

uint64_t __cdecl Hook_Sheet(int colour, int character) {
  if (character < kOurs) return g_sheet(colour, character);
  return static_cast<uint64_t>(g_ref.hi) << 32 | g_ref.lo;
}

// The enemy's bar has seven cells: the name, then two characters for "unit" that the game keeps
// at 0x775880. They become "Unit" behind an English name that leaves room for both.
int Unit(int character) {
  for (int i = 0; i < 2; ++i) {
    if (character != *reinterpret_cast<const uint16_t*>(0x775880 + 2 * i)) continue;
    const Cells* c = Make("Unit");
    if (!c) return character;
    return g_last_count <= 5 && i < c->n ? kOurs + (c->first + i) * 2 : *reinterpret_cast<const uint16_t*>(0x89F1C4);
  }
  return character;
}

void __cdecl Hook_Cell(uint8_t* quad, int character, int colour) {
  if (reinterpret_cast<uintptr_t>(_ReturnAddress()) == 0x4DA546 && g_last_count && character < kOurs) character = Unit(character);
  g_cell(quad, character < kOurs ? character : character & 1, colour);  // a valid sheet to begin with
  if (character < kOurs) return;
  const int cell = (character - kOurs) / 2;
  const uint32_t u = cell % kPerRow * kCell, v = cell / kPerRow * kCell;
  auto put = [&](int at, uint32_t value) { *reinterpret_cast<uint32_t*>(quad + at) = value; };
  put(0x08, g_ref.lo);
  put(0x0C, g_ref.hi);
  const uint64_t clamp = (((((static_cast<uint64_t>(v) + 23) << 10 | v) << 10 | (u + 23)) << 10 | u) << 4) | 0xA;
  put(0x10, static_cast<uint32_t>(clamp));
  put(0x14, static_cast<uint32_t>(clamp >> 32));
  put(0x20, (v * 16 + 8) << 16 | (u * 16 + 8));
  put(0x30, (v * 16 + 0x178) << 16 | (u * 16 + 0x178));
}

}  // namespace

void Install() {
  struct Hook {
    uintptr_t at;
    uint8_t bytes[12];
    void* detour;
    void** original;
    const char* name;
  } const list[] = {
      {0x5C2BD0, {0x8b, 0x44, 0x24, 0x04, 0x0f, 0xb6, 0x80, 0xf0, 0xda, 0x89, 0x00, 0xc3}, reinterpret_cast<void*>(&Hook_Count), reinterpret_cast<void**>(&g_count), "name length"},
      {0x5C2BE0, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x4c, 0x24, 0x08, 0x8d, 0x04, 0x40, 0x8d}, reinterpret_cast<void*>(&Hook_Char), reinterpret_cast<void**>(&g_char), "name character"},
      {0x5C1D70, {0x8b, 0x44, 0x24, 0x08, 0x8b, 0x4c, 0x24, 0x04, 0x83, 0xe0, 0x01, 0x8d}, reinterpret_cast<void*>(&Hook_Sheet), reinterpret_cast<void**>(&g_sheet), "character sheet"},
      {0x5C2560, {0x8b, 0x44, 0x24, 0x08, 0x8b, 0x54, 0x24, 0x0c, 0x8b, 0xc8, 0x53, 0x55}, reinterpret_cast<void*>(&Hook_Cell), reinterpret_cast<void**>(&g_cell), "character cell"},
  };
  bool known = true;
  for (const Hook& h : list) known &= hooks::Matches(h.at, h.bytes, sizeof(h.bytes));
  if (!known) {
    LOG("names: not the expected code; left alone");
    return;
  }
  const uint8_t head[] = {0x83, 0xEC, 0x50, 0x56, 0x8B, 0xF0, 0x8B, 0x44, 0x24, 0x64, 0xC1, 0xE0, 0x07};
  if (hooks::Matches(0x50A520, head, sizeof(head)))
    hooks::Detour(reinterpret_cast<void*>(0x50A520), reinterpret_cast<void*>(&Hook_Head), &g_head, "names over heads");
  for (const Hook& h : list) hooks::Detour(reinterpret_cast<void*>(h.at), h.detour, h.original, h.name);
}

}  // namespace dw5::names
