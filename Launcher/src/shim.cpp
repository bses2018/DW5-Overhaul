// SafeDiscShim by RibShark (GPL 3.0 or later) comes along as its author gives it out: his installer, and its source beside it. It is only
// started, and only after the player has said yes; what it asks and does then is its own.
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>

#include "app.h"

namespace {
constexpr const char* kSetup = "safediscshim\\SafeDiscShim_Setup_0.9.0.exe";
constexpr const char* kSum = "b4c355ec63047a09c20c286c083fcad1031d47a2c17eac0de12b96d377ec369f";  // SHA-256, as on its page on GitHub

std::string Sum(HANDLE file) {
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart > 64 << 20) return "";
  std::vector<UCHAR> all(static_cast<size_t>(size.QuadPart));
  DWORD got = 0;
  if (!ReadFile(file, all.data(), static_cast<DWORD>(all.size()), &got, nullptr) || got != all.size()) return "";
  UCHAR sum[32];
  if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, all.data(), got, sum, sizeof(sum)) < 0) return "";
  std::string text;
  char two[3];
  for (UCHAR b : sum) sprintf_s(two, "%02x", b), text += two;
  return text;
}
}  // namespace

std::string App::ShimSetup() const { return Join(Utf8(root), kSetup); }

std::string App::ShimWrong() const {
  const HANDLE f = CreateFileW(Wide(ShimSetup()).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return "Its installer is missing in the folder of this launcher. An antivirus program may have taken it away. It is also at github.com/RibShark/SafeDiscShim.";
  const bool same = Sum(f) == kSum;
  CloseHandle(f);
  return same ? "" : "Its installer in the folder of this launcher is not the one its author gives out, so it is not started. Get it from github.com/RibShark/SafeDiscShim.";
}

void App::OfferShim() {
  if (shim_setup_) return;
  Question("Install SafeDiscShim?",
           "Windows 10 and 11 block the driver that the copy protection of this game asks for. SafeDiscShim, a free program by RibShark (GPL 3.0), answers in its place. "
           "It does not remove the protection: the game may still ask for its original disc.\n\n"
           "This changes Windows for all programs, not only for this game: a file \"drvmgt.dll\" in the Windows folder, an entry in the list of compatibility fixes, and an "
           "environment variable. Windows asks for administrator rights, then its own installer opens. Antivirus programs may warn about it.\n\n"
           "You can remove it again under \"Installed apps\" in Windows.",
           "I agree, install it", [this] { InstallShim(); });
}

void App::InstallShim() {
  if (shot || shim_setup_) return;
  // Held open until it has ended, so that nobody exchanges it between the check and the start.
  const std::string wrong = ShimWrong();
  if (!wrong.empty()) return Message("SafeDiscShim was not installed", wrong);
  const std::wstring exe = Wide(ShimSetup());
  shim_file_ = CreateFileW(exe.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (shim_file_ == INVALID_HANDLE_VALUE || Sum(shim_file_) != kSum) {
    if (shim_file_ != INVALID_HANDLE_VALUE) CloseHandle(shim_file_);
    shim_file_ = nullptr;
    return Message("SafeDiscShim was not installed", "Its installer could not be read.");
  }
  SHELLEXECUTEINFOW e{};
  e.cbSize = sizeof(e);
  e.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
  e.hwnd = hwnd;
  e.lpFile = exe.c_str();
  e.nShow = SW_SHOWNORMAL;
  if (ShellExecuteExW(&e) && e.hProcess) {
    shim_setup_ = e.hProcess;
    return;
  }
  const DWORD n = GetLastError();
  CloseHandle(shim_file_), shim_file_ = nullptr;
  if (n != ERROR_CANCELLED) Message("SafeDiscShim was not installed", "Windows reports error " + std::to_string(n) + ".");
}

bool App::ShimEnded() {
  if (!shim_setup_ || WaitForSingleObject(shim_setup_, 0) != WAIT_OBJECT_0) return false;
  CloseHandle(shim_setup_), CloseHandle(shim_file_);
  shim_setup_ = shim_file_ = nullptr;
  LookForShim();
  if (!Dialog()) {
    if (shim == Shim::kYes) Message("SafeDiscShim is installed", "The game can be started now.");
    else Message("SafeDiscShim is not installed", "Its installer ended without installing it.");
  }
  return true;
}

// Its installer sets an environment variable for programs started from then on. This launcher may have been running before that, and
// the game gets the launcher's.
void App::ShimForGame() const {
  if (shim != Shim::kYes || GetEnvironmentVariableW(L"__COMPAT_LAYER", nullptr, 0)) return;
  wchar_t text[256] = {};
  DWORD size = sizeof(text) - 2;
  if (!RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", L"__COMPAT_LAYER", RRF_RT_REG_SZ, nullptr, text, &size) &&
      wcsstr(text, L"RedirectDrvMgt"))
    SetEnvironmentVariableW(L"__COMPAT_LAYER", text);
}
