#include "modes/modes.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "modes/call.h"
#include "modes/empires.h"
#include "modes/keyboard.h"
#include "modes/parts.h"
#include "modes/weapon.h"
#include "modes/words.h"
#include "text/english.h"

// The game's program still holds the code of Xtreme Legends' Destiny Mode and Edit Mode (create an
// officer). What the PC release lacks is their two lines in the main menu, their files and a way to
// pick a letter on the name screen. The files come from the player's own Xtreme Legends disc, as
// linkdata\LINKDAT2: entries 2171 and up, where the game itself looks for them.
// Some numbers the old code asks for belong to other files in this release; those are looked up under
// numbers of our own past the end.
namespace dw5::modes {
namespace {

// ---- the archive -------------------------------------------------------------
struct Entry {
  uint32_t sector, sectors, size, unused;
};
constexpr int kFirst = 2171, kLast = 2492;
constexpr int kPoses = 2403, kScripts = 2456, kBattles = 2478;  // ours

// The game's table of archives: their indexes and how many entries each has. 0 = LINKDATA, 1 = LINKDAT2, which goes on where 0 ends.
struct Archives {
  const Entry* index[14];
  int count[7];
};
static_assert(offsetof(Archives, count) == 0x6E06B0 - 0x6E0678);
const Archives* g_archives = reinterpret_cast<const Archives*>(0x6E0678);

const Entry* Find(int entry) {
  const Entry* index = g_archives->index[1];
  const int first = g_archives->count[0], count = g_archives->count[1];
  if (!index || first != kFirst || entry < first || entry >= first + count) return nullptr;
  return index + (entry - first);
}
// The game waits for ever on a file it cannot read, so everything has to be there. Entries nobody asks for hold 16 zeros.
bool Have(int from, int to) {
  for (int i = from; i <= to; ++i) {
    const Entry* e = Find(i);
    if (!e || e->size <= 16) {
      LOG("modes: file %d is missing", i);
      return false;
    }
  }
  return true;
}
bool HaveEditor() {
  static const bool have = Find(kFirst) && Have(0x880, 0x880) && Have(0x889, 0x889) && Have(0x88E, 0x88F) && Have(2199, 2218) &&
                           Have(2402, 2402);
  return have;
}
bool HaveDestiny() {
  static const bool have = HaveEditor() && Have(0x87D, 0x87E) && Have(0x881, 0x888) && Have(0x891, 0x891) && Have(0x893, 0x895) &&
                           Have(kPoses, kLast);
  return have;
}

using LoadFn = void*(__cdecl*)(int heap, int entry);
const auto Load = reinterpret_cast<LoadFn>(0x41AD90);
using PosesFn = void(__cdecl*)(int entry, int who);
const auto LoadPoses = reinterpret_cast<PosesFn>(0x48C6D0);

void __cdecl CampPoses(int entry, int who) { LoadPoses(entry - 0x890 + kPoses, who); }
void* __cdecl MissionScript(int heap, int entry) { return Load(heap, entry - 0x896 + kScripts); }
void* __cdecl BattleFile(int heap, int entry) {
  const int battle = entry - 0x85A;
  return Load(heap, battle >= 56 && battle < 71 ? battle - 56 + kBattles : entry);
}

// Four files are read a piece at a time, at positions fixed in the code. The converted pictures are larger, so
// their pieces are; all pieces of a file have the same size.
using PieceFn = void*(__cdecl*)(int heap, int entry, int start, int sectors);
PieceFn g_piece = nullptr;
void* __cdecl Hook_Piece(int heap, int entry, int start, int sectors) {
  const int pieces = entry == 0x882 ? 3 : entry == 0x883 || entry == 0x885 ? 2 : entry == 0x886 ? 52 : 0;
  const Entry* e = pieces ? Find(entry) : nullptr;
  if (e && sectors > 0) {
    const int size = static_cast<int>(e->sectors) / pieces;
    start = start / sectors * size;
    sectors = size;
  }
  return g_piece(heap, entry, start, sectors);
}

// ---- main menu ---------------------------------------------------------------
// Row 7, "load original", is in no list this release makes: its place starts Empires (empires.h; the picture is ours).
constexpr int kDestinyRow = 9, kEditRow = 11, kLegendRow = 8, kChallengeRow = 2, kEmpiresRow = 7;
constexpr int kDestinyState = 15, kEditState = 17, kEmpiresState = 13, kRoom = 13;  // states: the game's table at 697E14
int g_came_from = -1;
bool g_empires = false;  // the row is ours

using MenuFn = void(__cdecl*)(int came_from);
MenuFn g_menu = nullptr;
void __cdecl Hook_Menu(int came_from) {
  g_came_from = came_from;
  g_menu(came_from);
}

bool AddRow(uint8_t* menu, int row, int after) {
  int& count = *reinterpret_cast<int*>(menu + 0x9EC0);
  int& current = *reinterpret_cast<int*>(menu + 0x9EC8);
  int* rows = reinterpret_cast<int*>(menu + 0x9ED0);
  if (count >= kRoom) return false;
  int at = 0;
  for (int i = 0; i < count; ++i) {
    if (rows[i] == row) return false;
    if (rows[i] == after) at = i + 1;
  }
  if (!at) return false;
  std::memmove(rows + at + 1, rows + at, (count - at) * sizeof(int));
  rows[at] = row;
  ++count;
  if (current >= at) ++current;
  if (g_came_from == (row == kDestinyRow ? kDestinyState : row == kEditRow ? kEditState : kEmpiresState)) current = at;
  return true;
}

// Runs right after the game has made its list of rows.
using WheelFn = void(__cdecl*)();
WheelFn g_wheel = nullptr;
void __cdecl Hook_Wheel() {
  if (auto* menu = *reinterpret_cast<uint8_t**>(0x7E561C)) {
    if (HaveDestiny()) AddRow(menu, kDestinyRow, kLegendRow);
    if (HaveEditor()) AddRow(menu, kEditRow, kChallengeRow);
    g_empires = empires::Installed() && (AddRow(menu, kEmpiresRow, kDestinyRow) || AddRow(menu, kEmpiresRow, kLegendRow));
  }
  g_wheel();
}

// The state the row leads to. The game has faded its menu out and freed its pictures by then, and makes both again afterwards, as after
// every other mode: the main loop goes from here to the menu, which starts on our row.
constexpr uintptr_t kStateCall = 0x449AEC;  // where the main loop (0x449990) runs state 13; its result is not looked at
void(__cdecl* g_own_state)() = reinterpret_cast<void(__cdecl*)()>(0x52B140);
void __cdecl EmpiresState() {
  if (!g_empires) return g_own_state();
  empires::Run();
}

// ---- name screen -------------------------------------------------------------
// The release has the screen but nothing that reacts while a letter is being chosen, and its letters are Japanese.
struct NameScreen {
  uint8_t before[0x12B24];
  int mode;  // 0 tabs, 1 letters
  uint8_t a[0x12B30 - 0x12B28];
  int page, tab, column, row;
  uint8_t b[0x12B58 - 0x12B40];
  int length;
  uint8_t c[0x12B6B - 0x12B5C];
  char name[keyboard::kMaxName + 1];
};
static_assert(offsetof(NameScreen, page) == 0x12B30 && offsetof(NameScreen, length) == 0x12B58 && offsetof(NameScreen, name) == 0x12B6B);
NameScreen* Names() { return *reinterpret_cast<NameScreen**>(0x845E98); }

const auto Pressed = reinterpret_cast<unsigned(__cdecl*)(int pad)>(0x5C7380);
const auto Repeated = reinterpret_cast<unsigned(__cdecl*)(int pad)>(0x5C73A0);
const auto PlaySound = reinterpret_cast<void(__cdecl*)(int, int)>(0x5C94E0);

std::string NameOf(const NameScreen& n) { return std::string(n.name, strnlen(n.name, keyboard::kMaxName)); }

using NameFn = int(__cdecl*)();
NameFn g_name = nullptr;
int __cdecl Hook_Name() {
  NameScreen& n = *Names();
  keyboard::State s;
  s.letters = n.mode == 1;
  s.tab = n.tab, s.column = n.column, s.row = n.row;
  s.name = NameOf(n);
  for (char c : s.name)
    if (static_cast<unsigned char>(c) >= 0x80) {  // a Chinese name cannot be edited letter by letter
      s.name.clear();
      break;
    }
  keyboard::Sound sound;
  const int result = keyboard::Update(&s, Pressed(0), Repeated(0), &sound);
  if (sound != keyboard::kSilent) PlaySound(0, sound);
  n.mode = s.letters ? 1 : 0;
  n.page = 0;
  n.tab = s.tab, n.column = s.column, n.row = s.row;
  n.length = static_cast<int>(s.name.size());
  std::memset(n.name, 0, sizeof(n.name));
  std::memcpy(n.name, s.name.data(), s.name.size());
  return result;
}

// The bar under the name: where the next letter goes, or under the whole name when it is done. The game counts
// 16 units for every two bytes.
using BarFn = void(__cdecl*)(void* out, int x, int y, int z, int w, int h);
const auto DrawBar = reinterpret_cast<BarFn>(0x5C3EA0);
void __cdecl NameBar(void* out, int x, int y, int z, int, int h) {
  const NameScreen& n = *Names();
  const std::string name = NameOf(n);
  const bool done = n.tab == keyboard::kTabs - 1 && n.mode == 0;
  const int half = static_cast<int>(name.size()) / 2;
  const int left = done ? x : x - 16 * (half < 3 ? half : 3);
  constexpr float kBox = 64;
  float width = text::LabelWidth(name + ".", 16) - text::LabelWidth(".", 16);
  if (width > kBox) width = kBox;
  if (done) {
    if (width < 8) width = 8;
    DrawBar(out, left, y, z, static_cast<int>(width), h);
  } else {
    if (width > kBox - 8) width = kBox - 8;
    DrawBar(out, left + static_cast<int>(width), y, z, 8, h);
  }
}

// ---- installing --------------------------------------------------------------
// The release draws the pages of both modes from sheets 1.5 times the disc's size, but some of its sizes on the screen
// were made 1.5 times larger with them: rows run off the bottom and the panels cover the figure. This is a table of its
// own, so that an unknown byte here never takes the modes away.
struct Size {
  uint32_t at;
  uint8_t count, old[8], ours[8];
};
const Size kSizes[] = {
#include "modes/geometry.inc"
};
void FixSizes() {
  for (const Size& s : kSizes)
    if (!hooks::Matches(s.at, s.old, s.count)) {
      LOG("modes: page sizes left alone, other code at %08X", s.at);
      return;
    }
  for (const Size& s : kSizes) hooks::Write(s.at, s.ours, s.count);
}

// The pictures of the weapons are the release's own, 1.5 times the disc's: 288x192 for the large card and 144x96 for the
// small ones. Its other pages ask for that; the two weapon pages of Destiny Mode (in the camp, and after a battle) still
// ask for 192x128 and 96x64, and show the left upper two thirds. 144 does not fit into the short instructions there, so
// the calls go through here. The three cards of a new officer (0x5598EC) come from the disc's own sheet and are right.
void(__cdecl* g_rect)(void*, int, int, int, int, int, int, int, int, int, int, int) =
    reinterpret_cast<void(__cdecl*)(void*, int, int, int, int, int, int, int, int, int, int, int)>(0x5C3750);
void __cdecl WeaponCard(void* out, int x, int y, int z, int w, int h, int u, int v, int tw, int th, int a, int b) {
  g_rect(out, x, y, z, w, h, u, v, tw * 3 / 2, th * 3 / 2, a, b);
}
void(__cdecl* g_rect_in)(void*, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int) =
    reinterpret_cast<void(__cdecl*)(void*, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int)>(0x5C39B0);
void __cdecl WeaponCardIn(void* out, int lo, int hi, int x, int y, int z, int w, int h, int u, int v, int tw, int th, int a, int b, int c, int d) {
  g_rect_in(out, lo, hi, x, y, z, w, h, u, v, tw * 3 / 2, th * 3 / 2, a, b, c, d);
}
void FixWeaponCards() {
  const Call calls[] = {{0x55E7C9, 0x5C3750, reinterpret_cast<void*>(&WeaponCard)},     // camp: the four slots
                        {0x55E9C3, 0x5C3750, reinterpret_cast<void*>(&WeaponCard)},     // camp: the chosen one
                        {0x56B6BA, 0x5C39B0, reinterpret_cast<void*>(&WeaponCardIn)},   // after a battle: the chosen one
                        {0x56B810, 0x5C39B0, reinterpret_cast<void*>(&WeaponCardIn)}};  // after a battle: slots and found
  for (const Call& c : calls)
    if (!IsCall(c)) {
      LOG("modes: weapon cards left alone, other code at %08X", static_cast<unsigned>(c.at));
      return;
    }
  for (const Call& c : calls) Redirect(c);
}

// ---- the officer's figure ------------------------------------------------------
// The release's draw call for the figure of both modes (0x4FEA80) lost the part that draws the models. The encyclopedia
// and the camp still draw theirs: they leave a mark among the 2D drawing, and when the drawing gets there the game calls
// them back for the 3D part. The figure of the modes goes the same way.
constexpr Call kFigure = {0x48B63F, 0x4FEA80, nullptr};
void** g_at_mark = reinterpret_cast<void**>(0x6BAC58 + 0x140);
auto g_mark = reinterpret_cast<void(__cdecl*)()>(0x5C35B0);
void __cdecl DrawFigure() {
  reinterpret_cast<void(__cdecl*)()>(0x47B3C0)();  // models, as the encyclopedia draws them
  reinterpret_cast<void(__cdecl*)()>(0x5C4390)();  // drawing area back to the whole screen
}
// The number the game hands over goes from 128 to 0 on the way to the close-up of the face and stays there. The release
// does not use it; it is not how solid the figure is, which would be gone just when it is to be looked at.
void __cdecl Figure(int) {
  g_mark();
  *g_at_mark = reinterpret_cast<void*>(&DrawFigure);
}
void FixFigure() {
  const uint8_t draw[] = {0x6A, 0x00, 0xE8, 0xC9, 0x40, 0x08, 0x00, 0x59, 0xC3}, mark[] = {0x83, 0xEC, 0x34, 0xA1, 0x90, 0xB9, 0x6A, 0x00},
                area[] = {0x68, 0xBF, 0x01, 0x00, 0x00, 0x6A, 0x00, 0x68, 0xFF, 0x01, 0x00, 0x00},
                table[] = {0xB8, 0x58, 0xAC, 0x6B, 0x00, 0xC3};
  if (!IsCall(kFigure) || !hooks::Matches(0x47B3C0, draw, sizeof(draw)) || !hooks::Matches(0x5C35B0, mark, sizeof(mark)) ||
      !hooks::Matches(0x5C4390, area, sizeof(area)) || !hooks::Matches(0x4172B0, table, sizeof(table))) {
    LOG("modes: figure left alone, other code");
    return;
  }
  Redirect({kFigure.at, kFigure.target, reinterpret_cast<void*>(&Figure)});
}

// The close-up of the face stands in front of the joint between the eyes. The code still has that joint's number on the
// disc, 75 for a man and 74 for a woman; the skeletons of this release are shorter, and there those two are at the waist
// and the hips. Here it is 66 for either.
void FixFace() {
  const uint8_t old[] = {0x6A, 0x4B, 0xEB, 0x02, 0x6A, 0x4A, 0x6A, 0x00}, eyes = 66;
  if (!hooks::Matches(0x48B6D4, old, sizeof(old))) {
    LOG("modes: close-up of the face left alone, other code");
    return;
  }
  hooks::Write(0x48B6D5, &eyes, 1);
  hooks::Write(0x48B6D9, &eyes, 1);
}

// ---- Destiny's battles ---------------------------------------------------------
// The five map files of battles 56 to 70 are in the archive but empty. Those battles are fought on the ground of other
// battles (on the disc their files are the same but for gates that stay shut), so they get the files of those.
struct Maps {
  uintptr_t at;  // entry number of every battle
  int first;     // that of battle 0; each battle has five files in a row
  bool narrow;   // 16 bits instead of 32
};
constexpr Maps kMaps[] = {{0x699890, 0x61A, false}, {0x699CA0, 0x61B, false}, {0x699C08, 0x61C, true}, {0x6999B8, 0x61D, false}, {0x699AE0, 0x61E, false}};
constexpr int kFirstEmpty = 56;
constexpr uint8_t kGround[] = {5, 7, 12, 11, 14, 15, 19, 22, 21, 9, 23, 24, 10, 29, 30};
void FixMaps() {
  for (const Maps& m : kMaps)
    for (int i = 0; i < static_cast<int>(sizeof(kGround)); ++i) {
      const int entry = m.first + 5 * (kFirstEmpty + i), size = m.narrow ? 2 : 4;
      if (!hooks::Matches(m.at + (kFirstEmpty + i) * size, reinterpret_cast<const uint8_t*>(&entry), size)) {
        LOG("modes: Destiny's battles left alone, other numbers at %08X", static_cast<unsigned>(m.at + (kFirstEmpty + i) * size));
        return;
      }
    }
  for (const Maps& m : kMaps)
    for (int i = 0; i < static_cast<int>(sizeof(kGround)); ++i) {
      const int entry = m.first + 5 * kGround[i], size = m.narrow ? 2 : 4;
      hooks::Write(m.at + (kFirstEmpty + i) * size, &entry, size);
    }
}

}  // namespace

void Install() {
  static bool done = false;
  if (done) return;
  done = true;
  const Call calls[] = {{0x48B481, 0x48C6D0, reinterpret_cast<void*>(&CampPoses)},
                        {0x553991, 0x41AD90, reinterpret_cast<void*>(&MissionScript)},
                        {0x54A99C, 0x41AD90, reinterpret_cast<void*>(&BattleFile)},
                        // The table of the figure's parts (0x75E360): the release still uses it, but the functions that made it and let go of it are empty.
                        {0x48B39B, 0x5ADBA0, reinterpret_cast<void*>(&parts::MakeTable)},  // editor
                        {0x48B3FB, 0x5ADBA0, reinterpret_cast<void*>(&parts::MakeTable)},  // Destiny, new officer
                        {0x48B468, 0x5ADBA0, reinterpret_cast<void*>(&parts::MakeTable)},  // Destiny, camp
                        {0x48B4E4, 0x5ADBA0, reinterpret_cast<void*>(&parts::FreeTable), 0xE9},
                        {0x48B509, 0x5ADBA0, reinterpret_cast<void*>(&parts::FreeTable), 0xE9},
                        {0x48B524, 0x5ADBA0, reinterpret_cast<void*>(&parts::FreeTable), 0xE9},
                        {0x48B549, 0x5ADBA0, reinterpret_cast<void*>(&parts::FreeTable), 0xE9},
                        {kStateCall, 0x52B140, reinterpret_cast<void*>(&EmpiresState)},
                        {0x50BE46, 0x5C3EA0, reinterpret_cast<void*>(&NameBar)}};
  struct Hook {
    uintptr_t at;
    uint8_t bytes[10];
    void* detour;
    void** original;
    const char* name;
  } const list[] = {
      {0x41AD40, {0x56, 0x57, 0x6A, 0x01, 0xE8, 0x37, 0xFA, 0xFF, 0xFF, 0x8B}, reinterpret_cast<void*>(&Hook_Piece), reinterpret_cast<void**>(&g_piece), "file pieces"},
      {0x505A50, {0x51, 0x53, 0x55, 0x56, 0x57, 0x68, 0x08, 0x9F, 0x00, 0x00}, reinterpret_cast<void*>(&Hook_Menu), reinterpret_cast<void**>(&g_menu), "main menu"},
      {0x505670, {0x83, 0xEC, 0x24, 0x53, 0x55, 0x56, 0x57, 0xA1, 0x1C, 0x56}, reinterpret_cast<void*>(&Hook_Wheel), reinterpret_cast<void**>(&g_wheel), "main menu rows"},
      {0x50BBF0, {0x53, 0x56, 0x8B, 0x35, 0x98, 0x5E, 0x84, 0x00, 0x57, 0x6A}, reinterpret_cast<void*>(&Hook_Name), reinterpret_cast<void**>(&g_name), "name screen"},
  };
  // Row step of the letters' frame (28, though the letters are 24 apart); gap and group of page 0; columns and rows of page 0.
  const uint8_t step[] = {0x6B, 0xC9, 0x1C}, gap[] = {0x0E, 0x0E, 0x0E, 0x00}, size[] = {15, 0, 0, 0, 6, 0, 0, 0};
  const uint8_t width_a[] = {0x00, 0x00}, width_b[] = {0x00, 0x00};
  bool known = hooks::Matches(0x50CAAB, step, sizeof(step)) && hooks::Matches(0x660214, gap, sizeof(gap)) &&
               hooks::Matches(0x69837C, size, sizeof(size)) && hooks::Matches(0x65FF84 + 2 * kEditRow, width_a, 2) &&
               hooks::Matches(0x65FFA0 + 2 * kDestinyRow, width_b, 2) && hooks::Matches(0x65FF84 + 2 * kEmpiresRow, width_a, 2) &&
               hooks::Matches(0x65FFA0 + 2 * kEmpiresRow, width_b, 2);
  // Row 7 leads to state 13, and that state to our call.
  const uint8_t state[] = {kEmpiresState, 0, 0, 0}, run[] = {0xEC, 0x9A, 0x44, 0x00};
  known &= hooks::Matches(0x697E14 + 4 * kEmpiresRow, state, sizeof(state)) && hooks::Matches(0x449B0C + 4 * kEmpiresState, run, sizeof(run));
  for (const Call& c : calls) known &= IsCall(c);
  for (const Hook& h : list) known &= hooks::Matches(h.at, h.bytes, sizeof(h.bytes));
  if (!known) {
    LOG("modes: not the known code, left alone");
    return;
  }
  for (const Hook& h : list)
    if (!hooks::Detour(reinterpret_cast<void*>(h.at), h.detour, h.original, h.name)) return;
  for (const Call& c : calls) Redirect(c);
  static const char* sheet = keyboard::Sheet();
  const auto page = reinterpret_cast<uintptr_t>(&sheet);
  hooks::Write(0x698278, &page, sizeof(page));
  const int cells[] = {keyboard::kColumns, keyboard::kRows};
  hooks::Write(0x69837C, cells, sizeof(cells));
  const uint8_t no_gap = 0, row_step = 24;
  hooks::Write(0x660214, &no_gap, 1);
  hooks::Write(0x50CAAD, &row_step, 1);
  const uint16_t edit_width = 168, destiny_width = 190, empires_width = 96, empires_width_b = 104;  // as for rows with labels of the same length
  hooks::Write(0x65FF84 + 2 * kEditRow, &edit_width, 2);
  hooks::Write(0x65FFA0 + 2 * kDestinyRow, &destiny_width, 2);
  hooks::Write(0x65FF84 + 2 * kEmpiresRow, &empires_width, 2);
  hooks::Write(0x65FFA0 + 2 * kEmpiresRow, &empires_width_b, 2);
  FixSizes();
  FixWeaponCards();
  FixFigure();
  FixFace();
  FixMaps();
  words::Install();
  weapon::Install();  // no question about the files here: the answer is kept, and the game may not have read its index yet
  if (!parts::Install()) LOG("modes: officers of your own stay without bodies, other code");
  LOG("modes: ready");
}

}  // namespace dw5::modes
