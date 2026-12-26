// Checks of the parts of the launcher that are no pictures: launcher_test.exe <empty folder>, or --empires <port> <game folder>. No window, no game.
#include <windows.h>

#include <shlobj.h>

#include <filesystem>
#include <fstream>
#include <iostream>

#include "app.h"

namespace fs = std::filesystem;
namespace {
int g_bad = 0, g_all = 0;
void Check(bool ok, const std::string& what) {
  ++g_all, g_bad += !ok;
  std::cout << (ok ? "ok    " : "WRONG ") << what << "\n";
}
void Write(const fs::path& p, const std::string& s) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << s;
}
std::string Read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
bool Until(App& a, int ms = 20000) {
  for (const ULONGLONG t = GetTickCount64(); a.Busy() && GetTickCount64() - t < static_cast<ULONGLONG>(ms); Sleep(10)) a.Pump();
  return !a.Busy();
}
int Index(const char* section, const char* key) {
  for (int i = 0; i < settings::File().Count(); ++i)
    if (std::string(settings::File::At(i).section) == section && std::string(settings::File::At(i).key) == key) return i;
  return -1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) return 2;
  if (argc == 4 && std::wstring(argv[1]) == L"--empires") {  // --empires PORT GAME: the page's own way with the real Empires\install.ps1
    wchar_t me[MAX_PATH];
    GetModuleFileNameW(nullptr, me, MAX_PATH);
    App r;
    r.shot = true, r.root = fs::path(me).parent_path().parent_path().parent_path().wstring(), r.data = argv[3], r.port = Utf8(argv[2]), r.game = Utf8(argv[3]);
    BuildEmpires(r, false);
    const bool done = Until(r, 600000);
    std::cout << (done ? "" : "STILL RUNNING ") << r.Said() << "\n";
    return r.Said().rfind("EMPIRES is now", 0) != 0;
  }
  const fs::path room = fs::absolute(argv[1]);
  fs::create_directories(room);
  // -- JSON
  Json j = Json::Parse(R"({"a":[1,2.5,-3e2],"b":{"c":"x\"\\\n\u4e2d\ud83d\ude00"},"t":true,"n":null})");
  Check(j["a"].array.size() == 3 && j["a"].array[2].number == -300 && j["b"]["c"].Str() == "x\"\\\n\xE4\xB8\xAD\xF0\x9F\x98\x80" && j["t"].On(), "JSON is read");
  for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "\"x", "{} x", "nul"}) Check(Json::Parse(bad).Is(Json::Kind::kNull), std::string("not JSON: ") + bad);
  Check(Json::Parse(std::string(100000, '[')).Is(Json::Kind::kNull), "deep nesting does not end the program");

  // -- the ini: the same sections and forms as the DLL
  const fs::path ini = room / L"dw5overhaul.ini";
  const std::string before = "; my own note\r\n[controller]\r\nenabled=1\r\nstick_deadzone=0.2\r\n[HDR]\r\nenabled=0\r\n[Bloom]\r\nenabled=1\r\n[Antialiasing]\r\nmsaa=4x\r\n[Shadows]\r\nmap_size=junk\r\n";
  Write(ini, before);
  settings::File f;
  f.Open(ini.wstring());
  const int hdr = Index("HDR", "enabled"), bloom = Index("Bloom", "enabled"), msaa = Index("Antialiasing", "msaa"), zone = Index("controller", "stick_deadzone"),
            white = Index("HDR", "paper_white"), res = Index("Display", "resolution"), size = Index("Shadows", "map_size"), weight = Index("text", "font_weight");
  Check(f.Value(hdr) == 0 && f.Value(bloom) == 1 && f.Value(msaa) == 2 && f.Value(zone) == 0.2f && f.Value(size) == 0, "values are read, junk gives the default");
  Check(Read(ini) == before, "reading changes nothing");
  Check(!f.Listed(white), "paper white is hidden while HDR is off");
  Check(f.Set(hdr, 1) && f.Set(msaa, 1) && f.Set(zone, 0.33f) && f.Set(weight, 700) && f.Listed(white), "values are written");
  const std::string after = Read(ini);
  Check(after.find("[HDR]\r\nenabled=1") != std::string::npos && after.find("[Bloom]\r\nenabled=1") != std::string::npos && after.find("[controller]\r\nenabled=1") != std::string::npos,
        "only the section that is meant");
  Check(after.find("msaa=2x") != std::string::npos && after.find("stick_deadzone=0.33") != std::string::npos && after.find("font_weight=700") != std::string::npos, "words as words, numbers as numbers");
  Check(after.rfind("; my own note\r\n", 0) == 0 && after.find('\0') == std::string::npos, "comments stay, and the file stays in the form the DLL reads");
  Check(f.Choices(res).size() >= 1 && f.Choices(res)[0].rfind("Native (", 0) == 0, "resolutions of this screen");
  f.Set(zone, 99);
  Check(f.Value(zone) == 0.9f, "limits hold");
  settings::File none;
  none.Open((room / L"new.ini").wstring());
  Check(none.Set(hdr, 1) && Read(room / L"new.ini").find("[HDR]") != std::string::npos, "a file that is not there yet is made");

  // -- tools (wait first, then look: the order of the arguments of a call is not fixed)
  bool ended = false;
  wchar_t self[MAX_PATH];
  GetModuleFileNameW(nullptr, self, MAX_PATH);
  App a;
  a.shot = true;  // no file dialogs, no real folders
  a.data = room.wstring();
  a.root = fs::path(self).parent_path().parent_path().parent_path().wstring();
  Tool::State got;
  const auto keep = [&](const Tool::State& s) { got = s; };
  const std::vector<std::string> odd = {"C:\\with space\\", "a\"b", "\xE4\xB8\xAD", "x\\\\\"y", "", "--destiny"};
  std::vector<std::string> args = {"echo"};
  args.insert(args.end(), odd.begin(), odd.end());
  a.Run("t", "T", L"..\\tests\\stand_in_tool.py", args, keep);
  ended = Until(a);
  Check(ended && got.error.empty() && got.log.size() == 1 && got.part == 0.25f, "a tool runs: " + got.error);
  std::vector<std::string> back;
  for (const Json& s : got.result["args"].array) back.push_back(s.Str());
  Check(back == odd, "its arguments arrive as they were");
  a.Run("t", "T", L"..\\tests\\stand_in_tool.py", {"fail"}, keep);
  ended = Until(a);
  Check(ended && got.error == "it went wrong \xE4\xB8\xAD" && got.code == 1, "its error arrives");
  a.Run("t", "T", L"..\\tests\\stand_in_tool.py", {"crash"}, keep);
  ended = Until(a);
  Check(ended && !got.error.empty() && got.code == 9, "a tool that dies is an error");
  a.Run("t", "T", L"..\\tests\\stand_in_tool.py", {"wait"}, keep);
  Check(!a.Run("u", "U", L"..\\tests\\stand_in_tool.py", {"echo"}, keep), "only one at a time");
  for (const ULONGLONG t = GetTickCount64(); a.Main()->state.text.empty() && GetTickCount64() - t < 10000; Sleep(10)) a.Pump();
  const ULONGLONG t0 = GetTickCount64();
  a.Main()->tool.Cancel();
  ended = Until(a);
  Check(ended && got.cancelled && GetTickCount64() - t0 < 3000, "Cancel stops it");

  // -- Empires, with a stand-in for its script
  const fs::path root = room / L"launcher", port = room / L"DW5E Recomp \x4E2D", game = room / L"The game";
  fs::create_directories(port);
  fs::create_directories(game / L"dw5ude");
  const auto script = [&](const std::string& body) { Write(root / L"empires" / L"install.ps1", "param([string]$Port, [string]$Game = '', [switch]$Undo)\r\n" + body); };
  App e;
  e.shot = true, e.data = room.wstring(), e.root = root.wstring(), e.port = Utf8(port.wstring()), e.game = Utf8(game.wstring());
  script("Write-Output '[1/2] one'\r\nWrite-Output '[2/2] two'\r\n[IO.File]::WriteAllText((Join-Path $Game 'dw5empires.ini'), \"[empires]`r`nfolder=$Port`r`nstatus=ready`r`n\", (New-Object Text.UnicodeEncoding($false, $true)))\r\n"
         "Write-Output 'DONE: Empires is ready'\r\nexit 0\r\n");
  BuildEmpires(e, false);
  ended = Until(e, 60000);
  Check(ended && e.Said().rfind("EMPIRES is now", 0) == 0, "Empires is built: " + e.Said());
  wchar_t folder[512] = {};
  GetPrivateProfileStringW(L"empires", L"folder", L"", folder, 512, (game / L"dw5ude" / L"dw5empires.ini").c_str());
  Check(folder == port.wstring(), "folders with spaces and Chinese characters arrive whole");
  script("Write-Output 'some line'\r\nWrite-Output 'FAILED: tools are missing'\r\nexit 1\r\n");
  BuildEmpires(e, false);
  ended = Until(e, 60000);
  Check(ended && e.Said() == "tools are missing", "its reason is shown: " + e.Said());
  script("Write-Output 'DONE: but no'\r\nexit 5\r\n");
  BuildEmpires(e, false);
  ended = Until(e, 60000);
  Check(ended && e.Said() != "tools are missing" && !e.Said().empty() && e.Said().find("EMPIRES is now") == std::string::npos, "an exit code other than 0 is never a success: " + e.Said());
  script("if ($Undo) { Write-Output 'DONE: as it was'; exit 0 }\r\nexit 1\r\n");
  BuildEmpires(e, true);
  ended = Until(e, 60000);
  Check(ended && e.Said().rfind("The port is as", 0) == 0, "taking it out again");
  script("if ($Undo -and !$PSBoundParameters.ContainsKey('Game')) { Write-Output 'DONE: as it was'; exit 0 }\r\nexit 1\r\n");
  fs::rename(game / L"dw5ude", game / L"away");
  BuildEmpires(e, true);
  ended = Until(e, 60000);
  Check(ended && e.Said().rfind("The port is as", 0) == 0, "and after the English version was uninstalled");
  fs::rename(game / L"away", game / L"dw5ude");
  script("Start-Sleep 60\r\n");
  BuildEmpires(e, false);
  Sleep(500);
  e.Pump();
  e.Main()->tool.Cancel();
  Check(Until(e, 5000), "Cancel ends it");
  // -- a start without the window, with a stand-in for the game
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  App p;
  p.data = (room / L"play").wstring(), p.root = a.root, p.link_folder = (room / L"links \x4E2D").wstring();
  p.shot = true;  // nothing of the player's is looked at; PlayNow does not ask for it
  p.game = Utf8((room / L"Game \x4E2D").wstring());
  Check(!p.PlayNow().empty(), "--play without a game: " + p.PlayNow());
  const fs::path where = Wide(p.game), exe = where / Wide(kExe), started = exe.wstring() + L".started";
  fs::create_directories(where);
  fs::copy_file(fs::path(self).parent_path() / L"stand_in_game.exe", exe, fs::copy_options::overwrite_existing);
  Write(where / L"dinput8.dll", "x");
  Check(p.PlayNow().find("not installed") != std::string::npos, "--play with the game alone: " + p.PlayNow());
  Write(where / L"dw5english.dat", "x");
  Check(p.Home() == p.game, "put together by hand: beside the program");
  Write(where / L"dw5ude" / L"dw5english.dat", "x");
  Check(p.Home() == p.game + "\\dw5ude", "in its own folder");
  fs::remove(where / L"dinput8.dll");
  Check(p.PlayNow().find("missing") != std::string::npos, "--play without the DLL: " + p.PlayNow());
  Write(where / L"dinput8.dll", "x");
  Write(where / L"dw5ude" / L"install.json", "{\"status\":\"building\"}");
  Check(p.PlayNow().find("not finished") != std::string::npos && !fs::exists(started), "--play while it is not installed: " + p.PlayNow());
  Write(where / L"dw5ude" / L"install.json", "{\"status\":\"ready\"}");
  SetEnvironmentVariableW(L"DW5_STAND_IN_MS", L"700");
  const ULONGLONG t1 = GetTickCount64();
  std::string why = p.PlayNow();
  Check(why.empty() && fs::exists(started) && GetTickCount64() - t1 >= 700, "--play starts the game and waits for its end " + why);
  const std::string seen = Read(started);
  Check(std::wstring(reinterpret_cast<const wchar_t*>(seen.data()), seen.size() / 2) == where.wstring() + L"|off", "in its own folder, with the shim's log off");
  Write(room / L"play" / L"no_shim", "x");
  Check(p.PlayNow().find("SafeDiscShim") != std::string::npos, "a game that ends at once without the shim: the launcher says so");
  fs::remove(room / L"play" / L"no_shim");
  {
    App s;
    s.root = (room / L"shim").wstring(), s.shot = true;
    const fs::path setup = Wide(s.ShimSetup());
    Check(s.ShimWrong().find("missing") != std::string::npos, "SafeDiscShim's installer is missing: " + s.ShimWrong());
    Write(setup, "MZ something else");
    Check(s.ShimWrong().find("not the one") != std::string::npos, "another program in its place is not started: " + s.ShimWrong());
    wchar_t real[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"DW5_TEST_SHIM", real, MAX_PATH)) {
      fs::copy_file(real, setup, fs::copy_options::overwrite_existing);
      Check(s.ShimWrong().empty(), "the real one is known " + s.ShimWrong());
    }
    s.OfferShim();
    Check(s.Dialog() && !s.Shimming() && s.Said().find("all programs") != std::string::npos, "nothing starts before the player agrees");
  }
  SetEnvironmentVariableW(L"DW5_STAND_IN_MS", L"2500");
  HANDLE game_ = nullptr;
  Check(p.Launch(&game_, &why) && game_, "the game runs");
  Sleep(300);
  Check(p.PlayNow().find("running") != std::string::npos, "--play while it runs");
  WaitForSingleObject(game_, 10000);
  CloseHandle(game_);
  // -- what is remembered
  App q;
  fs::create_directories(room / L"play");
  q.data = p.data;
  q.Load();
  Check(!q.direct, "the launcher opens unless the player wants otherwise");
  q.direct = true;
  q.Save();
  App r2;
  r2.data = p.data;
  r2.Load();
  Check(r2.direct, "\"Start the game instead\" is remembered");
  // -- shortcuts, in a folder of the test
  fs::create_directories(fs::path(p.link_folder) / L"desktop");
  fs::create_directories(fs::path(p.link_folder) / L"menu");
  for (const App::Link l : {App::Link::kDesktop, App::Link::kMenu}) {
    Check(p.LinkState(l) == 0 && p.SetLink(l, true) && p.LinkState(l) == 1 && p.SetLink(l, true), "a shortcut is made, and made again");
    const fs::path at = fs::path(p.link_folder) / (l == App::Link::kDesktop ? L"desktop" : L"menu") / L"Dynasty Warriors 5 Ultimate Definitive Edition.lnk";
    std::string wanted;
    for (const char c : std::string("--play")) wanted += c, wanted += '\0';
    Check(Read(at).find(wanted) != std::string::npos, "it starts the launcher with --play");
    Check(p.SetLink(l, false) && p.LinkState(l) == 0 && !fs::exists(at), "and it is taken away");
  }
  p.link_folder.clear();
  Check(!p.SetLink(App::Link::kDesktop, true), "a test never touches the real desktop");
  std::cout << g_all << " checks, " << g_bad << " wrong\n";
  return g_bad != 0;
}
