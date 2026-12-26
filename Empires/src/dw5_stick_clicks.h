// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#pragma once
#include <cstdint>

namespace dw5menu {

// Clicking both sticks opens the menu, but the two never go down in the same moment, and the
// game takes a click of the right stick alone for Musou Rage. A click is therefore held back for a
// moment: with the other stick joining in, the game sees neither. A single click arrives as soon as
// the stick is let go, or once it has been down for kWaitMs.
class StickClicks {
 public:
  static constexpr uint32_t kWaitMs = 110, kPulseMs = 60;

  // held: bit 0 the left stick, bit 1 the right one. Returns what the game is to see.
  uint32_t See(uint32_t held, uint32_t now) {
    uint32_t out = 0;
    if (held == 3) both_ = true;
    for (int i = 0; i < 2; ++i) {
      const uint32_t bit = 1u << i;
      Stick& s = sticks_[i];
      if (both_) {
        s = {};
        s.passed = true;  // whatever is still down belongs to the pair
      } else if (held & bit) {
        if (!(before_ & bit)) s = {now};
        s.passed |= now - s.down >= kWaitMs;
        if (s.passed) out |= bit;
      } else {
        if ((before_ & bit) && !s.passed) s.pulse = true, s.down = now, s.seen = false;
        if (s.pulse && s.seen && now - s.down >= kPulseMs) s.pulse = false;
        if (s.pulse) out |= bit, s.seen = true;  // at least once, however long the frame took
      }
    }
    if (!held) both_ = false;
    before_ = held;
    return out;
  }

 private:
  struct Stick {
    uint32_t down = 0;  // when it went down; for a pulse, when that began
    bool pulse = false, passed = false, seen = false;
  };
  Stick sticks_[2];
  uint32_t before_ = 0;
  bool both_ = false;
};

}  // namespace dw5menu
