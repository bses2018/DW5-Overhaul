#include "modes/weapon.h"

#include <cstring>
#include <string>

#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "modes/call.h"

// A new officer of Destiny Mode picks one of three plain weapons: kinds 50 to 52, one grade each. The game itself knows
// all kinds: whoever finds another weapon in battle and takes it up has its number and its kind in the same record.
namespace dw5::modes::weapon {
namespace {

struct Kind {
  const char* who;
  int number;
};
constexpr Kind kKinds[] = {
    {"Cao Cao", 11},   {"Cao Pi", 42},       {"Cao Ren", 39},   {"Da Qiao", 37},    {"Dian Wei", 4},   {"Diao Chan", 9},   {"Dong Zhuo", 17},
    {"Gan Ning", 25},  {"Guan Ping", 45},    {"Guan Yu", 1},    {"Huang Gai", 31},  {"Huang Zhong", 20}, {"Jiang Wei", 26}, {"Ling Tong", 44},
    {"Liu Bei", 14},   {"Lu Bu", 12},        {"Lu Meng", 24},   {"Lu Xun", 7},      {"Ma Chao", 19},   {"Meng Huo", 35},   {"Pang De", 43},
    {"Pang Tong", 34}, {"Sima Yi", 23},      {"Sun Ce", 32},    {"Sun Jian", 15},   {"Sun Quan", 16},  {"Sun Shang Xiang", 13}, {"Taishi Ci", 8},
    {"Wei Yan", 33},   {"Xiahou Dun", 3},    {"Xiahou Yuan", 21}, {"Xiao Qiao", 38}, {"Xing Cai", 46},  {"Xu Huang", 28},   {"Xu Zhu", 5},
    {"Yuan Shao", 18}, {"Yue Ying", 41},     {"Zhang Fei", 2},  {"Zhang He", 29},   {"Zhang Jiao", 27}, {"Zhang Liao", 22}, {"Zhao Yun", 0},
    {"Zhen Ji", 30},   {"Zhou Tai", 40},     {"Zhou Yu", 6},    {"Zhu Rong", 36},   {"Zhuge Liang", 10}, {"Zuo Ci", 47},
    {"Broadsword", 48}, {"Rapier", 49}};
constexpr int kCount = static_cast<int>(sizeof(kKinds) / sizeof(kKinds[0]));

std::string g_words = std::string("game") + '\0', g_choices = std::string("Picked in the game") + '\0';

settings::Setting g_first{settings::Page::kGameplay, "Destiny", "starting_weapon", "Destiny Mode: starting weapon",
                          "The weapon a new officer sets out with, first grade, with the moves that belong to it. It takes the place of the one you pick "
                          "when you create the officer; the figure there still holds the picked one. Officers already under way keep "
                          "what they have. Weapons found later are of any kind.",
                          settings::Type::kChoice, 0, 0, kCount, 1};

settings::Setting g_promotion{settings::Page::kGameplay, "Destiny", "promotion_own_weapon", "Destiny Mode: own weapon at promotions",
                              "A promotion brings a better weapon of the type your officer has equipped. Off: of your commander's type, as "
                              "the game has it. With one of the three plain weapons equipped it is always your commander's, since those have "
                              "no better grades.",
                              settings::Type::kToggle, 0, 0, 1, 1};

// The game's table of weapon names; with the English text its first column is what the disc calls them.
const char* NameOf(int kind) {
  const char* s = reinterpret_cast<const char* const*>(0x663A30)[kind * 4];
  if (!s || !*s) return nullptr;
  for (const char* p = s; *p; ++p)
    if (static_cast<unsigned char>(*p) >= 0x80 || p - s > 30) return nullptr;
  return s;
}

using MakeFn = void(__cdecl*)(uint8_t* record);
const auto Make = reinterpret_cast<MakeFn>(0x565C90);
constexpr Call kMake = {0x55BF5D, 0x565C90, nullptr};
void __cdecl Hook_Make(uint8_t* record) {
  Make(record);
  const int kind = KindOf(g_first.Int());
  if (kind < 0) return;
  Give(record, kind);
  LOG("modes: the new officer starts with a weapon of kind %d", kind);
}

// The weapon at a rise in rank and in the last chapter: 0x4E69C0 gives the kind that belongs to an officer.
constexpr Call kPromotion = {0x55268D, 0x4E69C0, nullptr};
int __cdecl Hook_Promotion(int commander) {
  const int theirs = reinterpret_cast<int(__cdecl*)(int)>(0x4E69C0)(commander);
  const int own = reinterpret_cast<int(__cdecl*)(int)>(0x4E5B70)(10);  // record 10 is the officer of Destiny Mode
  const int kind = KindAtPromotion(theirs, own, g_promotion.On());
  LOG("modes: promotion, weapon of kind %d (commander's %d, own %d)", kind, theirs, own);
  return kind;
}

}  // namespace

int KindOf(int line) { return line >= 1 && line <= kCount ? kKinds[line - 1].number : -1; }

int KindAtPromotion(int commanders, int own, bool wanted) { return wanted && own >= 0 && own < 50 ? own : commanders; }

void Give(uint8_t* record, int kind) {
  const auto number = static_cast<uint16_t>(kind * 4);  // four grades to a kind
  std::memcpy(record + 0x14, &number, 2);
  record[0x67] = static_cast<uint8_t>(kind);
}

void Install() {
  if (!IsCall(kMake)) {
    LOG("modes: first weapon left alone, other code");
    return;
  }
  Redirect({kMake.at, kMake.target, reinterpret_cast<void*>(&Hook_Make)});
  for (const Kind& k : kKinds) {
    const char* name = k.number < 48 ? NameOf(k.number) : nullptr;
    (g_words += k.who) += '\0';
    (g_choices += name ? std::string(k.who) + ": " + name : std::string(k.who)) += '\0';
  }
  LOG("modes: starting weapons, for example '%s'", settings::Nth(g_choices.c_str(), 16));
  g_first.choices = g_choices.c_str();  // both end in two zeros
  g_first.words = g_words.c_str();
  settings::Register(g_first);
  if (!IsCall(kPromotion)) {
    LOG("modes: weapons at promotions left alone, other code");
    return;
  }
  Redirect({kPromotion.at, kPromotion.target, reinterpret_cast<void*>(&Hook_Promotion)});
  settings::Register(g_promotion);
}

}  // namespace dw5::modes::weapon
