#pragma once
#include <cstdint>

// The memory side of the unlocked frame rate (frame_rate.cpp): what moves in a battle, as the last two steps left it,
// blended in place for one picture and put back afterwards. Nothing here draws.
namespace dw5::interp {

enum Level { kPacing = 0, kRedraw = 1, kCamera = 2, kUnits = 3, kAll = 4 };  // each includes the ones before

struct Counts {  // since the last Take
  uint32_t captures, units, cuts, jumps;
};

// After the logic of a step and before its picture: the state of the step before becomes the older end of the blend.
void Capture();
// The next Capture starts anew, nothing is blended until there are two.
void Forget();
// Puts the state between the last two steps into the game: 0 = the older, 1 = the newer one.
void Blend(float share, int level);
// Puts back exactly what Blend found, bones moved by the cloth simulation included.
void Restore();
// The game moves cloth while it draws, once in every picture, starting from the bones, and writes the result back into
// them. first: the picture of the step, moved on by the step's own bones. Otherwise the bones have it already.
void Cloth(void* cloth, float seconds, bool first, void (*run)(void* cloth, float seconds));
Counts Take();

// Exposed for the test.
void BlendMatrix(const float* a, const float* b, float t, float* out);

}  // namespace dw5::interp
