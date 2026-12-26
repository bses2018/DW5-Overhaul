// The lost modes without the game: the name screen, the menu rows, and the file numbers against a real LINKDAT2.IDX.
//   modes_test.exe [linkdata folder] [dw5english.dat] [sentences.bin] [endings.bin]
#include "../src/modes/modes.cpp"
#include "../src/text/strings.h"
#include "../src/core/settings.h"
#include "../src/modes/weapon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace dw5::log {
void Write(const char* f, ...) { printf("     log: %s\n", f); }
}  // namespace dw5::log
namespace dw5::hooks {
bool Detour(void*, void*, void**, const char*) { return true; }
std::map<uintptr_t, int> g_written;
bool Matches(uintptr_t, const uint8_t*, size_t) { return true; }
bool Write(uintptr_t at, const void* data, size_t size) {
  int v = 0;
  if (size <= sizeof(v)) memcpy(&v, data, size);
  g_written[at] = v;
  return true;
}
}  // namespace dw5::hooks
namespace dw5::settings {
void Register(Setting&) {}
const char* Nth(const char*, int) { return ""; }
}  // namespace dw5::settings
namespace dw5::text {
float LabelWidth(const std::string& s, float w) { return s.size() * w / 2; }
}  // namespace dw5::text

namespace dw5::empires {
bool g_there = false;
int g_runs = 0;
bool Installed() { return g_there; }
bool Run() { return ++g_runs != 0; }
}  // namespace dw5::empires

namespace dw5::strings {  // the disc's lists, from a dw5english.dat
std::vector<char> g_dat;
const char* Expand(const char* s) { return s; }
const char* Word(Words list, int index) {
  if (g_dat.empty()) return nullptr;
  const auto* h = reinterpret_cast<const uint32_t*>(g_dat.data());  // magic, version, count, pool, phrases, words
  const auto* w = reinterpret_cast<const uint32_t*>(g_dat.data() + 24 + 16 * h[2] + 12 * h[4]);
  for (uint32_t i = 0; i < h[5]; ++i)
    if (w[2 * i] == (static_cast<uint32_t>(list) << 16 | static_cast<uint32_t>(index))) return reinterpret_cast<const char*>(w + 2 * h[5]) + w[2 * i + 1];
  return nullptr;
}
}  // namespace dw5::strings

using namespace dw5;
int g_bad = 0;
void Check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  g_bad += !ok;
}

int g_entry, g_start, g_sectors;
void* __cdecl Piece(int, int entry, int start, int sectors) {
  g_entry = entry, g_start = start, g_sectors = sectors;
  return nullptr;
}

void Keyboard() {
  using namespace dw5::keyboard;
  State s;
  Sound snd;
  auto press = [&](unsigned b) { return Update(&s, b, b, &snd); };
  Check(press(kConfirm) == kInLetters && s.name.empty(), "confirm on the first tab goes to the letters");
  press(kConfirm);
  press(kRight), press(kDown), press(kConfirm);
  Check(s.name == "AO", "letters are picked where the frame is");
  press(kCancel);
  Check(s.name == "A" && snd == kBack && s.letters, "cancel takes the last letter away");
  press(kLeft), press(kLeft);
  Check(!s.letters && s.tab == 1, "left of the first letter is the tab beside it");
  press(kConfirm);
  Check(s.name == "A ", "space");
  s.tab = 4;
  Check(press(kConfirm) == kFinished && s.name == "A", "done, without the space at the end");
  s.tab = 3, press(kConfirm), s.tab = 4;
  Check(press(kConfirm) == kNoName, "no name is refused");
  s.tab = 1, press(kConfirm);
  Check(s.name.empty() && snd == kRefused, "a name cannot begin with a space");
  s.letters = true;
  for (int i = 0; i < 20; ++i) press(kConfirm);
  Check(s.name.size() == 8 && !s.letters && s.tab == 4, "eight letters, then the frame goes to Done");
  s.letters = true, s.column = kColumns - 1, s.row = 4;
  Check(LetterAt(s.column, s.row) == '\'' && press(kRight) == kInTabs && s.tab == 4, "right of the last letter");
  press(kUp);
  Check(s.tab == 3, "tabs go up");
  s.tab = 0, press(kUp);
  Check(s.tab == 4, "and around");
  press(kStart);
  Check(s.tab == 4 && !s.letters, "start goes to Done");
  Check(strlen(Sheet()) == 180, "90 letters on the sheet");
  bool seen[128] = {};
  for (int r = 0; r < kRows; ++r)
    for (int c = 0; c < kColumns; ++c) seen[static_cast<int>(LetterAt(c, r))] = true;
  int n = 0;
  for (bool b : seen) n += b;
  Check(n == kRows * kColumns, "every letter once");
}

void Menu() {
  std::vector<uint8_t> menu(0x9F08);
  *reinterpret_cast<int*>(menu.data() + 0x9F04) = 0x5AFE;
  int* rows = reinterpret_cast<int*>(menu.data() + 0x9ED0);
  int& count = *reinterpret_cast<int*>(menu.data() + 0x9EC0);
  int& current = *reinterpret_cast<int*>(menu.data() + 0x9EC8);
  auto fill = [&](std::vector<int> v, int cur, int from) {
    count = static_cast<int>(v.size()), current = cur, modes::g_came_from = from;
    memcpy(rows, v.data(), v.size() * 4);
    modes::AddRow(menu.data(), 9, 8), modes::AddRow(menu.data(), 11, 2);
    return std::vector<int>(rows, rows + count);
  };
  Check(fill({6, 0, 1, 8, 10, 2, 12, 3, 4, 5}, 0, 0) == std::vector<int>{6, 0, 1, 8, 9, 10, 2, 11, 12, 3, 4, 5} && current == 0, "rows with an interim save");
  Check(fill({0, 1, 8, 10, 2, 12, 3, 4, 5}, 4, 9) == std::vector<int>{0, 1, 8, 9, 10, 2, 11, 12, 3, 4, 5} && rows[current] == 2, "the current row stays");
  fill({0, 1, 8, 10, 2, 12, 3, 4, 5}, 0, 15);
  Check(rows[current] == 9, "back from Destiny Mode");
  fill({0, 1, 8, 10, 2, 12, 3, 4, 5}, 0, 17);
  Check(rows[current] == 11, "back from Edit Mode");
  fill({6, 0, 1, 8, 10, 2, 12, 3, 4, 5}, 0, 13);
  Check(modes::AddRow(menu.data(), 7, 9) && count == 13 && rows[current] == 7 &&
        std::vector<int>(rows, rows + 13) == std::vector<int>{6, 0, 1, 8, 9, 7, 10, 2, 11, 12, 3, 4, 5}, "Empires is the 13th row, and back from it");
  Check(*reinterpret_cast<int*>(menu.data() + 0x9F04) == 0x5AFE, "nothing behind the list is touched");
  Check(!modes::AddRow(menu.data(), 99, 9) && count == 13, "a 14th row is refused");
  fill({8, 9, 10, 2, 11, 3, 4, 5, 7}, 0, 0);
  Check(!modes::AddRow(menu.data(), 7, 9) && count == 9, "a list that has the game's own row 7 keeps it");

  // The state of row 7: ours only when the row is ours. Everything around it (the menu's pictures, freed and made again) is the game's.
  static int original = 0;
  modes::g_own_state = [] { ++original; };
  empires::g_runs = 0, modes::g_empires = true;
  modes::EmpiresState();
  Check(empires::g_runs == 1 && !original, "Empires in place of the game's own state");
  modes::g_empires = false;
  modes::EmpiresState();
  Check(empires::g_runs == 1 && original == 1, "not ours: the game's own state");

  // Weapon cards: the size read from the picture grows, everything else is handed on as it came.
  static std::vector<int> got;
  modes::g_rect = [](void*, int x, int y, int z, int w, int h, int u, int v, int tw, int th, int a, int b) { got = {x, y, z, w, h, u, v, tw, th, a, b}; };
  modes::g_rect_in = [](void*, int lo, int hi, int x, int y, int z, int w, int h, int u, int v, int tw, int th, int a, int b, int c, int d) {
    got = {lo, hi, x, y, z, w, h, u, v, tw, th, a, b, c, d};
  };
  modes::WeaponCard(nullptr, 124, 116, 0xFFC0, 123, 96, 0, 0, 96, 64, -1, -1);
  Check(got == std::vector<int>{124, 116, 0xFFC0, 123, 96, 0, 0, 144, 96, -1, -1}, "weapon cards in the camp: the whole picture");
  modes::WeaponCardIn(nullptr, 7, 8, 512, 448, 0, 0, 0, 0, 0, 192, 128, 2, 1, -1, -1);
  Check(got == std::vector<int>{7, 8, 512, 448, 0, 0, 0, 0, 0, 288, 192, 2, 1, -1, -1}, "weapon cards after a battle: the whole picture");
}

void Files(const char* folder) {
  static modes::Archives archives = {};
  modes::g_archives = &archives;
  modes::g_piece = &Piece;
  archives.count[0] = 2171;
  modes::Hook_Piece(1, 0x882, 0x74, 0x74);
  Check(g_start == 0x74 && g_sectors == 0x74, "no files: pieces as the game asked");
  Check(!modes::Find(2171), "no files: none found");
  const std::string path = std::string(folder) + "\\LINKDAT2.IDX";
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return Check(false, "LINKDAT2.IDX");
  uint32_t head[4];
  fread(head, 4, 4, f);
  static std::vector<modes::Entry> index(head[1]);
  fread(index.data(), sizeof(index[0]), index.size(), f);
  fclose(f);
  archives.index[1] = index.data();
  archives.count[1] = static_cast<int>(head[1]);
  Check(modes::HaveEditor() && modes::HaveDestiny(), "all files of both modes");
  const struct { int entry, old, pieces; } list[] = {{0x882, 0x74, 3}, {0x883, 0xCB, 2}, {0x885, 0x73, 2}, {0x886, 0x2F, 52}};
  bool ok = true;
  for (const auto& l : list) {
    const int all = static_cast<int>(modes::Find(l.entry)->sectors);
    ok &= all % l.pieces == 0;
    for (int i = 0; i < l.pieces; ++i) {
      modes::Hook_Piece(1, l.entry, i * l.old, l.old);
      ok &= g_sectors == all / l.pieces && g_start == i * g_sectors;
    }
  }
  Check(ok, "pieces of the four files");
  modes::Hook_Piece(1, 0x871, 5, 7);
  Check(g_entry == 0x871 && g_start == 5 && g_sectors == 7, "other files are left alone");
}

void Parts() {
  using namespace dw5::modes::parts;
  Check(HairModel(0, kNoHeadgear, 3) == 0 && HairModel(1, kNoHeadgear, 3) == 0, "hair: the first model without headgear");
  bool none = true, second = true;
  for (int h = 0; h < 10; ++h) none &= HairModel(0, 2, h) < 0 && HairModel(0, 3, h) < 0 && HairModel(0, 5, h) < 0;
  for (int h = 0; h < 9; ++h) second &= HairModel(0, 0, h) == (h == 6 || h == 7 ? 0 : 1) && HairModel(0, 4, h) == (h == 7 ? 0 : 1) && HairModel(0, 1, h) == 0;
  Check(none && second && HairModel(0, kNoHeadgear, 9) < 0, "hair: a man's headgear");
  Check(HairModel(1, 5, 2) == 1 && HairModel(1, 4, 9) == 0, "hair: a woman's headgear");
  const Look man = {0, 2, 3, 4, 0}, woman = {1, 9, 9, 9, 5}, bare = {0, 0, 0, 0, kNoHeadgear};
  Check(Row(man, kBody) == 0x16 && Row(man, kLegs) == 0x21 && Row(man, kHair) == 9 && Row(man, kHead) == 0x28, "rows of a man");
  Check(Row(woman, kBody) == 0x4B && Row(woman, kLegs) == 0x55 && Row(woman, kHair) == 0x41 && Row(woman, kHead) == 0x5B, "rows of a woman");
  Check(Row(bare, kHead) == -1 && Row(bare, kHair) == 0, "no headgear");
  // a joint at (10, 20, 30), turned by a quarter around z
  const float joint[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 10, 20, 30, 1};
  float out[16];
  Check(!Fit(bare, joint, out) && !Fit(man, joint, out), "most headgear fits as it is");
  // half as large, 15.98 against the disc's y (this one's -y), 1.62 along x
  const float half[16] = {0, .5f, 0, 0, -.5f, 0, 0, 0, 0, 0, .5f, 0, 10 + 15.98f, 20 + 1.62f, 30, 1};
  bool same = Fit({0, 0, 0, 6, 0}, joint, out);
  for (int i = 0; i < 16; ++i) same &= std::fabs(out[i] - half[i]) < 1e-4f;
  Check(same, "the crown on the hair");
}

// Each of Destiny's 15 battles must get five map files that hold something.
void Maps(const char* linkdata) {
  hooks::g_written.clear();
  modes::FixMaps();
  Check(hooks::g_written.size() == 75, "75 map files");
  FILE* f = fopen((std::string(linkdata) + "\\LINKDATA.IDX").c_str(), "rb");
  if (!f) return Check(false, "LINKDATA.IDX");
  uint32_t head[4];
  fread(head, 4, 4, f);
  std::vector<modes::Entry> index(head[1]);
  fread(index.data(), sizeof(index[0]), index.size(), f);
  fclose(f);
  bool ok = true;
  for (const auto& m : modes::kMaps)
    for (int battle = 0; battle < 73; ++battle) {
      const auto w = hooks::g_written.find(m.at + battle * (m.narrow ? 2 : 4));
      const int entry = w == hooks::g_written.end() ? m.first + 5 * battle : w->second;
      ok &= (w != hooks::g_written.end()) == (battle >= 56 && battle <= 70) && (entry - m.first) % 5 == 0 && index[entry].size > 0;
    }
  Check(ok, "every battle has a map");
}

// The names of every sentence: as many as the English text (of the file the game gets) has places for.
int Places(const char* s) {
  int n = 0;
  while ((s = strstr(s, "%s")) != nullptr) ++n, s += 2;
  return n;
}
void WordLists(const char* sentences, const char* endings) {
  using namespace dw5::modes::words;
  const std::string names[] = {"Lu Bu", "Diao Chan"};
  Check(Fill("%s met %s at 100%%.", names, 2) == "Lu Bu met Diao Chan at 100%." && Fill("%s, %s, %s", names, 2) == "Lu Bu, Diao Chan, ", "names in a sentence");
  Check(std::string(SentenceOrder(1)) == "N0N2R3F1" && !*SentenceOrder(-1) && !*SentenceOrder(24), "order of the names");
  using W = strings::Words;
  const struct { W list; int count; } lists[] = {{W::kObjective, 9}, {W::kSkill, 26}, {W::kRank, 4}, {W::kForce, 9}, {W::kArmor, 20}, {W::kArmorText, 20}, {W::kEnding, 55}};
  bool all = true;
  for (const auto& l : lists) {
    for (int i = 0; i < l.count; ++i) {
      const char* s = strings::Word(l.list, i);
      all &= s && (*s || l.list == W::kEnding);
    }
    all &= !strings::Word(l.list, l.count);
  }
  Check(all, "every list of words is there");
  auto file = [](const char* path) {
    std::vector<uint8_t> b;
    if (FILE* f = fopen(path, "rb")) {
      fseek(f, 0, SEEK_END), b.resize(ftell(f)), fseek(f, 0, SEEK_SET);
      fread(b.data(), 1, b.size(), f), fclose(f);
    }
    return b;
  };
  const auto a = file(sentences), b = file(endings);
  if (a.empty() || b.empty()) return Check(false, "texts of the sentences");
  bool same = true;
  size_t longest = 0;
  const char* line = reinterpret_cast<const char*>(a.data());
  for (int i = 0; i < 24; ++i, line += strlen(line) + 1) same &= Places(line) * 2 == static_cast<int>(strlen(SentenceOrder(i))), longest = std::max(longest, strlen(line));
  Check(same, "names of the 24 strategy sentences");
  line = reinterpret_cast<const char*>(b.data());
  for (int i = 0; i < 55 && all; ++i, line += strlen(line) + 1) {
    const int n = static_cast<int>(strlen(strings::Word(W::kEnding, i)));
    if (Places(line) != n) printf("     %d: %d places, %d names: %s\n", i, Places(line), n, line), same = false;
    longest = std::max(longest, strlen(line) + 18 * n);
  }
  Check(same, "names of the 55 texts of the ending");
  Check(longest < 304, "they fit");
}

// The record of a new officer as the game makes it (run in work/re/emu.py), and the same with another first weapon.
void Weapons() {
  std::vector<uint8_t> r(0x70);
  r[0x12] = 0, r[0x14] = 0xC8, r[0x16] = 1, r[0x24] = r[0x34] = r[0x44] = 0xE4, r[0x67] = 50;
  std::vector<uint8_t> was = r;
  bool all[50] = {};
  int lines = 0;
  for (int line = 1; modes::weapon::KindOf(line) >= 0; ++line, ++lines) all[modes::weapon::KindOf(line)] = true;
  Check(lines == 50 && std::all_of(all, all + 50, [](bool b) { return b; }), "every kind of weapon is in the list once");
  Check(modes::weapon::KindOf(0) == -1 && modes::weapon::KindOf(51) == -1, "the first line leaves the choice to the game");
  modes::weapon::Give(r.data(), 12);
  Check(r[0x14] == 48 && r[0x15] == 0 && r[0x67] == 12, "Lu Bu's halberd: weapon 48, kind 12");
  was[0x14] = 48, was[0x67] = 12;
  Check(r == was, "nothing else in the record changes");
  using modes::weapon::KindAtPromotion;
  Check(KindAtPromotion(11, 12, true) == 12 && KindAtPromotion(11, 0, true) == 0 && KindAtPromotion(11, 49, true) == 49, "promotion: the officer's own kind");
  Check(KindAtPromotion(11, 12, false) == 11 && KindAtPromotion(11, 50, true) == 11 && KindAtPromotion(11, 52, true) == 11, "promotion: the commander's, also with a plain weapon");
}

// The officer is there on every page, the close-up of the face too: there the game's number is 0.
int g_marks = 0;
void __cdecl CountMark() { ++g_marks; }
void TestFigure() {
  void* called = nullptr;
  modes::g_at_mark = &called;
  modes::g_mark = &CountMark;
  for (int alpha : {128, 64, 0}) {
    called = nullptr, g_marks = 0;
    modes::Figure(alpha);
    char what[64];
    std::snprintf(what, sizeof(what), "figure: drawn when the game's number is %d", alpha);
    Check(g_marks == 1 && called == reinterpret_cast<void*>(&modes::DrawFigure), what);
  }
}

int main(int argc, char** argv) {
  Weapons();
  Keyboard();
  Menu();
  Parts();
  TestFigure();
  Files(argc > 1 ? argv[1] : ".");
  Maps(argc > 1 ? argv[1] : ".");
  if (argc > 4) {
    if (FILE* f = fopen(argv[2], "rb")) {
      fseek(f, 0, SEEK_END), strings::g_dat.resize(ftell(f)), fseek(f, 0, SEEK_SET);
      fread(strings::g_dat.data(), 1, strings::g_dat.size(), f), fclose(f);
    }
    WordLists(argv[3], argv[4]);
  }
  printf("%d failed\n", g_bad);
  return g_bad != 0;
}
