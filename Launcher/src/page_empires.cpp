#include "app.h"

using namespace theme;

namespace {
struct State {
  bool file = false, ready = false, exe = false;
  std::string folder, program, version, status;
};
// dw5empires.ini among our data: the DLL shows EMPIRES in the main menu when its status is ready and the program is there.
State Read(const App& a) {
  State s;
  const std::wstring ini = Wide(Join(a.Home(), "dw5empires.ini"));
  s.file = !a.game.empty() && GetFileAttributesW(ini.c_str()) != INVALID_FILE_ATTRIBUTES;
  if (!s.file) return s;
  const auto get = [&](const wchar_t* key) {
    wchar_t b[1024] = {};
    GetPrivateProfileStringW(L"empires", key, L"", b, 1024, ini.c_str());
    return Utf8(b);
  };
  s.folder = get(L"folder"), s.program = get(L"exe"), s.version = get(L"version"), s.status = get(L"status");
  const bool whole = s.folder.size() > 2 && (s.folder[1] == ':' || s.folder[0] == '\\');
  if (!whole) s.folder = Join(a.Home(), s.folder);
  s.exe = !s.program.empty() && Exists(Join(s.folder, s.program));
  s.ready = s.status == "ready" && s.exe;
  return s;
}

std::string Script(const App& a) {
  for (const char* p : {"\\empires\\install.ps1", "\\..\\Empires\\install.ps1"})
    if (Exists(Utf8(a.root) + p)) return Utf8(a.root) + p;
  return "";
}

}  // namespace

void BuildEmpires(App& a, bool undo) {
  wchar_t dir[MAX_PATH] = {};
  GetSystemDirectoryW(dir, MAX_PATH);
  std::vector<std::wstring> args{L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass", L"-File", Wide(Script(a)), L"-Port", Wide(a.port)};
  if (const std::string home = a.Home(); !home.empty() && Exists(home)) args.push_back(L"-Game"), args.push_back(Wide(home));  // gone after "Uninstall"
  if (undo) args.push_back(L"-Undo");
  a.RunProgram("empires", undo ? "Taking our changes out of Empires" : "Building Empires with the menu and the way back", std::wstring(dir) + L"\\WindowsPowerShell\\v1.0\\powershell.exe",
               args, Wide(a.port), [&a, undo](const Tool::State& s) {
                 // The last line that starts with one of the two words says how it went.
                 std::string last;
                 for (const std::string& l : s.log)
                   if (l.rfind("DONE:", 0) == 0 || l.rfind("FAILED:", 0) == 0) last = l;
                 a.LookAround();
                 if (s.cancelled) return a.Message("Stopped", "Empires is not ready. Start it again to finish.");
                 if (s.code == 0 && last.rfind("DONE:", 0) == 0)
                   return a.Message(undo ? "Taken out" : "Empires is ready", undo ? "The port is as its makers built it." : "EMPIRES is now in the main menu of Dynasty Warriors 5.");
                 std::string why = last.rfind("FAILED:", 0) == 0 ? last.substr(7) : s.error;
                 while (!why.empty() && why[0] == ' ') why.erase(0, 1);
                 if (why.empty() && !s.log.empty()) why = s.log.back();
                 a.Message("Empires is not ready", why.empty() ? "The build ended without saying why (code " + std::to_string(s.code) + ")." : why);
               });
}

namespace {
constexpr const char* kHome = "https://github.com/TheSlackbringer/dw5-empires-recomp/releases";
bool Has(const App& a) { return !a.port.empty() && Exists(Join(a.port, "DW5E.exe")); }
bool Built(const App& a) { return Has(a) && Exists(Join(a.port, "dw5e-data\\build\\dw5e.exe")); }
}  // namespace

bool EmpiresGoesAlong(const App& a) { return Built(a) && !Script(a).empty() && !Read(a).ready; }

void EmpiresCard(App& a) {
  const State s = Read(a);
  const bool has = Has(a), built = Built(a), script = !Script(a).empty(), taken = has && Exists(Join(a.port, "dw5e-data\\dw5_original"));
  const bool can = built && script && a.there.Installed() && !a.Busy() && !a.there.running;
  BeginCard("##empires", "Dynasty Warriors 5: Empires (optional)");
  if (!script) {
    MarkedLine(Mark::kWarn, "This part is missing", "The folder \"empires\" beside the launcher is not there. Unpack the release again.");
    EndCard();
    return;
  }
  if (!s.ready) {
    Small("Leave it out, or add it now or on any later day: it becomes an entry in the main menu. It runs through DW5E-Recomp, a free program by others, which builds it from your own disc "
          "image (Xbox 360, European version).", 0xCFC7B8);
    ImGui::Dummy(ImVec2(0, S(2)));
  }
  ImGui::BeginDisabled(a.Busy());
  if (PathRow("port", "DW5E-Recomp", &a.port, "The folder with DW5E.exe", "Choose ...", S(190)) && a.PickFolder("Folder of DW5E-Recomp", &a.port)) a.Save();
  ImGui::EndDisabled();
  if (s.ready) MarkedLine(Mark::kGood, "EMPIRES is in the main menu", s.version.empty() ? "" : "Version " + s.version + ".");
  else if (a.port.empty()) MarkedLine(Mark::kNone, "Not set up", "First download DW5E-Recomp alpha 13 and unpack it to a short path. Then choose its folder here.");
  else if (!has) MarkedLine(Mark::kBad, "There is no DW5E.exe in this folder", "Choose the folder that you unpacked DW5E-Recomp into.");
  else if (!built) MarkedLine(Mark::kWarn, "Its own installation comes first", "Start it here, choose your disc image in its window, and close Empires again when it has started.");
  else if (!a.there.Installed()) MarkedLine(Mark::kGood, "Ready", "It is added together with the English game when you press Install. A few files of DW5E-Recomp are exchanged; the originals are kept.");
  else if (s.file) MarkedLine(Mark::kWarn, "Not finished", "Press the button to go on.");
  else MarkedLine(Mark::kGood, "Ready to be added", "");
  if (!has) {
    if (Button("Get DW5E-Recomp", false, 0, true)) a.OpenPage(kHome);
  } else if (!built) {
    if (Button("Start its installation", a.there.Installed(), 0, !a.Busy())) a.OpenPath(Join(a.port, "DW5E.exe"));
  } else if (a.there.Installed() || taken) {
    if (a.there.Installed() && Button(s.ready ? "Build Empires again" : "Add Empires", !s.ready, 0, can))
      a.Question("Build Empires with our changes?", "A few files of DW5E-Recomp are exchanged (the originals are kept) and the game is built again. This takes some minutes.", "Build", [&a] { BuildEmpires(a, false); });
    if (taken) {  // also when the English version is gone already
      if (a.there.Installed()) ImGui::SameLine(0, S(8));
      if (Button("Take out again", false, 0, script && !a.Busy() && !a.there.running))
        a.Question("Take our changes out?", "DW5E-Recomp becomes as its makers built it, and EMPIRES leaves the main menu.", "Take out", [&a] { BuildEmpires(a, true); });
    }
  }
  EndCard();
}
