#pragma once

#include <string>

// Words of both modes that the release lost. Xtreme Legends has a function for each list of words (objectives, skills,
// ranks, forces, armor); here all of them became one that returns an empty string. The lists come from the player's disc
// (dw5english.dat).
namespace dw5::modes::words {

// The names in a strategy sentence stand in the order of the Chinese one. This gives them in the order of the English:
// a letter for the kind (N officer, F force, R rank, S skill, A armor, W weapon) and the number of the value.
const char* SentenceOrder(int sentence);
// Puts the texts in place of each %s; what is missing stays empty.
std::string Fill(const char* format, const std::string* texts, int count);

void Install();

}  // namespace dw5::modes::words
