#pragma once

// A precise 60 pictures a second.
namespace dw5::timing {
void Install();
bool Ready();  // the limiter is in place, frame_rate.cpp may ask it for more
bool On();     // the user has switched it on
}  // namespace dw5::timing
