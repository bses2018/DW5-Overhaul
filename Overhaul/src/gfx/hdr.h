#pragma once
#include <d3d9.h>

// HDR output: the game draws into pictures with 16-bit float channels, and Direct3D 11 shows them on the
// game's window. See docs/engine_survey.md.
namespace dw5::hdr {

void Install();            // before device::Install
D3DFORMAT TargetFormat();  // of the game's whole pictures: A16B16G16R16F while this is in use
void Rest();  // gives back the graphics memory of the output, which turns black; the next picture takes it again

}  // namespace dw5::hdr
