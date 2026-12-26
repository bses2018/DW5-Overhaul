// Bloom, and the glow around an officer whose Musou gauge is full.
//
// Bloom: the game runs the "HDRLighting" chain of the D3D SDK. Everything brighter than a threshold, measured against
// the average brightness of the picture, is blurred and added to the picture with a weight. 0x4E9AD0 hands the numbers
// to the chain at 0x4127C0 once per picture: middle grey and threshold come from the stage, the weight is always 0.5,
// the star flares (weight 1) and the night tint are switched off. We only change the numbers. The chain itself has to
// run in any case, it brings the picture to the back buffer.
// Musou glow: every unit has a word of wanted effects, collected anew in every step. 0x4A1810 starts what is new, the
// effects end themselves once their bit is gone. Bit 3 is set while the gauge is full (0x42BA8B), and for nothing else.
//
// Weapon trails: effects keep the number of their last way of blending at 0x75E880 and set nothing when it stays the
// same. In a picture the sprites come first, then the names and life bars over heads (a 2D list, which switches to plain
// blending through 0x417810 and does not tell), then the trails. When the last sprite was one that adds light, as hit
// sparks are, the trail took "adds light" for set and was laid over the picture as a flat grey shape. A fault of the game
// itself. The game's own cure elsewhere (0x4CB100: write 7, "unknown") is missing before the trails; we add it.
#include "game/effects.h"

#include <cstdint>

#include "core/log.h"
#include "core/settings.h"
#include "game/site.h"

namespace dw5::effects {
namespace {

using settings::Page;
using settings::Type;

settings::Setting g_bloom{Page::kImage, "Bloom", "enabled", "Bloom",
                          "The soft glow that bright areas such as the sky, fire and hit sparks spread over the picture around them. "
                          "Off gives a clearer picture with more contrast. Applies at once.",
                          Type::kToggle, 1, 0, 1, 1};
settings::Setting g_intensity{Page::kImage, "Bloom", "intensity", "Bloom intensity",
                              "Weight of the glow when it is added to the picture. 1.0 is the game's own value. Applies at once.",
                              Type::kFloat, 1, 0.1f, 2, 0.1f};
settings::Setting g_threshold{Page::kImage, "Bloom", "threshold", "Bloom threshold",
                              "How bright something has to be before it glows, as a multiple of the value of the stage. Higher keeps the "
                              "glow to fire, sparks and the sun and takes the haze off a pale sky. 1.0 is the game's own value. "
                              "Applies at once.",
                              Type::kFloat, 1, 0.5f, 4, 0.1f};
settings::Setting g_glow{Page::kImage, "Effects", "musou_glow", "Musou glow",
                         "The blue glow around an officer whose Musou gauge is full. Off removes only the glow: gauge, sound and Musou "
                         "attack stay as they are. Applies at once.",
                         Type::kToggle, 1, 0, 1, 1};

const engine::Site kChain{0x4127C0, "83 EC 18 56 8B F1 8A 4E 08 B0 01 84 C8 74 56 8B 44 24 24", "effects: bloom"};
const engine::Site kNumbers{0x4E9B13, "6A 00 6A 00 6A 00 68 00 00 00 3F 68 00 00 80 3F 05 28 19 00 00 68 00 00 80 40", "effects: numbers of the bloom"};
const engine::Site kWanted{0x4A1810, "53 55 56 57 33 ED 33 FF EB 06 8D 9B 00 00 00 00 66 39 2C BD E0 E3 75 00 0F 84", "effects: wanted effects"};
const engine::Site kFull{0x42BA8B, "66 8B 97 78 02 00 00 66 C1 FA 04 66 3B 97 76 02 00 00 75 12 0F B6 87 0E 02 00 00 6A 08", "effects: full Musou gauge"};

using Chain = void(__fastcall*)(void*, void*, void* device, float grey, float threshold, float adaption, float star, float bloom, int, int, int);
Chain Chain_o;
void __fastcall Hook_Chain(void* self, void* edx, void* device, float grey, float threshold, float adaption, float star, float bloom, int stars, int tint, int curve) {
  Chain_o(self, edx, device, grey, threshold * g_threshold.Float(), adaption, star, g_bloom.On() ? bloom * g_intensity.Float() : 0.0f, stars, tint, curve);
}

constexpr uint16_t kMusouFull = 8;
constexpr int kUnits = 0x80;
uint16_t* g_wanted = reinterpret_cast<uint16_t*>(0x75E3E0);  // two words per unit: wanted now, wanted in the step before

void(__cdecl* Wanted_o)();
void __cdecl Hook_Wanted() {
  if (!g_glow.On())
    for (int i = 0; i < kUnits; ++i) g_wanted[i * 2] &= ~kMusouFull;
  Wanted_o();
}

const engine::Site kTrails{0x4D1E60, "83 EC 18 A1 F4 22 77 00 8B 08 56 57 51 8B 0D F0 22 77 00 E8 78 93 F3 FF", "effects: weapon trails"};
const engine::Site kForget{0x4CB100, "C6 05 80 E8 75 00 07 C3", "effects: blending unknown"};
const engine::Site kBlend{0x4CBDA0, "8A 44 24 04 3A 05 80 E8 75 00 0F 84 2F 01 00 00", "effects: blending"};

void(__cdecl* Trails_o)();
void __cdecl Hook_Trails() {
  auto& known = *reinterpret_cast<uint8_t*>(0x75E880);
  static bool told = false;
  if (!told && known == 1) {
    const int device = *reinterpret_cast<int*>(0x7722F0);
    const int real = device ? *reinterpret_cast<int*>(device + 0x174) : 1;
    if (real != 1) told = true, LOG("effects: weapon trails would have been drawn with blending %d instead of 1; mended", real);
  }
  known = 7;
  Trails_o();
}

}  // namespace

void Install() {
  for (settings::Setting* s : {&g_bloom, &g_intensity, &g_threshold, &g_glow}) settings::Register(*s);
  if (engine::Check({&kChain, &kNumbers})) engine::Hook(kChain, reinterpret_cast<void*>(&Hook_Chain), reinterpret_cast<void**>(&Chain_o));
  if (engine::Check({&kWanted, &kFull})) engine::Hook(kWanted, reinterpret_cast<void*>(&Hook_Wanted), reinterpret_cast<void**>(&Wanted_o));
  if (engine::Check({&kTrails, &kForget, &kBlend})) engine::Hook(kTrails, reinterpret_cast<void*>(&Hook_Trails), reinterpret_cast<void**>(&Trails_o));
}

}  // namespace dw5::effects
