#include "modes/keyboard.h"

#include <cstring>

namespace dw5::keyboard {
namespace {
const char* const kLetters[kRows] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"};

unsigned Big5(char c) {
  if (c >= 'A' && c <= 'Z') return 0xA2CF + (c - 'A');
  if (c >= 'a' && c <= 'v') return 0xA2E9 + (c - 'a');
  if (c >= 'w' && c <= 'z') return 0xA340 + (c - 'w');
  if (c >= '0' && c <= '9') return 0xA2AF + (c - '0');
  if (c == '.') return 0xA144;
  if (c == '-') return 0xA1D0;
  if (c == '\'') return 0xA1AB;
  return 0xA140;
}

void EndOfList(State* s) {
  s->letters = false;
  s->tab = kTabs - 1;
}
}  // namespace

char LetterAt(int column, int row) { return kLetters[row][column]; }

const char* Sheet() {
  static const std::string sheet = [] {
    std::string out;
    for (int row = 0; row < 6; ++row)
      for (int column = 0; column < 15; ++column) {
        const unsigned c = Big5(row < kRows && column < kColumns ? kLetters[row][column] : ' ');
        out.push_back(static_cast<char>(c >> 8));
        out.push_back(static_cast<char>(c));
      }
    return out;
  }();
  return sheet.c_str();
}

Result Update(State* s, unsigned pressed, unsigned repeat, Sound* sound) {
  *sound = kSilent;
  if (pressed & kStart) {
    EndOfList(s);
    *sound = kAccept;
    return kInTabs;
  }
  if (pressed & kCancel) {
    if (!s->name.empty()) {
      s->name.pop_back();
      *sound = kBack;
    }
    return s->letters ? kInLetters : kInTabs;
  }
  const bool room = s->name.size() < kMaxName;
  if (pressed & kConfirm) {
    *sound = kAccept;
    if (s->letters) {
      if (room) s->name.push_back(LetterAt(s->column, s->row));
      if (s->name.size() >= kMaxName) EndOfList(s);
      return s->letters ? kInLetters : kInTabs;
    }
    switch (s->tab) {
      case 0:
        s->letters = true;
        s->column = s->row = 0;
        return kInLetters;
      case 1:
        if (s->name.empty() || !room) *sound = kRefused;
        else s->name.push_back(' ');
        break;
      case 2:
        if (s->name.empty()) *sound = kRefused;
        else s->name.pop_back();
        break;
      case 3:
        s->name.clear();
        break;
      default:
        while (!s->name.empty() && s->name.back() == ' ') s->name.pop_back();
        if (s->name.empty()) {
          *sound = kRefused;
          return kNoName;
        }
        return kFinished;
    }
    return kInTabs;
  }
  if (!(repeat & (kUp | kDown | kLeft | kRight))) return s->letters ? kInLetters : kInTabs;
  *sound = kMove;
  if (!s->letters) {
    if (repeat & kUp) s->tab = (s->tab + kTabs - 1) % kTabs;
    else if (repeat & kDown) s->tab = (s->tab + 1) % kTabs;
    else {
      s->letters = true;
      s->row = s->tab;
      s->column = repeat & kRight ? 0 : kColumns - 1;
      return kInLetters;
    }
    return kInTabs;
  }
  if (repeat & kUp) s->row = (s->row + kRows - 1) % kRows;
  else if (repeat & kDown) s->row = (s->row + 1) % kRows;
  else {
    s->column += repeat & kRight ? 1 : -1;
    if (s->column < 0 || s->column >= kColumns) {  // over the edge: back to the tabs beside this row
      s->column = 0;
      s->letters = false;
      s->tab = s->row;
      return kInTabs;
    }
  }
  return kInLetters;
}

}  // namespace dw5::keyboard
