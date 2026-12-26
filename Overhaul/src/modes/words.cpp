#include "modes/words.h"

#include <cstdint>
#include <cstring>

#include "core/hooks.h"
#include "core/log.h"
#include "modes/call.h"
#include "text/strings.h"

namespace dw5::modes::words {
namespace {

using strings::Words;

template <typename F>
F At(uintptr_t va) {
  return reinterpret_cast<F>(va);
}
const auto g_officer = At<const char*(__cdecl*)(int)>(0x5B3DE0);
const auto g_battle = At<const char*(__cdecl*)(int)>(0x5B3E40);
const auto g_weapon = At<const char*(__cdecl*)(int, int)>(0x5B3E80);
const auto g_who = At<int(__cdecl*)(int)>(0x4E6610);         // officer of the mode -> officer of the game
const auto g_whose = At<int(__cdecl*)(int)>(0x54B1F0);       // force of the mode -> list of forces
const auto g_state = At<int(__cdecl*)(int)>(0x4E59C0);       // 10: man or woman
const auto g_texts = At<uint8_t*(__cdecl*)()>(0x54ADF0);     // the mode's file of texts
const auto g_line = At<const char*(__cdecl*)(void*, int)>(0x5C6720);
const auto g_editor = At<uint8_t*(__cdecl*)()>(0x489220);    // 0x1BF51: man or woman

const char* Pick(Words list, int index) {
  const char* s = strings::Word(list, index);
  return s ? s : "";
}
const char* __cdecl Objective(int i) { return Pick(Words::kObjective, i); }
const char* __cdecl Rank(int i) { return Pick(Words::kRank, i); }
const char* Armor(Words list, int sex, int i) { return i < 0 || i > 9 || sex < 0 || sex > 1 ? "" : Pick(list, sex * 10 + i); }
const char* __cdecl ArmorName(int sex, int i) { return Armor(Words::kArmor, sex, i); }
const char* __cdecl ArmorText(int sex, int i) { return Armor(Words::kArmorText, sex, i); }
const char* __cdecl EditorName(int i) { return ArmorName(g_editor()[0x1BF51], i); }
const char* __cdecl EditorText(int i) { return ArmorText(g_editor()[0x1BF51], i); }

std::string Text(char kind, int value) {
  const char* s = "";
  switch (kind) {
    case 'N': s = g_officer(g_who(value)); break;
    case 'F': s = Pick(Words::kForce, g_whose(value)); break;
    case 'R': s = Rank(value); break;
    case 'S': s = Pick(Words::kSkill, value); break;
    case 'A': s = ArmorName(g_state(10), value); break;
    case 'W': s = g_weapon(value / 4, value % 4); break;
  }
  s = strings::Expand(s);
  return s ? s : "";
}

void Put(char* out, size_t room, const std::string& s) {
  const size_t n = s.size() < room ? s.size() : room - 1;
  std::memcpy(out, s.data(), n);
  out[n] = 0;
}

// The sentences of Destiny Mode's strategy screens; every caller has 256 bytes.
void* g_sentence = nullptr;
void __cdecl Sentence(char* out, int number, const int* values) {
  std::string texts[4];
  int n = 0;
  for (const char* p = SentenceOrder(number); *p && n < 4; p += 2) texts[n++] = Text(p[0], values[p[1] - '0']);
  const uint8_t* file = g_texts();
  const uint8_t* table = file + *reinterpret_cast<const int*>(file + 4);
  Put(out, 256, Fill(reinterpret_cast<const char*>(table + *reinterpret_cast<const int*>(table + 4 * number + 4)), texts, n));
}

// The texts at the end of Destiny Mode, into 304 bytes. The release takes up to five names in the order of the Chinese
// text; the English one has up to seven.
void __cdecl Ending(char* out, uint8_t* screen, int row) {
  std::string texts[7];
  int n = 0;
  for (const char* p = Pick(Words::kEnding, row); *p && n < 7; ++p) {
    const int kind = *p - '0', value = *reinterpret_cast<const int*>(screen + 0x91474 + 4 * kind);
    const char* s = kind == 3 ? g_battle(value) : kind == 5 ? Pick(Words::kForce, value) : kind == 6 ? "" : g_officer(value);
    s = strings::Expand(s);
    texts[n++] = kind == 6 ? std::to_string(value) : s ? s : "";
  }
  Put(out, 304, Fill(g_line(*reinterpret_cast<void**>(screen + 0x90940), row), texts, n));
}

const uintptr_t g_ending_done = 0x55C9B5;
__declspec(naked) void EndingStub() {
  __asm {
    mov eax, [esp + 0x10]  // where the text goes
    mov ecx, [esp + 0x34]  // which text
    push ecx
    push ebp
    push eax
    call Ending
    add esp, 12
    jmp dword ptr [g_ending_done]
  }
}

// Departing without a chosen objective: the release shows its question box with an empty text.
void NoObjective() {
  static const std::string kText = strings::Word(Words::kQuestion, 0) ? strings::Word(Words::kQuestion, 0) : "No objective has been chosen.\nStart without one?";
  constexpr uintptr_t kPush = 0x45D012;
  const uint8_t code[] = {0x56, 0x68, 0xD6, 0x6D, 0x65, 0x00, 0xE8, 0x33, 0x5F, 0x08, 0x00};
  if (!hooks::Matches(kPush, code, sizeof(code))) {
    LOG("modes: the question about objectives stays empty, other code");
    return;
  }
  const char* text = kText.c_str();
  hooks::Write(kPush + 2, &text, sizeof(text));
}

}  // namespace

const char* SentenceOrder(int sentence) {
  static const char* const kOrder[] = {"",     "N0N2R3F1", "",     "N0N1", "N0R1",   "N0R1",     "N0R1", "W0", "S0",   "A0A1", "A0",    "N0",
                                       "N0",   "N0N1",     "N1F0", "N1F0F2", "",     "",         "N1F0F2N3", "N0F1", "", "N0N1", "N1F0", "N0F1F2"};
  return sentence >= 0 && sentence < static_cast<int>(sizeof(kOrder) / sizeof(kOrder[0])) ? kOrder[sentence] : "";
}

std::string Fill(const char* format, const std::string* texts, int count) {
  std::string out;
  int n = 0;
  for (const char* p = format ? format : ""; *p; ++p) {
    if (p[0] == '%' && p[1] == 's') {
      if (n < count) out += texts[n];
      ++n, ++p;
    } else {
      out += *p;
      if (p[0] == '%' && p[1] == '%') ++p;
    }
  }
  return out;
}

void Install() {
  NoObjective();
  if (!strings::Word(Words::kObjective, 0) || !strings::Word(Words::kEnding, 0)) {
    LOG("modes: no lists of words in dw5english.dat, some names stay empty");
    return;
  }
  constexpr uintptr_t kEmpty = 0x5B3F70, kEditor = 0x4850B0;
  const Call calls[] = {{0x44E711, kEmpty, reinterpret_cast<void*>(&Objective)},  // Destiny's list of objectives
                        {0x56922B, kEmpty, reinterpret_cast<void*>(&Objective)},  // and after the battle
                        {0x562181, kEmpty, reinterpret_cast<void*>(&Rank)},       // skills
                        {0x55DE98, kEmpty, reinterpret_cast<void*>(&Rank)},       // the officer
                        {0x5A4D58, kEmpty, reinterpret_cast<void*>(&Rank)},       // the camp
                        {0x562BA8, kEmpty, reinterpret_cast<void*>(&ArmorName)},
                        {0x562BF2, kEmpty, reinterpret_cast<void*>(&ArmorText)},
                        {0x487A1F, kEditor, reinterpret_cast<void*>(&EditorName)},
                        {0x487A5C, kEditor, reinterpret_cast<void*>(&EditorText)}};
  const uint8_t empty[] = {0xB8, 0xD6, 0x6D, 0x65, 0x00, 0xC3};
  const uint8_t sentence[] = {0x83, 0xEC, 0x10, 0x8B, 0x44, 0x24, 0x18, 0x53, 0x55, 0x56, 0xBD, 0xD6, 0x6D, 0x65, 0x00};
  const uint8_t ending[] = {0x33, 0xFF, 0x8D, 0xB5, 0x98, 0x14, 0x09, 0x00}, after[] = {0x8B, 0x74, 0x24, 0x14, 0x8B, 0x4C, 0x24, 0x10};
  bool known = hooks::Matches(kEmpty, empty, sizeof(empty)) && hooks::Matches(0x564740, sentence, sizeof(sentence)) &&
               hooks::Matches(0x55C817, ending, sizeof(ending)) && hooks::Matches(g_ending_done, after, sizeof(after));
  for (const Call& c : calls) known &= IsCall(c);
  if (!known) {
    LOG("modes: some names stay empty, other code");
    return;
  }
  for (const Call& c : calls) Redirect(c);
  hooks::Detour(reinterpret_cast<void*>(0x564740), reinterpret_cast<void*>(&Sentence), &g_sentence, "strategy sentences");
  uint8_t jump[8] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
  const auto to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&EndingStub) - (0x55C817 + 5));
  std::memcpy(jump + 1, &to, 4);
  hooks::Write(0x55C817, jump, sizeof(jump));
  LOG("modes: words of the disc in place");
}

}  // namespace dw5::modes::words
