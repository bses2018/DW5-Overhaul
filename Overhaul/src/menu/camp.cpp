#include "menu/camp.h"

#include <cstdint>

#include "core/hooks.h"
#include "core/log.h"

// L2/R2 change the outfit of the figure only: the game keeps that number to itself and the row
// beside the figure goes on showing the outfit saved for battle. Here the row shows the figure's.
// Nothing is saved; the outfit for a battle is still chosen when an officer is selected for it.
namespace dw5::camp {
namespace {

const auto SavedOutfit = reinterpret_cast<int(__cdecl*)(int officer)>(0x4E6710);

int g_officer = -1;  // whose figure is on screen, -1 = none
int g_outfit = 0;

using LoadFn = void(__cdecl*)(int is_officer, int id);
LoadFn g_load = nullptr;
void __cdecl Hook_Load(int is_officer, int id) {
  g_officer = is_officer ? id : -1;
  if (is_officer) g_outfit = SavedOutfit(id);
  g_load(is_officer, id);
}

using WearFn = void(__cdecl*)(int outfit);
WearFn g_wear = nullptr;
void __cdecl Hook_Wear(int outfit) {
  g_outfit = outfit;
  g_wear(outfit);
}

int __cdecl ShownOutfit(int officer) { return officer == g_officer ? g_outfit : SavedOutfit(officer); }

}  // namespace

void Install() {
  static bool done = false;
  if (done) return;
  done = true;
  const uint8_t load[] = {0xA1, 0xA4, 0xBC, 0x75, 0x00, 0x56, 0x8D, 0xB0, 0xF4, 0xD0, 0x05, 0x00};
  const uint8_t wear[] = {0xA1, 0xA4, 0xBC, 0x75, 0x00, 0x8B, 0x88, 0xF0, 0xD0, 0x05, 0x00, 0x85};
  const uint8_t row[] = {0xE8, 0xA2, 0x24, 0x08, 0x00};
  if (!hooks::Matches(0x45F860, load, sizeof(load)) || !hooks::Matches(0x45F950, wear, sizeof(wear)) ||
      !hooks::Matches(0x464269, row, sizeof(row))) {
    LOG("camp: not the known code, left alone");
    return;
  }
  if (!hooks::Detour(reinterpret_cast<void*>(0x45F860), reinterpret_cast<void*>(&Hook_Load), reinterpret_cast<void**>(&g_load), "camp figure") ||
      !hooks::Detour(reinterpret_cast<void*>(0x45F950), reinterpret_cast<void*>(&Hook_Wear), reinterpret_cast<void**>(&g_wear), "camp outfit"))
    return;
  const int32_t to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&ShownOutfit) - (0x464269 + 5));
  hooks::Write(0x46426A, &to, sizeof(to));
}

}  // namespace dw5::camp
