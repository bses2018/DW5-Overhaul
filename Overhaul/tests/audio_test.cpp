// Holding the sound while the game is paused, on silent buffers of the real DirectSound. Without a
// sound card there is nothing to test, and it says so.
#include <windows.h>

#include <cstdio>

#include "core/audio.cpp"

int main() {
  using namespace dw5::audio;
  int failed = 0;
  auto check = [&](bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failed += !ok;
  };
  Install();
  if (!g_play) return std::printf("no sound card: nothing tested\n"), 0;
  IDirectSound8* sound = nullptr;
  auto create = reinterpret_cast<HRESULT(WINAPI*)(const GUID*, IDirectSound8**, IUnknown*)>(GetProcAddress(GetModuleHandleW(L"dsound.dll"), "DirectSoundCreate8"));
  check(SUCCEEDED(create(nullptr, &sound, nullptr)) && SUCCEEDED(sound->SetCooperativeLevel(GetDesktopWindow(), DSSCL_NORMAL)), "sound device");
  WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0};
  auto make = [&](DWORD bytes) {
    DSBUFFERDESC d{sizeof(d), DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2, bytes, 0, &f, {}};
    IDirectSoundBuffer* b = nullptr;
    sound->CreateSoundBuffer(&d, &b, nullptr);
    void* p = nullptr;
    DWORD n = 0;
    if (b && SUCCEEDED(b->Lock(0, bytes, &p, &n, nullptr, nullptr, 0))) memset(p, 0, n), b->Unlock(p, n, nullptr, 0);
    return b;
  };
  auto at = [](IDirectSoundBuffer* b) { DWORD p = 0; b->GetCurrentPosition(&p, nullptr); return p; };
  auto status = [](IDirectSoundBuffer* b) { DWORD s = 0; b->GetStatus(&s); return s; };
  auto really = [](IDirectSoundBuffer* b) { DWORD s = 0; g_status(b, &s); return s; };
  IDirectSoundBuffer *voice = make(44100 * 4), *loop = make(44100), *ended = make(4410), *late = make(44100 * 2), *dropped = make(44100 * 2);
  voice->Play(0, 0, 0), loop->Play(0, 0, DSBPLAY_LOOPING), ended->Play(0, 0, 0), dropped->Play(0, 0, 0);
  Sleep(500);
  Hold(true);
  const DWORD held = at(voice);
  check(held > 4410, "the voice had been playing");
  late->Play(0, 0, 0);
  Sleep(400);
  check(at(voice) == held && !(really(voice) & DSBSTATUS_PLAYING), "held: the voice stands still");
  check(status(voice) & DSBSTATUS_PLAYING, "held: the game sees it as playing");
  check(status(loop) & DSBSTATUS_LOOPING, "held: and a loop as a loop");
  check(!(status(ended) & DSBSTATUS_PLAYING), "a sound that was over stays over");
  check(at(late) == 0 && status(late) & DSBSTATUS_PLAYING, "a sound started meanwhile waits");
  dropped->Stop();
  check(!(status(dropped) & DSBSTATUS_PLAYING), "a sound stopped meanwhile is stopped");
  Hold(false);
  Sleep(300);
  check(at(voice) > held && at(voice) < held + 44100, "resumed: the voice goes on from there");
  check(really(loop) & DSBSTATUS_LOOPING, "resumed: the loop too");
  check(at(late) > 0, "resumed: the waiting sound plays");
  check(!(really(dropped) & DSBSTATUS_PLAYING), "resumed: the stopped one does not");
  Hold(true);
  voice->Release();
  Hold(false);
  check(!g_buffers.count(voice), "a dropped buffer is forgotten");
  loop->Release(), ended->Release(), late->Release(), dropped->Release();
  check(g_buffers.empty(), "nothing left over");
  sound->Release();
  std::printf("%d failed\n", failed);
  return failed;
}
