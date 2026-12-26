#include <cmath>

#include "app.h"

using namespace theme;

namespace {
void LinkButton(App& a, App::Link where, const char* put, const char* take, float w) {
  static ULONGLONG at[2] = {};
  static int state[2] = {};
  const int i = static_cast<int>(where);
  if (!at[i] || GetTickCount64() - at[i] > 2000) state[i] = a.LinkState(where), at[i] = GetTickCount64();
  const bool there = state[i] == 1;
  if (!Button(there ? take : put, false, w)) return;
  if (!a.SetLink(where, !there) && !a.shot) a.Message("That did not work", there ? "Windows could not delete the shortcut." : "Windows could not make the shortcut.");
  at[i] = 0;
}

void StartCard(App& a, float width) {
  BeginCard("##start", "Shortcuts", width);
  const float room = ImGui::GetContentRegionAvail().x, half = std::floor((room - S(8)) * 0.5f);
  if (Toggle("##direct", &a.direct)) a.Save();
  ImGui::SameLine(0, S(10));
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Start the game instead of the launcher");
  Small(a.direct ? "The shortcuts below start the game at once. DW5Launcher.exe itself always opens the launcher." : "The shortcuts below open the launcher.");
  LinkButton(a, App::Link::kDesktop, "Desktop shortcut", "Remove from desktop", half);
  ImGui::SameLine(0, S(8));
  LinkButton(a, App::Link::kMenu, "Start menu shortcut", "Remove from Start menu", half);
  // Only the account that is signed in to Steam, and nothing about it is shown.
  const Json& steam = a.steam;
  if (!steam["found"].On() || !steam["account"].On()) {
    Small(a.Asking("steam") ? "Looking for Steam ..." : steam["found"].On() ? "Steam: sign in once, then the game can be added." : "Steam was not found on this PC.");
    EndCard();
    return;
  }
  const bool in = steam["here"].On(), moved = steam["added"].On() && !in, strange = steam["strange"].On();
  if (Button(in ? "Remove from Steam" : moved ? "Correct it in Steam" : "Add to Steam", false, half, !a.Busy() && !strange))
    a.Question(in ? "Remove from Steam?" : "Add to Steam?",
               std::string(in ? "The game leaves your Steam library." : "The game appears in your Steam library.") +
                   " If Steam is open, it closes for a moment and starts again: end games and downloads in it first. Your other games stay as they are.",
               in ? "Remove" : "Add", [&a, in] {
                 a.Run("steam", in ? "Removing the game from Steam" : "Adding the game to Steam", L"dw5_steam.py", {in ? "remove" : "add", "--exe", Utf8(a.Me()), "--close"}, [&a, in](const Tool::State& s) {
                   if (s.result["closed"].On()) a.StartSteam(s.result["program"].Str());
                   a.AskSteam();
                   if (!s.error.empty()) return a.Message("Steam was not changed", s.error);
                   if (s.cancelled) return;
                   a.Message(in ? "Removed from Steam" : "Added to Steam", in ? "The game is no longer in your library." : "It is in your library, under the games that are not from Steam.");
                 });
               });
  if (strange) Small("Steam's list of added games is not in a form the launcher knows. Add it in Steam: \"Games\", \"Add a Non-Steam Game\".");
  EndCard();
}
}  // namespace

void PagePlay(App& a) {
  const float gap = S(14), width = ImGui::GetContentRegionAvail().x, left = std::floor((width - gap) * 0.56f);
  const bool can = a.Playable() && !a.there.running && (!a.Busy() || (a.Making() && !a.mods["changed"].On()));
  ImGui::BeginGroup();
  const char* below = a.there.running ? "The game is running" : !can && a.Busy() ? "Wait until the work is done" : !a.Playable() ? "Install the game first" :
                      a.mods["changed"].On() ? "Puts the mods into the game, then starts it" : a.game.c_str();
  if (BigButton("PLAY", below, ImVec2(left, S(84)), can)) a.StartGame();
  ImGui::Dummy(ImVec2(0, S(2)));
  BeginCard("##ready", "Ready to play", left);
  if (a.Playable()) {
    const Json& skipped = a.there.install["skipped"];
    std::string text = a.there.ours ? "Built by this launcher from your own game and discs." : "Not put here by this launcher; it can be played from here.";
    if (!skipped.object.empty()) text += " Left out: see the Install page.";
    MarkedLine(skipped.object.empty() ? Mark::kGood : Mark::kWarn, "English game", text);
  } else if (a.there.ours) {
    MarkedLine(Mark::kBad, "The installation is not finished", "Start it again on the Install page; it goes on where it stopped.");
  } else {
    const bool part = a.there.Installed();  // then only the DLL is gone
    MarkedLine(Mark::kBad, part ? "dinput8.dll is missing in the game folder" : "Not installed yet",
               part ? "Antivirus software may have removed it. Look there first, then start the Install page again." : "Do it on the Install page, with your own game and discs.");
  }
  if (a.shim == App::Shim::kYes) MarkedLine(Mark::kGood, "SafeDiscShim", "Installed. Windows 10 and 11 need it for the game's copy protection.");
  else {
    MarkedLine(Mark::kWarn, a.Shimming() ? "SafeDiscShim is being installed ..." : "SafeDiscShim is missing",
               "Windows 10 and 11 block the driver that the game's copy protection asks for. The game does not start without it.");
    if (Button("Install SafeDiscShim", false, S(230), !a.Shimming())) a.OfferShim();
    ImGui::Dummy(ImVec2(0, S(2)));
  }
  if (a.saves["exists"].On()) MarkedLine(Mark::kGood, "Save", "Last saved " + a.saves["when"].Str() + ".");
  else MarkedLine(Mark::kNone, "No save yet", "The game makes one when you save for the first time.");
  if (a.hd["installed"].On()) {
    const std::string name = a.hd["info"]["name"].Str();
    MarkedLine(Mark::kGood, name.empty() ? "HD pack" : "HD pack: " + name, Many(a.hd["count"].Int(), "picture") + ".");
  } else if (a.there.Installed() && !a.Asking("hd")) {
    MarkedLine(Mark::kNone, "No HD pack", a.hd["shown"].Int() ? Many(a.hd["shown"].Int(), "large picture") + " from elsewhere." : "Optional.");
  }
  if (!a.mods_error.empty()) MarkedLine(Mark::kWarn, "Mods", a.mods_error);
  else if (!a.mods["mods"].array.empty()) {
    int on = 0;
    for (const Json& m : a.mods["mods"].array) on += m["enabled"].On() && m["error"].Str().empty();
    const size_t both = a.mods["conflicts"].array.size();
    MarkedLine(a.mods["changed"].On() ? Mark::kWarn : Mark::kGood, Many(on, "mod") + " on",
               a.mods["changed"].On() ? "Changes in the list are not in the game yet. PLAY puts them there." : both ? Many(both, "conflict") + ", settled by the order." : "");
  }
  EndCard();
  ImGui::EndGroup();
  ImGui::SameLine(0, gap);
  ImGui::BeginGroup();
  const float right = width - gap - left;
  BeginCard("##log", "Last run", right, S(190));
  const std::string log = Join(a.Home(), "dw5overhaul.log");
  static std::string text;
  static ULONGLONG at = 0;
  static std::string of;
  if (of != log || GetTickCount64() - at > 1000) text = ReadText(log, 6000), at = GetTickCount64(), of = log;
  if (text.empty()) Dim("The log of the last run appears here.");
  ImGui::PushFont(nullptr, kFont * 0.8f);
  const float line = ImGui::GetTextLineHeight() * 1.12f, room = ImGui::GetContentRegionAvail().x;
  const int rows = static_cast<int>((ImGui::GetContentRegionAvail().y - S(4)) / line);
  std::vector<std::string> lines;
  for (size_t i = 0; i < text.size();) {
    size_t e = text.find('\n', i);
    if (e == std::string::npos) e = text.size();
    std::string s = text.substr(i, e - i);
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
    if (!s.empty()) lines.push_back(s);
    i = e + 1;
  }
  const size_t from = lines.size() > static_cast<size_t>(std::max(rows, 0)) ? lines.size() - rows : 0;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  for (size_t i = from; i < lines.size(); ++i)
    ImGui::GetWindowDrawList()->AddText(ImVec2(p.x, p.y + (i - from) * line), Col(0xCFC7B8), Fit(lines[i], room, false).c_str());
  ImGui::PopFont();
  EndCard();
  ImGui::Dummy(ImVec2(0, S(2)));
  const float half = std::floor((right - S(8)) * 0.5f);
  if (Button("Open the log", false, half, a.there.log)) a.OpenPath(log);
  ImGui::SameLine(0, S(8));
  if (Button("Game folder", false, half, a.there.exe)) a.OpenPath(a.game);
  ImGui::Dummy(ImVec2(0, S(2)));
  StartCard(a, right);
  ImGui::EndGroup();
}
