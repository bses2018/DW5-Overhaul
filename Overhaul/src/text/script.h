#pragma once
#include <cstdint>

// The second script: what the Japanese voices say, line by line, from dw5script.dat next to this
// DLL. The English voices keep the script of the US release.
namespace dw5::script {

void Install();
// The game plays the Japanese voices, and the player wants their own script with them.
bool Active();
// The text for a line that is Chinese in memory (crc of its bytes without the voice number), or null.
const char* Phrase(uint32_t crc);
bool Ours(const char* s);  // points into the script

}  // namespace dw5::script
