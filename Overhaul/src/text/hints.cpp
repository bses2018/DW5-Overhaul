// The key-hint bar. Its lines are in the exe (table 0x694E68, 74 entries) and its code
// (0x4EA850) knows only Chinese characters and icons, so the whole line is built here.
#include "text/hints.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "core/hooks.h"
#include "core/log.h"
#include "gfx/prompts.h"
#include "text/english.h"

namespace dw5::hints {
namespace {

// '<' and a letter: that icon (gfx/prompts.h). Same order as the game's table; Move View lists its four buttons L1 R1 L2 R2.
const char* const kHints[] = {
    "<BBack",
    "<ANext",
    "<GSelect <AConfirm",
    "<GSelect <AConfirm <BBack",
    "<GSelect <BBack",
    "<GSelect <FChange <BBack",
    "<FSelect <AConfirm <BBack",
    "<FSelect <BBack",
    "<ESelect <BBack",
    "<ESelect <AConfirm <BBack",
    "<ESelect <AConfirm <BExit",  // 10
    "<ANext <BBack",
    "<ANext <BExit",
    "<AConfirm <BBack",
    "<FSwitch Screen <BBack",
    "<FSwitch Force <GSelect <AConfirm <BBack",
    "<GSwitch Force <FSelect <CChange Outfit <AConfirm <BBack",
    "<GSwitch Force <FSelect <CChange Outfit <AConfirm",
    "<H<JRotate <GSelect <AConfirm <BBack",
    "<H<J<K<IMove View <GSelect <AConfirm",
    "<H<J<K<IMove View <GSelect <AConfirm <BExit",  // 20
    "<GSelect <CChange Outfit <AConfirm <BBack",
    "<GSelect <CRemove <AConfirm <BBack",
    "<GSelect <ASet Target <BBack",
    "<ESelect <AEquip <BBack",
    "<ESelect <AOfficer Location <BBack",
    "<CStart Over <A<BBack",
    "<ANext <BSkip",
    "<FSelect <ADiscard Weapon",
    "<GSelect <ADismiss Bodyguard",
    "<CTry Again <AExit",  // 30
    "<CStart Over <A<BExit",
    "<FSwitch Stage <AExit",
    "<GSelect <CShow Rankings <AConfirm <BBack",
    "<FSwitch Route <BBack",
    "<LBack",
    "<GSelect <FChange <CStop <APlay <BBack",
    "<GSelect <CStop <AConfirm <BBack",
    "<GSelect <FChange <CStop <BBack",
    "<LRestore Defaults <EAdjust <BBack",
    "<LPlay <ESelect <CReset <AConfirm <BBack",  // 40
    "<BStop",
    "<HPrevious Page <J<ANext Page <BBack",
    "<J<ANext Page <BBack",
    "<HPrevious Page <BBack",
    "<FSwitch Group <GSelect <CSearch by Sound <BBack",
    "<FSwitch Group <GSelect <CSearch by Force <BBack",
    "<H<JRotate <K<IOutfit <GForce <FSelect <AWeapon Info <BBack",  // camp only; the game does not mention the first two
    "<H<JSwitch Type <ESelect <BBack",
    "<FMove Cursor <GChange Letter <AConfirm <BBack",
    "<GSwitch Force <FSelect <CReset Abilities <AConfirm <BBack",  // 50
    "<ESelect <AChoose Upgrade <BBack",
    "<FUpgrade <AConfirm <BCancel",
    "<ESelect <ALearn Skill <BBack",
    "<H<JRotate <GSelect <AConfirm <BCancel",
    "<H<JRotate <GSelect <CDelete <AConfirm <BBack",
    "<H<JRotate <ESelect <BDelete Letter <AConfirm",
    "<H<JRotate <ESelect <AConfirm <BBack",
    "<H<JRotate <FChange <AConfirm",
    "<H<JRotate <GSwitch Part <FChange <AConfirm",
    "<H<JRotate <EChange <AConfirm",  // 60
    "<H<JRotate <GSwitch Part <FChange <CChange Color <AConfirm",
    "<H<JRotate <FSwitch Force <GChange <AConfirm",
    "<H<JRotate <FChange <CPlay Voice <AConfirm",
    "<ESelect <BDelete Letter <AConfirm",
    "<H<JRotate <FChange <AConfirm <BBack",
    "<H<JRotate <GSwitch Part <FChange <AConfirm <BBack",
    "<H<JRotate <EChange <AConfirm <BBack",
    "<H<JRotate <FChange <CPlay Voice <AConfirm <BBack",
    "<H<JRotate <FChange <AConfirm <BBack",
    "<H<JRotate <GSwitch Force <FChange <AConfirm <BBack",  // 70
    "<H<JRotate",
    "<H<JRotate <GSwitch Part <FChange <CChange Color <BBack",
    "<CRemove <BBack",
};
constexpr int kCount = static_cast<int>(std::size(kHints));
constexpr uintptr_t kTable = 0x694E68;

// The game's own line: 16x20 characters on row 410, ending at 492 of 512.
constexpr int kCharW = 16, kCharH = 20, kTop = 410, kRight = 492;
constexpr float kWordGap = 10, kIconGap = 2;

struct Piece {
  int icon = -1;
  std::string text;
  float x = 0, w = 0;
};

using HintFn = int(__cdecl*)(int id, int z, int moving);
HintFn g_hint = nullptr;
template <class T>
T& At(uintptr_t a) { return *reinterpret_cast<T*>(a); }

int __cdecl Hook_Hint(int id, int z, int moving) {
  atlas::Ref icons;
  if (id < 0 || id >= kCount || !prompts::Sheet(&icons)) return g_hint(id, z, moving);
  std::vector<Piece> line;
  float x = 0;
  for (const char* p = kHints[id]; *p;) {
    Piece one;
    if (*p == '<') {
      one.icon = p[1] - 'A';
      one.w = kCharW * prompts::Rect(one.icon).w / 32.f;
      p += 2;
    } else {
      const char* end = p;
      while (*end && *end != '<') ++end;
      one.text.assign(p, end);
      while (one.text.back() == ' ') one.text.pop_back();
      one.w = text::LabelWidth(one.text, kCharW);
      x += kIconGap;
      p = end;
    }
    one.x = x;
    x += one.w + (one.icon < 0 && *p ? kWordGap : 0);
    line.push_back(one);
  }
  const float fit = std::min(1.f, (kRight - 12) / x);
  const float left = kRight - x * fit;
  auto* quad = reinterpret_cast<uint8_t*>(0x7B61B8);
  int n = 0;
  for (const Piece& p : line) {
    const int px = static_cast<int>(std::lround(left + p.x * fit));
    const int pw = std::max(1, static_cast<int>(std::lround(p.w * fit)));
    if (p.icon >= 0)
      text::DrawIcon(quad, icons, prompts::Rect(p.icon), px, kTop, z, pw, kCharH);
    else if (!text::DrawLabel(quad, p.text, 0, px, kTop, z, kCharW * fit, kCharH))
      continue;
    quad += 0x40;
    ++n;
  }
  At<int>(0x7B69BC) = n;
  At<int>(0x7B69C0) = 0;
  At<int>(0x7B69C4) = static_cast<int>(std::ceil(x * fit)) + 0x28;
  At<int>(0x7B69C8) = z;
  return At<int>(0x7B69B8) = moving ? 2 : 1;
}

}  // namespace

void Install() {
  const uint8_t code[] = {0x8b, 0x4c, 0x24, 0x04, 0x8b, 0x0c, 0x8d, 0x68, 0x4e, 0x69, 0x00, 0x56};
  const uint32_t first[] = {0x65DB40, 0x65DB34, 0x65DB20};
  if (!hooks::Matches(0x4EA850, code, sizeof(code)) || !hooks::Matches(kTable, reinterpret_cast<const uint8_t*>(first), sizeof(first))) {
    LOG("hints: not the known hint code, left in Chinese");
    return;
  }
  hooks::Detour(reinterpret_cast<void*>(0x4EA850), reinterpret_cast<void*>(&Hook_Hint), reinterpret_cast<void**>(&g_hint), "key hints");
}

}  // namespace dw5::hints
