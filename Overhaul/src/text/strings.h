#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace dw5::strings {

// Points the program's own Chinese strings at the English in dw5english.dat (next to
// this DLL). Without that file nothing changes.
void Install();
bool Active();

// A formatted line that is too long for the game's buffer is kept here and the game gets a
// four-byte stand-in for it. Returns the text to show for a string from the game.
const char* Expand(const char* s);
std::string Keep(const std::string& s);  // the stand-in for a text

uint32_t Crc32(const void* data, size_t n);

// Lists of the disc's words for the lost modes, or null. Armor: ten for a man, ten for a woman. Ending: for every text
// at the end of Destiny Mode the kinds of the names in it, as digits.
enum class Words : unsigned { kObjective, kSkill, kRank, kForce, kArmor, kArmorText, kEnding, kQuestion };
const char* Word(Words list, int index);

}  // namespace dw5::strings
