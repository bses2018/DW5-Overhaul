#include "app.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <fstream>

using namespace theme;

bool Exists(const std::string& path) { return !path.empty() && GetFileAttributesW(Wide(path).c_str()) != INVALID_FILE_ATTRIBUTES; }
std::string Join(const std::string& folder, const std::string& name) {
  return folder.empty() ? "" : folder.back() == '\\' || folder.back() == '/' ? folder + name : folder + "\\" + name;
}

std::string ReadText(const std::string& path, size_t last) {
  // Opened so that the game can go on writing its log.
  const HANDLE h = CreateFileW(Wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return "";
  LARGE_INTEGER size{};
  GetFileSizeEx(h, &size);
  const long long limit = last ? static_cast<long long>(last) : 4 << 20;
  if (size.QuadPart > limit) SetFilePointerEx(h, LARGE_INTEGER{.QuadPart = size.QuadPart - limit}, nullptr, FILE_BEGIN);
  std::string s(static_cast<size_t>(std::min(size.QuadPart, limit)), 0);
  DWORD n = 0;
  ReadFile(h, s.data(), static_cast<DWORD>(s.size()), &n, nullptr);
  CloseHandle(h);
  s.resize(n);
  return s;
}

std::string Bytes(double n) {
  char t[32];
  std::snprintf(t, sizeof(t), n >= 1e12 ? "%.1f TB" : n >= 1e9 ? "%.1f GB" : n >= 1e6 ? "%.0f MB" : "%.0f KB", n >= 1e12 ? n / 1e12 : n >= 1e9 ? n / 1e9 : n >= 1e6 ? n / 1e6 : n / 1e3);
  return t;
}
std::string Many(long long n, const char* one, const char* more) { return std::to_string(n) + " " + (n == 1 ? one : more ? more : std::string(one) + "s"); }

// ---- what the launcher remembers -----------------------------------------------------------
namespace {
std::string Known(REFKNOWNFOLDERID id) {
  PWSTR p = nullptr;
  std::string s;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) s = Utf8(p);
  CoTaskMemFree(p);
  return s;
}
}  // namespace

void App::Load() {
  const std::wstring ini = data + L"\\launcher.ini";
  const auto get = [&](const wchar_t* key) {
    wchar_t buf[2048] = {};
    GetPrivateProfileStringW(L"launcher", key, L"", buf, 2048, ini.c_str());
    return Utf8(buf);
  };
  game = get(L"game"), us = get(L"us"), xl = get(L"xl"), save = get(L"save"), port = get(L"port");
  keep_build = get(L"keep_build") != "0";
  direct = get(L"direct") == "1";
  if (save.empty() && !shot) {
    const std::string docs = Known(FOLDERID_Documents);
    if (!docs.empty()) save = docs + "\\KOEI\\Shin Sangokumusou 4 Special\\Savedata\\save.dat";
  }
}

void App::Save() {
  if (shot) return;
  const std::wstring ini = data + L"\\launcher.ini";
  CreateDirectoryW(data.c_str(), nullptr);
  if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) {  // Unicode, for folders in any language
    std::ofstream f(ini, std::ios::binary);
    f.write("\xFF\xFE", 2);
  }
  const auto put = [&](const wchar_t* key, const std::string& v) { WritePrivateProfileStringW(L"launcher", key, Wide(v).c_str(), ini.c_str()); };
  put(L"game", game), put(L"us", us), put(L"xl", xl), put(L"port", port);
  put(L"keep_build", keep_build ? "1" : "0");
  put(L"direct", direct ? "1" : "0");
}

// ---- what is there ------------------------------------------------------------------------------
void App::LookForShim() {
  // SafeDiscShim's own two traces; this only looks, nothing is installed or changed.
  shim = Shim::kNo;
  if (shot) {
    shim = Exists(Utf8(data) + "\\no_shim") ? Shim::kNo : Shim::kYes;
    return;
  }
  wchar_t dir[MAX_PATH] = {};
  if (!GetSystemWow64DirectoryW(dir, MAX_PATH) || !Exists(Utf8(dir) + "\\drvmgt.dll")) return;
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\InstalledSDB", 0, KEY_READ | KEY_WOW64_64KEY, &key)) return;
  wchar_t name[256];
  for (DWORD i = 0, n = 256; RegEnumKeyExW(key, i, name, &n, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; ++i, n = 256) {
    wchar_t text[256] = {};
    DWORD size = sizeof(text) - 2;
    if (!RegGetValueW(key, name, L"DatabaseDescription", RRF_RT_REG_SZ, nullptr, text, &size) && wcsstr(text, L"SafeDiscShim")) shim = Shim::kYes;
  }
  RegCloseKey(key);
}

// Where what the DLL reads lies; it decides in the same way (DataDir in Overhaul\src\core\config.cpp, data in tools\dw5_common.py).
std::string App::Home() const {
  if (game.empty()) return "";
  const std::string own = Join(game, "dw5ude");
  return Exists(Join(game, "dw5english.dat")) && !Exists(Join(own, "dw5english.dat")) ? game : own;
}

void App::LookAround() {
  there = {};
  there.exe = Exists(Join(game, kExe));
  const std::string home = Home();
  there.dll = Exists(Join(game, "dinput8.dll"));
  there.text = Exists(Join(home, "dw5english.dat"));
  there.script = Exists(Join(home, "dw5script.dat"));
  there.log = Exists(Join(home, "dw5overhaul.log"));
  const std::string own = Join(game, "dw5ude\\install.json");
  if (Exists(own)) {
    there.ours = true;
    there.install = Json::Parse(ReadText(own));
    there.status = there.install["status"].Str();
    there.ready = there.status == "ready";
  }
  LookForShim();
  settings.Open(Wide(Join(home, "dw5overhaul.ini")));
  watched_ = 0;
  Watch();
  hd = make = mods = Json();
  hd_error.clear(), make_error.clear(), mods_error.clear();
  if (there.Installed()) {
    Ask("hd", L"dw5_hdpack.py", {"status", "--game", game}, [this](const Tool::State& s) { hd = s.result, hd_error = s.error; });
    AskMake();
    Ask("mods", L"dw5_mods.py", {"list", "--game", game}, [this](const Tool::State& s) { mods = s.result, mods_error = s.error; });
  }
  AskSteam();
  if (!save.empty() && !windowless) Ask("saves", L"dw5_saves.py", {"status", "--pc", save}, [this](const Tool::State& s) { saves = s.result, saves_error = s.error; });
}

void App::AskMake() {
  if (there.ready && !shot && !windowless) Ask("make", L"dw5_hdmake.py", {"status", "--game", game, "--port", port}, [this](const Tool::State& s) { make = s.result, make_error = s.error; });
}

bool App::TellMaker(const std::string& level, bool pause) {
  if (shot) return true;
  const std::wstring at = Wide(Join(game, "dw5ude\\hdmake")), to = at + L"\\control.json", fresh = to + L".new";
  CreateDirectoryW(at.c_str(), nullptr);
  {
    std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
    f << "{\"level\": " << "\"" + level + "\"" << ", \"pause\": " << (pause ? "true" : "false") << "}\n";
    if (!f.flush()) return false;
  }
  // The maker may be reading it just now.
  for (int i = 0; i < 20; ++i, Sleep(10))
    if (MoveFileExW(fresh.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
  return false;
}

void App::StartSteam(const std::string& program) {
  if (!shot && !windowless && Exists(program)) ShellExecuteW(hwnd, L"open", Wide(program).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void App::AskSteam() {
  if (!shot && !windowless) Ask("steam", L"dw5_steam.py", {"status", "--exe", Utf8(Me())}, [this](const Tool::State& s) { steam = s.result; });
}

void App::Watch() {
  const ULONGLONG now = GetTickCount64();
  if (watched_ && now - watched_ < 1000) return;
  watched_ = now;
  settings.Refresh();
  // Windows does not let the program file of a running game be opened for writing. Opening alone changes nothing.
  const HANDLE h = there.exe ? CreateFileW(Wide(Join(game, kExe)).c_str(), GENERIC_WRITE, 7, nullptr, OPEN_EXISTING, 0, nullptr) : INVALID_HANDLE_VALUE;
  there.running = h == INVALID_HANDLE_VALUE && there.exe && GetLastError() == ERROR_SHARING_VIOLATION;
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

// ---- tools ----------------------------------------------------------------------------------------
std::wstring App::Python() const {
  for (const wchar_t* p : {L"\\python\\python.exe", L"\\..\\EnglishPatch\\.venv\\Scripts\\python.exe"})
    if (GetFileAttributesW((root + p).c_str()) != INVALID_FILE_ATTRIBUTES) return root + p;
  return L"";
}
bool App::HasPython() const { return !Python().empty(); }

namespace {
bool StartTool(App& a, Job& job, const std::wstring& python, const std::wstring& script, const std::vector<std::string>& args) {
  // On the command line, not in the environment: the release's Python is sealed off and does not look there.
  std::vector<std::wstring> v{L"-X", L"utf8", L"-s", L"-B", a.root + L"\\tools\\" + script};
  for (const std::string& s : args) v.push_back(Wide(s));
  job.start = GetTickCount64();
  return job.tool.Start(python, v, a.root, true);
}
}  // namespace

bool App::Run(const std::string& name, const std::string& title, const std::wstring& script, std::vector<std::string> args,
              std::function<void(const Tool::State&)> done) {
  if (main_) return false;
  if (!HasPython()) return Message("Something is missing", "The folder \"python\" beside the launcher is missing. Unpack the release again."), false;
  main_ = std::make_unique<Job>();
  main_->name = name, main_->title = title, main_->done = std::move(done);
  StartTool(*this, *main_, Python(), script, args);
  return true;
}

bool App::RunProgram(const std::string& name, const std::string& title, const std::wstring& exe, const std::vector<std::wstring>& args,
                     const std::wstring& folder, std::function<void(const Tool::State&)> done) {
  if (main_) return false;
  main_ = std::make_unique<Job>();
  main_->name = name, main_->title = title, main_->done = std::move(done), main_->start = GetTickCount64();
  main_->tool.Start(exe, args, folder, false);
  return true;
}

void App::Ask(const std::string& name, const std::wstring& script, std::vector<std::string> args, std::function<void(const Tool::State&)> done) {
  if (!HasPython()) return;
  auto job = std::make_unique<Job>();
  job->name = name, job->done = std::move(done);
  StartTool(*this, *job, Python(), script, args);
  queries_[name] = std::move(job);  // an older question of that name is given up
}

void App::ShowJob(const std::string& name, const std::string& title, Tool::State state) {
  main_ = std::make_unique<Job>();
  main_->name = name, main_->title = title, main_->state = std::move(state), main_->still = true;
}

bool App::Pump() {
  bool news = ShimEnded();
  if (main_ && !main_->still) {
    main_->state = main_->tool.Look();
    if (!main_->state.running) {
      const std::unique_ptr<Job> job = std::move(main_);
      news = true;
      if (job->done) job->done(job->state);
    }
  }
  std::vector<std::unique_ptr<Job>> ended;
  for (auto it = queries_.begin(); it != queries_.end();) {
    it->second->state = it->second->tool.Look();
    if (it->second->state.running) ++it;
    else ended.push_back(std::move(it->second)), it = queries_.erase(it);
  }
  for (const auto& job : ended)
    if (job->done) job->done(job->state);
  Watch();
  if (!make["waiting"].On() || there.running) late_ = false;
  else if (!late_ && !main_ && !shot && !windowless) {  // made while the game ran, which is closed now
    late_ = true;
    Run("hd", "Putting the new pictures into the game", L"dw5_hdmake.py", {"show", "--game", game}, [this](const Tool::State&) { LookAround(); });
  }
  return news || !ended.empty();
}

// ---- Windows ---------------------------------------------------------------------------------------
namespace {
bool Pick(HWND owner, const char* title, bool folder, const char* kind, const wchar_t* pattern, std::string* path) {
  IFileOpenDialog* d = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&d)))) return false;
  FILEOPENDIALOGOPTIONS o = 0;
  d->GetOptions(&o);
  d->SetOptions(o | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
  d->SetTitle(Wide(title).c_str());
  const std::wstring k = kind ? Wide(kind) : L"";
  const COMDLG_FILTERSPEC types[] = {{k.c_str(), pattern}, {L"All files", L"*.*"}};
  if (kind) d->SetFileTypes(2, types);
  std::wstring at = Wide(*path);
  while (!at.empty() && !(GetFileAttributesW(at.c_str()) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(at.c_str()) & FILE_ATTRIBUTE_DIRECTORY)) {
    const size_t cut = at.find_last_of(L'\\');
    at = cut == std::wstring::npos ? L"" : at.substr(0, cut);
  }
  IShellItem* item = nullptr;
  if (!at.empty() && SUCCEEDED(SHCreateItemFromParsingName(at.c_str(), nullptr, IID_PPV_ARGS(&item)))) d->SetFolder(item), item->Release();
  bool ok = false;
  if (SUCCEEDED(d->Show(owner)) && SUCCEEDED(d->GetResult(&item))) {
    PWSTR p = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) *path = Utf8(p), ok = true;
    CoTaskMemFree(p);
    item->Release();
  }
  d->Release();
  return ok;
}
}  // namespace

bool App::PickFolder(const char* title, std::string* path) { return !shot && Pick(hwnd, title, true, nullptr, nullptr, path); }
bool App::PickFile(const char* title, const char* kind, const wchar_t* pattern, std::string* path) { return !shot && Pick(hwnd, title, false, kind, pattern, path); }

void App::OpenPath(const std::string& path) {
  if (shot) return;
  if (!Exists(path)) return Message("Not there", "\"" + path + "\" does not exist yet.");
  // Text files and folders only, in the program that Windows has for them.
  ShellExecuteW(hwnd, L"open", Wide(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void App::OpenPage(const char* address) {
  if (!shot) ShellExecuteW(hwnd, L"open", Wide(address).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---- questions ---------------------------------------------------------------------------------------
void App::Question(const std::string& title, const std::string& text, const std::string& yes, std::function<void()> then) {
  question_ = {true, true, false, title, text, yes, std::move(then)};
}

void App::DrawQuestion() {
  if (!question_.open) return;
  if (question_.fresh) ImGui::OpenPopup("##question"), question_.fresh = false;
  if (!OpenParchment("##question")) return;
  bool yes = false, no = question_.dropped || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
  SerifAt(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), question_.title.c_str(), kFont * 1.2f, Col(kSoftInk), Col(kParchmentHi, 120));
  ImGui::Dummy(SerifSize(question_.title.c_str(), kFont * 1.2f));
  ImGui::Dummy(ImVec2(0, S(2)));
  Text(question_.text, kInk);
  ImGui::Dummy(ImVec2(0, S(8)));
  const float w = S(150), room = ImGui::GetContentRegionAvail().x;
  if (question_.yes.empty()) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - w);
    no |= Button("OK", true, w);
  } else {
    const float yw = std::max(w, ImGui::CalcTextSize(question_.yes.c_str()).x + S(50));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - w - yw - S(8));
    yes = Button(question_.yes.c_str(), true, yw);
    ImGui::SameLine(0, S(8));
    no |= Button("Cancel", false, w);
  }
  if (yes || no) ImGui::CloseCurrentPopup(), question_.open = false;
  CloseParchment();
  if (yes) {
    const auto then = std::move(question_.then);
    if (then) then();
  }
}

// ---- the running job -----------------------------------------------------------------------------------
void App::DrawJob(const char* name) {
  Job* j = main_.get();
  if (!j || j->name != name) return;
  BeginCard("##job", j->title.c_str());
  const Tool::State& s = j->state;
  const ULONGLONG sec = j->still ? 74 : (GetTickCount64() - j->start) / 1000;
  char time[32];
  std::snprintf(time, sizeof(time), "%llu:%02llu", sec / 60, sec % 60);
  Gauge(s.part, s.text.empty() ? "Working ..." : s.text, ImGui::GetFrameHeight() * 1.15f);
  ImGui::PushFont(nullptr, kFont * 0.84f);
  const float line = ImGui::GetTextLineHeight(), room = ImGui::GetContentRegionAvail().x;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const int rows = 6;
  for (int i = 0; i < rows; ++i) {
    const size_t at = s.log.size() > static_cast<size_t>(rows) ? s.log.size() - rows + i : static_cast<size_t>(i);
    if (at >= s.log.size()) break;
    const std::string cut = Fit(s.log[at], room, false);
    ImGui::GetWindowDrawList()->AddText(ImVec2(p.x, p.y + i * line * 1.1f), Col(0xC9C1B2, i + 1 < rows && s.log.size() > 6 ? 190 : 255), cut.c_str());
  }
  ImGui::PopFont();
  ImGui::Dummy(ImVec2(room, rows * line * 1.1f + S(2)));
  const float y = ImGui::GetCursorPosY();
  ImGui::AlignTextToFramePadding();
  Small(std::string("Running for ") + time + ". It goes on while you use the other pages.");
  const float w = S(130);
  ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x + room - w, y));
  if (Button("Cancel", false, w)) j->tool.Cancel();
  EndCard();
}

// ---- the window ------------------------------------------------------------------------------------------
namespace {
const char* const kPages[] = {"Play", "Install", "Settings", "Mods", "Saves", "HD pack"};
const char* const kTitles[] = {"Play", "Install", "Settings", "Mods", "Saves", "HD pack"};
const char* const kBelow[] = {"Everything the game needs, and the way into it.",
                              "The English game is built on this PC from your own game and your own two discs. No file of the game is changed.",
                              "The same settings as in the menu of the game (F10, or both sticks clicked).",
                              "Changes to the game's data and pictures. A mod further down in the list wins over those above it.",
                              "Bring your progress from the PlayStation 2 to the PC. A backup is always made first.",
                              "Larger pictures in place of the game's own. Taking the pack away brings back what was there before."};
}  // namespace

void App::Frame() {
  const ImVec2 screen = ImGui::GetMainViewport()->Size;
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  const float sky = std::floor(S(74)), side = std::floor(S(212));
  DrawGround(dl, ImVec2(0, sky), screen);
  DrawSky(dl, ImVec2(0, 0), ImVec2(screen.x, sky));
  dl->AddRectFilled(ImVec2(0, sky - std::max(1.f, std::round(S(1.5f)))), ImVec2(screen.x, sky), Col(0xF4F1E8, 235));
  dl->AddRectFilledMultiColor(ImVec2(0, sky), ImVec2(screen.x, sky + S(50)), Col(kCloudHi, 80), Col(kCloudHi, 80), Col(kCloudHi, 0), Col(kCloudHi, 0));
  const char* name = "DYNASTY WARRIORS 5";
  const ImVec2 nsz = TitleSize(name, kFont * 2.3f);
  const ImVec2 at(S(26), std::floor((sky - nsz.y) * 0.5f));
  TitleAt(dl, at, name, kFont * 2.3f);
  const char* edition = "Ultimate Definitive Edition";
  const ImVec2 esz = SerifSize(edition, kFont * 1.15f);
  SerifAt(dl, ImVec2(at.x + nsz.x + S(20), std::floor(at.y + nsz.y * 0.79f - esz.y * 0.79f)), edition, kFont * 1.15f, Col(0x3B2C18), Col(0xEFEBDC, 90));
  dl->AddRectFilledMultiColor(ImVec2(side, sky), ImVec2(side + S(26), screen.y), Col(0, 95), Col(0, 0), Col(0, 0), Col(0, 95));
  dl->AddRectFilled(ImVec2(side - S(1), sky), ImVec2(side + S(1), screen.y), Col(kFrame));

  const ImGuiWindowFlags fixed = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
  // -- pages on the left
  ImGui::SetNextWindowPos(ImVec2(0, sky));
  ImGui::SetNextWindowSize(ImVec2(side, screen.y - sky));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(14), S(20)));
  ImGui::Begin("##side", nullptr, fixed);
  ImGui::PopStyleVar();
  for (int i = 0; i < static_cast<int>(Place::kCount); ++i) {
    Mark m = Mark::kNone;
    const Place p = static_cast<Place>(i);
    if (p == Place::kInstall) m = InstallBadge(*this);
    if (p == Place::kMods && mods["changed"].On()) m = Mark::kWarn;
    if (NavPlate(kPages[i], page == p, m, ImGui::GetContentRegionAvail().x)) page = p;
    ImGui::Dummy(ImVec2(0, S(1)));
  }
  const std::string state = Busy() ? main_->title : there.running ? "The game is running" : Playable() ? "Ready to play" : "Not ready yet";
  ImGui::PushFont(nullptr, kFont * 0.86f);
  const float h = ImGui::GetTextLineHeight();
  ImGui::SetCursorPosY(ImGui::GetWindowHeight() - h * 2 - S(26));
  const ImVec2 q = ImGui::GetCursorScreenPos();
  DrawMark(ImGui::GetWindowDrawList(), ImVec2(q.x + S(8), q.y + h * 0.54f), S(7), Busy() ? Mark::kNone : there.running || Playable() ? Mark::kGood : Mark::kWarn);
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(22));
  ImGui::TextUnformatted(Fit(state, ImGui::GetContentRegionAvail().x, false).c_str());
  ImGui::PushStyleColor(ImGuiCol_Text, V(kDim));
  ImGui::Text("Launcher %s", version.c_str());
  ImGui::PopStyleColor();
  ImGui::PopFont();
  ImGui::End();

  // -- the page
  ImGui::SetNextWindowPos(ImVec2(side, sky));
  ImGui::SetNextWindowSize(ImVec2(screen.x - side, screen.y - sky));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(30), S(18)));
  ImGui::Begin("##page", nullptr, fixed & ~ImGuiWindowFlags_NoScrollbar);
  ImGui::PopStyleVar();
  const int n = static_cast<int>(page);
  static int last = -1;
  if (last != n) ImGui::SetScrollY(0), last = n;
  const float width = std::min(ImGui::GetContentRegionAvail().x, S(1060));
  ImGui::BeginChild("##column", ImVec2(width, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PushID(n);
  SerifAt(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), kTitles[n], kFont * 1.55f, Col(kCream), Col(0x1D1813, 215));
  ImGui::Dummy(SerifSize(kTitles[n], kFont * 1.55f));
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(5));
  Dim(kBelow[n]);
  const ImVec2 l = ImGui::GetCursorScreenPos();
  Hairline(ImGui::GetWindowDrawList(), l.x, l.x + width, l.y, 150);
  ImGui::Dummy(ImVec2(0, S(4)));
  switch (page) {
    case Place::kPlay: PagePlay(*this); break;
    case Place::kInstall: PageInstall(*this); break;
    case Place::kSettings: PageSettings(*this); break;
    case Place::kMods: PageMods(*this); break;
    case Place::kSaves: PageSaves(*this); break;
    default: PageHd(*this); break;
  }
  ImGui::PopID();
  ImGui::Dummy(ImVec2(0, S(10)));
  ImGui::EndChild();
  DrawQuestion();
  ImGui::End();
}
