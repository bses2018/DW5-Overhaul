#pragma once
#include <windows.h>

struct IDirect3DDevice9;

// Anti-aliasing (MSAA) in a window, and the game's own anisotropic filter.
namespace dw5::antialias {
void Install();
// The picture on this stage has smaller levels of ours (gfx/hd_textures): use them, or go back to what the game set.
// world: a surface of the 3D picture, with all levels.
void Levels(IDirect3DDevice9* dev, DWORD sampler, bool on, bool world = false);
}  // namespace dw5::antialias
