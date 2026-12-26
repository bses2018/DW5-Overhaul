#pragma once

// Edge smoothing (FXAA, SMAA) over the finished 3D picture, before the HUD.
struct IDirect3DDevice9;
namespace dw5::post_aa {
void Install();
// Smooths the back buffer, if that is the current target. The hook's work, for tests\aa_test.cpp.
void Apply(IDirect3DDevice9* dev);
}  // namespace dw5::post_aa
