#pragma once
#include <d3d9.h>

// The game's Direct3D 9 device, shared by every module that draws or changes rendering.
// The game makes a throw-away device to look at the graphics card before this DLL hooks
// anything; the device seen here is the real one.
namespace dw5::device {

// Every function is optional and runs on the game's thread, lowest order first.
struct Client {
  const char* name;
  int order;  // 0-49 engine changes, 50-89 whole-picture passes (AA), 100 the menu (drawn last)
  void (*before_create)(IDirect3D9*, D3DPRESENT_PARAMETERS&, DWORD& behaviour) = nullptr;  // may change them
  void (*created)(IDirect3DDevice9*, const D3DPRESENT_PARAMETERS&) = nullptr;
  void (*before_reset)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS&) = nullptr;  // release default-pool resources
  void (*after_reset)(IDirect3DDevice9*, HRESULT) = nullptr;                  // recreate them if it succeeded
  void (*end_scene)(IDirect3DDevice9*) = nullptr;  // before the game's EndScene (may be several a frame)
  void (*present)(IDirect3DDevice9*) = nullptr;    // finished picture in the back buffer, outside BeginScene/EndScene
};

// Another way to make the device and to show its pictures (hdr.cpp). At most one.
struct Output {
  // Null: not possible, make it the usual way. Fills in the parameters.
  IDirect3DDevice9* (*create)(UINT adapter, D3DDEVTYPE, HWND, DWORD behaviour, D3DPRESENT_PARAMETERS&);
  void (*before_reset)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS&);  // after the clients' own
  bool (*present)(IDirect3DDevice9*, HRESULT*);                      // false: Direct3D 9 is to show it
};
void Use(const Output& output);

// c must live as long as the DLL. Call before the device exists (from the module's Install).
void Add(const Client& c);
// Hooks device creation. Called last in Proxy_DirectInput8Create, after every Add.
void Install();
IDirect3DDevice9* Get();  // null before creation
bool Drawing();           // a client is running: what the device is told now does not come from the game

}  // namespace dw5::device
