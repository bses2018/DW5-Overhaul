#pragma once
#include <cstdint>

// More pictures than steps: the battle's logic stays at 60 steps a second, the pictures in between show the state
// between the last two steps (frame_interp.cpp). Everything outside a battle stays at 60 pictures.
namespace dw5::frame_rate {

void Install();
// Pictures a second the limiter (timing.cpp) is to keep now; 0: the setting is off.
double Limit();
// The limiter is setting the pace: from now on the battle's steps are counted here, not by the game (see frame_rate.cpp).
void CountSteps();

// The share of a step that has gone by, kept from the times at which pictures were shown. Times are in steps.
class Clock {
 public:
  void Start() { *this = {}; }
  // elapsed: since the picture before. Returns the steps that are due; 0 = another picture first.
  int Tick(double elapsed);
  // Makes one step now, due or not (or as many as are due). What it is early is waited for later.
  int Force(double elapsed);
  double Share() const { return shown_; }  // of the step after the last one made, 0 to 1

 private:
  double real_ = 0;   // time not yet covered by steps
  double shown_ = 0;  // the same without the jitter of the measurement
  double pace_ = 0;   // steps for each picture, averaged
};

}  // namespace dw5::frame_rate
