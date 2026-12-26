// Starting the game: from the page Play, and from a shortcut without the launcher's window. And the shortcuts themselves.
#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include "app.h"

namespace {
const wchar_t kLink[] = L"\\Dynasty Warriors 5 Ultimate Definitive Edition.lnk";

std::wstring LinkPath(const App& a, App::Link where) {
  if (!a.link_folder.empty()) return a.link_folder + (where == App::Link::kDesktop ? L"\\desktop" : L"\\menu") + kLink;  // tests
  PWSTR p = nullptr;
  std::wstring s;
  if (SUCCEEDED(SHGetKnownFolderPath(where == App::Link::kDesktop ? FOLDERID_Desktop : FOLDERID_Programs, 0, nullptr, &p))) s = p + std::wstring(kLink);
  CoTaskMemFree(p);
  return s;
}

std::wstring Target(const std::wstring& link) {
  IShellLinkW* l = nullptr;
  IPersistFile* f = nullptr;
  wchar_t path[4096] = {};
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l))) && SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&f))) &&
      SUCCEEDED(f->Load(link.c_str(), STGM_READ)))
    l->GetPath(path, 4096, nullptr, SLGP_RAWPATH);
  if (f) f->Release();
  if (l) l->Release();
  return path;
}

bool SamePath(const std::wstring& a, const std::wstring& b) { return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL; }
}  // namespace

std::wstring App::Me() const {
  wchar_t p[4096] = {};
  GetModuleFileNameW(nullptr, p, 4096);
  return p;
}

// 0: none, 1: ours, 2: one of the same name that leads elsewhere, for example to a launcher that was moved
int App::LinkState(Link where) const {
  if (shot && link_folder.empty()) return 0;
  const std::wstring at = LinkPath(*this, where);
  if (at.empty() || GetFileAttributesW(at.c_str()) == INVALID_FILE_ATTRIBUTES) return 0;
  return SamePath(Target(at), Me()) ? 1 : 2;
}

bool App::SetLink(Link where, bool on) {
  if (shot && link_folder.empty()) return false;
  const std::wstring at = LinkPath(*this, where), me = Me();
  if (at.empty()) return false;
  if (!on) return DeleteFileW(at.c_str()) != 0;
  IShellLinkW* l = nullptr;
  IPersistFile* f = nullptr;
  const bool ok = SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l))) && SUCCEEDED(l->SetPath(me.c_str())) &&
                  SUCCEEDED(l->SetArguments(L"--play")) && SUCCEEDED(l->SetWorkingDirectory(me.substr(0, me.find_last_of(L'\\')).c_str())) &&
                  SUCCEEDED(l->SetIconLocation(me.c_str(), 0)) && SUCCEEDED(l->SetDescription(L"Dynasty Warriors 5 Ultimate Definitive Edition")) &&
                  SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&f))) && SUCCEEDED(f->Save(at.c_str(), TRUE));
  if (f) f->Release();
  if (l) l->Release();
  return ok;
}

bool App::Launch(HANDLE* process, std::string* why) {
  const std::wstring exe = Wide(Join(game, kExe)), dir = Wide(game);
  SHELLEXECUTEINFOW e{};
  e.cbSize = sizeof(e);
  e.fMask = SEE_MASK_FLAG_NO_UI | (process ? SEE_MASK_NOCLOSEPROCESS : 0);
  e.hwnd = hwnd;
  e.lpFile = exe.c_str();
  e.lpDirectory = dir.c_str();
  e.nShow = SW_SHOWNORMAL;
  // SafeDiscShim writes a line to a file next to the game for everything it sees, some 5000 at every start. Only for this start, and
  // not if the player has set it ("off": the "none" of its README is a word its log does not know); nothing is changed in Windows or in the shim.
  if (!GetEnvironmentVariableW(L"SAFEDISCSHIM_LOGLEVEL", nullptr, 0)) SetEnvironmentVariableW(L"SAFEDISCSHIM_LOGLEVEL", L"off");
  ShimForGame();
  watched_ = 0;
  if (!ShellExecuteExW(&e)) {
    const DWORD n = GetLastError();
    *why = n == ERROR_CANCELLED ? "" : "Windows reports error " + std::to_string(n) + ".";
    return false;
  }
  if (process) *process = e.hProcess;
  if (process && *process) AllowSetForegroundWindow(GetProcessId(*process));
  return true;
}

void App::StartGame() {
  if (shot || there.running) return;
  if (shim == Shim::kNo && !offered_ && !Shimming()) {  // once: whoever says no can still press PLAY
    offered_ = true;
    return OfferShim();
  }
  const auto go = [this] {
    std::string why;
    if (!Launch(nullptr, &why) && !why.empty()) Message("The game did not start", why);
  };
  if (mods["changed"].On())
    Run("mods", "Putting the mods into the game", L"dw5_mods.py", {"apply", "--game", game}, [this, go](const Tool::State& s) {
      LookAround();
      if (s.error.empty()) go();
      else if (!s.cancelled) Message("The mods could not be put into the game", s.error);
    });
  else go();
}

// From a shortcut, without a window: the same as PLAY. Comes back when the game has ended, so that Steam counts the time and
// shows the right state. Not empty: it could not be started, and why.
std::string App::PlayNow() {
  windowless = true;
  LookAround();
  windowless = false;
  if (!there.exe || (!there.text && !there.ours)) return "The English version is not installed yet. Do it on the Install page.";
  if (!Playable()) return there.ours && !there.ready ? "The installation is not finished. Start it again on the Install page; it goes on where it stopped." : "dinput8.dll is missing in " + game + ". Antivirus software may have removed it.";
  if (there.running) return "It is running already.";
  const auto wait = [this](const std::function<bool()>& busy, ULONGLONG ms) {
    for (const ULONGLONG t = GetTickCount64(); busy() && GetTickCount64() - t < ms; Sleep(10)) Pump();
    return !busy();
  };
  wait([this] { return Asking("mods"); }, 20000);
  std::string why;
  if (mods["changed"].On()) {
    const bool began = Run("mods", "Putting the mods into the game", L"dw5_mods.py", {"apply", "--game", game}, [&why](const Tool::State& s) { why = s.error; });
    if (!began || !wait([this] { return Busy(); }, 600000)) why = "This takes too long.";
    if (!why.empty()) return "The mods could not be put into the game: " + why;
  }
  HANDLE process = nullptr;
  if (!Launch(&process, &why)) return why.empty() ? "The start was cancelled." : why;
  if (!process) return "";
  const ULONGLONG began = GetTickCount64();
  WaitForSingleObject(process, INFINITE);
  CloseHandle(process);
  if (GetTickCount64() - began < 10000 && shim == Shim::kNo)
    return "It ended again at once. SafeDiscShim was not found: Windows 10 and 11 need it for the game's copy protection.";
  return "";
}
