#pragma once
#include <d3d9.h>

// The game's device made as a Direct3D 9Ex one. Only that kind can share a picture with Direct3D 11 (hdr.cpp).
// It has no managed pool, which the game uses for all its textures: they become dynamic ones of the default pool.
namespace dw5::ex {

// Null: it cannot be made, the plain device is to be used. pp is filled in like CreateDevice does.
// large: the back buffer and the pictures of its size get 16-bit float channels.
IDirect3DDevice9* Create(UINT adapter, D3DDEVTYPE type, HWND window, DWORD behaviour, D3DPRESENT_PARAMETERS& pp, bool large);
// What Create does to the parameters, for a reset of that device.
void Adjust(D3DPRESENT_PARAMETERS& pp);
IDirect3DDevice9* Device();  // null: the game runs on a plain device
bool Adapter(LUID* id);      // the graphics card it is on

}  // namespace dw5::ex
