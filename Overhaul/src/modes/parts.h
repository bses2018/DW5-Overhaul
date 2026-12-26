#pragma once

#include <cstdint>

// The models of an officer the player has made. The release draws only the head: the step of Xtreme Legends that puts
// hair, headgear, clothes and legs on it (disc program 0x181730 and 0x1815E0) is gone, though the game still loads them.
namespace dw5::modes::parts {

constexpr int kBody = 0, kLegs = 1, kHair = 2, kHead = 3, kKinds = 4;  // the game's numbers
constexpr int kNoHeadgear = 6, kJoints = 99, kHeadJoint = 21;

struct Look {
  int sex, body, legs, hair, headgear;  // sex 0 man, 1 woman
};

// Which of a hair's two models goes with a headgear: 0, 1, or -1 when the headgear leaves no hair to see.
int HairModel(int sex, int headgear, int hair);
// Row of a part in the table of the editor and the Destiny camp, or -1 for none.
int Row(const Look& look, int kind);
// The head's matrix with the headgear's own size and place for that hair in front of it. False: it fits as it is.
bool Fit(const Look& look, const float head[16], float out[16]);

// Room for the table; call where the game made it, then again where it let go of it.
void MakeTable();
void FreeTable();

// Puts the drawing back. False when the code is not the known one.
bool Install();

}  // namespace dw5::modes::parts
