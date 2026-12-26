#pragma once
#include <string>

// The letters of the name screen and what the pad does to them; no game code, so it can be tested.
namespace dw5::keyboard {

constexpr int kColumns = 13, kRows = 5, kMaxName = 8;
constexpr int kTabs = 5;  // letters, space, delete, clear, done
enum Button { kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kStart = 0x10, kCancel = 0x40, kConfirm = 0x80 };
enum Result { kInTabs = 0, kInLetters = 1, kFinished = 3, kNoName = 4 };
enum Sound { kSilent = -1, kMove = 1, kAccept = 3, kBack = 4, kRefused = 6 };

struct State {
  bool letters = false;  // in the letters, else in the column of tabs
  int tab = 0, column = 0, row = 0;
  std::string name;
};
char LetterAt(int column, int row);
// The picture of the letters: full-width characters in Big5, 15 to a line, as the game's text code wants them.
const char* Sheet();
// One frame: `pressed` = buttons that went down, `repeat` = the same with held directions repeating.
Result Update(State* s, unsigned pressed, unsigned repeat, Sound* sound);

}  // namespace dw5::keyboard
