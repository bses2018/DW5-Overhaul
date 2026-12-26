#include "core/audio.h"

#include <windows.h>
#include <mmreg.h>
#include <dsound.h>

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "core/hooks.h"
#include "core/log.h"

// The game itself only stops its music when its window loses the focus or the menu holds a battle, and starts it over
// afterwards (core/window.cpp takes that away). Voices come from two streams of
// their own and sounds from loose buffers, and all of them play on to their end while the picture
// stands still. All sound goes through DirectSound buffers, so they are stopped and started there;
// a stopped buffer keeps its position, and the game's sound threads see it as still playing.
namespace dw5::audio {
namespace {

struct Playing {
  DWORD priority, flags;
  bool held;
  DWORD at = 0;  // where it was held
};
std::recursive_mutex g_mutex;  // the sound threads of the game use the buffers too
std::map<IDirectSoundBuffer*, Playing> g_buffers;
bool g_hold = false;
int g_stopped = 0;  // by the game, while everything was held

HRESULT(WINAPI* g_play)(IDirectSoundBuffer*, DWORD, DWORD, DWORD) = nullptr;
HRESULT(WINAPI* g_stop)(IDirectSoundBuffer*) = nullptr;
HRESULT(WINAPI* g_status)(IDirectSoundBuffer*, DWORD*) = nullptr;
ULONG(WINAPI* g_release)(IDirectSoundBuffer*) = nullptr;

HRESULT WINAPI Hook_Play(IDirectSoundBuffer* b, DWORD reserved, DWORD priority, DWORD flags) {
  std::lock_guard lock(g_mutex);
  if (g_hold) {
    g_buffers[b] = {priority, flags, true};
    return DS_OK;
  }
  const HRESULT hr = g_play(b, reserved, priority, flags);
  if (SUCCEEDED(hr)) g_buffers[b] = {priority, flags, false};
  return hr;
}

HRESULT WINAPI Hook_Stop(IDirectSoundBuffer* b) {
  std::lock_guard lock(g_mutex);
  if (const auto it = g_buffers.find(b); it != g_buffers.end()) {
    g_stopped += it->second.held;
    g_buffers.erase(it);
  }
  return g_stop(b);
}

HRESULT WINAPI Hook_Status(IDirectSoundBuffer* b, DWORD* status) {
  std::lock_guard lock(g_mutex);
  const HRESULT hr = g_status(b, status);
  if (const auto it = g_buffers.find(b); SUCCEEDED(hr) && status && it != g_buffers.end() && it->second.held)
    *status |= DSBSTATUS_PLAYING | (it->second.flags & DSBPLAY_LOOPING ? DSBSTATUS_LOOPING : 0);
  return hr;
}

ULONG WINAPI Hook_Release(IDirectSoundBuffer* b) {
  std::lock_guard lock(g_mutex);
  const ULONG left = g_release(b);
  if (!left) g_buffers.erase(b);
  return left;
}

// The game opens Windows' own choice of output (61CF20) and does not check whether that worked: while another program
// has that output to itself (a film player, AUDCLNT_E_DEVICE_IN_USE) it went on with an empty object and crashed
// at the start. The other outputs are tried then.
GUID g_output{};  // zero: Windows' own choice
std::string g_name;
int(__fastcall* Open_o)(void*, void*, HWND, const GUID*, DWORD, DWORD, DWORD, DWORD) = nullptr;

struct Output {
  GUID id;
  std::wstring name;
};
BOOL CALLBACK Found(GUID* id, const wchar_t* name, const wchar_t*, void* list) {
  if (id) static_cast<std::vector<Output>*>(list)->push_back({*id, name ? name : L""});
  return TRUE;
}

int __fastcall Hook_Open(void* self, void* edx, HWND w, const GUID* id, DWORD level, DWORD rate, DWORD channels, DWORD bits) {
  const auto close = reinterpret_cast<void(__fastcall*)(void*)>(0x61D340);  // what the game itself does after a failure
  for (;;) {
    int hr = Open_o(self, edx, w, id, level, rate, channels, bits);
    if (SUCCEEDED(hr)) return hr;
    LOG("audio: Windows' sound output cannot be opened (%08X), trying the others", hr);
    std::vector<Output> outputs;
    if (const HMODULE dll = LoadLibraryExW(L"dsound.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
      using EnumFn = HRESULT(WINAPI*)(LPDSENUMCALLBACKW, void*);
      if (const auto all = reinterpret_cast<EnumFn>(GetProcAddress(dll, "DirectSoundEnumerateW"))) all(&Found, &outputs);
    }
    for (const Output& o : outputs) {
      close(self);
      hr = Open_o(self, edx, w, &o.id, level, rate, channels, bits);
      LOG("audio: \"%ls\" -> %08X", o.name.c_str(), hr);
      if (FAILED(hr)) continue;
      g_output = o.id;
      char name[200];
      if (WideCharToMultiByte(CP_UTF8, 0, o.name.c_str(), -1, name, sizeof(name), nullptr, nullptr) > 0) g_name = name;
      return hr;
    }
    close(self);
    if (MessageBoxW(w, L"No sound output could be opened. Another program may be using it, or none is connected.\n\n"
                       L"Close that program or connect an output, then choose Retry.",
                    L"Dynasty Warriors 5", MB_RETRYCANCEL | MB_ICONWARNING | MB_SETFOREGROUND) != IDRETRY)
      ExitProcess(0);
  }
}

}  // namespace

void WatchStart() {
  if (Open_o) return;
  const uint8_t open[] = {0x6A, 0xFF, 0x68, 0x06, 0x83, 0x64, 0x00}, shut[] = {0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x54, 0x57};
  if (!hooks::Matches(0x61CF20, open, sizeof(open)) || !hooks::Matches(0x61D340, shut, sizeof(shut))) return;
  hooks::Detour(reinterpret_cast<void*>(0x61CF20), reinterpret_cast<void*>(&Hook_Open), reinterpret_cast<void**>(&Open_o), "sound output");
}

void Install() {
  static bool done = false;
  if (done) return;
  done = true;
  // All buffers share one table of functions; a silent one of our own shows where they are.
  using CreateFn = HRESULT(WINAPI*)(const GUID*, IDirectSound8**, IUnknown*);
  const HMODULE dll = LoadLibraryExW(L"dsound.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  const auto create = dll ? reinterpret_cast<CreateFn>(GetProcAddress(dll, "DirectSoundCreate8")) : nullptr;
  IDirectSound8* sound = nullptr;
  if (!create || FAILED(create(g_output == GUID{} ? nullptr : &g_output, &sound, nullptr))) {
    LOG("audio: no DirectSound; sound is not paused with the game");
    return;
  }
  sound->SetCooperativeLevel(GetDesktopWindow(), DSSCL_NORMAL);
  WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0};
  DSBUFFERDESC desc{sizeof(desc), DSBCAPS_GLOBALFOCUS, 4410, 0, &format, {}};
  IDirectSoundBuffer* buffer = nullptr;
  if (SUCCEEDED(sound->CreateSoundBuffer(&desc, &buffer, nullptr))) {
    void** table = *reinterpret_cast<void***>(buffer);
    // Status and Release first: a buffer may only be held once the game can ask about it and drop it.
    hooks::Batch together;
    const bool ok = hooks::Detour(table[9], reinterpret_cast<void*>(&Hook_Status), reinterpret_cast<void**>(&g_status), "sound status") &&
                    hooks::Detour(table[2], reinterpret_cast<void*>(&Hook_Release), reinterpret_cast<void**>(&g_release), "sound release") &&
                    hooks::Detour(table[18], reinterpret_cast<void*>(&Hook_Stop), reinterpret_cast<void**>(&g_stop), "sound stop") &&
                    hooks::Detour(table[12], reinterpret_cast<void*>(&Hook_Play), reinterpret_cast<void**>(&g_play), "sound play");
    if (!ok) LOG("audio: sound is not paused with the game");
    buffer->Release();
  }
  sound->Release();
}

const std::string& OtherOutput() { return g_name; }

bool Ready() { return g_play != nullptr; }

void Hold(bool on) {
  std::lock_guard lock(g_mutex);
  if (on == g_hold || !g_play) return;
  g_hold = on;
  if (on) g_stopped = 0;
  int count = 0, moved = 0;
  for (auto it = g_buffers.begin(); it != g_buffers.end();) {
    auto& [b, p] = *it;
    if (on) {
      DWORD status = 0;
      if (FAILED(g_status(b, &status)) || !(status & DSBSTATUS_PLAYING)) {  // it had come to its end
        it = g_buffers.erase(it);
        continue;
      }
      g_stop(b);
      b->GetCurrentPosition(&p.at, nullptr);
      p.held = true;
      ++count;
    } else if (p.held) {
      p.held = false;
      DWORD now = p.at;
      b->GetCurrentPosition(&now, nullptr);
      moved += now != p.at;
      g_play(b, 0, p.priority, p.flags);
      ++count;
    }
    ++it;
  }
  if (on) LOG("audio: held %d buffers", count);
  else LOG("audio: resumed %d buffers; the game had stopped %d and moved %d of them meanwhile", count, g_stopped, moved);
}

}  // namespace dw5::audio
