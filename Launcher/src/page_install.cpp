#include <algorithm>

#include "app.h"

using namespace theme;

namespace {
Json g_check;
std::string g_error, g_asked;
bool g_scene = false;

const Json* Row(const char* id) {
  for (const Json& r : g_check["rows"].array)
    if (r["id"].Str() == id) return &r;
  return nullptr;
}

void Check(App& a) {
  const std::string now = a.game + "|" + a.us + "|" + a.xl;
  if (g_scene || g_asked == now || a.Asking("check") || a.Busy()) return;
  g_asked = now;
  a.Ask("check", L"dw5_install.py", {"check", "--game", a.game, "--us", a.us, "--xl", a.xl}, [](const Tool::State& s) {
    g_check = s.result;
    g_error = s.error;
  });
}

void Result(App& a, const char* id, bool given, float indent) {
  const Json* r = Row(id);
  if (!r || !given) return;
  const bool ok = (*r)["ok"].On();
  const float back = S(4);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() - back);
  ImGui::Indent(indent);
  const ImVec2 p = ImGui::GetCursorScreenPos();
  DrawMark(ImGui::GetWindowDrawList(), ImVec2(p.x + S(7), p.y + S(8.5f)), S(6.5f), a.Asking("check") ? Mark::kNone : ok ? Mark::kGood : Mark::kBad);
  ImGui::Indent(S(21));
  Small((*r)["text"].Str(), ok ? 0xCFC7B8 : kBad);
  ImGui::Unindent(S(21));
  ImGui::Unindent(indent);
}

void Start(App& a) {
  std::vector<std::string> args{"run", "--game", a.game, "--us", a.us, "--xl", a.xl};
  if (a.keep_build) args.push_back("--keep-build");
  a.Save();
  a.Run("install", "Installing the English version", L"dw5_install.py", args, [&a](const Tool::State& s) {
    g_asked.clear();
    a.LookAround();
    if (s.error.empty() && !s.cancelled && EmpiresGoesAlong(a)) return BuildEmpires(a, false);
    if (s.error.empty()) {
      std::string text = "The English version is installed in " + a.game + ".";
      for (const auto& [k, v] : s.result["skipped"].object) text += "\n\n" + v.Str();
      a.Message("Ready to play", text);
      a.page = Place::kPlay;
    } else if (!s.cancelled) {
      a.Message("The installation stopped", s.error + "\n\nWhat is finished is kept: the next start goes on from there.");
    }
  });
}

void Uninstall(App& a) {
  a.Question("Uninstall the English version?",
             "dinput8.dll and the folder \"dw5ude\" are deleted from the game folder. Mods, HD pictures and settings lie in it and go too: copy what you want to keep first. "
             "The game is then as it was before. Your saves stay, and so does DW5E-Recomp with our changes: \"Take out again\" on this page puts it back.",
             "Uninstall", [&a] {
               a.Run("remove", "Uninstalling", L"dw5_install.py", {"remove", "--game", a.game}, [&a](const Tool::State& s) {
                 g_asked.clear();
                 a.LookAround();
                 if (!s.error.empty()) a.Message("Not everything could be deleted", s.error);
                 else if (!s.cancelled) a.Message("Uninstalled", "The game is as it was before.");
               });
             });
}
}  // namespace

theme::Mark InstallBadge(App& a) { return a.Playable() ? Mark::kNone : Mark::kWarn; }
void InstallScene(const Json& check) { g_check = check, g_scene = true; }

void PageInstall(App& a) {
  Check(a);
  a.DrawJob("install"), a.DrawJob("empires"), a.DrawJob("remove");
  if (a.Main() && (a.Main()->name == "install" || a.Main()->name == "empires")) return;
  const float label = S(190);
  bool changed = false;
  ImGui::BeginDisabled(a.Busy());
  BeginCard("##from", "Your game and your discs");
  if (PathRow("game", "PC game", &a.game, "The folder with Shin Sangokumusou 4 Special.exe", "Choose ...", label) && a.PickFolder("Folder of the PC game", &a.game)) {
    changed = true;
    if (a.us.empty() || a.xl.empty())  // the discs may lie beside it
      a.Ask("find", L"dw5_install.py", {"find", "--game", a.game}, [&a](const Tool::State& s) {
        if (a.us.empty()) a.us = s.result["us"].Str();
        if (a.xl.empty()) a.xl = s.result["xl"].Str();
        a.Save();
      });
  }
  if (a.there.Installed() && !a.there.ours) {
    ImGui::Indent(label);
    Small("An English version that was put together by hand is in this folder. You can play it from here. To install, choose the folder of an unchanged game.", kWarn);
    ImGui::Unindent(label);
  } else {
    Result(a, "game", !a.game.empty(), label);
    Result(a, "target", !a.game.empty(), label);
    Result(a, "space", !a.game.empty(), label);
  }
  if (PathRow("us", "Dynasty Warriors 5", &a.us, "Image of your PlayStation 2 disc, USA (.iso)", "Choose ...", label)) changed |= a.PickFile("Dynasty Warriors 5 (USA)", "Disc images", L"*.iso", &a.us);
  Result(a, "us", !a.us.empty(), label);
  if (PathRow("xl", "Xtreme Legends", &a.xl, "Image of your PlayStation 2 disc, USA (.iso)", "Choose ...", label)) changed |= a.PickFile("Dynasty Warriors 5: Xtreme Legends (USA)", "Disc images", L"*.iso", &a.xl);
  Result(a, "xl", !a.xl.empty(), label);
  if (const Json* f = Row("files")) MarkedLine(Mark::kBad, "The launcher is not complete", (*f)["text"].Str());
  for (const auto& [k, v] : g_check["left_out"].object) MarkedLine(Mark::kWarn, k == "modes" ? "Edit and Destiny Mode" : k == "music" ? "Music" : "Voices", v.Str());
  EndCard();
  ImGui::EndDisabled();
  if (changed) a.Save(), a.LookAround();
  ImGui::Dummy(ImVec2(0, S(2)));
  EmpiresCard(a);
  if (!g_error.empty()) MarkedLine(Mark::kBad, "The check failed", g_error);
  if (!a.HasPython()) MarkedLine(Mark::kBad, "Python is missing", "The folder \"python\" beside the launcher is missing. Unpack the release again.");
  ImGui::Dummy(ImVec2(0, S(2)));
  const float y = ImGui::GetCursorPosY(), x = ImGui::GetCursorPosX(), w = S(260);
  const bool given = !a.game.empty() && !a.us.empty() && !a.xl.empty();
  const bool ok = given && g_check["ok"].On() && !a.Asking("check") && !a.Busy() && !a.there.running;
  if (Button(a.there.ready ? "Bring up to date###go" : a.there.ours ? "Go on###go" : "Install###go", true, w, ok)) Start(a);
  ImGui::SetCursorPos(ImVec2(x + w + S(18), y + S(2)));
  if (Toggle("##keep", &a.keep_build)) a.Save();
  ImGui::SameLine();
  ImGui::BeginGroup();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Keep the build files");
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(8));
  Small("About 1 GB. An update then only makes what has changed.");
  ImGui::EndGroup();
  if (a.there.ours) {
    ImGui::SetCursorPos(ImVec2(x + ImGui::GetContentRegionAvail().x - S(150), y));
    if (Button("Uninstall", false, S(150), !a.Busy() && !a.there.running && !a.Asking("check"))) Uninstall(a);
  }
  if (!a.Playable() || a.there.running) {
    ImGui::Dummy(ImVec2(0, S(2)));
    Small(a.there.running ? "The game is running. Close it to install."
                          : "The texts, pictures, voices and the two missing modes come from your discs. Everything goes into the folder \"dw5ude\" in the game folder, and dinput8.dll "
                            "beside the game. No file of the game is changed. It can be stopped at any time and goes on later.", 0xCFC7B8);
  }
}
